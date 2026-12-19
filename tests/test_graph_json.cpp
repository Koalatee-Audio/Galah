#include "galah/GraphJson.h"

#include <string>
#include <vector>

#include "test_harness.h"

void RunGraphJsonChecks()
{
  // The whole description round-trips through JSON, ids and names included.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(2);
    graph.nodes[0].id = 5;
    graph.nodes[0].typeId = "gain";
    graph.nodes[0].parameters = {{"gain", 0.25}};
    graph.nodes[1].id = 9;
    graph.nodes[1].typeId = "svf";
    graph.nodes[1].parameters = {{"frequency", 500.0}, {"q", 0.707}};
    graph.nodes[1].state["ir"] = "cab.wav";
    graph.wires = {{0, 0, 1, 0}};
    graph.inputs = {{0, 0}};
    graph.outputs = {{1, 0}};

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(!json.empty());
    CHECK(json.find("\"gain\": 0.25") != std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK(error.message.empty());
    CHECK_EQ(loaded.nodes.size(), 2u);
    CHECK_EQ(loaded.nodes[0].id, 5u);
    CHECK_EQ(loaded.nodes[1].id, 9u);
    CHECK_EQ(loaded.nodes[1].typeId, std::string("svf"));
    CHECK_EQ(loaded.nodes[1].parameters.size(), 2u);
    CHECK_EQ(loaded.nodes[1].parameters[0].id, std::string("frequency"));
    CHECK_EQ(loaded.nodes[1].parameters[0].value, 500.0);
    CHECK_EQ(loaded.nodes[1].state.at("ir"), std::string("cab.wav"));
    CHECK_EQ(loaded.wires.size(), 1u);
    CHECK_EQ(loaded.wires[0].toPort, 0);
    CHECK_EQ(loaded.inputs.size(), 1u);
    CHECK_EQ(loaded.outputs.size(), 1u);
  }

  // An empty graph round-trips.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(galah::SaveGraphJson(galah::GraphDesc{}), loaded, error));
    CHECK(loaded.nodes.empty());
    CHECK(loaded.wires.empty());
    CHECK(loaded.inputs.empty());
    CHECK(loaded.outputs.empty());
  }

  // Malformed JSON is rejected and the target kept.
  {
    galah::GraphDesc loaded;
    loaded.nodes.resize(1);
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 2,", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
    CHECK_EQ(loaded.nodes.size(), 1u);
  }

  // A newer version is rejected, never reinterpreted.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 99, \"nodes\": []}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::UnknownVersion);
  }

  // A node without a type is invalid.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 2, \"nodes\": [{\"id\": 1}]}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // A parameter that is not a number is invalid.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson(
      "{\"version\": 2, \"nodes\": [{\"id\": 1, \"type\": \"gain\", "
      "\"parameters\": {\"gain\": \"loud\"}}]}",
      loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // A negative node index in a wire is structurally invalid later (Compile),
  // but the codec still rejects a wire that is not an object of ints.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson(
      "{\"version\": 2, \"nodes\": [], \"wires\": [{\"fromNode\": 0}]}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }
}
