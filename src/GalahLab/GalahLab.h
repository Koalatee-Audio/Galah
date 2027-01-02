#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/GraphHandoff.h"
#include "galah/RuntimeGraph.h"
#include "galah/Subgraph.h"

#include "galahiplug/CalibrationRunner.h"
#include "galahiplug/GraphDocument.h"
#include "galahiplug/Modal.h"
#include "galahiplug/NodeCatalog.h"

namespace galah::iplug
{
class ConfirmModal;
class GraphCanvasControl;
class IconButtonControl;
class IconToggleControl;
class InfoModal;
class ListControl;
} // namespace galah::iplug

const int kNumPresets = 1;

enum EParams
{
  kOutputGain = 0,
  kNumParams
};

using namespace iplug;
using namespace igraphics;

/**
 * GalahLab: a standalone (and Wasm) tool for designing reusable Galah graph
 * documents (`.galahlab.json`) with a live editor. It owns a pure
 * GraphDocument; exposed parameters are explicit `exposed_value` and
 * `exposed_output` nodes configured inline on the canvas. Product UI and
 * resources are added later in GalahStudio.
 */
class GalahLab final : public Plugin
{
public:
  /** Severity/role of the footer status readout, selecting its icon and color. */
  enum class StatusCategory
  {
    Info,
    Success,
    Warning,
    Error,
    Busy
  };

