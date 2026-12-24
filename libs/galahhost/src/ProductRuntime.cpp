#include "galahhost/ProductRuntime.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphJson.h"
#include "galah/Product.h"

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

/** Appends product and UI binding problems; true when the document is clean. */
bool ValidateDocument(const iplug::GraphDocument& document, const RuntimeGraph* graph,
                      std::string& error)
{
  std::vector<ProductError> productErrors;
  ValidateProduct(document.Product(), graph, productErrors);

  for (const ProductError& productError : productErrors)
    error += (error.empty() ? "" : " | ") + productError.message;

  std::vector<std::string> uiErrors;
  iplug::ValidateUi(document.Ui(), document.Product(), uiErrors);

  for (const std::string& uiError : uiErrors)
    error += (error.empty() ? "" : " | ") + uiError;

  return productErrors.empty() && uiErrors.empty();
}
} // namespace

bool ProductRuntime::Load(const std::string& json, std::string& error)
{
  if (!mDocument.LoadDocumentJson(json, error))
    return false;

  mParameterIds.clear();

  // Host order: registered exposed parameters first (output-only meter levels
  // are display-only and have no host index), then macros.
  for (const ExposedParameter& parameter : mDocument.Product().parameters)
  {
    if (!HasFlag(parameter.flags, ParameterFlags::Output))
      mParameterIds.push_back(parameter.id);
  }

  for (const Macro& macro : mDocument.Product().macros)
    mParameterIds.push_back(macro.id);

  return true;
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

  mDocument.ReplaceGraph(std::move(description));
  return true;
}

bool ProductRuntime::Prepare(const ProcessorRegistry& registry, const ProcessSetup& setup,
                             std::string& error)
{
  error.clear();
  CompileResult compiled = Compile(mDocument.Description(), registry);

  if (!compiled.graph)
  {
    AppendGraphErrors(compiled, error);
    return false;
  }

  compiled.graph->Prepare(setup);

  // Keep playing on a stale parameter path, but report it: a document that no
  // longer matches its graph is a product bug, not an audio failure.
  const bool valid = ValidateDocument(mDocument, compiled.graph.get(), error);

  mStoreIndices.clear();
  mHostStoreIndices.clear();

  // Every exposed parameter keeps a store index (the UI can bind a meter to an
  // output one); only non-output entries get a host index.
  for (const ExposedParameter& parameter : mDocument.Product().parameters)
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
                             std::string& error)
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

      const std::uint64_t nodeId = mDocument.NodeIdAt(info.node);

      if (nodeId != 0)
        mDocument.SetParameter(nodeId, info.desc.id, previous->GetParameter(info.index));
    }
  }

  CompileResult compiled = Compile(mDocument.Description(), registry);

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

  const bool valid = ValidateDocument(mDocument, compiled.graph.get(), error);

  mHandoff.Publish(std::move(compiled.graph));
  return valid;
}

int ProductRuntime::StoreIndex(const std::string& exposedId) const
{
  const std::vector<ExposedParameter>& parameters = mDocument.Product().parameters;

  for (std::size_t index = 0; index < parameters.size() && index < mStoreIndices.size(); ++index)
  {
    if (parameters[index].id == exposedId)
      return mStoreIndices[index];
  }

  return -1;
}

void ProductRuntime::SetParameter(int hostIndex, double value)
{
  RuntimeGraph* graph = mHandoff.Active();

  if (graph == nullptr || hostIndex < 0)
    return;

  const int exposedCount = static_cast<int>(mHostStoreIndices.size());

  if (hostIndex < exposedCount)
  {
    const int storeIndex = mHostStoreIndices[static_cast<std::size_t>(hostIndex)];

    if (storeIndex < 0)
      return;

    const ParameterInfo& info = graph->GetParameters()[static_cast<std::size_t>(storeIndex)];

    if (HasFlag(info.desc.flags, ParameterFlags::RequiresPrepare) &&
        graph->GetParameter(storeIndex) != value)
      RequestRebuild();

    graph->SetParameter(storeIndex, value);
    return;
  }

  // Host order after the exposed parameters: the macros.
  const int macroIndex = hostIndex - exposedCount;

  if (macroIndex < static_cast<int>(mDocument.Product().macros.size()))
  {
    if (ApplyMacro(mDocument.Product().macros[static_cast<std::size_t>(macroIndex)], value,
                   *graph))
      RequestRebuild();
  }
}
} // namespace galah::host
