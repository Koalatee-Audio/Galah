#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphHandoff.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include "galahiplug/CalibrationRunner.h"
#include "galahiplug/StudioProject.h"

namespace galah::host
{
/**
 * The runtime form of a product document: the editable document, the compiled
 * graph and the mapping from exposed parameters to the graph's parameter
 * store. One instance per plugin instance; the document is loaded once and the
 * graph is compiled on reset.
 *
 * The graph is owned by a GraphHandoff: the audio thread gets it through
 * BeginBlock(), the main thread publishes a rebuilt one, and Collect() frees
 * the retired graphs once the audio thread has moved past them.
 */
class ProductRuntime
{
public:
  /** Parses a `.galahstudio.zip` archive; keeps the current project on
   *  failure. */
  bool LoadArchive(const std::vector<unsigned char>& bytes, std::string& error);
  bool LoadArchive(const unsigned char* data, std::size_t size, std::string& error);

  /** Replaces the project's graph from its graph JSON (state restore). Design-
   *  owned node state is overlaid from the current archive; runtime user state
   *  (loader `state["file"]`) is kept. The caller re-prepares afterwards. */
  bool RestoreGraph(const std::string& json, std::string& error);

  /** Replaces the project's graph (state restore), overlaying design-owned
   *  node state from the current archive. The caller re-prepares afterwards. */
  void RestoreGraph(GraphDesc description);

  /** Graph for host state/presets: runtime user selections such as loader
   *  `state["file"]` are kept; design-owned node state (loader `state["default"]`
   *  and fixed `nam_model`/`ir` paths) is omitted so restore uses the current
   *  archive. */
  GraphDesc CaptureGraph() const;

  /**
   * Compiles and prepares the document's graph and resolves every exposed
   * parameter path. `inputLayout` is supplied by the host (or the standalone
   * input mode / test toggle) and is not stored in the document. Reports
   * compile, validation or unresolved-path errors.
   */
  bool Prepare(const ProcessorRegistry& registry, const ProcessSetup& setup,
               std::string& error, ChannelLayout inputLayout = ChannelLayout::Mono);

  /**
   * Re-compiles and re-prepares the graph after a RequiresPrepare value
   * changed, keeping every live parameter value, and hands it to the audio
   * thread. Main thread only; the audio thread keeps running the old graph
   * until the handoff.
   */
  bool Rebuild(const ProcessorRegistry& registry, const ProcessSetup& setup,
               std::string& error, ChannelLayout inputLayout = ChannelLayout::Mono);

  /** Audio thread: the graph for this block, possibly null. Real-time safe. */
  RuntimeGraph* BeginBlock() { return mHandoff.BeginBlock(); }

  /** Main thread: frees graphs the audio thread can no longer reach. */
  void Collect() { mHandoff.Collect(); }

  /** True when a RequiresPrepare parameter changed: the graph needs Rebuild(). */
  bool RebuildRequested() const { return mRebuildRequested.load(std::memory_order_acquire); }

  /** Safe on any thread: the rebuild itself happens on the main thread. */
  void RequestRebuild() { mRebuildRequested.store(true, std::memory_order_release); }

  const iplug::StudioProject& Project() const { return mProject; }
  const iplug::GraphDocument& Document() const { return mProject.Graph(); }

  /** Exposed parameters derived from the graph's exposed nodes, display
   *  order (displayOrder, node index). */
  const std::vector<galah::ExposedParameter>& ExposedParameters() const
  {
    return mExposedParameters;
  }

  /** Exposed file selectors derived from exposed_file nodes and file wires,
   *  display order. */
  const std::vector<galah::ExposedFile>& ExposedFiles() const { return mExposedFiles; }

  /** Exposed actions derived from exposed_action nodes and action wires,
   *  display order. */
  const std::vector<galah::ExposedAction>& ExposedActions() const { return mExposedActions; }

  /** Current file path for an exposed file id, or empty. */
  std::string ExposedFilePath(const std::string& exposedId) const;

  /**
   * Writes a new file path into the loader node wired to an exposed file and
   * requests a rebuild so the model/IR reloads on the main thread. Main
   * thread only.
   */
  bool SetExposedFile(const std::string& exposedId, const std::string& path);

  /** Exposed parameter ids, in host parameter order. */
  const std::vector<std::string>& ParameterIds() const { return mParameterIds; }

  /** Store index for an exposed parameter id, or -1. */
  int StoreIndex(const std::string& exposedId) const;

  /**
   * True when an exposed parameter's graph path is active in the running
   * graph. Before the graph exists every id is treated as active so a UI built
   * early is not greyed out.
   */
  bool IsActive(const std::string& exposedId) const;

  /** Writes a host parameter value (by host index) into the graph store. */
  void SetParameter(int hostIndex, double value);

