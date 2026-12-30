#include "galahhost/ProductRuntime.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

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
  ValidateProductMetadata(project.Product(), productErrors);

  for (const ProductError& productError : productErrors)
    error += (error.empty() ? "" : " | ") + productError.message;

  const std::vector<ExposedFile> exposedFiles =
    DeriveExposedFiles(project.Graph().Description());
  std::vector<std::string> uiErrors;
  iplug::ValidateUi(project.Ui(), exposedParameters, exposedFiles, uiErrors);

  for (const std::string& uiError : uiErrors)
    error += (error.empty() ? "" : " | ") + uiError;

  return productErrors.empty() && uiErrors.empty();
}
} // namespace

void ProductRuntime::RefreshExposedView()
{
  mExposedParameters = mProject.Graph().ExposedParameters();
  mExposedFiles = galah::DeriveExposedFiles(mProject.Graph().Description());
  mParameterIds.clear();

  // Host order: exposed inputs in graph node order. Exposed outputs are
  // display-only and have no host index.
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

  ApplyDesignState(description);
  mProject.Graph().ReplaceGraph(std::move(description));
  RefreshExposedView();
  return true;
}

void ProductRuntime::RestoreGraph(GraphDesc description)
{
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
  return valid;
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
