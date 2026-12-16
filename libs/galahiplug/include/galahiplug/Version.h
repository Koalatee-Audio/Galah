#pragma once

#include <string_view>

namespace galah::iplug
{
/** Semantic version of the GalahIPlug library. Keep in sync with CMakeLists. */
inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;
inline constexpr int kVersionPatch = 0;

/** "0.1.0" - the iPlug integration library version. */
std::string_view VersionString();
} // namespace galah::iplug
