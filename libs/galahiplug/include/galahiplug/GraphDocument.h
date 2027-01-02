#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "galah/Graph.h"
#include "galah/Product.h"

namespace galah::iplug
{
/**
 * The pure graph document's editor: the editable graph plus editor-only state
 * (stable node ids, node positions, selection). Product metadata and the UI
 * spec live in StudioProject, not here.
 *
 * Structural edits (add/remove/connect/disconnect) bump Revision() so the
 * owner can rebuild the runtime graph; moving a node or changing a parameter
 * does not, because neither changes the DSP structure.
 */
class GraphDocument
{
public:
  struct Position
  {
    float x = 0.f;
    float y = 0.f;
  };

  /** Editor clipboard payload for copy/paste: selected nodes plus every wire
   *  whose two endpoints are both selected. Wire endpoints are indices into
   *  this clipboard's node list; positions run parallel to the node list. */
  struct NodeClipboard
  {
    std::vector<galah::NodeDesc> nodes;
    std::vector<galah::Wire> wires;
    std::vector<galah::ControlWire> controlWires;
    std::vector<galah::FileWire> fileWires;
    std::vector<galah::ActionWire> actionWires;
    std::vector<Position> positions;
    bool Empty() const { return nodes.empty(); }
  };

  /** Editor-only boundary nodes, not part of GraphDesc::nodes. */
  static constexpr std::uint64_t kGraphInputId = 1;
  static constexpr std::uint64_t kGraphOutputId = 2;

  GraphDocument();

  /** Adds a node and returns its stable id. */
  std::uint64_t AddNode(std::string typeId, Position position);

  /** Replaces the graph's external input with this node port. */
  bool SetGraphInput(std::uint64_t node, int port);
  /** Replaces the graph's external output with this node port. */
  bool SetGraphOutput(std::uint64_t node, int port);
  bool ClearGraphInput();
  bool ClearGraphOutput();

  /** Removes the node and every wire or endpoint that references it. */
  bool RemoveNode(std::uint64_t id);

  /** Connects an output port to an input port, replacing what fed it. */
  bool Connect(std::uint64_t from, int fromPort, std::uint64_t to, int toPort);

  /** Removes the wire feeding an input port, if any. */
  bool Disconnect(std::uint64_t to, int toPort);

  /** Removes a wire by its index; false when the index is out of range. */
  bool RemoveWire(int index);

  /** Connects a control value from one node parameter to another node's
   *  parameter, replacing any existing control wire into that destination.
   *  Values pass through unchanged; use a scale_offset or math node to map. */
  bool ConnectControl(std::uint64_t from, const std::string& fromParameter,
                       std::uint64_t to, const std::string& toParameter);
  /** Removes a control wire by its index; false when out of range. */
  bool RemoveControlWire(int index);

  /** Connects an exposed_file node to a loader node's file slot, replacing
   *  any existing file wire into that destination slot. */
  bool ConnectFile(std::uint64_t from, std::uint64_t to, const std::string& toSlot);
  /** Removes a file wire by its index; false when out of range. */
  bool RemoveFileWire(int index);

  /** Connects an exposed_action node to a node's action slot, replacing any
   *  existing action wire into that destination slot. */
  bool ConnectAction(std::uint64_t from, std::uint64_t to, const std::string& toSlot);
  /** Removes an action wire by its index; false when out of range. */
  bool RemoveActionWire(int index);

  /** Sets a named parameter value; creates the entry when missing. */
  bool SetParameter(std::uint64_t id, const std::string& parameterId, double value);

  /** Sets opaque node state (a file path, a name); bumps Revision(). */
  bool SetState(std::uint64_t id, const std::string& key, const std::string& value);

  /** Removes an opaque node state key; bumps Revision() when it existed. */
  bool RemoveState(std::uint64_t id, const std::string& key);

  /** Enables or disables a node (a structural change: bumps Revision()).
   *  A disabled node stays in the document but compiles to silence. */
  bool SetNodeEnabled(std::uint64_t id, bool enabled);

  /** Sets a node's display name ("" clears it); returns false when the node
   *  is missing or the name is unchanged. Renaming is editor metadata: it
   *  does not bump Revision() because neither the DSP graph nor the parameter
   *  fields change. */
  bool SetNodeName(std::uint64_t id, const std::string& name);

  /** Copies the requested nodes and any wires between them into a reusable
   *  clipboard payload. Unknown ids are ignored; boundary nodes are not
   *  copyable. */
  NodeClipboard CopyNodes(const std::vector<std::uint64_t>& ids) const;

  /** Pastes a clipboard payload with fresh stable node ids and positions
   *  shifted by offset. Internal wires are remapped to the new node indices;
   *  exposed nodes receive fresh unique exposure ids. Returns the new ids in
   *  clipboard order. */
  std::vector<std::uint64_t> PasteNodes(const NodeClipboard& clipboard,
                                        Position offset = {});

