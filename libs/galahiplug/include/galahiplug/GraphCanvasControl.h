#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/GraphDocument.h"
#include "galahiplug/NodeCatalog.h"
#include "galahiplug/NodePickerField.h"
#include "galahiplug/ParameterField.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
/**
 * Node-graph editor surface: draws the document and edits it with the mouse.
 *
 * - left click a node selects it, dragging its header moves it
 * - drag empty space (or the wheel) pans the canvas
 * - drag from an output port to an input port to connect
 * - drag from the "in" node to a node input to feed it from the graph input,
 *   and from a node output to the "out" node to expose it
 * - click an input port to disconnect what feeds it
 * - click a node's name row to set its display name (empty falls back to the
 *   type title in the header)
 * - click a parameter value to edit it (text entry, menu for enums, or the
 *   probe-node picker on a `level_normalize` node)
 * - click the Calibrate button below the parameters on a `level_normalize` node
 * - click the trash can in a node's footer to remove it
 *
 * Icons are drawn with the Remix Icon font (`kRemixIconFont`), so the editor
 * that attaches this control must load `remixicon.ttf` first.
 */
class GraphCanvasControl final : public ::iplug::igraphics::IControl
{
public:
  GraphCanvasControl(const ::iplug::igraphics::IRECT& bounds, GraphDocument& document,
                     const NodeCatalog& catalog, const ::galah::iplug::Theme& theme);

