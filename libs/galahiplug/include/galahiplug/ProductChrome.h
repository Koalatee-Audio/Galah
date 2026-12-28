#pragma once

#include <algorithm>

#include "galahiplug/Icons.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Geometry of the fixed product chrome drawn over the document UI, shared by
 * galahhost (the real controls) and GalahLab (the layout placeholders) so the
 * designed layout reserves the same space the shipped product covers.
 *
 * The measurements come from Theme::chrome (derived from the type scale and
 * padding by Theme::ResetChrome()), and `scale` shrinks the chrome with the
 * lab's fitted preview.
 *
 * The header spans the full width at the top and carries the centred preset
 * dropdown. The footer spans the full width at the bottom and carries the
 * standalone app's status readout on the left, then the input Mono/Stereo toggle
 * and the settings button on the right.
 */

inline ::iplug::igraphics::IRECT ProductHeaderBounds(const ::iplug::igraphics::IRECT& editor,
                                                    const Theme& theme, float scale = 1.f)
{
  const float height = theme.chrome.headerHeight * scale;
  return ::iplug::igraphics::IRECT(editor.L, editor.T, editor.R, editor.T + height);
}

inline ::iplug::igraphics::IRECT ProductFooterBounds(const ::iplug::igraphics::IRECT& editor,
                                                    const Theme& theme, float scale = 1.f)
{
  const float height = theme.chrome.footerHeight * scale;
  return ::iplug::igraphics::IRECT(editor.L, editor.B - height, editor.R, editor.B);
}

inline ::iplug::igraphics::IRECT ProductPresetDropdownBounds(
  const ::iplug::igraphics::IRECT& editor, const Theme& theme, float scale = 1.f)
{
  const ::iplug::igraphics::IRECT header = ProductHeaderBounds(editor, theme, scale);
  const float margin = theme.chrome.sideMargin * scale;
  const float width =
    std::max(0.f, std::min(theme.chrome.dropdownMaxWidth * scale, header.W() - 2.f * margin));
  const float height = std::min(theme.chrome.dropdownHeight * scale, header.H());
  return ::iplug::igraphics::IRECT(header.MW() - width * 0.5f, header.MH() - height * 0.5f,
                                    header.MW() + width * 0.5f, header.MH() + height * 0.5f);
}

inline ::iplug::igraphics::IRECT ProductSettingsButtonBounds(
  const ::iplug::igraphics::IRECT& editor, const Theme& theme, float scale = 1.f)
{
  const ::iplug::igraphics::IRECT footer = ProductFooterBounds(editor, theme, scale);
  const float size = std::min(theme.chrome.settingsButtonSize * scale, footer.H());
  const float inset = theme.chrome.settingsButtonInset * scale;
  return ::iplug::igraphics::IRECT(footer.R - inset - size, footer.MH() - size * 0.5f,
                                    footer.R - inset, footer.MH() + size * 0.5f);
}

inline ::iplug::igraphics::IRECT ProductInputButtonBounds(
  const ::iplug::igraphics::IRECT& editor, const Theme& theme, float scale = 1.f)
{
  const ::iplug::igraphics::IRECT settings = ProductSettingsButtonBounds(editor, theme, scale);
  const float size = settings.W();
  const float gap = theme.chrome.settingsButtonInset * scale * 2.f;
  return ::iplug::igraphics::IRECT(settings.L - gap - size, settings.T,
                                    settings.L - gap, settings.B);
}

inline ::iplug::igraphics::IRECT ProductStatusBounds(const ::iplug::igraphics::IRECT& editor,
                                                    const Theme& theme, float scale = 1.f)
{
  const ::iplug::igraphics::IRECT footer = ProductFooterBounds(editor, theme, scale);
  const ::iplug::igraphics::IRECT input = ProductInputButtonBounds(editor, theme, scale);
  const float left = footer.L + theme.chrome.sideMargin * scale;
  return ::iplug::igraphics::IRECT(left, footer.T,
                                    std::max(left, input.L - theme.padding * scale),
                                    footer.B);
}

