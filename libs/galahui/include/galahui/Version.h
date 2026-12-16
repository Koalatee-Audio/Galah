#pragma once

#include <string_view>

namespace galah::ui
{
/** Semantic version of the GalahUI library. Keep in sync with CMakeLists. */
inline constexpr int kVersionMajor = 0;
inline constexpr int kVersionMinor = 1;
inline constexpr int kVersionPatch = 0;

/** "0.1.0" - the UI library version. */
std::string_view VersionString();
} // namespace galah::ui
