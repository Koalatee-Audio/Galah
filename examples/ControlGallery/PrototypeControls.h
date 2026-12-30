#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Icons.h"
#include "galahiplug/Theme.h"

namespace galah::gallery
{
using ::iplug::igraphics::EAlign;
using ::iplug::igraphics::IBlend;
using ::iplug::igraphics::IColor;
using ::iplug::igraphics::IControl;
using ::iplug::igraphics::IGraphics;
using ::iplug::igraphics::IMouseMod;
using ::iplug::igraphics::IRECT;
using ::iplug::igraphics::IText;
using galah::iplug::kFontaudioFont;
using galah::iplug::kRemixIconFont;

/**
 * Phase A prototypes for docs/plans/ui-kit-followup.md. These live in the
 * gallery until the visual decisions are locked, then production controls take
 * over the chosen designs. All state is self-contained (kNoParameter) so the
 * gallery can show off and on copies side by side.
 */

/** Fixed material highlight: lens hotspots stay white in dark and light mode. */
inline IColor MaterialWhite()
{
  return IColor(255, 255, 255, 255);
}

inline void DrawPrototypeLed(IGraphics& g, float cx, float cy, float radius, bool on,
                             const galah::iplug::Theme& theme, const IBlend* pBlend)
{
  g.FillCircle(theme.panelBorder, cx, cy, radius, pBlend);

  if (on)
  {
    g.FillCircle(theme.accent, cx, cy, radius * 0.78f, pBlend);
    g.FillCircle(MaterialWhite().WithOpacity(0.85f), cx - radius * 0.22f, cy - radius * 0.22f,
                 radius * 0.28f, pBlend);
  }
  else
  {
    g.FillCircle(theme.header, cx, cy, radius * 0.78f, pBlend);
    g.DrawCircle(theme.dimText.WithOpacity(0.4f), cx, cy, radius * 0.78f, pBlend, 1.f);
  }
}

/** Footswitch prototype: three silhouettes sharing optional label and LED. */
class FootswitchPrototype final : public IControl
{
public:
  enum class Design
  {
    CapCollar,
    StompPad,
    ThreadedNut
  };

  FootswitchPrototype(const IRECT& bounds, Design design, const galah::iplug::Theme& theme,
                      const char* label = "", bool showLed = false, bool on = false)
  : IControl(bounds)
  , mTheme(theme)
  , mDesign(design)
  , mShowLed(showLed)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    mLabel.Set(mHasLabel ? label : "");
    SetValue(on ? 1.0 : 0.0);
  }

  void Draw(IGraphics& g) override
  {
    const bool active = GetValue() >= 0.5;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const IRECT region = Region();

    if (mShowLed)
      DrawPrototypeLed(g, mRECT.MW(), mRECT.T + 6.5f, 4.5f, active, mTheme, pBlend);

    switch (mDesign)
    {
    case Design::CapCollar:
      DrawCapCollar(g, region, active, pBlend);
      break;
    case Design::StompPad:
      DrawStompPad(g, region, active, pBlend);
      break;
    case Design::ThreadedNut:
      DrawThreadedNut(g, region, active, pBlend);
      break;
    }

    if (mHasLabel)
    {
      const IText labelText =
        IText(mTheme.textSmall, EAlign::Center, active ? mTheme.text : mTheme.dimText)
          .WithFont(mTheme.fontBody);
      const IRECT labelRect(mRECT.L, mRECT.B - mTheme.textSmall - 4.f, mRECT.R, mRECT.B - 2.f);
      g.DrawText(labelText, mLabel.Get(), labelRect, pBlend);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    mPressed = true;
    SetValueFromUserInput(GetValue() >= 0.5 ? 0.0 : 1.0);
    SetDirty(false);
  }

  void OnMouseUp(float, float, const IMouseMod&) override
  {
    mPressed = false;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    IControl::OnMouseOut();
    mPressed = false;
  }

private:
  IRECT Region() const
  {
    const float top = mRECT.T + (mShowLed ? mTheme.textSmall + 6.f : 2.f);
    const float bottom = mRECT.B - (mHasLabel ? mTheme.textSmall + 8.f : 2.f);
    return IRECT(mRECT.L, top, mRECT.R, std::max(top + 1.f, bottom));
  }

  void DrawCapCollar(IGraphics& g, const IRECT& region, bool active, const IBlend* pBlend)
  {
    const float radius = std::min(region.W(), region.H()) * 0.47f;
    const float cx = region.MW();
    const float cy = region.MH();
    const float travel = mPressed ? std::min(3.f, radius * 0.06f) : 0.f;

    // Collar, then the cap: pressed sinks and darkens.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius * 0.88f, pBlend);

    if (active)
      g.DrawCircle(mTheme.accent, cx, cy, radius * 0.82f, pBlend, 2.5f);
    else
      g.DrawCircle(mTheme.dimText.WithOpacity(0.35f), cx, cy, radius * 0.82f, pBlend, 1.f);

    const float capRadius = radius * 0.68f - travel * 0.5f;
    const float capCy = cy + travel;
    const IColor cap = mPressed ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    g.FillCircle(cap, cx, capCy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.55f), cx, capCy, capRadius, pBlend, 1.f);
    g.DrawArc(MaterialWhite().WithOpacity(0.16f), cx, capCy, capRadius * 0.78f, 200.f, 290.f,
              pBlend, 1.5f);
  }

