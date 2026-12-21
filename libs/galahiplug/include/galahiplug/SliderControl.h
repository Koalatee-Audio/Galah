#pragma once

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Horizontal parameter slider in the Galah control language: the parameter
 * label on the left and its display value on the right above a flat rounded
 * track, accent-filled up to a rounded thumb. Drag anywhere on the track.
 */
class SliderControl final : public ::iplug::igraphics::IControl
{
public:
  SliderControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const char* label,
                const Theme& theme)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  {
    mLabel.Set(label);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::IParam* pParam = GetParam(0);
    const double normalized =
      pParam != nullptr ? pParam->ToNormalized(pParam->Value()) : GetValue();

    const ::iplug::igraphics::IRECT textRow(mRECT.L, mRECT.T, mRECT.R, mRECT.T + 16.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near,
                                        mTheme.text)
                 .WithFont(mTheme.fontBody),
               mLabel.Get(), textRow, pBlend);

    if (pParam != nullptr)
    {
      WDL_String display;
      pParam->GetDisplay(display, true);
      g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Far,
                                          mTheme.dimText)
                   .WithFont(mTheme.fontBody),
                 display.Get(), textRow, pBlend);
    }

    const ::iplug::igraphics::IRECT track = TrackRect();
    g.FillRoundRect(mTheme.panelBorder, track, 2.f, pBlend);

    const float filled = track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));

    if (filled > 0.f)
      g.FillRoundRect(mTheme.accent,
                      ::iplug::igraphics::IRECT(track.L, track.T, track.L + filled, track.B),
                      2.f, pBlend);

    g.FillRoundRect(mTheme.text, ThumbRect(normalized), 2.f, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && !IsDisabled())
      SetFromMouse(x);

    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float, float, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && !IsDisabled())
      SetFromMouse(x);

    SetDirty(false);
  }

private:
  ::iplug::igraphics::IRECT TrackRect() const
  {
    // The label/value row takes the top, the track is centered in what is left.
    const float top = mRECT.T + 18.f;
    const float center = top + 0.5f * (mRECT.B - top);
    return ::iplug::igraphics::IRECT(mRECT.L, center - 2.f, mRECT.R, center + 2.f);
  }

  ::iplug::igraphics::IRECT ThumbRect(double normalized) const
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float position = track.L + track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));
    const float center = std::clamp(position, track.L + 5.f, track.R - 5.f);
    // Centered on the track and kept inside the control bounds.
    constexpr float kHalfHeight = 6.f;
    const float centerY =
      std::clamp(track.MH(), mRECT.T + kHalfHeight, mRECT.B - kHalfHeight);
    return ::iplug::igraphics::IRECT(center - 5.f, centerY - kHalfHeight, center + 5.f,
                                     centerY + kHalfHeight);
  }

  void SetFromMouse(float x)
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float position = std::clamp((x - track.L) / std::max(1.f, track.W()), 0.f, 1.f);
    SetValueFromUserInput(static_cast<double>(position));
  }

  const Theme& mTheme;
  WDL_String mLabel;
};
} // namespace galah::iplug
