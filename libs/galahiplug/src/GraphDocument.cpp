#include "galahiplug/GraphDocument.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/GraphJson.h"
#include "galah/Logic.h"

namespace galah::iplug
{
void AdjustExposedPathsAfterRemoval(std::vector<galah::ExposedParameter>& parameters,
                                     int removedIndex);

namespace
{
// Version 7 carries the exposed parameter displayScale in the product
// sections; v6 documents upgrade with displayScale 1.0. Version 6 moves
// product logic (macros and calculations) into the graph as logic nodes and
// control wires; v5 documents are migrated on load. Version 5 adds the UI
// element's named `action` field (buttons) and makes footswitch/led
// parameter-bound; version 4 adds the custom UI theme overrides, the image
// element fields and the meter's right binding; version 3 adds the UI theme;
// version 2 adds the product sections and the UI spec; version 1 (graph and
// positions only) is still accepted and upgraded on load. A document without
// a theme gets the default one.
constexpr int kDocumentVersion = 7;

/** Drops a node index from a wire list and shifts the ones after it. */
void RemoveNodeFromWires(std::vector<Wire>& wires, int index)
{
  for (int wire = static_cast<int>(wires.size()) - 1; wire >= 0; --wire)
  {
    Wire& connection = wires[static_cast<std::size_t>(wire)];

    if (connection.fromNode == index || connection.toNode == index)
    {
      wires.erase(wires.begin() + wire);
      continue;
    }

    if (connection.fromNode > index)
      --connection.fromNode;

    if (connection.toNode > index)
      --connection.toNode;
  }
}

/** Drops a node index from a control wire list and shifts the ones after it. */
void RemoveNodeFromControlWires(std::vector<ControlWire>& wires, int index)
{
  for (int wire = static_cast<int>(wires.size()) - 1; wire >= 0; --wire)
  {
    ControlWire& connection = wires[static_cast<std::size_t>(wire)];

    if (connection.fromNode == index || connection.toNode == index)
    {
      wires.erase(wires.begin() + wire);
      continue;
    }

    if (connection.fromNode > index)
      --connection.fromNode;

    if (connection.toNode > index)
      --connection.toNode;
  }
}

/** Drops a node index from an endpoint list and shifts the ones after it. */
void RemoveNodeFromEndpoints(std::vector<GraphEndpoint>& endpoints, int index)
{
  for (int endpoint = static_cast<int>(endpoints.size()) - 1; endpoint >= 0; --endpoint)
  {
    GraphEndpoint& value = endpoints[static_cast<std::size_t>(endpoint)];

    if (value.node == index)
    {
      endpoints.erase(endpoints.begin() + endpoint);
      continue;
    }

    if (value.node > index)
      --value.node;
  }
}

/** Splits a graph parameter path "n<index>/<parameter>" into its parts. */
bool SplitParameterPath(const std::string& path, int& nodeIndex, std::string& parameterId)
{
  if (path.size() < 3 || path[0] != 'n')
    return false;

  const std::size_t slash = path.find('/');

  if (slash == std::string::npos || slash <= 1 || slash + 1 >= path.size())
    return false;

  try
  {
    nodeIndex = std::stoi(path.substr(1, slash - 1));
  }
  catch (...)
  {
    return false;
  }

  if (nodeIndex < 0)
    return false;

  parameterId = path.substr(slash + 1);
  return true;
}

/**
 * Version 5 documents carried macros and calculations in product sections.
 * Version 6 turns them into logic nodes and control wires: a macro becomes a
 * `macro` node whose `value` is exposed, a tempo_sync calculation becomes a
 * `tempo_sync` node, and a unit_conversion calculation becomes a
 * `unit_conversion` node. Their outputs are wired to the old targets.
 */
void MigrateLegacyLogic(const nlohmann::json& root, GraphDesc& graph,
                         std::vector<galah::ExposedParameter>& parameters,
                         std::uint64_t& nextId,
                         std::map<std::uint64_t, GraphDocument::Position>& positions)
{
  const auto addNode = [&](const std::string& type, std::vector<galah::ParameterValue> params)
  {
    galah::NodeDesc node;
    node.id = nextId++;
    node.typeId = type;
    node.parameters = std::move(params);
    graph.nodes.push_back(node);
    const int index = static_cast<int>(graph.nodes.size()) - 1;
    positions[node.id] = {40.f + 24.f * static_cast<float>(index % 8),
                           40.f + 28.f * static_cast<float>(index % 6)};
    return index;
  };

  const auto macrosIt = root.find("macros");

  if (macrosIt != root.end() && macrosIt->is_array())
  {
    for (const nlohmann::json& entry : *macrosIt)
    {
      if (!entry.is_object())
        continue;

      const std::string id = entry.value("id", std::string());

      if (id.empty())
        continue;

      galah::ExposedParameter exposed;
      exposed.id = id;
      exposed.name = entry.value("name", id);
      exposed.minValue = entry.value("min", 0.0);
      exposed.maxValue = entry.value("max", 1.0);
      exposed.defaultValue = entry.value("default", 0.0);

      const int nodeIndex = addNode("value", {{"value", exposed.defaultValue}});
      exposed.path = "n" + std::to_string(nodeIndex) + "/value";
      parameters.push_back(exposed);

      const auto targetsIt = entry.find("targets");

      if (targetsIt != entry.end() && targetsIt->is_array())
      {
        for (const nlohmann::json& target : *targetsIt)
        {
          if (!target.is_object())
            continue;

          const std::string path = target.value("path", std::string());
          int targetNode = -1;
          std::string targetParameter;

          if (!SplitParameterPath(path, targetNode, targetParameter) ||
              targetNode >= nodeIndex)
            continue;

          const double scale = target.value("scale", 1.0);
          const double offset = target.value("offset", 0.0);

          if (scale == 1.0 && offset == 0.0)
          {
            ControlWire wire;
            wire.fromNode = nodeIndex;
            wire.fromParameter = "value";
            wire.toNode = targetNode;
            wire.toParameter = targetParameter;
            graph.controlWires.push_back(std::move(wire));
          }
          else
          {
            // The old macro target mapped with scale/offset; represent that as
            // an explicit scale_offset node now that wires are plain values.
            const int mapIndex = addNode(
              "scale_offset", {{"input", 0.0}, {"scale", scale}, {"offset", offset}});
            ControlWire intoMap;
            intoMap.fromNode = nodeIndex;
            intoMap.fromParameter = "value";
            intoMap.toNode = mapIndex;
            intoMap.toParameter = "input";
            graph.controlWires.push_back(std::move(intoMap));
            ControlWire outOfMap;
            outOfMap.fromNode = mapIndex;
            outOfMap.fromParameter = "out";
            outOfMap.toNode = targetNode;
            outOfMap.toParameter = targetParameter;
            graph.controlWires.push_back(std::move(outOfMap));
          }
        }
      }
    }
  }

  const auto calculationsIt = root.find("calculations");

  if (calculationsIt != root.end() && calculationsIt->is_array())
  {
    const std::vector<std::string> divisions = galah::TempoSyncNode::DivisionLabels();
    const std::vector<std::string> units = galah::UnitConversionNode::UnitLabels();

    for (const nlohmann::json& entry : *calculationsIt)
    {
      if (!entry.is_object())
        continue;

      int targetNode = -1;
      std::string targetParameter;

      if (!SplitParameterPath(entry.value("target", std::string()), targetNode, targetParameter))
        continue;

      const std::string kind = entry.value("kind", std::string());
      const nlohmann::json arguments = entry.value("arguments", nlohmann::json::object());

      if (kind == "tempo_sync")
      {
        int divisionIndex = -1;

        if (arguments.contains("division") && arguments["division"].is_string())
        {
          std::string division = arguments["division"].get<std::string>();

          if (!division.empty() && division.back() == '.')
            division.back() = 'D';
          else if (!division.empty() && division.back() == 't')
            division.back() = 'T';

          for (int index = 0; index < static_cast<int>(divisions.size()); ++index)
          {
            if (divisions[static_cast<std::size_t>(index)] == division)
              divisionIndex = index;
          }
        }

        if (divisionIndex < 0)
          divisionIndex = 1;

        const int nodeIndex = addNode("tempo_sync", {{"division", static_cast<double>(divisionIndex)}});

        // An optional divisionSource expressed as an exposed parameter id.
        if (arguments.contains("divisionSource") && arguments["divisionSource"].is_string())
        {
          const std::string sourceId = arguments["divisionSource"].get<std::string>();

          for (const galah::ExposedParameter& parameter : parameters)
          {
            if (parameter.id != sourceId)
              continue;

            int sourceNode = -1;
            std::string sourceParameter;

            if (SplitParameterPath(parameter.path, sourceNode, sourceParameter))
            {
              ControlWire wire;
              wire.fromNode = sourceNode;
              wire.fromParameter = sourceParameter;
              wire.toNode = nodeIndex;
              wire.toParameter = "division";
              graph.controlWires.push_back(std::move(wire));
            }

            break;
          }
        }

        ControlWire wire;
        wire.fromNode = nodeIndex;
        wire.fromParameter = "out";
        wire.toNode = targetNode;
        wire.toParameter = targetParameter;
        graph.controlWires.push_back(std::move(wire));
      }
      else if (kind == "unit_conversion")
      {
        const std::string sourcePath = arguments.value("source", std::string());
        const std::string fromName = arguments.value("from", std::string("percent"));
        const std::string toName = arguments.value("to", std::string("linear"));
        int fromIndex = -1;
        int toIndex = -1;

        for (int index = 0; index < static_cast<int>(units.size()); ++index)
        {
          if (units[static_cast<std::size_t>(index)] == fromName)
            fromIndex = index;
          if (units[static_cast<std::size_t>(index)] == toName)
            toIndex = index;
        }

        if (fromIndex < 0 || toIndex < 0)
          continue;

        const int nodeIndex = addNode(
          "unit_conversion", {{"input", 0.0},
                                {"from", static_cast<double>(fromIndex)},
                                {"to", static_cast<double>(toIndex)}});
        int sourceNode = -1;
        std::string sourceParameter;

        if (SplitParameterPath(sourcePath, sourceNode, sourceParameter))
        {
          ControlWire readWire;
          readWire.fromNode = sourceNode;
          readWire.fromParameter = sourceParameter;
          readWire.toNode = nodeIndex;
          readWire.toParameter = "input";
          graph.controlWires.push_back(std::move(readWire));
        }

        ControlWire wire;
        wire.fromNode = nodeIndex;
        wire.fromParameter = "out";
        wire.toNode = targetNode;
        wire.toParameter = targetParameter;
        graph.controlWires.push_back(std::move(wire));
      }
    }
  }
}
} // namespace

GraphDocument::GraphDocument()
{
  mPositions[kGraphInputId] = {24.f, 150.f};
  mPositions[kGraphOutputId] = {520.f, 150.f};
}

std::uint64_t GraphDocument::AddNode(std::string typeId, Position position)
{
  const std::uint64_t id = mNextId++;
  NodeDesc node;
  node.id = id;
  node.typeId = std::move(typeId);

  if (galah::IsExposedNodeType(node.typeId))
  {
    node.exposure.id = (node.typeId == "exposed_value" ? "value_" : "output_") +
                       std::to_string(id);
    node.exposure.name = node.typeId == "exposed_value" ? "Value" : "Output";
  }

  mDescription.nodes.push_back(std::move(node));
  mPositions[id] = position;
  ++mRevision;
  return id;
}

bool GraphDocument::RemoveNode(std::uint64_t id)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  mDescription.nodes.erase(mDescription.nodes.begin() + index);
  RemoveNodeFromWires(mDescription.wires, index);
  RemoveNodeFromEndpoints(mDescription.inputs, index);
  RemoveNodeFromEndpoints(mDescription.outputs, index);
  RemoveNodeFromControlWires(mDescription.controlWires, index);
  AdjustExposedPathsAfterRemoval(mProduct.parameters, index);
  mPositions.erase(id);

