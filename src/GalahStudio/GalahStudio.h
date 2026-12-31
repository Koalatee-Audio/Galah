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

#include "galahhost/TapTempo.h"
#include "galahiplug/CalibrationRunner.h"
#include "galahiplug/StudioProject.h"
#include "galahiplug/Modal.h"
#include "galahiplug/TunerControl.h"
#include "galahiplug/UiElementFactory.h"

namespace galah::iplug
{
class ActionButtonControl;
class ConfirmModal;
class ElementEditorModal;
class GainMeterControl;
class IconButtonControl;
class IconToggleControl;
class ListControl;
class NewProjectModal;
class ResourcesModal;
class ThemeModal;
class UiLayoutControl;
}

const int kNumPresets = 1;

/** Host parameters reserved for the UI preview: one per exposed parameter
 *  plus macro (up to this count). A footswitch/LED binds to one of them like
 *  every other UI element, so no reserved bypass slot is needed. */
constexpr int kPreviewParameterCount = 128;

enum EParams
{
  kOutputGain = 0,
  kPreviewParameter = 1,
  kPreviewParameterEnd = kPreviewParameter + kPreviewParameterCount,
  kNumParams
};

using namespace iplug;
using namespace igraphics;

/**
 * GalahStudio: a standalone (and Wasm) product UI editor over a GalahLab graph
 * file. It owns a StudioProject (the main lab graph, product metadata, UI
 * spec/theme, dependency labs and resources), edits the product layer, and
 * previews the graph through a live RuntimeGraph handed to the audio thread
 * through GraphHandoff.
 */
class GalahStudio final : public Plugin
{
public:
  GalahStudio(const InstanceInfo& info);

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
  /** Flips the preview input between mono and stereo (a studio test setting,
   *  not part of the product document). */
  void ToggleInputStereo();
  /** Opens the new-project modal to pick a lab file and initialize the project. */
  void OpenNewProjectModal(const std::string& initialLab = {});
  void SaveDocument();
  void LoadDocument();
  /** Imports a main `.galahlab.json` graph and its resources folder. */
  bool LoadLabFile(const std::filesystem::path& file, std::string& error);
  galah::SubgraphLoader MakeSubgraphLoader(std::vector<std::string>& resourceErrors);
  /** Sends the current graph to the DSP module (split Wasm builds). */
  void SendGraphToDSP();
  /** Compiles the document and hands it to the audio thread. When fade is set
   *  and a graph is already running, the old one keeps playing for a short
   *  equal-power crossfade. */
  void RebuildGraph(bool fade);
  void RefreshStatus();
  /** Unified product designer: metadata, element list and live layout preview
   *  in one view; element properties are edited in the element modal. */
  void AttachDesigner(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& canvas,
                      const galah::iplug::Theme& theme);
  /** Opens the add/edit element modal with the current element as a draft. */
  void OpenAddElementModal();
  void OpenEditElementModal();
  /** Opens the archive resources / loader default modal. */
  void OpenResourcesModal();
  /** Copies a .nam/.wav file into the archive resources; returns an error
   *  message or empty on success. */
  std::string AddResourceFile(const std::filesystem::path& file);
  /** Removes an archive resource and clears loader defaults using it. */
  void RemoveResourceFile(const std::string& key);
  /** Assigns or clears a loader node's bundled default. */
  void AssignLoaderDefault(std::uint64_t nodeId, const std::string& path);
  /** Whether an exposed parameter is active in the running graph. */
  bool PreviewParameterActive(const std::string& id) const;
  /** Refreshes disabled states of preview controls bound to inactive params. */
  void UpdatePreviewUiState();
  /** Points the preview host parameters at the exposed parameters and their
   *  live store values. */
  void ConfigurePreviewParameters();
  /** Validates the product against the live graph and shows the result. */
  void ReportProductStatus();
  /** Writes tempo-synced calculations with the stand-in tempo (the lab has no
   *  host). Runs on the UI thread, so it may allocate. */
  void ApplyPreviewCalculations();
  /** Copies RequiresPrepare store values into the document so a rebuild keeps
   *  them. */
  void SyncRequiresPrepareToDocument();
  galah::iplug::UiElement* FindUiElement(const std::string& id);
  /** Writes an element's bounds into the document and schedules the redraw. */
  void ApplyUiBounds(const std::string& id, const ::iplug::igraphics::IRECT& bounds);
  /** Swaps the selected UI element with its neighbour (delta -1 or +1), which
   *  changes the draw order. */
  void MoveSelectedUiElement(int delta);
  /** Rebuilds the preview theme from the document's ui theme. */
  void RefreshPreviewTheme();
  /** Font files next to the document (resources/fonts), family/path pairs. */
  std::vector<std::pair<std::string, std::string>> AvailableFonts() const;
  /** Image files in the document's resources folder, by asset name. */
  std::vector<std::string> AvailableImages() const;
  /** Saves the element list scroll offset and defers a product re-layout. */
  void RequestProductLayout();
  /** A theme field changed in the theme editor: record it and refresh. */
  void OnThemeChanged(const std::string& key);
  /** Seeds the editable theme overrides from the preview and opens the theme
   *  editor. */
  void OpenThemeEditor();
  /** Runs the shared async calibration service for the project's
   *  `level_normalize` nodes and applies the results to the packaged lab. */
  void CalibrateGraphLevels();
  /** Starts a calibration job for one node (or all when stable id is 0). */
  bool StartCalibrationJob(std::uint64_t requestedStableId);
  /** Queues `auto_recalibrate` nodes whose slice fingerprint changed. */
  void ScheduleAutoCalibrations();
  /** Starts the next dirty auto-calibration node when the worker is idle. */
  void PumpAutoCalibrations();
  bool CompileCalibrationGraph(const galah::GraphDesc& snapshot,
                               const galah::ProcessSetup& setup,
                               galah::ProcessorRegistry& registry,
                               std::shared_ptr<const galah::RuntimeGraph>& live,
                               std::string& error);
  galah::ProcessSetup CurrentProcessSetup() const;
  void CancelCalibration();
  void ApplyCalibrationCompletion(const galah::iplug::CalibrationCompletion& completion);
  void RefreshCalibrateButton();

