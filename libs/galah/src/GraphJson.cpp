#include "galah/GraphJson.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>

#include <nlohmann/json.hpp>

namespace galah
{
namespace
{
using Json = nlohmann::json;

GraphStateError MakeError(GraphStateErrorCode code, std::string message)
{
  GraphStateError error;
  error.code = code;
  error.message = std::move(message);
  return error;
}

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

Json FlagsToJson(ParameterFlags flags)
{
  Json list = Json::array();

  for (const FlagName& entry : kFlagNames)
  {
    if (HasFlag(flags, entry.flag))
      list.push_back(entry.name);
  }

  return list;
}

bool HasExposureConfig(const NodeDesc& node)
{
  const ExposureConfig& config = node.exposure;
  return IsExposedNodeType(node.typeId) || !config.id.empty() ||
         !config.group.empty() || !config.unit.empty() || !config.valueLabels.empty() ||
         config.minValue != ExposureConfig{}.minValue ||
         config.maxValue != ExposureConfig{}.maxValue ||
         config.skew != ExposureConfig{}.skew ||
         config.displayScale != ExposureConfig{}.displayScale ||
         config.flags != ExposureConfig{}.flags;
}

bool HasFileExposureConfig(const NodeDesc& node)
{
  const FileExposureConfig& config = node.fileExposure;
  return IsFileExposedNodeType(node.typeId) || !config.id.empty() ||
         !config.group.empty() || !config.extension.empty();
}

bool HasActionExposureConfig(const NodeDesc& node)
{
  return IsActionExposedNodeType(node.typeId) || !node.actionExposure.id.empty();
}

Json WriteFileExposureJson(const FileExposureConfig& config)
{
  return Json{
    {"id", config.id}, {"group", config.group}, {"extension", config.extension}};
}

bool ReadFileExposureJson(const Json& entry, FileExposureConfig& config, int nodeIndex,
                          int version, std::string& legacyName, GraphStateError& error)
{
  const std::string context = "nodes[" + std::to_string(nodeIndex) + "].fileExposure";

  if (!entry.is_object())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
    return false;
  }

  const auto readString = [&](const char* key, std::string& target)
  {
    const auto it = entry.find(key);

    if (it == entry.end())
      return true;

    if (!it->is_string())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        context + "." + key + " must be a string");
      return false;
    }

    target = it->get<std::string>();
    return true;
  };

  if (!readString("id", config.id))
    return false;

  if (version < 11 && !readString("name", legacyName))
    return false;

  return readString("group", config.group) && readString("extension", config.extension);
}

Json WriteActionExposureJson(const ActionExposureConfig& config)
{
  return Json{{"id", config.id}};
}

bool ReadActionExposureJson(const Json& entry, ActionExposureConfig& config, int nodeIndex,
                            GraphStateError& error)
{
  const std::string context = "nodes[" + std::to_string(nodeIndex) + "].actionExposure";

  if (!entry.is_object())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
    return false;
  }

  const auto id = entry.find("id");

  if (id == entry.end())
    return true;

  if (!id->is_string())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, context + ".id must be a string");
    return false;
  }

  config.id = id->get<std::string>();
  return true;
}

Json WriteExposureJson(const ExposureConfig& config)
{
  return Json{{"id", config.id},
              {"group", config.group},
              {"min", config.minValue},
              {"max", config.maxValue},
              {"skew", config.skew},
              {"unit", config.unit},
              {"displayScale", config.displayScale},
              {"flags", FlagsToJson(config.flags)},
              {"valueLabels", config.valueLabels}};
}

