#include "galahhost/ProductRuntime.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphCalibration.h"
#include "galah/GraphJson.h"
#include "galah/Product.h"
#include "galah/Subgraph.h"

#include "galahhost/ArchiveResources.h"

namespace galah::host
{
namespace
{
/** Store index of a graph parameter path, or -1. */
int ParameterIndex(const RuntimeGraph& graph, const std::string& path)
{
  const std::vector<ParameterInfo>& parameters = graph.GetParameters();

  for (std::size_t index = 0; index < parameters.size(); ++index)
  {
    if (parameters[index].path == path)
      return static_cast<int>(index);
  }

  return -1;
}

double NodeParameterOr(const NodeDesc& node, const std::string& id, double fallback)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == id)
      return value.value;
  }

  return fallback;
}

int FindStableNode(const GraphDesc& graph, std::uint64_t stableId, const char* typeId)
{
  if (stableId == 0)
    return -1;

  for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
  {
    const NodeDesc& node = graph.nodes[static_cast<std::size_t>(index)];

    if (node.id == stableId && node.typeId == typeId)
      return index;
  }

  return -1;
}

void SetLiveParameter(RuntimeGraph& graph, int nodeIndex, const std::string& parameterId,
                      double value)
{
  if (nodeIndex < 0)
    return;

  const int store =
    ParameterIndex(graph, "n" + std::to_string(nodeIndex) + "/" + parameterId);

  if (store >= 0)
    graph.SetParameter(store, value);
}

void AppendGraphErrors(const CompileResult& compiled, std::string& error)
{
  error = "graph did not compile";

  for (const GraphError& graphError : compiled.errors)
    error += " | " + graphError.message;
}

SubgraphLoader MakeArchiveSubgraphLoader(const iplug::StudioProject& project,
                                        ProcessorRegistry base)
{
  SubgraphLoader loader;
  loader.load = [&project](const std::string& relativePath, std::string& json,
                           std::string& error)
  {
    const auto& labs = project.Labs();
    auto entry = labs.find(relativePath);

    if (entry == labs.end() && relativePath.rfind("labs/", 0) == 0)
      entry = labs.find(relativePath.substr(5));

    if (entry == labs.end())
    {
      error = "missing packaged subgraph " + relativePath;
      return false;
    }

    json.assign(entry->second.begin(), entry->second.end());
    return true;
  };
  loader.parse = [](const std::string& json, GraphDesc& graph, std::string& error)
  { return iplug::ParseLabDocumentGraph(json, graph, error); };
  loader.makeBaseRegistry = [base]() { return base; };
  loader.currentPath.clear();
  return loader;
}

void AppendLoadErrors(std::string& error, const std::vector<std::string>& loadErrors)
{
  for (const std::string& message : loadErrors)
  {
    if (!error.empty())
      error += " | ";

    error += message;
  }
}

/** Design-owned node state comes from the current product archive, not from
 *  host state/presets: bundled loader defaults and fixed model/IR paths.
 *  Loader `state["file"]` stays runtime state owned by the user's session. */
bool IsDesignOwnedStateKey(const std::string& typeId, const std::string& key)
{
  if (typeId == "nam_loader" || typeId == "ir_loader")
    return key == "default";

  if (typeId == "nam_model")
    return key == "model";

  if (typeId == "ir")
    return key == "ir";

  return false;
}

void StripDesignState(NodeDesc& node)
{
  for (auto it = node.state.begin(); it != node.state.end();)
  {
    if (IsDesignOwnedStateKey(node.typeId, it->first))
      it = node.state.erase(it);
    else
      ++it;
  }
}

void ApplyDesignStateToNode(NodeDesc& node,
                            const std::map<std::string, std::string>* designState)
{
  StripDesignState(node);

  if (designState == nullptr)
    return;

  for (const auto& [key, value] : *designState)
  {
    if (IsDesignOwnedStateKey(node.typeId, key))
      node.state[key] = value;
  }
}

