#pragma once

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/Icons.h"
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
  /** Draws an info affordance that calls OnInfo instead of OnSelect. */
  bool info = false;
  /** Optional glyph drawn before the label in the list's icon font. */
  std::string icon;
};

/**
 * Grouped, vertically scrollable list. Rows are flat text lines - the panel is
 * the only chrome, so it reads as a list rather than a stack of buttons - with
 * group headers, hover and selection highlights, wheel scrolling and a
 * scrollbar when the content overflows. One control draws and hit-tests every
 * row, so filtering never adds or removes child controls.
 */
class ListControl final : public ::iplug::igraphics::IControl
{
public:
  ListControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
              std::vector<ListItem> items, const char* iconFont = nullptr)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mItems(std::move(items))
  , mIconFont(iconFont)
  {
    Rebuild();
  }

  /** Called with the item id when a row is clicked. */
  std::function<void(const std::string&)> OnSelect;

  /** Called with the item id when a row's info affordance is clicked. */
  std::function<void(const std::string&)> OnInfo;

  /** Highlights an item (by id) as the current one; empty clears it. */
  void SetSelected(const std::string& id)
  {
    if (mSelectedId == id)
      return;

    mSelectedId = id;
    SetDirty(false);
  }

  const std::string& Selected() const { return mSelectedId; }

  /** Current vertical scroll offset in pixels. */
  float ScrollOffset() const { return mScrollY; }

  /** Restores a vertical scroll offset (clamped to the content). */
  void SetScrollOffset(float offset)
  {
    mScrollY = std::clamp(offset, 0.f, MaxScroll());
    SetDirty(false);
  }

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
    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    g.FillRoundRect(mTheme.background, mRECT, 4.f);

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
                                             bounds.B),
                   pBlend);
      }
      else
      {
        const bool selected = !IsDisabled() && row.id == mSelectedId;
        const ::iplug::igraphics::IBlend* pRowBlend = pBlend;

        // Selection is a raised row in the primary surface, with the palette's
        // text color; hover is the header strip.
        if (selected)
          g.FillRect(mTheme.panel, bounds);
        else if (!IsDisabled() && row.id == mHoverId)
          g.FillRect(mTheme.header, bounds);

        float textLeft = bounds.L + 18.f;

        if (!row.icon.empty() && mIconFont != nullptr)
        {
          g.DrawText(::iplug::igraphics::IText(mTheme.textSmall,
                                              ::iplug::igraphics::EAlign::Center,
                                              selected ? mTheme.text : mTheme.dimText)
                       .WithFont(mIconFont),
                     row.icon.c_str(),
                     ::iplug::igraphics::IRECT(bounds.L + 8.f, bounds.T, bounds.L + 30.f,
                                               bounds.B),
                     pRowBlend);
          textLeft = bounds.L + 34.f;
        }

        g.DrawText(::iplug::igraphics::IText(mTheme.textSmall,
                                            ::iplug::igraphics::EAlign::Near, mTheme.text)
                     .WithFont(mTheme.fontBody),
                   row.label.c_str(),
                   ::iplug::igraphics::IRECT(textLeft, bounds.T, bounds.R - 10.f,
                                             bounds.B),
                   pRowBlend);

        if (row.info)
          g.DrawText(::iplug::igraphics::IText(mTheme.textSmall,
                                              ::iplug::igraphics::EAlign::Center,
                                              mTheme.dimText)
                       .WithFont(kRemixIconFont),
                     kIconRiInformationLine, InfoBounds(row), pRowBlend);
      }
    }

    DrawScrollbar(g);
    // Border last: a partially scrolled row may reach the edge, and the frame
    // stays on top of it.
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 4.f, nullptr, 1.f);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    if (!mod.L || IsDisabled())
      return;

    const ::iplug::igraphics::IRECT track = TrackRect();
    const ::iplug::igraphics::IRECT thumb = ThumbRect();

    if (!thumb.Empty() && track.Contains(x, y))
    {
      mDragOffset = thumb.Contains(x, y) ? y - thumb.T : 0.5f * thumb.H();
      mDragging = true;
      ScrollToThumb(y - mDragOffset);
      return;
    }

    for (const Row& row : mRows)
    {
      if (row.header)
        continue;

      const ::iplug::igraphics::IRECT bounds = RowBounds(row);

      if (!bounds.Contains(x, y))
        continue;

      if (row.info && InfoBounds(row).Contains(x, y))
      {
        if (OnInfo)
          OnInfo(row.id);

        return;
      }

      mSelectedId = row.id;
      SetDirty(false);

      if (OnSelect)
        OnSelect(row.id);

      return;
    }
  }

  void OnMouseDrag(float, float y, float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    if (mDragging)
      ScrollToThumb(y - mDragOffset);
  }

  void OnMouseUp(float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    mDragging = false;
  }

  void OnMouseWheel(float, float, const ::iplug::igraphics::IMouseMod&, float d) override
  {
    if (IsDisabled())
      return;

    mScrollY = std::clamp(mScrollY - d * 40.f, 0.f, MaxScroll());
    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    ::iplug::igraphics::IControl::OnMouseOver(x, y, mod);

    std::string hover;

    if (!IsDisabled())
    {
      for (const Row& row : mRows)
      {
        if (!row.header && RowBounds(row).Contains(x, y))
        {
          hover = row.id;
          break;
        }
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
    std::string icon;
    ::iplug::igraphics::IRECT bounds; // document space, relative to the list top
    bool header = false;
    bool info = false;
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

  ::iplug::igraphics::IRECT InfoBounds(const Row& row) const
  {
    return RowBounds(row).GetFromRight(20.f);
  }

  float MaxScroll() const { return std::max(0.f, mContentHeight - mRECT.H() + 8.f); }

  ::iplug::igraphics::IRECT TrackRect() const
  {
    return ::iplug::igraphics::IRECT(mRECT.R - 9.f, mRECT.T + 4.f, mRECT.R - 3.f, mRECT.B - 4.f);
  }

  ::iplug::igraphics::IRECT ThumbRect() const
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float maxScroll = MaxScroll();

    if (maxScroll <= 0.f || mContentHeight <= 0.f)
      return ::iplug::igraphics::IRECT();

    const float thumbHeight = std::max(24.f, track.H() * mRECT.H() / mContentHeight);
    const float position = (track.H() - thumbHeight) * (mScrollY / maxScroll);
    return ::iplug::igraphics::IRECT(track.L, track.T + position, track.R,
                                     track.T + position + thumbHeight);
  }

  void ScrollToThumb(float thumbTop)
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float thumbHeight = ThumbRect().H();
    const float span = std::max(1.f, track.H() - thumbHeight);
    mScrollY = std::clamp((thumbTop - track.T) / span, 0.f, 1.f) * MaxScroll();
    SetDirty(false);
  }

  void DrawScrollbar(::iplug::igraphics::IGraphics& g) const
  {
    const ::iplug::igraphics::IRECT thumb = ThumbRect();

    if (thumb.Empty())
      return;

    g.FillRoundRect(mTheme.panel, TrackRect(), 3.f);
    g.FillRoundRect(mTheme.dimText, thumb, 3.f);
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
        mRows.push_back({group, group, {},
                         ::iplug::igraphics::IRECT(0.f, y, mRECT.W() - 6.f, y + kHeaderHeight),
                         true});
        y += kHeaderHeight;
      }
      else if (item.group.empty())
      {
        group.clear();
      }

      mRows.push_back({item.id, item.label, item.icon,
                       ::iplug::igraphics::IRECT(4.f, y, mRECT.W() - 12.f, y + kRowHeight),
                       false, item.info});
      y += kRowHeight;
    }

    mContentHeight = y + 4.f;
  }

  static constexpr float kHeaderHeight = 24.f;
  static constexpr float kRowHeight = 26.f;

  const Theme& mTheme;
  std::vector<ListItem> mItems;
  std::vector<Row> mRows;
  const char* mIconFont = nullptr;
  std::string mFilter;
  std::string mHoverId;
  std::string mSelectedId;
  float mScrollY = 0.f;
  float mContentHeight = 0.f;
  float mDragOffset = 0.f;
  bool mDragging = false;
};
} // namespace galah::iplug
