#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/Buttons.h"
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/Icons.h"
#include "galahiplug/ListControl.h"
#include "galahiplug/Modal.h"
#include "galahiplug/TextEntryControl.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/** One entry shown in the preset browser. */
struct PresetMenuEntry
{
  std::string name;
  /** True for a user preset that can be deleted, false for the Default preset. */
  bool user = false;
};

/**
 * The product header's preset field: shows the loaded preset's name with a
 * dropdown chevron and calls OnOpen when clicked. The browser itself is
 * PresetMenuModal, which the app attaches on top of the editor.
 */
class PresetDropdownControl final : public ::iplug::igraphics::IControl
{
public:
  PresetDropdownControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  {
  }

  void SetName(const std::string& name)
  {
    mName = name;
    SetDirty(false);
  }

  const std::string& Name() const { return mName; }

  std::function<void()> OnOpen;

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    const bool hover = GetMouseIsOver() && !IsDisabled();
    g.FillRoundRect(mTheme.background, mRECT, 3.f);
    g.DrawRoundRect(hover ? mTheme.accent : mTheme.panelBorder, mRECT, 3.f, nullptr, 1.f);

    const float iconWidth = mTheme.textSmall + 6.f;
    const float inset = mTheme.padding;
    const IText nameText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
    const WDL_String fitted =
      FitText(g, mName.empty() ? "Default" : mName.c_str(), nameText,
               mRECT.W() - iconWidth - 2.f * inset);
    g.DrawText(nameText, fitted.Get(), mRECT.GetPadded(-inset, 0.f, -iconWidth, 0.f));

    const IText iconText =
      IText(mTheme.textSmall, EAlign::Center, hover ? mTheme.text : mTheme.dimText)
        .WithFont(kRemixIconFont);
    g.DrawText(iconText, kIconRiArrowDownSLine, mRECT.GetFromRight(iconWidth));
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressed = mod.L && !IsDisabled() && mRECT.Contains(x, y);
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& /*mod*/) override
  {
    if (!mPressed)
      return;

    mPressed = false;
    // Like the other buttons, release does not require mod.L: the button is
    // already up when the mouse-up event arrives.
    const bool clicked = !IsDisabled() && mRECT.Contains(x, y);
    SetDirty(false);

    if (clicked && OnOpen)
      OnOpen();
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressed = false;
  }

private:
  const Theme& mTheme;
  std::string mName = "Default";
  bool mPressed = false;
};

/**
 * Searchable preset browser opened from the header dropdown: a search field,
 * the filtered preset list (clicking a row loads it and closes), a name field
 * with SAVE for storing the current state as a user preset, and DELETE for the
 * loaded user preset (armed once before it removes the file).
 */
class PresetMenuModal final : public ModalPopupControl
{
public:
  PresetMenuModal(const ::iplug::igraphics::IRECT& bounds,
                   const ::iplug::igraphics::IRECT& panelBounds, const Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    SetAttachFunc(
      [this](::iplug::igraphics::IContainerBase*, const ::iplug::igraphics::IRECT&)
      { AttachRows(); });
    SetEscapeAction([this]() { Hide(true); });
  }

  /** Called with the preset name when a row is picked. */
  std::function<void(const std::string&)> OnLoad;
  /** Called with the typed name when SAVE is pressed; returns true when the
   *  preset was stored (the browser then closes). */
  std::function<bool(const std::string&)> OnSave;
  /** Called with the loaded user preset's name when deletion is confirmed. */
  std::function<void(const std::string&)> OnDelete;

  /** Shared confirmation dialog opened before deleting the loaded user preset. */
  void SetConfirmModal(ConfirmModal* confirm) { mConfirm = confirm; }

  /** Replaces the list and marks which entry is currently loaded. */
  void SetPresets(const std::vector<PresetMenuEntry>& presets, const std::string& current)
  {
    mPresets = presets;
    mCurrent = current;
    mCurrentIsUser = false;

    for (const PresetMenuEntry& entry : presets)
    {
      if (entry.name == current)
        mCurrentIsUser = entry.user;
    }

    if (mList != nullptr)
    {
      mList->SetItems(MakeItems());
      mList->SetFilter("");
      mList->SetSelected(current);
    }

    ResetForOpen();
  }

