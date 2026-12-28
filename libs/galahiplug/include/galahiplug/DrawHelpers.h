#pragma once

#include <algorithm>

#include "IControls.h"

namespace galah::iplug
{
/**
 * A 1 px stroke is centred on its path, so a frame drawn on the full control
 * rect spills half a pixel outside on every side. Inset the rect by half the
 * thickness so the frame's outer edge lands exactly on the nominal bounds and
 * every button family shares the same visual height.
 */
inline ::iplug::igraphics::IRECT FramedButtonRect(const ::iplug::igraphics::IRECT& bounds,
                                                 float thickness = 1.f)
{
  return bounds.GetPadded(-0.5f * thickness);
}

/** Contracts an entry rect so the edit field stays inside its button or item. */
inline ::iplug::igraphics::IRECT InsetTextEntryRect(const ::iplug::igraphics::IRECT& bounds,
                                                    float xInset = 2.f, float yInset = 2.f)
{
  const float x = std::min(xInset, bounds.W() * 0.25f);
  const float y = std::min(yInset, bounds.H() * 0.25f);
  return bounds.GetPadded(-x, -y, -x, -y);
}
} // namespace galah::iplug