void RequireValidSubgraphs(const iplug::StudioProject& project,
                           const ProcessorRegistry& base, std::string& error)
{
  const SubgraphLoader loader = MakeArchiveSubgraphLoader(project, base);
  std::vector<std::string> errors;
  ValidateSubgraphs(project.Graph().Description(), loader, errors);

  if (errors.empty())
    return;

  error = "subgraph: " + errors.front();

  for (std::size_t index = 1; index < errors.size(); ++index)
    error += " | " + errors[index];
}

/** Appends exposure, product metadata and UI binding problems. */
bool ValidateProject(const iplug::StudioProject& project,
                     const std::vector<ExposedParameter>& exposedParameters,
                     const RuntimeGraph* graph, std::string& error)
{
  std::vector<ProductError> productErrors;
  ValidateExposedParameters(project.Graph().Description(), graph, productErrors);
  ValidateExposedFiles(project.Graph().Description(), productErrors);
  ValidateExposedActions(project.Graph().Description(), productErrors);
  ValidateProductMetadata(project.Product(), productErrors);

  for (const ProductError& productError : productErrors)
    error += (error.empty() ? "" : " | ") + productError.message;

  const std::vector<ExposedFile> exposedFiles =
    DeriveExposedFiles(project.Graph().Description());
  const std::vector<ExposedAction> exposedActions =
    DeriveExposedActions(project.Graph().Description());
  std::vector<std::string> uiErrors;
  iplug::ValidateUi(project.Ui(), exposedParameters, exposedFiles, exposedActions, uiErrors);

  for (const std::string& uiError : uiErrors)
    error += (error.empty() ? "" : " | ") + uiError;

  return productErrors.empty() && uiErrors.empty();
}
} // namespace

void ProductRuntime::RefreshExposedView()
{
  mExposedParameters = mProject.Graph().ExposedParameters();
  mExposedFiles = galah::DeriveExposedFiles(mProject.Graph().Description());
  mExposedActions = galah::DeriveExposedActions(mProject.Graph().Description());
  mParameterIds.clear();

  // Host order: exposed inputs in exposed display order (displayOrder, node
  // index). Exposed outputs are display-only and have no host index.
  for (const ExposedParameter& parameter : mExposedParameters)
  {
    if (!HasFlag(parameter.flags, ParameterFlags::Output))
      mParameterIds.push_back(parameter.id);
  }
}

void ProductRuntime::SnapshotDesignState()
{
  mDesignState.clear();

  for (const NodeDesc& node : mProject.Graph().Description().nodes)
  {
    DesignNodeState design;
    design.typeId = node.typeId;

    for (const auto& [key, value] : node.state)
    {
      if (IsDesignOwnedStateKey(node.typeId, key))
        design.state.emplace(key, value);
    }

    mDesignState[node.id] = std::move(design);
  }
}

void ProductRuntime::ApplyDesignState(GraphDesc& graph) const
{
  for (NodeDesc& node : graph.nodes)
  {
    const auto it = mDesignState.find(node.id);
    const std::map<std::string, std::string>* designState = nullptr;

    if (it != mDesignState.end() && it->second.typeId == node.typeId)
      designState = &it->second.state;

    ApplyDesignStateToNode(node, designState);
  }
}

bool ProductRuntime::LoadArchive(const std::vector<unsigned char>& bytes, std::string& error)
{
  iplug::StudioProject loaded;

  if (!loaded.LoadArchive(bytes, error))
    return false;

  mCalibrationRunner.Cancel();
  mPendingCalibration = {};
  mHasPendingCalibration = false;
  mCurrentCalibrationAuto = false;
  mAutoCalibrationQueue.clear();
  mCalibrationFingerprints.clear();
  mProject = std::move(loaded);
  SnapshotDesignState();
  RefreshExposedView();
  return true;
}

bool ProductRuntime::LoadArchive(const unsigned char* data, std::size_t size, std::string& error)
{
  if (data == nullptr && size != 0)
  {
    error = "archive data is null";
    return false;
  }

  return LoadArchive(std::vector<unsigned char>(data, data + size), error);
}