/** Dropdown panel anchored under the header's preset field. */
inline ::iplug::igraphics::IRECT ProductPresetMenuBounds(const ::iplug::igraphics::IRECT& editor,
                                                        const Theme& theme, float scale = 1.f)
{
  const ::iplug::igraphics::IRECT dropdown = ProductPresetDropdownBounds(editor, theme, scale);
  const float margin = theme.chrome.sideMargin * scale;
  const float width =
    std::max(0.f, std::min(theme.chrome.menuMaxWidth * scale, editor.W() - 2.f * margin));
  const float available = std::max(0.f, editor.B - dropdown.B - 2.f * margin);
  const float height = std::min(theme.chrome.menuMaxHeight * scale, available);
  const float left = std::clamp(dropdown.MW() - width * 0.5f, editor.L + margin,
                                 std::max(editor.L + margin, editor.R - margin - width));
  const float top = dropdown.B + theme.chrome.settingsButtonInset * scale;
  return ::iplug::igraphics::IRECT(left, top, left + width, top + height);
}

/**
 * Non-interactive placeholder for the product chrome in GalahLab's layout tab:
 * draws the header strip with its centred preset field and, for an app-format
 * product, the footer strip with the status readout and settings glyph. It
 * ignores the mouse so box-drag edits reach the layout control underneath.
 */
class ProductChromePlaceholderControl final : public ::iplug::igraphics::IControl
{
public:
  ProductChromePlaceholderControl(const ::iplug::igraphics::IRECT& bounds, const Theme& theme,
                                   float scale = 1.f, bool showFooter = true)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  , mScale(scale)
  , mShowFooter(showFooter)
  {
    mIgnoreMouse = true;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    using namespace ::iplug::igraphics;
    const float scale = mScale;
    const IText text =
      IText(mTheme.textSmall * scale, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText icon =
      IText(mTheme.textSmall * scale, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont);

    const IRECT header = ProductHeaderBounds(mRECT, mTheme, scale);
    g.FillRect(mTheme.header, header);
    g.DrawLine(mTheme.panelBorder, header.L, header.B, header.R, header.B, nullptr, 1.f);

    const IRECT dropdown = ProductPresetDropdownBounds(mRECT, mTheme, scale);
    g.FillRoundRect(mTheme.background, dropdown, 3.f);
    g.DrawRoundRect(mTheme.panelBorder, dropdown, 3.f, nullptr, 1.f);
    const float inset = mTheme.padding * scale;
    const float iconWidth = (mTheme.textSmall + 6.f) * scale;
    g.DrawText(text, "PRESET", dropdown.GetPadded(-inset, 0.f, -iconWidth, 0.f));
    g.DrawText(icon, kIconRiArrowDownSLine, dropdown.GetFromRight(iconWidth));

    if (!mShowFooter)
      return;

    const IRECT footer = ProductFooterBounds(mRECT, mTheme, scale);
    g.FillRect(mTheme.header, footer);
    g.DrawLine(mTheme.panelBorder, footer.L, footer.T, footer.R, footer.T, nullptr, 1.f);

    const IRECT status = ProductStatusBounds(mRECT, mTheme, scale);
    g.DrawText(text, "CPU --%   -- ms", status);
    const IText inputIcon =
      IText(mTheme.textSmall * scale, EAlign::Center, mTheme.dimText).WithFont(kFontaudioFont);
    g.DrawText(inputIcon, kIconFauStereo, ProductInputButtonBounds(mRECT, mTheme, scale));
    g.DrawText(icon, kIconRiSettings3Line, ProductSettingsButtonBounds(mRECT, mTheme, scale));
  }

private:
  const Theme& mTheme;
  float mScale = 1.f;
  bool mShowFooter = true;
};
} // namespace galah::iplug