  void DrawStompPad(IGraphics& g, const IRECT& region, bool active, const IBlend* pBlend)
  {
    const float padHeight = std::min(region.H() * 0.86f, region.W() * 0.86f);
    const float padWidth = std::min(region.W() * 0.86f, padHeight * 1.12f);
    const IRECT plate(region.MW() - padWidth * 0.5f, region.MH() - padHeight * 0.5f,
                      region.MW() + padWidth * 0.5f, region.MH() + padHeight * 0.5f);
    const float travel = mPressed ? std::min(3.f, padHeight * 0.05f) : 0.f;

    g.FillRoundRect(mTheme.panelBorder, plate, 12.f, pBlend);
    IRECT pad = plate.GetPadded(-4.f, -4.f, -4.f, -4.f).GetTranslated(0.f, travel);

    if (mPressed)
      pad = pad.GetPadded(1.f, 1.f, 1.f, 1.f);

    const IColor padColor =
      active ? (mPressed ? mTheme.accent.WithContrast(0.2f) : mTheme.accent)
             : (mPressed ? mTheme.header : mTheme.panel);
    const IColor borderColor =
      active ? mTheme.accent.WithContrast(0.35f) : mTheme.dimText.WithOpacity(0.5f);
    g.FillRoundRect(padColor, pad, 9.f, pBlend);
    g.DrawRoundRect(borderColor, galah::iplug::FramedButtonRect(pad), 9.f, pBlend, 1.f);
    g.DrawLine(MaterialWhite().WithOpacity(0.16f), pad.L + 10.f, pad.T + 3.5f, pad.R - 10.f,
               pad.T + 3.5f, pBlend, 1.5f);
  }

  void DrawThreadedNut(IGraphics& g, const IRECT& region, bool active, const IBlend* pBlend)
  {
    const float radius = std::min(region.W(), region.H()) * 0.47f;
    const float cx = region.MW();
    const float cy = region.MH();
    const float travel = mPressed ? std::min(2.5f, radius * 0.05f) : 0.f;

    // Hex nut silhouette, then the threaded collar and cap.
    float nutX[6] = {};
    float nutY[6] = {};
    float innerX[6] = {};
    float innerY[6] = {};

    for (int index = 0; index < 6; ++index)
    {
      const float angle = (30.f + 60.f * static_cast<float>(index)) * 3.14159265f / 180.f;
      const float cosA = std::cos(angle);
      const float sinA = std::sin(angle);
      nutX[index] = cx + cosA * radius;
      nutY[index] = cy + sinA * radius;
      innerX[index] = cx + cosA * radius * 0.86f;
      innerY[index] = cy + sinA * radius * 0.86f;
    }

    g.FillConvexPolygon(mTheme.panelBorder, nutX, nutY, 6, pBlend);
    g.FillConvexPolygon(mTheme.header, innerX, innerY, 6, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.4f), cx, cy, radius * 0.70f, pBlend, 1.f);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.28f), cx, cy, radius * 0.62f, pBlend, 1.f);

    if (active)
      g.DrawCircle(mTheme.accent, cx, cy, radius * 0.58f, pBlend, 2.5f);

    const float capRadius = radius * 0.48f - travel * 0.5f;
    const float capCy = cy + travel;
    const IColor cap = mPressed ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    g.FillCircle(cap, cx, capCy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.55f), cx, capCy, capRadius, pBlend, 1.f);
    g.DrawArc(MaterialWhite().WithOpacity(0.16f), cx, capCy, capRadius * 0.75f, 200.f, 290.f,
              pBlend, 1.5f);
  }

  const galah::iplug::Theme& mTheme;
  Design mDesign;
  bool mShowLed = false;
  bool mHasLabel = false;
  bool mPressed = false;
  WDL_String mLabel;
};

/** Web-style pill toggle: sliding white knob on a rounded track. */
class PillTogglePrototype final : public IControl
{
public:
  PillTogglePrototype(const IRECT& bounds, const galah::iplug::Theme& theme, const char* label = "",
                      bool on = false)
  : IControl(bounds)
  , mTheme(theme)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    mLabel.Set(mHasLabel ? label : "");
    SetValue(on ? 1.0 : 0.0);
  }

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() >= 0.5;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const IRECT track = TrackRect();
    const float radius = track.H() * 0.5f;

    g.FillRoundRect(on ? mTheme.accent : mTheme.header, track, radius, pBlend);
    g.DrawRoundRect(on ? mTheme.accent.WithContrast(0.25f) : mTheme.panelBorder,
                    galah::iplug::FramedButtonRect(track), radius, pBlend, 1.f);

    const float pad = 3.f;
    const float knobRadius = std::max(2.f, radius - pad);
    const float knobX = on ? track.R - pad - knobRadius : track.L + pad + knobRadius;
    const float knobY = track.MH();
    g.FillCircle(MaterialWhite(), knobX, knobY, knobRadius, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.35f), knobX, knobY, knobRadius, pBlend, 1.f);

    if (mHasLabel)
    {
      const IText labelText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
      const IRECT labelRect(track.R + mTheme.padding, mRECT.T, mRECT.R, mRECT.B);
      g.DrawText(labelText, mLabel.Get(), labelRect, pBlend);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    SetValueFromUserInput(GetValue() >= 0.5 ? 0.0 : 1.0);
    SetDirty(false);
  }