bool ProductRuntime::RestoreGraph(const std::string& json, std::string& error)
{
  GraphDesc description;
  GraphStateError stateError;

  if (!LoadGraphJson(json, description, stateError))
  {
    error = stateError.message;
    return false;
  }

  mCalibrationRunner.Cancel();
  mPendingCalibration = {};
  mHasPendingCalibration = false;
  mAutoCalibrationQueue.clear();
  ApplyDesignState(description);
  mProject.Graph().ReplaceGraph(std::move(description));
  RefreshExposedView();
  return true;
}

void ProductRuntime::RestoreGraph(GraphDesc description)
{
  mCalibrationRunner.Cancel();
  mPendingCalibration = {};
  mHasPendingCalibration = false;
  mAutoCalibrationQueue.clear();
  ApplyDesignState(description);
  mProject.Graph().ReplaceGraph(std::move(description));
  RefreshExposedView();
}

GraphDesc ProductRuntime::CaptureGraph() const
{
  GraphDesc graph = mProject.Graph().Description();

  for (NodeDesc& node : graph.nodes)
    StripDesignState(node);

  return graph;
}

bool ProductRuntime::Prepare(const ProcessorRegistry& registry, const ProcessSetup& setup,
                             std::string& error, ChannelLayout inputLayout)
{
  error.clear();
  mCalibrationRunner.Cancel();
  mPendingCalibration = {};
  mHasPendingCalibration = false;
  mAutoCalibrationQueue.clear();
  RequireValidSubgraphs(mProject, registry, error);

  if (!error.empty())
    return false;

  std::vector<std::string> resourceErrors;
  ProcessorRegistry compileRegistry = registry;
  RegisterArchiveResourceLoaders(
    compileRegistry, mProject.Resources(),
    [&resourceErrors](const std::string& message) { resourceErrors.push_back(message); });
  RegisterSubgraph(compileRegistry, MakeArchiveSubgraphLoader(mProject, compileRegistry));
  GraphDesc graph = mProject.Graph().Description();

  for (GraphEndpoint& input : graph.inputs)
    input.layout = inputLayout;

  CompileResult compiled = Compile(graph, compileRegistry);

  if (!compiled.graph)
  {
    AppendGraphErrors(compiled, error);
    return false;
  }

  compiled.graph->Prepare(setup);

  // Keep playing on a stale parameter path, but report it: a document that no
  // longer matches its graph is a product bug, not an audio failure.
  bool valid = ValidateProject(mProject, mExposedParameters, compiled.graph.get(), error);

  if (!resourceErrors.empty())
  {
    AppendLoadErrors(error, resourceErrors);
    valid = false;
  }

  mStoreIndices.clear();
  mHostStoreIndices.clear();

  // Every exposed parameter keeps a store index (the UI can bind a meter to an
  // output one); only non-output entries get a host index.
  for (const ExposedParameter& parameter : mExposedParameters)
  {
    const int storeIndex = ParameterIndex(*compiled.graph, parameter.path);
    mStoreIndices.push_back(storeIndex);

    if (!HasFlag(parameter.flags, ParameterFlags::Output))
      mHostStoreIndices.push_back(storeIndex);
  }

  mRebuildRequested.store(false, std::memory_order_release);
  mHandoff.Publish(std::move(compiled.graph));
  mAutoCalibrationRegistry = registry;
  mAutoCalibrationSetup = setup;
  mAutoCalibrationInputLayout = inputLayout;
  DetectAutoCalibrationTargets();
  return valid;
}

