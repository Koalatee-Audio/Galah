#pragma once

#include <algorithm>
#include <functional>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Icons.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Shared Boolean toggle drawing in the three Galah toggle styles:
 * Pill (default, sliding highlight knob), Checkbox (tick box) and Icon
 * (two configurable glyphs). The whole control bounds are the click target.
 */
inline void DrawToggleControl(::iplug::igraphics::IGraphics& g,
                              const ::iplug::igraphics::IRECT& bounds, bool on,
                              const Theme& theme, int style, const char* label,
                              const char* offIcon, const char* onIcon, const char* iconFont,
                              const ::iplug::igraphics::IBlend* pBlend)
{
  using namespace ::iplug::igraphics;
  const bool hasLabel = label != nullptr && *label != '\0';
  const IText labelText =
    IText(theme.textSmall, EAlign::Near, style == 2 && !on ? theme.dimText : theme.text)
      .WithFont(theme.fontBody);

  if (style == 0)
  {
    const float height = std::min(bounds.H() - 2.f, 26.f);
    const float width = std::min(bounds.W() - 4.f, height * 1.85f);
    const IRECT track(bounds.L + 2.f, bounds.MH() - height * 0.5f, bounds.L + 2.f + width,
                      bounds.MH() + height * 0.5f);
    const float radius = track.H() * 0.5f;
    g.FillRoundRect(on ? theme.accent : theme.header, track, radius, pBlend);
    g.DrawRoundRect(on ? theme.accent.WithContrast(0.25f) : theme.panelBorder,
                    FramedButtonRect(track), radius, pBlend, 1.f);

    const float pad = 3.f;
    const float knobRadius = std::max(2.f, radius - pad);
    const float knobX = on ? track.R - pad - knobRadius : track.L + pad + knobRadius;
    g.FillCircle(theme.highlight, knobX, track.MH(), knobRadius, pBlend);
    g.DrawCircle(theme.dimText.WithOpacity(0.35f), knobX, track.MH(), knobRadius, pBlend, 1.f);

    if (hasLabel)
    {
      const IRECT labelRect(track.R + theme.padding, bounds.T, bounds.R, bounds.B);
      g.DrawText(labelText, FitText(g, label, labelText, labelRect.W()).Get(), labelRect, pBlend);
    }

    return;
  }

  if (style == 1)
  {
    const float boxSize = std::min(bounds.H() - 4.f, 22.f);
    const IRECT box(bounds.L + 2.f, bounds.MH() - boxSize * 0.5f, bounds.L + 2.f + boxSize,
                    bounds.MH() + boxSize * 0.5f);
    g.FillRoundRect(on ? theme.accent : theme.panel, box, 4.f, pBlend);
    g.DrawRoundRect(on ? theme.accent : theme.panelBorder, FramedButtonRect(box), 4.f, pBlend,
                    1.f);

    if (on)
    {
      const IText tickText =
        IText(boxSize * 0.75f, EAlign::Center, theme.text).WithFont(kRemixIconFont);
      g.DrawText(tickText, kIconRiCheckLine, box, pBlend);
    }

    if (hasLabel)
    {
      const IRECT labelRect(box.R + theme.padding, bounds.T, bounds.R, bounds.B);
      g.DrawText(labelText, FitText(g, label, labelText, labelRect.W()).Get(), labelRect, pBlend);
    }

    return;
  }

  // Icon style: two-state glyph button with an optional label.
  const float boxSize = std::min(bounds.H() - 2.f, 30.f);
  const IRECT box(bounds.L + 2.f, bounds.MH() - boxSize * 0.5f, bounds.L + 2.f + boxSize,
                  bounds.MH() + boxSize * 0.5f);
  g.FillRoundRect(on ? theme.accent : theme.panel, box, 5.f, pBlend);
  g.DrawRoundRect(on ? theme.accent : theme.panelBorder, FramedButtonRect(box), 5.f, pBlend,
                  1.f);

  const char* glyph = on ? onIcon : offIcon;

  if (glyph == nullptr || *glyph == '\0')
    glyph = on ? kIconFauPowerswitch : kIconFauPowerswitch;

  const char* font = iconFont != nullptr && *iconFont != '\0' ? iconFont : kFontaudioFont;
  const IText iconText =
    IText(boxSize * 0.6f, EAlign::Center, on ? theme.text : theme.dimText).WithFont(font);
  g.DrawText(iconText, glyph, box, pBlend);

  if (hasLabel)
  {
    const IRECT labelRect(box.R + theme.padding, bounds.T, bounds.R, bounds.B);
    g.DrawText(labelText, FitText(g, label, labelText, labelRect.W()).Get(), labelRect, pBlend);
  }
}

