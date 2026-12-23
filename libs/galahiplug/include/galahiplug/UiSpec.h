#pragma once

#include <string>
#include <vector>

namespace galah
{
struct ProductDescriptor;
}

namespace galah::iplug
{
/** Element kinds a product UI spec can place. */
enum class UiElementType
{
  Knob,
  Slider,
  Button,
  Toggle,
  Meter,
  Label,
  Panel,
  Tab,
  /** Pedal footswitch: drives the app's bypass, no exposed parameter. */
  Footswitch,
  /** Indicator light: shows the bypass state. */
  Led
};

/** Lowercase name used in the JSON and for diagnostics. */
const char* UiElementTypeName(UiElementType type);

/** Finds a type by its lowercase name; false when unknown. */
bool UiElementTypeFromName(const char* name, UiElementType& type);

/** One placed control in the designed product UI. */
struct UiElement
{
  std::string id;
  UiElementType type = UiElementType::Knob;
  float x = 0.f;
  float y = 0.f;
  float width = 0.f;
  float height = 0.f;
  /** Exposed parameter id this element binds to; empty for labels and panels. */
  std::string parameter;
  std::string text;
  int style = 0;
};

/** Whole-product skin choices from the document. The wrapper builds a
 *  galahiplug Theme from them; palette overrides can come later. */
struct UiTheme
{
  enum class Mode
  {
    Dark,
    Light
  };

  Mode mode = Mode::Dark;
  /** Font family for body text; empty keeps the theme's default. */
  std::string fontBody;
  /** Font family for titles and the wordmark; empty keeps the default. */
  std::string fontDisplay;
};

/**
 * The editor half of the product document: the designed UI layout. Declarative
 * on purpose - galahhost and the lab preview both render it through the same
 * galahiplug mapping.
 */
struct UiSpec
{
  int width = 0;
  int height = 0;
  UiTheme theme;
  std::vector<UiElement> elements;
};

/** Serializes the spec as the document's "ui" object. */
std::string SaveUiJson(const UiSpec& spec);

/** Parses a "ui" object; the target is only replaced on success. */
bool LoadUiJson(const std::string& json, UiSpec& spec, std::string& error);

/**
 * Checks element ids and bindings against the product's exposed parameters and
 * macros: unique non-empty ids, a positive size and a parameter that exists
 * (empty unbinds). Appends one message per problem and returns true when none
 * was added.
 */
bool ValidateUi(const UiSpec& spec, const galah::ProductDescriptor& product,
                std::vector<std::string>& errors);
} // namespace galah::iplug