bool ProductRuntime::Rebuild(const ProcessorRegistry& registry, const ProcessSetup& setup,
                             std::string& error, ChannelLayout inputLayout)
{
  error.clear();
  mRebuildRequested.store(false, std::memory_order_release);
  RuntimeGraph* previous = mHandoff.Active();

  // A rebuilt graph is prepared from the document: persist the RequiresPrepare
  // values first, because those are read in Prepare() and only live in the
  // store otherwise.
  if (previous != nullptr)
  {
    for (const ParameterInfo& info : previous->GetParameters())
    {
      if (!info.active || !HasFlag(info.desc.flags, ParameterFlags::RequiresPrepare))
        continue;

      const std::uint64_t nodeId = mProject.Graph().NodeIdAt(info.node);

      if (nodeId != 0)
        mProject.Graph().SetParameter(nodeId, info.desc.id, previous->GetParameter(info.index));
    }
  }

  RequireValidSubgraphs(mProject, registry, error);

  if (!error.empty())
    return false;

  std::vector<std::string> resourceErrors;
  ProcessorRegistry compileRegistry = registry;
  RegisterArchiveResourceLoaders(
    compileRegistry, mProject.Resources(),
    [&resourceErrors](const std::string& message) { resourceErrors.push_back(message); });
  RegisterSubgraph(compileRegistry, MakeArchiveSubgraphLoader(mProject, compileRegistry));
  GraphDesc graph = mProject.Graph().Description();

  for (GraphEndpoint& input : graph.inputs)
    input.layout = inputLayout;

  CompileResult compiled = Compile(graph, compileRegistry);

  if (!compiled.graph)
  {
    AppendGraphErrors(compiled, error);
    return false;
  }

  // Keep every live value: a rebuild must not reset the knobs to the document.
  // The namespace is stable (disabled nodes keep their entries), so the
  // host-to-store mapping does not change either.
  if (previous != nullptr)
  {
    for (const ParameterInfo& info : compiled.graph->GetParameters())
    {
      const int oldIndex = ParameterIndex(*previous, info.path);

      if (oldIndex >= 0)
        compiled.graph->SetParameter(info.index, previous->GetParameter(oldIndex));
    }
  }

  compiled.graph->Prepare(setup);

  bool valid = ValidateProject(mProject, mExposedParameters, compiled.graph.get(), error);

  if (!resourceErrors.empty())
  {
    AppendLoadErrors(error, resourceErrors);
    valid = false;
  }

  mHandoff.Publish(std::move(compiled.graph));
  mAutoCalibrationRegistry = registry;
  mAutoCalibrationSetup = setup;
  mAutoCalibrationInputLayout = inputLayout;
  DetectAutoCalibrationTargets();
  return valid;
}

bool ProductRuntime::CompileCalibrationGraph(
  const ProcessorRegistry& baseRegistry, const ProcessSetup& setup, ChannelLayout inputLayout,
  GraphDesc& snapshot, ProcessorRegistry& calibrateRegistry,
  std::shared_ptr<const RuntimeGraph>& live, std::string& error) const
{
  const RuntimeGraph* active = mHandoff.Active();

  if (active == nullptr)
  {
    error = "graph is not prepared";
    return false;
  }

  snapshot = active->CaptureState();

  for (GraphEndpoint& input : snapshot.inputs)
    input.layout = inputLayout;

  calibrateRegistry = baseRegistry;
  std::vector<std::string> resourceErrors;
  RegisterArchiveResourceLoaders(
    calibrateRegistry, mProject.Resources(),
    [&resourceErrors](const std::string& message) { resourceErrors.push_back(message); });
  SubgraphLoader subgraphLoader = MakeArchiveSubgraphLoader(mProject, calibrateRegistry);
  std::vector<std::string> subgraphErrors;

  if (!ValidateSubgraphs(snapshot, subgraphLoader, subgraphErrors))
  {
    error = subgraphErrors.empty() ? "subgraph error" : subgraphErrors.front();
    return false;
  }

  RegisterSubgraph(calibrateRegistry, std::move(subgraphLoader));
  CompileResult compiled = Compile(snapshot, calibrateRegistry);

  if (!compiled.graph)
  {
    AppendGraphErrors(compiled, error);
    return false;
  }

  compiled.graph->Prepare(setup);
  compiled.graph->Reset();
  live = std::shared_ptr<const RuntimeGraph>(std::move(compiled.graph));
  return true;
}

