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

#include "ConversionRGB.h"

#include <cmath>
#include <cstring>
#include <limits>

#include <video/LimitedRangeToFullRange.h>

namespace video::rgb
{

namespace
{

template <int bitDepth>
using UintValueType =
  typename std::conditional_t<bitDepth == 8,
                              uint8_t *,
                              std::conditional_t<bitDepth == 16, uint16_t *, uint32_t *>>;

struct FloatMappingRange
{
  double min{0.0};
  double max{255.0};
};

template <int bitDepth, typename T> T swapBytesEndianess(const T &val)
{
  if (bitDepth <= 8)
    return val;
  if (bitDepth <= 16)
    return ((val & 0xff) << 8) | ((val & 0xff00) >> 8);
  if (bitDepth <= 32)
    return ((val & 0xff) << 24) | ((val & 0xff00) << 8) | ((val & 0xff0000) >> 8) |
           ((val & 0xff000000) >> 24);
};

inline int applyGamma8Bit(const int value, const double gamma)
{
  if (gamma == 1.0)
    return value;
  if (value <= 0)
    return 0;
  if (value >= 255)
    return 255;

  return int(std::pow(double(value) / 255.0, gamma) * 255.0);
}

template <int bitDepth> double readRawSampleAsDouble(const UintValueType<bitDepth> sourceData,
                                                     const PixelFormatRGB &        srcPixelFormat)
{
  if (srcPixelFormat.getSampleType() == SampleType::Float32)
  {
    if constexpr (bitDepth != 32)
      throw std::invalid_argument("Float RGB input is only supported for 32-bit storage.");

    if constexpr (bitDepth == 32)
    {
      uint32_t rawValue = sourceData[0];
      if (srcPixelFormat.getEndianess() == Endianness::Big)
        rawValue = swapBytesEndianess<bitDepth>(rawValue);

      float floatValue;
      std::memcpy(&floatValue, &rawValue, sizeof(floatValue));
      return floatValue;
    }
  }

  auto value = static_cast<uint64_t>(sourceData[0]);
  if (bitDepth > 8 && srcPixelFormat.getEndianess() == Endianness::Big)
    value = swapBytesEndianess<bitDepth>(value);
  return static_cast<double>(value);
}

int getOffsetToFirstByteOfComponent(const Channel         channel,
                                    const PixelFormatRGB &pixelFormat,
                                    const Size            frameSize);

template <int bitDepth>
FloatMappingRange determineFloatMappingRange(const QByteArray &    sourceBuffer,
                                             const PixelFormatRGB &srcPixelFormat,
                                             const Size            frameSize,
                                             const bool            outputHasAlpha,
                                             const bool            autoScaleFloat,
                                             const double          floatMap0,
                                             const double          floatMap255)
{
  if (!autoScaleFloat)
    return {floatMap0, floatMap255};

  const auto offsetToNextValue =
      srcPixelFormat.getDataLayout() == DataLayout::Planar ? 1 : srcPixelFormat.nrChannels();
  using InValueType = UintValueType<bitDepth>;

  const auto rawData = (InValueType)sourceBuffer.data();
  auto       srcR    = rawData + getOffsetToFirstByteOfComponent(Channel::Red, srcPixelFormat, frameSize);
  auto       srcG    = rawData + getOffsetToFirstByteOfComponent(Channel::Green, srcPixelFormat, frameSize);
  auto       srcB    = rawData + getOffsetToFirstByteOfComponent(Channel::Blue, srcPixelFormat, frameSize);

  InValueType srcA = nullptr;
  if (outputHasAlpha && srcPixelFormat.hasAlpha())
  {
    auto offsetA = srcPixelFormat.getChannelPosition(Channel::Alpha);
    if (srcPixelFormat.getDataLayout() == DataLayout::Planar)
      offsetA *= frameSize.width * frameSize.height;
    srcA = rawData + offsetA;
  }

  double minValue = std::numeric_limits<double>::max();
  double maxValue = std::numeric_limits<double>::lowest();

  for (unsigned i = 0; i < frameSize.width * frameSize.height; ++i)
  {
    InValueType srcComponents[3] = {srcR, srcG, srcB};
    for (auto src : srcComponents)
    {
      const auto value = readRawSampleAsDouble<bitDepth>(src, srcPixelFormat);
      minValue         = std::min(minValue, value);
      maxValue         = std::max(maxValue, value);
    }
    if (srcA)
    {
      const auto value = readRawSampleAsDouble<bitDepth>(srcA, srcPixelFormat);
      minValue         = std::min(minValue, value);
      maxValue         = std::max(maxValue, value);
      srcA += offsetToNextValue;
    }

    srcR += offsetToNextValue;
    srcG += offsetToNextValue;
    srcB += offsetToNextValue;
  }

  if (minValue == std::numeric_limits<double>::max() || maxValue == std::numeric_limits<double>::lowest())
    return {0.0, 255.0};
  return {minValue, maxValue};
}

inline int mapFloatTo8Bit(const double value, const FloatMappingRange &mappingRange)
{
  if (mappingRange.max == mappingRange.min)
    return value >= mappingRange.max ? 255 : 0;

  const auto normalized = ((value - mappingRange.min) * 255.0) / (mappingRange.max - mappingRange.min);
  return functions::clip(static_cast<int>(std::lround(normalized)), 0, 255);
}

int getOffsetToFirstByteOfComponent(const Channel         channel,
                                    const PixelFormatRGB &pixelFormat,
                                    const Size            frameSize)
{
  auto offset = pixelFormat.getChannelPosition(channel);
  if (pixelFormat.getDataLayout() == DataLayout::Planar)
    offset *= frameSize.width * frameSize.height;
  return offset;
}

// Convert the input format to the output RGBA format. Apply inversion, scaling,
// limited range conversion and alpha multiplication. The input can be any supported
// format. The output is always 8 bit ARGB little endian.
template <int bitDepth>
void convertRGBToARGB(const QByteArray     &sourceBuffer,
                      const PixelFormatRGB &srcPixelFormat,
                      unsigned char        *targetBuffer,
                      const Size            frameSize,
                      const bool            componentInvert[4],
                      const double          componentScale[4],
                      const double          gamma,
                      const bool            limitedRange,
                      const bool            outputHasAlpha,
                      const bool            premultiplyAlpha,
                      const bool            autoScaleFloat,
                      const double          floatMap0,
                      const double          floatMap255)
{
  const int  rightShift = bitDepth == 8 ? 0 : (srcPixelFormat.getBitsPerSample() - 8);
  const auto offsetToNextValue =
    srcPixelFormat.getDataLayout() == DataLayout::Planar ? 1 : srcPixelFormat.nrChannels();

  using InValueType   = UintValueType<bitDepth>;
  const auto setAlpha = outputHasAlpha && srcPixelFormat.hasAlpha();
  const auto floatMappingRange = determineFloatMappingRange<bitDepth>(sourceBuffer,
                                                                      srcPixelFormat,
                                                                      frameSize,
                                                                      outputHasAlpha,
                                                                      autoScaleFloat,
                                                                      floatMap0,
                                                                      floatMap255);

  const auto rawData = (InValueType)sourceBuffer.data();

  auto srcR = rawData + getOffsetToFirstByteOfComponent(Channel::Red, srcPixelFormat, frameSize);
  auto srcG = rawData + getOffsetToFirstByteOfComponent(Channel::Green, srcPixelFormat, frameSize);
  auto srcB = rawData + getOffsetToFirstByteOfComponent(Channel::Blue, srcPixelFormat, frameSize);

  InValueType srcA = nullptr;
  if (setAlpha)
  {
    auto offsetA = srcPixelFormat.getChannelPosition(Channel::Alpha);
    if (srcPixelFormat.getDataLayout() == DataLayout::Planar)
      offsetA *= frameSize.width * frameSize.height;
    srcA = ((InValueType)sourceBuffer.data()) + offsetA;
  }

  for (unsigned i = 0; i < frameSize.width * frameSize.height; i++)
  {
    auto convertValue =
      [&srcPixelFormat, &rightShift, &floatMappingRange](const InValueType sourceData,
                                                         const double      scale,
                                                         const bool        invert)
    {
      int value = 0;
      if (srcPixelFormat.getSampleType() == SampleType::Float32)
      {
        value = mapFloatTo8Bit(readRawSampleAsDouble<bitDepth>(sourceData, srcPixelFormat),
                               floatMappingRange);
        value = functions::clip(static_cast<int>(std::lround(value * scale)), 0, 255);
      }
      else
      {
        auto rawValue = readRawSampleAsDouble<bitDepth>(sourceData, srcPixelFormat);
        value = functions::clip(
            static_cast<int>(std::lround((rawValue * scale) / static_cast<double>(uint64_t(1) << rightShift))),
            0,
            255);
      }
      if (invert)
        value = 255 - value;
      return value;
    };

    auto valR = convertValue(srcR, componentScale[0], componentInvert[0]);
    auto valG = convertValue(srcG, componentScale[1], componentInvert[1]);
    auto valB = convertValue(srcB, componentScale[2], componentInvert[2]);

    if (limitedRange)
    {
      valR = LimitedRangeToFullRange.at(valR);
      valG = LimitedRangeToFullRange.at(valG);
      valB = LimitedRangeToFullRange.at(valB);
      // No limited range for alpha
    }

    valR = applyGamma8Bit(valR, gamma);
    valG = applyGamma8Bit(valG, gamma);
    valB = applyGamma8Bit(valB, gamma);

    int valA = 255;
    if (setAlpha)
    {
      valA = convertValue(srcA, componentScale[3], componentInvert[3]);
      srcA += offsetToNextValue;

      if (premultiplyAlpha)
      {
        valR = ((valR * 255) * valA) / (255 * 255);
        valG = ((valG * 255) * valA) / (255 * 255);
        valB = ((valB * 255) * valA) / (255 * 255);
      }
    }

    srcR += offsetToNextValue;
    srcG += offsetToNextValue;
    srcB += offsetToNextValue;

    targetBuffer[0] = valB;
    targetBuffer[1] = valG;
    targetBuffer[2] = valR;
    targetBuffer[3] = valA;

    targetBuffer += 4;
  }
}

// Convert one single plane of the input format to RGBA. This is used to visualize the individual
// components.
template <int bitDepth>
void convertRGBPlaneToARGB(const QByteArray     &sourceBuffer,
                           const PixelFormatRGB &srcPixelFormat,
                           unsigned char        *targetBuffer,
                           const Size            frameSize,
                           const Channel         displayChannel,
                           const double          scale,
                           const double          gamma,
                           const bool            invert,
                           const bool            limitedRange,
                           const bool            autoScaleFloat,
                           const double          floatMap0,
                           const double          floatMap255)
{
  const auto shiftTo8Bit = srcPixelFormat.getBitsPerSample() - 8;
  const auto offsetToNextValue =
    srcPixelFormat.getDataLayout() == DataLayout::Planar ? 1 : srcPixelFormat.nrChannels();

  using InValueType = UintValueType<bitDepth>;

  auto       src                    = (InValueType)sourceBuffer.data();
  const auto displayComponentOffset = srcPixelFormat.getChannelPosition(displayChannel);
  if (srcPixelFormat.getDataLayout() == DataLayout::Planar)
    src += displayComponentOffset * frameSize.width * frameSize.height;
  else
    src += displayComponentOffset;

  const auto floatMappingRange = [&]() -> FloatMappingRange
  {
    if (!autoScaleFloat)
      return {floatMap0, floatMap255};

    double minValue = std::numeric_limits<double>::max();
    double maxValue = std::numeric_limits<double>::lowest();
    auto   srcScan  = src;
    for (size_t i = 0; i < frameSize.width * frameSize.height; ++i)
    {
      const auto value = readRawSampleAsDouble<bitDepth>(srcScan, srcPixelFormat);
      minValue         = std::min(minValue, value);
      maxValue         = std::max(maxValue, value);
      srcScan += offsetToNextValue;
    }
    return {minValue, maxValue};
  }();

  for (size_t i = 0; i < frameSize.width * frameSize.height; i++)
  {
    int val = 0;
    if (srcPixelFormat.getSampleType() == SampleType::Float32)
    {
      val = mapFloatTo8Bit(readRawSampleAsDouble<bitDepth>(src, srcPixelFormat), floatMappingRange);
      val = functions::clip(static_cast<int>(std::lround(val * scale)), 0, 255);
    }
    else
    {
      const auto rawValue = readRawSampleAsDouble<bitDepth>(src, srcPixelFormat);
      val = functions::clip(
          static_cast<int>(std::lround((rawValue * scale) / static_cast<double>(uint64_t(1) << shiftTo8Bit))),
          0,
          255);
    }
    if (invert)
      val = 255 - val;
    if (limitedRange)
      val = LimitedRangeToFullRange.at(val);
    val = applyGamma8Bit(val, gamma);

    targetBuffer[0] = val;
    targetBuffer[1] = val;
    targetBuffer[2] = val;
    targetBuffer[3] = 255;

    src += offsetToNextValue;
    targetBuffer += 4;
  }
}

template <int bitDepth>
rgba_t getPixelValue(const QByteArray     &sourceBuffer,
                     const PixelFormatRGB &srcPixelFormat,
                     const Size            frameSize,
                     const QPoint         &pixelPos)
{
  const auto offsetToNextValue =
    srcPixelFormat.getDataLayout() == DataLayout::Planar ? 1 : srcPixelFormat.nrChannels();
  const auto offsetPixelPos = frameSize.width * pixelPos.y() + pixelPos.x();

  using InValueType = UintValueType<bitDepth>;

  const auto rawData  = (InValueType)sourceBuffer.data();
  auto       srcPixel = rawData + offsetPixelPos * offsetToNextValue;

  rgba_t value{};
  for (auto channel : {Channel::Red, Channel::Green, Channel::Blue, Channel::Alpha})
  {
    if (channel == Channel::Alpha && !srcPixelFormat.hasAlpha())
      continue;

    const auto offset = getOffsetToFirstByteOfComponent(channel, srcPixelFormat, frameSize);

    auto src = srcPixel + offset;
    auto val = (unsigned)src[0];
    if (bitDepth > 8 && srcPixelFormat.getEndianess() == Endianness::Big)
      val = swapBytesEndianess<bitDepth>(val);
    value[channel] = val;
  }

  return value;
}

template <int bitDepth>
double getPixelComponentValue(const QByteArray     &sourceBuffer,
                              const PixelFormatRGB &srcPixelFormat,
                              const Size            frameSize,
                              const QPoint         &pixelPos,
                              const Channel         channel)
{
  if (channel == Channel::Alpha && !srcPixelFormat.hasAlpha())
    return 0.0;

  const auto offsetToNextValue =
    srcPixelFormat.getDataLayout() == DataLayout::Planar ? 1 : srcPixelFormat.nrChannels();
  const auto offsetPixelPos = frameSize.width * pixelPos.y() + pixelPos.x();

  using InValueType = UintValueType<bitDepth>;

  const auto rawData  = (InValueType)sourceBuffer.data();
  auto       srcPixel = rawData + offsetPixelPos * offsetToNextValue;
  const auto offset   = getOffsetToFirstByteOfComponent(channel, srcPixelFormat, frameSize);

  return readRawSampleAsDouble<bitDepth>(srcPixel + offset, srcPixelFormat);
}

} // namespace

void convertInputRGBToARGB(const QByteArray     &sourceBuffer,
                           const PixelFormatRGB &srcPixelFormat,
                           unsigned char        *targetBuffer,
                           const Size            frameSize,
                           const bool            componentInvert[4],
                           const double          componentScale[4],
                           const double          gamma,
                           const bool            limitedRange,
                           const bool            outputHasAlpha,
                           const bool            premultiplyAlpha,
                           const bool            autoScaleFloat,
                           const double          floatMap0,
                           const double          floatMap255)
{
  const auto bitsPerSample = srcPixelFormat.getBitsPerSample();
  if ((srcPixelFormat.getSampleType() != SampleType::UInt32 && (bitsPerSample < 8 || bitsPerSample > 32)) ||
      (srcPixelFormat.getSampleType() == SampleType::UInt32 && (bitsPerSample < 1 || bitsPerSample > 32)))
    throw std::invalid_argument("Invalid bit depth in pixel format for conversion");
  if (srcPixelFormat.getSampleType() == SampleType::Float32 && bitsPerSample != 32)
    throw std::invalid_argument("Float RGB input is only supported for 32-bit storage");

  if (bitsPerSample == 8)
    convertRGBToARGB<8>(sourceBuffer,
                        srcPixelFormat,
                        targetBuffer,
                        frameSize,
                        componentInvert,
                        componentScale,
                        gamma,
                        limitedRange,
                        outputHasAlpha,
                        premultiplyAlpha,
                        autoScaleFloat,
                        floatMap0,
                        floatMap255);
  else if (bitsPerSample <= 16)
    convertRGBToARGB<16>(sourceBuffer,
                         srcPixelFormat,
                         targetBuffer,
                         frameSize,
                         componentInvert,
                         componentScale,
                         gamma,
                         limitedRange,
                         outputHasAlpha,
                         premultiplyAlpha,
                         autoScaleFloat,
                         floatMap0,
                         floatMap255);
  else
    convertRGBToARGB<32>(sourceBuffer,
                         srcPixelFormat,
                         targetBuffer,
                         frameSize,
                         componentInvert,
                         componentScale,
                         gamma,
                         limitedRange,
                         outputHasAlpha,
                         premultiplyAlpha,
                         autoScaleFloat,
                         floatMap0,
                         floatMap255);
}

void convertSinglePlaneOfRGBToGreyscaleARGB(const QByteArray     &sourceBuffer,
                                            const PixelFormatRGB &srcPixelFormat,
                                            unsigned char        *targetBuffer,
                                            const Size            frameSize,
                                            const Channel         displayChannel,
                                            const double          scale,
                                            const double          gamma,
                                            const bool            invert,
                                            const bool            limitedRange,
                                            const bool            autoScaleFloat,
                                            const double          floatMap0,
                                            const double          floatMap255)
{
  const auto bitsPerSample = srcPixelFormat.getBitsPerSample();
  if ((srcPixelFormat.getSampleType() != SampleType::UInt32 && (bitsPerSample < 8 || bitsPerSample > 32)) ||
      (srcPixelFormat.getSampleType() == SampleType::UInt32 && (bitsPerSample < 1 || bitsPerSample > 32)))
    throw std::invalid_argument("Invalid bit depth in pixel format for conversion");
  if (srcPixelFormat.getSampleType() == SampleType::Float32 && bitsPerSample != 32)
    throw std::invalid_argument("Float RGB input is only supported for 32-bit storage");

  if (bitsPerSample == 8)
    convertRGBPlaneToARGB<8>(sourceBuffer,
                             srcPixelFormat,
                             targetBuffer,
                             frameSize,
                             displayChannel,
                             scale,
                             gamma,
                             invert,
                             limitedRange,
                             autoScaleFloat,
                             floatMap0,
                             floatMap255);
  else if (bitsPerSample <= 16)
    convertRGBPlaneToARGB<16>(sourceBuffer,
                              srcPixelFormat,
                              targetBuffer,
                              frameSize,
                              displayChannel,
                              scale,
                              gamma,
                              invert,
                              limitedRange,
                              autoScaleFloat,
                              floatMap0,
                              floatMap255);
  else
    convertRGBPlaneToARGB<32>(sourceBuffer,
                              srcPixelFormat,
                              targetBuffer,
                              frameSize,
                              displayChannel,
                              scale,
                              gamma,
                              invert,
                              limitedRange,
                              autoScaleFloat,
                              floatMap0,
                              floatMap255);
}

rgba_t getPixelValueFromBuffer(const QByteArray     &sourceBuffer,
                               const PixelFormatRGB &srcPixelFormat,
                               const Size            frameSize,
                               const QPoint         &pixelPos)
{
  const auto bitsPerSample = srcPixelFormat.getBitsPerSample();
  if (bitsPerSample < 8 || bitsPerSample > 32)
    throw std::invalid_argument("Invalid bit depth in pixel format for conversion");

  if (bitsPerSample == 8)
    return getPixelValue<8>(sourceBuffer, srcPixelFormat, frameSize, pixelPos);
  else if (bitsPerSample <= 16)
    return getPixelValue<16>(sourceBuffer, srcPixelFormat, frameSize, pixelPos);
  else
    return getPixelValue<32>(sourceBuffer, srcPixelFormat, frameSize, pixelPos);
}

double getPixelComponentValueFromBuffer(const QByteArray     &sourceBuffer,
                                        const PixelFormatRGB &srcPixelFormat,
                                        const Size            frameSize,
                                        const QPoint         &pixelPos,
                                        const Channel         channel)
{
  const auto bitsPerSample = srcPixelFormat.getBitsPerSample();
  if (bitsPerSample < 8 || bitsPerSample > 32)
    throw std::invalid_argument("Invalid bit depth in pixel format for conversion");

  if (srcPixelFormat.getSampleType() == SampleType::Float32 && bitsPerSample != 32)
    throw std::invalid_argument("Float RGB input is only supported for 32-bit storage");

  if (bitsPerSample == 8)
    return getPixelComponentValue<8>(sourceBuffer, srcPixelFormat, frameSize, pixelPos, channel);
  else if (bitsPerSample <= 16)
    return getPixelComponentValue<16>(sourceBuffer, srcPixelFormat, frameSize, pixelPos, channel);
  else
    return getPixelComponentValue<32>(sourceBuffer, srcPixelFormat, frameSize, pixelPos, channel);
}

} // namespace video::rgb
