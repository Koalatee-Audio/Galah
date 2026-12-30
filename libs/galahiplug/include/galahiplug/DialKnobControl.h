#pragma once

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/NumericEntry.h"
#include "galahiplug/TextHelpers.h"

namespace galah::iplug
{
/**
 * Outline-only knob face with a light dot pointer. It keeps iPlug2's editable
 * value behavior and arc, but draws the ring and dot from the Theme so it sits
 * in the same flat family as the other Galah controls.
 */
class DialKnobControl final : public ::iplug::igraphics::IVKnobControl
{
public:
  DialKnobControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
                  const char* label = "",
                  const ::iplug::igraphics::IVStyle& style = ::iplug::igraphics::DEFAULT_STYLE,
                  bool valueIsEditable = false, bool valueInWidget = false,
                  ::iplug::igraphics::EDirection direction =
                    ::iplug::igraphics::EDirection::Vertical,
                  int knobStyle = 0, bool centerFill = false)
  : ::iplug::igraphics::IVKnobControl(bounds, paramIdx, label, ThemedStyle(theme, style),
                                     valueIsEditable, valueInWidget, -135.f, 135.f,
                                     AnchorAngle(knobStyle), direction)
  , mTheme(theme)
  , mKnobStyle(knobStyle)
  , mCenterFill(centerFill)
  {
  }

  DialKnobControl(const ::iplug::igraphics::IRECT& bounds,
                  ::iplug::igraphics::IActionFunction action, const Theme& theme,
                  const char* label = "",
                  const ::iplug::igraphics::IVStyle& style = ::iplug::igraphics::DEFAULT_STYLE,
                  bool valueIsEditable = false, bool valueInWidget = false,
                  ::iplug::igraphics::EDirection direction =
                    ::iplug::igraphics::EDirection::Vertical,
                  int knobStyle = 0, bool centerFill = false)
  : ::iplug::igraphics::IVKnobControl(bounds, std::move(action), label,
                                     ThemedStyle(theme, style), valueIsEditable, valueInWidget,
                                     -135.f, 135.f, AnchorAngle(knobStyle), direction)
  , mTheme(theme)
  , mKnobStyle(knobStyle)
  , mCenterFill(centerFill)
  {
  }

  void DrawWidget(::iplug::igraphics::IGraphics& g) override
  {
    if (mKnobStyle == 1 || mKnobStyle == 2)
      DrawMarks(g);

    ::iplug::igraphics::IVKnobControl::DrawWidget(g);

    if (mKnobStyle == 3)
      DrawZeroMark(g, mTheme.text);
  }

  void OnResize() override
  {
    ::iplug::igraphics::IVKnobControl::OnResize();

    // Add breathing room between the top label and the dial; derive every
    // margin from the theme's text sizes so custom type scales scale with it.
    const float labelGap = std::max(2.f, mTheme.textSmall * 0.35f);
    mWidgetBounds = mWidgetBounds.GetReducedFromTop(labelGap);

    if (mKnobStyle == 2)
    {
      // Stepped labels sit outside the ring, so reserve their margin inside
      // the control bounds to keep them from clipping at default sizes.
      const float fontSize = StepLabelFontSize();
      const float margin = fontSize + 2.f + std::max(2.f, mTheme.textSmall * 0.35f) + 2.f;
      mWidgetBounds = mWidgetBounds.GetPadded(-margin, -margin, -margin, -margin);
    }

    SetDirty(false);
  }

  // iPlug's knob hit test skips the value readout when the prompt is disabled
  // (the gallery/factory pass valueIsEditable = false), so include the styled
  // value bounds explicitly; clicking it opens our numeric entry.
  bool IsHit(float x, float y) const override
  {
    if (!mRECT.Contains(x, y))
      return false;

    if (mStyle.showValue && mValueBounds.Contains(x, y))
      return true;

    return mWidgetBounds.Contains(x, y);
  }

  // PromptUserInput() would use IControl::mText, which is not the styled value
  // readout below the dial. Open the editor with the value style directly so
  // the field matches the rest of the UI.
  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (IsDisabled())
    {
      SetDirty(false);
      return;
    }

