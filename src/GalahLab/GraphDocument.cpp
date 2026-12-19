#include "GraphDocument.h"

#include <utility>

namespace galah::lab
{
namespace
{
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

bool GraphDocument::SetGraphInput(std::uint64_t node, int port)
{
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
} // namespace galah::lab
