#pragma once

#include <algorithm>
#include <string>

#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/** Recessed themed text readout used by the Label/Readout style. */
class ReadoutLabelControl final : public ::iplug::igraphics::IControl
{
public:
  ReadoutLabelControl(const ::iplug::igraphics::IRECT& bounds, const char* text,
                      const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mText(text != nullptr ? text : "")
  {
    mIgnoreMouse = true;
  }

  void SetText(const char* text)
  {
    mText = text != nullptr ? text : "";
    SetDirty(false);
  }

  const std::string& Text() const { return mText; }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    if (mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const float radius = std::clamp(mTheme.padding * 0.5f, 2.f, 6.f);
    g.FillRoundRect(mTheme.background, mRECT, radius, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, radius, pBlend, 1.f);
    const IText style =
      IText(mTheme.textNormal, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);
    const IRECT inner = mRECT.GetPadded(-mTheme.padding, 0.f, -mTheme.padding, 0.f);
    g.DrawText(style, FitText(g, mText.c_str(), style, inner.W()).Get(), inner, pBlend);
  }

private:
  const Theme& mTheme;
  std::string mText;
};
} // namespace galah::iplug