  if (mSelected == id)
    mSelected = 0;

  ++mRevision;
  return true;
}

bool GraphDocument::Connect(std::uint64_t from, int fromPort, std::uint64_t to, int toPort)
{
  const int fromIndex = IndexOf(from);
  const int toIndex = IndexOf(to);

  if (fromIndex < 0 || toIndex < 0)
    return false;

  Disconnect(to, toPort);
  mDescription.wires.push_back(Wire{fromIndex, fromPort, toIndex, toPort});
  ++mRevision;
  return true;
}

bool GraphDocument::Disconnect(std::uint64_t to, int toPort)
{
  const int toIndex = IndexOf(to);

  if (toIndex < 0)
    return false;

  for (int index = static_cast<int>(mDescription.wires.size()) - 1; index >= 0; --index)
  {
    const Wire& wire = mDescription.wires[static_cast<std::size_t>(index)];

    if (wire.toNode == toIndex && wire.toPort == toPort)
    {
      mDescription.wires.erase(mDescription.wires.begin() + index);
      ++mRevision;
      return true;
    }
  }

  // The input may come from the graph boundary instead of a wire.
  for (int index = static_cast<int>(mDescription.inputs.size()) - 1; index >= 0; --index)
  {
    const GraphEndpoint& endpoint = mDescription.inputs[static_cast<std::size_t>(index)];

    if (endpoint.node == toIndex && endpoint.port == toPort)
    {
      mDescription.inputs.erase(mDescription.inputs.begin() + index);
      ++mRevision;
      return true;
    }
  }

  return false;
}

