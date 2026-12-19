#pragma once

// Icon fonts used by Galah controls. Each font's complete glyph set lives in
// its own header; the consuming app loads the TTF under the name below.

#include "galahiplug/IconsFontaudio.h"
#include "galahiplug/IconsRemix.h"

namespace galah::iplug
{
// pGraphics->LoadFont(kRemixIconFont, "remixicon.ttf");
inline constexpr const char* kRemixIconFont = "RemixIcon";
// pGraphics->LoadFont(kFontaudioFont, "fontaudio.ttf");
inline constexpr const char* kFontaudioFont = "Fontaudio";
} // namespace galah::iplug