bool ProductRuntime::StartCalibrationInternal(std::vector<std::uint64_t> targetScope,
                                              std::uint64_t nodeStableId,
                                              const ProcessorRegistry& registry,
                                              const ProcessSetup& setup,
                                              ChannelLayout inputLayout, bool autoCalibration,
                                              std::string& error)
{
  bool exists = false;

  if (nodeStableId != 0)
  {
    if (targetScope.empty())
    {
      exists = FindStableNode(mProject.Graph().Description(), nodeStableId,
                              "level_normalize") >= 0;
    }
    else
    {
      const RuntimeGraph* active = mHandoff.Active();
      const RuntimeGraph* scoped =
        active != nullptr ? active->ScopedGraph(targetScope) : nullptr;

      if (scoped != nullptr)
        exists = FindStableNode(scoped->GetDescription(), nodeStableId, "level_normalize") >= 0;
    }
  }

  if (!exists)
  {
    error = "level_normalize node " + std::to_string(nodeStableId) + " does not exist";
    return false;
  }

  if (mRebuildRequested.load(std::memory_order_acquire))
  {
    error = "graph needs a rebuild before calibration";
    return false;
  }

  GraphDesc snapshot;
  ProcessorRegistry calibrateRegistry;
  std::shared_ptr<const RuntimeGraph> live;

  if (!CompileCalibrationGraph(registry, setup, inputLayout, snapshot, calibrateRegistry, live,
                               error))
    return false;

  mCurrentCalibrationAuto = autoCalibration;
  mCurrentCalibrationSetup = setup;
  mCalibrationRunner.StartAt(
    targetScope, nodeStableId, snapshot, std::move(live), std::move(calibrateRegistry), setup,
    [this, targetScope, nodeStableId, setup](const GraphCalibrationResult& result)
    {
      const RuntimeGraph* active = mHandoff.Active();

      if (active == nullptr)
        return false;

      const GraphDesc current = active->CaptureState();
      return !iplug::ConsistentCalibrationResultsForScope(
                current, *active, targetScope, setup, result, nodeStableId)
                .empty();
    },
    [this](iplug::CalibrationCompletion completion)
    {
      mPendingCalibration = std::move(completion);
      mHasPendingCalibration = true;
    });
  return true;
}

bool ProductRuntime::StartCalibration(std::uint64_t nodeStableId,
                                      const ProcessorRegistry& registry,
                                      const ProcessSetup& setup, ChannelLayout inputLayout,
                                      std::string& error)
{
  error.clear();
  return StartCalibrationInternal({}, nodeStableId, registry, setup, inputLayout, false, error);
}

bool ProductRuntime::StartExposedAction(const std::string& exposedActionId,
                                        const ProcessorRegistry& registry,
                                        const ProcessSetup& setup, ChannelLayout inputLayout,
                                        std::string& error)
{
  error.clear();
  const RuntimeGraph* active = mHandoff.Active();

  if (active == nullptr)
  {
    error = "graph is not prepared";
    return false;
  }

  galah::ExposedActionTarget target;
  std::string resolveError;

  if (!galah::ResolveExposedActionTarget(mProject.Graph().Description(), *active,
                                         exposedActionId, target, resolveError))
  {
    error = "exposed action \"" + exposedActionId + "\": " + resolveError;
    return false;
  }

  return StartCalibrationInternal(target.scope, target.nodeId, registry, setup, inputLayout,
                                  false, error);
}

