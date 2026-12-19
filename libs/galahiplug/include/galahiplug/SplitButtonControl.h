#pragma once

#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Button split in two: a label half that toggles a value and a narrow edit
 * half with an icon that opens the owning settings. When no parameter is
 * linked, SetOn() drives the drawn state instead.
 */
class SplitButtonControl final : public ::iplug::igraphics::IControl
{
public:
  static constexpr float kEditWidth = 22.f;

  SplitButtonControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const char* label,
                     const Theme& theme, const ::iplug::igraphics::IColor& onColor,
                     const ::iplug::igraphics::IColor& offColor,
                     const ::iplug::igraphics::IText& textStyle,
                     const ::iplug::igraphics::IText& iconStyle, const char* editIcon,
                     ::iplug::igraphics::IActionFunction settingsFunc,
                     ::iplug::igraphics::IActionFunction toggleFunc = nullptr)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mOnColor(onColor)
  , mOffColor(offColor)
  , mSettingsFunc(std::move(settingsFunc))
  , mToggleFunc(std::move(toggleFunc))
  {
    mText = textStyle;
    mText.mVAlign = ::iplug::igraphics::EVAlign::Middle;
    mIconText = iconStyle;
    mIconText.mVAlign = ::iplug::igraphics::EVAlign::Middle;
    mEditIcon.Set(editIcon);
    mLabel.Set(label);
  }

  void SetOn(bool on)
  {
    if (mExternalOn == on)
      return;

    mExternalOn = on;
    SetDirty(false);
  }

  void SetOnColor(const ::iplug::igraphics::IColor& color)
  {
    mOnColor = color;
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const bool on = (GetParamIdx() >= 0) ? (GetValue() > 0.5) : mExternalOn;
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::igraphics::IColor fill = on ? mOnColor : mOffColor;
    const ::iplug::igraphics::IRECT labelRect(mRECT.L, mRECT.T, mRECT.R - kEditWidth,
                                             mRECT.B);
    const ::iplug::igraphics::IRECT textRect = labelRect.GetPadded(-mTheme.padding, 0.f, 0.f, 0.f);
    const ::iplug::igraphics::IRECT editRect(mRECT.R - kEditWidth, mRECT.T, mRECT.R, mRECT.B);

    constexpr float kRadius = 4.f;
    g.FillRoundRect(fill, labelRect, kRadius, 0.f, kRadius, 0.f, pBlend);
    g.FillRoundRect(fill.WithContrast(-0.12f), editRect, 0.f, kRadius, 0.f, kRadius, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(mRECT), kRadius, pBlend, 1.f);
    g.DrawLine(mTheme.panelBorder, editRect.L, mRECT.T + 3.f, editRect.L, mRECT.B - 3.f, pBlend,
               1.f);

    g.DrawText(mText, mLabel.Get(), textRect, pBlend);

    const ::iplug::igraphics::IText iconText =
      on ? mIconText : mIconText.WithFGColor(mTheme.dimText);
    g.DrawText(iconText, mEditIcon.Get(), editRect, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressed = mod.L && !IsDisabled() ? SegmentAt(x, y) : Segment::None;
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    const Segment pressed = mPressed;
    mPressed = Segment::None;

    if (pressed == Segment::None)
      return;

    if (!mRECT.Contains(x, y) || IsDisabled() || SegmentAt(x, y) != pressed)
    {
      SetDirty(false);
      return;
    }

    if (pressed == Segment::Edit)
    {
      if (mSettingsFunc)
        mSettingsFunc(this);
    }
    else
    {
      if (mToggleFunc)
        mToggleFunc(this);
      else if (GetParamIdx() >= 0)
        SetValueFromUserInput(GetValue() > 0.5 ? 0.0 : 1.0);
      else
        SetOn(!mExternalOn);
    }
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressed = Segment::None;
  }

private:
  enum class Segment
  {
    None,
    Label,
    Edit
  };

  Segment SegmentAt(float x, float y) const
  {
    if (!mRECT.Contains(x, y))
      return Segment::None;

    return x >= mRECT.R - kEditWidth ? Segment::Edit : Segment::Label;
  }

  const Theme& mTheme;
  ::iplug::igraphics::IColor mOnColor;
  ::iplug::igraphics::IColor mOffColor;
  ::iplug::igraphics::IText mText;
  ::iplug::igraphics::IText mIconText;
  WDL_String mLabel;
  WDL_String mEditIcon;
  ::iplug::igraphics::IActionFunction mSettingsFunc;
  ::iplug::igraphics::IActionFunction mToggleFunc;
  bool mExternalOn = false;
  Segment mPressed = Segment::None;
};
} // namespace galah::iplug
