#pragma once

#include <functional>
#include <string>

#include "galahiplug/Theme.h"
#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/**
 * Layout editing overlay for the UI preview: draws every element as a box and
 * drags it (body) or resizes it (bottom-right handle) in the spec's
 * coordinates. The new bounds are reported on mouse up, so the owner updates
 * the document once per gesture instead of once per frame.
 */
class UiLayoutControl final : public ::iplug::igraphics::IControl
{
public:
  using ChangeFunc =
    std::function<void(const std::string& id, const ::iplug::igraphics::IRECT& bounds)>;

  UiLayoutControl(const ::iplug::igraphics::IRECT& bounds, const UiSpec& spec,
                  const Theme& theme);

  void Draw(::iplug::igraphics::IGraphics& g) override;
  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseDrag(float x, float y, float dX, float dY,
                   const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;

  ChangeFunc OnChange;

  void SetSelected(const std::string& id)
  {
    mSelected = id;
    SetDirty(false);
  }

private:
  enum class DragMode
  {
    None,
    Move,
    Resize
  };

  /** The spec area fitted inside the control. */
  ::iplug::igraphics::IRECT Frame() const;
  float Scale() const;
  ::iplug::igraphics::IRECT ScreenBounds(const UiElement& element) const;
  ::iplug::igraphics::IRECT HandleBounds(const ::iplug::igraphics::IRECT& bounds) const;

  const UiSpec& mSpec;
  const Theme& mTheme;
  std::string mSelected;
  DragMode mMode = DragMode::None;
  int mIndex = -1;
  bool mDragging = false;
  ::iplug::igraphics::IRECT mDragged;
  float mGrabX = 0.f;
  float mGrabY = 0.f;
};
} // namespace galah::iplug
