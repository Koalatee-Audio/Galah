#pragma once

#include <cstddef>

namespace galah
{
/**
 * Sample type used across the graph. Double keeps the offline matching and
 * NAM inference precision; a float build can become a CMake option later.
 */
using Sample = double;

/**
 * Non-owning view of planar audio: one pointer per channel, each pointing at
 * numFrames samples. The graph owns the storage; processors only read or write
 * through the view. Input blocks are read-only by contract.
 */
struct AudioBlock
{
  Sample** channels = nullptr;
  int numChannels = 0;
  int numFrames = 0;

  Sample* Channel(int index) const { return channels[index]; }
  bool IsValid() const { return channels != nullptr && numChannels > 0 && numFrames >= 0; }
};
} // namespace galah
