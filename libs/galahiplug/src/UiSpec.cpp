#include "galahiplug/UiSpec.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/Product.h"
#include "galahiplug/IconCatalog.h"
#include "galahiplug/MeterMath.h"

namespace galah::iplug
{
namespace
{
struct TypeName
{
  UiElementType type;
  const char* name;
};

constexpr TypeName kTypeNames[] = {
  {UiElementType::Knob, "knob"},           {UiElementType::Slider, "slider"},
  {UiElementType::Button, "button"},       {UiElementType::IconButton, "icon_button"},
  {UiElementType::Toggle, "toggle"},
  {UiElementType::Meter, "meter"},         {UiElementType::Label, "label"},
  {UiElementType::Panel, "panel"},         {UiElementType::Tab, "tab"},
  {UiElementType::Footswitch, "footswitch"}, {UiElementType::Led, "led"},
  {UiElementType::Image, "image"},          {UiElementType::FileSelector, "file_selector"},
  {UiElementType::IconToggle, "icon_toggle"}, {UiElementType::Tuner, "tuner"},
};

bool Fail(std::string& error, std::string message)
{
  error = std::move(message);
  return false;
}

bool ReadMeterSettings(const nlohmann::json& entry, UiMeterSettings& target, std::string& error,
                       const std::string& context);

bool ReadString(const nlohmann::json& object, const char* key, std::string& value, bool required,
                std::string& error, const std::string& context)
{
  const auto it = object.find(key);

  if (it == object.end())
  {
    if (required)
      return Fail(error, context + ": missing " + key);

    return true;
  }

  if (!it->is_string())
    return Fail(error, context + ": " + key + " must be a string");

  value = it->get<std::string>();
  return true;
}

int HexDigit(char c)
{
  if (c >= '0' && c <= '9')
    return c - '0';

  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;

  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;

  return -1;
}

/** "#RRGGBB" or "#RRGGBBAA"; alpha is only written when it is not opaque. */
std::string FormatColor(const UiColor& color)
{
  const auto clamp = [](int value) { return value < 0 ? 0 : (value > 255 ? 255 : value); };
  char text[16];

  if (clamp(color.a) == 255)
    std::snprintf(text, sizeof(text), "#%02X%02X%02X", clamp(color.r), clamp(color.g),
                  clamp(color.b));
  else
    std::snprintf(text, sizeof(text), "#%02X%02X%02X%02X", clamp(color.r), clamp(color.g),
                  clamp(color.b), clamp(color.a));

  return text;
}

bool ParseColor(const std::string& text, UiColor& color)
{
  if (text.empty() || text[0] != '#' || (text.size() != 7 && text.size() != 9))
    return false;

  int values[4] = {0, 0, 0, 255};

  for (std::size_t index = 0; index < (text.size() - 1) / 2; ++index)
  {
    const int high = HexDigit(text[1 + index * 2]);
    const int low = HexDigit(text[2 + index * 2]);

    if (high < 0 || low < 0)
      return false;

    values[index] = high * 16 + low;
  }

  color = UiColor{values[0], values[1], values[2], values[3]};
  return true;
}

bool ReadColor(const nlohmann::json& object, const char* key, UiColor& color, std::string& error,
               const std::string& context)
{
  const auto it = object.find(key);

  if (it == object.end())
    return Fail(error, context + ": missing " + key);

  if (!it->is_string())
    return Fail(error, context + ": " + key + " must be a color string");

  if (!ParseColor(it->get<std::string>(), color))
    return Fail(error, context + ": " + key + " must be #RRGGBB or #RRGGBBAA");

  return true;
}

bool ReadElements(const nlohmann::json& entry, UiElement& element, std::string& error,
                  const std::string& context)
{
  if (!entry.is_object())
    return Fail(error, context + " must be an object");

  if (!ReadString(entry, "id", element.id, true, error, context))
    return false;

  const auto type = entry.find("type");

  if (type == entry.end() || !type->is_string())
    return Fail(error, context + ": type must be a string");

  const std::string name = type->get<std::string>();

  if (!UiElementTypeFromName(name.c_str(), element.type))
    return Fail(error, context + ": unknown type \"" + name + "\"");

  const auto bounds = entry.find("bounds");

  if (bounds == entry.end() || !bounds->is_array() || bounds->size() != 4 ||
      !(*bounds)[0].is_number() || !(*bounds)[1].is_number() ||
      !(*bounds)[2].is_number() || !(*bounds)[3].is_number())
    return Fail(error, context + ": bounds must be [x, y, width, height]");

  element.x = (*bounds)[0].get<float>();
  element.y = (*bounds)[1].get<float>();
  element.width = (*bounds)[2].get<float>();
  element.height = (*bounds)[3].get<float>();

  if (!ReadString(entry, "parameter", element.parameter, false, error, context) ||
      !ReadString(entry, "parameterRight", element.parameterRight, false, error, context) ||
      !ReadString(entry, "asset", element.asset, false, error, context) ||
      !ReadString(entry, "action", element.action, false, error, context) ||
      !ReadString(entry, "text", element.text, false, error, context))
    return false;

  const auto style = entry.find("style");

  if (style != entry.end())
  {
    if (!style->is_number_integer())
      return Fail(error, context + ": style must be an integer");

    element.style = style->get<int>();
  }

  const auto design = entry.find("design");

  if (design != entry.end())
  {
    if (!design->is_number_integer())
      return Fail(error, context + ": design must be an integer");

    element.design = design->get<int>();
  }

  const auto centerFill = entry.find("centerFill");

  if (centerFill != entry.end())
  {
    if (!centerFill->is_boolean())
      return Fail(error, context + ": centerFill must be a boolean");

    element.centerFill = centerFill->get<bool>();
  }

  const auto led = entry.find("led");

  if (led != entry.end())
  {
    if (!led->is_boolean())
      return Fail(error, context + ": led must be a boolean");

    element.led = led->get<bool>();
  }

  if (!ReadString(entry, "onIcon", element.onIcon, false, error, context) ||
      !ReadString(entry, "offIcon", element.offIcon, false, error, context) ||
      !ReadString(entry, "icon", element.icon, false, error, context))
    return false;

  const auto meter = entry.find("meter");

  if (meter != entry.end() && !ReadMeterSettings(*meter, element.meter, error, context + " meter"))
    return false;

  return true;
}

bool ReadTheme(const nlohmann::json& theme, UiTheme& loaded, std::string& error)
{
  if (!theme.is_object())
    return Fail(error, "ui: theme must be an object");

  const char* const kPaletteKeys[] = {"background", "panel", "panelBorder", "header",
                                     "text",       "dimText", "accent",     "danger"};

  const auto mode = theme.find("mode");

  if (mode != theme.end())
  {
    if (!mode->is_string())
      return Fail(error, "ui: theme mode must be a string");

    const std::string name = mode->get<std::string>();

    if (name == "dark")
      loaded.mode = UiTheme::Mode::Dark;
    else if (name == "light")
      loaded.mode = UiTheme::Mode::Light;
    else if (name == "custom")
      loaded.mode = UiTheme::Mode::Custom;
    else
      return Fail(error, "ui: unknown theme mode \"" + name + "\"");
  }

  if (!ReadString(theme, "fontBody", loaded.fontBody, false, error, "ui theme") ||
      !ReadString(theme, "fontDisplay", loaded.fontDisplay, false, error, "ui theme"))
    return false;

  const auto colors = theme.find("colors");

  if (colors != theme.end())
  {
    if (!colors->is_object())
      return Fail(error, "ui theme: colors must be an object");

    UiPalette palette;
    UiColor* const roles[] = {&palette.background, &palette.panel,    &palette.panelBorder,
                             &palette.header,     &palette.text,     &palette.dimText,
                             &palette.accent,     &palette.danger};

    for (int index = 0; index < 8; ++index)
    {
      if (!ReadColor(*colors, kPaletteKeys[index], *roles[index], error, "ui theme colors"))
        return false;
    }

    loaded.palette = palette;
  }

  const auto sizes = theme.find("textSizes");

  if (sizes != theme.end())
  {
    if (!sizes->is_object())
      return Fail(error, "ui theme: textSizes must be an object");

    UiTypeScale scale;
    struct SizeField
    {
      const char* key;
      float* value;
    };

    const SizeField fields[] = {{"small", &scale.textSmall},
                                {"normal", &scale.textNormal},
                                {"large", &scale.textLarge},
                                {"title", &scale.textTitle}};

    for (const SizeField& field : fields)
    {
      const auto it = sizes->find(field.key);

      if (it == sizes->end())
        return Fail(error, std::string("ui theme: textSizes is missing ") + field.key);

      if (!it->is_number())
        return Fail(error, std::string("ui theme: text size ") + field.key + " must be a number");

      *field.value = it->get<float>();

      if (!(*field.value > 0.f))
        return Fail(error, std::string("ui theme: text size ") + field.key +
                             " must be positive");
    }

    loaded.sizes = scale;
  }

  return true;
}

const char* const* StyleList(UiElementType type, int& count)
{
  static const char* const kDefault[] = {"Default"};
  static const char* const kKnob[] = {"Default", "Ticks", "Stepped", "Bipolar"};
  static const char* const kSlider[] = {"Default", "Vertical", "Bipolar",
                                        "Bipolar Vertical"};
  static const char* const kLabel[] = {"Body",         "Display",     "Caption",
                                       "Body Left",    "Body Right",  "Caption Left",
                                       "Caption Right", "Readout"};
  static const char* const kPanel[] = {"Filled", "Recessed"};
  static const char* const kImage[] = {"Fit", "Stretch", "Fill", "Tile"};
  static const char* const kToggle[] = {"Pill", "Checkbox", "Icon"};
  static const char* const kFootswitch[] = {"Default", "Action"};
  static const char* const kMeter[] = {"Default", "Mono", "Horizontal", "Compact"};
  static const char* const kLed[] = {"On When High", "On When Low"};

  switch (type)
  {
    case UiElementType::Knob:
      count = 4;
      return kKnob;
    case UiElementType::Slider:
      count = 4;
      return kSlider;
    case UiElementType::Label:
      count = 8;
      return kLabel;
    case UiElementType::Panel:
      count = 2;
      return kPanel;
    case UiElementType::Image:
      count = 4;
      return kImage;
    case UiElementType::Toggle:
      count = 3;
      return kToggle;
    case UiElementType::Footswitch:
      count = 2;
      return kFootswitch;
    case UiElementType::Meter:
      count = 4;
      return kMeter;
    case UiElementType::Led:
      count = 2;
      return kLed;
    default:
      count = 1;
      return kDefault;
  }
}

bool ReadMeterSettings(const nlohmann::json& entry, UiMeterSettings& target, std::string& error,
                       const std::string& context)
{
  if (!entry.is_object())
    return Fail(error, context + " must be an object");

  struct Field
  {
    const char* key;
    std::optional<double>* value;
  };

  const Field fields[] = {{"lowDb", &target.lowDb},
                          {"highDb", &target.highDb},
                          {"idealLowDb", &target.idealLowDb},
                          {"idealHighDb", &target.idealHighDb}};

  for (const Field& field : fields)
  {
    const auto it = entry.find(field.key);

    if (it == entry.end())
      continue;

    if (!it->is_number())
      return Fail(error, context + ": " + field.key + " must be a number");

    const double value = it->get<double>();

    if (!std::isfinite(value))
      return Fail(error, context + ": " + field.key + " must be finite");

    *field.value = value;
  }

  return true;
}

nlohmann::json WriteMeterSettings(const UiMeterSettings& settings)
{
  nlohmann::json entry = nlohmann::json::object();

  if (settings.lowDb)
    entry["lowDb"] = *settings.lowDb;
  if (settings.highDb)
    entry["highDb"] = *settings.highDb;
  if (settings.idealLowDb)
    entry["idealLowDb"] = *settings.idealLowDb;
  if (settings.idealHighDb)
    entry["idealHighDb"] = *settings.idealHighDb;

  return entry;
}
} // namespace

const char* UiElementTypeName(UiElementType type)
{
  for (const TypeName& entry : kTypeNames)
  {
    if (entry.type == type)
      return entry.name;
  }

  return "unknown";
}

bool UiElementTypeFromName(const char* name, UiElementType& type)
{
  if (name == nullptr)
    return false;

  for (const TypeName& entry : kTypeNames)
  {
    if (std::strcmp(entry.name, name) == 0)
    {
      type = entry.type;
      return true;
    }
  }

  return false;
}

UiElementSize DefaultUiElementSize(UiElementType type)
{
  switch (type)
  {
    case UiElementType::Knob: return {100.f, 100.f};
    case UiElementType::Slider: return {200.f, 40.f};
    case UiElementType::Button: return {120.f, 32.f};
    case UiElementType::IconButton: return {48.f, 48.f};
    case UiElementType::Toggle: return {160.f, 32.f};
    case UiElementType::Meter: return {80.f, 140.f};
    case UiElementType::Label: return {200.f, 28.f};
    case UiElementType::Panel: return {240.f, 160.f};
    case UiElementType::Tab: return {200.f, 32.f};
    case UiElementType::Footswitch: return {100.f, 100.f};
    case UiElementType::Led: return {40.f, 40.f};
    case UiElementType::Image: return {160.f, 100.f};
    case UiElementType::FileSelector: return {300.f, 36.f};
    case UiElementType::IconToggle: return {160.f, 32.f};
    case UiElementType::Tuner: return {280.f, 140.f};
  }

  return {};
}

int UiStyleCount(UiElementType type)
{
  int count = 1;
  StyleList(type, count);
  return count;
}

const char* UiStyleName(UiElementType type, int style)
{
  int count = 0;
  const char* const* names = StyleList(type, count);
  return style >= 0 && style < count ? names[style] : nullptr;
}

std::string SaveUiJson(const UiSpec& spec)
{
  nlohmann::json root;
  root["width"] = spec.width;
  root["height"] = spec.height;
  root["theme"] = {
    {"mode", spec.theme.mode == UiTheme::Mode::Light
               ? "light"
               : (spec.theme.mode == UiTheme::Mode::Custom ? "custom" : "dark")},
    {"fontBody", spec.theme.fontBody},
    {"fontDisplay", spec.theme.fontDisplay},
  };

  if (spec.theme.palette)
  {
    const UiPalette& palette = *spec.theme.palette;
    root["theme"]["colors"] = {
      {"background", FormatColor(palette.background)},
      {"panel", FormatColor(palette.panel)},
      {"panelBorder", FormatColor(palette.panelBorder)},
      {"header", FormatColor(palette.header)},
      {"text", FormatColor(palette.text)},
      {"dimText", FormatColor(palette.dimText)},
      {"accent", FormatColor(palette.accent)},
      {"danger", FormatColor(palette.danger)},
    };
  }

  if (spec.theme.sizes)
  {
    const UiTypeScale& sizes = *spec.theme.sizes;
    root["theme"]["textSizes"] = {
      {"small", sizes.textSmall},
      {"normal", sizes.textNormal},
      {"large", sizes.textLarge},
      {"title", sizes.textTitle},
    };
  }

  if (!spec.meter.Empty())
    root["meter"] = WriteMeterSettings(spec.meter);

  nlohmann::json elements = nlohmann::json::array();

  for (const UiElement& element : spec.elements)
  {
    nlohmann::json entry = {
      {"id", element.id},
      {"type", UiElementTypeName(element.type)},
      {"bounds", {element.x, element.y, element.width, element.height}},
      {"parameter", element.parameter},
      {"text", element.text},
      {"style", element.style},
    };

    if (!element.parameterRight.empty())
      entry["parameterRight"] = element.parameterRight;

    if (!element.asset.empty())
      entry["asset"] = element.asset;

    if (!element.action.empty())
      entry["action"] = element.action;

    if (element.design != 0)
      entry["design"] = element.design;

    if (element.centerFill)
      entry["centerFill"] = true;

    if (element.led)
      entry["led"] = true;

    if (!element.onIcon.empty())
      entry["onIcon"] = element.onIcon;

    if (!element.offIcon.empty())
      entry["offIcon"] = element.offIcon;

    if (!element.icon.empty())
      entry["icon"] = element.icon;

    if (!element.meter.Empty())
      entry["meter"] = WriteMeterSettings(element.meter);

    elements.push_back(std::move(entry));
  }

  root["elements"] = std::move(elements);
  return root.dump(2);
}

bool LoadUiJson(const std::string& json, UiSpec& spec, std::string& error)
{
  error.clear();
  const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
    return Fail(error, "ui must be an object");

  UiSpec loaded;
  const auto width = root.find("width");
  const auto height = root.find("height");

  if (width != root.end())
  {
    if (!width->is_number_integer())
      return Fail(error, "ui: width must be an integer");

    loaded.width = width->get<int>();
  }

  if (height != root.end())
  {
    if (!height->is_number_integer())
      return Fail(error, "ui: height must be an integer");

    loaded.height = height->get<int>();
  }

  const auto theme = root.find("theme");

  if (theme != root.end() && !ReadTheme(*theme, loaded.theme, error))
    return false;

  const auto meter = root.find("meter");

  if (meter != root.end() && !ReadMeterSettings(*meter, loaded.meter, error, "ui meter"))
    return false;

  const auto elements = root.find("elements");

  if (elements != root.end())
  {
    if (!elements->is_array())
      return Fail(error, "ui: elements must be an array");

    int index = 0;

    for (const nlohmann::json& entry : *elements)
    {
      UiElement element;
      const std::string context = "ui element " + std::to_string(index++);

      if (!ReadElements(entry, element, error, context))
        return false;

      loaded.elements.push_back(std::move(element));
    }
  }

  spec = std::move(loaded);
  return true;
}

ResolvedUiMeterSettings ResolveUiMeterSettings(const UiSpec& spec, const UiElement& element)
{
  ResolvedUiMeterSettings resolved;
  resolved.lowDb =
    element.meter.lowDb.value_or(spec.meter.lowDb.value_or(meter::kLowRangeDb));
  resolved.highDb =
    element.meter.highDb.value_or(spec.meter.highDb.value_or(meter::kHighRangeDb));
  resolved.idealLowDb =
    element.meter.idealLowDb.value_or(spec.meter.idealLowDb.value_or(meter::kIdealLowDb));
  resolved.idealHighDb =
    element.meter.idealHighDb.value_or(spec.meter.idealHighDb.value_or(meter::kIdealHighDb));
  return resolved;
}

bool ValidateUi(const UiSpec& spec,
                const std::vector<galah::ExposedParameter>& exposedParameters,
                const std::vector<galah::ExposedFile>& exposedFiles,
                std::vector<std::string>& errors)
{
  return ValidateUi(spec, exposedParameters, exposedFiles, {}, errors);
}

bool ValidateUi(const UiSpec& spec,
                const std::vector<galah::ExposedParameter>& exposedParameters,
                const std::vector<galah::ExposedFile>& exposedFiles,
                const std::vector<galah::ExposedAction>& exposedActions,
                std::vector<std::string>& errors)
{
  const std::size_t before = errors.size();
  const auto add = [&errors](std::string message) { errors.push_back(std::move(message)); };

  if ((spec.width <= 0 || spec.height <= 0) && !spec.elements.empty())
    add("ui: the canvas size must be positive");

  const auto validateMeter = [&add](const ResolvedUiMeterSettings& settings,
                                    const std::string& context)
  {
    if (!std::isfinite(settings.lowDb) || !std::isfinite(settings.highDb) ||
        !std::isfinite(settings.idealLowDb) || !std::isfinite(settings.idealHighDb))
    {
      add(context + ": meter dB values must be finite");
      return;
    }

    if (!(settings.lowDb < settings.highDb))
      add(context + ": meter range must have lowDb < highDb");

    if (!(settings.idealLowDb < settings.idealHighDb))
      add(context + ": meter desired band must have idealLowDb < idealHighDb");

    if (settings.idealLowDb < settings.lowDb || settings.idealHighDb > settings.highDb)
      add(context + ": meter desired band must lie within the meter range");
  };

  if (!spec.meter.Empty())
  {
    UiElement defaults;
    validateMeter(ResolveUiMeterSettings(spec, defaults), "ui meter defaults");
  }

  std::set<std::string> ids;
  std::set<std::string> bindable;
  std::set<std::string> bindableFiles;
  std::set<std::string> bindableActions;

  for (const galah::ExposedParameter& parameter : exposedParameters)
    bindable.insert(parameter.id);

  for (const galah::ExposedFile& file : exposedFiles)
    bindableFiles.insert(file.id);

  for (const galah::ExposedAction& action : exposedActions)
    bindableActions.insert(action.id);

  int index = 0;

  for (const UiElement& element : spec.elements)
  {
    const std::string context = "ui element " + std::to_string(index++) + " \"" + element.id + "\"";

    if (element.id.empty())
      add("ui element " + std::to_string(index - 1) + ": empty id");
    else if (!ids.insert(element.id).second)
      add(context + ": duplicate id");

    if (element.width <= 0.f || element.height <= 0.f)
      add(context + ": empty size");

    if (element.type == UiElementType::FileSelector)
    {
      if (element.parameter.empty())
        add(context + ": no exposed file bound");
      else if (bindableFiles.find(element.parameter) == bindableFiles.end())
        add(context + ": file \"" + element.parameter + "\" is not an exposed file");
    }
    else
    {
      if (!element.parameter.empty() && bindable.find(element.parameter) == bindable.end())
        add(context + ": parameter \"" + element.parameter +
            "\" is not an exposed parameter or macro");

      if (element.type == UiElementType::Footswitch && element.style == 1)
      {
        if (element.action.empty())
          add(context + ": action footswitch has no action");
      }
      else if (element.type == UiElementType::Button ||
               element.type == UiElementType::IconButton)
      {
        if (element.action.empty())
          add(context + ": action button has no action");
      }
      else if (element.parameter.empty() &&
               (element.type == UiElementType::Knob || element.type == UiElementType::Slider ||
                element.type == UiElementType::Toggle || element.type == UiElementType::Meter ||
                element.type == UiElementType::Footswitch || element.type == UiElementType::Led ||
                element.type == UiElementType::IconToggle ||
                element.type == UiElementType::Tuner))
      {
        add(context + ": no parameter bound");
      }
    }

    if (!element.parameterRight.empty() &&
        bindable.find(element.parameterRight) == bindable.end())
      add(context + ": parameterRight \"" + element.parameterRight +
          "\" is not an exposed parameter or macro");

    if (UiStyleName(element.type, element.style) == nullptr)
      add(context + ": unknown style " + std::to_string(element.style) + " for type " +
          UiElementTypeName(element.type));

    if (element.type == UiElementType::Footswitch && (element.design < 0 || element.design >= 3))
      add(context + ": unknown footswitch design " + std::to_string(element.design));

    if (!element.onIcon.empty() && FindUiIcon(element.onIcon.c_str()) == nullptr)
      add(context + ": unknown onIcon \"" + element.onIcon + "\"");

    if (!element.offIcon.empty() && FindUiIcon(element.offIcon.c_str()) == nullptr)
      add(context + ": unknown offIcon \"" + element.offIcon + "\"");

    if (!element.icon.empty() && FindUiIcon(element.icon.c_str()) == nullptr)
      add(context + ": unknown icon \"" + element.icon + "\"");

    if (!element.action.empty() && element.action.rfind("exposed:", 0) == 0)
    {
      const std::string actionId = element.action.substr(8);

      if (actionId.empty() || bindableActions.find(actionId) == bindableActions.end())
        add(context + ": action \"" + element.action + "\" is not an exposed action");
    }

    if (element.type == UiElementType::Image && element.asset.empty())
      add(context + ": image has no asset");

    if (element.type == UiElementType::Meter)
      validateMeter(ResolveUiMeterSettings(spec, element), context);
  }

  return errors.size() == before;
}
} // namespace galah::iplug
