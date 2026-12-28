#include "galah/Product.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "galah/RuntimeGraph.h"

namespace galah
{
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

std::vector<ExposedFile> DeriveExposedFiles(const GraphDesc& graph)
{
  std::vector<ExposedFile> files;

  for (std::size_t index = 0; index < graph.nodes.size(); ++index)
  {
    const NodeDesc& node = graph.nodes[index];

    if (!IsFileExposedNodeType(node.typeId))
      continue;

    ExposedFile file;
    file.id = node.fileExposure.id;
    file.name = node.fileExposure.name;
    file.group = node.fileExposure.group;
    file.extension = node.fileExposure.extension;

    for (const FileWire& wire : graph.fileWires)
    {
      if (wire.fromNode != static_cast<int>(index))
        continue;

      file.targetNode = wire.toNode;
      file.targetSlot = wire.toSlot;

      if (wire.toNode >= 0 && wire.toNode < static_cast<int>(graph.nodes.size()) &&
          !wire.toSlot.empty())
      {
        const NodeDesc& target = graph.nodes[static_cast<std::size_t>(wire.toNode)];
        const auto it = target.state.find(wire.toSlot);

        if (it != target.state.end())
          file.path = it->second;
        else if (wire.toSlot == "file")
        {
          const auto fallback = target.state.find("default");

          if (fallback != target.state.end())
            file.path = fallback->second;
        }
      }

      break;
    }

    files.push_back(std::move(file));
  }

  return files;
}

bool ValidateExposedFiles(const GraphDesc& graph, std::vector<ProductError>& errors)
{
  const std::size_t before = errors.size();
  const auto add = [&errors](std::string message) { errors.push_back({std::move(message)}); };
  std::set<std::string> ids;

  for (const NodeDesc& node : graph.nodes)
  {
    if (IsExposedNodeType(node.typeId) && !node.exposure.id.empty())
      ids.insert(node.exposure.id);
  }

  for (std::size_t index = 0; index < graph.nodes.size(); ++index)
  {
    const NodeDesc& node = graph.nodes[index];

    if (!IsFileExposedNodeType(node.typeId))
      continue;

    const std::string context =
      "exposed file node " + std::to_string(index) + " (\"" + node.fileExposure.id + "\")";

    if (node.fileExposure.id.empty())
      add("exposed file node " + std::to_string(index) + ": empty id");
    else if (!ids.insert(node.fileExposure.id).second)
      add(context + ": duplicate exposed id");

    if (node.fileExposure.name.empty())
      add(context + ": empty name");

    const FileWire* wire = nullptr;

    for (const FileWire& candidate : graph.fileWires)
    {
      if (candidate.fromNode == static_cast<int>(index))
      {
        wire = &candidate;
        break;
      }
    }

    if (wire == nullptr)
    {
      add(context + ": not wired to a file slot");
      continue;
    }

    if (wire->toNode < 0 || wire->toNode >= static_cast<int>(graph.nodes.size()))
      add(context + ": target node does not exist");
    else if (wire->toSlot.empty())
      add(context + ": target file slot is empty");
  }

  return errors.size() == before;
}

bool ParseProductVersion(const std::string& text, ProductVersion& version)
{
  int parts[3] = {0, 0, 0};
  int part = 0;
  bool digits = false;

  for (const char character : text)
  {
    if (character == '.')
    {
      if (!digits || part >= 2)
        return false;

      ++part;
      digits = false;
      continue;
    }

    if (character < '0' || character > '9')
      return false;

    int& value = parts[part];

    if (value > 1000000)
      return false;

    value = value * 10 + (character - '0');
    digits = true;
  }

  if (!digits || part != 2)
    return false;

  if (parts[0] > 65535 || parts[1] > 255 || parts[2] > 255)
    return false;

  version.major = parts[0];
  version.minor = parts[1];
  version.patch = parts[2];
  return true;
}

bool ValidateProductMetadata(const ProductMetadata& product, std::vector<ProductError>& errors)
{
  const std::size_t before = errors.size();

  if (product.name.empty())
    errors.push_back({"product: empty name"});

  if (!product.uniqueId.empty() && product.uniqueId.size() != 4)
    errors.push_back({"product: uniqueId must be four characters"});

  ProductVersion version;

  if (!ParseProductVersion(product.version, version))
    errors.push_back({"product: version must be MAJOR.MINOR.PATCH"});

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
