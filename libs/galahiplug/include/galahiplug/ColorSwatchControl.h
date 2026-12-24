#pragma once

#include <cstdio>
#include <functional>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * A filled color chip showing its hex code, used by color editors: clicking it
 * asks the owner to open a picker. Text flips between dark and light to stay
 * readable on the chosen color.
 */
class ColorSwatchControl final : public ::iplug::igraphics::IControl
{
public:
  ColorSwatchControl(const ::iplug::igraphics::IRECT& bounds,
                     const ::iplug::igraphics::IColor& color)
  : ::iplug::igraphics::IControl(bounds)
  , mColor(color)
  {
  }

  void SetColor(const ::iplug::igraphics::IColor& color)
  {
    mColor = color;
    SetDirty(false);
  }

  const ::iplug::igraphics::IColor& Color() const { return mColor; }

  std::function<void()> OnClick;

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRoundRect(mColor, mRECT, 3.f);
    g.DrawRoundRect(::iplug::igraphics::IColor(255, 0, 0, 0), mRECT, 3.f, nullptr, 1.f);

    // Perceived brightness decides the label color.
    const double luminance = (0.299 * mColor.R + 0.587 * mColor.G + 0.114 * mColor.B) / 255.0;
    const ::iplug::igraphics::IColor text =
      luminance > 0.55 ? ::iplug::igraphics::IColor(255, 16, 16, 16)
                       : ::iplug::igraphics::IColor(255, 240, 240, 240);
    char hex[16];
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X", mColor.R, mColor.G, mColor.B);
    g.DrawText(::iplug::igraphics::IText(12.f, ::iplug::igraphics::EAlign::Center, text),
               hex, mRECT);
  }

  void OnMouseDown(float /*x*/, float /*y*/,
                   const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mod.L && OnClick)
      OnClick();
  }

private:
  ::iplug::igraphics::IColor mColor;
};
} // namespace galah::iplug
