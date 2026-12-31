#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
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
  /** True when an exposed_file node can drive this type's "file" slot. */
  bool fileSlot = false;
  /** Opaque state key holding a bundled default resource path (for example
   *  "default" on the loader types); empty when the type takes none. */
  std::string defaultStateKey;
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
  /** True when an exposed_file node can drive this type's "file" slot. */
  bool fileSlot = false;
  /** Opaque state key holding a bundled default resource path, empty when
   *  the type takes none. */
  std::string defaultStateKey;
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

/** One file connection slot exposed by a subgraph node. */
struct NodeFileSlot
{
  /** Slot key stored in file wires and the node's state map. */
  std::string slot;
  /** Human-readable label from the inner exposed_file node. */
  std::string label;
  /** File dialog extension without the dot. */
  std::string extension;
};

/** One action connection slot exposed by a subgraph node. */
struct NodeActionSlot
{
  /** Slot key stored in action wires ("n<innerIndex>"). */
  std::string slot;
  /** Human-readable label from the inner exposed_action node. */
  std::string label;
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

      if (!processor && !galah::IsSubgraphNodeType(type.typeId))
        continue;

      NodeTypeInfo info;
      info.typeId = type.typeId;
      info.inputPorts = processor ? processor->NumInputPorts() : 0;
      info.outputPorts = processor ? processor->NumOutputPorts() : 0;
      if (processor)
        info.parameters = processor->GetParameterDescs();
      info.fileStateKey = type.fileStateKey;
      info.fileExtension = type.fileExtension;
      info.description = type.description;
      info.fileSlot = type.fileSlot;
      info.defaultStateKey = type.defaultStateKey;
      mTypes.emplace(type.typeId, std::move(info));
    }
  }

  /** Resolver for a subgraph node's ports from its referenced lab file. The
   *  canvas and catalog ask this instead of the zero-port catalog entry. */
  void SetSubgraphPortsResolver(std::function<NodePorts(const NodeDesc&)> resolver)
  {
    mSubgraphPorts = std::move(resolver);
    mPortCache.clear();
  }

  /** Resolver for a subgraph node's bindable rows: only the exposed nodes of
   *  the referenced lab, keyed by their inner graph parameter path (for
   *  example "n2/value") so control wires target the compiled composite. */
  void SetSubgraphParametersResolver(
    std::function<std::vector<ParameterDesc>(const NodeDesc&)> resolver)
  {
    mSubgraphParameters = std::move(resolver);
    mParameterCache.clear();
  }

  /** Resolver for a subgraph node's exposed file slots (inner exposed_file
   *  nodes), so the parent canvas can draw and connect their file points. */
  void SetSubgraphFileSlotsResolver(
    std::function<std::vector<NodeFileSlot>(const NodeDesc&)> resolver)
  {
    mSubgraphFileSlots = std::move(resolver);
    mFileSlotCache.clear();
  }

  /** Resolver for a subgraph node's exposed action slots (inner
   *  exposed_action nodes), so the parent canvas can draw and connect them. */
  void SetSubgraphActionSlotsResolver(
    std::function<std::vector<NodeActionSlot>(const NodeDesc&)> resolver)
  {
    mSubgraphActionSlots = std::move(resolver);
    mActionSlotCache.clear();
  }

  /** Drops cached shape data (for example after a subgraph file was reloaded). */
  void ClearPortCache()
  {
    mPortCache.clear();
    mParameterCache.clear();
    mFileSlotCache.clear();
    mActionSlotCache.clear();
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

  /** Parameters one configured node shows. Ordinary types use their static
   *  catalog entry; a subgraph resolves the exposed rows of its referenced
   *  file and caches them by path. */
  const std::vector<ParameterDesc>& Parameters(const NodeDesc& node) const
  {
    if (galah::IsSubgraphNodeType(node.typeId) && mSubgraphParameters)
    {
      const std::string key = "subgraph|" + node.subgraphPath;
      const auto cached = mParameterCache.find(key);

      if (cached != mParameterCache.end())
        return cached->second;

      return mParameterCache.emplace(key, mSubgraphParameters(node)).first->second;
    }

    const NodeTypeInfo* info = Find(node.typeId);
    return info != nullptr ? info->parameters : mEmptyParameters;
  }

  /** Exposed file slots of a subgraph node, cached by referenced lab path. */
  const std::vector<NodeFileSlot>& FileSlots(const NodeDesc& node) const
  {
    if (galah::IsSubgraphNodeType(node.typeId) && mSubgraphFileSlots)
    {
      const std::string key = "subgraph|" + node.subgraphPath;
      const auto cached = mFileSlotCache.find(key);

      if (cached != mFileSlotCache.end())
        return cached->second;

      return mFileSlotCache.emplace(key, mSubgraphFileSlots(node)).first->second;
    }

    return mEmptyFileSlots;
  }

  /** Exposed action slots of a subgraph node, cached by referenced lab path. */
  const std::vector<NodeActionSlot>& ActionSlots(const NodeDesc& node) const
  {
    if (galah::IsSubgraphNodeType(node.typeId) && mSubgraphActionSlots)
    {
      const std::string key = "subgraph|" + node.subgraphPath;
      const auto cached = mActionSlotCache.find(key);

      if (cached != mActionSlotCache.end())
        return cached->second;

      return mActionSlotCache.emplace(key, mSubgraphActionSlots(node)).first->second;
    }

    return mEmptyActionSlots;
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

    if (galah::IsSubgraphNodeType(node.typeId) && mSubgraphPorts)
    {
      const std::string key = "subgraph|" + node.subgraphPath;
      const auto cached = mPortCache.find(key);

      if (cached != mPortCache.end())
        return cached->second;

      return mPortCache.emplace(key, mSubgraphPorts(node)).first->second;
    }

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
  mutable std::map<std::string, std::vector<ParameterDesc>> mParameterCache;
  mutable std::map<std::string, std::vector<NodeFileSlot>> mFileSlotCache;
  mutable std::map<std::string, std::vector<NodeActionSlot>> mActionSlotCache;
  std::vector<ParameterDesc> mEmptyParameters;
  std::vector<NodeFileSlot> mEmptyFileSlots;
  std::vector<NodeActionSlot> mEmptyActionSlots;
  std::function<NodePorts(const NodeDesc&)> mSubgraphPorts;
  std::function<std::vector<ParameterDesc>(const NodeDesc&)> mSubgraphParameters;
  std::function<std::vector<NodeFileSlot>(const NodeDesc&)> mSubgraphFileSlots;
  std::function<std::vector<NodeActionSlot>(const NodeDesc&)> mSubgraphActionSlots;
};

/**
 * Multi-line explanation of a node type for an info panel: what it does, then
 * each parameter with its meaning, the names of stepped values and its flags.
 * Every processor type in the core library should provide a description and
 * parameter descriptions so this stays useful to people new to audio terms.
 */
inline std::string NodeTypeInfoText(const NodeTypeInfo& info)
{
  std::string text = info.description;

  if (info.parameters.empty())
    return text;

  text += "\n\nPARAMETERS";

  for (const ParameterDesc& desc : info.parameters)
  {
    text += "\n" + desc.id + " (" + desc.name + ")";

    if (!desc.description.empty())
      text += ": " + desc.description;

    // Stepped values are named, never shown as bare numbers.
    if (!desc.valueLabels.empty())
    {
      text += "\n    values:";

      for (const std::string& label : desc.valueLabels)
        text += " " + label;
    }
    else if (std::isfinite(desc.minValue) && std::isfinite(desc.maxValue))
    {
      char numbers[96];
      std::snprintf(numbers, sizeof(numbers), "\n    range: %.6g .. %.6g", desc.minValue,
                    desc.maxValue);
      text += numbers;

      if (!desc.unit.empty())
        text += " " + desc.unit;
    }
    else if (!desc.unit.empty())
    {
      text += "\n    unit: " + desc.unit;
    }

    if (galah::HasFlag(desc.flags, galah::ParameterFlags::RequiresPrepare))
      text += "\n    changing it rebuilds the graph";
  }

  return text;
}
} // namespace galah::iplug
