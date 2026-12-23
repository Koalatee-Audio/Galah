#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/GraphHandoff.h"
#include "galah/RuntimeGraph.h"

#include "galahiplug/GraphDocument.h"
#include "galahiplug/Modal.h"
#include "galahiplug/NodeCatalog.h"

namespace galah::iplug
{
class ConfirmModal;
class GraphCanvasControl;
class InfoModal;
}

const int kNumPresets = 1;

/** Host parameters reserved for the UI preview: one per exposed parameter plus
 *  the bypass switch the footswitch and LED bind to. */
constexpr int kPreviewParameterCount = 32;

enum EParams
{
  kOutputGain = 0,
  kPreviewParameter = 1,
  kPreviewParameterEnd = kPreviewParameter + kPreviewParameterCount,
  kPreviewBypass = kPreviewParameterEnd,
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
  void ExposeParameter(const std::string& path);
  void RemoveSelectedExposed();
  void MoveSelectedExposed(int delta);
  /** Opens the info modal for a node type. */
  void ShowNodeInfo(const std::string& typeId);

  galah::iplug::GraphDocument mDocument;
  std::unique_ptr<galah::iplug::NodeCatalog> mCatalog;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::GraphCanvasControl* mCanvas = nullptr;
  galah::iplug::ModalStack mModalStack;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::InfoModal* mInfo = nullptr;
  // Unsaved document edits since the last save, load or new project.
  bool mDirty = false;
  // Product editor mode: the body shows exposed parameters instead of the graph.
  bool mProductMode = false;
  // Deferred re-layout: rebuilding from inside a control's callback would
  // delete that control while it runs.
  bool mProductDirty = false;
  // Product editor tab: 0 parameters, 1 UI spec, 2 preview.
  int mProductTab = 0;
  // Exposed parameter being edited, by product id.
  std::string mSelectedExposed;
  // UI element being edited, by element id.
  std::string mSelectedUiElement;
  // Stand-in host tempo for the lab's calculation preview.
  double mPreviewTempo = 120.0;
  // Preview mode: layout boxes for dragging and resizing instead of live controls.
  bool mPreviewLayout = false;
  // Owned theme value so the header toggle can switch modes; controls reference
  // this object, which is rebuilt in place.
  galah::iplug::Theme mTheme;
  // The toggle defers its layout rebuild to OnIdle: re-laying out from the
  // button's own action would delete the button mid-callback.
  bool mThemeDirty = false;
  galah::GraphHandoff mHandoff;
  galah::RuntimeGraph* mActiveGraph = nullptr; // Owned by mHandoff.
  std::vector<galah::ParameterInfo> mParameters;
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
  std::vector<double> mInputScratch;
  std::vector<double> mOutputScratch;
  std::vector<double> mFadeScratch;
};
