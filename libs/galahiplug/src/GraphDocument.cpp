#include "galahiplug/GraphDocument.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <set>
#include <string>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/GraphJson.h"

namespace galah::iplug
{
namespace
{
constexpr int kGraphDocumentVersion = 15;
// v9-v14 labs still load: their embedded graph JSON upgrades to current,
// deriving node names from legacy exposure names where applicable, assigning
// sequential exposed-node display orders, and running older graph versions
// through their own migrations.
constexpr int kOldestGraphDocumentVersion = 9;

/** Display order that appends a new exposed node after every existing one. */
int NextDisplayOrder(const GraphDesc& graph)
{
  int next = 0;

  for (const NodeDesc& node : graph.nodes)
  {
    if (galah::IsAnyExposedNodeType(node.typeId))
      next = std::max(next, node.displayOrder + 1);
  }

  return next;
}

/** Lowercase snake-case slug for a generated exposure id. */
std::string SlugifyExposureId(const std::string& text)
{
  std::string slug;
  bool pendingSeparator = false;

  for (const char character : text)
  {
    const unsigned char byte = static_cast<unsigned char>(character);

    if (std::isalnum(byte))
    {
      if (pendingSeparator && !slug.empty())
        slug.push_back('_');

      pendingSeparator = false;
      slug.push_back(static_cast<char>(std::tolower(byte)));
    }
    else
    {
      pendingSeparator = true;
    }
  }

  return slug;
}

std::string UniqueExposureId(const GraphDesc& graph, const std::string& base)
{
  std::set<std::string> used;

  for (const NodeDesc& node : graph.nodes)
  {
    if (galah::IsExposedNodeType(node.typeId))
      used.insert(node.exposure.id);
    else if (galah::IsFileExposedNodeType(node.typeId))
      used.insert(node.fileExposure.id);
    else if (galah::IsActionExposedNodeType(node.typeId))
      used.insert(node.actionExposure.id);
  }

  if (used.insert(base).second)
    return base;

  for (int suffix = 2;; ++suffix)
  {
    std::string candidate = base + "_" + std::to_string(suffix);

    if (used.insert(candidate).second)
      return candidate;
  }
}

double StoredParameterValue(const NodeDesc& node, const std::string& parameterId)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == parameterId)
      return value.value;
  }

  return std::numeric_limits<double>::quiet_NaN();
}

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

