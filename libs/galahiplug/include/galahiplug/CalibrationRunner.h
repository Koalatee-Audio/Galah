#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "galah/Graph.h"
#include "galah/GraphCalibration.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galahiplug/GraphDocument.h"

namespace galah::iplug
{
/** Result posted back to the UI thread after an async calibration job. */
struct CalibrationCompletion
{
  /** Stable id requested (0 for an all-normalizer request). */
  std::uint64_t nodeStableId = 0;
  /** Subgraph node stable ids from the root to the target's graph. */
  std::vector<std::uint64_t> targetScope;
  galah::GraphCalibrationResult result;
  /** True when the fingerprint no longer matches the current graph. */
  bool stale = false;
};

/**
 * Shared async calibration runner used by GalahLab and GalahStudio.
 *
 * A single worker thread runs `galah::CalibrateGraph` off the UI thread.
 * `Start` supersedes any pending/completed job and requests cancellation of
 * the active one; cancelled and superseded results are dropped. The caller
 * polls `Poll` from the UI idle loop; `CompleteFunc` runs on that UI thread
 * only, never on the worker. A validation callback (normally a fingerprint
 * check) runs on the UI thread at Poll time before the result is handed over.
 */
class CalibrationRunner
{
public:
  using ValidateFunc = std::function<bool(const galah::GraphCalibrationResult&)>;
  using CompleteFunc = std::function<void(CalibrationCompletion)>;

  CalibrationRunner();
  ~CalibrationRunner();

  CalibrationRunner(const CalibrationRunner&) = delete;
  CalibrationRunner& operator=(const CalibrationRunner&) = delete;

  /**
   * Starts a calibration job. `snapshot` is the graph description with frozen
   * current parameters, `live` is a prepared graph kept alive by the runner,
   * and `registry` is the editor registry used to compile slices. The runner's
   * previous job (if any) is cancelled/superseded.
   */
  void Start(std::uint64_t nodeStableId, galah::GraphDesc snapshot,
             std::shared_ptr<const galah::RuntimeGraph> live,
             galah::ProcessorRegistry registry, galah::ProcessSetup setup,
             ValidateFunc validate, CompleteFunc onComplete);

  /** Starts a calibration job for a target inside subgraphs identified by
   *  `targetScope` (empty for a top-level target). `snapshot` and `live` are
   *  the root graph; the worker calibrates the scoped child graph. */
  void StartAt(std::vector<std::uint64_t> targetScope, std::uint64_t nodeStableId,
               galah::GraphDesc snapshot, std::shared_ptr<const galah::RuntimeGraph> live,
               galah::ProcessorRegistry registry, galah::ProcessSetup setup,
               ValidateFunc validate, CompleteFunc onComplete);

  /** Cancels the active/pending job; its result is never delivered. */
  void Cancel();

  /** True while a job is queued, running, or waiting for Poll to deliver it. */
  bool Busy() const;

  /** Stable id requested by the active/busy job, or 0 when idle. */
  std::uint64_t ActiveNode() const;

  /** UI-thread pump: delivers at most one completion since the last call. */
  void Poll();

private:
  struct Job
  {
    std::uint64_t token = 0;
    std::uint64_t nodeStableId = 0;
    std::vector<std::uint64_t> targetScope;
    galah::GraphDesc snapshot;
    std::shared_ptr<const galah::RuntimeGraph> live;
    galah::ProcessorRegistry registry;
    galah::ProcessSetup setup;
    ValidateFunc validate;
    CompleteFunc complete;
    std::shared_ptr<std::atomic<bool>> cancel;
  };

  void WorkerLoop();

  mutable std::mutex mMutex;
  std::condition_variable mCondition;
  std::thread mWorker;
  bool mStop = false;
  std::uint64_t mNextToken = 1;
  std::shared_ptr<Job> mPending;
  std::shared_ptr<Job> mRunning;
  std::shared_ptr<Job> mCurrent;
  std::shared_ptr<std::atomic<bool>> mCurrentCancel;
  std::shared_ptr<Job> mCompletedJob;
  galah::GraphCalibrationResult mCompletedResult;
  bool mHasCompleted = false;
};

/** Result of applying one calibration run to the document/live graph. */
struct CalibrationApplyReport
{
  bool applied = false;
  bool stale = false;
  std::uint64_t nodeStableId = 0;
  double gainDb = 0.0;
  double measuredDb = 0.0;
  double peakDb = 0.0;
  bool clamped = false;
  std::vector<std::uint64_t> appliedNodes;
  std::string error;
};

/**
 * Returns indices into `result.nodes` whose fingerprints still match
 * `currentSnapshot`/`currentLive` when the accepted gains are applied together.
 * With a non-zero `requestedStableId`, only that node and its nested
 * `level_normalize` nodes are considered; the requested node must survive, or
 * the returned list is empty. This rejects stale async results and keeps
 * nested inner/outer results consistent when the graph changed meanwhile.
 */
std::vector<int> ConsistentCalibrationResults(
  const galah::GraphDesc& currentSnapshot,
  const galah::RuntimeGraph& currentLive,
  const galah::ProcessSetup& setup,
  const galah::GraphCalibrationResult& result,
  std::uint64_t requestedStableId);

/** Consistent-results check for a target inside subgraphs. `currentSnapshot`
 *  and `currentLive` describe the root graph. */
std::vector<int> ConsistentCalibrationResultsForScope(
  const galah::GraphDesc& currentSnapshot,
  const galah::RuntimeGraph& currentLive,
  const std::vector<std::uint64_t>& targetScope,
  const galah::ProcessSetup& setup,
  const galah::GraphCalibrationResult& result,
  std::uint64_t requestedStableId);

/**
 * Applies accepted results to `document` (`gain_db` plus the Output readout
 * parameters) and mirrors those values into `liveGraph`'s parameter store when
 * supplied. Callers push undo and mark the document dirty around this call.
 */
CalibrationApplyReport ApplyCalibrationResults(
  GraphDocument& document, galah::RuntimeGraph* liveGraph,
  const galah::GraphCalibrationResult& result, const std::vector<int>& accepted,
  std::uint64_t requestedStableId);

/** Applies accepted results for a target inside subgraphs; writes the inner
 *  node's parameters as overrides on the top-level subgraph node. */
CalibrationApplyReport ApplyCalibrationResultsForScope(
  GraphDocument& document, galah::RuntimeGraph* liveGraph,
  const std::vector<std::uint64_t>& targetScope,
  const galah::GraphCalibrationResult& result, const std::vector<int>& accepted,
  std::uint64_t requestedStableId);
} // namespace galah::iplug
