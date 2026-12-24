#include "galahiplug/GraphDocument.h"

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/GraphJson.h"

namespace galah::iplug
{
namespace
{
// Version 4 adds the custom UI theme overrides, the image element fields and
// the meter's right binding; version 3 adds the UI theme; version 2 adds the
// product sections and the UI spec; version 1 (graph and positions only) is
// still accepted and upgraded on load. A document without a theme gets the
// default one.
constexpr int kDocumentVersion = 4;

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

bool GraphDocument::SetGraphInput(std::uint64_t node, int port){
  const int index = IndexOf(node);

  if (index < 0)
    return false;

  mDescription.inputs = {GraphEndpoint{index, port}};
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
  }

  mDescription = std::move(description);
  mPositions = std::move(positions);
  mNextId = nextId;
  mProduct = std::move(product);
  mProduct.graph = mDescription;
  mUi = std::move(ui);
  mSelected = 0;
  ++mRevision;
  return true;
}
} // namespace galah::iplug
