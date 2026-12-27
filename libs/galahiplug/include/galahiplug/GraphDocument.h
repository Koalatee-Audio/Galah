#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "galah/Graph.h"
#include "galah/Product.h"

#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/**
 * The product document's editor: the editable graph plus editor-only state
 * (stable node ids, node positions, selection), the product sections from
 * galah (exposed parameters, macros, metadata) and the UI spec.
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

  /** Layout of the graph's external input (Mono or Stereo); the "in" boundary
   *  node toggles it. Saved with the graph's input endpoint. */
  galah::ChannelLayout GraphInputLayout() const { return mInputLayout; }
  bool SetGraphInputLayout(galah::ChannelLayout layout);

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

  /** Sets a named parameter value; creates the entry when missing. */
  bool SetParameter(std::uint64_t id, const std::string& parameterId, double value);

  /** Sets opaque node state (a file path, a name); bumps Revision(). */
  bool SetState(std::uint64_t id, const std::string& key, const std::string& value);

  /** Enables or disables a node (a structural change: bumps Revision()).
   *  A disabled node stays in the document but compiles to silence. */
  bool SetNodeEnabled(std::uint64_t id, bool enabled);

  /** Position of the node in GraphDesc::nodes, or -1. */
  int IndexOf(std::uint64_t id) const;

  /** Read-only node lookup by stable id, or null. */
  const galah::NodeDesc* Node(std::uint64_t id) const;

  /** Replaces an exposed node's inline exposure configuration. Bumps
   *  Revision() so editor fields rebuild; the DSP topology does not change. */
  bool SetNodeExposure(std::uint64_t id, const galah::ExposureConfig& exposure);

  /** Sets a subgraph node's relative lab file reference ("" clears it). */
  bool SetNodeSubgraph(std::uint64_t id, const std::string& path);

  /**
   * Flattens a subgraph node into the current graph using its referenced
   * description: inner nodes/wires are cloned with fresh stable ids, external
   * wires and endpoints are reattached through the referenced graph's
   * external inputs/outputs, and the subgraph node is removed.
   */
  bool ExplodeSubgraph(std::uint64_t id, const galah::GraphDesc& referenced);

  /** Exposed parameters derived from the graph's exposed nodes, node order. */
  std::vector<galah::ExposedParameter> ExposedParameters() const;

  const GraphDesc& Description() const { return mDescription; }
  int Revision() const { return mRevision; }

  /** Product sections (exposed parameters, macros, metadata); its graph
   *  mirrors Description() after a save or load. */
  const galah::ProductDescriptor& Product() const { return mProduct; }
  galah::ProductDescriptor& Product() { return mProduct; }

  /** Designed product UI (elements and their bounds). */
  const UiSpec& Ui() const { return mUi; }
  UiSpec& Ui() { return mUi; }

  std::uint64_t Selected() const { return mSelected; }
  void Select(std::uint64_t id) { mSelected = id; }

  Position NodePosition(std::uint64_t id) const;
  void SetNodePosition(std::uint64_t id, Position position);

  /** Node id of a wire's source or target, 0 when the index is invalid. */
  std::uint64_t NodeIdAt(int index) const;

  /** Node index referenced by a graph parameter path ("n<index>/<id>"), or -1. */
  static int NodeIndexFromPath(const std::string& path);

  /** How a graph parameter is exposed to the product host. */
  struct ParameterExposure
  {
    enum class Kind
    {
      None,              // ordinary internal value
      Direct,            // this parameter is the exposed host value itself
      FromExposedSource, // a control wire drives it from an exposed value
      FromLogic          // a control wire drives it from unexposed logic
    };
    Kind kind = Kind::None;
    /** Exposed product parameter id when kind is Direct or FromExposedSource. */
    std::string exposedId;
    /** Source path for the wired kinds, or the parameter's own path for Direct. */
    std::string sourcePath;
  };

  /** Classifies a node parameter by node index and parameter id. */
  ParameterExposure ExposureOf(int nodeIndex, const std::string& parameterId) const;
  /** Classifies a parameter by its graph parameter path ("n<index>/<id>"). */
  ParameterExposure ExposureOfPath(const std::string& path) const;

  /** Serializes the graph plus editor state (node positions, next id). */
  std::string SaveDocumentJson() const;

  /** Replaces the document; keeps it on failure and reports why. */
  bool LoadDocumentJson(const std::string& json, std::string& error);

  /** Serializes the pure reusable GalahLab graph document (v9): graph,
   *  positions and next id only, with no UI/product metadata. */
  std::string SaveGraphDocumentJson() const;

  /** Replaces the document from a pure `.galahlab.json` (v9); older product
   *  documents are rejected. Keeps the current document on failure. */
  bool LoadGraphDocumentJson(const std::string& json, std::string& error);

  /** Replaces the graph description (used when the DSP module receives one
   *  from the UI); existing positions for surviving ids are kept. */
  void ReplaceGraph(GraphDesc description);

private:
  GraphDesc mDescription;
  galah::ProductDescriptor mProduct;
  UiSpec mUi;
  galah::ChannelLayout mInputLayout = galah::ChannelLayout::Mono;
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
