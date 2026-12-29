#pragma once

#include <algorithm>
#include <functional>
#include <utility>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Pedal footswitch: a large metal button bound to a host parameter (usually
 * the product bypass), or an action-bound momentary switch (tap tempo).
 * Clicking a parameter-bound switch toggles it; LedControl shows its state.
 */
class FootswitchControl final : public ::iplug::igraphics::IControl
{
public:
  FootswitchControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx,
                    const Theme& theme)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  {
  }

  FootswitchControl(const ::iplug::igraphics::IRECT& bounds, std::function<void()> action,
                    const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mAction(std::move(action))
  , mActionBound(true)
  {
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float radius = std::min(mRECT.W(), mRECT.H()) * 0.5f;
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();
    const bool pressed = mMouseDown;
    const bool active = !mActionBound && GetValue() >= 0.5;

    // Bezel, then the cap: pressed sinks and darkens.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius * 0.9f, pBlend);

    if (active)
      g.DrawCircle(mTheme.accent, cx, cy, radius * 0.78f, pBlend, 2.f);

    const ::iplug::igraphics::IColor cap =
      pressed ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    const float capRadius = pressed ? radius * 0.68f : radius * 0.72f;
    g.FillCircle(cap, cx, cy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText, cx, cy, capRadius, pBlend, 1.f);

    // A soft highlight sells the metal cap.
    g.FillCircle(mTheme.dimText.WithOpacity(0.18f), cx - capRadius * 0.25f,
                 cy - capRadius * 0.25f, capRadius * 0.35f, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    mMouseDown = true;

    if (mActionBound)
    {
      if (mAction)
        mAction();
    }
    else
    {
      const ::iplug::IParam* pParam = GetParam(0);

      if (pParam != nullptr)
      {
        const double current = pParam->FromNormalized(GetValue());
        const double min = pParam->GetMin();
        const double max = pParam->GetMax();
        const double next = current > min ? min : max;
        SetValueFromUserInput(pParam->ToNormalized(next));
      }
      else
      {
        SetValueFromUserInput(GetValue() >= 0.5 ? 0.0 : 1.0);
      }
    }

    SetDirty(false);
  }

  void OnMouseUp(float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    mMouseDown = false;
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mMouseDown = false;
  }

private:
  const Theme& mTheme;
  std::function<void()> mAction;
  bool mActionBound = false;
  bool mMouseDown = false;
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
