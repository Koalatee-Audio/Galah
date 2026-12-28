#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/SegmentStripControl.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * A row of mutually exclusive choices bound to one stepped parameter.
 * SegmentStripControl supplies the geometry; the labels come from the caller
 * ("Clean"/"Dirty"), so a product is never stuck with "A/B". An empty strip
 * label leaves the row with segments only.
 */
class ChoiceStripControl final : public SegmentStripControl
{
public:
  ChoiceStripControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx,
                     const ::iplug::igraphics::IText& textStyle, const Theme& theme,
                     std::vector<std::string> labels, std::string stripLabel = {})
  : SegmentStripControl(bounds, {paramIdx}, textStyle, theme, theme.accent, theme.panel)
  , mLabels(std::move(labels))
  , mStripLabel(std::move(stripLabel))
  {
  }

protected:
  int NumSegments() const override
  {
    return std::max(1, static_cast<int>(mLabels.size()));
  }

  const char* StripLabel() const override { return mStripLabel.c_str(); }

  const char* SegmentLabel(int segment) const override
  {
    if (segment < 0 || segment >= static_cast<int>(mLabels.size()))
      return "";

    return mLabels[static_cast<std::size_t>(segment)].c_str();
  }

  bool IsSegmentActive(int segment) const override
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = param != nullptr ? param->FromNormalized(GetValue()) : GetValue();
    return segment == static_cast<int>(std::lround(value - min));
  }

  void ActivateSegment(int segment) override
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = min + static_cast<double>(segment);
    // Control values are normalized; the parameter converts to real units.
    SetValueFromUserInput(param != nullptr ? param->ToNormalized(value) : value);
    SetDirty(false);
  }

private:
  std::vector<std::string> mLabels;
  std::string mStripLabel;
};

/**
 * A physical multi-position toggle bound to one stepped parameter: a chrome
 * bezel with a bat lever that rests at the active position, and a label per
 * position beside it. Clicking a label selects it; clicking the bezel advances
 * to the next position. This is the amp/pedal-style switch, as opposed to the
 * flat ChoiceStripControl.
 */
class ToggleSwitchControl final : public ::iplug::igraphics::IControl
{
public:
  ToggleSwitchControl(const ::iplug::igraphics::IRECT& bounds, int paramIdx, const Theme& theme,
                      std::vector<std::string> labels)
  : ::iplug::igraphics::IControl(bounds, paramIdx)
  , mTheme(theme)
  , mLabels(std::move(labels))
  {
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::igraphics::IRECT bezel = BezelBounds();
    const float radius = 0.5f * std::min(bezel.W(), bezel.H()) * 0.9f;
    const float cx = bezel.MW();
    const float cy = bezel.MH();

    // Metal bezel, then the cap the lever sits in.
    g.FillCircle(mTheme.panelBorder, cx, cy, radius, pBlend);
    g.FillCircle(mTheme.header, cx, cy, radius * 0.86f, pBlend);
    g.DrawCircle(mTheme.dimText, cx, cy, radius * 0.86f, pBlend, 1.f);

    const int count = NumPositions();
    const int active = ActivePosition();
    const float angle = count > 1 ? -kMaxAngle + 2.f * kMaxAngle * static_cast<float>(active) /
                                                  static_cast<float>(count - 1)
                                : 0.f;
    const float length = radius * 0.95f;
    const float tipX = cx + std::sin(angle) * length;
    const float tipY = cy - std::cos(angle) * length;

    g.DrawLine(mTheme.text, cx, cy, tipX, tipY, pBlend, 5.f);
    g.FillCircle(mTheme.text, tipX, tipY, 3.5f, pBlend);
    g.FillCircle(mTheme.dimText, cx, cy, 4.f, pBlend);

    const ::iplug::igraphics::IText text =
      ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near, mTheme.dimText)
        .WithFont(mTheme.fontBody);

    for (int position = 0; position < count; ++position)
    {
      g.DrawText(
        position == active ? text.WithFGColor(mTheme.text) : text, PositionLabel(position).c_str(),
        LabelBounds(position), pBlend);
    }
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled())
      return;

    for (int position = 0; position < NumPositions(); ++position)
    {
      if (LabelBounds(position).Contains(x, y))
      {
        Select(position);
        return;
      }
    }

    if (BezelBounds().Contains(x, y))
      Select((ActivePosition() + 1) % NumPositions());
  }

private:
  static constexpr float kMaxAngle = 0.6f; // Radians either side of vertical.

  ::iplug::igraphics::IRECT BezelBounds() const
  {
    return ::iplug::igraphics::IRECT(mRECT.L, mRECT.T, mRECT.L + mRECT.H(), mRECT.B);
  }

  ::iplug::igraphics::IRECT LabelBounds(int position) const
  {
    const ::iplug::igraphics::IRECT bezel = BezelBounds();
    const int count = NumPositions();
    const float height = mRECT.H() / static_cast<float>(count);
    return ::iplug::igraphics::IRECT(bezel.R + 6.f,
                                     mRECT.T + height * static_cast<float>(position),
                                     mRECT.R, mRECT.T + height * static_cast<float>(position + 1));
  }

  int NumPositions() const
  {
    const ::iplug::IParam* param = GetParam();

    if (!mLabels.empty())
      return static_cast<int>(mLabels.size());

    return param != nullptr ? std::max(1, static_cast<int>(std::lround(param->GetMax() -
                                                                       param->GetMin())) + 1)
                            : 1;
  }

  int ActivePosition() const
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = param != nullptr ? param->FromNormalized(GetValue()) : GetValue();
    return std::clamp(static_cast<int>(std::lround(value - min)), 0, NumPositions() - 1);
  }

  std::string PositionLabel(int position) const
  {
    if (position >= 0 && position < static_cast<int>(mLabels.size()))
      return mLabels[static_cast<std::size_t>(position)];

    return std::to_string(position);
  }

  void Select(int position)
  {
    const ::iplug::IParam* param = GetParam();
    const double min = param != nullptr ? param->GetMin() : 0.0;
    const double value = min + static_cast<double>(position);
    // Control values are normalized; the parameter converts to real units.
    SetValueFromUserInput(param != nullptr ? param->ToNormalized(value) : value);
    SetDirty(false);
  }

  const Theme& mTheme;
  std::vector<std::string> mLabels;
};
} // namespace galah::iplug
