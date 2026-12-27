#include "galah/Product.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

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
      !ReadNumber(entry, "displayScale", parameter.displayScale, false, error, context) ||
      !ReadStrings(entry, "valueLabels", parameter.valueLabels, error, context))
    return false;

  const auto flags = entry.find("flags");
  return flags == entry.end() || ParseFlags(*flags, parameter.flags, error, context);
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
      {"displayScale", parameter.displayScale},
      {"flags", FlagsToJson(parameter.flags)},
      {"valueLabels", parameter.valueLabels},
    });
  }

  root["parameters"] = std::move(parameters);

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

  // v2 descriptors load with displayScale defaulting to 1.0; v1 carried
  // separate product logic lists and is rejected rather than silently
  // dropping them.
  if (version == root.end() || !version->is_number_integer() ||
      version->get<int>() < 2 || version->get<int>() > ProductDescriptor::kVersion)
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

    if (!std::isfinite(parameter.displayScale) || !(parameter.displayScale > 0.0))
      add(context + ": display scale must be positive");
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
  }

  return errors.size() == before;
}

HostParameterDomain HostParameterDomainOf(const ExposedParameter& parameter)
{
  HostParameterDomain domain;
  domain.minValue = parameter.minValue;
  domain.maxValue = parameter.maxValue;
  domain.defaultValue = parameter.defaultValue;

  if (HasFlag(parameter.flags, ParameterFlags::Boolean))
  {
    domain.kind = HostParameterDomain::Kind::Toggle;
    domain.minValue = 0.0;
    domain.maxValue = 1.0;
    domain.defaultValue = parameter.defaultValue >= 0.5 ? 1.0 : 0.0;
    domain.valueLabels.push_back(!parameter.valueLabels.empty()
                                   ? parameter.valueLabels[0]
                                   : std::string("Off"));
    domain.valueLabels.push_back(parameter.valueLabels.size() >= 2
                                   ? parameter.valueLabels[1]
                                   : std::string("On"));
    return domain;
  }

  if (HasFlag(parameter.flags, ParameterFlags::Stepped) &&
      parameter.valueLabels.size() >= 2 && std::isfinite(parameter.minValue) &&
      std::isfinite(parameter.maxValue) && parameter.maxValue >= parameter.minValue)
  {
    const double roundedMin = std::round(parameter.minValue);
    const double roundedMax = std::round(parameter.maxValue);

    // A labelled choice needs an integer range; a fractional range stays a
    // continuous parameter with labels ignored for the host.
    if (std::abs(parameter.minValue - roundedMin) <= 1e-9 &&
        std::abs(parameter.maxValue - roundedMax) <= 1e-9)
    {
      int count = static_cast<int>(parameter.valueLabels.size());
      count = std::min(count, static_cast<int>(std::lround(parameter.maxValue -
                                                           parameter.minValue)) + 1);

      if (count >= 2)
      {
        const int minValue = static_cast<int>(roundedMin);
        const int maxValue = minValue + count - 1;
        const double requestedDefault =
          std::isfinite(parameter.defaultValue)
            ? parameter.defaultValue
            : static_cast<double>(minValue);
        const int defaultValue = std::clamp(
          static_cast<int>(std::lround(requestedDefault)), minValue, maxValue);

        domain.kind = HostParameterDomain::Kind::Choice;
        domain.minValue = static_cast<double>(minValue);
        domain.maxValue = static_cast<double>(maxValue);
        domain.defaultValue = static_cast<double>(defaultValue);
        domain.valueLabels.assign(parameter.valueLabels.begin(),
                                  parameter.valueLabels.begin() + count);
        return domain;
      }
    }
  }

  return domain;
}

