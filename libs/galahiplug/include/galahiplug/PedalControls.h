#pragma once

#include <algorithm>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Pedal footswitch: a large metal button bound to a host parameter (usually
 * the product bypass). Clicking toggles it; LedControl shows the state.
 */
class FootswitchControl final : public ::iplug::igraphics::ISwitchControlBase
{
public:
  FootswitchControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx,
                    const Theme& theme)
  : ::iplug::igraphics::ISwitchControlBase(bounds, paramIdx, nullptr, 2)
  , mTheme(theme)
  {
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float radius = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();
    const bool pressed = mMouseDown;

    // Bezel, then the cap: pressed sinks and darkens.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius * 0.9f, pBlend);

    const ::iplug::igraphics::IColor cap =
      pressed ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    const float capRadius = pressed ? radius * 0.68f : radius * 0.72f;
    g.FillCircle(cap, cx, cy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText, cx, cy, capRadius, pBlend, 1.f);

    // A soft highlight sells the metal cap.
    g.FillCircle(mTheme.dimText.WithOpacity(0.18f), cx - capRadius * 0.25f,
                 cy - capRadius * 0.25f, capRadius * 0.35f, pBlend);
  }

private:
  const Theme& mTheme;
};

/**
 * Indicator light bound to a parameter: lit (accent) when the value is on,
 * dim otherwise. The default treats 0 as off - products whose parameter means
 * "bypass" pass invert.
 */
class LedControl final : public ::iplug::igraphics::IControl
{
public:
  LedControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
             bool invert = false)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mInvert(invert)
  {
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float radius = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();
    const bool on = (GetValue() >= 0.5) != mInvert;

    // Socket, then the lens: lit lenses get a hot spot.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);

    if (on)
    {
      g.FillCircle(mTheme.accent, cx, cy, radius * 0.8f, pBlend);
      g.FillCircle(mTheme.text.WithOpacity(0.7f), cx - radius * 0.2f, cy - radius * 0.2f,
                   radius * 0.3f, pBlend);
    }
    else
    {
      g.FillCircle(mTheme.header, cx, cy, radius * 0.8f, pBlend);
    }
  }

private:
  const Theme& mTheme;
  bool mInvert = false;
};
} // namespace galah::iplug