/** Drops a node index from a file wire list and shifts the ones after it. */
void RemoveNodeFromFileWires(std::vector<FileWire>& wires, int index)
{
  for (int wire = static_cast<int>(wires.size()) - 1; wire >= 0; --wire)
  {
    FileWire& connection = wires[static_cast<std::size_t>(wire)];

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

/** Drops a node index from an action wire list and shifts the ones after it. */
void RemoveNodeFromActionWires(std::vector<ActionWire>& wires, int index)
{
  for (int wire = static_cast<int>(wires.size()) - 1; wire >= 0; --wire)
  {
    ActionWire& connection = wires[static_cast<std::size_t>(wire)];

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

  if (galah::IsExposedNodeType(node.typeId))
  {
    node.exposure.id = (node.typeId == "exposed_value" ? "value_" : "output_") +
                       std::to_string(id);
    node.name = node.typeId == "exposed_value" ? "Value" : "Output";
  }
  else if (galah::IsFileExposedNodeType(node.typeId))
  {
    node.fileExposure.id = "file_" + std::to_string(id);
    node.name = "File";
  }
  else if (galah::IsActionExposedNodeType(node.typeId))
  {
    node.actionExposure.id = "action_" + std::to_string(id);
    node.name = "Action";
  }

  if (galah::IsAnyExposedNodeType(node.typeId))
    node.displayOrder = NextDisplayOrder(mDescription);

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
  RemoveNodeFromFileWires(mDescription.fileWires, index);
  RemoveNodeFromActionWires(mDescription.actionWires, index);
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

bool GraphDocument::ConnectFile(std::uint64_t from, std::uint64_t to, const std::string& toSlot)
{
  const int fromIndex = IndexOf(from);
  const int toIndex = IndexOf(to);

  if (fromIndex < 0 || toIndex < 0 || toSlot.empty())
    return false;

  // One source per destination slot: replace an existing file wire.
  for (int index = static_cast<int>(mDescription.fileWires.size()) - 1; index >= 0; --index)
  {
    const FileWire& wire = mDescription.fileWires[static_cast<std::size_t>(index)];

    if (wire.toNode == toIndex && wire.toSlot == toSlot)
      mDescription.fileWires.erase(mDescription.fileWires.begin() + index);
  }

  // One destination per exposed file: replace an existing wire from the same
  // source so the product-UI binding stays unambiguous.
  for (int index = static_cast<int>(mDescription.fileWires.size()) - 1; index >= 0; --index)
  {
    if (mDescription.fileWires[static_cast<std::size_t>(index)].fromNode == fromIndex)
      mDescription.fileWires.erase(mDescription.fileWires.begin() + index);
  }

  mDescription.fileWires.push_back(FileWire{fromIndex, toIndex, toSlot});
  ++mRevision;
  return true;
}

bool GraphDocument::RemoveFileWire(int index)
{
  if (index < 0 || index >= static_cast<int>(mDescription.fileWires.size()))
    return false;

  mDescription.fileWires.erase(mDescription.fileWires.begin() + index);
  ++mRevision;
  return true;
}

bool GraphDocument::ConnectAction(std::uint64_t from, std::uint64_t to,
                                  const std::string& toSlot)
{
  const int fromIndex = IndexOf(from);
  const int toIndex = IndexOf(to);

  if (fromIndex < 0 || toIndex < 0 || toSlot.empty())
    return false;

  // One source per destination slot: replace an existing action wire.
  for (int index = static_cast<int>(mDescription.actionWires.size()) - 1; index >= 0; --index)
  {
    const ActionWire& wire = mDescription.actionWires[static_cast<std::size_t>(index)];

    if (wire.toNode == toIndex && wire.toSlot == toSlot)
      mDescription.actionWires.erase(mDescription.actionWires.begin() + index);
  }

  // One destination per exposed action: replace an existing wire from the same
  // source so the product-UI binding stays unambiguous.
  for (int index = static_cast<int>(mDescription.actionWires.size()) - 1; index >= 0; --index)
  {
    if (mDescription.actionWires[static_cast<std::size_t>(index)].fromNode == fromIndex)
      mDescription.actionWires.erase(mDescription.actionWires.begin() + index);
  }

  mDescription.actionWires.push_back(ActionWire{fromIndex, toIndex, toSlot});
  ++mRevision;
  return true;
}

bool GraphDocument::RemoveActionWire(int index)
{
  if (index < 0 || index >= static_cast<int>(mDescription.actionWires.size()))
    return false;

  mDescription.actionWires.erase(mDescription.actionWires.begin() + index);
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

bool GraphDocument::RemoveState(std::uint64_t id, const std::string& key)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];
  const auto it = node.state.find(key);

  if (it == node.state.end())
    return false;

  node.state.erase(it);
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

bool GraphDocument::SetNodeName(std::uint64_t id, const std::string& name)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (node.name == name)
    return false;

  node.name = name;
  // Presentation metadata only: no revision bump, so the DSP graph and the
  // parameter fields are not rebuilt.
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

GraphDocument::NodeClipboard GraphDocument::CopyNodes(
  const std::vector<std::uint64_t>& ids) const
{
  NodeClipboard clipboard;
  const std::set<std::uint64_t> wanted(ids.begin(), ids.end());
  std::map<int, int> clipboardIndex;

  // Walk the graph in node order so pasted nodes keep their relative order.
  for (int index = 0; index < static_cast<int>(mDescription.nodes.size()); ++index)
  {
    const NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

    if (wanted.find(node.id) == wanted.end())
      continue;

    clipboardIndex[index] = static_cast<int>(clipboard.nodes.size());
    clipboard.nodes.push_back(node);
    clipboard.positions.push_back(NodePosition(node.id));
  }

  if (clipboard.nodes.empty())
    return clipboard;

  const auto mapped = [&clipboardIndex](int index) -> int
  {
    const auto it = clipboardIndex.find(index);
    return it != clipboardIndex.end() ? it->second : -1;
  };

  for (const Wire& wire : mDescription.wires)
  {
    const int from = mapped(wire.fromNode);
    const int to = mapped(wire.toNode);

    if (from >= 0 && to >= 0)
      clipboard.wires.push_back(Wire{from, wire.fromPort, to, wire.toPort});
  }

  for (const ControlWire& wire : mDescription.controlWires)
  {
    const int from = mapped(wire.fromNode);
    const int to = mapped(wire.toNode);

    if (from >= 0 && to >= 0)
    {
      ControlWire copy = wire;
      copy.fromNode = from;
      copy.toNode = to;
      clipboard.controlWires.push_back(std::move(copy));
    }
  }

  for (const FileWire& wire : mDescription.fileWires)
  {
    const int from = mapped(wire.fromNode);
    const int to = mapped(wire.toNode);

    if (from >= 0 && to >= 0)
      clipboard.fileWires.push_back(FileWire{from, to, wire.toSlot});
  }

  for (const ActionWire& wire : mDescription.actionWires)
  {
    const int from = mapped(wire.fromNode);
    const int to = mapped(wire.toNode);

    if (from >= 0 && to >= 0)
      clipboard.actionWires.push_back(ActionWire{from, to, wire.toSlot});
  }

  return clipboard;
}

std::vector<std::uint64_t> GraphDocument::PasteNodes(const NodeClipboard& clipboard,
                                                     Position offset)
{
  if (clipboard.nodes.empty())
    return {};

  std::set<std::string> usedParameterIds;
  std::set<std::string> usedFileIds;
  std::set<std::string> usedActionIds;

  for (const NodeDesc& node : mDescription.nodes)
  {
    if (galah::IsExposedNodeType(node.typeId))
      usedParameterIds.insert(node.exposure.id);
    else if (galah::IsFileExposedNodeType(node.typeId))
      usedFileIds.insert(node.fileExposure.id);
    else if (galah::IsActionExposedNodeType(node.typeId))
      usedActionIds.insert(node.actionExposure.id);
  }

  const auto uniqueId = [](std::string base, std::set<std::string>& used,
                           const std::string& fallback)
  {
    if (base.empty())
      base = fallback;

    if (used.insert(base).second)
      return base;

    const std::string root = base;

    for (int suffix = 2;; ++suffix)
    {
      std::string candidate = root + "_" + std::to_string(suffix);

      if (used.insert(candidate).second)
        return candidate;
    }
  };

  const int start = static_cast<int>(mDescription.nodes.size());
  const int appendedDisplayOrder = NextDisplayOrder(mDescription);
  std::vector<int> pastedExposedRank(clipboard.nodes.size(), -1);
  std::vector<int> exposedClipboardIndices;

  for (int index = 0; index < static_cast<int>(clipboard.nodes.size()); ++index)
  {
    if (galah::IsAnyExposedNodeType(clipboard.nodes[static_cast<std::size_t>(index)].typeId))
      exposedClipboardIndices.push_back(index);
  }

  // Pasted exposed nodes append in their original relative display order.
  std::sort(exposedClipboardIndices.begin(), exposedClipboardIndices.end(),
            [&clipboard](int left, int right)
            {
              const int leftOrder = clipboard.nodes[static_cast<std::size_t>(left)].displayOrder;
              const int rightOrder = clipboard.nodes[static_cast<std::size_t>(right)].displayOrder;

              if (leftOrder != rightOrder)
                return leftOrder < rightOrder;

              return left < right;
            });

  for (int rank = 0; rank < static_cast<int>(exposedClipboardIndices.size()); ++rank)
  {
    pastedExposedRank[static_cast<std::size_t>(
      exposedClipboardIndices[static_cast<std::size_t>(rank)])] = rank;
  }

  std::vector<std::uint64_t> pastedIds;
  pastedIds.reserve(clipboard.nodes.size());

  for (int index = 0; index < static_cast<int>(clipboard.nodes.size()); ++index)
  {
    NodeDesc node = clipboard.nodes[static_cast<std::size_t>(index)];
    node.id = mNextId++;

    if (galah::IsExposedNodeType(node.typeId))
    {
      const std::string fallback =
        (node.typeId == "exposed_value" ? "value_" : "output_") + std::to_string(node.id);
      node.exposure.id =
        uniqueId(node.exposure.id, usedParameterIds, fallback);
    }
    else if (galah::IsFileExposedNodeType(node.typeId))
    {
      node.fileExposure.id = uniqueId(node.fileExposure.id, usedFileIds,
                                      "file_" + std::to_string(node.id));
    }
    else if (galah::IsActionExposedNodeType(node.typeId))
    {
      node.actionExposure.id = uniqueId(node.actionExposure.id, usedActionIds,
                                        "action_" + std::to_string(node.id));
    }

    if (galah::IsAnyExposedNodeType(node.typeId))
    {
      node.displayOrder =
        appendedDisplayOrder +
        std::max(pastedExposedRank[static_cast<std::size_t>(index)], 0);
    }

    Position position;

    if (index < static_cast<int>(clipboard.positions.size()))
      position = clipboard.positions[static_cast<std::size_t>(index)];

    const std::uint64_t id = node.id;
    mDescription.nodes.push_back(std::move(node));
    mPositions[id] = {position.x + offset.x, position.y + offset.y};
    pastedIds.push_back(id);
  }

  const auto validIndex = [&clipboard](int index)
  {
    return index >= 0 && index < static_cast<int>(clipboard.nodes.size());
  };

  for (const Wire& wire : clipboard.wires)
  {
    if (validIndex(wire.fromNode) && validIndex(wire.toNode))
    {
      mDescription.wires.push_back(
        Wire{start + wire.fromNode, wire.fromPort, start + wire.toNode, wire.toPort});
    }
  }

  for (const ControlWire& wire : clipboard.controlWires)
  {
    if (validIndex(wire.fromNode) && validIndex(wire.toNode))
    {
      ControlWire mapped = wire;
      mapped.fromNode = start + wire.fromNode;
      mapped.toNode = start + wire.toNode;
      mDescription.controlWires.push_back(std::move(mapped));
    }
  }

  for (const FileWire& wire : clipboard.fileWires)
  {
    if (validIndex(wire.fromNode) && validIndex(wire.toNode))
    {
      mDescription.fileWires.push_back(
        FileWire{start + wire.fromNode, start + wire.toNode, wire.toSlot});
    }
  }

  for (const ActionWire& wire : clipboard.actionWires)
  {
    if (validIndex(wire.fromNode) && validIndex(wire.toNode))
    {
      mDescription.actionWires.push_back(
        ActionWire{start + wire.fromNode, start + wire.toNode, wire.toSlot});
    }
  }

  ++mRevision;
  return pastedIds;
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

bool GraphDocument::SetNodeFileExposure(std::uint64_t id,
                                        const galah::FileExposureConfig& exposure)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (!galah::IsFileExposedNodeType(node.typeId))
    return false;

  node.fileExposure = exposure;
  ++mRevision;
  return true;
}

bool GraphDocument::SetNodeActionExposure(std::uint64_t id,
                                          const galah::ActionExposureConfig& exposure)
{
  const int index = IndexOf(id);

  if (index < 0)
    return false;

  NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(index)];

  if (!galah::IsActionExposedNodeType(node.typeId))
    return false;

  node.actionExposure = exposure;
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

std::vector<galah::ExposedFile> GraphDocument::ExposedFiles() const
{
  return galah::DeriveExposedFiles(mDescription);
}

std::vector<galah::ExposedAction> GraphDocument::ExposedActions() const
{
  return galah::DeriveExposedActions(mDescription);
}

std::vector<std::uint64_t> GraphDocument::ExposedNodeIds() const
{
  std::vector<std::uint64_t> ids;

  for (const std::size_t index : galah::SortedExposedNodeIndices(mDescription))
    ids.push_back(mDescription.nodes[index].id);

  return ids;
}

bool GraphDocument::MoveExposedNode(std::uint64_t id, int delta)
{
  if (delta == 0)
    return false;

  std::vector<std::size_t> order = galah::SortedExposedNodeIndices(mDescription);
  auto it = std::find_if(order.begin(), order.end(),
                         [this, id](std::size_t index)
                         { return mDescription.nodes[index].id == id; });

  if (it == order.end())
    return false;

  const int position = static_cast<int>(std::distance(order.begin(), it));
  const int target = position + delta;

  if (target < 0 || target >= static_cast<int>(order.size()))
    return false;

  std::swap(order[static_cast<std::size_t>(position)],
            order[static_cast<std::size_t>(target)]);

  for (int index = 0; index < static_cast<int>(order.size()); ++index)
    mDescription.nodes[order[static_cast<std::size_t>(index)]].displayOrder = index;

  return true;
}

std::uint64_t GraphDocument::AddExposedNodeForParameter(
  std::uint64_t targetId, const galah::ParameterDesc& parameter, Position position)
{
  const int targetIndex = IndexOf(targetId);

  if (targetIndex < 0 || parameter.id.empty())
    return 0;

  const NodeDesc& target = mDescription.nodes[static_cast<std::size_t>(targetIndex)];
  const double currentValue = StoredParameterValue(target, parameter.id);
  const galah::DerivedExposure derived =
    galah::DeriveExposureFromParameter(parameter, currentValue);
  std::string base = SlugifyExposureId(parameter.name);

  if (base.empty())
    base = SlugifyExposureId(parameter.id);

  if (base.empty())
    base = "param";

  const std::string exposureId = UniqueExposureId(mDescription, base);
  const std::uint64_t nodeId =
    AddNode(derived.output ? "exposed_output" : "exposed_value", position);
  const std::string name = parameter.name.empty() ? parameter.id : parameter.name;
  SetNodeName(nodeId, name);
  galah::ExposureConfig config = derived.config;
  config.id = exposureId;
  SetNodeExposure(nodeId, config);
  SetParameter(nodeId, "value", derived.value);

  if (derived.output)
    ConnectControl(targetId, parameter.id, nodeId, "value");
  else
    ConnectControl(nodeId, "value", targetId, parameter.id);

  return nodeId;
}

bool GraphDocument::SyncExposedNodeFromParameter(
  std::uint64_t exposedId, std::uint64_t targetId, const galah::ParameterDesc& parameter)
{
  const int exposedIndex = IndexOf(exposedId);
  const int targetIndex = IndexOf(targetId);

  if (exposedIndex < 0 || targetIndex < 0 || parameter.id.empty())
    return false;

  const NodeDesc& node = mDescription.nodes[static_cast<std::size_t>(exposedIndex)];

  if (!galah::IsExposedNodeType(node.typeId))
    return false;

  const bool outputNode = node.typeId == "exposed_output";
  const bool outputParameter =
    galah::HasFlag(parameter.flags, galah::ParameterFlags::Output);

  if (outputNode != outputParameter)
    return false;

  bool wired = false;

  for (const ControlWire& wire : mDescription.controlWires)
  {
    if (outputNode)
    {
      if (wire.fromNode == targetIndex && wire.fromParameter == parameter.id &&
          wire.toNode == exposedIndex && wire.toParameter == "value")
      {
        wired = true;
        break;
      }
    }
    else if (wire.fromNode == exposedIndex && wire.fromParameter == "value" &&
             wire.toNode == targetIndex && wire.toParameter == parameter.id)
    {
      wired = true;
      break;
    }
  }

  if (!wired)
    return false;

  const double currentValue = StoredParameterValue(node, "value");
  const galah::DerivedExposure derived =
    galah::DeriveExposureFromParameter(parameter, currentValue);
  galah::ExposureConfig config = derived.config;
  config.id = node.exposure.id;
  config.group = node.exposure.group;
  config.skew = node.exposure.skew;
  SetParameter(exposedId, "value", derived.value);
  SetNodeExposure(exposedId, config);
  return true;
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

std::string GraphDocument::SaveGraphDocumentJson() const
{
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

  if (version < kOldestGraphDocumentVersion || version > kGraphDocumentVersion)
  {
    error = "unsupported document version " + std::to_string(version) +
            " (GalahLab graph documents are v" +
            std::to_string(kGraphDocumentVersion) + "; older formats are rejected)";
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
  mPositions = std::move(positions);
  mNextId = nextId;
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
  const int exposedOrderBase = NextDisplayOrder(mDescription);
  std::vector<int> referencedExposedRank(referenced.nodes.size(), -1);
  int referencedExposedCount = 0;

  for (const std::size_t index : galah::SortedExposedNodeIndices(referenced))
    referencedExposedRank[index] = referencedExposedCount++;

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

    if (galah::IsAnyExposedNodeType(node.typeId))
    {
      const int rank = referencedExposedRank[static_cast<std::size_t>(index)];
      node.displayOrder = exposedOrderBase + std::max(rank, 0);
    }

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

  std::vector<FileWire> newFileWires;

  for (const FileWire& wire : mDescription.fileWires)
  {
    if (wire.fromNode == targetIndex || wire.toNode == targetIndex)
      continue;

    FileWire mapped = wire;
    mapped.fromNode = mapOld(wire.fromNode);
    mapped.toNode = mapOld(wire.toNode);
    newFileWires.push_back(std::move(mapped));
  }

  for (const FileWire& wire : referenced.fileWires)
  {
    FileWire mapped = wire;
    mapped.fromNode = childStart + wire.fromNode;
    mapped.toNode = childStart + wire.toNode;
    newFileWires.push_back(std::move(mapped));
  }

  std::vector<ActionWire> newActionWires;

  for (const ActionWire& wire : mDescription.actionWires)
  {
    if (wire.fromNode == targetIndex || wire.toNode == targetIndex)
      continue;

    ActionWire mapped = wire;
    mapped.fromNode = mapOld(wire.fromNode);
    mapped.toNode = mapOld(wire.toNode);
    newActionWires.push_back(std::move(mapped));
  }

  for (const ActionWire& wire : referenced.actionWires)
  {
    ActionWire mapped = wire;
    mapped.fromNode = childStart + wire.fromNode;
    mapped.toNode = childStart + wire.toNode;
    newActionWires.push_back(std::move(mapped));
  }

  mDescription.nodes = std::move(newNodes);
  mDescription.wires = std::move(newWires);
  mDescription.inputs = std::move(newInputs);
  mDescription.outputs = std::move(newOutputs);
  mDescription.controlWires = std::move(newControlWires);
  mDescription.fileWires = std::move(newFileWires);
  mDescription.actionWires = std::move(newActionWires);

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
