#include "galahiplug/Theme.h"

#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
const Theme& DefaultDarkTheme()
{
  static const Theme theme = [] {
    Theme value;
    value.mode = Theme::Mode::Dark;
    value.background = ::iplug::igraphics::IColor(255, 18, 20, 24);
    value.panel = ::iplug::igraphics::IColor(255, 38, 41, 48);
    value.panelBorder = ::iplug::igraphics::IColor(255, 60, 64, 74);
    value.header = ::iplug::igraphics::IColor(255, 26, 29, 35);
    value.text = ::iplug::igraphics::IColor(255, 236, 238, 242);
    value.dimText = ::iplug::igraphics::IColor(255, 178, 186, 198);
    // Dark fill here so light text reads on it; light mode uses the reverse.
    value.accent = ::iplug::igraphics::IColor(255, 52, 96, 160);
    value.danger = ::iplug::igraphics::IColor(255, 186, 66, 66);
    value.success = ::iplug::igraphics::IColor(255, 106, 191, 125);
    value.warning = ::iplug::igraphics::IColor(255, 224, 168, 74);
    value.ResetChrome();
    return value;
  }();

  return theme;
}

const Theme& DefaultLightTheme()
{
  static const Theme theme = [] {
    Theme value;
    value.mode = Theme::Mode::Light;
    value.background = ::iplug::igraphics::IColor(255, 236, 238, 242);
    value.panel = ::iplug::igraphics::IColor(255, 255, 255, 255);
    value.panelBorder = ::iplug::igraphics::IColor(255, 175, 180, 190);
    value.header = ::iplug::igraphics::IColor(255, 222, 226, 232);
    value.text = ::iplug::igraphics::IColor(255, 20, 22, 26);
    value.dimText = ::iplug::igraphics::IColor(255, 90, 96, 106);
    // Light fill here so dark text reads on it (the mirror of dark mode).
    value.accent = ::iplug::igraphics::IColor(255, 112, 152, 208);
    value.danger = ::iplug::igraphics::IColor(255, 180, 60, 60);
    value.success = ::iplug::igraphics::IColor(255, 52, 135, 78);
    value.warning = ::iplug::igraphics::IColor(255, 176, 110, 20);
    value.ResetChrome();
    return value;
  }();

  return theme;
}

void SetThemeMode(Theme& theme, Theme::Mode mode)
{
  const Theme& palette = mode == Theme::Mode::Light ? DefaultLightTheme() : DefaultDarkTheme();
  theme.mode = palette.mode;
  theme.background = palette.background;
  theme.panel = palette.panel;
  theme.panelBorder = palette.panelBorder;
  theme.header = palette.header;
  theme.text = palette.text;
  theme.dimText = palette.dimText;
  theme.accent = palette.accent;
  theme.danger = palette.danger;
  theme.success = palette.success;
  theme.warning = palette.warning;
}

void ApplyUiTheme(Theme& theme, const UiTheme& uiTheme)
{
  SetThemeMode(theme, uiTheme.mode == UiTheme::Mode::Light ? Theme::Mode::Light
                                                           : Theme::Mode::Dark);

  if (uiTheme.mode != UiTheme::Mode::Custom)
  {
    theme.ResetChrome();
    return;
  }

  const auto toColor = [](const UiColor& color)
  { return ::iplug::igraphics::IColor(color.a, color.r, color.g, color.b); };

  if (uiTheme.palette)
  {
    const UiPalette& palette = *uiTheme.palette;
    theme.background = toColor(palette.background);
    theme.panel = toColor(palette.panel);
    theme.panelBorder = toColor(palette.panelBorder);
    theme.header = toColor(palette.header);
    theme.text = toColor(palette.text);
    theme.dimText = toColor(palette.dimText);
    theme.accent = toColor(palette.accent);
    theme.danger = toColor(palette.danger);
  }

  if (uiTheme.sizes)
  {
    const UiTypeScale& sizes = *uiTheme.sizes;
    theme.textSmall = sizes.textSmall;
    theme.textNormal = sizes.textNormal;
    theme.textLarge = sizes.textLarge;
    theme.textTitle = sizes.textTitle;
  }

  // The chrome follows the (possibly custom) type scale.
  theme.ResetChrome();
}

void ThemePopupMenu(::iplug::igraphics::IPopupMenuControl& menu, const Theme& theme)
{
  menu.SetPanelColor(theme.panel);
  menu.SetPanelBorderColor(theme.panelBorder);
  menu.SetCellBackgroundColor(theme.accent);
  menu.SetItemColor(theme.text);
  menu.SetItemMouseoverColor(theme.text);
  menu.SetDisabledItemColor(theme.dimText);
  menu.SetSeparatorColor(theme.dimText);
}
} // namespace galah::iplug
