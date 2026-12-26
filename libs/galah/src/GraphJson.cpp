#include "galah/GraphJson.h"

#include <cassert>
#include <cmath>
#include <cstdint>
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

Json WriteEndpoints(const std::vector<GraphEndpoint>& endpoints, bool writeLayout)
{
  Json array = Json::array();

  for (const GraphEndpoint& endpoint : endpoints)
  {
    Json entry{{"node", endpoint.node}, {"port", endpoint.port}};

    if (writeLayout && endpoint.layout != ChannelLayout::Mono)
      entry["layout"] = ChannelLayoutName(endpoint.layout);

    array.push_back(std::move(entry));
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

    const auto layoutIt = entry.find("layout");

    if (layoutIt != entry.end())
    {
      if (!layoutIt->is_string())
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          std::string(key) + "[" + std::to_string(index) +
                            "].layout must be \"mono\" or \"stereo\"");
        return false;
      }

      const std::string layout = layoutIt->get<std::string>();

      if (layout == "mono")
        endpoint.layout = ChannelLayout::Mono;
      else if (layout == "stereo")
        endpoint.layout = ChannelLayout::Stereo;
      else
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          std::string(key) + "[" + std::to_string(index) +
                            "].layout must be \"mono\" or \"stereo\"");
        return false;
      }
    }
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

    // Only written when off: enabled is the default.
    if (!node.enabled)
      entry["enabled"] = false;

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
  root["inputs"] = WriteEndpoints(graph.inputs, true);
  root["outputs"] = WriteEndpoints(graph.outputs, false);

  Json controlWires = Json::array();

  for (const ControlWire& wire : graph.controlWires)
  {
    controlWires.push_back(Json{{"fromNode", wire.fromNode},
                                 {"fromParameter", wire.fromParameter},
                                 {"toNode", wire.toNode},
                                 {"toParameter", wire.toParameter}});
  }

  root["controlWires"] = std::move(controlWires);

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

  // Migration hook: version 2 has no enabled flag, so its nodes load enabled.
  if (version < 2 || version > kGraphStateVersion)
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

  graph = std::move(loaded);
  return true;
}
} // namespace galah
