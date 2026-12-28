#pragma once

#include <algorithm>
#include <functional>
#include <string>
#include <utility>

#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * A file selection control: the current filename on the left and a browse
 * button on the right. The owning app supplies the browse callback (which
 * opens a file dialog and updates the bound exposed file); SetPath refreshes
 * the displayed name after the selection changes.
 */
class FileSelectorControl final : public ::iplug::igraphics::IControl
{
public:
  FileSelectorControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
                      const ::iplug::igraphics::IText& textStyle, std::string browseLabel,
                      std::function<void()> onBrowse, std::string path = {})
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mBrowseLabel(std::move(browseLabel))
  , mOnBrowse(std::move(onBrowse))
  {
    mText = textStyle;
    mText.mVAlign = ::iplug::igraphics::EVAlign::Middle;
    SetPath(path);
  }

  void SetPath(const std::string& path)
  {
    if (path == mPath)
      return;

    mPath = path;
    mFileName.clear();

    if (!path.empty())
    {
      const std::size_t slash = path.find_last_of("/\\");
      mFileName = slash == std::string::npos ? path : path.substr(slash + 1);
    }

    SetTooltip(path.c_str());

    SetDirty(false);
  }

  const std::string& Path() const { return mPath; }

  void SetOnBrowse(std::function<void()> onBrowse)
  {
    mOnBrowse = std::move(onBrowse);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    if (mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    const ::iplug::igraphics::IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;
    const ::iplug::igraphics::IRECT button = BrowseBounds();
    const ::iplug::igraphics::IRECT field =
      ::iplug::igraphics::IRECT(mRECT.L, mRECT.T, button.L - 6.f, mRECT.B);

    if (field.W() > 0.f)
    {
      g.FillRoundRect(mTheme.background, field, 4.f, pBlend);
      g.DrawRoundRect(mTheme.panelBorder, field, 4.f, pBlend, 1.f);

      const ::iplug::igraphics::IText nameText =
        mText.WithFGColor(mPath.empty() ? mTheme.dimText : mTheme.text);
      const std::string label = mPath.empty() ? std::string("No file selected") : mFileName;
      const WDL_String fitted =
        FitText(g, label.c_str(), nameText, field.W() - 4.f * mTheme.padding);
      g.DrawText(nameText, fitted.Get(),
                 field.GetPadded(-2.f * mTheme.padding, 0.f, -2.f * mTheme.padding, 0.f), pBlend);
    }

    ::iplug::igraphics::IColor fill = mTheme.header;

    if (mPressed)
      fill = mTheme.accent.WithContrast(0.2f);
    else if (mHover)
      fill = mTheme.accent.WithContrast(0.1f);

    g.FillRoundRect(fill, button, 4.f, pBlend);
    g.DrawRoundRect(mTheme.panelBorder, button, 4.f, pBlend, 1.f);

    const WDL_String fitted =
      FitText(g, mBrowseLabel.c_str(), mText, button.W() - 2.f * mTheme.padding);
    g.DrawText(mText, fitted.Get(), button, pBlend);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressed = mod.L && !IsDisabled() && BrowseBounds().Contains(x, y);
    SetDirty(false);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& /*mod*/) override
  {
    if (!mPressed)
      return;

    mPressed = false;

    if (BrowseBounds().Contains(x, y) && !IsDisabled() && mOnBrowse)
      mOnBrowse();

    SetDirty(false);
  }

  void OnMouseOver(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    ::iplug::igraphics::IControl::OnMouseOver(x, y, mod);
    const bool hover = BrowseBounds().Contains(x, y);

    if (hover != mHover)
    {
      mHover = hover;
      SetDirty(false);
    }
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressed = false;

    if (mHover)
    {
      mHover = false;
      SetDirty(false);
    }
  }

private:
  ::iplug::igraphics::IRECT BrowseBounds() const
  {
    const float width =
      std::min(110.f, std::max(64.f, mRECT.W() * 0.32f));
    return mRECT.GetFromRight(std::min(width, mRECT.W()));
  }

  const Theme& mTheme;
  ::iplug::igraphics::IText mText;
  std::string mBrowseLabel;
  std::function<void()> mOnBrowse;
  std::string mPath;
  std::string mFileName;
  bool mPressed = false;
  bool mHover = false;
};
} // namespace galah::iplug
