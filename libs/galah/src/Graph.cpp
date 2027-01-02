#include "galah/Graph.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>

namespace galah
{
namespace
{
bool IsValidNode(const GraphDesc& graph, NodeId node)
{
  return node >= 0 && node < static_cast<NodeId>(graph.nodes.size());
}

GraphError MakeError(GraphErrorCode code, NodeId node, int port, int wire, std::string message)
{
  GraphError error;
  error.code = code;
  error.node = node;
  error.port = port;
  error.wire = wire;
  error.message = std::move(message);
  return error;
}
} // namespace

DerivedExposure DeriveExposureFromParameter(const ParameterDesc& parameter,
                                            double currentValue)
{
  DerivedExposure result;
  result.output = HasFlag(parameter.flags, ParameterFlags::Output);
  const bool boolean = HasFlag(parameter.flags, ParameterFlags::Boolean);
  double value = std::isfinite(currentValue) ? currentValue
                                             : (std::isfinite(parameter.defaultValue)
                                                  ? parameter.defaultValue
                                                  : 0.0);
  double minimum = parameter.minValue;
  double maximum = parameter.maxValue;

  if (boolean)
  {
    // Toggle exposure always uses the 0/1 host domain.
    if (!std::isfinite(minimum))
      minimum = 0.0;

    if (!std::isfinite(maximum))
      maximum = 1.0;

    value = value >= 0.5 ? 1.0 : 0.0;
  }
  else if (!std::isfinite(minimum) && !std::isfinite(maximum))
  {
    minimum = value - 1.0;
    maximum = value + 1.0;
  }
  else if (!std::isfinite(minimum))
  {
    minimum = std::min(value, maximum) - 1.0;
  }
  else if (!std::isfinite(maximum))
  {
    maximum = std::max(value, minimum) + 1.0;
  }

  if (!std::isfinite(minimum) || !std::isfinite(maximum) || minimum > maximum)
  {
    minimum = 0.0;
    maximum = 1.0;
  }

  result.value = std::clamp(value, minimum, maximum);
  result.config.id = parameter.id;
  result.config.minValue = minimum;
  result.config.maxValue = maximum;
  result.config.skew = 1.0;
  result.config.unit = parameter.unit;
  result.config.displayScale =
    std::isfinite(parameter.displayScale) && parameter.displayScale > 0.0
      ? parameter.displayScale
      : 1.0;
  result.config.flags =
    parameter.flags &
    (ParameterFlags::Stepped | ParameterFlags::Boolean | ParameterFlags::Hidden);
  result.config.valueLabels = parameter.valueLabels;

  if (boolean)
  {
    result.config.flags = result.config.flags | ParameterFlags::Stepped |
                          ParameterFlags::Boolean;

    if (result.config.valueLabels.size() < 2)
      result.config.valueLabels = {"Off", "On"};
  }

  return result;
}

std::vector<GraphError> ValidateGraph(const GraphDesc& graph, CyclePolicy cycles)
{
  std::vector<GraphError> errors;

  // Stable ids are optional (0 = unassigned) but must be unique when present.
  for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
  {
    const NodeDesc& node = graph.nodes[static_cast<std::size_t>(index)];

    if (node.id == 0)
      continue;

    for (int previous = 0; previous < index; ++previous)
    {
      if (graph.nodes[static_cast<std::size_t>(previous)].id == node.id)
      {
        errors.push_back(MakeError(GraphErrorCode::DuplicateNodeId, index, -1, -1,
                                   "node " + std::to_string(index) + ": id " +
                                     std::to_string(node.id) + " is already used by node " +
                                     std::to_string(previous)));
        break;
      }
    }
  }

  // Wire endpoints and ports.
  for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
  {
    const Wire& wire = graph.wires[static_cast<std::size_t>(index)];

    if (!IsValidNode(graph, wire.fromNode))
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.fromNode, wire.fromPort, index,
                                 "wire " + std::to_string(index) + ": source node " +
                                   std::to_string(wire.fromNode) + " does not exist"));

