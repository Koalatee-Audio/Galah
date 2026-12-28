#pragma once

#include <string>
#include <vector>

#include "galah/Graph.h"

namespace galah
{
/** Version of the graph state chunk written by SaveGraphState(). */
// Version 7 adds NodeDesc::subgraphPath for reusable subgraph/component nodes.
// Version 6 added the typed inline exposure config; pre-split versions are
// rejected with the split formats.
inline constexpr int kGraphStateVersion = 7;

/**
 * Serializes a graph description into the versioned binary graph chunk. Node
 * parameter values are whatever the description holds - call
 * RuntimeGraph::CaptureState() first to snapshot a running graph.
 *
 * Version 2 stores each node's stable id and named parameter values. Version 1
 * (positional parameters, no ids) is rejected: this project is pre-release and
 * has no v1 documents to migrate.
 */
std::vector<unsigned char> SaveGraphState(const GraphDesc& graph);

/** Why a graph state chunk could not be read. */
enum class GraphStateErrorCode
{
  Empty,
  UnknownVersion,
  Truncated,
  InvalidData,
};

struct GraphStateError
{
  GraphStateErrorCode code = GraphStateErrorCode::Empty;
  std::string message;
};

/**
 * Parses a chunk written by SaveGraphState(). The target is only replaced on
 * success. A newer version is rejected; an older one is migrated, never
 * reinterpreted.
 */
bool LoadGraphState(const std::vector<unsigned char>& chunk, GraphDesc& graph,
                    GraphStateError& error);
} // namespace galah
