#pragma once

#include <functional>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * One-line text input drawn with the Theme: a recessed field with a border, a
 * dimmed placeholder while empty, and iPlug's text entry (styled from the
 * theme) opened on click. The entry is left-aligned like a normal text field.
 */
class TextEntryControl final : public ::iplug::igraphics::IControl
{
public:
  using ChangeFunc = std::function<void(const char*)>;

  TextEntryControl(const ::iplug::igraphics::IRECT& bounds, const char* text,
                   const Theme& theme, const char* placeholder = "")
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  {
    mText.Set(text != nullptr ? text : "");
    mPlaceholder.Set(placeholder != nullptr ? placeholder : "");
  }

  void SetText(const char* text)
  {
    mText.Set(text != nullptr ? text : "");
    SetDirty(false);
  }

  const char* Text() const { return mText.Get(); }

  ChangeFunc OnChange;

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;

    g.FillRoundRect(mTheme.background, mRECT, 3.f, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(mRECT), 3.f, pBlend, 1.f);

    const ::iplug::igraphics::IRECT textBounds = InsetTextEntryRect(
      mRECT, mTheme.padding, 0.f);
    const bool empty = mText.GetLength() == 0;
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near,
                                        empty ? mTheme.dimText : mTheme.text)
                 .WithFont(mTheme.fontBody),
               empty ? mPlaceholder.Get() : mText.Get(), textBounds, pBlend);
  }

  void OnMouseDown(float, float, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled())
      return;

    // Same entry styling as ParameterField: the theme's field colors, not
    // iPlug's white default.
    const ::iplug::igraphics::IText entryText =
      WithTextEntryColors(::iplug::igraphics::IText(mTheme.textSmall,
                                                   ::iplug::igraphics::EAlign::Near,
                                                   mTheme.text),
                          mTheme)
        .WithFont(mTheme.fontBody);
    // Vertical inset too: the entry's own background must stay inside the
    // control's border instead of covering it.
    GetUI()->CreateTextEntry(*this, entryText, InsetTextEntryRect(mRECT, mTheme.padding, 2.f),
                             mText.Get(), 0);
  }

  void OnTextEntryCompletion(const char* str, int) override
  {
    mText.Set(str != nullptr ? str : "");

    if (OnChange)
      OnChange(mText.Get());

    SetDirty(false);
  }

private:
  const Theme& mTheme;
  WDL_String mText;
  WDL_String mPlaceholder;
};
} // namespace galah::iplug
