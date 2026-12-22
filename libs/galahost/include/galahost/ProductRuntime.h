#pragma once

#include <memory>
#include <string>
#include <vector>

#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include "galahiplug/GraphDocument.h"

namespace galah::host
{
/**
 * The runtime form of a product document: the editable document, the compiled
 * graph and the mapping from exposed parameters to the graph's parameter
 * store. One instance per plugin instance; the document is loaded once and the
 * graph is compiled on reset.
 */
class ProductRuntime
{
public:
  /** Parses a product document; keeps the current one on failure. */
  bool Load(const std::string& json, std::string& error);

  /** Replaces the document's graph from its graph JSON (state restore). The
   *  caller re-prepares afterwards. */
  bool RestoreGraph(const std::string& json, std::string& error);

  /**
   * Compiles and prepares the document's graph and resolves every exposed
   * parameter path. Reports compile, validation or unresolved-path errors.
   */
  bool Prepare(const ProcessorRegistry& registry, const ProcessSetup& setup,
               std::string& error);

  const iplug::GraphDocument& Document() const { return mDocument; }

  /** Exposed parameter and macro ids, in host parameter order. */
  const std::vector<std::string>& ParameterIds() const { return mParameterIds; }

  /** Store index for an exposed parameter id, or -1. */
  int StoreIndex(const std::string& exposedId) const;

  /** Writes a host parameter value (by host index) into the graph store. */
  void SetParameter(int hostIndex, double value);

  /** The prepared graph, null until Prepare() succeeds. */
  RuntimeGraph* Graph() const { return mGraph.get(); }

private:
  iplug::GraphDocument mDocument;
  std::unique_ptr<RuntimeGraph> mGraph;
  std::vector<std::string> mParameterIds;
  // Store index per exposed parameter, resolved in Prepare().
  std::vector<int> mStoreIndices;
};
} // namespace galah::host
