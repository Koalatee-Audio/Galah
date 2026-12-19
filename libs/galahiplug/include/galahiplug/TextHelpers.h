#pragma once

#include <algorithm>

#include "galahiplug/Theme.h"
#include "wdlstring.h"

namespace galah::iplug
{
/** Text-entry styling that matches the theme's input field. */
inline ::iplug::igraphics::IText WithTextEntryColors(const ::iplug::igraphics::IText& text,
                                                     const Theme& theme)
{
  return text.WithTEColors(theme.inputFill, theme.inputText);
}

/**
 * Largest UTF-8-safe prefix no longer than maxBytes. If the byte limit splits
 * a code point, back up to its leading byte rather than emitting invalid
 * UTF-8. The caller supplies a limit within the string's existing length.
 */
inline int Utf8PrefixBytes(const char* text, int maxBytes)
{
  if (text == nullptr)
    return 0;

  int length = std::max(0, maxBytes);

  while (length > 0 && (static_cast<unsigned char>(text[length]) & 0xC0u) == 0x80u)
    length--;

  return length;
}

/** Ellipsizes a label with "..." so it fits maxWidth. */
inline WDL_String FitText(::iplug::igraphics::IGraphics& g, const char* value,
                          const ::iplug::igraphics::IText& text, float maxWidth)
{
  WDL_String fitted(value != nullptr ? value : "");
  ::iplug::igraphics::IRECT measure(0.f, 0.f, 0.f, 0.f);

  if (maxWidth <= 0.f || g.MeasureText(text, fitted.Get(), measure) <= maxWidth)
    return fitted;

  int low = 0;
  int high = fitted.GetLength();
  WDL_String best("...");

  while (low <= high)
  {
    const int mid = (low + high) / 2;
    WDL_String trial;
    trial.Set(fitted.Get());
    trial.SetLen(Utf8PrefixBytes(fitted.Get(), mid));
    trial.Append("...");

    measure = ::iplug::igraphics::IRECT(0.f, 0.f, 0.f, 0.f);

    if (g.MeasureText(text, trial.Get(), measure) <= maxWidth)
    {
      best.Set(trial.Get());
      low = mid + 1;
    }
    else
    {
      high = mid - 1;
    }
  }

  return best;
}
} // namespace galah::iplug