bool ReadExposureJson(const Json& entry, ExposureConfig& config, int nodeIndex, int version,
                      std::string& legacyName, GraphStateError& error)
{
  const std::string context = "nodes[" + std::to_string(nodeIndex) + "].exposure";

  if (!entry.is_object())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
    return false;
  }

  const auto readString = [&](const char* key, std::string& target, bool required)
  {
    const auto it = entry.find(key);

    if (it == entry.end())
    {
      if (required)
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + " is missing " + key);
        return false;
      }

      return true;
    }

    if (!it->is_string())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        context + "." + key + " must be a string");
      return false;
    }

    target = it->get<std::string>();
    return true;
  };

  const auto readNumber = [&](const char* key, double& target)
  {
    const auto it = entry.find(key);

    if (it == entry.end())
      return true;

    if (!it->is_number())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        context + "." + key + " must be a number");
      return false;
    }

    target = it->get<double>();
    return true;
  };

  if (!readString("id", config.id, false) ||
      (version < 11 && !readString("name", legacyName, false)) ||
      !readString("group", config.group, false) || !readString("unit", config.unit, false) ||
      !readNumber("min", config.minValue) || !readNumber("max", config.maxValue) ||
      !readNumber("skew", config.skew) || !readNumber("displayScale", config.displayScale))
    return false;

  const auto flagsIt = entry.find("flags");

  if (flagsIt != entry.end())
  {
    if (!flagsIt->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        context + ".flags must be an array");
      return false;
    }

    config.flags = ParameterFlags::None;

    for (const Json& item : *flagsIt)
    {
      if (!item.is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + ".flags must hold strings");
        return false;
      }

      const std::string name = item.get<std::string>();
      const auto match = std::find_if(std::begin(kFlagNames), std::end(kFlagNames),
                                     [&name](const FlagName& candidate)
                                     { return name == candidate.name; });

      if (match == std::end(kFlagNames))
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + ": unknown flag \"" + name + "\"");
        return false;
      }

      config.flags = config.flags | match->flag;
    }
  }

  const auto labelsIt = entry.find("valueLabels");

  if (labelsIt != entry.end())
  {
    if (!labelsIt->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        context + ".valueLabels must be an array");
      return false;
    }

    config.valueLabels.clear();

    for (const Json& item : *labelsIt)
    {
      if (!item.is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + ".valueLabels must hold strings");
        return false;
      }

      config.valueLabels.push_back(item.get<std::string>());
    }
  }

  return true;
}

Json WriteEndpoints(const std::vector<GraphEndpoint>& endpoints)
{
  Json array = Json::array();

  for (const GraphEndpoint& endpoint : endpoints)
  {
    // Channel layout is supplied by the host at compile time and never
    // persisted in graph JSON.
    array.push_back(Json{{"node", endpoint.node}, {"port", endpoint.port}});
  }

  return array;
}

bool ReadInt(const Json& object, const char* key, int& value)
{
  const auto it = object.find(key);

  if (it == object.end() || !it->is_number_integer())
    return false;

  value = it->get<int>();
  return true;
}

bool ReadEndpoints(const Json& root, const char* key, std::vector<GraphEndpoint>& endpoints,
                   GraphStateError& error)
{
  const auto it = root.find(key);

  if (it == root.end())
    return true; // Optional: an empty boundary.

  if (!it->is_array())
  {
    error = MakeError(GraphStateErrorCode::InvalidData,
                      std::string(key) + " must be an array");
    return false;
  }

  endpoints.resize(it->size());

  for (int index = 0; index < static_cast<int>(it->size()); ++index)
  {
    const Json& entry = (*it)[static_cast<std::size_t>(index)];
    GraphEndpoint& endpoint = endpoints[static_cast<std::size_t>(index)];

    if (!entry.is_object() || !ReadInt(entry, "node", endpoint.node) ||
        !ReadInt(entry, "port", endpoint.port))
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        std::string(key) + "[" + std::to_string(index) +
                          "] must be {\"node\": int, \"port\": int}");
      return false;
    }

    // v8 and older stored a "layout" string here; it is ignored on upgrade
    // because the host supplies the external input layout.
  }

  return true;
}
} // namespace