bool GraphDocument::RemoveWire(int index)
{
  if (index < 0 || index >= static_cast<int>(mDescription.wires.size()))
    return false;

  mDescription.wires.erase(mDescription.wires.begin() + index);
  ++mRevision;
  return true;
}

bool GraphDocument::ConnectControl(std::uint64_t from, const std::string& fromParameter,
                                   std::uint64_t to, const std::string& toParameter)
{
  const int fromIndex = IndexOf(from);
  const int toIndex = IndexOf(to);

  if (fromIndex < 0 || toIndex < 0 || fromParameter.empty() || toParameter.empty())
    return false;

  // One control source per destination parameter: replace an existing wire.
  for (int index = static_cast<int>(mDescription.controlWires.size()) - 1; index >= 0; --index)
  {
    const ControlWire& wire = mDescription.controlWires[static_cast<std::size_t>(index)];

    if (wire.toNode == toIndex && wire.toParameter == toParameter)
      mDescription.controlWires.erase(mDescription.controlWires.begin() + index);
  }

  ControlWire wire;
  wire.fromNode = fromIndex;
  wire.fromParameter = fromParameter;
  wire.toNode = toIndex;
  wire.toParameter = toParameter;
  mDescription.controlWires.push_back(std::move(wire));
  ++mRevision;
  return true;
}

