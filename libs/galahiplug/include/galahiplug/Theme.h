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
  /** Positive completion/healthy status. */
  ::iplug::igraphics::IColor success;
  /** Caution, stale results and rejected no-op actions. */
  ::iplug::igraphics::IColor warning;
  /**
   * Fixed material highlight (never part of the palette): lens hotspots,
   * metal reflections and the pill toggle knob. Defaults to white so a lit
   * LED keeps a white hotspot in light mode too.
   */
  ::iplug::igraphics::IColor highlight = ::iplug::igraphics::IColor(255, 255, 255, 255);

  float textSmall = 14.f;
  float textNormal = 16.f;
  float textLarge = 20.f;
  float textTitle = 26.f;

  /** Standard inner padding between a control's border and its content. */
  float padding = 8.f;

  /**
   * Product chrome measurements: the header band with the centred preset
   * dropdown, the standalone footer band with the status readout and settings
   * button, and the preset browser panel. ResetChrome() derives them from the
   * type scale and padding so a theme change scales the chrome with it; a
   * theme may set any field explicitly afterwards.
   */
  struct Chrome
  {
    /** Top band that carries the preset dropdown. */
    float headerHeight = 36.f;
    /** Bottom band that carries the status readout and settings button. */
    float footerHeight = 28.f;
    /** Height of the header's preset field. */
    float dropdownHeight = 24.f;
    /** Widest the preset field gets before the margins take over. */
    float dropdownMaxWidth = 240.f;
    /** Horizontal margin between the chrome and the editor edge. */
    float sideMargin = 12.f;
    /** Square size of the footer's settings button. */
    float settingsButtonSize = 24.f;
    /** Gap between the settings button and the footer's right edge. */
    float settingsButtonInset = 4.f;
    /** Size of the preset browser panel under the dropdown. */
    float menuMaxWidth = 304.f;
    float menuMaxHeight = 320.f;
  };
  Chrome chrome;

  /** Recomputes the chrome metrics from the type scale and padding: one text
   *  line plus field padding for the controls, and one control plus a thin
   *  margin for the bands. */
  void ResetChrome()
  {
    chrome.dropdownHeight = textSmall + 10.f;
    chrome.headerHeight = chrome.dropdownHeight + 12.f;
    chrome.dropdownMaxWidth = textNormal * 15.f;
    chrome.settingsButtonSize = textNormal + padding;
    chrome.footerHeight = chrome.settingsButtonSize + 4.f;
    chrome.settingsButtonInset = padding * 0.5f;
    chrome.sideMargin = padding + 4.f;
    chrome.menuMaxWidth = textNormal * 19.f;
    chrome.menuMaxHeight = textNormal * 20.f;
  }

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

/** True when the theme's background is visually dark. Use this for native
 *  window chrome (a custom palette may be dark even when the base mode is
 *  light). */
inline bool ThemeIsDark(const Theme& theme)
{
  const ::iplug::igraphics::IColor& color = theme.background;
  const float luminance = 0.2126f * static_cast<float>(color.R) +
                          0.7152f * static_cast<float>(color.G) +
                          0.0722f * static_cast<float>(color.B);
  return luminance < 128.f;
}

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
