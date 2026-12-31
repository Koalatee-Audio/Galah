#include "galahiplug/CalibrationRunner.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace galah::iplug
{
namespace
{
int FindSnapshotNodeIndex(const galah::GraphDesc& graph,
                          const galah::NodeCalibrationResult& result)
{
  const int count = static_cast<int>(graph.nodes.size());

  if (result.stableId != 0)
  {
    for (int index = 0; index < count; ++index)
    {
      const galah::NodeDesc& node = graph.nodes[static_cast<std::size_t>(index)];

      if (node.id == result.stableId && node.typeId == "level_normalize")
        return index;
    }

    return -1;
  }

  if (result.node >= 0 && result.node < count)
  {
    const galah::NodeDesc& node = graph.nodes[static_cast<std::size_t>(result.node)];

    if (node.id == result.stableId && node.typeId == "level_normalize")
      return result.node;
  }

  return -1;
}

int FindDocumentNodeIndex(const GraphDocument& document,
                          const galah::NodeCalibrationResult& result)
{
  const galah::GraphDesc& graph = document.Description();
  const int count = static_cast<int>(graph.nodes.size());

  if (result.stableId != 0)
  {
    for (int index = 0; index < count; ++index)
    {
      const galah::NodeDesc& node = graph.nodes[static_cast<std::size_t>(index)];

      if (node.id == result.stableId && node.typeId == "level_normalize")
        return index;
    }

    return -1;
  }

  if (result.node >= 0 && result.node < count)
  {
    const galah::NodeDesc& node = graph.nodes[static_cast<std::size_t>(result.node)];

    if (node.id == result.stableId && node.typeId == "level_normalize")
      return result.node;
  }

  return -1;
}

void SetSnapshotParameter(galah::NodeDesc& node, const char* id, double value)
{
  for (galah::ParameterValue& parameter : node.parameters)
  {
    if (parameter.id == id)
    {
      parameter.value = value;
      return;
    }
  }

  node.parameters.push_back({id, value});
}

void SetLiveParameter(galah::RuntimeGraph& graph, int nodeIndex, const char* parameterId,
                      double value)
{
  const std::string path = "n" + std::to_string(nodeIndex) + "/" + parameterId;
  const int store = galah::FindParameterIndex(graph, path);

  if (store >= 0)
    graph.SetParameter(store, value);
}

void ApplyResultParameters(GraphDocument& document, galah::RuntimeGraph* liveGraph,
                           const galah::NodeCalibrationResult& result, int documentIndex)
{
  const std::uint64_t stableId = document.Description().nodes[static_cast<std::size_t>(
                                   documentIndex)]
                                   .id;
  document.SetParameter(stableId, "gain_db", result.gainDb);
  document.SetParameter(stableId, "measured_level_db", result.measuredDb);
  document.SetParameter(stableId, "measured_peak_db", result.peakDb);
  document.SetParameter(stableId, "gain_clamped", result.clamped ? 1.0 : 0.0);

  if (liveGraph == nullptr)
    return;

  const galah::GraphDesc& liveDescription = liveGraph->GetDescription();
  int liveIndex = -1;

  if (stableId != 0)
  {
    for (int index = 0; index < static_cast<int>(liveDescription.nodes.size()); ++index)
    {
      if (liveDescription.nodes[static_cast<std::size_t>(index)].id == stableId &&
          liveDescription.nodes[static_cast<std::size_t>(index)].typeId == "level_normalize")
      {
        liveIndex = index;
        break;
      }
    }
  }

  if (liveIndex < 0 && result.node >= 0 &&
      result.node < static_cast<int>(liveDescription.nodes.size()) &&
      liveDescription.nodes[static_cast<std::size_t>(result.node)].id == stableId)
    liveIndex = result.node;

  if (liveIndex < 0)
    return;

  SetLiveParameter(*liveGraph, liveIndex, "gain_db", result.gainDb);
  SetLiveParameter(*liveGraph, liveIndex, "measured_level_db", result.measuredDb);
  SetLiveParameter(*liveGraph, liveIndex, "measured_peak_db", result.peakDb);
  SetLiveParameter(*liveGraph, liveIndex, "gain_clamped", result.clamped ? 1.0 : 0.0);
}
} // namespace

CalibrationRunner::CalibrationRunner()
: mWorker([this]() { WorkerLoop(); })
{
}

CalibrationRunner::~CalibrationRunner()
{
  {
    const std::lock_guard<std::mutex> lock(mMutex);
    mStop = true;

    if (mCurrentCancel != nullptr)
      mCurrentCancel->store(true, std::memory_order_release);

    if (mPending != nullptr && mPending->cancel != nullptr)
      mPending->cancel->store(true, std::memory_order_release);

    mPending.reset();
    mCurrent.reset();
    mCurrentCancel.reset();
    mHasCompleted = false;
    mCompletedJob.reset();
  }

  mCondition.notify_all();

  if (mWorker.joinable())
    mWorker.join();
}

void CalibrationRunner::Start(std::uint64_t nodeStableId, galah::GraphDesc snapshot,
                              std::shared_ptr<const galah::RuntimeGraph> live,
                              galah::ProcessorRegistry registry, galah::ProcessSetup setup,
                              ValidateFunc validate, CompleteFunc onComplete)
{
  StartAt({}, nodeStableId, std::move(snapshot), std::move(live), std::move(registry), setup,
          std::move(validate), std::move(onComplete));
}

void CalibrationRunner::StartAt(std::vector<std::uint64_t> targetScope,
                                std::uint64_t nodeStableId, galah::GraphDesc snapshot,
                                std::shared_ptr<const galah::RuntimeGraph> live,
                                galah::ProcessorRegistry registry, galah::ProcessSetup setup,
                                ValidateFunc validate, CompleteFunc onComplete)
{
  auto job = std::make_shared<Job>();
  job->nodeStableId = nodeStableId;
  job->targetScope = std::move(targetScope);
  job->snapshot = std::move(snapshot);
  job->live = std::move(live);
  job->registry = std::move(registry);
  job->setup = setup;
  job->validate = std::move(validate);
  job->complete = std::move(onComplete);
  job->cancel = std::make_shared<std::atomic<bool>>(false);

  {
    const std::lock_guard<std::mutex> lock(mMutex);

    if (mCurrentCancel != nullptr)
      mCurrentCancel->store(true, std::memory_order_release);

    if (mPending != nullptr && mPending->cancel != nullptr)
      mPending->cancel->store(true, std::memory_order_release);

    mPending.reset();
    mHasCompleted = false;
    mCompletedJob.reset();
    mCompletedResult = galah::GraphCalibrationResult{};

    job->token = mNextToken++;
    mCurrent = job;
    mCurrentCancel = job->cancel;
    mPending = job;
  }

  mCondition.notify_one();
}

void CalibrationRunner::Cancel()
{
  {
    const std::lock_guard<std::mutex> lock(mMutex);

    if (mCurrentCancel != nullptr)
      mCurrentCancel->store(true, std::memory_order_release);

    if (mPending != nullptr && mPending->cancel != nullptr)
      mPending->cancel->store(true, std::memory_order_release);

    mPending.reset();
    mCurrent.reset();
    mCurrentCancel.reset();
    mHasCompleted = false;
    mCompletedJob.reset();
    mCompletedResult = galah::GraphCalibrationResult{};
  }

  mCondition.notify_all();
}

bool CalibrationRunner::Busy() const
{
  const std::lock_guard<std::mutex> lock(mMutex);
  return mCurrent != nullptr &&
         (mPending == mCurrent || mRunning == mCurrent ||
          (mHasCompleted && mCompletedJob == mCurrent));
}

std::uint64_t CalibrationRunner::ActiveNode() const
{
  const std::lock_guard<std::mutex> lock(mMutex);

  if (mCurrent == nullptr)
    return 0;

  if (!(mPending == mCurrent || mRunning == mCurrent ||
        (mHasCompleted && mCompletedJob == mCurrent)))
    return 0;

  return mCurrent->nodeStableId;
}

void CalibrationRunner::Poll()
{
  std::shared_ptr<Job> job;
  galah::GraphCalibrationResult result;

  {
    const std::lock_guard<std::mutex> lock(mMutex);

    if (!mHasCompleted || mCompletedJob == nullptr)
      return;

    if (mCompletedJob != mCurrent)
    {
      mHasCompleted = false;
      mCompletedJob.reset();
      mCompletedResult = galah::GraphCalibrationResult{};
      return;
    }

    job = std::move(mCompletedJob);
    result = std::move(mCompletedResult);
    mHasCompleted = false;
    mCompletedJob.reset();
    mCompletedResult = galah::GraphCalibrationResult{};
    mCurrent.reset();
    mCurrentCancel.reset();
  }

  CalibrationCompletion completion;
  completion.nodeStableId = job->nodeStableId;
  completion.targetScope = job->targetScope;
  completion.result = std::move(result);
  completion.stale = job->validate && !job->validate(completion.result);

  if (job->complete)
    job->complete(std::move(completion));
}

void CalibrationRunner::WorkerLoop()
{
  for (;;)
  {
    std::shared_ptr<Job> job;

    {
      std::unique_lock<std::mutex> lock(mMutex);
      mCondition.wait(lock, [this]() { return mStop || mPending != nullptr; });

      if (mStop)
        return;

      job = mPending;
      mPending.reset();
      mRunning = job;
    }

    galah::GraphCalibrationResult result;

    if (!job->cancel->load(std::memory_order_acquire))
    {
      const galah::RuntimeGraph* scoped = job->live->ScopedGraph(job->targetScope);

      if (scoped == nullptr)
      {
        galah::NodeCalibrationResult missing;
        missing.stableId = job->nodeStableId;
        missing.error = "calibration target no longer exists";
        result.nodes.push_back(std::move(missing));
      }
      else
      {
        const galah::GraphDesc snapshot =
          job->targetScope.empty() ? job->snapshot : scoped->CaptureState();
        result = galah::CalibrateGraph(snapshot, *scoped, job->registry, job->setup,
                                       [cancel = job->cancel]()
                                       { return cancel->load(std::memory_order_acquire); });
      }
    }

    {
      const std::lock_guard<std::mutex> lock(mMutex);

      if (mRunning == job)
        mRunning.reset();

      if (!mStop && !job->cancel->load(std::memory_order_acquire) && mCurrent == job)
      {
        mCompletedJob = job;
        mCompletedResult = std::move(result);
        mHasCompleted = true;
      }
    }
  }
}

std::vector<int> ConsistentCalibrationResults(
  const galah::GraphDesc& currentSnapshot, const galah::RuntimeGraph& currentLive,
  const galah::ProcessSetup& setup, const galah::GraphCalibrationResult& result,
  std::uint64_t requestedStableId)
{
  std::vector<int> allowed;

  if (requestedStableId != 0)
  {
    int targetIndex = -1;

    for (int index = 0; index < static_cast<int>(result.nodes.size()); ++index)
    {
      const galah::NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(index)];

      if (node.stableId == requestedStableId && node.Succeeded())
      {
        targetIndex = index;
        break;
      }
    }

    if (targetIndex < 0)
      return {};

    allowed.push_back(targetIndex);

    // Include nested normalizers whose fresh gains the target result used.
    bool added = true;

    while (added)
    {
      added = false;

      for (std::size_t position = 0; position < allowed.size(); ++position)
      {
        const galah::NodeCalibrationResult& node =
          result.nodes[static_cast<std::size_t>(allowed[position])];

        for (const std::uint64_t innerId : node.innerNormalizerIds)
        {
          if (innerId == 0)
            continue;

          const auto existing = std::find_if(
            allowed.begin(), allowed.end(), [&](int index)
            { return result.nodes[static_cast<std::size_t>(index)].stableId == innerId; });

          if (existing != allowed.end())
            continue;

          for (int index = 0; index < static_cast<int>(result.nodes.size()); ++index)
          {
            const galah::NodeCalibrationResult& candidate =
              result.nodes[static_cast<std::size_t>(index)];

            if (candidate.stableId == innerId && candidate.Succeeded())
            {
              allowed.push_back(index);
              added = true;
              break;
            }
          }
        }
      }
    }
  }
  else
  {
    for (int index = 0; index < static_cast<int>(result.nodes.size()); ++index)
    {
      if (result.nodes[static_cast<std::size_t>(index)].Succeeded())
        allowed.push_back(index);
    }
  }

  if (allowed.empty())
    return {};

  std::vector<int> accepted = allowed;

  while (!accepted.empty())
  {
    galah::GraphDesc candidate = currentSnapshot;

    for (const int index : accepted)
    {
      const galah::NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(index)];
      const int nodeIndex = FindSnapshotNodeIndex(candidate, node);

      if (nodeIndex >= 0)
        SetSnapshotParameter(candidate.nodes[static_cast<std::size_t>(nodeIndex)], "gain_db",
                             node.gainDb);
    }

    std::vector<int> next;

    for (const int index : accepted)
    {
      const galah::NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(index)];
      const int nodeIndex = FindSnapshotNodeIndex(candidate, node);

      if (nodeIndex < 0 || node.fingerprint == 0)
        continue;

      if (galah::ComputeCalibrationFingerprint(candidate, currentLive, nodeIndex, setup) ==
          node.fingerprint)
        next.push_back(index);
    }

    if (next.size() == accepted.size())
      break;

    accepted = std::move(next);
  }

  if (requestedStableId != 0)
  {
    const auto target = std::find_if(
      accepted.begin(), accepted.end(), [&](int index)
      { return result.nodes[static_cast<std::size_t>(index)].stableId == requestedStableId; });

    if (target == accepted.end())
      return {};
  }

  return accepted;
}

