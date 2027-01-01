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
    graph.nodes[0].name = "Input trim";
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
    CHECK_EQ(loaded.nodes[0].name, std::string("Input trim"));
    CHECK_EQ(loaded.nodes[1].id, 9u);
    CHECK_EQ(loaded.nodes[1].typeId, std::string("svf"));
    CHECK_EQ(loaded.nodes[1].name, std::string(""));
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

  // An unnamed node omits the optional "name" key; a v9 document upgrades
  // with empty names and never reinterprets a stray name field.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(1);
    graph.nodes[0].id = 1;
    graph.nodes[0].typeId = "gain";
    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"name\"") == std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(
      "{\"version\": 9, \"nodes\": [{\"id\": 1, \"type\": \"gain\", "
      "\"name\": \"Stray\"}]}",
      loaded, error));
    CHECK_EQ(loaded.nodes.size(), 1u);

    if (loaded.nodes.size() == 1)
      CHECK_EQ(loaded.nodes[0].name, std::string(""));

    CHECK(!galah::LoadGraphJson(
      "{\"version\": 10, \"nodes\": [{\"id\": 1, \"type\": \"gain\", "
      "\"name\": 5}]}",
      loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // Malformed JSON is rejected and the target kept.
  {
    galah::GraphDesc loaded;
    loaded.nodes.resize(1);
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 7,", loaded, error));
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

  // Pre-split graph JSON versions are rejected.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 5, \"nodes\": []}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::UnknownVersion);
    
  }

  // A node without a type is invalid.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson("{\"version\": 7, \"nodes\": [{\"id\": 1}]}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // A parameter that is not a number is invalid.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson(
      "{\"version\": 7, \"nodes\": [{\"id\": 1, \"type\": \"gain\", "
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
      "{\"version\": 7, \"nodes\": [], \"wires\": [{\"fromNode\": 0}]}", loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // The inline exposure block round-trips on explicit exposed nodes.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(2);
    graph.nodes[0].id = 3;
    graph.nodes[0].typeId = "exposed_value";
    graph.nodes[0].parameters = {{"value", 0.5}};
    graph.nodes[0].name = "Mix";
    graph.nodes[0].exposure.id = "mix";
    graph.nodes[0].exposure.group = "Amp";
    graph.nodes[0].exposure.minValue = 0.0;
    graph.nodes[0].exposure.maxValue = 1.0;
    graph.nodes[0].exposure.skew = 1.5;
    graph.nodes[0].exposure.unit = "%";
    graph.nodes[0].exposure.displayScale = 100.0;
    graph.nodes[0].exposure.flags = galah::ParameterFlags::Stepped;
    graph.nodes[0].exposure.valueLabels = {"Dry", "Wet"};
    graph.nodes[1].id = 4;
    graph.nodes[1].typeId = "exposed_output";
    graph.nodes[1].name = "Level";
    graph.nodes[1].exposure.id = "level";
    graph.nodes[1].exposure.flags = galah::ParameterFlags::Output;

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"id\": \"mix\"") != std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2)
    {
      const galah::ExposureConfig& config = loaded.nodes[0].exposure;
      CHECK_EQ(loaded.nodes[0].name, std::string("Mix"));
      CHECK_EQ(config.id, std::string("mix"));
      CHECK_EQ(config.group, std::string("Amp"));
      CHECK_EQ(config.minValue, 0.0);
      CHECK_EQ(config.maxValue, 1.0);
      CHECK_EQ(config.skew, 1.5);
      CHECK_EQ(config.unit, std::string("%"));
      CHECK_EQ(config.displayScale, 100.0);
      CHECK(galah::HasFlag(config.flags, galah::ParameterFlags::Stepped));
      CHECK_EQ(config.valueLabels.size(), std::size_t{2});
      CHECK_EQ(loaded.nodes[1].name, std::string("Level"));
      CHECK(galah::HasFlag(loaded.nodes[1].exposure.flags,
                           galah::ParameterFlags::Output));
    }
  }

  // v10 exposure/file names migrate to the node display name only when the
  // node has no name of its own.
  {
    const std::string legacy =
      "{\"version\": 10, \"nodes\": ["
      "{\"id\": 1, \"type\": \"exposed_value\", \"exposure\": "
      "{\"id\": \"a\", \"name\": \"Legacy A\"}},"
      "{\"id\": 2, \"type\": \"exposed_value\", \"name\": \"Node B\", \"exposure\": "
      "{\"id\": \"b\", \"name\": \"Legacy B\"}},"
      "{\"id\": 3, \"type\": \"exposed_file\", \"fileExposure\": "
      "{\"id\": \"f\", \"name\": \"Legacy File\"}}]}";
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(legacy, loaded, error));
    CHECK_EQ(loaded.nodes.size(), std::size_t{3});

    if (loaded.nodes.size() == 3)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Legacy A"));
      CHECK_EQ(loaded.nodes[1].name, std::string("Node B"));
      CHECK_EQ(loaded.nodes[2].name, std::string("Legacy File"));
      CHECK_EQ(galah::ExposedNodeDisplayName(loaded.nodes[0]), std::string("Legacy A"));
      CHECK_EQ(galah::ExposedFileDisplayName(loaded.nodes[2]), std::string("Legacy File"));
    }
  }

  // An unknown exposure flag is rejected, not silently dropped.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(!galah::LoadGraphJson(
      "{\"version\": 7, \"nodes\": [{\"id\": 1, \"type\": \"exposed_value\", "
      "\"exposure\": {\"id\": \"x\", \"flags\": [\"nope\"]}}]}",
      loaded, error));
    CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
  }

  // The explicit exposed_file config and file wires round-trip through JSON.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(2);
    graph.nodes[0].id = 20;
    graph.nodes[0].typeId = "exposed_file";
    graph.nodes[0].name = "Amp model";
    graph.nodes[0].fileExposure.id = "model";
    graph.nodes[0].fileExposure.group = "Amp";
    graph.nodes[0].fileExposure.extension = "nam";
    graph.nodes[1].id = 21;
    graph.nodes[1].typeId = "nam_loader";
    graph.nodes[1].state["file"] = "C:/models/amp.nam";
    graph.fileWires = {{0, 1, "file"}};

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"fileExposure\"") != std::string::npos);
    CHECK(json.find("\"fileWires\"") != std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2 && loaded.fileWires.size() == 1)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Amp model"));
      CHECK_EQ(loaded.nodes[0].fileExposure.id, std::string("model"));
      CHECK_EQ(loaded.nodes[0].fileExposure.extension, std::string("nam"));
      CHECK_EQ(loaded.fileWires[0].fromNode, 0);
      CHECK_EQ(loaded.fileWires[0].toNode, 1);
      CHECK_EQ(loaded.fileWires[0].toSlot, std::string("file"));
    }
  }

  // The explicit exposed_action config and action wires round-trip through
  // JSON, while an older v11 document upgrades with empty action fields.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(2);
    graph.nodes[0].id = 30;
    graph.nodes[0].typeId = "exposed_action";
    graph.nodes[0].name = "Normalize NAM";
    graph.nodes[0].actionExposure.id = "normalize_nam";
    graph.nodes[1].id = 31;
    graph.nodes[1].typeId = "level_normalize";
    graph.actionWires = {{0, 1, "calibrate"}};

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"actionExposure\"") != std::string::npos);
    CHECK(json.find("\"actionWires\"") != std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 2u);

    if (loaded.nodes.size() == 2 && loaded.actionWires.size() == 1)
    {
      CHECK_EQ(loaded.nodes[0].name, std::string("Normalize NAM"));
      CHECK_EQ(loaded.nodes[0].actionExposure.id, std::string("normalize_nam"));
      CHECK_EQ(loaded.actionWires[0].fromNode, 0);
      CHECK_EQ(loaded.actionWires[0].toNode, 1);
      CHECK_EQ(loaded.actionWires[0].toSlot, std::string("calibrate"));
    }

    CHECK(galah::LoadGraphJson(
      "{\"version\": 11, \"nodes\": [{\"id\": 1, \"type\": \"level_normalize\"}]}",
      loaded, error));
    CHECK(loaded.actionWires.empty());
  }

  // A version 7 JSON document (before file exposure) upgrades cleanly.
  {
    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson("{\"version\": 7, \"nodes\": []}", loaded, error));
    CHECK(loaded.nodes.empty());
    CHECK(loaded.fileWires.empty());
  }

  // External input layouts are host-supplied and never written to JSON; a v8
  // document that stored one still loads with the layout discarded.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(1);
    graph.nodes[0].id = 1;
    graph.nodes[0].typeId = "gain";
    graph.inputs = {{0, 0, galah::ChannelLayout::Stereo}};

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"layout\"") == std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.inputs.size(), 1u);

    if (loaded.inputs.size() == 1)
      CHECK(loaded.inputs[0].layout == galah::ChannelLayout::Mono);

    CHECK(galah::LoadGraphJson(
      "{\"version\": 8, \"nodes\": [{\"id\": 1, \"type\": \"gain\"}], "
      "\"inputs\": [{\"node\": 0, \"port\": 0, \"layout\": \"stereo\"}]}",
      loaded, error));
    CHECK_EQ(loaded.inputs.size(), 1u);

    if (loaded.inputs.size() == 1)
      CHECK(loaded.inputs[0].layout == galah::ChannelLayout::Mono);
  }

  // Exposed-node display order round-trips; default zero is omitted and older
  // documents migrate to sequential orders over exposed nodes in node order.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(3);
    graph.nodes[0].id = 1;
    graph.nodes[0].typeId = "exposed_value";
    graph.nodes[0].exposure.id = "a";
    graph.nodes[0].displayOrder = 5;
    graph.nodes[1].id = 2;
    graph.nodes[1].typeId = "gain";
    graph.nodes[2].id = 3;
    graph.nodes[2].typeId = "exposed_file";
    graph.nodes[2].fileExposure.id = "f";
    graph.nodes[2].displayOrder = 2;

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"version\": 13") != std::string::npos);
    CHECK(json.find("\"displayOrder\": 5") != std::string::npos);
    CHECK(json.find("\"displayOrder\": 2") != std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 3u);

    if (loaded.nodes.size() == 3)
    {
      CHECK_EQ(loaded.nodes[0].displayOrder, 5);
      CHECK_EQ(loaded.nodes[1].displayOrder, 0);
      CHECK_EQ(loaded.nodes[2].displayOrder, 2);
    }

    galah::GraphDesc zero;
    zero.nodes.resize(1);
    zero.nodes[0].id = 1;
    zero.nodes[0].typeId = "exposed_value";
    zero.nodes[0].exposure.id = "a";
    CHECK(galah::SaveGraphJson(zero).find("\"displayOrder\"") == std::string::npos);

    // v12 ignores any stray displayOrder and assigns sequential exposed orders
    // in node order, skipping non-exposed nodes.
    const std::string legacy =
      "{\"version\": 12, \"nodes\": ["
      "{\"id\": 1, \"type\": \"exposed_value\", \"displayOrder\": 9, "
      "\"exposure\": {\"id\": \"a\"}},"
      "{\"id\": 2, \"type\": \"gain\"},"
      "{\"id\": 3, \"type\": \"exposed_file\", "
      "\"fileExposure\": {\"id\": \"f\"}},"
      "{\"id\": 4, \"type\": \"exposed_action\", "
      "\"actionExposure\": {\"id\": \"act\"}}]}";
    CHECK(galah::LoadGraphJson(legacy, loaded, error));
    CHECK_EQ(loaded.nodes.size(), std::size_t{4});

    if (loaded.nodes.size() == 4)
    {
      CHECK_EQ(loaded.nodes[0].displayOrder, 0);
      CHECK_EQ(loaded.nodes[1].displayOrder, 0);
      CHECK_EQ(loaded.nodes[2].displayOrder, 1);
      CHECK_EQ(loaded.nodes[3].displayOrder, 2);
    }

    // v13 rejects a negative, fractional or non-numeric displayOrder.
    for (const char* bad : {"-1", "1.5", "\"2\""})
    {
      const std::string invalid =
        std::string("{\"version\": 13, \"nodes\": [{\"id\": 1, "
                    "\"type\": \"exposed_value\", \"displayOrder\": ") +
        bad + "}]}";
      CHECK(!galah::LoadGraphJson(invalid, loaded, error));
      CHECK(error.code == galah::GraphStateErrorCode::InvalidData);
    }
  }

  // A subgraph reference round-trips through JSON.
  {
    galah::GraphDesc graph;
    graph.nodes.resize(1);
    graph.nodes[0].id = 6;
    graph.nodes[0].typeId = "subgraph";
    graph.nodes[0].subgraphPath = "components/amp.galahlab.json";

    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"subgraph\": \"components/amp.galahlab.json\"") !=
          std::string::npos);

    galah::GraphDesc loaded;
    galah::GraphStateError error;
    CHECK(galah::LoadGraphJson(json, loaded, error));
    CHECK_EQ(loaded.nodes.size(), 1u);
    CHECK_EQ(loaded.nodes[0].subgraphPath,
             std::string("components/amp.galahlab.json"));
  }
}


