#include "galahost/ProductRuntime.h"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphJson.h"
#include "galah/Product.h"

namespace galah::host
{
bool ProductRuntime::Load(const std::string& json, std::string& error)
{
  if (!mDocument.LoadDocumentJson(json, error))
    return false;

  mParameterIds.clear();

  for (const ExposedParameter& parameter : mDocument.Product().parameters)
    mParameterIds.push_back(parameter.id);

  // Host order: exposed parameters first, then macros.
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
    error = "graph did not compile";

    for (const GraphError& graphError : compiled.errors)
      error += " | " + graphError.message;

    return false;
  }

  compiled.graph->Prepare(setup);
  mGraph = std::move(compiled.graph);

  // Keep playing on a stale parameter path, but report it: a document that no
  // longer matches its graph is a product bug, not an audio failure.
  std::vector<ProductError> productErrors;

  if (!ValidateProduct(mDocument.Product(), mGraph.get(), productErrors))
  {
    for (const ProductError& productError : productErrors)
      error += (error.empty() ? "" : " | ") + productError.message;
  }

  const std::vector<ParameterInfo>& parameters = mGraph->GetParameters();
  const auto storeIndex = [&parameters](const std::string& path)
  {
    for (std::size_t index = 0; index < parameters.size(); ++index)
    {
      if (parameters[index].path == path)
        return static_cast<int>(index);
    }

    return -1;
  };

  mStoreIndices.clear();

  for (const ExposedParameter& parameter : mDocument.Product().parameters)
    mStoreIndices.push_back(storeIndex(parameter.path));

  return productErrors.empty();
}

int ProductRuntime::StoreIndex(const std::string& exposedId) const
{
  for (std::size_t index = 0; index < mParameterIds.size(); ++index)
  {
    if (mParameterIds[index] == exposedId && index < mStoreIndices.size())
      return mStoreIndices[index];
  }

  return -1;
}

void ProductRuntime::SetParameter(int hostIndex, double value)
{
  if (mGraph == nullptr || hostIndex < 0)
    return;

  const int exposedCount = static_cast<int>(mStoreIndices.size());

  if (hostIndex < exposedCount)
  {
    const int storeIndex = mStoreIndices[static_cast<std::size_t>(hostIndex)];

    if (storeIndex >= 0)
      mGraph->SetParameter(storeIndex, value);

    return;
  }

  // Host order after the exposed parameters: the macros.
  const int macroIndex = hostIndex - exposedCount;

  if (macroIndex < static_cast<int>(mDocument.Product().macros.size()))
    ApplyMacro(mDocument.Product().macros[static_cast<std::size_t>(macroIndex)], value,
               *mGraph);
}
} // namespace galah::host
