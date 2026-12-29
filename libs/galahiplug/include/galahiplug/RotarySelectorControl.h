#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Discrete rotary selector bound to one stepped parameter: a round pedal knob
 * with detent marks and a label around each position. Clicking a label selects
 * it; clicking or dragging the dial snaps to the nearest detent.
 */
class RotarySelectorControl final : public ::iplug::igraphics::IControl
{
public:
  RotarySelectorControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
                        std::vector<std::string> labels = {})
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mLabels(std::move(labels))
  {
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const int count = NumPositions();
    const bool hasLabels = !mLabels.empty();
    const float minDim = std::min(mRECT.W(), mRECT.H());
    const float radius = minDim * (hasLabels ? 0.27f : 0.34f);
    const float cx = mRECT.MW();
    const float cy = mRECT.MH();
    const float tickInner = radius * 0.86f;
    const float tickOuter = radius * 1.08f;
    const float labelSize = std::max(8.f, mTheme.textSmall * 0.8f);
    const IText labelText = IText(labelSize, EAlign::Center, mTheme.dimText)
                              .WithFont(mTheme.fontBody);

    // Bezel and cap, matching the footswitch family's metal/panel look.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius + 2.f, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.panel, cx, cy, radius * 0.79f, pBlend);
    g.DrawCircle(mTheme.dimText.WithOpacity(0.6f), cx, cy, radius * 0.79f, pBlend, 1.f);

    const int active = ActivePosition();
    const auto angleFor = [count](int position)
    {
      if (count <= 1)
        return 0.f;

      return -135.f + 270.f * static_cast<float>(position) /
                         static_cast<float>(count - 1);
    };
    const float activeAngle = angleFor(active);

    for (int position = 0; position < count; ++position)
    {
      const float angle = angleFor(position);
      float points[2][2];
      RadialPoints(angle, cx, cy, tickInner, tickOuter, 2, points);
      g.DrawLine(position == active ? mTheme.accent : mTheme.dimText,
                 points[0][0], points[0][1], points[1][0], points[1][1], pBlend,
                 position == active ? 3.f : 1.5f);

      if (!hasLabels)
        continue;

      const float radians = (angle - 90.f) * 3.14159265358979323846f / 180.f;
      const float labelRadius = radius * 1.34f + labelSize * 0.25f;
      const float lx = cx + std::cos(radians) * labelRadius;
      const float ly = cy + std::sin(radians) * labelRadius;
      const float boxWidth = std::max(labelSize * 2.2f, mRECT.W() * 0.24f);
      const float boxHeight = labelSize + 2.f;
      const IRECT box(std::clamp(lx - boxWidth * 0.5f, mRECT.L, mRECT.R - boxWidth),
                      std::clamp(ly - boxHeight * 0.5f, mRECT.T, mRECT.B - boxHeight),
                      std::clamp(lx - boxWidth * 0.5f, mRECT.L, mRECT.R - boxWidth) + boxWidth,
                      std::clamp(ly - boxHeight * 0.5f, mRECT.T, mRECT.B - boxHeight) +
                        boxHeight);
      const IText style = position == active ? labelText.WithFGColor(mTheme.text) : labelText;
      g.DrawText(style, FitText(g, LabelAt(position).c_str(), style, box.W()).Get(), box, pBlend);
    }

    // Pointer and centre cap.
    const float pointerLength = radius * 0.68f;
    const float radians = (activeAngle - 90.f) * 3.14159265358979323846f / 180.f;
    g.DrawLine(mTheme.text, cx, cy, cx + std::cos(radians) * pointerLength,
               cy + std::sin(radians) * pointerLength, pBlend, 3.5f);
    g.FillCircle(mTheme.header, cx, cy, std::max(3.f, radius * 0.14f), pBlend);
    g.FillCircle(mTheme.text, cx, cy, std::max(1.5f, radius * 0.06f), pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled())
      return;

    mDragging = true;
    SelectAngle(x, y);
  }

  void OnMouseDrag(float x, float y, float, float,
                   const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (mDragging && mod.L && !IsDisabled())
      SelectAngle(x, y);
  }

  void OnMouseUp(float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    mDragging = false;
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mDragging = false;
  }

