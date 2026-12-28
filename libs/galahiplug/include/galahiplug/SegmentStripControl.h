#pragma once

#include <algorithm>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Shared segment strip: a label followed by a row of joined segments with
 * rounded outer corners. Subclasses provide the labels and what a segment
 * means; geometry, drawing and press handling live here. The border and label
 * colors come from the Theme; the on/off fills are supplied by the product.
 */
class SegmentStripControl : public ::iplug::igraphics::IControl
{
public:
  SegmentStripControl(const ::iplug::igraphics::IRECT& bounds,
                      const std::initializer_list<int>& paramIdx,
                      const ::iplug::igraphics::IText& textStyle, const Theme& theme,
                      const ::iplug::igraphics::IColor& onColor,
                      const ::iplug::igraphics::IColor& offColor)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mOnColor(onColor)
  , mOffColor(offColor)
  {
    mText = textStyle;
    mText.mAlign = ::iplug::igraphics::EAlign::Center;
    mText.mVAlign = ::iplug::igraphics::EVAlign::Middle;

    mLabelText = textStyle;
    mLabelText.mAlign = ::iplug::igraphics::EAlign::Near;
    mLabelText.mFGColor = theme.text;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    constexpr float kRadius = 4.f;
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const int segments = NumSegments();

    UpdateSizes(g);
    g.DrawText(mLabelText, StripLabel(), LabelRect(), pBlend);

    for (int i = 0; i < segments; i++)
    {
      const ::iplug::igraphics::IRECT r = SegmentRect(i);
      float tl = 0.f;
      float tr = 0.f;
      float bl = 0.f;
      float br = 0.f;

      if (i == 0)
      {
        tl = kRadius;
        bl = kRadius;
      }
      if (i == segments - 1)
      {
        tr = kRadius;
        br = kRadius;
      }

      g.FillRoundRect(IsSegmentActive(i) ? mOnColor : mOffColor, r, tl, tr, bl, br, pBlend);

      if (i > 0)
        g.DrawLine(mTheme.panelBorder, r.L, mRECT.T + 2.f, r.L, mRECT.B - 2.f, pBlend, 1.f);

      g.DrawText(mText, SegmentLabel(i), r, pBlend);
    }

    g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(StripRect()), kRadius, pBlend, 1.f);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressedSegment = -1;

    if (!mod.L || IsDisabled() || !mRECT.Contains(x, y))
      return;

    const int segment = GetSegmentForPoint(x, y);

    if (segment >= 0) // the label is not a button
      mPressedSegment = segment;

    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    const int pressed = mPressedSegment;
    mPressedSegment = -1;

    if (pressed < 0)
      return;

    if (!mRECT.Contains(x, y) || IsDisabled() || GetSegmentForPoint(x, y) != pressed)
    {
      SetDirty(false);
      return;
    }

    ActivateSegment(pressed);
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressedSegment = -1;
  }

  int GetValIdxForPos(float x, float y) const override { return ValIdxForPos(x, y); }

protected:
  virtual int NumSegments() const = 0;
  virtual const char* StripLabel() const = 0;
  virtual const char* SegmentLabel(int segment) const = 0;
  virtual bool IsSegmentActive(int segment) const = 0;
  virtual void ActivateSegment(int segment) = 0;
  virtual int ValIdxForPos(float x, float y) const { return GetSegmentForPoint(x, y); }

private:
  static constexpr float kLabelPadding = 6.f;
  static constexpr float kSegmentTextPadding = 6.f;

  void UpdateSizes(::iplug::igraphics::IGraphics& g)
  {
    ::iplug::igraphics::IRECT measured;
    g.MeasureText(mLabelText, StripLabel(), measured);
    mLabelWidth = measured.W() + kLabelPadding;

    float maxLabelWidth = 0.f;

    for (int i = 0; i < NumSegments(); i++)
    {
      measured = ::iplug::igraphics::IRECT(0.f, 0.f, 0.f, 0.f);
      g.MeasureText(mText, SegmentLabel(i), measured);
      maxLabelWidth = std::max(maxLabelWidth, measured.W());
    }

    mStripWidth =
      (maxLabelWidth + kSegmentTextPadding * 2.f) * static_cast<float>(NumSegments());
  }

  float LabelWidth() const { return std::min(mLabelWidth, mRECT.W() * 0.5f); }

  ::iplug::igraphics::IRECT LabelRect() const
  {
    return ::iplug::igraphics::IRECT(mRECT.L, mRECT.T, mRECT.L + LabelWidth(), mRECT.B);
  }

  ::iplug::igraphics::IRECT StripRect() const
  {
    const float left = mRECT.L + LabelWidth();
    return ::iplug::igraphics::IRECT(left, mRECT.T, std::min(mRECT.R, left + mStripWidth),
                                     mRECT.B);
  }

  ::iplug::igraphics::IRECT SegmentRect(int segment) const
  {
    const ::iplug::igraphics::IRECT strip = StripRect();
    const float width = strip.W() / static_cast<float>(NumSegments());
    const float left = strip.L + static_cast<float>(segment) * width;
    return ::iplug::igraphics::IRECT(left, strip.T, left + width, strip.B);
  }

  int GetSegmentForPoint(float x, float y) const
  {
    const ::iplug::igraphics::IRECT strip = StripRect();

    if (x < strip.L)
      return -1;

    const float width = strip.W() / static_cast<float>(NumSegments());
    return std::clamp(static_cast<int>((x - strip.L) / width), 0, NumSegments() - 1);
  }

  const Theme& mTheme;
  ::iplug::igraphics::IColor mOnColor;
  ::iplug::igraphics::IColor mOffColor;
  ::iplug::igraphics::IText mText;
  ::iplug::igraphics::IText mLabelText;
  float mLabelWidth = 0.f;
  float mStripWidth = 0.f;
  int mPressedSegment = -1;
};
} // namespace galah::iplug
