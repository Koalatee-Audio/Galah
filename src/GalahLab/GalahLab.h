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

#include "galahiplug/GraphDocument.h"
#include "galahiplug/Modal.h"
#include "galahiplug/NodeCatalog.h"
#include "galahiplug/UiElementFactory.h"

namespace galah::iplug
{
class ConfirmModal;
class GainMeterControl;
class GraphCanvasControl;
class InfoModal;
class ListControl;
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
 * GalahLab: a standalone (and Wasm) tool for designing and prototyping Galah
 * graphs with a live editor. The editor owns a GraphDocument; structural
 * edits rebuild the runtime graph on the UI thread and hand it to the audio
 * thread through GraphHandoff, while parameter edits write straight into the
 * graph-owned store.
 */
class GalahLab final : public Plugin
{
public:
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
  void AddNode(const std::string& typeId);
  /** Resets the document to the default in -> gain -> out chain. */
  void NewDocument();
  /** Removes a node and schedules the graph rebuild. */
  void RemoveNode(std::uint64_t nodeId);
  void SaveDocument();
  void LoadDocument();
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
  void RefreshStatus();
  /** Product editing mode: exposed parameters over the compiled graph. */
  void AttachProductEditor(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& canvas,
                           const galah::iplug::Theme& theme);
  void AttachParameterEditor(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                             const galah::iplug::Theme& theme,
                             const ::iplug::igraphics::IText& smallText,
                             const ::iplug::igraphics::IText& iconText);
  void AttachUiEditor(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                      const galah::iplug::Theme& theme,
                      const ::iplug::igraphics::IText& smallText,
                      const ::iplug::igraphics::IText& iconText);
  /** Live preview of the UI spec, bound to the graph's parameter store. */
  void AttachPreview(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                     const galah::iplug::Theme& theme,
                     const ::iplug::igraphics::IText& smallText);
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
  galah::ExposedParameter* FindExposed(const std::string& id);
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
  void ExposeParameter(const std::string& path);
  void RemoveSelectedExposed();
  void MoveSelectedExposed(int delta);
  /** Opens the info modal for a node type. */
  void ShowNodeInfo(const std::string& typeId);

  // Undo/redo: full snapshots of the document and the editor selection, with
  // separate histories for the graph canvas and the product editor.
  struct DocumentSnapshot
  {
    galah::iplug::GraphDocument document;
    std::string selectedExposed;
    std::string selectedParameter;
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

  DocumentHistory& ActiveHistory() { return mProductMode ? mProductHistory : mGraphHistory; }
  DocumentSnapshot Capture() const;
  void Restore(const DocumentSnapshot& snapshot);
  /** Records the state before a change. key coalesces rapid repeats. */
  void PushUndo(const std::string& key = {});
  void Undo();
  void Redo();
  void ClearHistories();

  galah::iplug::GraphDocument mDocument;
  std::unique_ptr<galah::iplug::NodeCatalog> mCatalog;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::GraphCanvasControl* mCanvas = nullptr;
  // Owned by IGraphics; the element list of the active product tab.
  galah::iplug::ListControl* mUiElementList = nullptr;
  // Element list scroll offset, kept across the layout rebuilds a selection
  // triggers so the selected row stays visible.
  float mUiElementListScroll = 0.f;
  galah::iplug::ModalStack mModalStack;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::InfoModal* mInfo = nullptr;
  // Owned by IGraphics; the theme editor opened from the layout editor.
  galah::iplug::ThemeModal* mThemeModal = nullptr;
  // Unsaved document edits since the last save, load or new project.
  bool mDirty = false;
  // Width of the shared left block (graph palette / product editor sidebar).
  float mSidebarWidth = 190.f;
  // Persistent drag handle between the left block and main content, owned by
  // the graphics context and preserved across layout rebuilds.
  ::iplug::igraphics::IControl* mSidebarDividerInput = nullptr;
  // Product editor mode: the body shows exposed parameters instead of the graph.
  bool mProductMode = false;
  // Deferred re-layout: rebuilding from inside a control's callback would
  // delete that control while it runs.
  bool mProductDirty = false;
  // Product editor tab: 0 parameters, 1 UI elements, 2 layout editor.
  int mProductTab = 0;
  // Exposed parameter being edited, by product id (empty when none is shown).
  std::string mSelectedExposed;
  // Graph parameter selected in the parameters tab, by graph parameter path.
  std::string mSelectedParameter;
  // UI element being edited, by element id.
  std::string mSelectedUiElement;
  // Stand-in host tempo for the lab's logic-node preview.
  std::atomic<double> mPreviewTempo{120.0};
  // Preview mode: layout boxes for dragging and resizing instead of live controls.
  bool mPreviewLayout = false;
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
  // Every control the preview attached, so inactive-parameter states can be
  // applied after a structural rebuild without rebuilding the layout.
  std::vector<galah::iplug::AttachedUiElement> mPreviewAttached;
  void UpdatePreviewMeters();
  DocumentHistory mGraphHistory;
  DocumentHistory mProductHistory;
  std::string mStatus;
  std::atomic<bool> mGraphDirty{false};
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
