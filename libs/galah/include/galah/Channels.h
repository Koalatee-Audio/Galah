#pragma once

namespace galah
{
/**
 * Highest channel count a port carries (mono or stereo). Node layouts are
 * derived by Compile() from the graph's external inputs and fixed-layout
 * converters; processors do not carry a per-node channel parameter.
 */
inline constexpr int kMaxChannels = 2;
} // namespace galah
