#pragma once

#include <utility>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Borderless icon button: just the glyph, so it can sit in a panel header or on
 * a canvas without a fill of its own. The glyph comes from an icon font the app
 * loads; it switches from the style's color to the hover color while the mouse
 * is over it (the host must enable mouse-over events).
 */
class IconButtonControl final : public ::iplug::igraphics::IControl
{
public:
  IconButtonControl(const ::iplug::igraphics::IRECT& bounds,
                    ::iplug::igraphics::IActionFunction action, const char* icon,
                    const ::iplug::igraphics::IText& textStyle,
                    const ::iplug::igraphics::IColor& hoverColor)
  : ::iplug::igraphics::IControl(bounds, std::move(action))
  , mHoverColor(hoverColor)
  {
    mText = textStyle;
    mText.mAlign = ::iplug::igraphics::EAlign::Center;
    mText.mVAlign = ::iplug::igraphics::EVAlign::Middle;
    mIcon.Set(icon);
  }

  /**
   * Draws the glyph with its hover state. Controls that draw their own
   * affordances instead of nesting a button (a canvas, for example) share this
   * so every icon button looks and reacts the same.
   */
  static void DrawGlyph(::iplug::igraphics::IGraphics& g,
                        const ::iplug::igraphics::IRECT& bounds,
                        const ::iplug::igraphics::IText& text, const char* icon,
                        bool mouseOver, const ::iplug::igraphics::IColor& hoverColor)
  {
    g.DrawText(mouseOver ? text.WithFGColor(hoverColor) : text, icon, bounds);
  }

  void SetIcon(const char* icon)
  {
    mIcon.Set(icon);
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawGlyph(g, mRECT, mText, mIcon.Get(), GetMouseIsOver(), mHoverColor);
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

    if (mRECT.Contains(x, y) && !IsDisabled())
      SetDirty(true); // invokes the action function
    else
      SetDirty(false);
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressed = false;
  }

private:
  ::iplug::igraphics::IText mText;
  WDL_String mIcon;
  ::iplug::igraphics::IColor mHoverColor;
  bool mPressed = false;
};
} // namespace galah::iplug