  /** Position of the node in GraphDesc::nodes, or -1. */
  int IndexOf(std::uint64_t id) const;

  /** Read-only node lookup by stable id, or null. */
  const galah::NodeDesc* Node(std::uint64_t id) const;

  /** Replaces an exposed node's inline exposure configuration. Bumps
   *  Revision() so editor fields rebuild; the DSP topology does not change. */
  bool SetNodeExposure(std::uint64_t id, const galah::ExposureConfig& exposure);

  /** Replaces an exposed_file node's inline file-exposure configuration. */
  bool SetNodeFileExposure(std::uint64_t id, const galah::FileExposureConfig& exposure);

  /** Replaces an exposed_action node's inline action-exposure configuration. */
  bool SetNodeActionExposure(std::uint64_t id, const galah::ActionExposureConfig& exposure);

  /** Sets a subgraph node's relative lab file reference ("" clears it). */
  bool SetNodeSubgraph(std::uint64_t id, const std::string& path);

  /**
   * Flattens a subgraph node into the current graph using its referenced
   * description: inner nodes/wires are cloned with fresh stable ids, external
   * wires and endpoints are reattached through the referenced graph's
   * external inputs/outputs, and the subgraph node is removed.
   */
  bool ExplodeSubgraph(std::uint64_t id, const galah::GraphDesc& referenced);

  /** Exposed parameters derived from the graph's exposed nodes, display
   *  order (displayOrder, node index). */
  std::vector<galah::ExposedParameter> ExposedParameters() const;

  /** Exposed file selectors derived from exposed_file nodes and file wires,
   *  display order. */
  std::vector<galah::ExposedFile> ExposedFiles() const;

  /** Exposed actions derived from exposed_action nodes and action wires,
   *  display order. */
  std::vector<galah::ExposedAction> ExposedActions() const;

  /** Stable ids of all exposed nodes (parameters, files, actions) in display
   *  order. */
  std::vector<std::uint64_t> ExposedNodeIds() const;

  /** Moves an exposed node by delta positions in the display order (negative
   *  toward the top, positive toward the bottom) and normalizes exposed
   *  orders to 0..N-1. Returns false when the node is not exposed or the move
   *  is out of range. Presentation metadata only: does not bump Revision(). */
  bool MoveExposedNode(std::uint64_t id, int delta);

  /** Creates an `exposed_value`/`exposed_output` node for a target node's
   *  parameter, deriving its exposure fields from the parameter descriptor and
   *  its current stored value and wiring it in the appropriate direction.
   *  Returns the new node id, or 0 when the target is missing or invalid. */
  std::uint64_t AddExposedNodeForParameter(std::uint64_t targetId,
                                           const galah::ParameterDesc& parameter,
                                           Position position);

  /** Updates an exposed node's derived exposure fields from the parameter it
   *  is wired to. Preserves id/name/group/skew and clamps the exposed value to
   *  the new range. Returns false when the node/parameter is incompatible or
   *  is not wired in the matching direction. */
  bool SyncExposedNodeFromParameter(std::uint64_t exposedId, std::uint64_t targetId,
                                    const galah::ParameterDesc& parameter);

  const GraphDesc& Description() const { return mDescription; }
  int Revision() const { return mRevision; }

  std::uint64_t Selected() const { return mSelected; }
  void Select(std::uint64_t id) { mSelected = id; }

  Position NodePosition(std::uint64_t id) const;
  void SetNodePosition(std::uint64_t id, Position position);

  /** Node id of a wire's source or target, 0 when the index is invalid. */
  std::uint64_t NodeIdAt(int index) const;

  /** Serializes the pure reusable GalahLab graph document (v15): graph,
   *  positions and next id only, with no UI/product metadata. */
  std::string SaveGraphDocumentJson() const;

  /** Replaces the document from a pure `.galahlab.json` (v15, or v9-v14
   *  which upgrade through the embedded graph migration); older product
   *  documents are rejected. Keeps the current document on failure. */
  bool LoadGraphDocumentJson(const std::string& json, std::string& error);

  /** Replaces the graph description (used when the DSP module receives one
   *  from the UI); existing positions for surviving ids are kept. */
  void ReplaceGraph(GraphDesc description);

private:
  GraphDesc mDescription;
  std::map<std::uint64_t, Position> mPositions;
  // 1 and 2 are the editor's boundary nodes.
  std::uint64_t mNextId = 3;
  std::uint64_t mSelected = 0;
  int mRevision = 0;
};

/** Parses the graph part of a `.galahlab.json` document. Used by subgraph
 *  resolution to load referenced lab files without editing positions. */
bool ParseLabDocumentGraph(const std::string& json, galah::GraphDesc& graph,
                           std::string& error);
} // namespace galah::iplug