private:
  IRECT TrackRect() const
  {
    const float height = std::min(mRECT.H() - 2.f, 26.f);
    const float width = std::min(mRECT.W() - 4.f, height * 1.85f);
    return IRECT(mRECT.L + 2.f, mRECT.MH() - height * 0.5f, mRECT.L + 2.f + width,
                 mRECT.MH() + height * 0.5f);
  }

  const galah::iplug::Theme& mTheme;
  bool mHasLabel = false;
  WDL_String mLabel;
};

/** Checkbox/tick toggle: rounded box with a check glyph and optional label. */
class CheckTogglePrototype final : public IControl
{
public:
  CheckTogglePrototype(const IRECT& bounds, const galah::iplug::Theme& theme,
                       const char* label = "", bool on = false)
  : IControl(bounds)
  , mTheme(theme)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    mLabel.Set(mHasLabel ? label : "");
    SetValue(on ? 1.0 : 0.0);
  }

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() >= 0.5;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float boxSize = std::min(mRECT.H() - 4.f, 22.f);
    const IRECT box(mRECT.L + 2.f, mRECT.MH() - boxSize * 0.5f, mRECT.L + 2.f + boxSize,
                    mRECT.MH() + boxSize * 0.5f);

    g.FillRoundRect(on ? mTheme.accent : mTheme.panel, box, 4.f, pBlend);
    g.DrawRoundRect(on ? mTheme.accent : mTheme.panelBorder,
                    galah::iplug::FramedButtonRect(box), 4.f, pBlend, 1.f);

    if (on)
    {
      const IText tickText =
        IText(boxSize * 0.75f, EAlign::Center, mTheme.text).WithFont(kRemixIconFont);
      g.DrawText(tickText, galah::iplug::kIconRiCheckLine, box, pBlend);
    }

    if (mHasLabel)
    {
      const IText labelText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
      const IRECT labelRect(box.R + mTheme.padding, mRECT.T, mRECT.R, mRECT.B);
      g.DrawText(labelText, mLabel.Get(), labelRect, pBlend);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    SetValueFromUserInput(GetValue() >= 0.5 ? 0.0 : 1.0);
    SetDirty(false);
  }

private:
  const galah::iplug::Theme& mTheme;
  bool mHasLabel = false;
  WDL_String mLabel;
};

/** Two-state icon toggle with configurable on/off glyphs and optional label. */
class IconTogglePrototype final : public IControl
{
public:
  IconTogglePrototype(const IRECT& bounds, const galah::iplug::Theme& theme, const char* offIcon,
                      const char* onIcon, const char* label = "", bool on = false,
                      const char* iconFont = kFontaudioFont)
  : IControl(bounds)
  , mTheme(theme)
  , mIconFont(iconFont)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    mOffIcon.Set(offIcon);
    mOnIcon.Set(onIcon);
    mLabel.Set(mHasLabel ? label : "");
    SetValue(on ? 1.0 : 0.0);
  }

  void Draw(IGraphics& g) override
  {
    const bool on = GetValue() >= 0.5;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float boxSize = std::min(mRECT.H() - 4.f, 30.f);
    const IRECT box(mRECT.L + 2.f, mRECT.MH() - boxSize * 0.5f, mRECT.L + 2.f + boxSize,
                    mRECT.MH() + boxSize * 0.5f);

    g.FillRoundRect(on ? mTheme.accent : mTheme.panel, box, 5.f, pBlend);
    g.DrawRoundRect(on ? mTheme.accent : mTheme.panelBorder,
                    galah::iplug::FramedButtonRect(box), 5.f, pBlend, 1.f);

    const IText iconText =
      IText(boxSize * 0.6f, EAlign::Center, on ? mTheme.text : mTheme.dimText).WithFont(mIconFont);
    g.DrawText(iconText, on ? mOnIcon.Get() : mOffIcon.Get(), box, pBlend);

    if (mHasLabel)
    {
      const IText labelText = IText(mTheme.textSmall, EAlign::Near, on ? mTheme.text : mTheme.dimText)
                                .WithFont(mTheme.fontBody);
      const IRECT labelRect(box.R + mTheme.padding, mRECT.T, mRECT.R, mRECT.B);
      g.DrawText(labelText, mLabel.Get(), labelRect, pBlend);
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    SetValueFromUserInput(GetValue() >= 0.5 ? 0.0 : 1.0);
    SetDirty(false);
  }

private:
  const galah::iplug::Theme& mTheme;
  const char* mIconFont = kFontaudioFont;
  bool mHasLabel = false;
  WDL_String mOffIcon;
  WDL_String mOnIcon;
  WDL_String mLabel;
};
} // namespace galah::gallery
