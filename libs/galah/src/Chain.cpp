#include "galah/Chain.h"

#include <algorithm>
#include <utility>

namespace galah
{
GraphDesc MakeLinearChain(std::vector<NodeDesc> nodes, int numChannels)
{
  GraphDesc graph;
  graph.nodes = std::move(nodes);
  numChannels = std::max(numChannels, 0);

  const int nodeCount = static_cast<int>(graph.nodes.size());

  if (nodeCount == 0)
    return graph;

  for (int channel = 0; channel < numChannels; ++channel)
  {
    graph.inputs.push_back(GraphEndpoint{0, channel});
    graph.outputs.push_back(GraphEndpoint{nodeCount - 1, channel});
  }

  for (int node = 0; node + 1 < nodeCount; ++node)
  {
    for (int channel = 0; channel < numChannels; ++channel)
      graph.wires.push_back(Wire{node, channel, node + 1, channel});
  }

  return graph;
}
} // namespace galah
