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

#include "PixelFormatRGB.h"

#include <regex>

// Activate this if you want to know when which buffer is loaded/converted to image and so on.
#define RGBPIXELFORMAT_DEBUG 0
#if RGBPIXELFORMAT_DEBUG && !NDEBUG
#include <QDebug>
#define DEBUG_RGB_FORMAT qDebug
#else
#define DEBUG_RGB_FORMAT(fmt, ...) ((void)0)
#endif

namespace video::rgb
{

PixelFormatRGB::PixelFormatRGB(unsigned     bitsPerSample,
                               DataLayout   dataLayout,
                               ChannelOrder channelOrder,
                               AlphaMode    alphaMode,
                               Endianness   endianness,
                               SampleType   sampleType)
    : bitsPerSample(bitsPerSample), dataLayout(dataLayout), channelOrder(channelOrder),
      alphaMode(alphaMode), endianness(endianness), sampleType(sampleType)
{
}

PixelFormatRGB::PixelFormatRGB(PredefinedPixelFormat predefinedPixelFormat, Endianness endianness)
    : bitsPerSample(8), endianness(endianness), predefinedPixelFormat(predefinedPixelFormat)
{
}

PixelFormatRGB::PixelFormatRGB(const std::string &name)
{
  if (name != "Unknown Pixel Format")
  {
    if (name == "RGB565" || name == "RGB565 LE")
    {
      *this = PixelFormatRGB(PredefinedPixelFormat::RGB565);
      return;
    }
    if (name == "RGB565 BE")
    {
      *this = PixelFormatRGB(PredefinedPixelFormat::RGB565, Endianness::Big);
      return;
    }

    static const std::regex expr(
        "^(A?[A-Z]{3}A?) ([0-9]{1,2})bit(?: (planar))?(?: (BE))?(?: (u32|float))?$");
    std::smatch match;
    if (!std::regex_match(name, match, expr))
      return;

    auto channelOrderString = match.str(1).substr(0, 3);
    if (match.str(1).size() == 4)
    {
      if (match.str(1).front() == 'A')
      {
        this->alphaMode    = AlphaMode::First;
        channelOrderString = match.str(1).substr(1, 3);
      }
      else if (match.str(1).back() == 'A')
      {
        this->alphaMode    = AlphaMode::Last;
        channelOrderString = match.str(1).substr(0, 3);
      }
    }

    if (auto order = ChannelOrderMapper.getValue(channelOrderString))
      this->channelOrder = *order;

    this->bitsPerSample = std::stoi(match.str(2), nullptr);
    if (!match.str(3).empty())
      this->dataLayout = DataLayout::Planar;
    if (!match.str(4).empty())
      this->endianness = Endianness::Big;
    if (auto sampleType = SampleTypeMapper.getValue(match.str(5)))
      this->sampleType = *sampleType;
  }
}

bool PixelFormatRGB::isValid() const
{
  if (this->predefinedPixelFormat)
    return true;
  if (this->sampleType == SampleType::Float32)
    return this->bitsPerSample == 32;
  if (this->sampleType == SampleType::UInt32)
    return this->bitsPerSample >= 1 && this->bitsPerSample <= 32;
  return this->bitsPerSample >= 8 && this->bitsPerSample <= 32;
}

unsigned PixelFormatRGB::nrChannels() const
{
  return this->alphaMode != AlphaMode::None ? 4 : 3;
}

bool PixelFormatRGB::hasAlpha() const
{
  return this->alphaMode != AlphaMode::None;
}

std::string PixelFormatRGB::getName() const
{
  if (!this->isValid())
    return "Unknown Pixel Format";

  if (this->predefinedPixelFormat == PredefinedPixelFormat::RGB565)
    return this->endianness == Endianness::Big ? "RGB565 BE" : "RGB565";

  std::string name;
  if (this->alphaMode == AlphaMode::First)
    name += "A";
  name += ChannelOrderMapper.getName(this->channelOrder);
  if (this->alphaMode == AlphaMode::Last)
    name += "A";

  name += " " + std::to_string(this->bitsPerSample) + "bit";
  if (this->dataLayout == DataLayout::Planar)
    name += " planar";
  if (this->bytesPerSample() > 1 && this->endianness == Endianness::Big)
    name += " BE";
  if (this->sampleType != SampleType::Integer)
    name += " " + std::string(SampleTypeMapper.getName(this->sampleType));

  return name;
}

std::size_t PixelFormatRGB::bytesPerSample() const
{
  if (this->sampleType == SampleType::UInt32 || this->sampleType == SampleType::Float32)
    return 4;
  return (this->bitsPerSample + 7) / 8;
}

/* Get the number of bytes for a frame with this RGB format and the given size
 */
std::size_t PixelFormatRGB::bytesPerFrame(Size frameSize) const
{
  if (this->predefinedPixelFormat == PredefinedPixelFormat::RGB565)
    return frameSize.isValid() ? std::size_t(frameSize.height) * std::size_t(frameSize.width) * 2
                               : 0;

  const auto bpsValid = this->bitsPerSample >= 8 && this->bitsPerSample <= 32;
  if (!bpsValid || !frameSize.isValid())
    return 0;

  auto numSamples = std::size_t(frameSize.height) * std::size_t(frameSize.width);
  auto nrBytes    = numSamples * this->nrChannels() * this->bytesPerSample();
  DEBUG_RGB_FORMAT("PixelFormatRGB::bytesPerFrame samples %d channels %d bytes %d",
                   int(numSamples),
                   this->nrChannels(),
                   nrBytes);
  return nrBytes;
}

int PixelFormatRGB::getChannelPosition(Channel channel) const
{
  if (channel == Channel::Alpha)
  {
    switch (this->alphaMode)
    {
    case AlphaMode::First:
      return 0;
    case AlphaMode::Last:
      return 3;
    default:
      return -1;
    }
  }

  auto rgbIdx = 0;
  if (channel == Channel::Red)
  {
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::RBG)
      rgbIdx = 0;
    if (this->channelOrder == ChannelOrder::GRB || this->channelOrder == ChannelOrder::BRG)
      rgbIdx = 1;
    if (this->channelOrder == ChannelOrder::GBR || this->channelOrder == ChannelOrder::BGR)
      rgbIdx = 2;
  }
  else if (channel == Channel::Green)
  {
    if (this->channelOrder == ChannelOrder::GRB || this->channelOrder == ChannelOrder::GBR)
      rgbIdx = 0;
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::BGR)
      rgbIdx = 1;
    if (this->channelOrder == ChannelOrder::RBG || this->channelOrder == ChannelOrder::BRG)
      rgbIdx = 2;
  }
  else if (channel == Channel::Blue)
  {
    if (this->channelOrder == ChannelOrder::BGR || this->channelOrder == ChannelOrder::BRG)
      rgbIdx = 0;
    if (this->channelOrder == ChannelOrder::RBG || this->channelOrder == ChannelOrder::GBR)
      rgbIdx = 1;
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::GRB)
      rgbIdx = 2;
  }

  if (this->alphaMode == AlphaMode::First)
    return rgbIdx + 1;
  return rgbIdx;
}