std::string SaveGraphJson(const GraphDesc& graph)
{
  Json root;
  root["version"] = kGraphStateVersion;

  Json nodes = Json::array();

  for (const NodeDesc& node : graph.nodes)
  {
    Json parameters = Json::object();

    for (const ParameterValue& value : node.parameters)
    {
      // JSON has no NaN/Inf; Compile rejects them, so a valid graph is finite.
      assert(std::isfinite(value.value) && "parameter values must be finite");
      parameters[value.id] = value.value;
    }

    Json state = Json::object();

    for (const auto& [key, value] : node.state)
      state[key] = value;

    Json entry{{"id", node.id},
               {"type", node.typeId},
               {"parameters", std::move(parameters)},
               {"state", std::move(state)}};

    // Optional display label; omitted when empty (v10+).
    if (!node.name.empty())
      entry["name"] = node.name;

    // Only written when off: enabled is the default.
    if (!node.enabled)
      entry["enabled"] = false;

    if (!node.subgraphPath.empty())
      entry["subgraph"] = node.subgraphPath;

    if (HasExposureConfig(node))
      entry["exposure"] = WriteExposureJson(node.exposure);

    if (HasFileExposureConfig(node))
      entry["fileExposure"] = WriteFileExposureJson(node.fileExposure);

    if (HasActionExposureConfig(node))
      entry["actionExposure"] = WriteActionExposureJson(node.actionExposure);

    // Exposed-node display ordering (v13+); omitted at the default zero.
    if (node.displayOrder != 0)
      entry["displayOrder"] = node.displayOrder;

    nodes.push_back(std::move(entry));
  }

  root["nodes"] = std::move(nodes);

  Json wires = Json::array();

  for (const Wire& wire : graph.wires)
  {
    wires.push_back(Json{{"fromNode", wire.fromNode},
                         {"fromPort", wire.fromPort},
                         {"toNode", wire.toNode},
                         {"toPort", wire.toPort}});
  }

  root["wires"] = std::move(wires);
  root["inputs"] = WriteEndpoints(graph.inputs);
  root["outputs"] = WriteEndpoints(graph.outputs);

  Json controlWires = Json::array();

  for (const ControlWire& wire : graph.controlWires)
  {
    controlWires.push_back(Json{{"fromNode", wire.fromNode},
                                 {"fromParameter", wire.fromParameter},
                                 {"toNode", wire.toNode},
                                 {"toParameter", wire.toParameter}});
  }

  root["controlWires"] = std::move(controlWires);

  Json fileWires = Json::array();

  for (const FileWire& wire : graph.fileWires)
  {
    fileWires.push_back(Json{
      {"fromNode", wire.fromNode}, {"toNode", wire.toNode}, {"toSlot", wire.toSlot}});
  }

  root["fileWires"] = std::move(fileWires);

  Json actionWires = Json::array();

  for (const ActionWire& wire : graph.actionWires)
  {
    actionWires.push_back(Json{
      {"fromNode", wire.fromNode}, {"toNode", wire.toNode}, {"toSlot", wire.toSlot}});
  }

  root["actionWires"] = std::move(actionWires);

  return root.dump(2);
}

