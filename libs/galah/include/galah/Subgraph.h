#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "galah/Graph.h"
#include "galah/ProcessorRegistry.h"

namespace galah
{
/** Loads a `.galahlab.json` document by path relative to the lab root. */
using LabDocumentLoader =
  std::function<bool(const std::string& relativePath, std::string& json, std::string& error)>;

/** Parses a `.galahlab.json` document into its graph description. */
using LabDocumentParser =
  std::function<bool(const std::string& json, GraphDesc& graph, std::string& error)>;

/**
 * How a registry resolves reusable subgraph/component nodes. `load` and
 * `parse` are supplied by the app (disk folder, studio archive, ...);
 * `makeBaseRegistry` rebuilds the app's normal processor registry for a nested
 * lab graph so the "subgraph" factory can be registered recursively.
 */
struct SubgraphLoader
{
  LabDocumentLoader load;
  LabDocumentParser parse;
  std::function<ProcessorRegistry()> makeBaseRegistry;
  /** Path of the lab file currently being compiled, relative to the lab root
   *  ("" for the main lab). */
  std::string currentPath;
  /** Active dependency chain, for cycle detection. */
  std::shared_ptr<std::vector<std::string>> stack;
};

/**
 * Normalizes a subgraph reference relative to the current lab's directory.
 * Paths are slash-separated, must stay relative to the lab root and may not
 * escape it.
 */
bool ResolveSubgraphPath(const std::string& currentPath, const std::string& reference,
                         std::string& resolved, std::string& error);

/**
 * Registers the `subgraph` node type on registry. A subgraph node loads and
 * compiles its referenced lab file as a nested RuntimeGraph processor, so its
 * ports, latency and nested parameter namespace come from the referenced graph.
 */
void RegisterSubgraph(ProcessorRegistry& registry, SubgraphLoader loader);

/**
 * Recursively checks every subgraph reference in graph (path, readability,
 * parse and dependency cycles) using loader's load/parse callbacks. Appends a
 * plain-language message per problem and returns true when there are none.
 */
bool ValidateSubgraphs(const GraphDesc& graph, const SubgraphLoader& loader,
                       std::vector<std::string>& errors);
} // namespace galah
