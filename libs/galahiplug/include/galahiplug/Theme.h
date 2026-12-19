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

  float textSmall = 14.f;
  float textNormal = 16.f;
  float textLarge = 20.f;
  float textTitle = 26.f;

  /** Font family for general UI text, loaded by the consumer with
   *  IGraphics::LoadFont(). Unset falls back to iPlug's default font. */
  const char* fontBody = nullptr;
  /** Font family for titles and the app wordmark. Unset falls back to
   *  iPlug's default font. */
  const char* fontDisplay = nullptr;
};

/** The standard dark theme. */
const Theme& DefaultDarkTheme();

/** The standard light theme. */
const Theme& DefaultLightTheme();

/** Applies the theme to iPlug's in-app popup menu control. */
void ThemePopupMenu(::iplug::igraphics::IPopupMenuControl& menu, const Theme& theme);
} // namespace galah::iplug