std::vector<ExposedParameter> DeriveExposedParameters(const GraphDesc& graph)
{
  std::vector<ExposedParameter> parameters;

  for (std::size_t index = 0; index < graph.nodes.size(); ++index)
  {
    const NodeDesc& node = graph.nodes[index];

    if (!IsExposedNodeType(node.typeId))
      continue;

    ExposedParameter parameter;
    parameter.id = node.exposure.id;
    parameter.path = "n" + std::to_string(index) + "/value";
    parameter.name = node.exposure.name;
    parameter.group = node.exposure.group;
    parameter.minValue = node.exposure.minValue;
    parameter.maxValue = node.exposure.maxValue;
    parameter.skew = node.exposure.skew;
    parameter.unit = node.exposure.unit;
    parameter.displayScale = node.exposure.displayScale;
    parameter.flags = node.exposure.flags;
    parameter.valueLabels = node.exposure.valueLabels;

    if (node.typeId == "exposed_output")
      parameter.flags = parameter.flags | ParameterFlags::Output;
    else
      parameter.flags = parameter.flags & ~ParameterFlags::Output;

    for (const ParameterValue& value : node.parameters)
    {
      if (value.id == "value")
      {
        parameter.defaultValue = value.value;
        break;
      }
    }

    parameters.push_back(std::move(parameter));
  }

  return parameters;
}

bool ValidateExposedParameters(const GraphDesc& graph, const RuntimeGraph* compiled,
                               std::vector<ProductError>& errors)
{
  const std::size_t before = errors.size();
  const auto add = [&errors](std::string message) { errors.push_back({std::move(message)}); };

  std::set<std::string> ids;
  std::set<std::string> paths;

  for (std::size_t index = 0; index < graph.nodes.size(); ++index)
  {
    const NodeDesc& node = graph.nodes[index];

    if (!IsExposedNodeType(node.typeId))
      continue;

    const ExposureConfig& config = node.exposure;
    const std::string path = "n" + std::to_string(index) + "/value";
    const std::string context =
      "exposed node " + std::to_string(index) + " (\"" + config.id + "\")";

    double defaultValue = 0.0;

    for (const ParameterValue& value : node.parameters)
    {
      if (value.id == "value")
      {
        defaultValue = value.value;
        break;
      }
    }

    if (config.id.empty())
      add("exposed node " + std::to_string(index) + ": empty id");
    else if (!ids.insert(config.id).second)
      add(context + ": duplicate exposed id");

    if (!paths.insert(path).second)
      add(context + ": value path exposed twice");

    if (config.name.empty())
      add(context + ": empty name");

    if (config.minValue > config.maxValue)
      add(context + ": min is above max");

    if (defaultValue < config.minValue || defaultValue > config.maxValue)
      add(context + ": default is outside the exposed range");

    if (!(config.skew > 0.0))
      add(context + ": skew must be positive");

    if (!std::isfinite(config.displayScale) || !(config.displayScale > 0.0))
      add(context + ": display scale must be positive");
  }

  if (compiled != nullptr)
  {
    std::map<std::string, const ParameterInfo*> byPath;

    for (const ParameterInfo& info : compiled->GetParameters())
      byPath.emplace(info.path, &info);

    for (std::size_t index = 0; index < graph.nodes.size(); ++index)
    {
      const NodeDesc& node = graph.nodes[index];

      if (!IsExposedNodeType(node.typeId))
        continue;

      const std::string path = "n" + std::to_string(index) + "/value";
      const auto it = byPath.find(path);

      if (it == byPath.end())
      {
        add("exposed node " + std::to_string(index) + " (\"" + node.exposure.id +
            "\"): path \"" + path + "\" does not resolve in the graph");
        continue;
      }

      const ParameterDesc& domain = it->second->desc;

      if (node.exposure.minValue < domain.minValue ||
          node.exposure.maxValue > domain.maxValue)
        add("exposed node " + std::to_string(index) + " (\"" + node.exposure.id +
            "\"): range widens the graph parameter's domain");
    }
  }

  return errors.size() == before;
}

bool ValidateProductMetadata(const ProductMetadata& product, std::vector<ProductError>& errors)
{
  const std::size_t before = errors.size();

  if (product.name.empty())
    errors.push_back({"product: empty name"});

  if (!product.uniqueId.empty() && product.uniqueId.size() != 4)
    errors.push_back({"product: uniqueId must be four characters"});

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

bool IsParameterActive(const RuntimeGraph& graph, const std::string& path)
{
  const int index = FindParameterIndex(graph, path);

  if (index < 0)
    return false;

  return graph.GetParameters()[static_cast<std::size_t>(index)].active;
}
} // namespace galah
