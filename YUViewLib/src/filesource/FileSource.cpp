/*  This file is part of YUView - The YUV player with advanced analytics toolset
 *   <https://github.com/IENT/YUView>
 *   Copyright (C) 2015  Institut für Nachrichtentechnik, RWTH Aachen University, GERMANY
 *
 *   This program is free software; you can redistribute it and/or modify
 *   it under the terms of the GNU General Public License as published by
 *   the Free Software Foundation; either version 3 of the License, or
 *   (at your option) any later version.
 *
 *   In addition, as a special exception, the copyright holders give
 *   permission to link the code of portions of this program with the
 *   OpenSSL library under certain conditions as described in each
 *   individual source file, and distribute linked combinations including
 *   the two.
 *
 *   You must obey the GNU General Public License in all respects for all
 *   of the code used other than OpenSSL. If you modify file(s) with this
 *   exception, you may extend this exception to your version of the
 *   file(s), but you are not obligated to do so. If you do not wish to do
 *   so, delete this exception statement from your version. If you delete
 *   this exception statement from all source files in the program, then
 *   also delete it here.
 *
 *   This program is distributed in the hope that it will be useful,
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 *   GNU General Public License for more details.
 *
 *   You should have received a copy of the GNU General Public License
 *   along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "FileSource.h"

#include <common/Formatting.h>
#include <common/Typedef.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QSettings>
#include <QtGlobal>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

#define FILESOURCE_DEBUG_SIMULATESLOWLOADING 0
#if FILESOURCE_DEBUG_SIMULATESLOWLOADING && !NDEBUG
#include <QThread>
#endif

namespace
{

constexpr auto SLOW_LOAD_CACHE_GROUP                     = "SlowLoadCache";
constexpr auto SLOW_LOAD_CACHE_SUBDIR                    = "YUViewSlowLoadCache";
constexpr qint64 SLOW_LOAD_CACHE_CLEANUP_INTERVAL_MS     = 12ll * 60ll * 60ll * 1000ll;
constexpr qint64 SLOW_LOAD_CACHE_MIN_SAMPLE_BYTES        = 4ll * 1024ll * 1024ll;
constexpr qint64 SLOW_LOAD_CACHE_MIN_SPEED_BYTES_PER_SEC = 10ll * 1024ll * 1024ll;

std::filesystem::path qStringToPath(const QString &filePath)
{
#ifdef Q_OS_WIN
  return std::filesystem::path(filePath.toStdWString());
#else
  return std::filesystem::path(filePath.toStdString());
#endif
}

QString pathToQString(const std::filesystem::path &filePath)
{
#ifdef Q_OS_WIN
  return QString::fromStdWString(filePath.wstring());
#else
  return QString::fromStdString(filePath.string());
#endif
}

std::string pathToUtf8String(const std::filesystem::path &filePath)
{
  return pathToQString(filePath).toStdString();
}

QString pathToQFileQString(const std::filesystem::path &filePath)
{
  auto filePathString = pathToQString(filePath);
#ifdef Q_OS_WIN
  const auto extendedUncPrefix = QStringLiteral(R"(\\?\UNC\)");
  if (filePathString.startsWith(extendedUncPrefix))
    return QStringLiteral(R"(\\)") + filePathString.mid(extendedUncPrefix.size());

  const auto extendedPathPrefix = QStringLiteral(R"(\\?\)");
  if (filePathString.startsWith(extendedPathPrefix))
    return filePathString.mid(extendedPathPrefix.size());
#endif
  return filePathString;
}

std::filesystem::path makeAbsolutePath(const std::filesystem::path &filePath)
{
  try
  {
    return std::filesystem::absolute(filePath);
  }
  catch (const std::filesystem::filesystem_error &)
  {
    return filePath;
  }
}

std::filesystem::path getPathForFileAccess(const std::filesystem::path &filePath)
{
#ifdef Q_OS_WIN
  auto absolutePath = makeAbsolutePath(filePath).wstring();

  if (absolutePath.rfind(L"\\\\?\\", 0) == 0)
    return std::filesystem::path(absolutePath);

  if (absolutePath.rfind(L"\\\\", 0) == 0)
    return std::filesystem::path(L"\\\\?\\UNC\\" + absolutePath.substr(2));

  return std::filesystem::path(L"\\\\?\\" + absolutePath);
#else
  return makeAbsolutePath(filePath);
#endif
}

QString getSlowLoadCacheRootPath(const QString &basePath)
{
  if (basePath.isEmpty())
    return {};

  return QDir(basePath).filePath(QString::fromLatin1(SLOW_LOAD_CACHE_SUBDIR));
}

QString createSlowLoadCacheFileName(const std::filesystem::path &sourcePath)
{
  const auto sourceQString = pathToQString(sourcePath);
  const auto sourceHash = QCryptographicHash::hash(sourceQString.toUtf8(), QCryptographicHash::Md5)
                              .toHex();
  const auto fileName = QFileInfo(sourceQString).fileName();
  return QStringLiteral("%1_%2").arg(QString::fromLatin1(sourceHash), fileName);
}

bool areCacheAndSourceMatching(const std::filesystem::path &sourcePath,
                               const std::filesystem::path &cachePath)
{
  try
  {
    return std::filesystem::exists(cachePath) &&
           std::filesystem::file_size(sourcePath) == std::filesystem::file_size(cachePath) &&
           std::filesystem::last_write_time(cachePath) >= std::filesystem::last_write_time(sourcePath);
  }
  catch (const std::filesystem::filesystem_error &)
  {
    return false;
  }
}

} // namespace

FileSource::FileSource()
{
  connect(&fileWatcher,
          &QFileSystemWatcher::fileChanged,
          this,
          &FileSource::fileSystemWatcherFileChanged);
}

bool FileSource::openFile(const QString &filePath)
{
  return this->openFile(qStringToPath(filePath));
}

bool FileSource::openFile(const std::filesystem::path &filePath)
{
  const auto absolutePath       = makeAbsolutePath(filePath);
  const auto accessFilePath     = getPathForFileAccess(absolutePath);
  const auto accessFilePathQStr = pathToQFileQString(accessFilePath);

  if (!std::filesystem::is_regular_file(accessFilePath))
    return false;

  if (this->isFileOpened && this->srcFile.isOpen())
    this->srcFile.close();

  this->srcFile.setFileName(accessFilePathQStr);
  this->isFileOpened = this->srcFile.open(QIODevice::ReadOnly);
  if (!this->isFileOpened)
    return false;

  this->fullFilePath      = absolutePath;
  this->filePathForAccess = accessFilePath;
  this->activeReadPath    = accessFilePath;

  this->loadSlowLoadCacheSettings();
  this->cleanupSlowLoadCacheDirectory();
  this->tryActivateExistingSlowLoadCache();

  this->updateFileWatchSetting();
  this->fileChanged = false;

  return true;
}

// Resize the target array if necessary and read the given number of bytes to the data array
int64_t FileSource::readBytes(QByteArray &targetBuffer, int64_t startPos, int64_t nrBytes)
{
  if (!this->isOk())
    return 0;

  if (targetBuffer.size() < nrBytes)
    targetBuffer.resize(nrBytes);

#if FILESOURCE_DEBUG_SIMULATESLOWLOADING && !NDEBUG
  QThread::msleep(50);
#endif

  QElapsedTimer elapsedTimer;
  elapsedTimer.start();

  int64_t bytesRead = 0;
  // lock the seek and read function
  {
    QMutexLocker locker(&this->readMutex);
    this->srcFile.seek(startPos);
    bytesRead = this->srcFile.read(targetBuffer.data(), nrBytes);
  }

  this->tryUseSlowLoadCache(bytesRead, elapsedTimer.elapsed());
  return bytesRead;
}

std::vector<InfoItem> FileSource::getFileInfoList() const
{
  if (!this->isFileOpened)
    return {};

  // For now we still use the QFileInfo. There is no easy cross platform formatting
  // for the std::filesystem::file_time_type. This is added in C++ 20.
  QFileInfo fileInfo(pathToQString(this->fullFilePath));

  std::vector<InfoItem> infoList;

  infoList.emplace_back("File Path", pathToUtf8String(this->fullFilePath));
#if QT_VERSION < QT_VERSION_CHECK(5, 10, 0)
  const auto createdtime = this->fileInfo.created().toString("yyyy-MM-dd hh:mm:ss");
#else
  const auto createdtime = fileInfo.birthTime().toString("yyyy-MM-dd hh:mm:ss");
#endif
  infoList.emplace_back("Time Created", createdtime.toStdString());
  infoList.emplace_back("Time Modified",
                        fileInfo.lastModified().toString("yyyy-MM-dd hh:mm:ss").toStdString());

  const auto size = this->getFileSize();
  if (size.has_value())
    infoList.emplace_back("Nr Bytes", to_string(size));

  return infoList;
}

std::optional<int64_t> FileSource::getFileSize() const
{
  if (!this->isFileOpened)
    return {};

  try
  {
    const auto size = std::filesystem::file_size(this->filePathForAccess);
    return static_cast<int64_t>(size);
  }
  catch (const std::filesystem::filesystem_error &)
  {
    return {};
  }
}

std::string FileSource::getAbsoluteFilePath() const
{
  return this->isFileOpened ? pathToUtf8String(this->fullFilePath) : "";
}

QString FileSource::getAbsoluteFilePathQString() const
{
  return this->isFileOpened ? pathToQString(this->fullFilePath) : QString();
}

bool FileSource::getAndResetFileChangedFlag()
{
  bool b            = this->fileChanged;
  this->fileChanged = false;
  return b;
}

void FileSource::fileSystemWatcherFileChanged(const QString &)
{
  this->fileChanged = true;

  // QFileSystemWatcher can drop the watched path after a change notification.
  this->updateFileWatchSetting();

  this->syncSlowLoadCacheWithSource();
}

void FileSource::updateFileWatchSetting()
{
  // Install a file watcher if file watching is active in the settings.
  // The addPath/removePath functions will do nothing if called twice for the same file.
  QSettings settings;
  if (settings.value("WatchFiles", true).toBool())
    fileWatcher.addPath(pathToQString(this->fullFilePath));
  else
    fileWatcher.removePath(pathToQString(this->fullFilePath));
}

void FileSource::clearFileCache()
{
  if (!this->isFileOpened)
    return;

#ifdef Q_OS_WIN
  // Currently, we only support this on windows. But this is only used in performance testing.
  // We will close the QFile, open it using the FILE_FLAG_NO_BUFFERING flags, close it and reopen
  // the QFile. Suggested:
  // http://stackoverflow.com/questions/478340/clear-file-cache-to-repeat-performance-testing
  QMutexLocker locker(&this->readMutex);
  this->srcFile.close();

  const auto accessFile = this->activeReadPath.wstring();
  HANDLE     hFile =
      CreateFile(accessFile.c_str(), GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_FLAG_NO_BUFFERING, NULL);
  if (hFile != INVALID_HANDLE_VALUE)
    CloseHandle(hFile);

  QString qstr = pathToQFileQString(this->activeReadPath);
  this->srcFile.setFileName(qstr);
  this->srcFile.open(QIODevice::ReadOnly);
#endif
}

void FileSource::loadSlowLoadCacheSettings()
{
  QSettings settings;
  settings.beginGroup(QString::fromLatin1(SLOW_LOAD_CACHE_GROUP));
  this->slowLoadCacheEnabled      = settings.value("Enabled", false).toBool();
  this->slowLoadCacheBasePath     = settings.value("Path", "").toString();
  this->slowLoadCacheDecisionMade = false;
  this->slowLoadMeasuredBytes     = 0;
  this->slowLoadMeasuredMs        = 0;
  settings.endGroup();

  if (this->slowLoadCacheBasePath.trimmed().isEmpty())
    this->slowLoadCacheEnabled = false;
}

void FileSource::cleanupSlowLoadCacheDirectory()
{
  if (!this->slowLoadCacheEnabled)
    return;

  QSettings settings;
  settings.beginGroup(QString::fromLatin1(SLOW_LOAD_CACHE_GROUP));

  const auto nowUtc      = QDateTime::currentDateTimeUtc();
  const auto lastCleanup = settings.value("LastCleanupUtc").toDateTime();
  if (lastCleanup.isValid() && lastCleanup.msecsTo(nowUtc) < SLOW_LOAD_CACHE_CLEANUP_INTERVAL_MS)
  {
    settings.endGroup();
    return;
  }

  const auto cacheRootPath = getSlowLoadCacheRootPath(this->slowLoadCacheBasePath);
  if (!cacheRootPath.isEmpty())
  {
    QDir cacheRoot(cacheRootPath);
    if (cacheRoot.exists())
      cacheRoot.removeRecursively();

    QDir().mkpath(cacheRootPath);
  }

  settings.setValue("LastCleanupUtc", nowUtc);
  settings.endGroup();
}

void FileSource::tryUseSlowLoadCache(int64_t bytesRead, qint64 elapsedMs)
{
  if (!this->slowLoadCacheEnabled || this->slowLoadCacheDecisionMade || bytesRead <= 0)
    return;

  if (elapsedMs <= 0)
    elapsedMs = 1;

  this->slowLoadMeasuredBytes += bytesRead;
  this->slowLoadMeasuredMs += elapsedMs;

  if (this->slowLoadMeasuredBytes < SLOW_LOAD_CACHE_MIN_SAMPLE_BYTES)
    return;

  this->slowLoadCacheDecisionMade = true;

  const auto measuredSpeed = (this->slowLoadMeasuredBytes * 1000ll) / this->slowLoadMeasuredMs;
  if (measuredSpeed < SLOW_LOAD_CACHE_MIN_SPEED_BYTES_PER_SEC)
    this->createAndActivateSlowLoadCache();
}

bool FileSource::tryActivateExistingSlowLoadCache()
{
  if (!this->slowLoadCacheEnabled)
    return false;

  const auto cacheRootPath = getSlowLoadCacheRootPath(this->slowLoadCacheBasePath);
  if (cacheRootPath.isEmpty())
    return false;

  const auto cacheFilePath = QDir(cacheRootPath).filePath(createSlowLoadCacheFileName(this->fullFilePath));
  const auto cacheNativePath = makeAbsolutePath(qStringToPath(cacheFilePath));
  const auto cacheAccessPath = getPathForFileAccess(cacheNativePath);

  if (!areCacheAndSourceMatching(this->filePathForAccess, cacheAccessPath))
    return false;

  this->slowLoadCacheDecisionMade = true;
  return this->switchReadSource(cacheAccessPath);
}

bool FileSource::createAndActivateSlowLoadCache()
{
  if (!this->slowLoadCacheEnabled)
    return false;

  const auto cacheRootPath = getSlowLoadCacheRootPath(this->slowLoadCacheBasePath);
  if (cacheRootPath.isEmpty())
    return false;

  QDir().mkpath(cacheRootPath);

  const auto cacheFilePath = QDir(cacheRootPath).filePath(createSlowLoadCacheFileName(this->fullFilePath));
  const auto cacheNativePath = makeAbsolutePath(qStringToPath(cacheFilePath));
  const auto cacheAccessPath = getPathForFileAccess(cacheNativePath);

  try
  {
    if (!areCacheAndSourceMatching(this->filePathForAccess, cacheAccessPath))
    {
      std::error_code errorCode;
      std::filesystem::remove(cacheAccessPath, errorCode);

      if (!std::filesystem::copy_file(this->filePathForAccess,
                                      cacheAccessPath,
                                      std::filesystem::copy_options::overwrite_existing,
                                      errorCode))
        return false;
    }
  }
  catch (const std::filesystem::filesystem_error &)
  {
    return false;
  }

  return this->switchReadSource(cacheAccessPath);
}

bool FileSource::syncSlowLoadCacheWithSource()
{
  if (!this->slowLoadCacheEnabled)
    return false;

  const auto cacheRootPath = getSlowLoadCacheRootPath(this->slowLoadCacheBasePath);
  if (cacheRootPath.isEmpty())
    return false;

  const auto cacheFilePath = QDir(cacheRootPath).filePath(createSlowLoadCacheFileName(this->fullFilePath));
  const auto cacheNativePath = makeAbsolutePath(qStringToPath(cacheFilePath));
  const auto cacheAccessPath = getPathForFileAccess(cacheNativePath);

  if (!std::filesystem::exists(cacheAccessPath))
    return false;

  QMutexLocker locker(&this->readMutex);

  const auto wasReadingFromCache = (this->activeReadPath == cacheAccessPath);
  const auto oldPosition         = this->srcFile.pos();

  if (wasReadingFromCache)
    this->srcFile.close();

  try
  {
    std::error_code errorCode;
    std::filesystem::remove(cacheAccessPath, errorCode);

    if (!std::filesystem::copy_file(this->filePathForAccess,
                                    cacheAccessPath,
                                    std::filesystem::copy_options::overwrite_existing,
                                    errorCode))
    {
      if (wasReadingFromCache)
      {
        this->srcFile.setFileName(pathToQFileQString(this->activeReadPath));
        this->isFileOpened = this->srcFile.open(QIODevice::ReadOnly);
        if (this->isFileOpened && oldPosition >= 0)
          this->srcFile.seek(oldPosition);
      }
      return false;
    }
  }
  catch (const std::filesystem::filesystem_error &)
  {
    if (wasReadingFromCache)
    {
      this->srcFile.setFileName(pathToQFileQString(this->activeReadPath));
      this->isFileOpened = this->srcFile.open(QIODevice::ReadOnly);
      if (this->isFileOpened && oldPosition >= 0)
        this->srcFile.seek(oldPosition);
    }
    return false;
  }

  if (wasReadingFromCache)
  {
    this->srcFile.setFileName(pathToQFileQString(cacheAccessPath));
    this->isFileOpened = this->srcFile.open(QIODevice::ReadOnly);
    if (this->isFileOpened && oldPosition >= 0)
      this->srcFile.seek(oldPosition);
  }

  return true;
}

bool FileSource::switchReadSource(const std::filesystem::path &newReadPath)
{
  QMutexLocker locker(&this->readMutex);

  const auto newReadPathQStr = pathToQFileQString(newReadPath);
  if (newReadPathQStr.isEmpty())
    return false;

  const auto fallbackPath = this->activeReadPath;
  const auto oldPosition  = this->srcFile.pos();

  this->srcFile.close();
  this->srcFile.setFileName(newReadPathQStr);
  if (!this->srcFile.open(QIODevice::ReadOnly))
  {
    this->srcFile.setFileName(pathToQFileQString(fallbackPath));
    this->isFileOpened = this->srcFile.open(QIODevice::ReadOnly);
    if (this->isFileOpened && oldPosition >= 0)
      this->srcFile.seek(oldPosition);
    return false;
  }

  this->activeReadPath = newReadPath;
  this->isFileOpened   = true;
  if (oldPosition >= 0)
    this->srcFile.seek(oldPosition);
  return true;
}
