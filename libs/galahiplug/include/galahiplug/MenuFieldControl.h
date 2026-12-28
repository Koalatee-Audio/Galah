#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * A field that picks one of a fixed list through iPlug's popup menu instead of
 * free text, so a document cannot be given an id that does not exist. Shows
 * the current value; "(none)" when it is empty.
 */
class MenuFieldControl final : public ::iplug::igraphics::IControl
{
public:
  MenuFieldControl(const ::iplug::igraphics::IRECT& bounds,
                   const ::iplug::igraphics::IText& text, const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mText(text)
  , mTheme(theme)
  {
  }

  void SetItems(std::vector<std::string> items) { mItems = std::move(items); }

  /** Text shown while the value is empty. */
  void SetEmptyLabel(const char* label) { mEmptyLabel = label != nullptr ? label : ""; }

  void SetValue(const std::string& value)
  {
    mValue = value;
    SetDirty(false);
  }

  const std::string& Value() const { return mValue; }

  std::function<void(const std::string&)> OnChange;

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRoundRect(mTheme.background, mRECT, 3.f);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 3.f, nullptr, 1.f);
    g.DrawText(mText, mValue.empty() ? mEmptyLabel : mValue.c_str(),
               mRECT.GetPadded(-6.f, 0.f, -6.f, 0.f));
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || !mRECT.Contains(x, y))
      return;

    mMenu = std::make_unique<::iplug::igraphics::IPopupMenu>();

    for (int index = 0; index < static_cast<int>(mItems.size()); ++index)
      mMenu->AddItem(new ::iplug::igraphics::IPopupMenu::Item(
        mItems[static_cast<std::size_t>(index)].c_str(), ::iplug::igraphics::IPopupMenu::Item::kNoFlags,
        index));

    GetUI()->CreatePopupMenu(*this, *mMenu, mRECT, 0);
  }

  void OnPopupMenuSelection(::iplug::igraphics::IPopupMenu* pSelectedMenu,
                            int /*valIdx*/) override
  {
    if (pSelectedMenu == nullptr)
      return;

    ::iplug::igraphics::IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

    if (item == nullptr)
      return;

    const int index = item->GetTag();

    if (index >= 0 && index < static_cast<int>(mItems.size()))
      mValue = mItems[static_cast<std::size_t>(index)];

    if (OnChange)
      OnChange(mValue);

    SetDirty(false);
  }

private:
  ::iplug::igraphics::IText mText;
  const Theme& mTheme;
  const char* mEmptyLabel = "(none)";
  std::vector<std::string> mItems;
  std::string mValue;
  // iPlug's popup control keeps a pointer to the menu, so it must outlive it.
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mMenu;
};
} // namespace galah::iplug
