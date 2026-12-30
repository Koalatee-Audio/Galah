#pragma once

#include <algorithm>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Flat action button with an ellipsized label and configurable corner
 * rounding, so buttons can be joined into a strip. The border comes from the
 * theme; the fill and text style are supplied by the product.
 */
class ActionButtonControl final : public ::iplug::igraphics::IControl
{
public:
  // Selectively square the inner corners when buttons are joined into a strip.
  enum class CornerStyle
  {
    All,
    Left,
    Right,
    None
  };

  // Set ellipsize to false for icon-font labels: those glyphs are
  // intentionally wider than the button, and ellipsizing them would swap in
  // "..." which the icon font cannot draw.
  ActionButtonControl(const ::iplug::igraphics::IRECT& bounds,
                      ::iplug::igraphics::IActionFunction action, const char* label,
                      const Theme& theme, const ::iplug::igraphics::IColor& color,
                      const ::iplug::igraphics::IText& textStyle, bool ellipsize = true,
                      CornerStyle corners = CornerStyle::All)
  : ::iplug::igraphics::IControl(bounds, std::move(action))
  , mTheme(theme)
  , mColor(color)
  , mEllipsize(ellipsize)
  , mCorners(corners)
  {
    mDblAsSingleClick = true;
    mText = textStyle;
    mText.mVAlign = ::iplug::igraphics::EVAlign::Middle;
    mLabel.Set(label);
  }

  void SetLabel(const char* label)
  {
    mLabel.Set(label);
    // SetDirty(false) marks the control for redraw without firing its action.
    SetDirty(false);
  }

  // Loaded file buttons switch to the primary accent; empty ones use the dark fill.
  void SetColor(const ::iplug::igraphics::IColor& color)
  {
    mColor = color;
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    ::iplug::igraphics::IColor fill = mColor;

    if (mPressed)
      fill = mColor.WithContrast(0.2f);
    else if (mMouseIsOver)
      fill = mColor.WithContrast(0.1f);

    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;

    // iPlug2's individual-corner overloads take TL, TR, BL, BR, so mirrored
    // sides use the same radius twice.
    constexpr float kRadius = 4.f;
    const float roundTL =
      mCorners == CornerStyle::All || mCorners == CornerStyle::Left ? kRadius : 0.f;
    const float roundTR =
      mCorners == CornerStyle::All || mCorners == CornerStyle::Right ? kRadius : 0.f;
    const float roundBL = roundTL;
    const float roundBR = roundTR;

    g.FillRoundRect(fill, mRECT, roundTL, roundTR, roundBL, roundBR, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(mRECT), roundTL, roundTR, roundBL,
                    roundBR, pBlend, 1.f);
    const WDL_String fitted =
      mEllipsize ? FitText(g, mLabel.Get(), mText, mRECT.W() - 8.f) : WDL_String(mLabel.Get());
    g.DrawText(mText, fitted.Get(), mRECT, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressed = mod.L && !IsDisabled() && mRECT.Contains(x, y);
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mPressed)
      return;

    mPressed = false;

    if (!mRECT.Contains(x, y) || IsDisabled())
    {
      SetDirty(false);
      return;
    }

    // SetDirty(true) invokes the action function stored by IControl.
    SetDirty(true);
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressed = false;
  }

private:
  const Theme& mTheme;
  ::iplug::igraphics::IColor mColor;
  ::iplug::igraphics::IText mText;
  WDL_String mLabel;
  bool mPressed = false;
  bool mEllipsize = true;
  CornerStyle mCorners = CornerStyle::All;
};

} // namespace galah::iplug