  /** The active graph for main-thread work; null until Prepare() succeeds.
   *  The audio thread must use BeginBlock() instead. */
  RuntimeGraph* Graph() const { return mHandoff.Active(); }

  /** Outcome of one finished async calibration run. */
  struct CalibrationOutcome
  {
    bool completed = false;
    bool applied = false;
    bool stale = false;
    bool autoCalibration = false;
    std::uint64_t nodeStableId = 0;
    double gainDb = 0.0;
    double measuredDb = 0.0;
    double peakDb = 0.0;
    bool clamped = false;
    std::vector<std::uint64_t> appliedNodes;
    /** Exposed parameter ids whose values changed (for host/UI sync). */
    std::vector<std::pair<std::string, double>> exposedUpdates;
    std::string error;
  };

  /**
   * Starts async calibration for one `level_normalize` node (`normalize:<id>`
   * action). Main thread only. `PollCalibration()` must be called on the main
   * thread to deliver and apply the result.
   */
  bool StartCalibration(std::uint64_t nodeStableId, const ProcessorRegistry& registry,
                        const ProcessSetup& setup, ChannelLayout inputLayout,
                        std::string& error);

  /** Starts async calibration for the target of an exposed action id,
   *  including a target reached through subgraph action slots. Main thread
   *  only. */
  bool StartExposedAction(const std::string& exposedActionId,
                          const ProcessorRegistry& registry, const ProcessSetup& setup,
                          ChannelLayout inputLayout, std::string& error);

  /** Main-thread pump for manual and auto calibration; applies completed
   *  results to the document and live graph. Returns an empty outcome while
   *  no run has finished since the previous call. */
  CalibrationOutcome PollCalibration();

  bool CalibrationBusy() const { return mCalibrationRunner.Busy(); }
  std::uint64_t ActiveCalibrationNode() const
  {
    return mCalibrationRunner.ActiveNode();
  }

  /** Last applied calibration fingerprint for a normalize node stable id, or
   *  0 when none is tracked (used by dirty detection/tests). */
  std::uint64_t CalibrationFingerprint(std::uint64_t nodeStableId) const;

private:
  struct DesignNodeState
  {
    std::string typeId;
    std::map<std::string, std::string> state;
  };

  void RefreshExposedView();
  void SnapshotDesignState();
  void ApplyDesignState(GraphDesc& graph) const;
  bool CompileCalibrationGraph(const ProcessorRegistry& baseRegistry,
                               const ProcessSetup& setup, ChannelLayout inputLayout,
                               GraphDesc& snapshot, ProcessorRegistry& calibrateRegistry,
                               std::shared_ptr<const RuntimeGraph>& live,
                               std::string& error) const;
  bool StartCalibrationInternal(std::vector<std::uint64_t> targetScope,
                                std::uint64_t nodeStableId,
                                const ProcessorRegistry& registry, const ProcessSetup& setup,
                                ChannelLayout inputLayout, bool autoCalibration,
                                std::string& error);
  void DetectAutoCalibrationTargets();
  bool StartQueuedAutoCalibration();
  CalibrationOutcome FinishCalibration(const iplug::CalibrationCompletion& completion);
  void SyncExposedAfterCalibration(const galah::GraphCalibrationResult& result,
                                   const std::vector<int>& accepted,
                                   CalibrationOutcome& outcome);

  iplug::StudioProject mProject;
  std::map<std::uint64_t, DesignNodeState> mDesignState;
  galah::GraphHandoff mHandoff;
  std::atomic<bool> mRebuildRequested{false};
  iplug::CalibrationRunner mCalibrationRunner;
  iplug::CalibrationCompletion mPendingCalibration;
  bool mHasPendingCalibration = false;
  bool mCurrentCalibrationAuto = false;
  ProcessSetup mCurrentCalibrationSetup;
  std::vector<std::uint64_t> mAutoCalibrationQueue;
  std::map<std::uint64_t, std::uint64_t> mCalibrationFingerprints;
  ProcessorRegistry mAutoCalibrationRegistry;
  ProcessSetup mAutoCalibrationSetup;
  ChannelLayout mAutoCalibrationInputLayout = ChannelLayout::Mono;
  std::vector<galah::ExposedParameter> mExposedParameters;
  std::vector<galah::ExposedFile> mExposedFiles;
  std::vector<galah::ExposedAction> mExposedActions;
  std::vector<std::string> mParameterIds;
  // Store index per exposed parameter, resolved in Prepare() (document order,
  // output-only entries included so the UI can bind meters).
  std::vector<int> mStoreIndices;
  // Store index per host-registered exposed parameter (host order).
  std::vector<int> mHostStoreIndices;
};
} // namespace galah::host
