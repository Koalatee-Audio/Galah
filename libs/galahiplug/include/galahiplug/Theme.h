#pragma once

#include "IControls.h"

namespace galah::iplug
{
/**
 * One UI theme: dark or light mode, the shared palette and the text sizes.
 * Galah controls take a theme instead of hard-coded colors, so a product can
 * skin them by passing its own.
 */
struct Theme
{
  enum class Mode
  {
    Dark,
    Light
  };

  Mode mode = Mode::Dark;

  ::iplug::igraphics::IColor background;
  /** Dimmed layer behind a modal popup. */
  ::iplug::igraphics::IColor backdrop;
  ::iplug::igraphics::IColor panel;
  ::iplug::igraphics::IColor panelBorder;
  ::iplug::igraphics::IColor header;
  ::iplug::igraphics::IColor text;
  ::iplug::igraphics::IColor dimText;
  ::iplug::igraphics::IColor accent;
  ::iplug::igraphics::IColor danger;
  ::iplug::igraphics::IColor inputFill;
  ::iplug::igraphics::IColor inputText;
  ::iplug::igraphics::IColor nodeFill;
  ::iplug::igraphics::IColor nodeHeader;
  ::iplug::igraphics::IColor nodeBorder;
  ::iplug::igraphics::IColor wire;
  ::iplug::igraphics::IColor selection;

  float textSmall = 12.f;
  float textNormal = 14.f;
  float textLarge = 18.f;
  float textTitle = 24.f;
};

/** The standard dark theme. */
const Theme& DefaultDarkTheme();

/** The standard light theme. */
const Theme& DefaultLightTheme();

/** Applies the theme to iPlug's in-app popup menu control. */
void ThemePopupMenu(::iplug::igraphics::IPopupMenuControl& menu, const Theme& theme);
} // namespace galah::iplug
