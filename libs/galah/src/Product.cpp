#include "galah/Product.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <map>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/GraphJson.h"
#include "galah/RuntimeGraph.h"

namespace galah
{
namespace
{
struct FlagName
{
  ParameterFlags flag;
  const char* name;
};

constexpr FlagName kFlagNames[] = {
  {ParameterFlags::Stepped, "stepped"},
  {ParameterFlags::Boolean, "boolean"},
  {ParameterFlags::Hidden, "hidden"},
  {ParameterFlags::RequiresPrepare, "requiresPrepare"},
  {ParameterFlags::Output, "output"},
};

bool Fail(ProductError& error, std::string message)
{
  error.message = std::move(message);
  return false;
}

nlohmann::json FlagsToJson(ParameterFlags flags)
{
  nlohmann::json list = nlohmann::json::array();

  for (const FlagName& entry : kFlagNames)
  {
    if (HasFlag(flags, entry.flag))
      list.push_back(entry.name);
  }

  return list;
}

bool ParseFlags(const nlohmann::json& entry, ParameterFlags& flags, ProductError& error,
                const std::string& context)
{
  flags = ParameterFlags::None;

  if (!entry.is_array())
    return Fail(error, context + ": flags must be an array");

  for (const nlohmann::json& item : entry)
  {
    if (!item.is_string())
      return Fail(error, context + ": flags must be strings");

    const std::string name = item.get<std::string>();
    const auto match = std::find_if(std::begin(kFlagNames), std::end(kFlagNames),
                                   [&name](const FlagName& candidate)
                                   { return name == candidate.name; });

    if (match == std::end(kFlagNames))
      return Fail(error, context + ": unknown flag \"" + name + "\"");

    flags = flags | match->flag;
  }

  return true;
}

bool ReadString(const nlohmann::json& object, const char* key, std::string& value, bool required,
                ProductError& error, const std::string& context)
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

bool ReadNumber(const nlohmann::json& object, const char* key, double& value, bool required,
                ProductError& error, const std::string& context)
{
  const auto it = object.find(key);

  if (it == object.end())
  {
    if (required)
      return Fail(error, context + ": missing " + key);

    return true;
  }

  if (!it->is_number())
    return Fail(error, context + ": " + key + " must be a number");

  value = it->get<double>();
  return true;
}

bool ReadStrings(const nlohmann::json& object, const char* key, std::vector<std::string>& values,
                 ProductError& error, const std::string& context)
{
  const auto it = object.find(key);

  if (it == object.end())
    return true;

  if (!it->is_array())
    return Fail(error, context + ": " + key + " must be an array");

  values.clear();

  for (const nlohmann::json& item : *it)
  {
    if (!item.is_string())
      return Fail(error, context + ": " + key + " must hold strings");

    values.push_back(item.get<std::string>());
  }

  return true;
}

bool ReadParameter(const nlohmann::json& entry, ExposedParameter& parameter, ProductError& error,
                   const std::string& context)
{
  if (!entry.is_object())
    return Fail(error, context + " must be an object");

  if (!ReadString(entry, "id", parameter.id, true, error, context) ||
      !ReadString(entry, "path", parameter.path, true, error, context) ||
      !ReadString(entry, "name", parameter.name, true, error, context) ||
      !ReadString(entry, "group", parameter.group, false, error, context) ||
      !ReadString(entry, "unit", parameter.unit, false, error, context) ||
      !ReadNumber(entry, "min", parameter.minValue, true, error, context) ||
      !ReadNumber(entry, "max", parameter.maxValue, true, error, context) ||
      !ReadNumber(entry, "default", parameter.defaultValue, true, error, context) ||
      !ReadNumber(entry, "skew", parameter.skew, false, error, context) ||
      !ReadStrings(entry, "valueLabels", parameter.valueLabels, error, context))
    return false;

  const auto flags = entry.find("flags");
  return flags == entry.end() || ParseFlags(*flags, parameter.flags, error, context);
}

bool ReadMacro(const nlohmann::json& entry, Macro& macro, ProductError& error,
               const std::string& context)
{
  if (!entry.is_object())
    return Fail(error, context + " must be an object");

  if (!ReadString(entry, "id", macro.id, true, error, context))
    return false;

  macro.name = macro.id;

  if (!ReadString(entry, "name", macro.name, false, error, context) ||
      !ReadNumber(entry, "min", macro.minValue, false, error, context) ||
      !ReadNumber(entry, "max", macro.maxValue, false, error, context) ||
      !ReadNumber(entry, "default", macro.defaultValue, false, error, context))
    return false;

  const auto targets = entry.find("targets");

  if (targets == entry.end() || !targets->is_array())
    return Fail(error, context + ": targets must be an array");

  int index = 0;

  for (const nlohmann::json& item : *targets)
  {
    const std::string targetContext = context + " target " + std::to_string(index++);

    if (!item.is_object())
      return Fail(error, targetContext + " must be an object");

    MacroTarget target;

    if (!ReadString(item, "path", target.path, true, error, targetContext) ||
        !ReadNumber(item, "scale", target.scale, false, error, targetContext) ||
        !ReadNumber(item, "offset", target.offset, false, error, targetContext))
      return false;

    macro.targets.push_back(std::move(target));
  }

  return true;
}

bool ReadMetadata(const nlohmann::json& entry, ProductMetadata& metadata, ProductError& error)
{
  if (!entry.is_object())
    return Fail(error, "product must be an object");

  return ReadString(entry, "name", metadata.name, false, error, "product") &&
         ReadString(entry, "manufacturer", metadata.manufacturer, false, error, "product") &&
         ReadString(entry, "uniqueId", metadata.uniqueId, false, error, "product") &&
         ReadStrings(entry, "formats", metadata.formats, error, "product");
}
} // namespace

std::string SaveProductSectionsJson(const ProductDescriptor& descriptor)
{
  nlohmann::json root;
  nlohmann::json parameters = nlohmann::json::array();

  for (const ExposedParameter& parameter : descriptor.parameters)
  {
    parameters.push_back({
      {"id", parameter.id},
      {"path", parameter.path},
      {"name", parameter.name},
      {"group", parameter.group},
      {"min", parameter.minValue},
      {"max", parameter.maxValue},
      {"default", parameter.defaultValue},
      {"skew", parameter.skew},
      {"unit", parameter.unit},
      {"flags", FlagsToJson(parameter.flags)},
      {"valueLabels", parameter.valueLabels},
    });
  }

  root["parameters"] = std::move(parameters);

  nlohmann::json macros = nlohmann::json::array();

  for (const Macro& macro : descriptor.macros)
  {
    nlohmann::json targets = nlohmann::json::array();

    for (const MacroTarget& target : macro.targets)
      targets.push_back(
        {{"path", target.path}, {"scale", target.scale}, {"offset", target.offset}});

    macros.push_back({{"id", macro.id},
                      {"name", macro.name},
                      {"min", macro.minValue},
                      {"max", macro.maxValue},
                      {"default", macro.defaultValue},
                      {"targets", std::move(targets)}});
  }

  root["macros"] = std::move(macros);

  nlohmann::json calculations = nlohmann::json::array();

  for (const Calculation& calculation : descriptor.calculations)
  {
    calculations.push_back({{"target", calculation.target},
                            {"kind", calculation.kind},
                            {"arguments", calculation.arguments}});
  }

  root["calculations"] = std::move(calculations);

  root["product"] = {
    {"name", descriptor.product.name},
    {"manufacturer", descriptor.product.manufacturer},
    {"uniqueId", descriptor.product.uniqueId},
    {"formats", descriptor.product.formats},
  };

  return root.dump(2);
}

std::string SaveProductJson(const ProductDescriptor& descriptor)
{
  nlohmann::json root = nlohmann::json::parse(SaveProductSectionsJson(descriptor));
  root["version"] = ProductDescriptor::kVersion;
  root["graph"] = nlohmann::json::parse(SaveGraphJson(descriptor.graph));
  return root.dump(2);
}

namespace
{
/** Reads the product sections of a parsed document into descriptor. */
bool ReadSections(const nlohmann::json& root, ProductDescriptor& descriptor,
                  ProductError& error)
{
  descriptor.parameters.clear();
  descriptor.macros.clear();
  descriptor.calculations.clear();
  descriptor.product = {};

  const auto parameters = root.find("parameters");

  if (parameters != root.end())
  {
    if (!parameters->is_array())
      return Fail(error, "parameters must be an array");

    int index = 0;

    for (const nlohmann::json& entry : *parameters)
    {
      ExposedParameter parameter;
      const std::string context = "parameter " + std::to_string(index++);

      if (!ReadParameter(entry, parameter, error, context))
        return false;

      descriptor.parameters.push_back(std::move(parameter));
    }
  }

  const auto macros = root.find("macros");

  if (macros != root.end())
  {
    if (!macros->is_array())
      return Fail(error, "macros must be an array");

    int index = 0;

    for (const nlohmann::json& entry : *macros)
    {
      Macro macro;
      const std::string context = "macro " + std::to_string(index++);

      if (!ReadMacro(entry, macro, error, context))
        return false;

      descriptor.macros.push_back(std::move(macro));
    }
  }

  const auto calculations = root.find("calculations");

  if (calculations != root.end())
  {
    if (!calculations->is_array())
      return Fail(error, "calculations must be an array");

    int index = 0;

    for (const nlohmann::json& entry : *calculations)
    {
      const std::string context = "calculation " + std::to_string(index++);

      if (!entry.is_object())
        return Fail(error, context + " must be an object");

      Calculation calculation;

      if (!ReadString(entry, "target", calculation.target, true, error, context) ||
          !ReadString(entry, "kind", calculation.kind, true, error, context))
        return false;

      const auto arguments = entry.find("arguments");

      if (arguments != entry.end())
      {
        if (!arguments->is_object())
          return Fail(error, context + ": arguments must be an object");

        for (const auto& item : arguments->items())
        {
          if (!item.value().is_string())
            return Fail(error, context + ": argument " + item.key() + " must be a string");

          calculation.arguments[item.key()] = item.value().get<std::string>();
        }
      }

      descriptor.calculations.push_back(std::move(calculation));
    }
  }

  const auto product = root.find("product");

  if (product != root.end() && !ReadMetadata(*product, descriptor.product, error))
    return false;

  return true;
}
} // namespace

bool LoadProductJson(const std::string& json, ProductDescriptor& descriptor,
                     ProductError& error)
{
  error.message.clear();
  const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
    return Fail(error, "not a Galah product descriptor");

  const auto version = root.find("version");

  if (version == root.end() || !version->is_number_integer() ||
      version->get<int>() != ProductDescriptor::kVersion)
    return Fail(error, "unsupported product descriptor version");

  const auto graph = root.find("graph");

  if (graph == root.end())
    return Fail(error, "missing graph");

  ProductDescriptor loaded;
  GraphStateError stateError;

  if (!LoadGraphJson(graph->dump(), loaded.graph, stateError))
    return Fail(error, stateError.message);

  if (!ReadSections(root, loaded, error))
    return false;

  descriptor = std::move(loaded);
  return true;
}

bool LoadProductSectionsJson(const std::string& json, ProductDescriptor& descriptor,
                             ProductError& error)
{
  error.message.clear();
  const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
    return Fail(error, "not a Galah product document");

  ProductDescriptor loaded = descriptor;

  if (!ReadSections(root, loaded, error))
    return false;

  descriptor = std::move(loaded);
  return true;
}

bool ValidateProduct(const ProductDescriptor& descriptor, const RuntimeGraph* graph,
                     std::vector<ProductError>& errors)
{
  const std::size_t before = errors.size();
  const auto add = [&errors](std::string message) { errors.push_back({std::move(message)}); };

  std::set<std::string> productIds;
  std::set<std::string> exposedPaths;

  for (const ExposedParameter& parameter : descriptor.parameters)
  {
    const std::string context = "parameter \"" + parameter.id + "\"";

    if (parameter.id.empty())
      add("parameter: empty id");
    else if (!productIds.insert(parameter.id).second)
      add(context + ": duplicate product id");

    if (parameter.path.empty())
      add(context + ": empty graph path");
    else if (!exposedPaths.insert(parameter.path).second)
      add(context + ": graph path exposed twice");

    if (parameter.name.empty())
      add(context + ": empty name");

    if (parameter.minValue > parameter.maxValue)
      add(context + ": min is above max");

    if (parameter.defaultValue < parameter.minValue ||
        parameter.defaultValue > parameter.maxValue)
      add(context + ": default is outside the exposed range");

    if (!(parameter.skew > 0.0))
      add(context + ": skew must be positive");
  }

  for (const Macro& macro : descriptor.macros)
  {
    const std::string context = "macro \"" + macro.id + "\"";

    if (macro.id.empty())
      add("macro: empty id");
    else if (!productIds.insert(macro.id).second)
      add(context + ": duplicate product id");

    if (macro.targets.empty())
      add(context + ": no targets");

    if (macro.minValue > macro.maxValue)
      add(context + ": min is above max");

    if (macro.defaultValue < macro.minValue || macro.defaultValue > macro.maxValue)
      add(context + ": default is outside the range");

    std::set<std::string> targets;

    for (const MacroTarget& target : macro.targets)
    {
      if (target.path.empty())
        add(context + ": empty target path");
      else if (!targets.insert(target.path).second)
        add(context + ": target path twice");
    }
  }

  std::set<std::string> calculationTargets;

  for (const Calculation& calculation : descriptor.calculations)
  {
    const std::string context = "calculation \"" + calculation.target + "\"";

    if (calculation.target.empty())
      add("calculation: empty target");
    else if (!calculationTargets.insert(calculation.target).second)
      add(context + ": target calculated twice");

    if (calculation.kind.empty())
      add(context + ": empty kind");
  }

  if (descriptor.product.name.empty())
    add("product: empty name");

  if (!descriptor.product.uniqueId.empty() && descriptor.product.uniqueId.size() != 4)
    add("product: uniqueId must be four characters");

  if (graph != nullptr)
  {
    std::map<std::string, const ParameterInfo*> byPath;

    for (const ParameterInfo& info : graph->GetParameters())
      byPath.emplace(info.path, &info);

    for (const ExposedParameter& parameter : descriptor.parameters)
    {
      const auto it = byPath.find(parameter.path);

      // A disabled node keeps its entries in the namespace: they are inactive,
      // never stale, so a missing path is the only reference error.
      if (it == byPath.end())
      {
        add("parameter \"" + parameter.id + "\": path \"" + parameter.path +
            "\" does not resolve in the graph");
        continue;
      }

      const ParameterDesc& domain = it->second->desc;

      if (parameter.minValue < domain.minValue || parameter.maxValue > domain.maxValue)
        add("parameter \"" + parameter.id + "\": range widens the graph parameter's domain");
    }

    for (const Macro& macro : descriptor.macros)
    {
      for (const MacroTarget& target : macro.targets)
      {
        if (byPath.find(target.path) == byPath.end())
          add("macro \"" + macro.id + "\": target \"" + target.path +
              "\" does not resolve in the graph");
      }
    }

    for (const Calculation& calculation : descriptor.calculations)
    {
      if (!calculation.target.empty() && byPath.find(calculation.target) == byPath.end())
        add("calculation: target \"" + calculation.target + "\" does not resolve in the graph");
    }
  }

  return errors.size() == before;
}

int FindParameterIndex(const RuntimeGraph& graph, const std::string& path)
{
  const std::vector<ParameterInfo>& parameters = graph.GetParameters();

  for (std::size_t index = 0; index < parameters.size(); ++index)
  {
    if (parameters[index].path == path)
      return static_cast<int>(index);
  }

  return -1;
}

bool ApplyMacro(const Macro& macro, double value, RuntimeGraph& graph)
{
  bool requiresPrepareChanged = false;

  for (const MacroTarget& target : macro.targets)
  {
    const int index = FindParameterIndex(graph, target.path);

    if (index < 0)
      continue;

    const ParameterDesc& desc = graph.GetParameters()[static_cast<std::size_t>(index)].desc;
    const double mapped = std::clamp(target.offset + target.scale * value, desc.minValue,
                                     desc.maxValue);

    if (HasFlag(desc.flags, ParameterFlags::RequiresPrepare) &&
        graph.GetParameter(index) != mapped)
      requiresPrepareChanged = true;

    graph.SetParameter(index, mapped);
  }

  return requiresPrepareChanged;
}

double NoteDivisionFraction(std::string_view division)
{
  double multiplier = 1.0;

  if (!division.empty() && division.back() == '.')
  {
    multiplier = 1.5;
    division.remove_suffix(1);
  }
  else if (!division.empty() && division.back() == 't')
  {
    multiplier = 2.0 / 3.0;
    division.remove_suffix(1);
  }

  const std::string text(division);
  const std::size_t slash = text.find('/');

  if (slash == std::string::npos)
    return 0.0;

  char* end = nullptr;
  const double numerator = std::strtod(text.c_str(), &end);

  if (end != text.c_str() + slash)
    return 0.0;

  const double denominator = std::strtod(text.c_str() + slash + 1, &end);

  if (*end != '\0' || denominator <= 0.0)
    return 0.0;

  return multiplier * numerator / denominator;
}

bool CalculationRuntime::Prepare(const ProductDescriptor& descriptor,
                                 const RuntimeGraph& graph, double sampleRate,
                                 std::string& error)
{
  error.clear();
  mTempoEntries.clear();
  mConversionEntries.clear();

  const auto fail = [&error](const std::string& context, const std::string& message)
  { error += (error.empty() ? "" : " | ") + context + ": " + message; };

  // from/to unit pair to a conversion; time units use the sample rate.
  const auto resolveConversion = [sampleRate](const std::string& from, const std::string& to,
                                              Conversion& conversion, double& factor)
  {
    conversion = Conversion::Multiply;
    factor = 1.0;

    if (from == to)
      return true;

    if (from == "percent" && to == "linear")
      factor = 0.01;
    else if (from == "linear" && to == "percent")
      factor = 100.0;
    else if (from == "hz" && to == "khz")
      factor = 0.001;
    else if (from == "khz" && to == "hz")
      factor = 1000.0;
    else if (from == "samples" && to == "ms" && sampleRate > 0.0)
      factor = 1000.0 / sampleRate;
    else if (from == "ms" && to == "samples" && sampleRate > 0.0)
      factor = sampleRate / 1000.0;
    else if (from == "linear" && to == "db")
      conversion = Conversion::ToDb;
    else if (from == "db" && to == "linear")
      conversion = Conversion::FromDb;
    else
      return false;

    return true;
  };

  for (const Calculation& calculation : descriptor.calculations)
  {
    const std::string context = "calculation \"" + calculation.target + "\"";
    const int targetIndex = FindParameterIndex(graph, calculation.target);

    if (targetIndex < 0)
    {
      fail(context, "target does not resolve in the graph");
      continue;
    }

    const ParameterInfo& targetInfo =
      graph.GetParameters()[static_cast<std::size_t>(targetIndex)];
    Target target;
    target.index = targetIndex;
    target.minValue = targetInfo.desc.minValue;
    target.maxValue = targetInfo.desc.maxValue;
    target.requiresPrepare =
      HasFlag(targetInfo.desc.flags, ParameterFlags::RequiresPrepare);

    if (calculation.kind == "tempo_sync")
    {
      const auto division = calculation.arguments.find("division");

      if (division == calculation.arguments.end())
      {
        fail(context, "missing division");
        continue;
      }

      const double fraction = NoteDivisionFraction(division->second);

      if (!(fraction > 0.0))
      {
        fail(context, "unknown division \"" + division->second + "\"");
        continue;
      }

      mTempoEntries.push_back({target, fraction});
    }
    else if (calculation.kind == "unit_conversion")
    {
      const auto source = calculation.arguments.find("source");
      const auto from = calculation.arguments.find("from");
      const auto to = calculation.arguments.find("to");

      if (source == calculation.arguments.end() ||
          from == calculation.arguments.end() || to == calculation.arguments.end())
      {
        fail(context, "unit_conversion needs source, from and to");
        continue;
      }

      const int sourceIndex = FindParameterIndex(graph, source->second);

      if (sourceIndex < 0)
      {
        fail(context, "source does not resolve in the graph");
        continue;
      }

      Conversion conversion = Conversion::Multiply;
      double factor = 1.0;

      if (!resolveConversion(from->second, to->second, conversion, factor))
      {
        fail(context, "cannot convert \"" + from->second + "\" to \"" + to->second + "\"");
        continue;
      }

      mConversionEntries.push_back({target, sourceIndex, conversion, factor});
    }
    else
    {
      fail(context, "unknown kind \"" + calculation.kind + "\"");
    }
  }

  return error.empty();
}

bool CalculationRuntime::Process(RuntimeGraph& graph, double hostTempoBpm) const
{
  bool requiresPrepareChanged = false;

  // Every write is clamped to the target's declared domain, and a changed
  // RequiresPrepare value is reported so the caller can rebuild the graph.
  const auto write = [&graph, &requiresPrepareChanged](const Target& target, double value)
  {
    if (target.index < 0)
      return;

    const double clamped = std::clamp(value, target.minValue, target.maxValue);

    if (target.requiresPrepare && graph.GetParameter(target.index) != clamped)
      requiresPrepareChanged = true;

    graph.SetParameter(target.index, clamped);
  };

  if (hostTempoBpm > 0.0)
  {
    // A whole note is four quarter beats of 60000 / bpm milliseconds.
    const double wholeNoteMs = 240000.0 / hostTempoBpm;

    for (const TempoEntry& entry : mTempoEntries)
      write(entry.target, entry.fraction * wholeNoteMs);
  }

  for (const ConversionEntry& entry : mConversionEntries)
  {
    const double source = graph.GetParameter(entry.sourceIndex);
    double value = source * entry.factor;

    if (entry.conversion == Conversion::ToDb)
      value = source > 0.0 ? 20.0 * std::log10(source) : -100.0;
    else if (entry.conversion == Conversion::FromDb)
      value = std::pow(10.0, source / 20.0);

    write(entry.target, value);
  }

  return requiresPrepareChanged;
}
} // namespace galah