void ProductRuntime::DetectAutoCalibrationTargets()
{
  mAutoCalibrationQueue.clear();

  const RuntimeGraph* active = mHandoff.Active();

  if (active == nullptr)
    return;

  const GraphDesc snapshot = active->CaptureState();

  for (int index = 0; index < static_cast<int>(snapshot.nodes.size()); ++index)
  {
    const NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

    if (node.typeId != "level_normalize" || node.id == 0)
      continue;

    if (!(NodeParameterOr(node, "auto_recalibrate", 0.0) >= 0.5))
      continue;

    const std::uint64_t fingerprint =
      ComputeCalibrationFingerprint(snapshot, *active, index, mAutoCalibrationSetup);

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(node.id);

    if (tracked == mCalibrationFingerprints.end() || tracked->second != fingerprint)
      mAutoCalibrationQueue.push_back(node.id);
  }
}

bool ProductRuntime::StartQueuedAutoCalibration()
{
  while (!mAutoCalibrationQueue.empty())
  {
    const std::uint64_t nodeStableId = mAutoCalibrationQueue.front();
    mAutoCalibrationQueue.erase(mAutoCalibrationQueue.begin());
    const RuntimeGraph* active = mHandoff.Active();

    if (active == nullptr)
      return false;

    const GraphDesc snapshot = active->CaptureState();
    const int index =
      FindStableNode(snapshot, nodeStableId, "level_normalize");

    if (index < 0)
      continue;

    const NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

    if (!(NodeParameterOr(node, "auto_recalibrate", 0.0) >= 0.5))
      continue;

    const std::uint64_t fingerprint =
      ComputeCalibrationFingerprint(snapshot, *active, index, mAutoCalibrationSetup);

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(nodeStableId);

    if (tracked != mCalibrationFingerprints.end() && tracked->second == fingerprint)
      continue;

    std::string error;

    if (StartCalibrationInternal({}, nodeStableId, mAutoCalibrationRegistry,
                                 mAutoCalibrationSetup, mAutoCalibrationInputLayout, true,
                                 error))
      return true;
  }

  return false;
}

std::uint64_t ProductRuntime::CalibrationFingerprint(std::uint64_t nodeStableId) const
{
  const auto it = mCalibrationFingerprints.find(nodeStableId);
  return it != mCalibrationFingerprints.end() ? it->second : 0;
}

void ProductRuntime::SyncExposedAfterCalibration(const GraphCalibrationResult& result,
                                                 const std::vector<int>& accepted,
                                                 CalibrationOutcome& outcome)
{
  RuntimeGraph* active = mHandoff.Active();

  if (active == nullptr)
    return;

  const GraphDesc document = mProject.Graph().Description();
  const GraphDesc& liveDescription = active->GetDescription();

  for (const int resultIndex : accepted)
  {
    if (resultIndex < 0 || resultIndex >= static_cast<int>(result.nodes.size()))
      continue;

    const NodeCalibrationResult& node = result.nodes[static_cast<std::size_t>(resultIndex)];
    const int documentNormalize =
      FindStableNode(document, node.stableId, "level_normalize");

    if (documentNormalize < 0)
      continue;

    const auto calibratedValue = [&node](const std::string& parameterId, double& value)
    {
      if (parameterId == "gain_db")
      {
        value = node.gainDb;
        return true;
      }

      if (parameterId == "measured_level_db")
      {
        value = node.measuredDb;
        return true;
      }

      if (parameterId == "measured_peak_db")
      {
        value = node.peakDb;
        return true;
      }

      if (parameterId == "gain_clamped")
      {
        value = node.clamped ? 1.0 : 0.0;
        return true;
      }

      return false;
    };

    for (const ControlWire& wire : document.controlWires)
    {
      // A direct exposed value driving gain_db must follow the calibration so
      // the next control pass does not overwrite it and the host parameter
      // shows the calibrated gain.
      if (wire.toNode == documentNormalize && wire.toParameter == "gain_db" &&
          wire.fromNode >= 0 && wire.fromNode < static_cast<int>(document.nodes.size()) &&
          wire.fromParameter == "value")
      {
        const NodeDesc& source = document.nodes[static_cast<std::size_t>(wire.fromNode)];

        if (source.typeId == "exposed_value" && source.id != 0 && !source.exposure.id.empty())
        {
          mProject.Graph().SetParameter(source.id, "value", node.gainDb);
          const int liveSource =
            FindStableNode(liveDescription, source.id, "exposed_value");
          SetLiveParameter(*active, liveSource, "value", node.gainDb);
          outcome.exposedUpdates.push_back({source.exposure.id, node.gainDb});
        }
      }

      // Display-only outputs wired from the normalize node update immediately
      // as well (meters/readouts poll the store on idle).
      if (wire.fromNode == documentNormalize &&
          wire.toNode >= 0 && wire.toNode < static_cast<int>(document.nodes.size()) &&
          wire.toParameter == "value")
      {
        double value = 0.0;

        if (!calibratedValue(wire.fromParameter, value))
          continue;

        const NodeDesc& destination = document.nodes[static_cast<std::size_t>(wire.toNode)];

        if (destination.typeId != "exposed_output" || destination.id == 0)
          continue;

        mProject.Graph().SetParameter(destination.id, "value", value);
        const int liveDestination =
          FindStableNode(liveDescription, destination.id, "exposed_output");
        SetLiveParameter(*active, liveDestination, "value", value);

        if (!destination.exposure.id.empty())
          outcome.exposedUpdates.push_back({destination.exposure.id, value});
      }
    }
  }
}

