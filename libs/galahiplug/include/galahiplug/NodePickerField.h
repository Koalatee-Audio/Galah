#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Parameter.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/** One selectable node reference: the numeric parameter value and its row label. */
struct NodePickerItem
{
  double value = 0.0;
  std::string label;
};

/**
 * One editable node-reference row: label on the left, a dropdown-style value
 * field on the right. Clicking the field opens a popup listing the currently
 * available targets (for example the graph's `level_probe` nodes). The items
 * provider is asked again for every draw and every open, so renames, additions
 * and removals show up without rebuilding the field. A value that is no longer
 * in the list is shown as "missing #<id>"; value 0 shows "(none)".
 *
 * Like ParameterField it is deliberately not an IControl: the owning canvas or
 * inspector gives it bounds and forwards popup completion.
 */
class NodePickerField
{
public:
  using ItemsFunc = std::function<std::vector<NodePickerItem>()>;
  using ChangeFunc = std::function<void(double)>;

  NodePickerField(galah::ParameterDesc desc, const Theme& theme, ItemsFunc items);

  void SetValue(double value) { mValue = value; }
  double Value() const { return mValue; }
  const galah::ParameterDesc& Desc() const { return mDesc; }
  /** Optional display label; empty shows the parameter id. */
  void SetLabel(std::string label) { mLabel = std::move(label); }
  void SetReadOnly(bool readOnly) { mReadOnly = readOnly; }
  bool IsReadOnly() const { return mReadOnly; }

  /** Preferred row height in pixels. */
  float Height() const;

  /** Draws the label and the selected node value within bounds. */
  void Draw(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& bounds) const;

  /** The clickable value area within bounds. */
  ::iplug::igraphics::IRECT ValueBounds(const ::iplug::igraphics::IRECT& bounds) const;

  /** Opens the popup menu of current choices. */
  void OpenEditor(::iplug::igraphics::IControl& control, const ::iplug::igraphics::IRECT& bounds);

  /** Handles a menu choice; false when dismissed or out of range. */
  bool CompleteMenu(::iplug::igraphics::IPopupMenu* pSelectedMenu);

  std::string DisplayText() const;

  ChangeFunc OnChange;

private:
  galah::ParameterDesc mDesc;
  std::string mLabel;
  const Theme& mTheme;
  ItemsFunc mItems;
  double mValue = 0.0;
  bool mReadOnly = false;
  // Snapshot taken when the menu opened, kept alive for iPlug's popup control.
  std::vector<NodePickerItem> mMenuItems;
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mMenu;
};
} // namespace galah::iplug