bool GraphDocument::RemoveControlWire(int index)
{
  if (index < 0 || index >= static_cast<int>(mDescription.controlWires.size()))
    return false;

  mDescription.controlWires.erase(mDescription.controlWires.begin() + index);
  ++mRevision;
  return true;
}

bool GraphDocument::SetGraphInput(std::uint64_t node, int port){
  const int index = IndexOf(node);

  if (index < 0)
    return false;

  mDescription.inputs = {GraphEndpoint{index, port, mInputLayout}};
  ++mRevision;
  return true;
}

bool GraphDocument::SetGraphInputLayout(galah::ChannelLayout layout)
{
  if (mInputLayout == layout)
    return false;

  mInputLayout = layout;

  for (GraphEndpoint& endpoint : mDescription.inputs)
    endpoint.layout = layout;

  ++mRevision;
  return true;
}

bool GraphDocument::SetGraphOutput(std::uint64_t node, int port)
{
  const int index = IndexOf(node);

  if (index < 0)
    return false;

  mDescription.outputs = {GraphEndpoint{index, port}};
  ++mRevision;
  return true;
}

bool GraphDocument::ClearGraphInput()
{
  if (mDescription.inputs.empty())
    return false;

  mDescription.inputs.clear();
  ++mRevision;
  return true;
}

bool GraphDocument::ClearGraphOutput()
{
  if (mDescription.outputs.empty())
    return false;

  mDescription.outputs.clear();
  ++mRevision;
  return true;
}

bool GraphDocument::SetParameter(std::uint64_t id, const std::string& parameterId, double value)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  for (ParameterValue& parameter : mDescription.nodes[static_cast<std::size_t>(index)].parameters)
  {
    if (parameter.id == parameterId)
    {
      parameter.value = value;
      return true;
    }
  }

  mDescription.nodes[static_cast<std::size_t>(index)].parameters.push_back({parameterId, value});
  return true;
}

bool GraphDocument::SetState(std::uint64_t id, const std::string& key, const std::string& value)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  mDescription.nodes[static_cast<std::size_t>(index)].state[key] = value;
  // The processor is rebuilt from this state, so it is a structural change.
  ++mRevision;
  return true;
}

int GraphDocument::NodeIndexFromPath(const std::string& path)
{
  int nodeIndex = -1;
  std::string parameterId;
  return SplitParameterPath(path, nodeIndex, parameterId) ? nodeIndex : -1;
}

