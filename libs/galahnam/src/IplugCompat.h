#pragma once

// Compatibility shims for third-party DSP headers that were extracted from
// iPlug2 and still refer to its namespace. They need the names, not the
// framework: galahnam never includes iPlug2 itself.

namespace iplug
{
constexpr double PI = 3.1415926535897932384626433832795;
}

namespace dsp
{
constexpr int DEFAULT_BLOCK_SIZE = 1024;
}