    if (mStyle.showValue && mValueBounds.Contains(x, y))
    {
      ::iplug::igraphics::IGraphics* pGraphics = GetUI();
      const ::iplug::IParam* pParam = GetParam(0);

      if (pGraphics != nullptr && pParam != nullptr)
      {
        if (IsContinuousParameter(pParam))
        {
          char currentText[64];
          FormatNumericEntryValue(pParam->FromNormalized(GetValue()), currentText,
                                  sizeof(currentText));
          const ::iplug::igraphics::IText entryText =
            WithTextEntryColors(::iplug::igraphics::IText(mTheme.textSmall,
                                                           ::iplug::igraphics::EAlign::Center,
                                                           mTheme.text),
                                mTheme)
              .WithFont(mTheme.fontBody)
              .WithVAlign(::iplug::igraphics::EVAlign::Middle);
          OpenNumericTextEntry(*this, entryText,
                               InsetTextEntryRect(mValueBounds, 2.f, 0.f), currentText);
        }
        else
        {
          OpenChoiceMenu(pParam);
        }
      }
    }
    else
    {
      ::iplug::igraphics::IKnobControlBase::OnMouseDown(x, y, mod);
    }

    SetDirty(false);
  }

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    CommitParameterNumericEntry(*this, valIdx, str);
    SetDirty(false);
  }

  void OnPopupMenuSelection(::iplug::igraphics::IPopupMenu* pSelectedMenu, int) override
  {
    const ::iplug::IParam* pParam = GetParam(0);

    if (pSelectedMenu == nullptr || pParam == nullptr)
      return;

    ::iplug::igraphics::IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

    if (item == nullptr)
      return;

    const int index = item->GetTag();
    double value = pParam->GetMin() + static_cast<double>(index);

    if (pParam->NDisplayTexts() > 0)
      pParam->GetDisplayTextAtIdx(index, &value);
    else if (pParam->Type() == ::iplug::IParam::kTypeBool)
      value = index >= 1 ? pParam->GetMax() : pParam->GetMin();

    SetValueFromUserInput(pParam->ToNormalized(value));
    SetDirty(false);
  }

  void DrawHandle(::iplug::igraphics::IGraphics& g,
                  const ::iplug::igraphics::IRECT& bounds) override
  {
    if (mCenterFill)
      g.FillEllipse(mTheme.background, bounds, &mBlend);

    g.DrawEllipse(mTheme.dimText, bounds, &mBlend, mStyle.frameThickness);
  }

  void DrawPointer(::iplug::igraphics::IGraphics& g, float angle, float cx, float cy,
                   float radius) override
  {
    constexpr float kDotDistanceFrac = 0.76f;
    // Scale with the knob: small dials have very little inner radius, where a
    // fixed 2.5 px dot looked oversized.
    const float dotRadius = std::clamp(radius * 0.25f, 1.f, 2.5f);
    float point[2][2];
    ::iplug::igraphics::RadialPoints(angle, cx, cy, radius * kDotDistanceFrac,
                                     radius * kDotDistanceFrac, 2, point);
    g.FillCircle(mTheme.text, point[0][0], point[0][1], dotRadius, &mBlend);
  }