ProductRuntime::CalibrationOutcome ProductRuntime::FinishCalibration(
  const iplug::CalibrationCompletion& completion)
{
  CalibrationOutcome outcome;
  outcome.completed = true;
  outcome.nodeStableId = completion.nodeStableId;
  outcome.autoCalibration = mCurrentCalibrationAuto;
  mCurrentCalibrationAuto = false;

  const NodeCalibrationResult* target =
    completion.nodeStableId != 0 ? completion.result.FindByStableId(completion.nodeStableId)
                                 : nullptr;

  if (target != nullptr && !target->Succeeded())
  {
    outcome.error = target->error;
    return outcome;
  }

  if (completion.stale)
  {
    outcome.stale = true;
    outcome.error = "calibration stale: the graph changed";
    return outcome;
  }

  RuntimeGraph* active = mHandoff.Active();

  if (active == nullptr)
  {
    outcome.stale = true;
    outcome.error = "calibration stale: the graph is not prepared";
    return outcome;
  }

  const GraphDesc current = active->CaptureState();
  const std::vector<int> accepted = iplug::ConsistentCalibrationResultsForScope(
    current, *active, completion.targetScope, mCurrentCalibrationSetup, completion.result,
    completion.nodeStableId);

  if (accepted.empty())
  {
    outcome.stale = true;
    outcome.error = "calibration stale: the graph changed";
    return outcome;
  }

  const iplug::CalibrationApplyReport report = iplug::ApplyCalibrationResultsForScope(
    mProject.Graph(), active, completion.targetScope, completion.result, accepted,
    completion.nodeStableId);

  if (!report.applied)
  {
    outcome.stale = report.stale;
    outcome.error = report.error.empty() ? "calibration stale: the graph changed"
                                         : report.error;
    return outcome;
  }

  outcome.applied = true;
  outcome.gainDb = report.gainDb;
  outcome.measuredDb = report.measuredDb;
  outcome.peakDb = report.peakDb;
  outcome.clamped = report.clamped;
  outcome.appliedNodes = report.appliedNodes;

  for (const int index : accepted)
  {
    if (index < 0 || index >= static_cast<int>(completion.result.nodes.size()))
      continue;

    const NodeCalibrationResult& node =
      completion.result.nodes[static_cast<std::size_t>(index)];

    if (node.stableId != 0)
      mCalibrationFingerprints[node.stableId] = node.fingerprint;
  }

  SyncExposedAfterCalibration(completion.result, accepted, outcome);
  return outcome;
}

