#pragma once

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Filled rounded panel with a one-pixel outline, the flat building block the
 * product skins are made of. Colors and radius come from the theme.
 */
class RoundedPanelControl final : public ::iplug::igraphics::IControl
{
public:
  RoundedPanelControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
                      float cornerRadius = 4.f)
  : ::iplug::igraphics::IControl(bounds)
  , mFillColor(theme.panel)
  , mBorderColor(theme.panelBorder)
  , mCornerRadius(cornerRadius)
  {
    mIgnoreMouse = true;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRoundRect(mFillColor, mRECT, mCornerRadius, &mBlend);
    g.DrawRoundRect(mBorderColor, mRECT, mCornerRadius, &mBlend, 1.f);
  }

private:
  ::iplug::igraphics::IColor mFillColor;
  ::iplug::igraphics::IColor mBorderColor;
  float mCornerRadius = 4.f;
};

/** Full-width top strip, separated from the canvas by a hairline at its base. */
class HeaderBackgroundControl final : public ::iplug::igraphics::IControl
{
public:
  HeaderBackgroundControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mFillColor(theme.header)
  , mBorderColor(theme.panelBorder)
  {
    mIgnoreMouse = true;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRect(mFillColor, mRECT, &mBlend);
    g.DrawLine(mBorderColor, mRECT.L, mRECT.B, mRECT.R, mRECT.B, &mBlend, 1.f);
  }

private:
  ::iplug::igraphics::IColor mFillColor;
  ::iplug::igraphics::IColor mBorderColor;
};

/** Full-width bottom strip, separated from the canvas by a hairline at its top. */
class FooterBackgroundControl final : public ::iplug::igraphics::IControl
{
public:
  FooterBackgroundControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mFillColor(theme.header)
  , mBorderColor(theme.panelBorder)
  {
    mIgnoreMouse = true;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRect(mFillColor, mRECT, &mBlend);
    g.DrawLine(mBorderColor, mRECT.L, mRECT.T, mRECT.R, mRECT.T, &mBlend, 1.f);
  }

private:
  ::iplug::igraphics::IColor mFillColor;
  ::iplug::igraphics::IColor mBorderColor;
};
} // namespace galah::iplug