bool LoadGraphJson(std::string_view json, GraphDesc& graph, GraphStateError& error)
{
  error = GraphStateError{};

  const Json root = Json::parse(json.begin(), json.end(), nullptr, false);

  if (root.is_discarded() || !root.is_object())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, "not a JSON graph document");
    return false;
  }

  int version = 0;

  if (!ReadInt(root, "version", version))
  {
    error = MakeError(GraphStateErrorCode::InvalidData, "missing integer version");
    return false;
  }

  if (version > kGraphStateVersion)
  {
    error = MakeError(GraphStateErrorCode::UnknownVersion,
                      "document version " + std::to_string(version) + " is newer than " +
                        std::to_string(kGraphStateVersion));
    return false;
  }

  // Versions 7-12 upgrade to 13: v13 adds exposed-node displayOrder (v7-v12
  // assign sequential orders over exposed nodes in node order, preserving
  // their previous order), v12 adds exposed_action config/action wires, v11
  // removes the duplicate exposure/file name fields (a legacy name becomes
  // the node name when the node has no name), v10 added optional node names,
  // v7 defaults the file-exposure fields, and v7/v8 ignore their persisted
  // external input layouts. Older split documents are rejected, never
  // reinterpreted.
  if (version < 7 || version > kGraphStateVersion)
  {
    error = MakeError(GraphStateErrorCode::UnknownVersion,
                      "document version " + std::to_string(version) + " is not supported");
    return false;
  }

  const auto nodesIt = root.find("nodes");

  if (nodesIt == root.end() || !nodesIt->is_array())
  {
    error = MakeError(GraphStateErrorCode::InvalidData, "nodes must be an array");
    return false;
  }

  GraphDesc loaded;
  loaded.nodes.resize(nodesIt->size());

  for (int index = 0; index < static_cast<int>(nodesIt->size()); ++index)
  {
    const Json& entry = (*nodesIt)[static_cast<std::size_t>(index)];
    NodeDesc& node = loaded.nodes[static_cast<std::size_t>(index)];

    if (!entry.is_object())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        "nodes[" + std::to_string(index) + "] must be an object");
      return false;
    }

    const auto idIt = entry.find("id");

    if (idIt == entry.end() || !idIt->is_number_unsigned())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        "nodes[" + std::to_string(index) + "].id must be an unsigned integer");
      return false;
    }

    node.id = idIt->get<std::uint64_t>();

    const auto typeIt = entry.find("type");

    if (typeIt == entry.end() || !typeIt->is_string())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        "nodes[" + std::to_string(index) + "].type must be a string");
      return false;
    }

    node.typeId = typeIt->get<std::string>();

    // Node names are only part of v10+; older documents upgrade with empty
    // names and any stray "name" field is not reinterpreted as metadata.
    if (version >= 10)
    {
      const auto nameIt = entry.find("name");

      if (nameIt != entry.end())
      {
        if (!nameIt->is_string())
        {
          error = MakeError(GraphStateErrorCode::InvalidData,
                            "nodes[" + std::to_string(index) + "].name must be a string");
          return false;
        }

        node.name = nameIt->get<std::string>();
      }
    }

    const auto parametersIt = entry.find("parameters");

    if (parametersIt != entry.end())
    {
      if (!parametersIt->is_object())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "nodes[" + std::to_string(index) + "].parameters must be an object");
        return false;
      }

      for (const auto& [id, value] : parametersIt->items())
      {
        if (!value.is_number())
        {
          error = MakeError(GraphStateErrorCode::InvalidData,
                            "nodes[" + std::to_string(index) + "].parameters." + id +
                              " must be a number");
          return false;
        }

        const double number = value.get<double>();

        if (!std::isfinite(number))
        {
          error = MakeError(GraphStateErrorCode::InvalidData,
                            "nodes[" + std::to_string(index) + "].parameters." + id +
                              " is not finite");
          return false;
        }

        node.parameters.push_back({id, number});
      }
    }

    const auto stateIt = entry.find("state");

    if (stateIt != entry.end())
    {
      if (!stateIt->is_object())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "nodes[" + std::to_string(index) + "].state must be an object");
        return false;
      }

      for (const auto& [key, value] : stateIt->items())
      {
        if (!value.is_string())
        {
          error = MakeError(GraphStateErrorCode::InvalidData,
                            "nodes[" + std::to_string(index) + "].state." + key +
                              " must be a string");
          return false;
        }

        node.state[key] = value.get<std::string>();
      }
    }

    const auto enabledIt = entry.find("enabled");

    if (enabledIt != entry.end())
    {
      if (!enabledIt->is_boolean())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "nodes[" + std::to_string(index) + "].enabled must be a boolean");
        return false;
      }

      node.enabled = enabledIt->get<bool>();
    }

    const auto subgraphIt = entry.find("subgraph");

    if (subgraphIt != entry.end())
    {
      if (!subgraphIt->is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "nodes[" + std::to_string(index) +
                            "].subgraph must be a string");
        return false;
      }

      node.subgraphPath = subgraphIt->get<std::string>();
    }

    std::string legacyExposureName;
    const auto exposureIt = entry.find("exposure");

    if (exposureIt != entry.end() &&
        !ReadExposureJson(*exposureIt, node.exposure, index, version, legacyExposureName,
                          error))
      return false;

    const auto fileExposureIt = entry.find("fileExposure");

    if (fileExposureIt != entry.end() &&
        !ReadFileExposureJson(*fileExposureIt, node.fileExposure, index, version,
                              legacyExposureName, error))
      return false;

    const auto actionExposureIt = entry.find("actionExposure");

    if (actionExposureIt != entry.end() &&
        !ReadActionExposureJson(*actionExposureIt, node.actionExposure, index, error))
      return false;

    // Display order is v13+ metadata; older documents migrate below.
    if (version >= 13)
    {
      const auto orderIt = entry.find("displayOrder");

      if (orderIt != entry.end())
      {
        bool valid = orderIt->is_number_integer();
        std::int64_t value = 0;

        if (valid)
        {
          if (orderIt->is_number_unsigned())
          {
            const std::uint64_t raw = orderIt->get<std::uint64_t>();

            if (raw > static_cast<std::uint64_t>(std::numeric_limits<int>::max()))
              valid = false;
            else
              value = static_cast<std::int64_t>(raw);
          }
          else
          {
            value = orderIt->get<std::int64_t>();
            valid = value >= 0 &&
                    value <= static_cast<std::int64_t>(std::numeric_limits<int>::max());
          }
        }

        if (!valid)
        {
          error = MakeError(GraphStateErrorCode::InvalidData,
                            "nodes[" + std::to_string(index) +
                              "].displayOrder must be a non-negative integer");
          return false;
        }

        node.displayOrder = static_cast<int>(value);
      }
    }

    if (version < 11 && node.name.empty() && !legacyExposureName.empty())
      node.name = std::move(legacyExposureName);
  }

  if (version < 13)
  {
    int displayOrder = 0;

    for (NodeDesc& node : loaded.nodes)
    {
      if (IsAnyExposedNodeType(node.typeId))
        node.displayOrder = displayOrder++;
    }
  }

  const auto wiresIt = root.find("wires");

  if (wiresIt != root.end())
  {
    if (!wiresIt->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData, "wires must be an array");
      return false;
    }

    loaded.wires.resize(wiresIt->size());

    for (int index = 0; index < static_cast<int>(wiresIt->size()); ++index)
    {
      const Json& entry = (*wiresIt)[static_cast<std::size_t>(index)];
      Wire& wire = loaded.wires[static_cast<std::size_t>(index)];

      if (!entry.is_object() || !ReadInt(entry, "fromNode", wire.fromNode) ||
          !ReadInt(entry, "fromPort", wire.fromPort) || !ReadInt(entry, "toNode", wire.toNode) ||
          !ReadInt(entry, "toPort", wire.toPort))
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "wires[" + std::to_string(index) +
                            "] must be {\"fromNode\": int, \"fromPort\": int, "
                            "\"toNode\": int, \"toPort\": int}");
        return false;
      }
    }
  }

  if (!ReadEndpoints(root, "inputs", loaded.inputs, error) ||
      !ReadEndpoints(root, "outputs", loaded.outputs, error))
  {
    return false;
  }

  const auto controlWires = root.find("controlWires");

  if (controlWires != root.end())
  {
    if (!controlWires->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData,
                        "controlWires must be an array");
      return false;
    }

    int index = 0;

    for (const Json& entry : *controlWires)
    {
      const std::string context = "controlWires[" + std::to_string(index) + "]";

      if (!entry.is_object())
      {
        error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
        return false;
      }

      ControlWire wire;

      if (!ReadInt(entry, "fromNode", wire.fromNode) ||
          !ReadInt(entry, "toNode", wire.toNode))
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + " must have integer fromNode and toNode");
        return false;
      }

      const auto fromParameter = entry.find("fromParameter");
      const auto toParameter = entry.find("toParameter");

      if (fromParameter == entry.end() || !fromParameter->is_string() ||
          toParameter == entry.end() || !toParameter->is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + " must have string fromParameter and toParameter");
        return false;
      }

      wire.fromParameter = fromParameter->get<std::string>();
      wire.toParameter = toParameter->get<std::string>();

      // Version 4 wires carried optional scale/offset; version 5 wires are
      // plain values (mapping is an explicit scale_offset node).
      loaded.controlWires.push_back(std::move(wire));
      ++index;
    }
  }

  const auto fileWires = root.find("fileWires");

  if (fileWires != root.end())
  {
    if (!fileWires->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData, "fileWires must be an array");
      return false;
    }

    int index = 0;

    for (const Json& entry : *fileWires)
    {
      const std::string context = "fileWires[" + std::to_string(index) + "]";

      if (!entry.is_object())
      {
        error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
        return false;
      }

      FileWire wire;

      if (!ReadInt(entry, "fromNode", wire.fromNode) || !ReadInt(entry, "toNode", wire.toNode))
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + " must have integer fromNode and toNode");
        return false;
      }

      const auto slot = entry.find("toSlot");

      if (slot == entry.end() || !slot->is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData, context + " must have string toSlot");
        return false;
      }

      wire.toSlot = slot->get<std::string>();
      loaded.fileWires.push_back(std::move(wire));
      ++index;
    }
  }

  const auto actionWires = root.find("actionWires");

  if (actionWires != root.end())
  {
    if (!actionWires->is_array())
    {
      error = MakeError(GraphStateErrorCode::InvalidData, "actionWires must be an array");
      return false;
    }

    int index = 0;

    for (const Json& entry : *actionWires)
    {
      const std::string context = "actionWires[" + std::to_string(index) + "]";

      if (!entry.is_object())
      {
        error = MakeError(GraphStateErrorCode::InvalidData, context + " must be an object");
        return false;
      }

      ActionWire wire;

      if (!ReadInt(entry, "fromNode", wire.fromNode) || !ReadInt(entry, "toNode", wire.toNode))
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          context + " must have integer fromNode and toNode");
        return false;
      }

      const auto slot = entry.find("toSlot");

      if (slot == entry.end() || !slot->is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData, context + " must have string toSlot");
        return false;
      }

      wire.toSlot = slot->get<std::string>();
      loaded.actionWires.push_back(std::move(wire));
      ++index;
    }
  }

  graph = std::move(loaded);
  return true;
}
} // namespace galah
