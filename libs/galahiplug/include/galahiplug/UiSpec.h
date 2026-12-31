#pragma once

#include <optional>
#include <string>
#include <vector>

#include "galah/Product.h"

namespace galah::iplug
{
/** Element kinds a product UI spec can place. */
enum class UiElementType
{
  Knob,
  Slider,
  Button,
  /** Borderless icon action button (IconButtonControl); binds an action. */
  IconButton,
  Toggle,
  Meter,
  Label,
  Panel,
  Tab,
  /** Pedal footswitch: drives the app's bypass, no exposed parameter. */
  Footswitch,
  /** Indicator light: shows the bypass state. */
  Led,
  /** Bitmap from the product's resources; binds to no parameter. */
  Image,
  /** Current filename label plus a browse button; binds to an exposed file
   *  id's path in `parameter`. */
  FileSelector,
  /** Two-state icon toggle bound to a Boolean or two-state stepped parameter. */
  IconToggle,
  /** Tuner display fed by a pitch detector's frequency/level outputs. */
  Tuner
};

/** Lowercase name used in the JSON and for diagnostics. */
const char* UiElementTypeName(UiElementType type);

/** Finds a type by its lowercase name; false when unknown. */
bool UiElementTypeFromName(const char* name, UiElementType& type);

/**
 * One RGBA color as plain document data. The spec codec is headless (the unit
 * tests compile it without iPlug), so it stores its own color instead of
 * iPlug's IColor; the UI layer converts.
 */
struct UiColor
{
  int r = 0;
  int g = 0;
  int b = 0;
  int a = 255;
};

/** The eight semantic palette roles, overridden as a set. */
struct UiPalette
{
  UiColor background;
  UiColor panel;
  UiColor panelBorder;
  UiColor header;
  UiColor text;
  UiColor dimText;
  UiColor accent;
  UiColor danger;
};

/** The theme's type scale, overridden as a set. */
struct UiTypeScale
{
  float textSmall = 14.f;
  float textNormal = 16.f;
  float textLarge = 20.f;
  float textTitle = 26.f;
};

/** Standard size of a control type when it is added to a product layout. */
struct UiElementSize
{
  float width = 100.f;
  float height = 100.f;
};

/** Standard size for a new control of this type. */
UiElementSize DefaultUiElementSize(UiElementType type);

/** Optional meter scale and desired/optimal band values in dB. Unset fields
 *  fall back to the product defaults, then the built-in meter math. */
struct UiMeterSettings
{
  std::optional<double> lowDb;
  std::optional<double> highDb;
  std::optional<double> idealLowDb;
  std::optional<double> idealHighDb;

  bool Empty() const
  {
    return !lowDb && !highDb && !idealLowDb && !idealHighDb;
  }
};

/** Full meter dB settings resolved from element override -> product -> built-in. */
struct ResolvedUiMeterSettings
{
  double lowDb = -48.0;
  double highDb = 6.0;
  double idealLowDb = -16.0;
  double idealHighDb = -8.0;
};

/** One placed control in the designed product UI. */
struct UiElement
{
  std::string id;
  UiElementType type = UiElementType::Knob;
  float x = 0.f;
  float y = 0.f;
  float width = 100.f;
  float height = 100.f;
  /** Exposed parameter or macro id this element binds to; empty for labels,
   *  panels and action buttons. */
  std::string parameter;
  /** Second parameter binding for elements that display two values (a meter's
   *  right channel). Empty when unused. */
  std::string parameterRight;
  /** Asset file name for elements that draw one (an image), from the
   *  product's resources folder. Empty when unused. */
  std::string asset;
  /** Named host action a button or Action footswitch triggers (e.g.
   *  "normalize-output", "tap-tempo"); empty when parameter-bound instead. */
  std::string action;
  std::string text;
  int style = 0;
  /** Footswitch silhouette: 0 Cap Collar (default), 1 Stomp Pad, 2 Threaded Nut. */
  int design = 0;
  /** Knob option: fill the centre disk with the theme background. */
  bool centerFill = false;
  /** Footswitch option: draw an LED indicator above the switch. */
  bool led = false;
  /** Icon glyph ids (UiIconCatalog) for icon toggles/icon buttons; empty uses
   *  the default. */
  std::string onIcon;
  std::string offIcon;
  /** Single glyph id for an icon_button element; empty uses the default. */
  std::string icon;
  /** Per-meter overrides; unset fields use the product default then built-in. */
  UiMeterSettings meter;
};

/**
 * Whole-product skin choices from the document. The wrapper builds a
 * galahiplug Theme from them; palette and type scale overrides apply in
 * custom mode only and stay in the document when the mode goes back to a
 * preset, so a design is never lost by toggling.
 */
struct UiTheme
{
  enum class Mode
  {
    Dark,
    Light,
    Custom
  };

  Mode mode = Mode::Dark;
  /** Font family for body text; empty keeps the theme's default. */
  std::string fontBody;
  /** Font family for titles and the wordmark; empty keeps the default. */
  std::string fontDisplay;
  /** Custom-mode palette; unset uses the base mode's palette. */
  std::optional<UiPalette> palette;
  /** Custom-mode type scale; unset uses the base mode's scale. */
  std::optional<UiTypeScale> sizes;
};

/** Standard product canvas for a new design: landscape 3:2 so a DAW editor
 *  window has room for a full set of controls without being oversized. */
inline constexpr int kDefaultUiWidth = 960;
inline constexpr int kDefaultUiHeight = 640;

/**
 * The editor half of the product document: the designed UI layout. Declarative
 * on purpose - galahhost and the lab preview both render it through the same
 * galahiplug mapping.
 */
struct UiSpec
{
  int width = kDefaultUiWidth;
  int height = kDefaultUiHeight;
  UiTheme theme;
  /** Product-level meter defaults; per-meter element fields override these. */
  UiMeterSettings meter;
  std::vector<UiElement> elements;
};

/** Number of named styles an element type offers (at least one). */
int UiStyleCount(UiElementType type);

/** Human-readable name of a style index; the first name is the default.
 *  Returns nullptr when the index is out of range for the type. */
const char* UiStyleName(UiElementType type, int style);

/** Resolves a meter element's dB settings: element override -> product
 *  default -> built-in meter math. */
ResolvedUiMeterSettings ResolveUiMeterSettings(const UiSpec& spec, const UiElement& element);

/** Serializes the spec as the document's "ui" object. */
std::string SaveUiJson(const UiSpec& spec);

/** Parses a "ui" object; the target is only replaced on success. */
bool LoadUiJson(const std::string& json, UiSpec& spec, std::string& error);

/**
 * Checks element ids and bindings against graph-derived exposed parameters:
 * unique non-empty ids, a positive size, a valid style, an image with an
 * asset, and a parameter that exists (empty unbinds). Appends one message per
 * problem and returns true when none was added.
 */
bool ValidateUi(const UiSpec& spec,
                const std::vector<galah::ExposedParameter>& exposedParameters,
                const std::vector<galah::ExposedFile>& exposedFiles,
                std::vector<std::string>& errors);

bool ValidateUi(const UiSpec& spec,
                const std::vector<galah::ExposedParameter>& exposedParameters,
                const std::vector<galah::ExposedFile>& exposedFiles,
                const std::vector<galah::ExposedAction>& exposedActions,
                std::vector<std::string>& errors);
} // namespace galah::iplug