  void Draw(::iplug::igraphics::IGraphics& g) override;
  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseDrag(float x, float y, float dX, float dY,
                   const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseOver(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override;
  void OnMouseOut() override;
  void OnTextEntryCompletion(const char* str, int valIdx) override;
  void OnPopupMenuSelection(::iplug::igraphics::IPopupMenu* pSelectedMenu,
                            int valIdx) override;

  /** A structural edit happened: the owner should rebuild the runtime graph. */
  std::function<void()> OnStructureChanged;
  /** The selected node changed by clicking on the canvas (0 when cleared). */
  std::function<void(std::uint64_t)> OnSelectionChanged;
  /** Called before the canvas changes the document, with a key that groups
   *  rapid repeats (a parameter drag) into one undo entry. */
  std::function<void(const std::string& key)> OnBeforeEdit;
  /** A parameter value was edited on the canvas. */
  std::function<void(std::uint64_t, const std::string&, double)> OnParameterChanged;
  /** A node asked for a file: (node, state key, extension). */
  std::function<void(std::uint64_t, const std::string&, const std::string&)> OnRequestFile;
  /** Bundled resource paths offered for a node's default row, filtered by
   *  extension (empty accepts any). */
  std::function<std::vector<std::string>(std::uint64_t, const std::string&)> ListDefaultFiles;
  /** A bundled default resource was chosen for a node; empty clears it. */
  std::function<void(std::uint64_t, const std::string&)> OnDefaultFileChosen;
  /** An exposed node's inline exposure configuration changed. */
  std::function<void(std::uint64_t)> OnExposureChanged;
  /** A node's display name changed (editor metadata only; no DSP change). */
  std::function<void(std::uint64_t)> OnNameChanged;
  /** A node was dragged to a new position (editor metadata only; no DSP
   *  change). Called once per drag gesture. */
  std::function<void(std::uint64_t)> OnNodeMoved;
  /** The parameter context menu asked to expose a node's parameter. */
  std::function<void(std::uint64_t, const std::string&)> OnExposeParameter;
  /** The exposed-node context menu asked to sync its fields from its wired
   *  target parameter. */
  std::function<void(std::uint64_t)> OnSyncExposedNode;
  /** The explode action on a subgraph node was clicked. */
  std::function<void(std::uint64_t)> OnExplodeSubgraph;
  /** The node trash was clicked. When set, the owner confirms or otherwise
   *  handles the removal; otherwise the node is removed immediately. */
  std::function<void(std::uint64_t)> OnRequestRemoveNode;
  /** The node's info button was clicked: show what the type does. */
  std::function<void(std::uint64_t)> OnRequestInfo;
  /** The calibrate action on a `level_normalize` node was clicked. */
  std::function<void(std::uint64_t)> OnCalibrateNode;
  /** Reads a live parameter value from the running graph for display: returns
   *  false when the graph has no such parameter yet. */
  std::function<bool(std::uint64_t nodeId, const std::string& parameterId, double& value)>
    ReadLiveParameter;

  static constexpr float kNodeWidth = 230.f;

  /** Document position that centers a node of the given size in the view. */
  GraphDocument::Position CenterPosition(float width, float height) const;

  /** Document position for a new node of this type near the view centre that
   *  stays visible and does not overlap existing nodes or the boundaries. */
  GraphDocument::Position SpawnPosition(const NodeTypeInfo& info) const;

  /** Sets the nodes that are active in the compiled graph, so branches
   *  structurally disabled by a switch_structural draw dimmed. An empty list
   *  disables the extra check (only NodeDesc::enabled decides). */
  void SetActiveNodes(std::vector<std::uint64_t> activeNodes);

  /** Forces parameter fields to rebuild (exposure metadata changes without a
   *  graph revision bump). */
  void RefreshFields();

  /** Marks a `level_normalize` node as calibrating so its action icon shows
   *  the busy glyph; pass 0 when no calibration is running. */
  void SetCalibratingNode(std::uint64_t nodeId);

private:
  struct Hit
  {
    std::uint64_t node = 0;
    int port = -1;
    int parameter = -1;
    bool output = false;
    bool remove = false;
    bool file = false;
    bool power = false;
    bool info = false;
    bool explode = false;
    bool calibrate = false;
    bool defaultFile = false;
    bool name = false;
    int exposure = -1;
    int wire = -1;           // index into GraphDesc::wires
    int boundary = 0;        // 1 = graph input wire, 2 = graph output wire
    int controlWire = -1;   // index into GraphDesc::controlWires
    std::uint64_t controlNode = 0;
    std::string controlParameter;
    bool controlOutput = false;
    int fileWire = -1;      // index into GraphDesc::fileWires
    std::uint64_t fileNode = 0;
    bool fileOutput = false;
    std::string fileSlot;
    std::string fileExtension;
    int actionWire = -1;    // index into GraphDesc::actionWires
    std::uint64_t actionNode = 0;
    bool actionOutput = false;
    std::string actionSlot;
  };

  Hit HitTest(float x, float y) const;
  /** Changes the document selection and notifies OnSelectionChanged. */
  void SetSelection(std::uint64_t id);
  const NodeDesc* FindNode(std::uint64_t id) const;
  bool IsBoundary(std::uint64_t id) const;
  int ParameterRowIndex(std::uint64_t nodeId, const std::string& parameterId) const;
  std::pair<float, float> ParameterSocketCenter(std::uint64_t nodeId,
                                                 const std::string& parameterId,
                                                 bool output) const;
  bool IsSocketConnected(std::uint64_t nodeId, const std::string& parameterId,
                          bool output) const;
  /** True when a parameter is written by a control wire or by its processor
   *  (an Output parameter): its field shows live values read-only. */
  bool IsParameterDriven(std::uint64_t nodeId, const std::string& parameterId) const;
  /** Refreshes every parameter field from ReadLiveParameter and its read-only
   *  state. */
  void UpdateLiveValues();
  ::iplug::igraphics::IRECT NodeBounds(std::uint64_t id) const;
  float NodeHeight(const NodeTypeInfo& info, const NodePorts& ports, int parameterCount,
                   int subgraphFileSlots, int subgraphActionSlots) const;
  ::iplug::igraphics::IRECT NameRowBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT NameValueBounds(std::uint64_t id) const;
  void ApplyNodeName(const std::string& text);
  ::iplug::igraphics::IRECT ParameterRowBounds(std::uint64_t id, int row) const;
  ::iplug::igraphics::IRECT ParameterValueBounds(std::uint64_t id, int row) const;
  ::iplug::igraphics::IRECT ExposureRowBounds(std::uint64_t id, int row) const;
  ::iplug::igraphics::IRECT ExposureValueBounds(std::uint64_t id, int row) const;
  std::string ExposureFieldText(const galah::NodeDesc& node, int row) const;
  void ApplyExposureText(const std::string& text);
  void ApplyExposureKind(int kind);
  ::iplug::igraphics::IRECT TrashBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT PowerBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT InfoBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT ExplodeBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT CalibrateButtonBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT FileIconBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT DefaultFileIconBounds(std::uint64_t id) const;
  ::iplug::igraphics::IRECT SubgraphFileRowBounds(std::uint64_t id, int slotIndex) const;
  ::iplug::igraphics::IRECT SubgraphActionRowBounds(std::uint64_t id, int slotIndex) const;
  std::pair<float, float> FileSocketCenter(std::uint64_t id, bool output,
                                           const std::string& slot = {}) const;
  std::pair<float, float> ActionSocketCenter(std::uint64_t id, bool output,
                                             const std::string& slot = {}) const;
  std::pair<float, float> PortCenter(std::uint64_t id, int port, bool output) const;

  /** One wire endpoint plus its outward normal (zero for a free cursor). */
  struct WireEnd
  {
    float x = 0.f;
    float y = 0.f;
    float dx = 0.f;
    float dy = 0.f;
  };

  /** One cubic segment of a routed wire, in document coordinates. */
  struct WireCubic
  {
    float x0 = 0.f;
    float y0 = 0.f;
    float c1x = 0.f;
    float c1y = 0.f;
    float c2x = 0.f;
    float c2y = 0.f;
    float x1 = 0.f;
    float y1 = 0.f;
  };

  using WirePath = std::vector<WireCubic>;

  WireEnd AudioEnd(std::uint64_t nodeId, int port, bool output) const;
  WireEnd ControlEnd(std::uint64_t nodeId, const std::string& parameterId,
                     bool output) const;
  WireEnd FileEnd(std::uint64_t nodeId, bool output, const std::string& slot = {}) const;
  WireEnd ActionEnd(std::uint64_t nodeId, bool output, const std::string& slot = {}) const;
  /** Smooth direct curve when it clears the nodes, otherwise a rounded
   *  orthogonal route around them. */
  WirePath RouteWire(const WireEnd& from, const WireEnd& to) const;
  /** Point at half the path's length, where the delete affordance sits. */
  std::pair<float, float> WireMidpoint(const WirePath& path) const;
  /** Closest distance from a document-space point to a routed wire. */
  float WireDistance(const WirePath& path, float x, float y) const;
  void DrawWire(::iplug::igraphics::IGraphics& g, const WireEnd& from, const WireEnd& to,
                const ::iplug::igraphics::IColor& color, float thickness) const;
  ::iplug::igraphics::IRECT WireDeleteBounds(const Wire& wire) const;
  ::iplug::igraphics::IRECT ControlWireDeleteBounds(const ControlWire& wire) const;
  ::iplug::igraphics::IRECT FileWireDeleteBounds(const FileWire& wire) const;
  ::iplug::igraphics::IRECT ActionWireDeleteBounds(const ActionWire& wire) const;
  ::iplug::igraphics::IRECT BoundaryDeleteBounds(bool output) const;
  void DrawWireDelete(::iplug::igraphics::IGraphics& g,
                      const ::iplug::igraphics::IRECT& bounds, bool hovered) const;
  /** Keeps at least a sliver of the graph inside the canvas after pans and moves. */
  void ClampPan();
  ::iplug::igraphics::IRECT ContentBounds() const;
  /** Allowed pan range derived from the content bounds. */
  ::iplug::igraphics::IRECT PanLimits() const;
  ::iplug::igraphics::IRECT VScrollTrack() const;
  ::iplug::igraphics::IRECT VScrollThumb() const;
  ::iplug::igraphics::IRECT HScrollTrack() const;
  ::iplug::igraphics::IRECT HScrollThumb() const;
  /** Whole scrollbar strip, including its margin; opaque and click-swallowing. */
  ::iplug::igraphics::IRECT VScrollArea() const;
  ::iplug::igraphics::IRECT HScrollArea() const;
  void DrawScrollbars(::iplug::igraphics::IGraphics& g) const;
  void ScrollToThumbY(float thumbTop);
  void ScrollToThumbX(float thumbLeft);
  void RebuildFields();
  /** Opens the right-click menu for a parameter row/socket or exposed node. */
  void OpenContextMenu(float x, float y, const Hit& hit);
  void OpenExposeParameterMenu(float x, float y, std::uint64_t nodeId,
                               const std::string& parameterId);
  void OpenSyncExposedMenu(float x, float y, std::uint64_t exposedId);
  /** After a parameter edit: clamps values whose count changed and drops wires
   *  and endpoints that reference ports the node no longer has. */
  void ApplyParameterLimits(std::uint64_t id, const std::string& changedId);
  ::galah::iplug::ParameterField* FindField(std::uint64_t id, int row) const;
  ::galah::iplug::NodePickerField* FindPickerField(std::uint64_t id, int row) const;
  std::vector<::galah::iplug::NodePickerItem> ProbeChoices() const;

  GraphDocument& mDocument;
  const NodeCatalog& mCatalog;
  const ::galah::iplug::Theme& mTheme;
  // Nodes active in the compiled graph; empty when no structural state is set.
  std::vector<std::uint64_t> mActiveNodes;

  enum class Drag
  {
    None,
    Move,
    Wire,
    ControlWire,
    FileWire,
    ActionWire,
    Pan,
    ScrollV,
    ScrollH
  };

  Drag mDrag = Drag::None;
  std::uint64_t mDragNode = 0;
  GraphDocument::Position mDragOrigin;
  // True once the current move drag has pushed undo and notified the owner.
  bool mMoveRecorded = false;
  float mGrabX = 0.f;
  float mGrabY = 0.f;
  int mWireFromPort = -1;
  float mWireX = 0.f;
  float mWireY = 0.f;
  std::uint64_t mControlFromNode = 0;
  std::string mControlFromParameter;
  float mControlX = 0.f;
  float mControlY = 0.f;
  int mHoverControlWire = -1;
  std::uint64_t mFileFromNode = 0;
  float mFileX = 0.f;
  float mFileY = 0.f;
  int mHoverFileWire = -1;
  std::uint64_t mActionFromNode = 0;
  float mActionX = 0.f;
  float mActionY = 0.f;
  int mHoverActionWire = -1;
  float mPanX = 0.f;
  float mPanY = 0.f;
  // Node whose trash affordance is under the mouse (0 when none).
  std::uint64_t mHoverTrash = 0;
  // Wire (or boundary wire) whose delete button is under the mouse.
  int mHoverWire = -1;
  int mHoverBoundary = 0;
  // Grab offset while dragging a scrollbar thumb.
  float mScrollGrab = 0.f;
  // Editable parameter rows, rebuilt when the document's structure changes.
  std::map<std::pair<std::uint64_t, int>, std::unique_ptr<::galah::iplug::ParameterField>>
    mFields;
  std::map<std::pair<std::uint64_t, int>, std::unique_ptr<::galah::iplug::NodePickerField>>
    mPickerFields;
  int mFieldsRevision = -1;
  ::galah::iplug::ParameterField* mActiveField = nullptr;
  ::galah::iplug::NodePickerField* mActivePickerField = nullptr;
  std::uint64_t mCalibratingNode = 0;
  std::uint64_t mActiveNameNode = 0;
  std::uint64_t mActiveExposureNode = 0;
  int mActiveExposureField = -1;
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mExposureMenu;
  enum class ContextAction
  {
    None,
    ExposeParameter,
    SyncExposedNode,
    SelectNode
  };
  ContextAction mContextAction = ContextAction::None;
  std::uint64_t mContextNode = 0;
  std::string mContextParameter;
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mContextMenu;
  std::uint64_t mActiveDefaultNode = 0;
  std::vector<std::string> mDefaultChoices;
  std::unique_ptr<::iplug::igraphics::IPopupMenu> mDefaultMenu;
};
} // namespace galah::iplug
