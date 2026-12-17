#include "galah/GraphState.h"
#include "galah/GainProcessor.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
galah::NodeDesc Node(const char* type, std::vector<double> parameters = {})
{
  galah::NodeDesc node;
  node.typeId = type;
  node.parameters = std::move(parameters);
  return node;
}
} // namespace

void RunGraphStateChecks()
{
  // The whole description round-trips.
  {
    galah::GraphDesc graph;
    graph.nodes = {Node("gain", {0.5}), Node("svf", {2.0, 500.0, 0.707})};
    graph.wires = {{0, 0, 1, 2}};
    graph.inputs = {{0, 0}};
    graph.outputs = {{1, 0}};

    const std::vector<unsigned char> chunk = galah::SaveGraphState(graph);
    CHECK(!chunk.empty());

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.message.empty());

    CHECK_EQ(loaded.nodes.size(), 2u);
    CHECK_EQ(loaded.nodes[0].typeId, std::string("gain"));
    CHECK_EQ(loaded.nodes[0].parameters.size(), 1u);
    CHECK_EQ(loaded.nodes[0].parameters[0], 0.5);
    CHECK_EQ(loaded.nodes[1].typeId, std::string("svf"));
    CHECK_EQ(loaded.nodes[1].parameters.size(), 3u);
    CHECK_EQ(loaded.nodes[1].parameters[1], 500.0);

    CHECK_EQ(loaded.wires.size(), 1u);
    CHECK_EQ(loaded.wires[0].fromNode, 0);
    CHECK_EQ(loaded.wires[0].toNode, 1);
    CHECK_EQ(loaded.wires[0].toPort, 2);

    CHECK_EQ(loaded.inputs.size(), 1u);
    CHECK_EQ(loaded.inputs[0].node, 0);
    CHECK_EQ(loaded.outputs.size(), 1u);
    CHECK_EQ(loaded.outputs[0].node, 1);
  }

  // An empty graph round-trips too.
  {
    galah::GraphDesc loaded;
    loaded.nodes = {Node("gain")};
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(galah::GraphDesc{}), loaded, error));
    CHECK(loaded.nodes.empty());
    CHECK(loaded.wires.empty());
    CHECK(loaded.inputs.empty());
    CHECK(loaded.outputs.empty());
  }

  // A newer version is rejected, never reinterpreted, and the target is kept.
  {
    std::vector<unsigned char> chunk = galah::SaveGraphState(galah::GraphDesc{});
    chunk[4] = static_cast<unsigned char>(galah::kGraphStateVersion + 1); // little-endian version

    galah::GraphDesc loaded;
    loaded.nodes = {Node("gain")};
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::UnknownVersion);
    CHECK_EQ(loaded.nodes.size(), 1u);
  }

  // A truncated chunk is rejected without touching the target.
  {
    std::vector<unsigned char> chunk = galah::SaveGraphState(galah::GraphDesc{});
    galah::GraphDesc graph;
    graph.nodes = {Node("gain")};
    chunk.resize(chunk.size() - 2);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::Truncated);
  }

  // Foreign bytes are rejected.
  {
    std::vector<unsigned char> chunk = galah::SaveGraphState(galah::GraphDesc{});
    chunk[0] = 'X';

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // CaptureState writes the live parameter values back into the description,
  // so saving a running graph keeps what the user heard.
  {
    galah::ProcessorRegistry registry;
    registry.Register("gain",
                      [](const galah::NodeDesc&) { return std::make_unique<galah::GainProcessor>(galah::ChannelLayout::Mono); });

    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {0.5})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    result.graph->Prepare({48000.0, 8});
    result.graph->SetParameter(0, 0.25);

    const galah::GraphDesc captured = result.graph->CaptureState();
    CHECK_EQ(captured.nodes.size(), 1u);
    CHECK_EQ(captured.nodes[0].parameters.size(), 1u);
    CHECK_EQ(captured.nodes[0].parameters[0], 0.25);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(captured), loaded, error));
    CHECK_EQ(loaded.nodes[0].parameters[0], 0.25);
  }
}