private:
  static float AnchorAngle(int knobStyle)
  {
    return knobStyle == 3 ? 0.f : -135.f;
  }

  float StepLabelFontSize() const
  {
    return std::max(7.f, std::round(mTheme.textSmall * 0.7f));
  }

  void OpenChoiceMenu(const ::iplug::IParam* pParam)
  {
    mMenu = std::make_unique<::iplug::igraphics::IPopupMenu>();
    const int displayCount = pParam->NDisplayTexts();
    const int count =
      displayCount > 0 ? displayCount : (pParam->Type() == ::iplug::IParam::kTypeBool ? 2 : 0);

    for (int index = 0; index < count; ++index)
    {
      const char* label = displayCount > 0 ? pParam->GetDisplayTextAtIdx(index) : nullptr;

      if (label == nullptr || *label == '\0')
        label = index == 0 ? "Off" : (index == 1 ? "On" : "");

      mMenu->AddItem(new ::iplug::igraphics::IPopupMenu::Item(
        label, ::iplug::igraphics::IPopupMenu::Item::kNoFlags, index));
    }

    if (count > 0)
      GetUI()->CreatePopupMenu(*this, *mMenu, mValueBounds, 0);
  }

  void DrawMarks(::iplug::igraphics::IGraphics& g)
  {
    using namespace ::iplug::igraphics;
    const float radius = GetRadius();
    const float cx = mWidgetBounds.MW();
    const float cy = mWidgetBounds.MH();
    const ::iplug::IParam* pParam = GetParam(0);
    const int displayCount = pParam != nullptr ? pParam->NDisplayTexts() : 0;
    const bool labelled = mKnobStyle == 2 && displayCount > 1;
    const int count = labelled ? displayCount : 11;
    const float inner = radius * (labelled ? 1.03f : 0.9f);
    const float outer = radius * (labelled ? 1.12f : 1.03f);
    const float fontSize = StepLabelFontSize();
    const float labelGap = std::max(2.f, mTheme.textSmall * 0.35f);
    const float boxHeight = fontSize + 2.f;
    const float labelRadius = radius * 1.12f + labelGap + boxHeight * 0.5f;

    for (int index = 0; index < count; ++index)
    {
      const float fraction = count > 1 ? static_cast<float>(index) /
                                           static_cast<float>(count - 1)
                                       : 0.5f;
      const float angle = -135.f + 270.f * fraction;
      float points[2][2];
      RadialPoints(angle, cx, cy, inner, outer, 2, points);
      g.DrawLine(mTheme.dimText, points[0][0], points[0][1], points[1][0], points[1][1],
                 &mBlend, index == 0 || index == count - 1 ? 2.f : 1.25f);

      if (!labelled)
        continue;

      double value = pParam->GetMin();
      const char* text = pParam->GetDisplayTextAtIdx(index, &value);

      if (text == nullptr || *text == '\0')
        continue;

      const double range = pParam->GetMax() - pParam->GetMin();
      const double normalized =
        range > 0.0 ? std::clamp((value - pParam->GetMin()) / range, 0.0, 1.0) : fraction;
      const float labelAngle = -135.f + 270.f * static_cast<float>(normalized);
      const float radians = (labelAngle - 90.f) * 3.14159265358979323846f / 180.f;
      const IText labelStyle = IText(fontSize, EAlign::Center, mTheme.dimText)
                                 .WithFont(mTheme.fontBody);
      const float boxWidth = std::max(mTheme.textSmall * 2.5f, mRECT.W() * 0.24f);
      const float lx = std::clamp(cx + std::cos(radians) * labelRadius - boxWidth * 0.5f,
                                  mRECT.L, mRECT.R - boxWidth);
      const float ly = std::clamp(cy + std::sin(radians) * labelRadius - boxHeight * 0.5f,
                                  mRECT.T, mRECT.B - boxHeight);
      g.DrawText(labelStyle, FitText(g, text, labelStyle, boxWidth).Get(),
                 IRECT(lx, ly, lx + boxWidth, ly + boxHeight), &mBlend);
    }
  }

  void DrawZeroMark(::iplug::igraphics::IGraphics& g,
                    const ::iplug::igraphics::IColor& color)
  {
    using namespace ::iplug::igraphics;
    const float radius = GetRadius();
    const float cx = mWidgetBounds.MW();
    const float cy = mWidgetBounds.MH();
    float points[2][2];
    RadialPoints(0.f, cx, cy, radius * 0.88f, radius * 1.12f, 2, points);
    g.DrawLine(color, points[0][0], points[0][1], points[1][0], points[1][1], &mBlend, 2.f);
  }

  // iPlug's IVStyle defaults label/value text and the kX1 track-arc color to
  // black; the knob draws them from the Theme instead so they stay legible in
  // both modes.
  static ::iplug::igraphics::IVStyle ThemedStyle(const Theme& theme,
                                                 const ::iplug::igraphics::IVStyle& base)
  {
    const ::iplug::igraphics::IText labelText =
      ::iplug::igraphics::IText(theme.textSmall, ::iplug::igraphics::EVAlign::Top, theme.dimText)
        .WithFont(theme.fontBody);
    const ::iplug::igraphics::IText valueText =
      ::iplug::igraphics::IText(theme.textSmall, ::iplug::igraphics::EVAlign::Bottom, theme.text)
        .WithFont(theme.fontBody);
    ::iplug::igraphics::IVStyle themed = base;
    themed.labelText = labelText;
    themed.valueText = valueText;
    themed = themed.WithColor(::iplug::igraphics::kX1, theme.dimText);
    return themed;
  }

  const Theme& mTheme;
  int mKnobStyle = 0;
  bool mCenterFill = false;
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mMenu;
};
} // namespace galah::iplug
