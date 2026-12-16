#include "galah/Graph.h"

#include "test_harness.h"

namespace
{
bool HasError(const std::vector<galah::GraphError>& errors, galah::GraphErrorCode code)
{
  for (const galah::GraphError& error : errors)
  {
    if (error.code == code)
      return true;
  }

  return false;
}

galah::GraphDesc TwoNodeGraph()
{
  galah::GraphDesc graph;
  graph.nodes.resize(2);
  graph.nodes[0].typeId = "test.source";
  graph.nodes[1].typeId = "test.sink";
  return graph;
}
} // namespace

void RunGraphChecks()
{
  CHECK(galah::ValidateGraph(galah::GraphDesc{}).empty());

  // A plain chain is valid.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, 0, 1, 0});
    CHECK(galah::ValidateGraph(graph).empty());
  }

  // Fan-out to different input ports is valid.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, 0, 1, 0});
    graph.wires.push_back({0, 1, 1, 1});
    CHECK(galah::ValidateGraph(graph).empty());
  }

  // Wires must reference existing nodes.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({5, 0, 1, 0});
    CHECK(HasError(galah::ValidateGraph(graph), galah::GraphErrorCode::UnknownNode));
  }

  // Port indices must be non-negative.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, -1, 1, 0});
    CHECK(HasError(galah::ValidateGraph(graph), galah::GraphErrorCode::InvalidPort));
  }

  // One wire per input port: mixing is an explicit node.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, 0, 1, 0});
    graph.wires.push_back({0, 1, 1, 0});
    CHECK(HasError(galah::ValidateGraph(graph), galah::GraphErrorCode::DuplicateInput));
  }

  // Two-node cycle.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, 0, 1, 0});
    graph.wires.push_back({1, 0, 0, 0});
    CHECK(HasError(galah::ValidateGraph(graph), galah::GraphErrorCode::Cycle));
  }

  // Self connection is a cycle too.
  {
    galah::GraphDesc graph = TwoNodeGraph();
    graph.wires.push_back({0, 0, 0, 0});
    CHECK(HasError(galah::ValidateGraph(graph), galah::GraphErrorCode::Cycle));
  }
}
