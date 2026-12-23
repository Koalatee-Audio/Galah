#pragma once

#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Graph.h"
#include "galah/Parameter.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"

namespace galah::iplug
{
/** One processor type an editor offers, with its file-loading metadata. */struct NodeTypeSource
{
  std::string typeId;
  /** Opaque node state key that holds a file path; empty when none. */
  std::string fileStateKey;
  /** File extension for the open dialog (e.g. "nam" or "wav"). */
  std::string fileExtension;
  /** Palette group ("Filters", "Models"...), empty when ungrouped. */
  std::string category;
  /** One-line explanation of what the type does; empty when obvious. */
  std::string description;
};

/** What the editor needs to know about one processor type. */
struct NodeTypeInfo
{
  std::string typeId;
  int inputPorts = 0;
  int outputPorts = 0;
  std::vector<ParameterDesc> parameters;
  /** Opaque state key holding a file path, empty when the type takes none. */
  std::string fileStateKey;
  std::string fileExtension;
  std::string description;
};

/** Port surface of one node, resolved from its configured parameters. */
struct NodePorts
{
  int inputs = 0;
  int outputs = 0;
  /** Short port names for editors ("A", "L"); empty entries are unnamed. */
  std::vector<std::string> inputNames;
  std::vector<std::string> outputNames;
};

/**
 * Ports and parameter declarations per type, resolved once by instantiating
 * the registered processors (they are cheap to create: no audio setup yet).
 *
 * A type whose port count depends on a node parameter (a switch's outputs) is
 * instantiated per configuration instead, cached by the values involved.
 */
class NodeCatalog
{
public:
  NodeCatalog(const ProcessorRegistry& registry, const std::vector<NodeTypeSource>& types)
  : mRegistry(registry)
  {
    for (const NodeTypeSource& type : types)
    {
      NodeDesc desc;
      desc.typeId = type.typeId;
      std::unique_ptr<Processor> processor = registry.Create(desc);

      if (!processor)
        continue;

      NodeTypeInfo info;
      info.typeId = type.typeId;
      info.inputPorts = processor->NumInputPorts();
      info.outputPorts = processor->NumOutputPorts();
      info.parameters = processor->GetParameterDescs();
      info.fileStateKey = type.fileStateKey;
      info.fileExtension = type.fileExtension;
      info.description = type.description;
      mTypes.emplace(type.typeId, std::move(info));
    }
  }

  const NodeTypeInfo* Find(const std::string& typeId) const
  {
    const auto it = mTypes.find(typeId);
    return it != mTypes.end() ? &it->second : nullptr;
  }

  const std::vector<ParameterDesc>* Parameters(const std::string& typeId) const
  {
    const NodeTypeInfo* info = Find(typeId);
    return info != nullptr ? &info->parameters : nullptr;
  }

  /**
   * Ports for one node: the type's base counts, or the configured ones when a
   * parameter shapes them. Only such types are instantiated, once per
   * configuration, so this stays cheap on the draw path.
   */
  NodePorts Ports(const NodeDesc& node) const
  {
    const NodeTypeInfo* info = Find(node.typeId);

    if (info == nullptr)
      return {};

    bool shaped = false;

    for (const ParameterDesc& desc : info->parameters)
      shaped = shaped || !desc.countParameter.empty();

    std::string key = node.typeId;

    if (shaped)
    {
      for (const ParameterValue& value : node.parameters)
        key += "|" + value.id + "=" + std::to_string(value.value);
    }

    const auto it = mPortCache.find(key);

    if (it != mPortCache.end())
      return it->second;

    NodePorts ports{info->inputPorts, info->outputPorts};
    const std::unique_ptr<Processor> processor =
      mRegistry.Create(shaped ? node : NodeDesc{.typeId = node.typeId});

    if (processor)
    {
      ports.inputs = processor->NumInputPorts();
      ports.outputs = processor->NumOutputPorts();

      for (int port = 0; port < ports.inputs; ++port)
        ports.inputNames.emplace_back(processor->InputPortName(port));

      for (int port = 0; port < ports.outputs; ++port)
        ports.outputNames.emplace_back(processor->OutputPortName(port));
    }

    return mPortCache.emplace(std::move(key), std::move(ports)).first->second;
  }

private:
  ProcessorRegistry mRegistry;
  std::map<std::string, NodeTypeInfo> mTypes;
  mutable std::map<std::string, NodePorts> mPortCache;
};

/**
 * Multi-line explanation of a node type for an info panel: what it does, then
 * each parameter with its unit and flags. Every processor type in the core
 * library should provide a description so this is always useful.
 */
inline std::string NodeTypeInfoText(const NodeTypeInfo& info)
{
  std::string text = info.description;

  const auto addLine = [&text](const std::string& line)
  {
    if (!text.empty())
      text += "\n";

    text += line;
  };

  for (const ParameterDesc& desc : info.parameters)
  {
    std::string line = desc.id + " - " + desc.name;
    char numbers[96];

    if (std::isfinite(desc.minValue) && std::isfinite(desc.maxValue))
    {
      std::snprintf(numbers, sizeof(numbers), " [%.6g..%.6g]", desc.minValue, desc.maxValue);
      line += numbers;
    }

    if (!desc.unit.empty())
      line += " " + desc.unit;

    if (galah::HasFlag(desc.flags, galah::ParameterFlags::Stepped))
      line += " (stepped)";

    if (galah::HasFlag(desc.flags, galah::ParameterFlags::RequiresPrepare))
      line += " (rebuilds the graph)";

    addLine(line);
  }

  return text;
}
} // namespace galah::iplug
