#pragma once

#include <algorithm>
#include <cmath>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/NumericEntry.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Parameter slider in the Galah control language: the parameter label and its
 * display value above a flat rounded track with an accent fill and thumb.
 * Styles are Default (horizontal), Vertical, Bipolar and Bipolar Vertical;
 * bipolar fills outward from the centre. Drag anywhere on the track; clicking
 * a continuous value readout opens numeric entry.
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
    const float textHeight = TextRowHeight();
    const bool vertical = IsVertical();
    const ::iplug::igraphics::EAlign labelAlign =
      vertical ? ::iplug::igraphics::EAlign::Center : ::iplug::igraphics::EAlign::Near;
    const ::iplug::igraphics::EAlign valueAlign =
      vertical ? ::iplug::igraphics::EAlign::Center : ::iplug::igraphics::EAlign::Far;
    const ::iplug::igraphics::IText labelText(mTheme.textSmall, labelAlign, mTheme.text);
    const ::iplug::igraphics::IText valueText(mTheme.textSmall, valueAlign, mTheme.dimText);

    if (vertical)
    {
      const ::iplug::igraphics::IRECT topRow(mRECT.L, mRECT.T, mRECT.R, mRECT.T + textHeight);
      const ::iplug::igraphics::IRECT bottomRow(mRECT.L, mRECT.B - textHeight, mRECT.R, mRECT.B);
      const ::iplug::igraphics::IRECT topInset =
        topRow.GetPadded(-mTheme.padding * 0.5f, 0.f, -mTheme.padding * 0.5f, 0.f);
      const ::iplug::igraphics::IRECT bottomInset =
        bottomRow.GetPadded(-mTheme.padding * 0.5f, 0.f, -mTheme.padding * 0.5f, 0.f);
      const ::iplug::igraphics::IText labelStyle = labelText.WithFont(mTheme.fontBody);
      g.DrawText(labelStyle, FitText(g, mLabel.Get(), labelStyle, topInset.W()).Get(), topInset,
                 pBlend);

      if (pParam != nullptr)
      {
        WDL_String display;
        FormatValue(pParam, display);
        g.DrawText(valueText.WithFont(mTheme.fontBody),
                   FitText(g, display.Get(), valueText, bottomInset.W()).Get(), bottomInset,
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
        g.DrawLine(mTheme.dimText, track.L - 3.f, track.MH(), track.R + 3.f, track.MH(), pBlend,
                   1.f);

      const float thumbWidth = std::min(std::max(track.W() * 2.5f, 12.f), mRECT.W());
      const float thumbHeight = 6.f;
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

    const ::iplug::igraphics::IRECT textRow(mRECT.L, mRECT.T, mRECT.R, mRECT.T + textHeight);
    g.DrawText(labelText.WithFont(mTheme.fontBody), mLabel.Get(), textRow, pBlend);

    if (pParam != nullptr)
    {
      WDL_String display;
      FormatValue(pParam, display);
      g.DrawText(valueText.WithFont(mTheme.fontBody),
                 FitText(g, display.Get(), valueText, mRECT.W() * 0.5f).Get(), textRow, pBlend);
    }

    const ::iplug::igraphics::IRECT track = TrackRect();
    g.FillRoundRect(mTheme.panelBorder, track, 2.f, pBlend);
    const float position = track.L +
                           track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));

    if (mSliderStyle == kBipolarStyle)
    {
      const float fillLeft = std::min(position, track.MW());
      const float fillRight = std::max(position, track.MW());

      if (fillRight - fillLeft > 0.01f)
        g.FillRoundRect(mTheme.accent,
                        ::iplug::igraphics::IRECT(fillLeft, track.T, fillRight, track.B), 2.f,
                        pBlend);

      g.DrawLine(mTheme.dimText, track.MW(), track.T - 3.f, track.MW(), track.B + 3.f, pBlend,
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
    {
      const ::iplug::IParam* pParam = GetParam(0);

      if (IsContinuousParameter(pParam) && ValueBounds().Contains(x, y))
      {
        OpenNumericEntry(pParam);
      }
      else
      {
        SetFromMouse(x, y);
      }
    }

    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float, float, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && !IsDisabled())
      SetFromMouse(x, y);

    SetDirty(false);
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    CommitParameterNumericEntry(*this, valIdx, str);
    SetDirty(false);
  }

private:
  static void FormatValue(const ::iplug::IParam* pParam, WDL_String& display)
  {
    pParam->GetDisplay(display, true);
    const char* unit = pParam->GetLabel();

    if (unit != nullptr && *unit != '\0')
    {
      display.Append(" ");
      display.Append(unit);
    }
  }

  bool IsVertical() const
  {
    return mSliderStyle == kVerticalStyle || mSliderStyle == kBipolarVerticalStyle;
  }

  float TextRowHeight() const
  {
    return std::max(16.f, mTheme.textSmall + 2.f);
  }

  ::iplug::igraphics::IRECT TrackRect() const
  {
    // The label/value row takes the top, the track is centered in what is left.
    const float top = mRECT.T + TextRowHeight() + 2.f;
    const float center = top + 0.5f * (mRECT.B - top);
    const float half = mSliderStyle == kBipolarStyle ? 1.5f : 2.f;
    return ::iplug::igraphics::IRECT(mRECT.L, center - half, mRECT.R, center + half);
  }

  ::iplug::igraphics::IRECT VerticalTrackRect(float textHeight) const
  {
    const float top = mRECT.T + textHeight + 4.f;
    const float bottom = mRECT.B - textHeight - 4.f;
    // Thin track for the vertical (and bipolar vertical) variants.
    const float width = std::clamp(mRECT.W() * 0.08f, 3.f, 6.f);
    return ::iplug::igraphics::IRECT(mRECT.MW() - width * 0.5f, top, mRECT.MW() + width * 0.5f,
                                     std::max(top + 2.f, bottom));
  }

  ::iplug::igraphics::IRECT ThumbRect(double normalized) const
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float position = track.L + track.W() * static_cast<float>(std::clamp(normalized, 0.0, 1.0));
    const bool bipolar = mSliderStyle == kBipolarStyle;
    const float halfWidth = bipolar ? 3.f : 5.f;
    const float halfHeight = bipolar ? 5.f : 6.f;
    const float center = std::clamp(position, track.L + halfWidth, track.R - halfWidth);
    const float centerY =
      std::clamp(track.MH(), mRECT.T + halfHeight, mRECT.B - halfHeight);
    return ::iplug::igraphics::IRECT(center - halfWidth, centerY - halfHeight, center + halfWidth,
                                     centerY + halfHeight);
  }

  ::iplug::igraphics::IRECT ValueBounds() const
  {
    const float textHeight = TextRowHeight();

    if (IsVertical())
      return ::iplug::igraphics::IRECT(mRECT.L, mRECT.B - textHeight, mRECT.R, mRECT.B);

    return ::iplug::igraphics::IRECT(mRECT.L + mRECT.W() * 0.5f, mRECT.T, mRECT.R,
                                     mRECT.T + textHeight);
  }

  void OpenNumericEntry(const ::iplug::IParam* pParam)
  {
    char currentText[64];
    FormatNumericEntryValue(pParam->FromNormalized(GetValue()), currentText, sizeof(currentText));
    const ::iplug::igraphics::IText entryText =
      WithTextEntryColors(::iplug::igraphics::IText(mTheme.textSmall,
                                                     ::iplug::igraphics::EAlign::Center,
                                                     mTheme.text),
                          mTheme)
        .WithFont(mTheme.fontBody)
        .WithVAlign(::iplug::igraphics::EVAlign::Middle);
    OpenNumericTextEntry(*this, entryText, InsetTextEntryRect(ValueBounds(), 2.f, 0.f),
                         currentText);
  }

  void SetFromMouse(float x, float y)
  {
    float position = 0.f;

    if (IsVertical())
    {
      const ::iplug::igraphics::IRECT track = VerticalTrackRect(TextRowHeight());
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