GraphDocument::ParameterExposure GraphDocument::ExposureOf(int nodeIndex,
                                                            const std::string& parameterId) const
{
  ParameterExposure result;

  if (nodeIndex < 0 ||
      nodeIndex >= static_cast<int>(mDescription.nodes.size()) ||
      parameterId.empty())
    return result;

  const std::string path = "n" + std::to_string(nodeIndex) + "/" + parameterId;
  const NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(nodeIndex)];

  if (galah::IsExposedNodeType(node.typeId) && parameterId == "value")
  {
    result.kind = ParameterExposure::Kind::Direct;
    result.exposedId = node.exposure.id;
    result.sourcePath = path;
    return result;
  }

  for (const galah::ExposedParameter& parameter : mProduct.parameters)
  {
    if (parameter.path == path)
    {
      result.kind = ParameterExposure::Kind::Direct;
      result.exposedId = parameter.id;
      result.sourcePath = path;
      return result;
    }
  }

  for (const galah::ControlWire& wire : mDescription.controlWires)
  {
    if (wire.toNode != nodeIndex || wire.toParameter != parameterId)
      continue;

    result.sourcePath = "n" + std::to_string(wire.fromNode) + "/" + wire.fromParameter;
    result.kind = ParameterExposure::Kind::FromLogic;

    if (wire.fromNode >= 0 &&
        wire.fromNode < static_cast<int>(mDescription.nodes.size()))
    {
      const NodeDesc& source =
        mDescription.nodes[static_cast<std::size_t>(wire.fromNode)];

      if (source.typeId == "exposed_value" && wire.fromParameter == "value")
      {
        result.kind = ParameterExposure::Kind::FromExposedSource;
        result.exposedId = source.exposure.id;
        return result;
      }
    }

    for (const galah::ExposedParameter& parameter : mProduct.parameters)
    {
      if (parameter.path == result.sourcePath)
      {
        result.kind = ParameterExposure::Kind::FromExposedSource;
        result.exposedId = parameter.id;
        break;
      }
    }

    return result;
  }

  return result;
}

GraphDocument::ParameterExposure GraphDocument::ExposureOfPath(const std::string& path) const
{
  int nodeIndex = -1;
  std::string parameterId;

  if (!SplitParameterPath(path, nodeIndex, parameterId))
    return {};

  return ExposureOf(nodeIndex, parameterId);
}

/** Shifts exposed parameter paths that referenced nodes after a removed node. */
void AdjustExposedPathsAfterRemoval(std::vector<galah::ExposedParameter>& parameters,
                                     int removedIndex)
{
  for (auto it = parameters.begin(); it != parameters.end();)
  {
    int nodeIndex = -1;
    std::string parameterId;

    if (!SplitParameterPath(it->path, nodeIndex, parameterId))
    {
      ++it;
      continue;
    }

    if (nodeIndex == removedIndex)
    {
      // The parameter's owning node is gone; drop the now-dangling entry.
      it = parameters.erase(it);
      continue;
    }

    if (nodeIndex > removedIndex)
      it->path = "n" + std::to_string(nodeIndex - 1) + "/" + parameterId;

    ++it;
  }
}

bool GraphDocument::SetNodeEnabled(std::uint64_t id, bool enabled)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (node.enabled == enabled)
    return false;

  node.enabled = enabled;
  ++mRevision;
  return true;
}

void GraphDocument::ReplaceGraph(GraphDesc description)
{
  mDescription = std::move(description);

  if (!mDescription.inputs.empty())
    mInputLayout = mDescription.inputs.front().layout;

  for (const NodeDesc& node : mDescription.nodes)
    mNextId = std::max(mNextId, node.id + 1);

  mSelected = 0;
  ++mRevision;
}

int GraphDocument::IndexOf(std::uint64_t id) const
{
  for (int index = 0; index < static_cast<int>(mDescription.nodes.size()); ++index)
  {
    if (mDescription.nodes[static_cast<std::size_t>(index)].id == id)
      return index;
  }

  return -1;
}

const galah::NodeDesc* GraphDocument::Node(std::uint64_t id) const
{
  const int index = IndexOf(id);
  return index >= 0 ? &mDescription.nodes[static_cast<std::size_t>(index)] : nullptr;
}

bool GraphDocument::SetNodeExposure(std::uint64_t id,
                                    const galah::ExposureConfig& exposure)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (!galah::IsExposedNodeType(node.typeId))
    return false;

  node.exposure = exposure;
  ++mRevision;
  return true;
}

bool GraphDocument::SetNodeSubgraph(std::uint64_t id, const std::string& path)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (!galah::IsSubgraphNodeType(node.typeId))
    return false;

  if (node.subgraphPath == path)
    return true;

  node.subgraphPath = path;
  ++mRevision;
  return true;
}

std::vector<galah::ExposedParameter> GraphDocument::ExposedParameters() const
{
  return galah::DeriveExposedParameters(mDescription);
}

GraphDocument::Position GraphDocument::NodePosition(std::uint64_t id) const
{
  const auto it = mPositions.find(id);
  return it != mPositions.end() ? it->second : Position{};
}

void GraphDocument::SetNodePosition(std::uint64_t id, Position position)
{
  mPositions[id] = position;
}

