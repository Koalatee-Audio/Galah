#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/Theme.h"

namespace galah::iplug
{
/** One entry in a ListControl. */
struct ListItem
{
  /** Stable id handed back to the caller. */
  std::string id;
  /** Row text. */
  std::string label;
  /** Group header above the row; empty for no grouping. */
  std::string group;
};

/**
 * Grouped, vertically scrollable list. Rows are flat text lines - the panel is
 * the only chrome, so it reads as a list rather than a stack of buttons - with
 * group headers, a hover highlight and wheel scrolling. One control draws and
 * hit-tests every row, so filtering never adds or removes child controls.
 */
class ListControl final : public ::iplug::igraphics::IControl
{
public:
  ListControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
              std::vector<ListItem> items)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mItems(std::move(items))
  {
    Rebuild();
  }

  /** Called with the item id when a row is clicked. */
  std::function<void(const std::string&)> OnSelect;

  void SetItems(std::vector<ListItem> items)
  {
    mItems = std::move(items);
    mScrollY = 0.f;
    Rebuild();
    SetDirty(false);
  }

  /** Case-insensitive substring match on the row label or its group. */
  void SetFilter(const char* query)
  {
    mFilter = query != nullptr ? query : "";
    mScrollY = 0.f;
    Rebuild();
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRoundRect(mTheme.background, mRECT, 4.f);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 4.f, nullptr, 1.f);

    for (const Row& row : mRows)
    {
      const ::iplug::igraphics::IRECT bounds = RowBounds(row);

      if (bounds.B <= mRECT.T || bounds.T >= mRECT.B)
        continue;

      if (row.header)
      {
        g.DrawText(::iplug::igraphics::IText(mTheme.textSmall,
                                            ::iplug::igraphics::EAlign::Near,
                                            mTheme.dimText)
                     .WithFont(mTheme.fontBody),
                   row.label.c_str(),
                   ::iplug::igraphics::IRECT(bounds.L + 10.f, bounds.T, bounds.R - 10.f,
                                             bounds.B));
      }
      else
      {
        if (row.id == mHoverId)
          g.FillRect(mTheme.header, bounds);

        g.DrawText(::iplug::igraphics::IText(mTheme.textSmall,
                                            ::iplug::igraphics::EAlign::Near, mTheme.text)
                     .WithFont(mTheme.fontBody),
                   row.label.c_str(),
                   ::iplug::igraphics::IRECT(bounds.L + 18.f, bounds.T, bounds.R - 10.f,
                                             bounds.B));
      }
    }
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L)
      return;

    for (const Row& row : mRows)
    {
      if (!row.header && RowBounds(row).Contains(x, y))
      {
        if (OnSelect)
          OnSelect(row.id);

        return;
      }
    }
  }

  void OnMouseWheel(float, float, const ::iplug::igraphics::IMouseMod&, float d) override
  {
    const float maxScroll = std::max(0.f, mContentHeight - mRECT.H() + 8.f);
    mScrollY = std::clamp(mScrollY - d * 40.f, 0.f, maxScroll);
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    ::iplug::igraphics::IControl::OnMouseOver(x, y, mod);

    std::string hover;

    for (const Row& row : mRows)
    {
      if (!row.header && RowBounds(row).Contains(x, y))
      {
        hover = row.id;
        break;
      }
    }

    if (hover != mHoverId)
    {
      mHoverId = std::move(hover);
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();

    if (!mHoverId.empty())
    {
      mHoverId.clear();
      SetDirty(false);
    }
  }

private:
  struct Row
  {
    std::string id;
    std::string label;
    ::iplug::igraphics::IRECT bounds; // document space, relative to the list top
    bool header = false;
  };

  static std::string Lower(std::string text)
  {
    for (char& character : text)
      character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

    return text;
  }

  ::iplug::igraphics::IRECT RowBounds(const Row& row) const
  {
    return row.bounds.GetTranslated(mRECT.L, mRECT.T - mScrollY);
  }

  void Rebuild()
  {
    mRows.clear();
    mHoverId.clear();
    const std::string needle = Lower(mFilter);
    std::string group;
    float y = 4.f;

    for (const ListItem& item : mItems)
    {
      if (!needle.empty() && Lower(item.label).find(needle) == std::string::npos &&
          Lower(item.group).find(needle) == std::string::npos)
        continue;

      if (!item.group.empty() && item.group != group)
      {
        if (!mRows.empty())
          y += 4.f;

        group = item.group;
        mRows.push_back({group, group,
                         ::iplug::igraphics::IRECT(0.f, y, mRECT.W(), y + kHeaderHeight), true});
        y += kHeaderHeight;
      }
      else if (item.group.empty())
      {
        group.clear();
      }

      mRows.push_back(
        {item.id, item.label, ::iplug::igraphics::IRECT(4.f, y, mRECT.W() - 4.f, y + kRowHeight),
         false});
      y += kRowHeight;
    }

    mContentHeight = y + 4.f;
  }

  static constexpr float kHeaderHeight = 24.f;
  static constexpr float kRowHeight = 26.f;

  const Theme& mTheme;
  std::vector<ListItem> mItems;
  std::vector<Row> mRows;
  std::string mFilter;
  std::string mHoverId;
  float mScrollY = 0.f;
  float mContentHeight = 0.f;
};
} // namespace galah::iplug
