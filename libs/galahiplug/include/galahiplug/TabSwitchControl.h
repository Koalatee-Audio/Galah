#pragma once

#include "IControls.h"

namespace galah::iplug
{
/**
 * Tab switch that rounds both corners of each outer segment, so a group
 * matches the corner radius of the other Galah controls while the inner joins
 * stay square. iPlug2's EndsRounded shape only rounds the top corners of a
 * horizontal strip.
 */
class OuterRoundedTabSwitchControl : public ::iplug::igraphics::IVTabSwitchControl
{
public:
  using ::iplug::igraphics::IVTabSwitchControl::IVTabSwitchControl;

  void DrawButton(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& bounds,
                  bool pressed, bool mouseOver,
                  ::iplug::igraphics::IVTabSwitchControl::ETabSegment segment,
                  bool disabled) override
  {
    if (mDirection == ::iplug::igraphics::EDirection::Horizontal)
    {
      const bool roundLeft = segment == ::iplug::igraphics::IVTabSwitchControl::ETabSegment::Start;
      const bool roundRight = segment == ::iplug::igraphics::IVTabSwitchControl::ETabSegment::End;

      DrawPressableRectangle(g, bounds, pressed, mouseOver, disabled, roundLeft, roundRight,
                             roundLeft, roundRight);
    }
    else
    {
      ::iplug::igraphics::IVTabSwitchControl::DrawButton(g, bounds, pressed, mouseOver, segment,
                                                         disabled);
    }
  }
};
} // namespace galah::iplug
