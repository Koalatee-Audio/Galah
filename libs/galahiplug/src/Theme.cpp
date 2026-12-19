#include "galahiplug/Theme.h"

namespace galah::iplug
{
const Theme& DefaultDarkTheme()
{
  static const Theme theme = [] {
    Theme value;
    value.mode = Theme::Mode::Dark;
    value.background = ::iplug::igraphics::IColor(255, 18, 20, 24);
    value.backdrop = ::iplug::igraphics::IColor(150, 8, 10, 14);
    value.panel = ::iplug::igraphics::IColor(255, 30, 33, 40);
    value.panelBorder = ::iplug::igraphics::IColor(190, 10, 12, 16);
    value.header = ::iplug::igraphics::IColor(255, 26, 29, 35);
    value.text = ::iplug::igraphics::IColor(255, 236, 238, 242);
    value.dimText = ::iplug::igraphics::IColor(255, 178, 186, 198);
    value.accent = ::iplug::igraphics::IColor(255, 112, 152, 208);
    value.danger = ::iplug::igraphics::IColor(255, 186, 66, 66);
    value.inputFill = ::iplug::igraphics::IColor(255, 28, 30, 36);
    value.inputText = ::iplug::igraphics::IColor(255, 236, 238, 242);
    value.nodeFill = ::iplug::igraphics::IColor(255, 38, 41, 48);
    value.nodeHeader = ::iplug::igraphics::IColor(255, 27, 29, 35);
    value.nodeBorder = ::iplug::igraphics::IColor(255, 60, 64, 74);
    value.wire = ::iplug::igraphics::IColor(255, 116, 124, 140);
    value.selection = ::iplug::igraphics::IColor(255, 82, 116, 160);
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
    value.backdrop = ::iplug::igraphics::IColor(130, 20, 22, 26);
    value.panel = ::iplug::igraphics::IColor(255, 255, 255, 255);
    value.panelBorder = ::iplug::igraphics::IColor(255, 180, 185, 195);
    value.header = ::iplug::igraphics::IColor(255, 222, 226, 232);
    value.text = ::iplug::igraphics::IColor(255, 20, 22, 26);
    value.dimText = ::iplug::igraphics::IColor(255, 90, 96, 106);
    value.accent = ::iplug::igraphics::IColor(255, 52, 96, 160);
    value.danger = ::iplug::igraphics::IColor(255, 180, 60, 60);
    value.inputFill = ::iplug::igraphics::IColor(255, 245, 246, 248);
    value.inputText = ::iplug::igraphics::IColor(255, 20, 22, 26);
    value.nodeFill = ::iplug::igraphics::IColor(255, 255, 255, 255);
    value.nodeHeader = ::iplug::igraphics::IColor(255, 228, 232, 238);
    value.nodeBorder = ::iplug::igraphics::IColor(255, 170, 176, 186);
    value.wire = ::iplug::igraphics::IColor(255, 120, 128, 140);
    value.selection = ::iplug::igraphics::IColor(255, 82, 116, 160);
    return value;
  }();

  return theme;
}

void ThemePopupMenu(::iplug::igraphics::IPopupMenuControl& menu, const Theme& theme)
{
  menu.SetPanelColor(theme.nodeFill);
  menu.SetPanelBorderColor(theme.panelBorder);
  menu.SetCellBackgroundColor(theme.selection);
  menu.SetItemColor(theme.text);
  menu.SetItemMouseoverColor(theme.text);
  menu.SetDisabledItemColor(theme.dimText);
  menu.SetSeparatorColor(theme.dimText);
}
} // namespace galah::iplug
