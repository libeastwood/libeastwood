/*
 * AdPlug - Replayer for many OPL2/OPL3 audio file formats.
 * Copyright (C) 1999 - 2005 Simon Peter <dn.tlp@gmx.net>, et al.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 * 
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 * 
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 * emuopl.cpp - Emulated OPL, by Simon Peter <dn.tlp@gmx.net>
 */

#include "eastwood/adl/emuopl.h"
#include "eastwood/adl/fmopl.h"

#include <memory>
#include <new>
#include <mutex>

namespace eastwood {
namespace {
// The C backend shares table ownership and a render accumulator between
// chips. Synchronize those operations once per batch.
std::mutex backendMutex;
}

CEmuopl::CEmuopl(int rate, bool bit16, bool usestereo)
  : use16bit(bit16), stereo(usestereo), opl{}, mixbuf0(nullptr), mixbuf1(nullptr),
    mixbufSamples(0)
{
  const std::lock_guard lock(backendMutex);
  using ChipOwner = std::unique_ptr<FM_OPL, decltype(&OPLDestroy)>;
  const auto createChip = [rate] {
    ChipOwner chip(OPLCreate(OPL_TYPE_YM3812, 3579545, rate), OPLDestroy);
    if (!chip)
      throw std::bad_alloc();
    return chip;
  };

  auto first = createChip();
  auto second = createChip();
  // Keep both chips owned locally until initialization has succeeded.
  OPLResetChip(first.get());
  OPLResetChip(second.get());
  opl[0] = first.release();
  opl[1] = second.release();
  currType = TYPE_DUAL_OPL2;
}

CEmuopl::~CEmuopl()
{
  const std::lock_guard lock(backendMutex);
  OPLDestroy(opl[0]);
  OPLDestroy(opl[1]);
  delete[] mixbuf0;
  delete[] mixbuf1;
}

namespace {

unsigned char toUnsigned8(short sample)
{
  return static_cast<unsigned char>((sample >> 8) ^ 0x80);
}

short mixMono(short left, short right)
{
  // Preserve the old per-channel rounding before adding the samples.
  return static_cast<short>((left >> 1) + (right >> 1));
}

template<class Sample, class Convert>
void writeMixedOutput(Sample *output, const short *left, const short *right,
                      std::size_t frames, bool stereo, Convert convert)
{
  if (stereo) {
    for (std::size_t i = 0; i < frames; ++i) {
      output[2 * i] = convert(left[i]);
      output[2 * i + 1] = convert(right[i]);
    }
  } else {
    for (std::size_t i = 0; i < frames; ++i)
      output[i] = convert(mixMono(left[i], right[i]));
  }
}

} // namespace

void CEmuopl::update(short *buf, int samples)
{
  if (samples <= 0 || (currType != TYPE_OPL2 && currType != TYPE_DUAL_OPL2))
    return;

  const std::lock_guard lock(backendMutex);
  const auto frames = static_cast<std::size_t>(samples);
  if (currType == TYPE_OPL2 && use16bit) {
    YM3812UpdateOne(opl[0], buf, samples);
    if (stereo) {
      // Expand backwards so the unread mono samples remain intact.
      for (std::size_t i = frames; i-- > 0;)
        buf[2 * i] = buf[2 * i + 1] = buf[i];
    }
    return;
  }

  if (mixbufSamples < samples) {
    auto left = std::make_unique_for_overwrite<short[]>(frames);
    auto right = std::make_unique_for_overwrite<short[]>(frames);
    delete[] mixbuf0;
    delete[] mixbuf1;
    mixbuf0 = left.release();
    mixbuf1 = right.release();
    mixbufSamples = samples;
  }

  YM3812UpdateOne(opl[0], mixbuf0, samples);
  if (currType == TYPE_DUAL_OPL2) {
    YM3812UpdateOne(opl[1], mixbuf1, samples);
    if (use16bit)
      writeMixedOutput(buf, mixbuf0, mixbuf1, frames, stereo,
                       [](short sample) { return sample; });
    else
      writeMixedOutput(reinterpret_cast<unsigned char*>(buf), mixbuf0, mixbuf1,
                       frames, stereo, toUnsigned8);
  } else {
    auto *output = reinterpret_cast<unsigned char*>(buf);
    for (std::size_t i = 0; i < frames; ++i) {
      const auto sample = toUnsigned8(mixbuf0[i]);
      if (stereo)
        output[2 * i] = output[2 * i + 1] = sample;
      else
        output[i] = sample;
    }
  }
}

void CEmuopl::write(int reg, int val)
{
  switch(currType){
  case TYPE_OPL2:
  case TYPE_DUAL_OPL2:
    OPLWrite(opl[currChip], 0, reg);
    OPLWrite(opl[currChip], 1, val);
    break;
  case TYPE_OPL3:	// unsupported
    break;
  }
}

void CEmuopl::init()
{
  OPLResetChip(opl[0]); OPLResetChip(opl[1]);
  currChip = 0;
}

void CEmuopl::settype(ChipType type)
{
  currType = type;
}

}
