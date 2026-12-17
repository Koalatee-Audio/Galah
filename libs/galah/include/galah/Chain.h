#pragma once

#include <vector>

#include "galah/Graph.h"

namespace galah
{
/**
 * Describes a linear chain of processors: each node's output port p feeds the
 * next node's input port p for every p in [0, numChannels). The graph's
 * external inputs are the first node's input ports and its external outputs
 * the last node's output ports.
 *
 * Nodes with fewer ports than numChannels are rejected by Compile(); extra
 * inputs of a later node stay unconnected and read as silence. An empty node
 * list gives an empty graph.
 */
GraphDesc MakeLinearChain(std::vector<NodeDesc> nodes, int numChannels = 1);
} // namespace galah
