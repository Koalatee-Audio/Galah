#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Tuner display for a pitch detector's frequency and optional level outputs:
 * shows the nearest note name, a centre-zero cents needle and an in-tune
 * indicator. Hosts feed it from graph output parameters on idle; it binds to
 * no host parameter directly.
 */
class TunerControl final : public ::iplug::igraphics::IControl
{
public:
  TunerControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
               const char* label = "")
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  {
    mIgnoreMouse = true;

    if (label != nullptr)
      mLabel.Set(label);
  }

  /** Updates the displayed pitch in Hz and optional linear signal level. */
  void SetPitch(double frequencyHz, double level)
  {
    const double frequency = std::isfinite(frequencyHz) && frequencyHz > 0.0 ? frequencyHz : 0.0;
    const double normalizedLevel = std::isfinite(level) ? std::max(0.0, level) : 0.0;

    if (std::abs(frequency - mFrequency) < 1e-4 &&
        std::abs(normalizedLevel - mLevel) < 1e-5)
      return;

    mFrequency = frequency;
    mLevel = normalizedLevel;
    SetDirty(false);
  }

  double Frequency() const { return mFrequency; }
  double Level() const { return mLevel; }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    if (mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    g.FillRoundRect(mTheme.panel, mRECT, 4.f, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 4.f, pBlend, 1.f);

    const float padding = std::min(mTheme.padding, std::min(mRECT.W(), mRECT.H()) * 0.12f);
    const IRECT inner = mRECT.GetPadded(-padding, -padding, -padding, -padding);

    if (inner.W() <= 2.f || inner.H() <= 2.f)
      return;

    const bool wide = inner.W() > inner.H() * 1.45f;
    const bool active = mFrequency > 0.0 && mLevel > 1e-6;
    std::string note = "--";
    double cents = 0.0;

    if (active)
    {
      const double midi = 69.0 + 12.0 * std::log2(mFrequency / 440.0);
      const int rounded = static_cast<int>(std::lround(midi));
      cents = std::clamp((midi - static_cast<double>(rounded)) * 100.0, -50.0, 50.0);
      static const char* const kNames[] = {"C",  "C#", "D",  "D#", "E",  "F",
                                           "F#", "G",  "G#", "A",  "A#", "B"};
      const int pitchClass = ((rounded % 12) + 12) % 12;
      const int octave = rounded / 12 - 1;
      note = std::string(kNames[pitchClass]) + std::to_string(octave);
    }

    const float noteSize = std::min(mTheme.textTitle, inner.H() * (wide ? 0.52f : 0.34f));
    const float smallSize = std::min(mTheme.textSmall, std::max(8.f, inner.H() * 0.18f));
    const IText noteText =
      IText(noteSize, EAlign::Center, active ? mTheme.text : mTheme.dimText)
        .WithFont(mTheme.fontDisplay);
    const IText smallText =
      IText(smallSize, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);

    IRECT noteArea;
    IRECT needleArea;
    IRECT headingArea;
    IRECT readoutArea;

    if (wide)
    {
      const IRECT left = inner.GetFromLeft(inner.W() * 0.38f);
      noteArea = left.GetReducedFromTop(mLabel.GetLength() > 0 ? smallSize + 4.f : 0.f);
      headingArea = left.GetFromTop(smallSize + 4.f);
      needleArea = inner.GetReducedFromLeft(left.W() + padding).GetReducedFromTop(smallSize + 4.f)
                     .GetReducedFromBottom(smallSize + 4.f);
      readoutArea = inner.GetReducedFromLeft(left.W() + padding).GetFromBottom(smallSize + 4.f);
    }
    else
    {
      const float noteHeight = inner.H() * 0.45f;
      headingArea = inner.GetFromTop(smallSize + 2.f);
      noteArea = inner.GetFromTop(noteHeight);
      const IRECT lower = inner.GetReducedFromTop(noteHeight);
      needleArea = lower.GetReducedFromTop(4.f).GetReducedFromBottom(smallSize + 2.f);
      readoutArea = lower.GetFromBottom(smallSize + 2.f);
    }

    if (mLabel.GetLength() > 0)
      g.DrawText(smallText, FitText(g, mLabel.Get(), smallText, headingArea.W()).Get(), headingArea,
                 pBlend);

    g.DrawText(noteText, FitText(g, note.c_str(), noteText, noteArea.W()).Get(), noteArea, pBlend);

    // Cents track with ticks and a centre reference line.
    const float centerX = needleArea.MW();
    const float trackLeft = needleArea.L + 4.f;
    const float trackRight = needleArea.R - 4.f;
    const float trackY = needleArea.MH();
    g.FillRoundRect(mTheme.panelBorder, IRECT(trackLeft, trackY - 1.5f, trackRight, trackY + 1.5f),
                    1.5f, pBlend);

    for (const float marker : {-50.f, -25.f, 0.f, 25.f, 50.f})
    {
      const float x = trackLeft + (trackRight - trackLeft) * (marker + 50.f) / 100.f;
      const float half = marker == 0.f ? 7.f : (std::abs(marker) == 25.f ? 4.f : 3.f);
      g.DrawLine(marker == 0.f ? mTheme.dimText : mTheme.panelBorder, x, trackY - half, x,
                 trackY + half, pBlend, marker == 0.f ? 1.5f : 1.f);
    }

    if (active)
    {
      const bool inTune = std::abs(cents) <= 5.0;
      const float needleX =
        centerX + static_cast<float>(cents / 50.0) * (trackRight - trackLeft) * 0.5f;
      const float indicatorHeight = std::min(needleArea.H() * 0.48f, smallSize * 1.4f);
      g.DrawLine(inTune ? mTheme.accent : mTheme.text, needleX, trackY - indicatorHeight, needleX,
                 trackY + indicatorHeight, pBlend, 2.5f);
      g.FillCircle(inTune ? mTheme.accent : mTheme.text, needleX, trackY, 2.5f, pBlend);

      char text[32];
      std::snprintf(text, sizeof(text), "%+d cents%s", static_cast<int>(std::lround(cents)),
                    inTune ? "  IN TUNE" : "");
      const IText readout = IText(smallSize, EAlign::Center, inTune ? mTheme.accent : mTheme.dimText)
                              .WithFont(mTheme.fontBody);
      g.DrawText(readout, FitText(g, text, readout, readoutArea.W()).Get(), readoutArea, pBlend);
    }
    else
    {
      const IText readout = IText(smallSize, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
      g.DrawText(readout, FitText(g, "NO SIGNAL", readout, readoutArea.W()).Get(), readoutArea,
                 pBlend);
    }
  }

private:
  const Theme& mTheme;
  WDL_String mLabel;
  double mFrequency = 0.0;
  double mLevel = 0.0;
};
} // namespace galah::iplug
