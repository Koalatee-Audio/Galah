#pragma once

#include <algorithm>
#include <cmath>

#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Parameter slider in the Galah control language: the parameter label and its
 * display value above a flat rounded track with an accent fill and thumb.
 * Styles are Default (horizontal), Vertical, Bipolar and Bipolar Vertical;
 * bipolar fills outward from the centre. Drag anywhere on the track.
 */
class SliderControl final : public ::iplug::igraphics::IControl
{
public:
  static constexpr int kDefaultStyle = 0;
  static constexpr int kVerticalStyle = 1;
  static constexpr int kBipolarStyle = 2;
  static constexpr int kBipolarVerticalStyle = 3;

  SliderControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const char* label,
                const Theme& theme, int style = kDefaultStyle)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mSliderStyle(style)
  {
    mLabel.Set(label);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::IParam* pParam = GetParam(0);
    const double normalized =
      pParam != nullptr ? pParam->ToNormalized(pParam->Value()) : GetValue();
    const ::iplug::igraphics::IText labelText(
      mTheme.textSmall, ::iplug::igraphics::EAlign::Near, mTheme.text);
    const ::iplug::igraphics::IText valueText(
      mTheme.textSmall, ::iplug::igraphics::EAlign::Far, mTheme.dimText);

    if (mSliderStyle == kVerticalStyle || mSliderStyle == kBipolarVerticalStyle)
    {
      const float textHeight = std::min(16.f, mRECT.H() * 0.25f);
      const ::iplug::igraphics::IRECT topRow(mRECT.L, mRECT.T, mRECT.R, mRECT.T + textHeight);
      const ::iplug::igraphics::IRECT bottomRow(mRECT.L, mRECT.B - textHeight, mRECT.R, mRECT.B);
      g.DrawText(labelText.WithFont(mTheme.fontBody), mLabel.Get(),
                 topRow.GetPadded(-mTheme.padding * 0.5f, 0.f, -mTheme.padding * 0.5f, 0.f),
                 pBlend);

      if (pParam != nullptr)
      {
        WDL_String display;
        pParam->GetDisplay(display, true);
        g.DrawText(valueText.WithFont(mTheme.fontBody), FitText(g, display.Get(),
                                                                valueText, mRECT.W()).Get(),
                   bottomRow.GetPadded(-mTheme.padding * 0.5f, 0.f, -mTheme.padding * 0.5f, 0.f),
                   pBlend);
      }

      const ::iplug::igraphics::IRECT track = VerticalTrackRect(textHeight);
      g.FillRoundRect(mTheme.panelBorder, track, 2.f, pBlend);
      const float valueY = track.B -
                           track.H() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));
      const float bipolar = mSliderStyle == kBipolarVerticalStyle;
      const float fillTop = bipolar ? std::min(valueY, track.MH()) : valueY;

      if (valueY < track.B || bipolar)
      {
        const float fillBottom = bipolar ? std::max(valueY, track.MH()) : track.B;

        if (fillBottom - fillTop > 0.01f)
          g.FillRoundRect(mTheme.accent,
                          ::iplug::igraphics::IRECT(track.L, fillTop, track.R, fillBottom), 2.f,
                          pBlend);
      }

      if (bipolar)
        g.DrawLine(mTheme.dimText, track.L - 5.f, track.MH(), track.R + 5.f, track.MH(), pBlend,
                   1.f);

      const float thumbWidth = std::min(std::max(track.W() * 2.4f, 18.f), mRECT.W());
      const float thumbHeight = 10.f;
      const float thumbCenterY =
        std::clamp(valueY, track.T + thumbHeight * 0.5f, track.B - thumbHeight * 0.5f);
      g.FillRoundRect(mTheme.text,
                      ::iplug::igraphics::IRECT(track.MW() - thumbWidth * 0.5f,
                                                thumbCenterY - thumbHeight * 0.5f,
                                                track.MW() + thumbWidth * 0.5f,
                                                thumbCenterY + thumbHeight * 0.5f),
                      2.f, pBlend);
      return;
    }

    const ::iplug::igraphics::IRECT textRow(mRECT.L, mRECT.T, mRECT.R, mRECT.T + 16.f);
    g.DrawText(labelText.WithFont(mTheme.fontBody), mLabel.Get(), textRow, pBlend);

    if (pParam != nullptr)
    {
      WDL_String display;
      pParam->GetDisplay(display, true);
      g.DrawText(valueText.WithFont(mTheme.fontBody),
                 FitText(g, display.Get(), valueText, mRECT.W() * 0.5f).Get(), textRow, pBlend);
    }

    const ::iplug::igraphics::IRECT track = TrackRect();
    g.FillRoundRect(mTheme.panelBorder, track, 2.f, pBlend);
    const float position = track.L +
                           track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));

    if (mSliderStyle == kBipolarStyle)
    {
      const float fillLeft = std::min(position, track.MH());
      const float fillRight = std::max(position, track.MH());

      if (fillRight - fillLeft > 0.01f)
        g.FillRoundRect(mTheme.accent,
                        ::iplug::igraphics::IRECT(fillLeft, track.T, fillRight, track.B), 2.f,
                        pBlend);

      g.DrawLine(mTheme.dimText, track.MH(), track.T - 4.f, track.MH(), track.B + 4.f, pBlend,
                 1.f);
    }
    else
    {
      const float filled = track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));

      if (filled > 0.f)
        g.FillRoundRect(mTheme.accent,
                        ::iplug::igraphics::IRECT(track.L, track.T, track.L + filled, track.B),
                        2.f, pBlend);
    }

    g.FillRoundRect(mTheme.text, ThumbRect(normalized), 2.f, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && !IsDisabled())
      SetFromMouse(x, y);

    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float, float, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && !IsDisabled())
      SetFromMouse(x, y);

    SetDirty(false);
  }

private:
  bool IsVertical() const
  {
    return mSliderStyle == kVerticalStyle || mSliderStyle == kBipolarVerticalStyle;
  }

  ::iplug::igraphics::IRECT TrackRect() const
  {
    // The label/value row takes the top, the track is centered in what is left.
    const float top = mRECT.T + 18.f;
    const float center = top + 0.5f * (mRECT.B - top);
    return ::iplug::igraphics::IRECT(mRECT.L, center - 2.f, mRECT.R, center + 2.f);
  }

  ::iplug::igraphics::IRECT VerticalTrackRect(float textHeight) const
  {
    const float top = mRECT.T + textHeight + 4.f;
    const float bottom = mRECT.B - textHeight - 4.f;
    const float width = std::min(std::max(mRECT.W() * 0.18f, 4.f), 14.f);
    return ::iplug::igraphics::IRECT(mRECT.MW() - width * 0.5f, top, mRECT.MW() + width * 0.5f,
                                     std::max(top + 2.f, bottom));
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

  void SetFromMouse(float x, float y)
  {
    float position = 0.f;

    if (IsVertical())
    {
      const float textHeight = std::min(16.f, mRECT.H() * 0.25f);
      const ::iplug::igraphics::IRECT track = VerticalTrackRect(textHeight);
      position = 1.f - std::clamp((y - track.T) / std::max(1.f, track.H()), 0.f, 1.f);
    }
    else
    {
      const ::iplug::igraphics::IRECT track = TrackRect();
      position = std::clamp((x - track.L) / std::max(1.f, track.W()), 0.f, 1.f);
    }

    SetValueFromUserInput(static_cast<double>(position));
  }

  const Theme& mTheme;
  WDL_String mLabel;
  int mSliderStyle = kDefaultStyle;
};
} // namespace galah::iplug
