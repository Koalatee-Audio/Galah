#pragma once

#include <cstring>

#include "galahiplug/Icons.h"

namespace galah::iplug
{
/**
 * Named glyphs a UI document can use for icon toggles. The document stores the
 * id (for example "phase" or "mono"), never raw font bytes, so validation and
 * the GalahStudio picker can list and check them.
 */
struct UiIconInfo
{
  const char* id;
  const char* glyph;
  const char* font;
};

inline constexpr UiIconInfo kUiIcons[] = {
  {"phase", kIconFauPhase, kFontaudioFont},
  {"power", kIconFauPowerswitch, kFontaudioFont},
  {"mono", kIconFauMono, kFontaudioFont},
  {"stereo", kIconFauStereo, kFontaudioFont},
  {"waveform", kIconFauWaveform, kFontaudioFont},
  {"mute", kIconFauMute, kFontaudioFont},
  {"loop", kIconFauLoop, kFontaudioFont},
  {"headphones", kIconFauHeadphones, kFontaudioFont},
  {"microphone", kIconFauMicrophone, kFontaudioFont},
  {"calibrate", kIconRiEqualizerLine, kRemixIconFont},
};

inline constexpr int UiIconCount()
{
  return static_cast<int>(sizeof(kUiIcons) / sizeof(kUiIcons[0]));
}

inline constexpr const char* UiIconIdAt(int index)
{
  return index >= 0 && index < UiIconCount() ? kUiIcons[index].id : nullptr;
}

inline const UiIconInfo* FindUiIcon(const char* id)
{
  if (id == nullptr || *id == '\0')
    return nullptr;

  for (const UiIconInfo& icon : kUiIcons)
  {
    if (std::strcmp(icon.id, id) == 0)
      return &icon;
  }

  return nullptr;
}

/** Default glyph ids used when an icon-toggle element leaves them empty. */
inline constexpr const char* kDefaultToggleIcon = "power";
} // namespace galah::iplug