std::uint64_t GraphDocument::NodeIdAt(int index) const
{
  if (index < 0 || index >= static_cast<int>(mDescription.nodes.size()))
    return 0;

  return mDescription.nodes[static_cast<std::size_t>(index)].id;
}

std::string GraphDocument::SaveDocumentJson() const
{
  nlohmann::json root;
  root["version"] = kDocumentVersion;
  root["nextId"] = mNextId;
  // The graph itself uses the shared Galah JSON model.
  root["graph"] = nlohmann::json::parse(galah::SaveGraphJson(mDescription));

  nlohmann::json positions = nlohmann::json::object();

  for (const auto& [id, position] : mPositions)
    positions[std::to_string(id)] = nlohmann::json{{"x", position.x}, {"y", position.y}};

  root["positions"] = std::move(positions);

  // The product sections and the UI spec share the document with the graph.
  galah::ProductDescriptor descriptor = mProduct;
  descriptor.graph = mDescription;
  const nlohmann::json sections =
    nlohmann::json::parse(galah::SaveProductSectionsJson(descriptor));

  for (const auto& item : sections.items())
    root[item.key()] = item.value();

  root["ui"] = nlohmann::json::parse(SaveUiJson(mUi));
  return root.dump(2);
}

std::string GraphDocument::SaveGraphDocumentJson() const
{
  constexpr int kGraphDocumentVersion = 9;

  nlohmann::json root;
  root["version"] = kGraphDocumentVersion;
  root["nextId"] = mNextId;
  root["graph"] = nlohmann::json::parse(galah::SaveGraphJson(mDescription));

  nlohmann::json positions = nlohmann::json::object();

  for (const auto& [id, position] : mPositions)
    positions[std::to_string(id)] = nlohmann::json{{"x", position.x}, {"y", position.y}};

  root["positions"] = std::move(positions);
  return root.dump(2);
}

bool GraphDocument::LoadGraphDocumentJson(const std::string& json, std::string& error)
{
  error.clear();
  const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
  {
    error = "not a GalahLab graph document";
    return false;
  }

  const auto versionIt = root.find("version");

  if (versionIt == root.end() || !versionIt->is_number_integer())
  {
    error = "missing integer document version";
    return false;
  }

  const int version = versionIt->get<int>();

  if (version != 9)
  {
    error = "unsupported document version " + std::to_string(version) +
            " (GalahLab graph documents are v9; older formats are rejected)";
    return false;
  }

  const auto graphIt = root.find("graph");

  if (graphIt == root.end())
  {
    error = "missing graph";
    return false;
  }

  GraphDesc description;
  galah::GraphStateError stateError;

  if (!galah::LoadGraphJson(graphIt->dump(), description, stateError))
  {
    error = stateError.message;
    return false;
  }

  std::map<std::uint64_t, Position> positions;
  positions[kGraphInputId] = {24.f, 150.f};
  positions[kGraphOutputId] = {520.f, 150.f};

  const auto positionsIt = root.find("positions");

  if (positionsIt != root.end())
  {
    if (!positionsIt->is_object())
    {
      error = "positions must be an object";
      return false;
    }

    for (const auto& [key, value] : positionsIt->items())
    {
      if (!value.is_object() || !value.contains("x") || !value.contains("y") ||
          !value["x"].is_number() || !value["y"].is_number())
      {
        error = "position " + key + " must be {x, y}";
        return false;
      }

      positions[std::strtoull(key.c_str(), nullptr, 10)] = {value["x"].get<float>(),
                                                           value["y"].get<float>()};
    }
  }

  std::uint64_t nextId = 3;
  const auto nextIt = root.find("nextId");

  if (nextIt != root.end())
  {
    if (!nextIt->is_number_unsigned())
    {
      error = "nextId must be an unsigned integer";
      return false;
    }

    nextId = nextIt->get<std::uint64_t>();
  }

  for (const NodeDesc& node : description.nodes)
    nextId = std::max(nextId, node.id + 1);

  nextId = std::max(nextId, std::uint64_t{3});

  mDescription = std::move(description);
  mInputLayout = mDescription.inputs.empty()
                    ? galah::ChannelLayout::Mono
                    : mDescription.inputs.front().layout;
  mPositions = std::move(positions);
  mNextId = nextId;
  mProduct = {};
  mProduct.graph = mDescription;
  mUi = {};
  mSelected = 0;
  ++mRevision;
  return true;
}

