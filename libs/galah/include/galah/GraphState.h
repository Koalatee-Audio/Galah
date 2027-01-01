#pragma once

#include <string>
#include <vector>

#include "galah/Graph.h"

namespace galah
{
/** Version of the graph state chunk written by SaveGraphState(). */
// Version 13 adds NodeDesc::displayOrder for exposed-node display ordering;
// older versions upgrade by assigning sequential orders over exposed nodes in
// node order (preserving their previous order). Version 12 added
// NodeDesc::actionExposure and GraphDesc::actionWires for explicit
// exposed_action nodes and action slots. Version 11 removed the duplicate
// exposure/file name fields (legacy names copy into empty node names).
// Version 10 adds NodeDesc::name (optional display label). Version 9 stops
// persisting each external input's channel layout: the host (or the GalahLab
// test toggle) supplies it at compile time. Version 8 added
// NodeDesc::fileExposure and GraphDesc::fileWires for explicit exposed_file
// nodes driving loader file slots; version 7 added NodeDesc::subgraphPath;
// version 6 added inline exposure. Versions 7-12 are still readable, with
// their stored input layouts discarded and older fields migrated.
inline constexpr int kGraphStateVersion = 13;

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
