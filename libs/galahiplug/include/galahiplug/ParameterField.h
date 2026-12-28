#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "galah/Parameter.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * One editable parameter row: the label on the left, the value drawn as an
 * input field on the right, text entry for numbers and a menu for enumerated
 * (stepped or boolean + labelled) values.
 *
 * It is deliberately not an IControl: a canvas or inspector gives it bounds
 * and forwards text/menu completion, so the same field can be embedded
 * anywhere. Colors and text sizes come from the Theme.
 */
class ParameterField
{
public:
  using ChangeFunc = std::function<void(double)>;

  ParameterField(galah::ParameterDesc desc, const Theme& theme);

  void SetValue(double value) { mValue = value; }
  double Value() const { return mValue; }
  const galah::ParameterDesc& Desc() const { return mDesc; }
  /** Optional display label; empty shows the parameter id. */
  void SetLabel(std::string label) { mLabel = std::move(label); }
  /** A read-only field is driven by a control wire or written by its processor:
   *  it still shows the live value but does not open an editor. */
  void SetReadOnly(bool readOnly) { mReadOnly = readOnly; }
  bool IsReadOnly() const { return mReadOnly; }

  /** Preferred row height in pixels. */
  float Height() const;

  /** Draws the label and the value field within bounds. */
  void Draw(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& bounds) const;

  /** The clickable value area within bounds. */
  ::iplug::igraphics::IRECT ValueBounds(const ::iplug::igraphics::IRECT& bounds) const;

  /** Opens the right editor: a menu for enums, text entry otherwise. */
  void OpenEditor(::iplug::igraphics::IControl& control, const ::iplug::igraphics::IRECT& bounds);

  /**
   * For a stepped parameter with value labels the value is drawn as segments
   * (A|B|C). A click at x picks the segment and returns true; false means the
   * field is not a segment strip and the caller should open the editor.
   */
  bool ClickSegment(float x, const ::iplug::igraphics::IRECT& bounds);

  /** Handles the text entry result: parses, clamps and rounds. */
  bool CompleteText(const char* str);

  /** Handles a menu choice; false when the menu was dismissed. */
  bool CompleteMenu(::iplug::igraphics::IPopupMenu* pSelectedMenu);

  ChangeFunc OnChange;

private:
  std::string Format() const;
  /** True when the value could be drawn as a row of labelled segments. */
  bool IsSegmentField() const;
  /** IsSegmentField() and every label fits its segment at this width. */
  bool SegmentsFit(const ::iplug::igraphics::IRECT& bounds) const;
  /** Number of segments (and labels) shown for the current value. */
  int SegmentCount() const;

  galah::ParameterDesc mDesc;
  std::string mLabel;
  const Theme& mTheme;
  double mValue = 0.0;
  bool mReadOnly = false;
  // iPlug's popup control keeps a pointer to the menu, so it must outlive it.
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mMenu;
};
} // namespace galah::iplug
