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

  /** Removes the node and every wire or endpoint that references it. */
  bool RemoveNode(std::uint64_t id);

  /** Connects an output port to an input port, replacing what fed it. */
  bool Connect(std::uint64_t from, int fromPort, std::uint64_t to, int toPort);

  /** Removes the wire feeding an input port, if any. */
  bool Disconnect(std::uint64_t to, int toPort);

  /** Removes a wire by its index; false when the index is out of range. */
  bool RemoveWire(int index);

  /** Sets a named parameter value; creates the entry when missing. */
  bool SetParameter(std::uint64_t id, const std::string& parameterId, double value);

  /** Sets opaque node state (a file path, a name); bumps Revision(). */
  bool SetState(std::uint64_t id, const std::string& key, const std::string& value);

  /** Enables or disables a node (a structural change: bumps Revision()).
   *  A disabled node stays in the document but compiles to silence. */
  bool SetNodeEnabled(std::uint64_t id, bool enabled);

  /** Position of the node in GraphDesc::nodes, or -1. */
  int IndexOf(std::uint64_t id) const;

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

  /** Serializes the graph plus editor state (node positions, next id). */
  std::string SaveDocumentJson() const;

  /** Replaces the document; keeps it on failure and reports why. */
  bool LoadDocumentJson(const std::string& json, std::string& error);

  /** Replaces the graph description (used when the DSP module receives one
   *  from the UI); existing positions for surviving ids are kept. */
  void ReplaceGraph(GraphDesc description);

private:
  GraphDesc mDescription;
  galah::ProductDescriptor mProduct;
  UiSpec mUi;
  std::map<std::uint64_t, Position> mPositions;
  // 1 and 2 are the editor's boundary nodes.
  std::uint64_t mNextId = 3;
  std::uint64_t mSelected = 0;
  int mRevision = 0;
};
} // namespace galah::iplug
