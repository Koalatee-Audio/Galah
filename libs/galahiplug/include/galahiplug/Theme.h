#pragma once

#include "IControls.h"

namespace galah::iplug
{
struct UiTheme;

/**
 * One UI theme: dark or light mode, the shared palette, the type scale and the
 * font roles. Galah controls take a theme instead of hard-coded colors, so a
 * product can skin them by passing its own.
 *
 * The palette is semantic, not per-component: a control picks the role it
 * needs (surface, border, muted stroke...) instead of asking for a color named
 * after some other control.
 */
struct Theme
{
  enum class Mode
  {
    Dark,
    Light
  };

  Mode mode = Mode::Dark;

  /** Window and canvas background; also the recessed fill of input fields. */
  ::iplug::igraphics::IColor background;
  /** Raised surfaces: panels, node bodies, popup panels. */
  ::iplug::igraphics::IColor panel;
  /** Hairline borders and separators. */
  ::iplug::igraphics::IColor panelBorder;
  /** Header/footer strips and node headers. */
  ::iplug::igraphics::IColor header;
  /** Primary text. */
  ::iplug::igraphics::IColor text;
  /** Secondary text, wires, ports and other muted strokes. */
  ::iplug::igraphics::IColor dimText;
  /** Active/selected state, target lines and other highlighted strokes. */
  ::iplug::igraphics::IColor accent;
  /** Destructive actions and clipping. */
  ::iplug::igraphics::IColor danger;

  float textSmall = 14.f;
  float textNormal = 16.f;
  float textLarge = 20.f;
  float textTitle = 26.f;

  /** Standard inner padding between a control's border and its content. */
  float padding = 8.f;

  /** Font family for general UI text, loaded by the consumer with
   *  IGraphics::LoadFont(). Unset falls back to iPlug's default font. */
  const char* fontBody = nullptr;
  /** Font family for titles and the app wordmark. Unset falls back to
   *  iPlug's default font. */
  const char* fontDisplay = nullptr;

  /** Dimmed layer behind a modal popup, derived so it always matches. */
  ::iplug::igraphics::IColor Backdrop() const
  {
    return background.WithOpacity(0.6f);
  }
};

/** The standard dark theme. */
const Theme& DefaultDarkTheme();

/** The standard light theme. */
const Theme& DefaultLightTheme();

/** Swaps the theme's palette to the standard one for mode, keeping everything
 *  else (fonts, sizes, padding) that the caller customized. */
void SetThemeMode(Theme& theme, Theme::Mode mode);

/**
 * Applies a product document's theme: the base palette for its mode, then the
 * custom palette and type scale overrides when the mode is Custom. Fonts are
 * the caller's job, because Theme keeps pointers to names it does not own.
 */
void ApplyUiTheme(Theme& theme, const UiTheme& uiTheme);

/** Applies the theme to iPlug's in-app popup menu control. */
void ThemePopupMenu(::iplug::igraphics::IPopupMenuControl& menu, const Theme& theme);
} // namespace galah::iplug