bool GraphDocument::LoadDocumentJson(const std::string& json, std::string& error)
{
  error.clear();
  const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
  {
    error = "not a GalahLab document";
    return false;
  }

  const auto versionIt = root.find("version");

  if (versionIt == root.end() || !versionIt->is_number_integer() ||
      versionIt->get<int>() < 1 || versionIt->get<int>() > kDocumentVersion)
  {
    error = "unsupported document version";
    return false;
  }

  const int version = versionIt->get<int>();

  const auto graphIt = root.find("graph");

  if (graphIt == root.end())
  {
    error = "missing graph";
    return false;
  }

  GraphDesc description;
  galah::GraphStateError stateError;

  if (!galah::LoadGraphJson(graphIt->dump(), description, stateError))
  {
    error = stateError.message;
    return false;
  }

  std::map<std::uint64_t, Position> positions;
  positions[kGraphInputId] = {24.f, 150.f};
  positions[kGraphOutputId] = {520.f, 150.f};

  const auto positionsIt = root.find("positions");

  if (positionsIt != root.end())
  {
    if (!positionsIt->is_object())
    {
      error = "positions must be an object";
      return false;
    }

    for (const auto& [key, value] : positionsIt->items())
    {
      if (!value.is_object() || !value.contains("x") || !value.contains("y") ||
          !value["x"].is_number() || !value["y"].is_number())
      {
        error = "position " + key + " must be {x, y}";
        return false;
      }

      positions[std::strtoull(key.c_str(), nullptr, 10)] = {value["x"].get<float>(),
                                                           value["y"].get<float>()};
    }
  }

  std::uint64_t nextId = 3;
  const auto nextIt = root.find("nextId");

  if (nextIt != root.end() && nextIt->is_number_unsigned())
    nextId = nextIt->get<std::uint64_t>();

  for (const NodeDesc& node : description.nodes)
    nextId = std::max(nextId, node.id + 1);

  nextId = std::max(nextId, std::uint64_t{3});

  galah::ProductDescriptor product;
  UiSpec ui;

  if (version >= 2)
  {
    galah::ProductError productError;

    if (!galah::LoadProductSectionsJson(root.dump(), product, productError))
    {
      error = productError.message;
      return false;
    }

    const auto uiIt = root.find("ui");

    if (uiIt != root.end() && !LoadUiJson(uiIt->dump(), ui, error))
      return false;

    // Version 5 and older stored macros and calculations as product sections:
    // upgrade them into logic nodes and control wires.
    if (version < 6)
      MigrateLegacyLogic(root, description, product.parameters, nextId, positions);

    // Version 6 and older product sections have no exposed display scale;
    // ReadParameter keeps the default 1.0 for them.
  }

  mDescription = std::move(description);
  mInputLayout = mDescription.inputs.empty()
                    ? galah::ChannelLayout::Mono
                    : mDescription.inputs.front().layout;
  mPositions = std::move(positions);
  mNextId = nextId;
  mProduct = std::move(product);
  mProduct.graph = mDescription;
  mUi = std::move(ui);
  mSelected = 0;
  ++mRevision;
  return true;
}