Channel PixelFormatRGB::getChannelAtPosition(int position) const
{
  if (this->hasAlpha())
  {
    if (position == 0 && this->alphaMode == AlphaMode::First)
      return Channel::Alpha;
    if (position == 3 && this->alphaMode == AlphaMode::Last)
      return Channel::Alpha;

    if (this->alphaMode == AlphaMode::First)
      position--;
  }

  if (position == 0)
  {
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::RBG)
      return Channel::Red;
    if (this->channelOrder == ChannelOrder::GRB || this->channelOrder == ChannelOrder::GBR)
      return Channel::Green;
    if (this->channelOrder == ChannelOrder::BGR || this->channelOrder == ChannelOrder::BRG)
      return Channel::Blue;
  }
  else if (position == 1)
  {
    if (this->channelOrder == ChannelOrder::GRB || this->channelOrder == ChannelOrder::BRG)
      return Channel::Red;
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::BGR)
      return Channel::Green;
    if (this->channelOrder == ChannelOrder::RBG || this->channelOrder == ChannelOrder::GBR)
      return Channel::Blue;
  }
  else if (position == 2)
  {
    if (this->channelOrder == ChannelOrder::GBR || this->channelOrder == ChannelOrder::BGR)
      return Channel::Red;
    if (this->channelOrder == ChannelOrder::RBG || this->channelOrder == ChannelOrder::BRG)
      return Channel::Green;
    if (this->channelOrder == ChannelOrder::RGB || this->channelOrder == ChannelOrder::GRB)
      return Channel::Blue;
  }

  throw std::invalid_argument("Invalid argument for channel position");
}

} // namespace video::rgb
