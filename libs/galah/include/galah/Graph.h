#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "galah/Parameter.h"
#include "galah/Port.h"

namespace galah
{
/** Index of a node in GraphDesc::nodes; wires and endpoints reference it. */
using NodeId = int;

inline constexpr NodeId kInvalidNode = -1;

/** One named parameter value of a node. */
struct ParameterValue
{
  /** ParameterDesc::id of the processor type. */
  std::string id;
  double value = 0.0;
};

/** True for the two explicit numeric exposure node types. */
inline bool IsExposedNodeType(const std::string& typeId)
{
  return typeId == "exposed_value" || typeId == "exposed_output";
}

/** True for the explicit file exposure node type. */
inline bool IsFileExposedNodeType(const std::string& typeId)
{
  return typeId == "exposed_file";
}

/** True for the explicit action exposure node type. */
inline bool IsActionExposedNodeType(const std::string& typeId)
{
  return typeId == "exposed_action";
}

/** True for any exposed node type (parameter/output, file or action). */
inline bool IsAnyExposedNodeType(const std::string& typeId)
{
  return IsExposedNodeType(typeId) || IsFileExposedNodeType(typeId) ||
         IsActionExposedNodeType(typeId);
}

/** True for a reusable subgraph/component reference node. */
inline bool IsSubgraphNodeType(const std::string& typeId)
{
  return typeId == "subgraph";
}

/**
 * Typed exposure metadata carried inline by an exposed graph node. The node's
 * `value` parameter is the default/live value (or the display sink for an
 * `exposed_output`); `flags` carries the UI display flags and the Output bit
 * is implied by `exposed_output`. The display name is the node's
 * NodeDesc::name (see ExposedNodeDisplayName).
 */
struct ExposureConfig
{
  /** Stable product/UI id ("drive"); must be unique in the graph. */
  std::string id;
  /** Grouping label for the UI and host ("Amp"); may be empty. */
  std::string group;
  double minValue = 0.0;
  double maxValue = 1.0;
  /** Display skew (1 = linear); must be positive. */
  double skew = 1.0;
  /** Display unit ("dB", "Hz"); may be empty. */
  std::string unit;
  /** Multiplier applied when the value is displayed; the stored and host
   *  values stay unscaled. */
  double displayScale = 1.0;
  /** UI display flags (Stepped, Boolean, Hidden). */
  ParameterFlags flags = ParameterFlags::None;
  /** Optional display names for stepped values. */
  std::vector<std::string> valueLabels;
};

/**
 * Inline configuration for an `exposed_file` node: the product-UI id, grouping
 * and file extension filter. The display name is the node's NodeDesc::name
 * (see ExposedFileDisplayName). The selected file itself lives in the target
 * loader node's state (the file wire selects the destination).
 */
struct FileExposureConfig
{
  /** Stable product/UI id ("model"); must be unique in the graph. */
  std::string id;
  /** Grouping label for the UI; may be empty. */
  std::string group;
  /** File extension filter ("nam", "wav"); empty accepts any file. */
  std::string extension;
};

/**
 * Inline configuration for an `exposed_action` node: the product-UI action id.
 * The display name is the node's NodeDesc::name (see ExposedActionDisplayName).
 * An action wire connects it to a node action slot (for example a
 * `level_normalize` node's "calibrate" slot).
 */
struct ActionExposureConfig
{
  /** Stable product/UI action id ("normalize_nam"); unique in the graph. */
  std::string id;
};

/** Exposure values derived from one processor parameter descriptor. */
struct DerivedExposure
{
  /** True when the parameter is an output-only parameter and should be
   *  exposed with an `exposed_output` node. */
  bool output = false;
  /** Initial/default exposed value, clamped into the derived range. */
  double value = 0.0;
  ExposureConfig config;
};

/**
 * Derives an exposure configuration from a parameter descriptor and its
 * current value: the finite domain, unit, display scale, labels and
 * stepped/Boolean/hidden flags; skew stays 1 and group stays empty. Unbounded
 * sides get a unit-wide fallback around the value so the result is always
 * valid; Boolean ranges stay 0..1 with Off/On labels.
 */
DerivedExposure DeriveExposureFromParameter(const ParameterDesc& parameter,
                                            double currentValue);

/** One processor instance in a graph description. */
struct NodeDesc
{
  /**
   * Stable identity for editor bindings and saved state, assigned by the
   * editor with a small per-graph counter; it survives insert, remove and
   * reorder. Zero means unassigned. Wires keep referencing NodeId (position),
   * and the editor remaps them when it edits the graph.
   */
  std::uint64_t id = 0;
  /** Registered processor type ("gain", "nam", ...). */
  std::string typeId;
  /**
   * Optional display label for editors, node pickers and exposed parameters/
   * files; may be empty and is not required to be unique. Purely presentation
   * metadata: it never affects compilation, ports, parameters or DSP
   * behaviour. Persisted since graph state/JSON v10; v11 removed the duplicate
   * exposure/file name fields and migrated a non-empty legacy name here when
   * empty. Older documents upgrade with empty names when no legacy exposure
   * name exists.
   */
  std::string name;
  /** Values by parameter id; a missing id takes the declared default. */
  std::vector<ParameterValue> parameters;
  /**
   * Opaque per-node state that the processor interprets (file paths, names).
   * Galah only stores and versions it; it never reads the keys.
   */
  std::map<std::string, std::string> state;
  /** Inline exposure configuration for `exposed_value`/`exposed_output`
   *  nodes; empty/default for ordinary nodes. */
  ExposureConfig exposure;
  /** Inline configuration for `exposed_file` nodes; empty/default for
   *  ordinary nodes. */
  FileExposureConfig fileExposure;
  /** Inline configuration for `exposed_action` nodes; empty/default for
   *  ordinary nodes. */
  ActionExposureConfig actionExposure;
  /** Relative path to another `.galahlab.json` for a `subgraph` node. The
   *  path is relative to the containing lab file. */
  std::string subgraphPath;
  /**
   * Disabled nodes stay in the document with their parameters and wiring, but
   * compile to silence: the processor is never run, so a switched-off branch
   * costs nothing on the audio thread. The graph keeps node indices, so paths
   * and saved state stay valid.
   */
  bool enabled = true;
  /**
   * Presentation order among exposed nodes (parameter, file and action
   * exposure nodes); non-negative. Exposed lists and host parameter order sort
   * by (displayOrder, node index), so ties and legacy zero values fall back to
   * node order. Purely presentational metadata: it never affects compilation,
   * paths, ports or DSP behaviour. Persisted since graph state/JSON v13;
   * older documents migrate with sequential orders over exposed nodes in node
   * order.
   */
  int displayOrder = 0;
};

/** Product/UI display name for an exposed value/output node: its node display
 *  name when set, otherwise the type's plain default. */
inline std::string ExposedNodeDisplayName(const NodeDesc& node)
{
  if (!node.name.empty())
    return node.name;

  return node.typeId == "exposed_output" ? "Output" : "Value";
}

/** Product/UI display name for an exposed_file node: its node display name
 *  when set, otherwise "File". */
inline std::string ExposedFileDisplayName(const NodeDesc& node)
{
  return node.name.empty() ? "File" : node.name;
}

/** Product/UI display name for an exposed_action node: its node display name
 *  when set, otherwise "Action". */
inline std::string ExposedActionDisplayName(const NodeDesc& node)
{
  return node.name.empty() ? "Action" : node.name;
}

/** A connection from one output port to one input port. */
struct Wire
{
  NodeId fromNode = kInvalidNode;
  int fromPort = 0;
  NodeId toNode = kInvalidNode;
  int toPort = 0;
};

/**
 * One port of a node used as the graph's external boundary: an entry in
 * GraphDesc::inputs feeds a node input port from outside, an entry in
 * GraphDesc::outputs reads a node output port from outside. The external port
 * takes the layout of the referenced node port.
 */
struct GraphEndpoint
{
  NodeId node = kInvalidNode;
  int port = 0;
  /** Compile-time layout of an external input, supplied by the host (or the
   *  GalahLab test toggle) and never persisted in graph state/JSON. Ignored
   *  for outputs: an output takes the layout of the node port it references. */
  ChannelLayout layout = ChannelLayout::Mono;
};

/** One control-rate connection in the graph: the value of a parameter (or an
 *  output written by a logic node) drives another parameter or logic input.
 *  Values are passed as-is, clamped to the destination parameter's domain;
 *  mapping to another range is an explicit `scale_offset` or `math` node. */
struct ControlWire
{
  /** Node owning the source parameter. */
  NodeId fromNode = kInvalidNode;
  /** Source parameter id on fromNode. */
  std::string fromParameter;
  /** Node owning the destination parameter. */
  NodeId toNode = kInvalidNode;
  /** Destination parameter id on toNode. */
  std::string toParameter;
};

/**
 * One file-selection connection: an `exposed_file` node supplies the selected
 * path for a loader node's file slot. Each exposed file drives at most one
 * destination slot and each slot takes at most one source.
 */
struct FileWire
{
  /** Node owning the exposed file configuration. */
  NodeId fromNode = kInvalidNode;
  /** Node owning the file slot. */
  NodeId toNode = kInvalidNode;
  /** Slot name on the target node ("file"). */
  std::string toSlot;
};

/**
 * One action connection: an `exposed_action` node supplies a product-UI
 * trigger for a target node's action slot. Each exposed action drives at most
 * one destination slot and each slot takes at most one source.
 */
struct ActionWire
{
  /** Node owning the exposed action configuration. */
  NodeId fromNode = kInvalidNode;
  /** Node owning the action slot. */
  NodeId toNode = kInvalidNode;
  /** Slot name on the target node ("calibrate"). */
  std::string toSlot;
};

/**
 * Editable graph model, owned by the UI thread. An input port takes at most
 * one wire; combining signals is an explicit mixer node, never implicit
 * summing. Unconnected inputs read as silence. An external input is the
 * second explicit source for a node input port; outputs may fan out.
 */
struct GraphDesc
{
  std::vector<NodeDesc> nodes;
  std::vector<Wire> wires;
  /** External inputs in port order; each feeds one node input port. The
   *  caller sets `layout` before Compile to the host-supplied input layout
   *  that flexible nodes inherit; it is not serialized. */
  std::vector<GraphEndpoint> inputs;
  /** External outputs in port order; each reads one node output port. */
  std::vector<GraphEndpoint> outputs;
  /** Control-rate connections between logic nodes and parameters. */
  std::vector<ControlWire> controlWires;
  /** File-selection connections from exposed_file nodes to loader slots. */
  std::vector<FileWire> fileWires;
  /** Action connections from exposed_action nodes to action slots. */
  std::vector<ActionWire> actionWires;
};

/** Indices of exposed nodes (parameter, file, action) in display order,
 *  sorted by (NodeDesc::displayOrder, node index). */
inline std::vector<std::size_t> SortedExposedNodeIndices(const GraphDesc& graph)
{
  std::vector<std::size_t> indices;

  for (std::size_t index = 0; index < graph.nodes.size(); ++index)
  {
    if (IsAnyExposedNodeType(graph.nodes[index].typeId))
      indices.push_back(index);
  }

  std::sort(indices.begin(), indices.end(),
            [&graph](std::size_t left, std::size_t right)
            {
              const int leftOrder = graph.nodes[left].displayOrder;
              const int rightOrder = graph.nodes[right].displayOrder;

              if (leftOrder != rightOrder)
                return leftOrder < rightOrder;

              return left < right;
            });
  return indices;
}

/** Why a graph description is invalid. */
enum class GraphErrorCode
{
  UnknownNode,
  DuplicateNodeId,
  InvalidPort,
  DuplicateInput,
  Cycle,
  UnknownType,
  LayoutMismatch,
  InvalidParameter,
  InvalidControl,
  InvalidFile,
  InvalidAction,
};

/** One diagnostic with enough context to point at the offending element. */
struct GraphError
{
  GraphErrorCode code = GraphErrorCode::UnknownNode;
  NodeId node = kInvalidNode;
  int port = -1;
  /** Index into GraphDesc::wires, or -1 when the error is about a node. */
  int wire = -1;
  std::string message;
};

/** Whether ValidateGraph rejects feedback cycles.
 *
 * Whether a cycle is valid depends on the processor types: a cycle is allowed
 * only when a processor in it reports a non-zero FeedbackBreakSamples(). So
 * Compile passes Allow and performs the type-aware check itself.
 */
enum class CyclePolicy
{
  Reject,
  Allow,
};

/**
 * Checks the structure that can be validated without processor instances:
 * wire and external endpoint references, port indices, duplicate connections
 * into one input port and cycles (under CyclePolicy::Reject, the default).
 * Type and channel-layout checks happen when the graph is compiled against a
 * processor registry.
 */
std::vector<GraphError> ValidateGraph(const GraphDesc& graph,
                                      CyclePolicy cycles = CyclePolicy::Reject);
} // namespace galah