private:
  int NumPositions() const
  {
    if (!mLabels.empty())
      return static_cast<int>(mLabels.size());

    const ::iplug::IParam* param = GetParam();
    return param != nullptr ? std::max(1, static_cast<int>(std::lround(param->GetMax() -
                                                                      param->GetMin())) +
                                            1)
                            : 1;
  }

  int ActivePosition() const
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = param != nullptr ? param->FromNormalized(GetValue()) : GetValue();
    return std::clamp(static_cast<int>(std::lround(value - min)), 0, NumPositions() - 1);
  }

  std::string LabelAt(int position) const
  {
    if (position >= 0 && position < static_cast<int>(mLabels.size()))
      return mLabels[static_cast<std::size_t>(position)];

    return std::to_string(position);
  }

  void SelectPosition(int position)
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = min + static_cast<double>(position);

    if (param != nullptr)
    {
      const double max = param->GetMax();
      const double clamped = std::clamp(value, std::min(min, max), std::max(min, max));
      SetValueFromUserInput(param->ToNormalized(clamped));
    }
    else
    {
      SetValueFromUserInput(static_cast<double>(position) /
                            static_cast<double>(std::max(1, NumPositions() - 1)));
    }

    SetDirty(false);
  }

  void SelectAngle(float x, float y)
  {
    const int count = NumPositions();
    const int current = ActivePosition();

    // Clicking a label picks that position directly.
    for (int position = 0; position < count; ++position)
    {
      if (LabelBounds(position).Contains(x, y))
      {
        SelectPosition(position);
        return;
      }
    }

    const float dx = x - mRECT.MW();
    const float dy = y - mRECT.MH();
    const float distance = std::sqrt(dx * dx + dy * dy);
    const float radius = std::min(mRECT.W(), mRECT.H()) * 0.5f;

    if (distance > radius)
      return;

    if (count <= 1)
    {
      SelectPosition(0);
      return;
    }

    const float degrees =
      std::atan2(dx, -dy) * 180.f / 3.14159265358979323846f;

    if (degrees < -150.f || degrees > 150.f)
    {
      // The bottom gap has no detent: keep the current position.
      if (current == ActivePosition())
        return;
    }

    const float normalized = std::clamp((degrees + 135.f) / 270.f, 0.f, 1.f);
    SelectPosition(static_cast<int>(std::lround(normalized * static_cast<float>(count - 1))));
  }

  ::iplug::igraphics::IRECT LabelBounds(int position) const
  {
    const int count = NumPositions();
    const bool hasLabels = !mLabels.empty();

    if (!hasLabels)
      return ::iplug::igraphics::IRECT();

    const float minDim = std::min(mRECT.W(), mRECT.H());
    const float radius = minDim * 0.27f;
    const float labelSize = std::max(8.f, mTheme.textSmall * 0.8f);
    const float boxWidth = std::max(labelSize * 2.2f, mRECT.W() * 0.24f);
    const float boxHeight = labelSize + 2.f;
    const float angle = count <= 1
                          ? 0.f
                          : -135.f + 270.f * static_cast<float>(position) /
                                        static_cast<float>(count - 1);
    const float radians = (angle - 90.f) * 3.14159265358979323846f / 180.f;
    const float labelRadius = radius * 1.34f + labelSize * 0.25f;
    const float lx = mRECT.MW() + std::cos(radians) * labelRadius;
    const float ly = mRECT.MH() + std::sin(radians) * labelRadius;
    const float left = std::clamp(lx - boxWidth * 0.5f, mRECT.L, mRECT.R - boxWidth);
    const float top = std::clamp(ly - boxHeight * 0.5f, mRECT.T, mRECT.B - boxHeight);
    return ::iplug::igraphics::IRECT(left, top, left + boxWidth, top + boxHeight);
  }

  const Theme& mTheme;
  std::vector<std::string> mLabels;
  bool mDragging = false;
};
} // namespace galah::iplug