/**
 * Parameter-bound Boolean / two-state toggle with selectable style (0 Pill,
 * 1 Checkbox, 2 Icon). Also supports an external-state callback for chrome
 * controls that are not host parameters. Clicks hit the whole bounds.
 */
class ToggleControl : public ::iplug::igraphics::IControl
{
public:
  static constexpr int kPillStyle = 0;
  static constexpr int kCheckboxStyle = 1;
  static constexpr int kIconStyle = 2;

  ToggleControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
                int style = kPillStyle, const char* label = "",
                const char* offIcon = kIconFauPowerswitch,
                const char* onIcon = kIconFauPowerswitch,
                const char* iconFont = kFontaudioFont)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mStyle(style)
  , mIconFont(iconFont)
  {
    mDblAsSingleClick = true;
    SetStrings(label, offIcon, onIcon);
  }

  ToggleControl(const ::iplug::igraphics::IRECT& bounds, bool initialOn,
                std::function<void(bool)> onToggle, const Theme& theme,
                int style = kPillStyle, const char* label = "",
                const char* offIcon = kIconFauPowerswitch,
                const char* onIcon = kIconFauPowerswitch,
                const char* iconFont = kFontaudioFont)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mStyle(style)
  , mIconFont(iconFont)
  , mExternal(true)
  , mOn(initialOn)
  , mOnToggle(std::move(onToggle))
  {
    mDblAsSingleClick = true;
    SetStrings(label, offIcon, onIcon);
  }

  bool IsOn() const
  {
    if (mExternal)
      return mOn;

    const ::iplug::IParam* pParam = GetParam(0);

    if (pParam != nullptr)
    {
      const double value = pParam->FromNormalized(GetValue());
      const double min = pParam->GetMin();
      const double max = pParam->GetMax();
      return value >= 0.5 * (min + max);
    }

    return GetValue() >= 0.5;
  }

  void SetOn(bool on)
  {
    if (mExternal)
      mOn = on;
    else if (IsOn() != on)
      Toggle();

    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawToggleControl(g, mRECT, IsOn(), mTheme, mStyle, mLabel.Get(), mOffIcon.Get(),
                      mOnIcon.Get(), mIconFont, IsDisabled() ? &mBlend : nullptr);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    Toggle();
    SetDirty(false);
  }

protected:
  void Toggle()
  {
    if (mExternal)
    {
      mOn = !mOn;

      if (mOnToggle)
        mOnToggle(mOn);
    }
    else
    {
      const ::iplug::IParam* pParam = GetParam(0);

      if (pParam != nullptr)
      {
        const double next = IsOn() ? pParam->GetMin() : pParam->GetMax();
        SetValueFromUserInput(pParam->ToNormalized(next));
      }
      else
      {
        SetValueFromUserInput(IsOn() ? 0.0 : 1.0);
      }
    }
  }

private:
  void SetStrings(const char* label, const char* offIcon, const char* onIcon)
  {
    mLabel.Set(label != nullptr ? label : "");
    mOffIcon.Set(offIcon != nullptr ? offIcon : kIconFauPowerswitch);
    mOnIcon.Set(onIcon != nullptr ? onIcon : kIconFauPowerswitch);
  }

  const Theme& mTheme;
  int mStyle = kPillStyle;
  const char* mIconFont = kFontaudioFont;
  WDL_String mLabel;
  WDL_String mOffIcon;
  WDL_String mOnIcon;
  bool mExternal = false;
  bool mOn = false;
  std::function<void(bool)> mOnToggle;
};

/**
 * Two-state icon toggle for footers (Mono/Stereo, settings-style chrome) and
 * product/UI icon toggles such as phase invert. Parameter-bound or external
 * state callback; clicks hit the whole bounds.
 */
class IconToggleControl final : public ToggleControl
{
public:
  IconToggleControl(const ::iplug::igraphics::IRECT& bounds, bool initialOn,
                    std::function<void(bool)> onToggle, const Theme& theme,
                    const char* offIcon, const char* onIcon, const char* label = "",
                    const char* iconFont = kFontaudioFont)
  : ToggleControl(bounds, initialOn, std::move(onToggle), theme, kIconStyle, label, offIcon,
                  onIcon, iconFont)
  {
  }

  IconToggleControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
                    const char* offIcon, const char* onIcon, const char* label = "",
                    const char* iconFont = kFontaudioFont)
  : ToggleControl(bounds, paramIdx, theme, kIconStyle, label, offIcon, onIcon, iconFont)
  {
  }
};
} // namespace galah::iplug