ProductRuntime::CalibrationOutcome ProductRuntime::PollCalibration()
{
  mCalibrationRunner.Poll();

  if (mHasPendingCalibration)
  {
    const iplug::CalibrationCompletion completion = std::move(mPendingCalibration);
    mPendingCalibration = {};
    mHasPendingCalibration = false;
    return FinishCalibration(completion);
  }

  if (!mCalibrationRunner.Busy())
    StartQueuedAutoCalibration();

  return {};
}

int ProductRuntime::StoreIndex(const std::string& exposedId) const
{
  for (std::size_t index = 0;
       index < mExposedParameters.size() && index < mStoreIndices.size(); ++index)
  {
    if (mExposedParameters[index].id == exposedId)
      return mStoreIndices[index];
  }

  return -1;
}

bool ProductRuntime::IsActive(const std::string& exposedId) const
{
  const RuntimeGraph* graph = mHandoff.Active();

  if (graph == nullptr)
    return true;

  for (const ExposedParameter& parameter : mExposedParameters)
  {
    if (parameter.id == exposedId)
      return IsParameterActive(*graph, parameter.path);
  }

  return false;
}

std::string ProductRuntime::ExposedFilePath(const std::string& exposedId) const
{
  for (const ExposedFile& file : mExposedFiles)
  {
    if (file.id == exposedId)
      return file.path;
  }

  return {};
}

bool ProductRuntime::SetExposedFile(const std::string& exposedId, const std::string& path)
{
  const std::vector<ExposedFile> files =
    galah::DeriveExposedFiles(mProject.Graph().Description());

  for (const ExposedFile& file : files)
  {
    if (file.id != exposedId)
      continue;

    if (file.targetNode < 0 || file.targetSlot.empty())
      return false;

    const std::uint64_t nodeId = mProject.Graph().NodeIdAt(file.targetNode);

    if (nodeId == 0)
      return false;

    if (!mProject.Graph().SetState(nodeId, file.targetSlot, path))
      return false;

    RefreshExposedView();
    RequestRebuild();
    return true;
  }

  return false;
}

void ProductRuntime::SetParameter(int hostIndex, double value)
{
  RuntimeGraph* graph = mHandoff.Active();

  if (graph == nullptr || hostIndex < 0)
    return;

  if (hostIndex >= static_cast<int>(mHostStoreIndices.size()))
    return;

  const int storeIndex = mHostStoreIndices[static_cast<std::size_t>(hostIndex)];

  if (storeIndex < 0)
    return;

  const ParameterInfo& info = graph->GetParameters()[static_cast<std::size_t>(storeIndex)];
  bool needsRebuild = HasFlag(info.desc.flags, ParameterFlags::RequiresPrepare) &&
                      graph->GetParameter(storeIndex) != value;

  // An exposed_value node usually drives its target through a control wire.
  // If the immediate target is a RequiresPrepare parameter, persist the new
  // value in the document and rebuild so Prepare() sees it on the first block
  // instead of waiting for the control pass to report a later rebuild.
  for (const ControlWire& wire : mProject.Graph().Description().controlWires)
  {
    if (wire.fromNode != info.node || wire.fromParameter != info.desc.id)
      continue;

    const std::string targetPath = "n" + std::to_string(wire.toNode) + "/" + wire.toParameter;
    const int targetIndex = ParameterIndex(*graph, targetPath);

    if (targetIndex < 0)
      continue;

    const ParameterInfo& target =
      graph->GetParameters()[static_cast<std::size_t>(targetIndex)];

    if (!HasFlag(target.desc.flags, ParameterFlags::RequiresPrepare))
      continue;

    if (graph->GetParameter(targetIndex) != value)
    {
      const std::uint64_t targetNodeId = mProject.Graph().NodeIdAt(wire.toNode);

      if (targetNodeId != 0)
      {
        mProject.Graph().SetParameter(targetNodeId, wire.toParameter, value);
        graph->SetParameter(targetIndex, value);
        needsRebuild = true;
      }
    }
  }

  if (needsRebuild)
    RequestRebuild();

  graph->SetParameter(storeIndex, value);
}
} // namespace galah::host
