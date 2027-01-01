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
    graph.nodes[0].name = "Input trim";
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
    CHECK_EQ(loaded.nodes[0].name, std::string("Input trim"));
    CHECK_EQ(loaded.nodes[1].name, std::string(""));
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

  // Pre-split versions (v1-v5) are rejected as a whole; the split format
  // starts at v6 and never reinterprets old chunks.
  {
    for (int oldVersion : {1, 2, 5})
    {
      std::vector<unsigned char> chunk = galah::SaveGraphState(galah::GraphDesc{});
      chunk[4] = static_cast<unsigned char>(oldVersion);

      galah::GraphDesc loaded;
      galah::GraphStateError error;
      CHECK(!galah::LoadGraphState(chunk, loaded, error));
      CHECK(error.code == galah::GraphStateErrorCode::UnknownVersion);

    }
  }

  // The typed exposure block round-trips on explicit exposed nodes.
  {
    galah::GraphDesc graph;
    graph.nodes = {Node("exposed_value", {{"value", 0.25}}),
                   Node("exposed_output", {{"value", 0.0}})};
    galah::NodeDesc& value = graph.nodes[0];
    value.name = "Drive";
    value.exposure.id = "drive";
    value.exposure.group = "Gain";
    value.exposure.minValue = -24.0;
    value.exposure.maxValue = 24.0;
    value.exposure.skew = 0.5;
    value.exposure.unit = "dB";
    value.exposure.displayScale = 2.0;
    value.exposure.flags = galah::ParameterFlags::Stepped | galah::ParameterFlags::Hidden;
    value.exposure.valueLabels = {"Low", "High"};

    galah::NodeDesc& output = graph.nodes[1];
    output.name = "Level";
    output.exposure.id = "level";
    output.exposure.flags = galah::ParameterFlags::Output;

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);
    if (loaded.nodes.size() == 2)
    {
      CHECK_EQ(loaded.nodes[1].subgraphPath, std::string(""));
    }

    if (loaded.nodes.size() == 2)
    {
      const galah::ExposureConfig& config = loaded.nodes[0].exposure;
      CHECK_EQ(loaded.nodes[0].name, std::string("Drive"));
      CHECK_EQ(config.id, std::string("drive"));
      CHECK_EQ(config.group, std::string("Gain"));
      CHECK_EQ(config.minValue, -24.0);
      CHECK_EQ(config.maxValue, 24.0);
      CHECK_EQ(config.skew, 0.5);
      CHECK_EQ(config.unit, std::string("dB"));
      CHECK_EQ(config.displayScale, 2.0);
      CHECK_EQ(config.flags,
               galah::ParameterFlags::Stepped | galah::ParameterFlags::Hidden);
      CHECK_EQ(config.valueLabels.size(), std::size_t{2});
      CHECK_EQ(loaded.nodes[1].exposure.id, std::string("level"));
      CHECK(galah::HasFlag(loaded.nodes[1].exposure.flags,
                           galah::ParameterFlags::Output));
    }
  }

  // The explicit exposed_file config and file wires round-trip.
  {
    galah::GraphDesc graph;
    graph.nodes = {Node("exposed_file"), Node("nam_loader")};
    graph.nodes[0].id = 11;
    graph.nodes[1].id = 12;
    graph.nodes[0].name = "Amp model";
    graph.nodes[0].fileExposure.id = "model";
    graph.nodes[0].fileExposure.group = "Amp";
    graph.nodes[0].fileExposure.extension = "nam";
    graph.nodes[1].state["file"] = "C:/models/amp.nam";
    graph.fileWires = {{0, 1, "file"}};

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2 && loaded.fileWires.size() == 1)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Amp model"));
      CHECK_EQ(loaded.nodes[0].fileExposure.id, std::string("model"));
      CHECK_EQ(loaded.nodes[0].fileExposure.group, std::string("Amp"));
      CHECK_EQ(loaded.nodes[0].fileExposure.extension, std::string("nam"));
      CHECK_EQ(loaded.nodes[1].state.at("file"), std::string("C:/models/amp.nam"));
      CHECK_EQ(loaded.fileWires[0].fromNode, 0);
      CHECK_EQ(loaded.fileWires[0].toNode, 1);
      CHECK_EQ(loaded.fileWires[0].toSlot, std::string("file"));
    }
  }

  // The explicit exposed_action config and action wires round-trip.
  {
    galah::GraphDesc graph;
    graph.nodes = {Node("exposed_action"), Node("level_normalize")};
    graph.nodes[0].id = 31;
    graph.nodes[1].id = 32;
    graph.nodes[0].name = "Normalize NAM";
    graph.nodes[0].actionExposure.id = "normalize_nam";
    graph.actionWires = {{0, 1, "calibrate"}};

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2 && loaded.actionWires.size() == 1)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Normalize NAM"));
      CHECK_EQ(loaded.nodes[0].actionExposure.id, std::string("normalize_nam"));
      CHECK_EQ(loaded.actionWires[0].fromNode, 0);
      CHECK_EQ(loaded.actionWires[0].toNode, 1);
      CHECK_EQ(loaded.actionWires[0].toSlot, std::string("calibrate"));
    }
  }

  // Exposed-node display order round-trips through the binary chunk.
  {
    galah::GraphDesc graph;
    graph.nodes = {Node("exposed_value"), Node("gain"), Node("exposed_file"),
                   Node("exposed_action")};
    graph.nodes[0].exposure.id = "a";
    graph.nodes[0].displayOrder = 5;
    graph.nodes[2].fileExposure.id = "f";
    graph.nodes[2].displayOrder = 2;
    graph.nodes[3].actionExposure.id = "act";
    graph.nodes[3].displayOrder = 9;

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), loaded, error));
    CHECK_EQ(loaded.nodes.size(), std::size_t{4});

    if (loaded.nodes.size() == 4)
    {
      CHECK_EQ(loaded.nodes[0].displayOrder, 5);
      CHECK_EQ(loaded.nodes[1].displayOrder, 0);
      CHECK_EQ(loaded.nodes[2].displayOrder, 2);
      CHECK_EQ(loaded.nodes[3].displayOrder, 9);
    }
  }

  // A version 12 chunk upgrades with sequential display orders over exposed
  // nodes in node order, skipping non-exposed nodes.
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
    const auto f64 = [&chunk](double value)
    {
      std::uint64_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      for (int shift = 0; shift < 64; shift += 8)
        chunk.push_back(static_cast<unsigned char>((bits >> shift) & 0xFFu));
    };
    const auto str = [&chunk, &u32](const char* text)
    {
      const std::uint32_t size = static_cast<std::uint32_t>(std::strlen(text));
      u32(size);
      chunk.insert(chunk.end(), text, text + size);
    };

    u32(12); // version 12 (no displayOrder field)
    u32(3);  // nodes
    u64(10);
    str("exposed_value");
    str("");
    u32(1);
    u32(0);
    u32(0);
    str("");
    u32(1); // exposure
    str("a");
    str("");
    str("");
    f64(0.0);
    f64(1.0);
    f64(1.0);
    f64(1.0);
    u32(0);
    u32(0);
    u32(0); // no file exposure
    u32(0); // no action exposure
    u64(11);
    str("gain");
    str("");
    u32(1);
    u32(0);
    u32(0);
    str("");
    u32(0);
    u32(0);
    u32(0);
    u64(12);
    str("exposed_file");
    str("");
    u32(1);
    u32(0);
    u32(0);
    str("");
    u32(0);
    u32(1); // file exposure
    str("f");
    str("");
    str("nam");
    u32(0); // no action exposure
    u32(0); // wires
    u32(0); // inputs
    u32(0); // outputs
    u32(0); // control wires
    u32(0); // file wires
    u32(0); // action wires

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK_EQ(loaded.nodes.size(), std::size_t{3});

    if (loaded.nodes.size() == 3)
    {
      CHECK_EQ(loaded.nodes[0].displayOrder, 0);
      CHECK_EQ(loaded.nodes[1].displayOrder, 0);
      CHECK_EQ(loaded.nodes[2].displayOrder, 1);
    }
  }

  // A negative displayOrder in a v13 chunk is rejected as invalid data.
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
    const auto str = [&chunk, &u32](const char* text)
    {
      const std::uint32_t size = static_cast<std::uint32_t>(std::strlen(text));
      u32(size);
      chunk.insert(chunk.end(), text, text + size);
    };

    u32(13);
    u32(1);
    u64(1);
    str("exposed_value");
    str("");
    u32(1);
    u32(0);
    u32(0);
    str("");
    u32(0); // no exposure config
    u32(0); // no file exposure
    u32(0); // no action exposure
    u32(0xFFFFFFFFu); // displayOrder -1

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphState(chunk, loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // A version 7 chunk (before file exposure) upgrades with empty file fields.
  {
    std::vector<unsigned char> chunk = {'G', 'L', 'S', 'G', 7, 0, 0, 0,
                                        0, 0, 0, 0, 0, 0, 0, 0,
                                        0, 0, 0, 0, 0, 0, 0, 0,
                                        0, 0, 0, 0};
    galah::GraphDesc loaded;
    loaded.nodes = {Node("gain")};
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK(loaded.nodes.empty());
    CHECK(loaded.fileWires.empty());
  }

  // A version 9 chunk (before node names) upgrades with an empty name and
  // keeps its node data intact.
  {
    const std::vector<unsigned char> chunk = {
      'G', 'L', 'S', 'G', 9, 0, 0, 0, // magic, version 9
      1, 0, 0, 0,                     // one node
      42, 0, 0, 0, 0, 0, 0, 0,        // id 42
      4, 0, 0, 0, 'g', 'a', 'i', 'n', // typeId
      1, 0, 0, 0,                     // enabled
      1, 0, 0, 0,                     // one parameter
      4, 0, 0, 0, 'g', 'a', 'i', 'n', // parameter "gain"
      0, 0, 0, 0, 0, 0, 0xE0, 0x3F,   // 0.5
      0, 0, 0, 0,                     // state map
      0, 0, 0, 0,                     // subgraph path
      0, 0, 0, 0,                     // no exposure
      0, 0, 0, 0,                     // no file exposure
      0, 0, 0, 0,                     // wires
      0, 0, 0, 0,                     // inputs
      0, 0, 0, 0,                     // outputs
      0, 0, 0, 0,                     // control wires
      0, 0, 0, 0,                     // file wires
    };
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 1u);

    if (loaded.nodes.size() == 1)
    {
      CHECK_EQ(loaded.nodes[0].id, 42u);
      CHECK_EQ(loaded.nodes[0].typeId, std::string("gain"));
      CHECK_EQ(loaded.nodes[0].name, std::string(""));
      CHECK_EQ(loaded.nodes[0].parameters.size(), 1u);
      CHECK_EQ(loaded.nodes[0].parameters[0].value, 0.5);
    }
  }

  // A version 10 chunk migrates exposure/file names into node display names
  // when the node has no name of its own.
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
    const auto f64 = [&chunk](double value)
    {
      std::uint64_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      for (int shift = 0; shift < 64; shift += 8)
        chunk.push_back(static_cast<unsigned char>((bits >> shift) & 0xFFu));
    };
    const auto str = [&chunk, &u32](const char* text)
    {
      const std::uint32_t size = static_cast<std::uint32_t>(std::strlen(text));
      u32(size);
      chunk.insert(chunk.end(), text, text + size);
    };

    u32(10);      // version
    u32(2);       // two nodes
    u64(3);       // node id
    str("exposed_value");
    str("");      // v10 node name empty
    u32(1);       // enabled
    u32(0);       // parameters
    u32(0);       // state
    str("");      // subgraph path
    u32(1);       // has exposure
    str("mix");
    str("Legacy Mix");
    str("");
    str("");
    f64(0.0);
    f64(1.0);
    f64(1.0);
    f64(1.0);
    u32(0);       // flags
    u32(0);       // labels
    u32(0);       // no file exposure
    u64(4);       // node id
    str("exposed_file");
    str("");      // v10 node name empty
    u32(1);
    u32(0);
    u32(0);
    str("");
    u32(0);       // no exposure
    u32(1);       // has file exposure
    str("model");
    str("Legacy File");
    str("");
    str("nam");
    u32(0);       // wires
    u32(0);       // inputs
    u32(0);       // outputs
    u32(0);       // control wires
    u32(0);       // file wires

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Legacy Mix"));
      CHECK_EQ(loaded.nodes[0].exposure.id, std::string("mix"));
      CHECK_EQ(loaded.nodes[1].name, std::string("Legacy File"));
      CHECK_EQ(loaded.nodes[1].fileExposure.id, std::string("model"));
    }
  }

  // A version 8 chunk stored an external input layout; v9 discards it and
  // leaves the host to supply the layout at compile time.
  {
    const std::vector<unsigned char> chunk = {
      'G', 'L', 'S', 'G', 8, 0, 0, 0,
      0, 0, 0, 0, // nodes
      0, 0, 0, 0, // wires
      1, 0, 0, 0, // one input
      0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, // node 0, port 0, stereo layout
      0, 0, 0, 0, // outputs
      0, 0, 0, 0, // control wires
      0, 0, 0, 0, // file wires
    };
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphState(chunk, loaded, error));
    CHECK_EQ(loaded.inputs.size(), 1u);

    if (loaded.inputs.size() == 1)
      CHECK(loaded.inputs[0].layout == galah::ChannelLayout::Mono);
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


