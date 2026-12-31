#include "galahiplug/NodePickerField.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Icons.h"
#include "galahiplug/TextHelpers.h"

namespace galah::iplug
{
namespace
{
using ::iplug::igraphics::EAlign;
using ::iplug::igraphics::IGraphics;
using ::iplug::igraphics::IPopupMenu;
using ::iplug::igraphics::IRECT;
using ::iplug::igraphics::IText;
} // namespace

NodePickerField::NodePickerField(galah::ParameterDesc desc, const Theme& theme, ItemsFunc items)
: mDesc(std::move(desc))
, mTheme(theme)
, mItems(std::move(items))
, mValue(mDesc.defaultValue)
{
}

float NodePickerField::Height() const
{
  return mTheme.textSmall + 12.f;
}

IRECT NodePickerField::ValueBounds(const IRECT& bounds) const
{
  return bounds.GetFromRight(std::min(120.f, bounds.W() * 0.65f))
    .GetPadded(0.f, -3.f, 0.f, -3.f);
}

std::string NodePickerField::DisplayText() const
{
  const std::vector<NodePickerItem> items = mItems ? mItems() : std::vector<NodePickerItem>{};

  for (const NodePickerItem& item : items)
  {
    if (item.value == mValue)
      return item.label;
  }

  if (mValue == 0.0)
    return "(none)";

  if (std::isfinite(mValue) && std::floor(mValue) == mValue)
    return "missing #" + std::to_string(static_cast<unsigned long long>(mValue));

  return "(none)";
}

void NodePickerField::Draw(IGraphics& g, const IRECT& bounds) const
{
  const IRECT valueBounds = ValueBounds(bounds);
  g.DrawText(IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody),
             (mLabel.empty() ? mDesc.id : mLabel).c_str(),
             bounds.GetReducedFromRight(valueBounds.W() + 6.f));

  const ::iplug::igraphics::IColor color = mReadOnly ? mTheme.dimText : mTheme.text;
  g.FillRoundRect(mReadOnly ? mTheme.panel : mTheme.background, valueBounds, 3.f);
  g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(valueBounds), 3.f, nullptr, 1.f);

  const float chevronWidth = std::min(mTheme.textSmall + 4.f, valueBounds.W() * 0.3f);
  const IRECT textBounds = valueBounds.GetPadded(-4.f, 0.f, -chevronWidth, 0.f);
  const IText textStyle =
    IText(mTheme.textSmall, EAlign::Near, color).WithFont(mTheme.fontBody);
  const std::string text = DisplayText();
  g.DrawText(textStyle, FitText(g, text.c_str(), textStyle, textBounds.W()).Get(), textBounds);

  if (!mReadOnly)
  {
    const IText chevron =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont);
    g.DrawText(chevron, kIconRiArrowDownSLine, valueBounds.GetFromRight(chevronWidth));
  }
}

void NodePickerField::OpenEditor(::iplug::igraphics::IControl& control, const IRECT& bounds)
{
  if (mReadOnly)
    return;

  const IRECT valueBounds = ValueBounds(bounds);
  mMenuItems = mItems ? mItems() : std::vector<NodePickerItem>{};
  mMenu = std::make_unique<IPopupMenu>();

  if (mMenuItems.empty())
  {
    mMenu->AddItem(
      new IPopupMenu::Item("(no matching nodes)", IPopupMenu::Item::kNoFlags, -1));
  }
  else
  {
    for (int index = 0; index < static_cast<int>(mMenuItems.size()); ++index)
    {
      mMenu->AddItem(new IPopupMenu::Item(
        mMenuItems[static_cast<std::size_t>(index)].label.c_str(), IPopupMenu::Item::kNoFlags,
        index));
    }
  }

  control.GetUI()->CreatePopupMenu(control, *mMenu, valueBounds, 0);
}

bool NodePickerField::CompleteMenu(IPopupMenu* pSelectedMenu)
{
  if (pSelectedMenu == nullptr)
    return false;

  IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

  if (item == nullptr)
    return false;

  const int index = item->GetTag();

  if (index < 0 || index >= static_cast<int>(mMenuItems.size()))
    return false;

  mValue = mMenuItems[static_cast<std::size_t>(index)].value;

  if (OnChange)
    OnChange(mValue);

  return true;
}
} // namespace galah::iplug
