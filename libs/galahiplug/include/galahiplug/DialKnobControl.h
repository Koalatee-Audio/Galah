#pragma once

#include <algorithm>
#include <utility>

#include "galahiplug/DrawHelpers.h"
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
                    ::iplug::igraphics::EDirection::Vertical)
  : ::iplug::igraphics::IVKnobControl(bounds, paramIdx, label, ThemedStyle(theme, style),
                                     valueIsEditable, valueInWidget, -135.f, 135.f, -135.f,
                                     direction)
  , mTheme(theme)
  {
  }

  DialKnobControl(const ::iplug::igraphics::IRECT& bounds,
                  ::iplug::igraphics::IActionFunction action, const Theme& theme,
                  const char* label = "",
                  const ::iplug::igraphics::IVStyle& style = ::iplug::igraphics::DEFAULT_STYLE,
                  bool valueIsEditable = false, bool valueInWidget = false,
                  ::iplug::igraphics::EDirection direction =
                    ::iplug::igraphics::EDirection::Vertical)
  : ::iplug::igraphics::IVKnobControl(bounds, std::move(action), label,
                                     ThemedStyle(theme, style), valueIsEditable, valueInWidget,
                                     -135.f, 135.f, -135.f, direction)
  , mTheme(theme)
  {
  }

  // PromptUserInput() would use IControl::mText, which is not the styled value
  // readout below the dial. Open the editor with the value style directly so
  // the field matches the rest of the UI.
  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mStyle.showValue && mValueBounds.Contains(x, y))
    {
      ::iplug::igraphics::IGraphics* pGraphics = GetUI();
      const ::iplug::IParam* pParam = GetParam(0);

      if (pGraphics != nullptr && pParam != nullptr)
      {
        WDL_String currentText;
        pParam->GetDisplay(currentText, false);

        if (GetPromptShowsParamLabel())
        {
          currentText.Append(" ");
          currentText.Append(pParam->GetLabel());
        }

        // Keep the full readout height so the entry text is not clipped.
        const ::iplug::igraphics::IText entryText =
          WithTextEntryColors(mStyle.valueText, mTheme)
            .WithVAlign(::iplug::igraphics::EVAlign::Middle);
        pGraphics->CreateTextEntry(*this, entryText, InsetTextEntryRect(mValueBounds, 2.f, 0.f),
                                   currentText.Get(), 0);
      }
    }
    else
    {
      ::iplug::igraphics::IKnobControlBase::OnMouseDown(x, y, mod);
    }

    SetDirty(false);
  }

  void DrawHandle(::iplug::igraphics::IGraphics& g,
                  const ::iplug::igraphics::IRECT& bounds) override
  {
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
};
} // namespace galah::iplug
