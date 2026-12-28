#pragma once

#include <string>
#include <string_view>

#include "galah/Graph.h"
#include "galah/GraphState.h"

namespace galah
{
/**
 * Serializes a graph description as versioned JSON. It carries the same model
 * as the binary chunk (stable node ids, named parameter values, wires and
 * endpoints) and is meant for the graph editor and hand edits, not as the
 * product state format.
 */
std::string SaveGraphJson(const GraphDesc& graph);

/**
 * Parses JSON written by SaveGraphJson(). The target is only replaced on
 * success; malformed documents, a newer version and invalid fields are
 * reported through error.
 */
bool LoadGraphJson(std::string_view json, GraphDesc& graph, GraphStateError& error);
} // namespace galah