  // Undo/redo: full snapshots of the project graph and the UI element
  // selection.
  struct DocumentSnapshot
  {
    galah::iplug::GraphDocument document;
    std::string selectedUiElement;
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

  DocumentSnapshot Capture() const;
  void Restore(const DocumentSnapshot& snapshot);
  /** Records the state before a change. key coalesces rapid repeats. */
  void PushUndo(const std::string& key = {});
  void Undo();
  void Redo();
  void ClearHistories();

  galah::iplug::StudioProject mProject;
  galah::iplug::GraphDocument& mDocument = mProject.Graph();
  // Owned by IGraphics; the element list of the designer sidebar.
  galah::iplug::ListControl* mUiElementList = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::IconToggleControl* mInputButton = nullptr;
  galah::iplug::ActionButtonControl* mCalibrateButton = nullptr;
  // Element list scroll offset, kept across the layout rebuilds a selection
  // triggers so the selected row stays visible.
  float mUiElementListScroll = 0.f;
  galah::iplug::ModalStack mModalStack;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  // Owned by IGraphics; the theme editor opened from the designer.
  galah::iplug::ThemeModal* mThemeModal = nullptr;
  // Owned by IGraphics; the new-project initialization modal.
  galah::iplug::NewProjectModal* mNewProjectModal = nullptr;
  // Owned by IGraphics; the add/edit element modal.
  galah::iplug::ElementEditorModal* mElementEditor = nullptr;
  // Owned by IGraphics; the archive resources / loader defaults modal.
  galah::iplug::ResourcesModal* mResourcesModal = nullptr;
  // Unsaved document edits since the last save, load or new project.
  bool mDirty = false;
  // Width of the shared left block (graph palette / product editor sidebar).
  float mSidebarWidth = 190.f;
  // Persistent drag handle between the left block and main content, owned by
  // the graphics context and preserved across layout rebuilds.
  ::iplug::igraphics::IControl* mSidebarDividerInput = nullptr;
  // Deferred re-layout: rebuilding from inside a control's callback would
  // delete that control while it runs.
  bool mProductDirty = false;
  // UI element being edited, by element id.
  std::string mSelectedUiElement;
  // Stand-in host tempo for the lab's logic-node preview.
  std::atomic<double> mPreviewTempo{120.0};
  galah::host::TapTempo mPreviewTapTempo;
  // Preview input layout test mode. The host (or a product's standalone
  // setting) drives real input layouts; the graph document stores none.
  std::atomic<bool> mInputStereo{false};
  // Layout mode starts on so newly added elements are immediately draggable;
  // the LIVE/LAYOUT button switches to the interactive preview.
  bool mPreviewLayout = true;
  // Owned theme value so the header toggle can switch modes; controls reference
  // this object, which is rebuilt in place.
  galah::iplug::Theme mTheme;
  // The designed product's theme, built from the document and rendered by the
  // preview. Its palette mutates in place so open controls follow color edits.
  galah::iplug::Theme mPreviewTheme;
  // Owned font names: Theme keeps pointers into these.
  std::string mPreviewBodyFont;
  std::string mPreviewDisplayFont;
  // The opened document's file, for resolving its resources folder.
  std::filesystem::path mDocumentPath;
  // A theme edit rebuilds the preview on the next idle; the theme modal is
  // reopened afterwards so the design flow is not interrupted.
  bool mReopenThemeModal = false;
  // The new-project startup hook opens once, not after every layout rebuild.
  bool mStartupNewProjectHandled = false;
  // Font family names already loaded into the UI, so repeated layouts do not
  // re-map the font files.
  std::vector<std::string> mLoadedFonts;
  // Product images loaded from the document's resources, by asset name.
  std::map<std::string, ::iplug::igraphics::IBitmap> mBitmaps;
  // The toggle defers its layout rebuild to OnIdle: re-laying out from the
  // button's own action would delete the button mid-callback.
  bool mThemeDirty = false;
  galah::GraphHandoff mHandoff;
  galah::RuntimeGraph* mActiveGraph = nullptr; // Owned by mHandoff.
  std::vector<galah::ParameterInfo> mParameters;
  galah::iplug::CalibrationRunner mCalibrationRunner;
  std::map<std::uint64_t, std::uint64_t> mCalibrationFingerprints;
  std::vector<std::uint64_t> mAutoCalibrationQueue;
  bool mAutoCalibrationCheck = false;
  // Preview meters fed from the graph store in OnIdle (rebuilt on every layout).
  struct PreviewMeter
  {
    galah::iplug::GainMeterControl* control = nullptr;
    int left = -1;
    int right = -1;
    double lastLeft = -1.0;
    double lastRight = -1.0;
  };
  std::vector<PreviewMeter> mPreviewMeters;
  struct PreviewTuner
  {
    galah::iplug::TunerControl* control = nullptr;
    int frequency = -1;
    int level = -1;
    double lastFrequency = -1.0;
    double lastLevel = -1.0;
  };
  std::vector<PreviewTuner> mPreviewTuners;
  // Every control the preview attached, so inactive-parameter states can be
  // applied after a structural rebuild without rebuilding the layout.
  std::vector<galah::iplug::AttachedUiElement> mPreviewAttached;
  void UpdatePreviewMeters();
  DocumentHistory mHistory;
  std::string mStatus;
  std::atomic<bool> mGraphDirty{false};
  // Set only when the control layer changed a RequiresPrepare value; direct
  // edits and document swaps already updated the document.
  std::atomic<bool> mRequiresPrepareSync{false};
  std::atomic<double> mSampleRate{0.0};
  std::atomic<double> mOutputGain{1.0};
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