bool GraphDocument::ExplodeSubgraph(std::uint64_t id, const galah::GraphDesc& referenced)
{
  const int targetIndex = IndexOf(id);

  if (targetIndex < 0)
    return false;

  const NodeDesc target = mDescription.nodes[static_cast<std::size_t>(targetIndex)];

  if (!galah::IsSubgraphNodeType(target.typeId))
    return false;

  // Validate the referenced boundaries the parent wires will attach to.
  auto childIndex = [&referenced](int index)
  { return index >= 0 && index < static_cast<int>(referenced.nodes.size()); };

  for (const GraphEndpoint& endpoint : referenced.inputs)
  {
    if (!childIndex(endpoint.node))
      return false;
  }

  for (const GraphEndpoint& endpoint : referenced.outputs)
  {
    if (!childIndex(endpoint.node))
      return false;
  }

  const auto mapOld = [targetIndex](int index)
  { return index < targetIndex ? index : index - 1; };

  const Position origin = NodePosition(id);
  std::vector<NodeDesc> newNodes;
  newNodes.reserve(mDescription.nodes.size() - 1 + referenced.nodes.size());

  for (int index = 0; index < static_cast<int>(mDescription.nodes.size()); ++index)
  {
    if (index == targetIndex)
      continue;

    newNodes.push_back(mDescription.nodes[static_cast<std::size_t>(index)]);
  }

  const int childStart = static_cast<int>(newNodes.size());
  std::vector<std::pair<std::uint64_t, Position>> newPositions;

  for (int index = 0; index < static_cast<int>(referenced.nodes.size()); ++index)
  {
    NodeDesc node = referenced.nodes[static_cast<std::size_t>(index)];
    node.id = mNextId++;
    const int column = index % 3;
    const int row = index / 3;
    Position position{origin.x + 280.f + 250.f * static_cast<float>(column),
                      origin.y + 180.f * static_cast<float>(row)};
    newPositions.emplace_back(node.id, position);
    newNodes.push_back(std::move(node));
  }

  std::vector<Wire> newWires;

  for (const Wire& wire : mDescription.wires)
  {
    const bool fromTarget = wire.fromNode == targetIndex;
    const bool toTarget = wire.toNode == targetIndex;

    if (fromTarget && toTarget)
      continue;

    if (toTarget)
    {
      if (wire.toPort < 0 || wire.toPort >= static_cast<int>(referenced.inputs.size()))
        continue;

      const GraphEndpoint& endpoint = referenced.inputs[static_cast<std::size_t>(wire.toPort)];
      newWires.push_back(
        {mapOld(wire.fromNode), wire.fromPort, childStart + endpoint.node, endpoint.port});
      continue;
    }

    if (fromTarget)
    {
      if (wire.fromPort < 0 || wire.fromPort >= static_cast<int>(referenced.outputs.size()))
        continue;

      const GraphEndpoint& endpoint = referenced.outputs[static_cast<std::size_t>(wire.fromPort)];
      newWires.push_back(
        {childStart + endpoint.node, endpoint.port, mapOld(wire.toNode), wire.toPort});
      continue;
    }

    newWires.push_back(
      {mapOld(wire.fromNode), wire.fromPort, mapOld(wire.toNode), wire.toPort});
  }

  for (const Wire& wire : referenced.wires)
  {
    newWires.push_back({childStart + wire.fromNode, wire.fromPort, childStart + wire.toNode,
                        wire.toPort});
  }

  std::vector<GraphEndpoint> newInputs;

  for (const GraphEndpoint& endpoint : mDescription.inputs)
  {
    if (endpoint.node == targetIndex)
    {
      if (endpoint.port < 0 || endpoint.port >= static_cast<int>(referenced.inputs.size()))
        continue;

      const GraphEndpoint& inner = referenced.inputs[static_cast<std::size_t>(endpoint.port)];
      newInputs.push_back({childStart + inner.node, inner.port, endpoint.layout});
      continue;
    }

    newInputs.push_back({mapOld(endpoint.node), endpoint.port, endpoint.layout});
  }

  std::vector<GraphEndpoint> newOutputs;

  for (const GraphEndpoint& endpoint : mDescription.outputs)
  {
    if (endpoint.node == targetIndex)
    {
      if (endpoint.port < 0 || endpoint.port >= static_cast<int>(referenced.outputs.size()))
        continue;

      const GraphEndpoint& inner = referenced.outputs[static_cast<std::size_t>(endpoint.port)];
      newOutputs.push_back({childStart + inner.node, inner.port});
      continue;
    }

    newOutputs.push_back({mapOld(endpoint.node), endpoint.port});
  }

  std::vector<ControlWire> newControlWires;

  for (const ControlWire& wire : mDescription.controlWires)
  {
    if (wire.fromNode == targetIndex || wire.toNode == targetIndex)
      continue;

    ControlWire mapped = wire;
    mapped.fromNode = mapOld(wire.fromNode);
    mapped.toNode = mapOld(wire.toNode);
    newControlWires.push_back(std::move(mapped));
  }

  for (const ControlWire& wire : referenced.controlWires)
  {
    ControlWire mapped = wire;
    mapped.fromNode = childStart + wire.fromNode;
    mapped.toNode = childStart + wire.toNode;
    newControlWires.push_back(std::move(mapped));
  }

  mDescription.nodes = std::move(newNodes);
  mDescription.wires = std::move(newWires);
  mDescription.inputs = std::move(newInputs);
  mDescription.outputs = std::move(newOutputs);
  mDescription.controlWires = std::move(newControlWires);

  mPositions.erase(id);

  for (const auto& [childId, position] : newPositions)
    mPositions[childId] = position;

  if (mSelected == id)
    mSelected = 0;

  ++mRevision;
  return true;
}

bool ParseLabDocumentGraph(const std::string& json, galah::GraphDesc& graph,
                           std::string& error)
{
  GraphDocument document;

  if (!document.LoadGraphDocumentJson(json, error))
    return false;

  graph = document.Description();
  return true;
}
} // namespace galah::iplug