std::vector<int> ConsistentCalibrationResultsForScope(
  const galah::GraphDesc& currentSnapshot, const galah::RuntimeGraph& currentLive,
  const std::vector<std::uint64_t>& targetScope, const galah::ProcessSetup& setup,
  const galah::GraphCalibrationResult& result, std::uint64_t requestedStableId)
{
  if (targetScope.empty())
    return ConsistentCalibrationResults(currentSnapshot, currentLive, setup, result,
                                        requestedStableId);

  const galah::RuntimeGraph* scoped = currentLive.ScopedGraph(targetScope);

  if (scoped == nullptr)
    return {};

  const galah::GraphDesc childSnapshot = scoped->CaptureState();
  return ConsistentCalibrationResults(childSnapshot, *scoped, setup, result,
                                      requestedStableId);
}

CalibrationApplyReport ApplyCalibrationResults(
  GraphDocument& document, galah::RuntimeGraph* liveGraph,
  const galah::GraphCalibrationResult& result, const std::vector<int>& accepted,
  std::uint64_t requestedStableId)
{
  return ApplyCalibrationResultsForScope(document, liveGraph, {}, result, accepted,
                                         requestedStableId);
}

CalibrationApplyReport ApplyCalibrationResultsForScope(
  GraphDocument& document, galah::RuntimeGraph* liveGraph,
  const std::vector<std::uint64_t>& targetScope,
  const galah::GraphCalibrationResult& result, const std::vector<int>& accepted,
  std::uint64_t requestedStableId)
{
  CalibrationApplyReport report;
  report.nodeStableId = requestedStableId;

  const galah::NodeCalibrationResult* requested =
    requestedStableId != 0 ? result.FindByStableId(requestedStableId) : nullptr;

  if (requestedStableId != 0 && requested == nullptr)
  {
    report.stale = true;
    report.error = "calibration result does not contain the requested node";
    return report;
  }

  if (requested != nullptr && !requested->Succeeded())
  {
    report.error = requested->error;
    return report;
  }

  if (accepted.empty())
  {
    report.stale = true;
    return report;
  }

  if (targetScope.empty())
  {
    for (const int index : accepted)
    {
      if (index < 0 || index >= static_cast<int>(result.nodes.size()))
        continue;

      const galah::NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(index)];
      const int documentIndex = FindDocumentNodeIndex(document, node);

      if (documentIndex < 0)
      {
        report.stale = true;
        continue;
      }

      ApplyResultParameters(document, liveGraph, node, documentIndex);
      report.appliedNodes.push_back(node.stableId);

      if (requested == nullptr || &node == requested)
      {
        report.gainDb = node.gainDb;
        report.measuredDb = node.measuredDb;
        report.peakDb = node.peakDb;
        report.clamped = node.clamped;
      }
    }

    report.applied = !report.appliedNodes.empty();

    if (!report.applied)
      report.stale = true;

    return report;
  }

  if (liveGraph == nullptr)
  {
    report.stale = true;
    report.error = "nested calibration apply needs the live graph";
    return report;
  }

  const galah::RuntimeGraph* currentLive = liveGraph;
  const galah::GraphDesc* currentDescription = &liveGraph->GetDescription();
  int topSubgraphIndex = -1;
  std::string innerPrefix;

  for (std::size_t level = 0; level < targetScope.size(); ++level)
  {
    int found = -1;

    for (int index = 0; index < static_cast<int>(currentDescription->nodes.size()); ++index)
    {
      const galah::NodeDesc& node =
        currentDescription->nodes[static_cast<std::size_t>(index)];

      if (node.id == targetScope[level] && galah::IsSubgraphNodeType(node.typeId))
      {
        found = index;
        break;
      }
    }

    if (found < 0)
    {
      report.stale = true;
      report.error = "calibration target subgraph no longer exists";
      return report;
    }

    if (level == 0)
      topSubgraphIndex = found;
    else
      innerPrefix += "n" + std::to_string(found) + "/";

    const galah::RuntimeGraph* child = currentLive->ChildGraph(found);

    if (child == nullptr)
    {
      report.stale = true;
      report.error = "calibration target subgraph has no compiled child graph";
      return report;
    }

    currentLive = child;
    currentDescription = &currentLive->GetDescription();
  }

  const std::uint64_t topNodeId = targetScope.front();

  if (document.Node(topNodeId) == nullptr)
  {
    report.stale = true;
    report.error = "calibration target subgraph is not in the document";
    return report;
  }

  for (const int index : accepted)
  {
    if (index < 0 || index >= static_cast<int>(result.nodes.size()))
      continue;

    const galah::NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(index)];
    const int innerIndex = FindSnapshotNodeIndex(*currentDescription, node);

    if (innerIndex < 0)
    {
      report.stale = true;
      continue;
    }

    const std::string base = innerPrefix + "n" + std::to_string(innerIndex) + "/";
    document.SetParameter(topNodeId, base + "gain_db", node.gainDb);
    document.SetParameter(topNodeId, base + "measured_level_db", node.measuredDb);
    document.SetParameter(topNodeId, base + "measured_peak_db", node.peakDb);
    document.SetParameter(topNodeId, base + "gain_clamped", node.clamped ? 1.0 : 0.0);

    if (liveGraph != nullptr)
    {
      const std::string liveBase =
        "n" + std::to_string(topSubgraphIndex) + "/" + base;
      const auto setLive = [liveGraph, &liveBase](const char* parameterId, double value)
      {
        const int store =
          galah::FindParameterIndex(*liveGraph, liveBase + parameterId);

        if (store >= 0)
          liveGraph->SetParameter(store, value);
      };
      setLive("gain_db", node.gainDb);
      setLive("measured_level_db", node.measuredDb);
      setLive("measured_peak_db", node.peakDb);
      setLive("gain_clamped", node.clamped ? 1.0 : 0.0);
    }

    report.appliedNodes.push_back(node.stableId);

    if (requested == nullptr || &node == requested)
    {
      report.gainDb = node.gainDb;
      report.measuredDb = node.measuredDb;
      report.peakDb = node.peakDb;
      report.clamped = node.clamped;
    }
  }

  report.applied = !report.appliedNodes.empty();

  if (!report.applied)
    report.stale = true;

  return report;
}
} // namespace galah::iplug
