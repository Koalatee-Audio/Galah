#include "galahiplug/UiSpec.h"

#include <cstring>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/Product.h"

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
  {UiElementType::Button, "button"},       {UiElementType::Toggle, "toggle"},
  {UiElementType::Meter, "meter"},         {UiElementType::Label, "label"},
  {UiElementType::Panel, "panel"},         {UiElementType::Tab, "tab"},
  {UiElementType::Footswitch, "footswitch"}, {UiElementType::Led, "led"},
};

bool Fail(std::string& error, std::string message)
{
  error = std::move(message);
  return false;
}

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

bool ReadElement(const nlohmann::json& entry, UiElement& element, std::string& error,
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
      !ReadString(entry, "text", element.text, false, error, context))
    return false;

  const auto style = entry.find("style");

  if (style != entry.end())
  {
    if (!style->is_number_integer())
      return Fail(error, context + ": style must be an integer");

    element.style = style->get<int>();
  }

  return true;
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

std::string SaveUiJson(const UiSpec& spec)
{
  nlohmann::json root;
  root["width"] = spec.width;
  root["height"] = spec.height;
  root["theme"] = {
    {"mode", spec.theme.mode == UiTheme::Mode::Light ? "light" : "dark"},
    {"fontBody", spec.theme.fontBody},
    {"fontDisplay", spec.theme.fontDisplay},
  };

  nlohmann::json elements = nlohmann::json::array();

  for (const UiElement& element : spec.elements)
  {
    elements.push_back({
      {"id", element.id},
      {"type", UiElementTypeName(element.type)},
      {"bounds", {element.x, element.y, element.width, element.height}},
      {"parameter", element.parameter},
      {"text", element.text},
      {"style", element.style},
    });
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

  if (theme != root.end())
  {
    if (!theme->is_object())
      return Fail(error, "ui: theme must be an object");

    const auto mode = theme->find("mode");

    if (mode != theme->end())
    {
      if (!mode->is_string())
        return Fail(error, "ui: theme mode must be a string");

      const std::string name = mode->get<std::string>();

      if (name == "dark")
        loaded.theme.mode = UiTheme::Mode::Dark;
      else if (name == "light")
        loaded.theme.mode = UiTheme::Mode::Light;
      else
        return Fail(error, "ui: unknown theme mode \"" + name + "\"");
    }

    if (!ReadString(*theme, "fontBody", loaded.theme.fontBody, false, error, "ui theme") ||
        !ReadString(*theme, "fontDisplay", loaded.theme.fontDisplay, false, error, "ui theme"))
      return false;
  }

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

      if (!ReadElement(entry, element, error, context))
        return false;

      loaded.elements.push_back(std::move(element));
    }
  }

  spec = std::move(loaded);
  return true;
}

bool ValidateUi(const UiSpec& spec, const galah::ProductDescriptor& product,
                std::vector<std::string>& errors)
{
  const std::size_t before = errors.size();
  const auto add = [&errors](std::string message) { errors.push_back(std::move(message)); };

  std::set<std::string> ids;
  std::set<std::string> bindable;

  for (const galah::ExposedParameter& parameter : product.parameters)
    bindable.insert(parameter.id);

  for (const galah::Macro& macro : product.macros)
    bindable.insert(macro.id);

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

    if (!element.parameter.empty() && bindable.find(element.parameter) == bindable.end())
      add(context + ": parameter \"" + element.parameter +
          "\" is not an exposed parameter or macro");
    else if (element.parameter.empty() &&
             (element.type == UiElementType::Knob || element.type == UiElementType::Slider ||
              element.type == UiElementType::Button || element.type == UiElementType::Toggle ||
              element.type == UiElementType::Meter))
      add(context + ": no parameter bound");
  }

  return errors.size() == before;
}
} // namespace galah::iplug