  GalahLab(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnIdle() override;
  void OnParamChange(int paramIdx) override;
  /** Receives graph chunks and parameter writes from the Wasm UI module. */
  bool OnMessage(int msgTag, int ctrlTag, int dataSize, const void* pData) override;

private:
  void ApplyOutputGain();
  /** Mutes or unmutes the preview output without losing the slider gain. */
  void SetOutputMuted(bool muted);
  void AddNode(const std::string& typeId);
  /** Flips the preview input between mono and stereo (a lab test setting,
   *  not part of the graph document). */
  void ToggleInputStereo();
  /** Resets the document to the default in -> gain -> out chain. */
  void NewDocument();
  /** Removes a node and schedules the graph rebuild. */
  void RemoveNode(std::uint64_t nodeId);
  /** Creates a derived exposed node wired to a target node parameter. */
  void ExposeParameter(std::uint64_t nodeId, const std::string& parameterId);
  /** Refreshes an exposed node's derived fields from its wired target. */
  void SyncExposedNode(std::uint64_t exposedId);
  /** Resolves a node's parameter descriptor (including count-narrowed steps). */
  bool ResolveParameterDescriptor(const galah::NodeDesc& node,
                                  const std::string& parameterId,
                                  galah::ParameterDesc& descriptor);
  void SaveDocument();
  void SaveDocumentAs();
  bool WriteDocument(const std::filesystem::path& file);
  void LoadDocument();
  void RequestNewDocument();
  void RequestLoadDocument();
  void CopySelectedNode();
  void PasteNodes();
  std::string CurrentFileDisplayText() const;
  void RefreshFileLabel();
  /** Sends the current graph to the DSP module (split Wasm builds). */
  void SendGraphToDSP();
  void RequestFileForNode(std::uint64_t nodeId, const std::string& stateKey,
                          const std::string& extension);
  /** Compiles the document and hands it to the audio thread. When fade is set
   *  and a graph is already running, the old one keeps playing for a short
   *  equal-power crossfade. */
  void RebuildGraph(bool fade);
  void ApplyParameterToGraph(std::uint64_t nodeId, const std::string& parameterId, double value);
  void RefreshCanvas();
  /** Sets the footer status message and its category; call RefreshStatus() to
   *  redraw the readout and file label. */
  void SetStatus(StatusCategory category, std::string text);
  void RefreshStatus();
  /** Rebuilds the sidebar exposed-node list and its selection/reorder state. */
  void RefreshExposedPanel();
  /** Updates the exposed list's selection highlight and reorder buttons. */
  void RefreshExposedSelection();
  /** Moves the selected exposed node by delta positions in display order. */
  void MoveSelectedExposed(int delta);
  /** Runs the control layer with the stand-in tempo so logic updates show
   *  immediately on the UI thread. */
  void ApplyPreviewCalculations();
  /** Copies RequiresPrepare store values into the document so a rebuild keeps
   *  them. */
  void SyncRequiresPrepareToDocument();
  /** Opens the info modal for a node type. */
  void ShowNodeInfo(const std::string& typeId);
  /** Resolves/loads a referenced subgraph lab file from disk (cached). */
  const galah::GraphDesc* ResolveSubgraph(const std::string& relativePath);
  galah::SubgraphLoader MakeSubgraphLoader(
    std::map<std::string, std::vector<unsigned char>>& resourceCache,
    std::vector<std::string>& resourceErrors);
  /** Bundled resource files under the document's resources/ folder matching
   *  the extension, as state values ("resources/<relative path>"). */
  std::vector<std::string> ResourceFiles(const std::string& extension) const;
  /** Reads one resource file for preview compilation (cached per rebuild). */
  const std::vector<unsigned char>* LookupResourceBytes(
    const std::string& relativePath,
    std::map<std::string, std::vector<unsigned char>>& cache) const;
  galah::iplug::NodePorts SubgraphPorts(const galah::NodeDesc& node);
  /** Bindable rows of a subgraph node: only the exposed nodes of the
   *  referenced lab, keyed by their inner parameter path. */
  std::vector<galah::ParameterDesc> SubgraphParameters(const galah::NodeDesc& node);
  /** Exposed file connection slots of a subgraph node. */
  std::vector<galah::iplug::NodeFileSlot> SubgraphFileSlots(const galah::NodeDesc& node);
  /** Exposed action connection slots of a subgraph node. */
  std::vector<galah::iplug::NodeActionSlot> SubgraphActionSlots(const galah::NodeDesc& node);
  /** Flattens a subgraph node into the current graph. */
  void ExplodeSubgraphNode(std::uint64_t nodeId);
  /** Starts async level calibration for one `level_normalize` node. */
  void CalibrateNode(std::uint64_t nodeId);
  /** Starts the calibration worker for an already validated node. */
  bool StartCalibrationForNode(std::uint64_t nodeId);
  /** Queues `auto_recalibrate` nodes whose slice fingerprint changed. */
  void ScheduleAutoCalibrations();
  /** Starts the next dirty auto-calibration node when the worker is idle. */
  void PumpAutoCalibrations();
  /** Compiles and prepares a stable live clone for the calibration worker. */
  bool CompileCalibrationGraph(const galah::GraphDesc& snapshot,
                               const galah::ProcessSetup& setup,
                               galah::ProcessorRegistry& registry,
                               std::shared_ptr<const galah::RuntimeGraph>& live,
                               std::string& error);
  galah::ProcessSetup CurrentProcessSetup() const;
  void CancelCalibration();
  void ApplyCalibrationCompletion(const galah::iplug::CalibrationCompletion& completion);

  // Undo/redo: full snapshots of the graph document.
  struct DocumentSnapshot
  {
    galah::iplug::GraphDocument document;
  };

  struct DocumentHistory
  {
    std::vector<DocumentSnapshot> undo;
    std::vector<DocumentSnapshot> redo;
    // Coalescing: repeated pushes with the same key inside a short window are
    // one entry (a drag, a held arrow key).
    std::string lastKey;
    std::chrono::steady_clock::time_point lastTime;
  };

  DocumentHistory& ActiveHistory() { return mGraphHistory; }
  DocumentSnapshot Capture() const;
  void Restore(const DocumentSnapshot& snapshot);
  /** Records the state before a change. key coalesces rapid repeats. */
  void PushUndo(const std::string& key = {});
  void Undo();
  void Redo();
  void ClearHistories();

  galah::iplug::GraphDocument mDocument;
  galah::iplug::GraphDocument::NodeClipboard mNodeClipboard;
  int mPasteSerial = 0;
  std::unique_ptr<galah::iplug::NodeCatalog> mCatalog;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::GraphCanvasControl* mCanvas = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::IconToggleControl* mInputButton = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::IconToggleControl* mMuteButton = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ListControl* mExposedList = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::IconButtonControl* mExposedUp = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::IconButtonControl* mExposedDown = nullptr;
  galah::iplug::ModalStack mModalStack;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::InfoModal* mInfo = nullptr;
  // Unsaved document edits since the last save, load or new project.
  bool mDirty = false;
  // Width of the graph palette block.
  float mSidebarWidth = 190.f;
  // Persistent drag handle between the left block and main content, owned by
  // the graphics context and preserved across layout rebuilds.
  ::iplug::igraphics::IControl* mSidebarDividerInput = nullptr;
  // Deferred re-layout: rebuilding from inside a control's callback would
  // delete that control while it runs.
  bool mLayoutDirty = false;
  // Stand-in host tempo for the lab's logic-node preview.
  std::atomic<double> mPreviewTempo{120.0};
  // Preview input layout test mode. The host (or a product's standalone
  // setting) drives real input layouts; the graph document stores none.
  std::atomic<bool> mInputStereo{false};
  // Owned theme value so the header toggle can switch modes; controls reference
  // this object, which is rebuilt in place.
  galah::iplug::Theme mTheme;
  // The opened document's file, for resolving file-backed node state and
  // relative subgraph references.
  std::filesystem::path mDocumentPath;
  // Loaded referenced subgraph descriptions, keyed by normalized relative path.
  std::map<std::string, galah::GraphDesc> mSubgraphCache;
  // The toggle defers its layout rebuild to OnIdle: re-laying out from the
  // button's own action would delete the button mid-callback.
  bool mThemeDirty = false;
  galah::GraphHandoff mHandoff;
  galah::RuntimeGraph* mActiveGraph = nullptr; // Owned by mHandoff.
  // True when mActiveGraph may not reflect the document's structural active
  // mask (pending rebuild or last compile failed); the canvas then falls back
  // to documented enabled flags instead of dimming nodes from a stale graph.
  bool mActiveMaskStale = true;
  std::vector<galah::ParameterInfo> mParameters;
  galah::iplug::CalibrationRunner mCalibrationRunner;
  std::map<std::uint64_t, std::uint64_t> mCalibrationFingerprints;
  std::vector<std::uint64_t> mAutoCalibrationQueue;
  bool mAutoCalibrationCheck = false;
  DocumentHistory mGraphHistory;
  std::string mStatus;
  StatusCategory mStatusCategory = StatusCategory::Info;
  std::atomic<bool> mGraphDirty{false};
  // Set only when the control layer changed a RequiresPrepare value; direct
  // edits and structural changes already updated the document, so syncing the
  // old running graph over the document would lose those edits.
  std::atomic<bool> mRequiresPrepareSync{false};
  std::atomic<double> mSampleRate{0.0};
  std::atomic<double> mOutputGain{0.0};
  // Start muted so a connected interface never blasts the preview on open.
  std::atomic<bool> mOutputMuted{true};
  // Crossfade from the previous graph: the pointer stays valid because the
  // handoff only collects retired graphs once the fade is over.
  std::atomic<galah::RuntimeGraph*> mFadingGraph{nullptr};
  std::atomic<int> mFadeRemaining{0};
  int mFadeLength = 0;
  // iPlug's sample type depends on the format, while galah::Sample is double.
  // Two channels each: mono graphs use channel 0, stereo graphs use both.
  std::vector<double> mInputScratch[2];
  std::vector<double> mOutputScratch[2];
  std::vector<double> mFadeScratch[2];
};
