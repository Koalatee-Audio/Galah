#pragma once

namespace galah
{
/**
 * Channel layout of one audio port. The value is the channel count, so more
 * layouts can be added without changing callers that only need the count.
 */
enum class ChannelLayout : int
{
  Mono = 1,
  Stereo = 2,
};

/** Number of channels carried by a layout. */
inline constexpr int ChannelCount(ChannelLayout layout)
{
  return static_cast<int>(layout);
}

/** Lowercase name for diagnostics. */
inline constexpr const char* ChannelLayoutName(ChannelLayout layout)
{
  switch (layout)
  {
    case ChannelLayout::Mono: return "mono";
    case ChannelLayout::Stereo: return "stereo";
  }

  return "unknown";
}
} // namespace galah