    if (!IsValidNode(graph, wire.toNode))
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.toNode, wire.toPort, index,
                                 "wire " + std::to_string(index) + ": target node " +
                                   std::to_string(wire.toNode) + " does not exist"));

    if (wire.fromPort < 0)
      errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.fromNode, wire.fromPort, index,
                                 "wire " + std::to_string(index) + ": source port is negative"));

    if (wire.toPort < 0)
      errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.toNode, wire.toPort, index,
                                 "wire " + std::to_string(index) + ": target port is negative"));
  }

  // One wire per input port: mixing is an explicit node.
  for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
  {
    const Wire& wire = graph.wires[static_cast<std::size_t>(index)];

    for (int previous = 0; previous < index; ++previous)
    {
      const Wire& other = graph.wires[static_cast<std::size_t>(previous)];

      if (wire.toNode == other.toNode && wire.toPort == other.toPort)
      {
        errors.push_back(MakeError(GraphErrorCode::DuplicateInput, wire.toNode, wire.toPort, index,
                                   "wire " + std::to_string(index) + ": input port " +
                                     std::to_string(wire.toPort) + " of node " +
                                     std::to_string(wire.toNode) + " is already connected by wire " +
                                     std::to_string(previous)));
        break;
      }
    }
  }

  // External inputs: endpoints must exist and be the only source of their port.
  for (int index = 0; index < static_cast<int>(graph.inputs.size()); ++index)
  {
    const GraphEndpoint& endpoint = graph.inputs[static_cast<std::size_t>(index)];

    if (!IsValidNode(graph, endpoint.node))
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, endpoint.node, endpoint.port, -1,
                                 "graph input " + std::to_string(index) + ": node " +
                                   std::to_string(endpoint.node) + " does not exist"));

    if (endpoint.port < 0)
      errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                 "graph input " + std::to_string(index) + ": port is negative"));

    for (int previous = 0; previous < index; ++previous)
    {
      const GraphEndpoint& other = graph.inputs[static_cast<std::size_t>(previous)];

      if (endpoint.node == other.node && endpoint.port == other.port)
      {
        errors.push_back(MakeError(GraphErrorCode::DuplicateInput, endpoint.node, endpoint.port, -1,
                                   "graph input " + std::to_string(index) + ": input port " +
                                     std::to_string(endpoint.port) + " of node " +
                                     std::to_string(endpoint.node) + " is already fed by graph input " +
                                     std::to_string(previous)));
        break;
      }
    }

    for (int wire = 0; wire < static_cast<int>(graph.wires.size()); ++wire)
    {
      const Wire& connection = graph.wires[static_cast<std::size_t>(wire)];

      if (connection.toNode == endpoint.node && connection.toPort == endpoint.port)
      {
        errors.push_back(MakeError(GraphErrorCode::DuplicateInput, endpoint.node, endpoint.port, wire,
                                   "graph input " + std::to_string(index) + ": input port " +
                                     std::to_string(endpoint.port) + " of node " +
                                     std::to_string(endpoint.node) + " is already connected by wire " +
                                     std::to_string(wire)));
        break;
      }
    }
  }

  // External outputs may fan out, but must reference real ports.
  for (int index = 0; index < static_cast<int>(graph.outputs.size()); ++index)
  {
    const GraphEndpoint& endpoint = graph.outputs[static_cast<std::size_t>(index)];

    if (!IsValidNode(graph, endpoint.node))
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, endpoint.node, endpoint.port, -1,
                                 "graph output " + std::to_string(index) + ": node " +
                                   std::to_string(endpoint.node) + " does not exist"));

    if (endpoint.port < 0)
      errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                 "graph output " + std::to_string(index) + ": port is negative"));
  }

  // File-selection wires: an exposed_file node points at an existing target
  // slot, with one source per exposed file and one source per destination.
  for (int index = 0; index < static_cast<int>(graph.fileWires.size()); ++index)
  {
    const FileWire& wire = graph.fileWires[static_cast<std::size_t>(index)];

    if (!IsValidNode(graph, wire.fromNode))
    {
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.fromNode, -1, index,
                                 "file wire " + std::to_string(index) + ": source node " +
                                   std::to_string(wire.fromNode) + " does not exist"));
    }
    else if (!IsFileExposedNodeType(
               graph.nodes[static_cast<std::size_t>(wire.fromNode)].typeId))
    {
      errors.push_back(MakeError(GraphErrorCode::InvalidFile, wire.fromNode, -1, index,
                                 "file wire " + std::to_string(index) + ": source node " +
                                   std::to_string(wire.fromNode) + " is not an exposed file"));
    }

    if (!IsValidNode(graph, wire.toNode))
    {
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.toNode, -1, index,
                                 "file wire " + std::to_string(index) + ": target node " +
                                   std::to_string(wire.toNode) + " does not exist"));
    }

    if (wire.toSlot.empty())
    {
      errors.push_back(MakeError(GraphErrorCode::InvalidFile, wire.toNode, -1, index,
                                 "file wire " + std::to_string(index) + ": target slot is empty"));
    }

    for (int previous = 0; previous < index; ++previous)
    {
      const FileWire& other = graph.fileWires[static_cast<std::size_t>(previous)];

      if (wire.fromNode == other.fromNode)
      {
        errors.push_back(MakeError(
          GraphErrorCode::InvalidFile, wire.fromNode, -1, index,
          "file wire " + std::to_string(index) + ": exposed file node " +
            std::to_string(wire.fromNode) + " is already wired by file wire " +
            std::to_string(previous)));
        break;
      }

      if (wire.toNode == other.toNode && wire.toSlot == other.toSlot)
      {
        errors.push_back(MakeError(
          GraphErrorCode::InvalidFile, wire.toNode, -1, index,
          "file wire " + std::to_string(index) + ": slot \"" + wire.toSlot + "\" of node " +
            std::to_string(wire.toNode) + " is already connected by file wire " +
            std::to_string(previous)));
        break;
      }
    }
  }

  // Action wires: an exposed_action node points at an existing target slot,
  // with one source per exposed action and one source per destination.
  for (int index = 0; index < static_cast<int>(graph.actionWires.size()); ++index)
  {
    const ActionWire& wire = graph.actionWires[static_cast<std::size_t>(index)];

    if (!IsValidNode(graph, wire.fromNode))
    {
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.fromNode, -1, index,
                                 "action wire " + std::to_string(index) + ": source node " +
                                   std::to_string(wire.fromNode) + " does not exist"));
    }
    else if (!IsActionExposedNodeType(
               graph.nodes[static_cast<std::size_t>(wire.fromNode)].typeId))
    {
      errors.push_back(MakeError(GraphErrorCode::InvalidAction, wire.fromNode, -1, index,
                                 "action wire " + std::to_string(index) + ": source node " +
                                   std::to_string(wire.fromNode) +
                                   " is not an exposed action"));
    }

    if (!IsValidNode(graph, wire.toNode))
    {
      errors.push_back(MakeError(GraphErrorCode::UnknownNode, wire.toNode, -1, index,
                                 "action wire " + std::to_string(index) + ": target node " +
                                   std::to_string(wire.toNode) + " does not exist"));
    }

    if (wire.toSlot.empty())
    {
      errors.push_back(MakeError(GraphErrorCode::InvalidAction, wire.toNode, -1, index,
                                 "action wire " + std::to_string(index) +
                                   ": target slot is empty"));
    }

    for (int previous = 0; previous < index; ++previous)
    {
      const ActionWire& other = graph.actionWires[static_cast<std::size_t>(previous)];

      if (wire.fromNode == other.fromNode)
      {
        errors.push_back(MakeError(
          GraphErrorCode::InvalidAction, wire.fromNode, -1, index,
          "action wire " + std::to_string(index) + ": exposed action node " +
            std::to_string(wire.fromNode) + " is already wired by action wire " +
            std::to_string(previous)));
        break;
      }

      if (wire.toNode == other.toNode && wire.toSlot == other.toSlot)
      {
        errors.push_back(MakeError(
          GraphErrorCode::InvalidAction, wire.toNode, -1, index,
          "action wire " + std::to_string(index) + ": slot \"" + wire.toSlot + "\" of node " +
            std::to_string(wire.toNode) + " is already connected by action wire " +
            std::to_string(previous)));
        break;
      }
    }
  }

  // Compile allows cycles: whether one is valid depends on the processor
  // types (a non-zero FeedbackBreakSamples in the loop), which this structural
  // check cannot know. The cycle check below is therefore the last one.
  if (cycles == CyclePolicy::Allow)
    return errors;

  // Cycles via Kahn's algorithm on the valid edges.
  const std::size_t nodeCount = graph.nodes.size();
  std::vector<int> inDegree(nodeCount, 0);
  std::vector<std::vector<NodeId>> targets(nodeCount);

  for (const Wire& wire : graph.wires)
  {
    if (!IsValidNode(graph, wire.fromNode) || !IsValidNode(graph, wire.toNode))
      continue;

    targets[static_cast<std::size_t>(wire.fromNode)].push_back(wire.toNode);
    ++inDegree[static_cast<std::size_t>(wire.toNode)];
  }

  std::vector<NodeId> ready;

  for (NodeId node = 0; node < static_cast<NodeId>(nodeCount); ++node)
  {
    if (inDegree[static_cast<std::size_t>(node)] == 0)
      ready.push_back(node);
  }

  std::size_t processed = 0;

  while (!ready.empty())
  {
    const NodeId node = ready.back();
    ready.pop_back();
    ++processed;

    for (const NodeId target : targets[static_cast<std::size_t>(node)])
    {
      if (--inDegree[static_cast<std::size_t>(target)] == 0)
        ready.push_back(target);
    }
  }

  if (processed != nodeCount)
  {
    NodeId offender = kInvalidNode;

    for (NodeId node = 0; node < static_cast<NodeId>(nodeCount); ++node)
    {
      if (inDegree[static_cast<std::size_t>(node)] > 0)
      {
        offender = node;
        break;
      }
    }

    errors.push_back(MakeError(GraphErrorCode::Cycle, offender, -1, -1,
                               "graph contains a cycle through node " + std::to_string(offender)));
  }

  return errors;
}
} // namespace galah