  /** Clears the search and new-name fields; called when the dropdown opens. */
  void ResetForOpen()
  {
    if (mSearch != nullptr)
      mSearch->SetText("");

    if (mNameEntry != nullptr)
      mNameEntry->SetText("");

    UpdateDeleteState();
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    DrawChrome(g);
    const float inset = mTheme.padding + 2.f;
    const float titleHeight = mTheme.textLarge + mTheme.padding;
    g.DrawText(IText(mTheme.textLarge, EAlign::Center, mTheme.text).WithFont(mTheme.fontDisplay),
               "PRESETS",
               IRECT(mPanelBounds.L + inset, mPanelBounds.T + mTheme.padding,
                     mPanelBounds.R - inset, mPanelBounds.T + mTheme.padding + titleHeight));
  }

private:
  ::iplug::igraphics::IText ButtonText() const
  {
    return ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                      mTheme.text)
      .WithFont(mTheme.fontBody);
  }

  std::vector<ListItem> MakeItems() const
  {
    std::vector<ListItem> items;

    for (const PresetMenuEntry& entry : mPresets)
      items.push_back({entry.name, entry.name, "", false, ""});

    return items;
  }

  void AttachRows()
  {
    using namespace ::iplug::igraphics;
    const float inset = mTheme.padding + 2.f;
    const float gap = mTheme.padding * 0.75f;
    const float rowHeight = mTheme.textSmall + 10.f;
    const float titleHeight = mTheme.textLarge + mTheme.padding;
    const float closeWidth = mTheme.textSmall * 5.f;
    const float deleteWidth = mTheme.textSmall * 7.f;
    const IRECT content = mPanelBounds.GetPadded(-inset, -mTheme.padding, -inset, -mTheme.padding);
    IRECT column = content.GetReducedFromTop(titleHeight + mTheme.padding);

    mSearch = new TextEntryControl(column.GetFromTop(rowHeight), "", mTheme, "search presets...");
    mSearch->OnChange = [this](const char* query)
    {
      if (mList != nullptr)
        mList->SetFilter(query);
    };
    AddChildControl(mSearch);
    column = column.GetReducedFromTop(rowHeight + gap);

    // The list takes what the entry and button rows leave.
    const float reservedBelow = rowHeight + gap + rowHeight + gap;
    const float listHeight = std::max(rowHeight * 2.f, column.H() - reservedBelow);
    mList = new ListControl(column.GetFromTop(listHeight), mTheme, MakeItems());
    mList->SetSelected(mCurrent);
    mList->OnSelect = [this](const std::string& name)
    {
      Hide(true);

      if (OnLoad)
        OnLoad(name);
    };
    AddChildControl(mList);
    column = column.GetReducedFromTop(listHeight + gap);

    // New preset name plus SAVE.
    const IRECT saveRow = column.GetFromTop(rowHeight);
    column = column.GetReducedFromTop(rowHeight + gap);
    const IRECT saveRect = saveRow.GetFromRight(closeWidth);
    mNameEntry = new TextEntryControl(saveRow.GetReducedFromRight(closeWidth + gap), "", mTheme,
                                       "new preset name...");
    AddChildControl(mNameEntry);
    AddChildControl(new ActionButtonControl(
      saveRect,
      [this](IControl*)
      {
        if (mNameEntry == nullptr)
          return;

        const std::string name = mNameEntry->Text();

        if (OnSave && OnSave(name))
        {
          mNameEntry->SetText("");
          Hide(true);
        }
      },
      "SAVE", mTheme, mTheme.header, ButtonText()));

    // DELETE (asks the shared confirmation modal) and CLOSE.
    const IRECT bottomRow = column.GetFromTop(rowHeight);
    mDeleteButton = new ActionButtonControl(
      bottomRow.GetFromLeft(deleteWidth),
      [this](IControl*)
      {
        if (!mCurrentIsUser)
          return;

        ShowDeleteConfirm();
      },
      "DELETE", mTheme, mTheme.header, ButtonText());
    AddChildControl(mDeleteButton);
    AddChildControl(new ActionButtonControl(bottomRow.GetFromRight(closeWidth),
                                             [this](IControl*) { Hide(true); }, "CLOSE",
                                             mTheme, mTheme.header, ButtonText()));

    UpdateDeleteState();
  }

  void UpdateDeleteState()
  {
    if (mDeleteButton == nullptr)
      return;

    mDeleteButton->SetDisabled(!mCurrentIsUser);
  }

  void ShowDeleteConfirm()
  {
    const std::string current = mCurrent;
    const std::string body = "Delete \"" + current + "\"? This cannot be undone.";

    if (mConfirm == nullptr || GetModalStack() == nullptr)
    {
      Hide(true);

      if (OnDelete)
        OnDelete(current);

      return;
    }

    mConfirm->Show(
      "Delete preset?", body.c_str(), "DELETE",
      [this, current]()
      {
        Hide(true);

        if (OnDelete)
          OnDelete(current);
      });
    GetModalStack()->Open(mConfirm);
  }

  const Theme& mTheme;
  std::vector<PresetMenuEntry> mPresets;
  std::string mCurrent = "Default";
  bool mCurrentIsUser = false;
  ConfirmModal* mConfirm = nullptr;
  TextEntryControl* mSearch = nullptr;
  ListControl* mList = nullptr;
  TextEntryControl* mNameEntry = nullptr;
  ActionButtonControl* mDeleteButton = nullptr;
};
} // namespace galah::iplug
