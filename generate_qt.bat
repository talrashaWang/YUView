@echo off
setlocal EnableExtensions

pushd "%~dp0" >nul

set "QT_DEPLOY_EXE=c:\Qt\5.15.2\msvc2019_64\bin\windeployqt.exe"
set "BUILD_DIR=build\Desktop_Qt_5_15_2_MSVC2019_64bit-Release\YUViewApp"
set "SOURCE_EXE=%BUILD_DIR%\YUView.exe"
set "ARTIFACT_ROOT=artifacts"

if not exist "%QT_DEPLOY_EXE%" (
	echo windeployqt not found: %QT_DEPLOY_EXE%
	goto :error
)

if not exist "%SOURCE_EXE%" (
	echo Built executable not found: %SOURCE_EXE%
	goto :error
)

for /f %%I in ('git rev-parse --short HEAD 2^>nul') do set "GIT_SHORT_HASH=%%I"
if not defined GIT_SHORT_HASH (
	echo Failed to resolve git short hash. Run this script from a git checkout.
	goto :error
)

set "DEPLOY_DIR=%ARTIFACT_ROOT%\YUView-%GIT_SHORT_HASH%"
set "ZIP_FILE=%ARTIFACT_ROOT%\YUView-Win-%GIT_SHORT_HASH%.zip"
set "VERSION_FILE=%DEPLOY_DIR%\versioninfo.txt"
set "GIT_LOG_FILE=%DEPLOY_DIR%\git-log.txt"
set "GIT_DIFF_FILE=%DEPLOY_DIR%\current-diff.patch"

if not exist "%ARTIFACT_ROOT%" mkdir "%ARTIFACT_ROOT%"
if exist "%DEPLOY_DIR%" rmdir /s /q "%DEPLOY_DIR%"
if exist "%ZIP_FILE%" del /f /q "%ZIP_FILE%"

mkdir "%DEPLOY_DIR%" || goto :error
copy /y "%SOURCE_EXE%" "%DEPLOY_DIR%\YUView.exe" >nul || goto :error

"%QT_DEPLOY_EXE%" --release --no-compiler-runtime "%DEPLOY_DIR%\YUView.exe"
if errorlevel 1 goto :error

call :copy_if_exists "LICENSE.GPL3" "%DEPLOY_DIR%"
call :copy_if_exists "openSSL\*.dll" "%DEPLOY_DIR%"

if exist "libde265.dll" (
	mkdir "%DEPLOY_DIR%\decoder" 2>nul
	call :copy_if_exists "libde265.dll" "%DEPLOY_DIR%\decoder"
	call :copy_if_exists "libde265License.txt" "%DEPLOY_DIR%\decoder"
)

git log --decorate --date=iso-strict --stat > "%GIT_LOG_FILE%"
if errorlevel 1 goto :error

git diff --binary HEAD > "%GIT_DIFF_FILE%"
if errorlevel 1 goto :error

call :run_versioning "%DEPLOY_DIR%" "%VERSION_FILE%"
if errorlevel 1 goto :error

powershell -NoProfile -ExecutionPolicy Bypass -Command "Compress-Archive -Path '%DEPLOY_DIR%' -DestinationPath '%ZIP_FILE%' -Force"
if errorlevel 1 goto :error

echo Export completed.
echo Package: %ZIP_FILE%
goto :done

:copy_if_exists
for %%F in (%~1) do (
	if exist "%%~fF" copy /y "%%~fF" "%~2" >nul
)
exit /b 0

:run_versioning
py -3 deployment\versioning.py -d "%~1" -o "%~2" >nul 2>nul
if not errorlevel 1 exit /b 0

python deployment\versioning.py -d "%~1" -o "%~2" >nul 2>nul
if not errorlevel 1 exit /b 0

powershell -NoProfile -ExecutionPolicy Bypass -File "deployment\versioning.ps1" -Directory "%~1" -Output "%~2" >nul
if not errorlevel 1 exit /b 0

echo Failed to generate versioninfo.txt.
exit /b 1

:error
echo Export failed.
popd >nul
exit /b 1

:done
popd >nul
exit /b 0