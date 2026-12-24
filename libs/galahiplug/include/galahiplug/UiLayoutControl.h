#pragma once

#include <functional>
#include <string>
#include <vector>

#include "galahiplug/Theme.h"
#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/**
 * Layout editing overlay for the UI preview: draws every element as a box and
 * drags it (body) or resizes it (bottom-right handle) in the spec's
 * coordinates.
 *
 * Moves and resizes snap to a 4 px grid and to the other elements' edges and
 * centres, with alignment guides drawn while dragging; hold Alt to suspend
 * snapping and Shift to keep the aspect ratio while resizing. The arrow keys
 * nudge the selected element (Shift for 10 px).
 *
 * The new bounds are reported on mouse up (and per key press for a nudge), so
 * the owner updates the document once per gesture instead of once per frame.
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
  bool OnKeyDown(float x, float y, const ::iplug::IKeyPress& key) override;

  ChangeFunc OnChange;

  /** Called when a click selects an element, before any drag. */
  std::function<void(const std::string&)> OnSelect;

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

  /** Nearest alignment guide for one edge value, in spec coordinates. */
  bool AlignEdge(float& value, bool horizontal, float threshold, float& guide) const;

  /** Snaps a moved element and fills the alignment guides. */
  void SnapMove(float& left, float& top, float width, float height);

  /** Snaps a resized element's right/bottom edges; with keepAspect the width
   *  drives and the height follows the element's current ratio. */
  void SnapResize(float left, float top, float& width, float& height, bool keepAspect,
                  float aspect);

  const UiSpec& mSpec;
  const Theme& mTheme;
  std::string mSelected;
  DragMode mMode = DragMode::None;
  int mIndex = -1;
  bool mDragging = false;
  ::iplug::igraphics::IRECT mDragged;
  float mGrabX = 0.f;
  float mGrabY = 0.f;
  // Alignment guides in spec coordinates, drawn while dragging.
  std::vector<float> mGuidesX;
  std::vector<float> mGuidesY;
};
} // namespace galah::iplug
