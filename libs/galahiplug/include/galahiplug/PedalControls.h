#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/** Selectable footswitch silhouettes; the first is the default. */
enum class FootswitchDesign
{
  CapCollar = 0,
  StompPad = 1,
  ThreadedNut = 2
};

inline constexpr int kFootswitchDesignCount = 3;

/** Human-readable design name for editors and docs; nullptr when out of range. */
inline const char* FootswitchDesignName(int design)
{
  switch (design)
  {
    case static_cast<int>(FootswitchDesign::CapCollar): return "Cap Collar";
    case static_cast<int>(FootswitchDesign::StompPad): return "Stomp Pad";
    case static_cast<int>(FootswitchDesign::ThreadedNut): return "Threaded Nut";
    default: return nullptr;
  }
}

/**
 * Pedal footswitch: a large metal button bound to a host parameter (usually
 * the product bypass), or an action-bound momentary switch (tap tempo).
 * Three silhouettes are selectable per instance (cap + collar default, rounded
 * stomp pad, threaded nut); the switch itself shows engaged state and supports
 * an optional label and optional LED indicator.
 */
class FootswitchControl final : public ::iplug::igraphics::IControl
{
public:
  FootswitchControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx,
                    const Theme& theme, int design = 0, const char* label = "",
                    bool showLed = false)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mDesign(static_cast<FootswitchDesign>(design))
  , mShowLed(showLed)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    mDblAsSingleClick = true;
    mLabel.Set(mHasLabel ? label : "");
  }

  FootswitchControl(const ::iplug::igraphics::IRECT& bounds, std::function<void()> action,
                    const Theme& theme, int design = 0, const char* label = "",
                    bool showLed = false)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mAction(std::move(action))
  , mActionBound(true)
  , mDesign(static_cast<FootswitchDesign>(design))
  , mShowLed(showLed)
  , mHasLabel(label != nullptr && *label != '\0')
  {
    // Rapid taps arrive as WM_LBUTTONDBLCLK on Windows; treat them as ordinary
    // clicks so a tap burst never drops presses.
    mDblAsSingleClick = true;
    mLabel.Set(mHasLabel ? label : "");
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const bool active = mActionBound ? mMouseDown : GetValue() >= 0.5;
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::igraphics::IRECT region = Region();

    if (mShowLed)
      DrawLed(g, region, active, pBlend);

    switch (mDesign)
    {
    case FootswitchDesign::StompPad:
      DrawStompPad(g, region, active, pBlend);
      break;
    case FootswitchDesign::ThreadedNut:
      DrawThreadedNut(g, region, active, pBlend);
      break;
    case FootswitchDesign::CapCollar:
    default:
      DrawCapCollar(g, region, active, pBlend);
      break;
    }

    if (mHasLabel)
    {
      using namespace ::iplug::igraphics;
      const IText labelText =
        IText(mTheme.textSmall, EAlign::Center, active ? mTheme.text : mTheme.dimText)
          .WithFont(mTheme.fontBody);
      const IRECT labelRect(mRECT.L, mRECT.B - mTheme.textSmall - 4.f, mRECT.R, mRECT.B - 2.f);
      g.DrawText(labelText, mLabel.Get(), labelRect, pBlend);
    }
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
  ::iplug::igraphics::IRECT Region() const
  {
    const float top = mRECT.T + (mShowLed ? mTheme.textSmall + 6.f : 2.f);
    const float bottom = mRECT.B - (mHasLabel ? mTheme.textSmall + 8.f : 2.f);
    return ::iplug::igraphics::IRECT(mRECT.L, top, mRECT.R, std::max(top + 1.f, bottom));
  }

  void DrawLed(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT&,
               bool on, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const float radius = 4.5f;
    const float cx = mRECT.MW();
    const float cy = mRECT.T + radius + 2.f;
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);

    if (on)
    {
      g.FillCircle(mTheme.accent, cx, cy, radius * 0.78f, pBlend);
      g.FillCircle(mTheme.highlight.WithOpacity(0.85f), cx - radius * 0.22f, cy - radius * 0.22f,
                   radius * 0.28f, pBlend);
    }
    else
    {
      g.FillCircle(mTheme.header, cx, cy, radius * 0.78f, pBlend);
      g.DrawCircle(mTheme.dimText.WithOpacity(0.4f), cx, cy, radius * 0.78f, pBlend, 1.f);
    }
  }

  void DrawCapCollar(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& region,
                     bool active, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const float radius = std::min(region.W(), region.H()) * 0.47f;
    const float cx = region.MW();
    const float cy = region.MH();
    const float travel = mMouseDown ? std::min(3.f, radius * 0.06f) : 0.f;

    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius * 0.88f, pBlend);

    if (active)
      g.DrawCircle(mTheme.accent, cx, cy, radius * 0.82f, pBlend, 2.5f);
    else
      g.DrawCircle(mTheme.dimText.WithOpacity(0.35f), cx, cy, radius * 0.82f, pBlend, 1.f);

    const float capRadius = radius * 0.68f - travel * 0.5f;
    const float capCy = cy + travel;
    const ::iplug::igraphics::IColor cap =
      mMouseDown ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    g.FillCircle(cap, cx, capCy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.55f), cx, capCy, capRadius, pBlend, 1.f);
    g.DrawArc(mTheme.highlight.WithOpacity(0.16f), cx, capCy, capRadius * 0.78f, 200.f, 290.f,
              pBlend, 1.5f);
  }

  void DrawStompPad(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& region,
                    bool active, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const float padHeight = std::min(region.H() * 0.86f, region.W() * 0.86f);
    const float padWidth = std::min(region.W() * 0.86f, padHeight * 1.12f);
    const ::iplug::igraphics::IRECT plate(region.MW() - padWidth * 0.5f,
                                          region.MH() - padHeight * 0.5f,
                                          region.MW() + padWidth * 0.5f,
                                          region.MH() + padHeight * 0.5f);
    const float travel = mMouseDown ? std::min(3.f, padHeight * 0.05f) : 0.f;

    g.FillRoundRect(mTheme.panelBorder, plate, 12.f, pBlend);
    ::iplug::igraphics::IRECT pad = plate.GetPadded(-4.f, -4.f, -4.f, -4.f).GetTranslated(0.f, travel);

    if (mMouseDown)
      pad = pad.GetPadded(1.f, 1.f, 1.f, 1.f);

    const ::iplug::igraphics::IColor padColor =
      active ? (mMouseDown ? mTheme.accent.WithContrast(0.2f) : mTheme.accent)
             : (mMouseDown ? mTheme.header : mTheme.panel);
    const ::iplug::igraphics::IColor borderColor =
      active ? mTheme.accent.WithContrast(0.35f) : mTheme.dimText.WithOpacity(0.5f);
    g.FillRoundRect(padColor, pad, 9.f, pBlend);
    g.DrawRoundRect(borderColor, FramedButtonRect(pad), 9.f, pBlend, 1.f);
    g.DrawLine(mTheme.highlight.WithOpacity(0.16f), pad.L + 10.f, pad.T + 3.5f, pad.R - 10.f,
               pad.T + 3.5f, pBlend, 1.5f);
  }

  void DrawThreadedNut(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& region,
                       bool active, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const float radius = std::min(region.W(), region.H()) * 0.47f;
    const float cx = region.MW();
    const float cy = region.MH();
    const float travel = mMouseDown ? std::min(2.5f, radius * 0.05f) : 0.f;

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
    const ::iplug::igraphics::IColor cap =
      mMouseDown ? mTheme.header.WithContrast(0.15f) : mTheme.panel;
    g.FillCircle(cap, cx, capCy, capRadius, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.55f), cx, capCy, capRadius, pBlend, 1.f);
    g.DrawArc(mTheme.highlight.WithOpacity(0.16f), cx, capCy, capRadius * 0.75f, 200.f, 290.f,
              pBlend, 1.5f);
  }

  static ::iplug::igraphics::IRECT FramedButtonRect(const ::iplug::igraphics::IRECT& bounds)
  {
    return bounds.GetPadded(-0.5f);
  }

  const Theme& mTheme;
  std::function<void()> mAction;
  bool mActionBound = false;
  FootswitchDesign mDesign = FootswitchDesign::CapCollar;
  bool mShowLed = false;
  bool mHasLabel = false;
  bool mMouseDown = false;
  WDL_String mLabel;
};

/**
 * Indicator light bound to a parameter: lit (accent) when the value is on,
 * dim otherwise. The default treats 0 as off - products whose parameter means
 * "bypass" pass invert. The on-state hotspot always uses the fixed white
 * material highlight so it stays white in light mode.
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

    // Socket, then the lens: lit lenses get a fixed white hot spot.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);

    if (on)
    {
      g.FillCircle(mTheme.accent, cx, cy, radius * 0.8f, pBlend);
      g.FillCircle(mTheme.highlight.WithOpacity(0.75f), cx - radius * 0.2f, cy - radius * 0.2f,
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
