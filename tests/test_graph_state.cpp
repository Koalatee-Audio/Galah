#include "galah/GraphState.h"
#include "galah/Gain.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
galah::NodeDesc Node(const char* type, std::vector<galah::ParameterValue> parameters = {})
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
    graph.nodes = {Node("gain", {{"gain", 0.5}}),
                   Node("svf", {{"mode", 2.0}, {"frequency", 500.0}, {"q", 0.707}})};
    graph.nodes[0].id = 7;
    graph.nodes[1].id = 3;
    graph.nodes[1].state["ir"] = "cab.wav";
    graph.nodes[1].state["name"] = "Shared IR";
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
    CHECK_EQ(loaded.nodes[0].id, 7u);
    CHECK_EQ(loaded.nodes[1].id, 3u);
    CHECK_EQ(loaded.nodes[0].typeId, std::string("gain"));
    CHECK_EQ(loaded.nodes[0].parameters.size(), 1u);
    CHECK_EQ(loaded.nodes[0].parameters[0].value, 0.5);
    CHECK_EQ(loaded.nodes[1].typeId, std::string("svf"));
    CHECK_EQ(loaded.nodes[1].parameters.size(), 3u);
    CHECK_EQ(loaded.nodes[1].parameters[1].value, 500.0);
    CHECK_EQ(loaded.nodes[1].state.size(), 2u);
    CHECK_EQ(loaded.nodes[1].state.at("ir"), std::string("cab.wav"));
    CHECK_EQ(loaded.nodes[1].state.at("name"), std::string("Shared IR"));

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

  // Version 1 (positional parameters, no ids) is rejected with a clear
  // message: the project is pre-release and has no v1 documents.
  {
    std::vector<unsigned char> chunk = galah::SaveGraphState(galah::GraphDesc{});
    chunk[4] = 1;

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::UnknownVersion);
    CHECK(error.message.find("v1") != std::string::npos);
  }

  // Version 2 has no enabled flag: its nodes load as all-enabled.
  {
    std::vector<unsigned char> chunk = {'G', 'L', 'S', 'G'};

    const auto u32 = [&chunk](std::uint32_t value)
    {
      for (int shift = 0; shift < 32; shift += 8)
        chunk.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
    };
    const auto u64 = [&chunk](std::uint64_t value)
    {
      for (int shift = 0; shift < 64; shift += 8)
        chunk.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
    };
    const auto f64 = [&u64](double value)
    {
      std::uint64_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      u64(bits);
    };
    const auto text = [&u32, &chunk](const std::string& value)
    {
      u32(static_cast<std::uint32_t>(value.size()));
      chunk.insert(chunk.end(), value.begin(), value.end());
    };

    u32(2);   // version
    u32(1);   // one node
    u64(7);   // stable id
    text("gain");
    // No enabled flag in v2.
    u32(1);   // one parameter
    text("gain");
    f64(0.5);
    u32(0);   // no opaque state
    u32(0);   // no wires
    u32(0);   // no inputs
    u32(0);   // no outputs

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 1u);
    CHECK_EQ(loaded.nodes[0].id, 7u);
    CHECK(loaded.nodes[0].enabled);
    CHECK_EQ(loaded.nodes[0].parameters[0].value, 0.5);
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
                      [](const galah::NodeDesc&) { return std::make_unique<galah::LinearGainProcessor>(galah::ChannelLayout::Mono); });

    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", 0.5}})};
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
    CHECK_EQ(captured.nodes[0].parameters[0].value, 0.25);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(captured), loaded, error));
    CHECK_EQ(loaded.nodes[0].parameters[0].value, 0.25);
  }
}
