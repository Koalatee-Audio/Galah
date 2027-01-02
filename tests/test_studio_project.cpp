#include "galahiplug/StudioProject.h"

#include <algorithm>
#include "galah/GraphJson.h"
#include "galah/Subgraph.h"
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
galah::iplug::StudioProject MakeProject()
{
  galah::iplug::StudioProject project;
  const std::uint64_t source = project.Graph().AddNode("exposed_value", {20.f, 20.f});
  project.Graph().SetParameter(source, "value", 0.5);
  CHECK(project.Graph().SetNodeName(source, "Drive"));
  galah::ExposureConfig exposure;
  exposure.id = "drive";
  exposure.minValue = 0.0;
  exposure.maxValue = 1.0;
  project.Graph().SetNodeExposure(source, exposure);

  project.Product().name = "Test Product";
  project.Product().manufacturer = "Koalatee Audio";
  project.Product().uniqueId = "TstP";
  project.Product().version = "1.2.3";
  project.Product().formats = {"app", "vst3"};

  galah::iplug::UiElement knob;
  knob.id = "driveKnob";
  knob.type = galah::iplug::UiElementType::Knob;
  knob.x = 10.f;
  knob.y = 20.f;
  knob.width = 100.f;
  knob.height = 100.f;
  knob.parameter = "drive";
  knob.centerFill = true;
  project.Ui().elements.push_back(knob);
  project.Ui().meter.idealLowDb = -18.0;
  project.Ui().meter.idealHighDb = -9.0;

  project.Labs()["components/amp.galahlab.json"] = {1, 2, 3};
  project.Resources()["img/bg.png"] = {4, 5, 6, 7};
  return project;
}
} // namespace

void RunStudioProjectChecks()
{
  // The pure lab document v15 has no product/UI sections and round-trips its
  // exposed nodes, names and positions.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t exposed = document.AddNode("exposed_value", {40.f, 60.f});
    document.SetParameter(exposed, "value", 0.25);
    const int revision = document.Revision();
    CHECK(document.SetNodeName(exposed, "Drive"));
    CHECK_EQ(document.Revision(), revision);
    CHECK(!document.SetNodeName(exposed, "Drive"));
    CHECK(!document.SetNodeName(999, "Missing"));
    galah::ExposureConfig exposure;
    exposure.id = "mix";
    exposure.minValue = 0.0;
    exposure.maxValue = 1.0;
    exposure.flags = galah::ParameterFlags::Stepped;
    exposure.valueLabels = {"Dry", "Wet"};
    CHECK(document.SetNodeExposure(exposed, exposure));

    const std::string json = document.SaveGraphDocumentJson();
    CHECK(json.find("\"version\": 15") != std::string::npos);
    CHECK(json.find("\"version\": 13") != std::string::npos);
    CHECK(json.find("\"ui\"") == std::string::npos);
    CHECK(json.find("\"product\"") == std::string::npos);
    CHECK(json.find("\"exposure\"") != std::string::npos);
    CHECK(json.find("\"name\": \"Drive\"") != std::string::npos);

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadGraphDocumentJson(json, error));
    CHECK_EQ(loaded.Description().nodes.size(), std::size_t{1});

    if (!loaded.Description().nodes.empty())
    {
      CHECK_EQ(loaded.Description().nodes[0].typeId, std::string("exposed_value"));
      CHECK_EQ(loaded.Description().nodes[0].name, std::string("Drive"));
      CHECK_EQ(loaded.Description().nodes[0].exposure.id, std::string("mix"));
      CHECK_EQ(loaded.Description().nodes[0].exposure.valueLabels.size(), std::size_t{2});
    }

    CHECK_NEAR(loaded.NodePosition(exposed).x, 40.f, 1e-6f);
    CHECK_NEAR(loaded.NodePosition(exposed).y, 60.f, 1e-6f);
    CHECK_EQ(loaded.ExposedParameters().size(), std::size_t{1});

    // v7 product documents are rejected and the target is kept.
    const std::string old = "{\"version\": 7, \"graph\": " +
                            galah::SaveGraphJson(document.Description()) +
                            ", \"positions\": {}}";
    CHECK(!loaded.LoadGraphDocumentJson(old, error));
    CHECK(error.find("v15") != std::string::npos);
    CHECK_EQ(loaded.Description().nodes.size(), std::size_t{1});

    // Older lab documents (v9-v14) upgrade through their embedded graph
    // format: the node survives with an empty name.
    for (const int version : {9, 10, 11, 12, 13, 14})
    {
      const std::string embeddedGraphVersion = std::to_string(version - 2);
      const std::string legacy =
        "{\"version\": " + std::to_string(version) +
        ", \"nextId\": 5, \"graph\": {\"version\": " + embeddedGraphVersion +
        ", \"nodes\": [{\"id\": 3, \"type\": \"gain\", \"parameters\": {\"gain\": 0.5}, "
        "\"state\": {}}], \"wires\": [], \"inputs\": [], \"outputs\": [], "
        "\"controlWires\": [], \"fileWires\": []}, \"positions\": {\"3\": {\"x\": 12, \"y\": 34}}}";
      galah::iplug::GraphDocument upgraded;
      CHECK(upgraded.LoadGraphDocumentJson(legacy, error));
      CHECK_EQ(upgraded.Description().nodes.size(), std::size_t{1});

      if (!upgraded.Description().nodes.empty())
      {
        CHECK_EQ(upgraded.Description().nodes[0].name, std::string(""));
        CHECK_EQ(upgraded.Description().nodes[0].parameters[0].value, 0.5);
      }

      CHECK_NEAR(upgraded.NodePosition(3).x, 12.f, 1e-6f);
      CHECK_NEAR(upgraded.NodePosition(3).y, 34.f, 1e-6f);
    }

    // A v12/v13 lab's legacy exposure name migrates to the node display name
    // only when the node itself has no name.
    const std::string legacyNames =
      "{\"version\": 12, \"nextId\": 6, \"graph\": {\"version\": 10, "
      "\"nodes\": ["
      "{\"id\": 3, \"type\": \"exposed_value\", \"exposure\": "
      "{\"id\": \"a\", \"name\": \"Legacy A\"}}, "
      "{\"id\": 4, \"type\": \"exposed_value\", \"name\": \"Node B\", "
      "\"exposure\": {\"id\": \"b\", \"name\": \"Legacy B\"}}], "
      "\"wires\": [], \"inputs\": [], \"outputs\": [], "
      "\"controlWires\": [], \"fileWires\": []}, \"positions\": {}}";
    galah::iplug::GraphDocument named;
    CHECK(named.LoadGraphDocumentJson(legacyNames, error));
    CHECK_EQ(named.Description().nodes.size(), std::size_t{2});

    if (named.Description().nodes.size() == 2)
    {
      CHECK_EQ(named.Description().nodes[0].name, std::string("Legacy A"));
      CHECK_EQ(named.Description().nodes[1].name, std::string("Node B"));
      // v12 lab embeds graph v10; exposed nodes migrate to sequential orders.
      CHECK_EQ(named.Description().nodes[0].displayOrder, 0);
      CHECK_EQ(named.Description().nodes[1].displayOrder, 1);
    }
  }

  // Exposed-node display order: new exposed nodes append, reordering updates
  // both the document views and the serialized lab, and reordering is
  // presentation metadata that does not bump Revision().
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t first = document.AddNode("exposed_value", {0.f, 0.f});
    const std::uint64_t gain = document.AddNode("gain", {10.f, 0.f});
    const std::uint64_t file = document.AddNode("exposed_file", {20.f, 0.f});
    const std::uint64_t action = document.AddNode("exposed_action", {30.f, 0.f});
    const std::uint64_t second = document.AddNode("exposed_value", {40.f, 0.f});
    CHECK_EQ(document.Node(first)->displayOrder, 0);
    CHECK_EQ(document.Node(gain)->displayOrder, 0);
    CHECK_EQ(document.Node(file)->displayOrder, 1);
    CHECK_EQ(document.Node(action)->displayOrder, 2);
    CHECK_EQ(document.Node(second)->displayOrder, 3);

    const std::vector<std::uint64_t> exposedIds = {first, file, action, second};
    CHECK(document.ExposedNodeIds() == exposedIds);

    const int revision = document.Revision();
    CHECK(!document.MoveExposedNode(first, -1));
    CHECK(!document.MoveExposedNode(first, 4));
    CHECK(!document.MoveExposedNode(gain, 1));
    CHECK(!document.MoveExposedNode(first, 0));
    CHECK_EQ(document.Revision(), revision);

    CHECK(document.MoveExposedNode(second, -1));
    CHECK_EQ(document.Revision(), revision);
    CHECK(document.ExposedNodeIds() == std::vector<std::uint64_t>({first, file, second, action}));
    CHECK_EQ(document.Node(first)->displayOrder, 0);
    CHECK_EQ(document.Node(file)->displayOrder, 1);
    CHECK_EQ(document.Node(second)->displayOrder, 2);
    CHECK_EQ(document.Node(action)->displayOrder, 3);

    // The exposed views follow the order.
    const std::vector<galah::ExposedParameter> parameters = document.ExposedParameters();
    CHECK_EQ(parameters.size(), std::size_t{2});

    if (parameters.size() == 2)
    {
      CHECK_EQ(parameters[0].id, document.Node(first)->exposure.id);
      CHECK_EQ(parameters[0].path,
               "n" + std::to_string(document.IndexOf(first)) + "/value");
      CHECK_EQ(parameters[1].id, document.Node(second)->exposure.id);
    }

    // A new exposed node appends after the current maximum order.
    const std::uint64_t third = document.AddNode("exposed_file", {50.f, 0.f});
    CHECK_EQ(document.Node(third)->displayOrder, 4);
    CHECK(document.ExposedNodeIds().back() == third);

    // Pasting exposed nodes appends their orders in clipboard order.
    galah::iplug::GraphDocument::NodeClipboard clipboard =
      document.CopyNodes({first, second});
    CHECK_EQ(clipboard.nodes.size(), std::size_t{2});
    const std::vector<std::uint64_t> pasted = document.PasteNodes(clipboard, {5.f, 5.f});
    CHECK_EQ(pasted.size(), std::size_t{2});

    if (pasted.size() == 2)
    {
      CHECK_EQ(document.Node(pasted[0])->displayOrder, 5);
      CHECK_EQ(document.Node(pasted[1])->displayOrder, 6);
    }

    // Round-trip preserves the edited order.
    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadGraphDocumentJson(document.SaveGraphDocumentJson(), error));
    CHECK(loaded.ExposedNodeIds() == document.ExposedNodeIds());

    // Pasting exposed nodes appends them while preserving their original
    // relative display order even when node index order differs.
    galah::iplug::GraphDocument source;
    const std::uint64_t displaySecond = source.AddNode("exposed_value", {0.f, 0.f});
    galah::ExposureConfig secondConfig;
    secondConfig.id = "second";
    CHECK(source.SetNodeExposure(displaySecond, secondConfig));
    const std::uint64_t displayFirst = source.AddNode("exposed_value", {0.f, 20.f});
    galah::ExposureConfig firstConfig;
    firstConfig.id = "first";
    CHECK(source.SetNodeExposure(displayFirst, firstConfig));
    CHECK(source.MoveExposedNode(displayFirst, -1));
    const std::vector<std::uint64_t> sourceOrder = source.ExposedNodeIds();
    CHECK_EQ(sourceOrder.size(), std::size_t{2});
    CHECK(sourceOrder[0] == displayFirst);

    const std::vector<std::uint64_t> sourcePasted =
      source.PasteNodes(source.CopyNodes({displaySecond, displayFirst}));
    CHECK_EQ(sourcePasted.size(), std::size_t{2});
    const std::vector<std::uint64_t> pastedOrder = source.ExposedNodeIds();
    CHECK_EQ(pastedOrder.size(), std::size_t{4});

    if (pastedOrder.size() == 4 && sourcePasted.size() == 2)
    {
      // The pasted copy of the display-first node comes first among the
      // appended pair, regardless of the clipboard's node-index order.
      CHECK_EQ(source.Node(sourcePasted[0])->exposure.id, std::string("second_2"));
      CHECK_EQ(source.Node(pastedOrder[2])->displayOrder, 2);
      CHECK_EQ(source.Node(pastedOrder[3])->displayOrder, 3);
      CHECK_EQ(source.Node(pastedOrder[2])->exposure.id, std::string("first_2"));
      CHECK_EQ(source.Node(pastedOrder[3])->exposure.id, std::string("second_2"));
    }
  }

  // Creating an exposed node from a parameter derives its fields and wires it
  // in the appropriate direction; sync refreshes fields while preserving
  // identity and clamping the value.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t gainA = document.AddNode("gain", {100.f, 100.f});
    const std::uint64_t gainB = document.AddNode("gain", {100.f, 220.f});
    CHECK(document.SetParameter(gainA, "gain", 0.5));
    CHECK(document.SetParameter(gainB, "gain", 0.0));
    galah::ParameterDesc gainDesc;
    gainDesc.id = "gain";
    gainDesc.name = "Gain";
    gainDesc.minValue = -60.0;
    gainDesc.maxValue = 12.0;
    gainDesc.defaultValue = 0.0;
    gainDesc.unit = "dB";
    const int revision = document.Revision();
    const std::uint64_t exposedA =
      document.AddExposedNodeForParameter(gainA, gainDesc, {10.f, 20.f});
    CHECK(exposedA != 0);
    CHECK(document.Revision() > revision);
    const galah::NodeDesc* exposed = document.Node(exposedA);
    CHECK(exposed != nullptr);

    if (exposed != nullptr)
    {
      CHECK_EQ(exposed->typeId, std::string("exposed_value"));
      CHECK_EQ(exposed->name, std::string("Gain"));
      CHECK_EQ(exposed->exposure.id, std::string("gain"));
      CHECK_EQ(exposed->exposure.minValue, -60.0);
      CHECK_EQ(exposed->exposure.maxValue, 12.0);
      CHECK_EQ(exposed->exposure.unit, std::string("dB"));
      CHECK_EQ(exposed->exposure.skew, 1.0);
      CHECK_EQ(document.ExposedParameters().size(), std::size_t{1});
    }

    CHECK_NEAR(document.NodePosition(exposedA).x, 10.f, 1e-6f);
    CHECK_NEAR(document.NodePosition(exposedA).y, 20.f, 1e-6f);
    CHECK_EQ(document.Description().controlWires.size(), std::size_t{1});

    if (document.Description().controlWires.size() == 1)
    {
      const galah::ControlWire& wire = document.Description().controlWires[0];
      CHECK_EQ(wire.fromNode, document.IndexOf(exposedA));
      CHECK_EQ(wire.fromParameter, std::string("value"));
      CHECK_EQ(wire.toNode, document.IndexOf(gainA));
      CHECK_EQ(wire.toParameter, std::string("gain"));
    }

    // A second exposure for another (or the same) parameter gets a unique id.
    const std::uint64_t exposedB =
      document.AddExposedNodeForParameter(gainB, gainDesc, {10.f, 60.f});
    CHECK(exposedB != 0 && exposedB != exposedA);

    if (const galah::NodeDesc* second = document.Node(exposedB))
      CHECK_EQ(second->exposure.id, std::string("gain_2"));

    // An unbounded parameter derives a fallback range around its stored value.
    const std::uint64_t valueNode = document.AddNode("math", {200.f, 100.f});
    CHECK(document.SetParameter(valueNode, "input", 2.5));
    galah::ParameterDesc inputDesc;
    inputDesc.id = "input";
    inputDesc.name = "Input";
    inputDesc.minValue = -std::numeric_limits<double>::infinity();
    inputDesc.maxValue = std::numeric_limits<double>::infinity();
    inputDesc.defaultValue = 0.0;
    const std::uint64_t exposedInput =
      document.AddExposedNodeForParameter(valueNode, inputDesc, {20.f, 20.f});
    CHECK(exposedInput != 0);

    if (const galah::NodeDesc* inputNode = document.Node(exposedInput))
    {
      CHECK_EQ(inputNode->exposure.minValue, 1.5);
      CHECK_EQ(inputNode->exposure.maxValue, 3.5);

      for (const galah::ParameterValue& value : inputNode->parameters)
      {
        if (value.id == "value")
          CHECK_EQ(value.value, 2.5);
      }
    }

    // Output parameters create an exposed_output wired from the parameter.
    const std::uint64_t meter = document.AddNode("meter", {200.f, 220.f});
    galah::ParameterDesc outputDesc;
    outputDesc.id = "levelL";
    outputDesc.name = "Left Level";
    outputDesc.minValue = -60.0;
    outputDesc.maxValue = 0.0;
    outputDesc.defaultValue = -60.0;
    outputDesc.unit = "dB";
    outputDesc.flags = galah::ParameterFlags::Output;
    const std::uint64_t exposedOutput =
      document.AddExposedNodeForParameter(meter, outputDesc, {20.f, 120.f});
    CHECK(exposedOutput != 0);

    if (const galah::NodeDesc* outputNode = document.Node(exposedOutput))
      CHECK_EQ(outputNode->typeId, std::string("exposed_output"));

    if (document.Description().controlWires.size() == 4)
    {
      const galah::ControlWire& wire = document.Description().controlWires[3];
      CHECK_EQ(wire.fromNode, document.IndexOf(meter));
      CHECK_EQ(wire.fromParameter, std::string("levelL"));
      CHECK_EQ(wire.toNode, document.IndexOf(exposedOutput));
      CHECK_EQ(wire.toParameter, std::string("value"));
    }

    // Sync updates domain/unit/flags/labels but keeps id, name, group, skew
    // and clamps an out-of-range current value.
    galah::ExposureConfig custom = document.Node(exposedA)->exposure;
    custom.group = "Amp";
    custom.skew = 2.0;
    CHECK(document.SetNodeExposure(exposedA, custom));
    CHECK(document.SetParameter(exposedA, "value", 40.0));
    galah::ParameterDesc updated = gainDesc;
    updated.minValue = -30.0;
    updated.maxValue = 30.0;
    updated.unit = "%";
    updated.displayScale = 100.0;
    updated.flags = galah::ParameterFlags::Stepped;
    updated.valueLabels = {"Low", "High"};
    const int syncRevision = document.Revision();
    CHECK(document.SyncExposedNodeFromParameter(exposedA, gainA, updated));
    CHECK(document.Revision() > syncRevision);
    const galah::NodeDesc* synced = document.Node(exposedA);

    if (synced != nullptr)
    {
      CHECK_EQ(synced->exposure.id, std::string("gain"));
      CHECK_EQ(synced->name, std::string("Gain"));
      CHECK_EQ(synced->exposure.group, std::string("Amp"));
      CHECK_EQ(synced->exposure.skew, 2.0);
      CHECK_EQ(synced->exposure.minValue, -30.0);
      CHECK_EQ(synced->exposure.maxValue, 30.0);
      CHECK_EQ(synced->exposure.unit, std::string("%"));
      CHECK_EQ(synced->exposure.displayScale, 100.0);
      CHECK_EQ(synced->exposure.flags, galah::ParameterFlags::Stepped);
      CHECK_EQ(synced->exposure.valueLabels.size(), std::size_t{2});
    }

    bool valueClamped = false;

    for (const galah::ParameterValue& value : document.Node(exposedA)->parameters)
    {
      if (value.id == "value")
        valueClamped = value.value == 30.0;
    }

    CHECK(valueClamped);

    // Missing targets, empty ids, wrong target nodes and mismatched
    // input/output types are rejected without changing the exposure.
    CHECK_EQ(document.AddExposedNodeForParameter(
               999999, gainDesc, {0.f, 0.f}),
             std::uint64_t{0});
    galah::ParameterDesc emptyDesc = gainDesc;
    emptyDesc.id.clear();
    CHECK_EQ(document.AddExposedNodeForParameter(gainA, emptyDesc, {0.f, 0.f}),
             std::uint64_t{0});
    CHECK(!document.SyncExposedNodeFromParameter(exposedA, gainB, updated));
    CHECK(!document.SyncExposedNodeFromParameter(exposedA, gainA, outputDesc));
    CHECK(!document.SyncExposedNodeFromParameter(exposedOutput, meter, gainDesc));
    CHECK(!document.SyncExposedNodeFromParameter(999999, gainA, updated));
  }

  // Exploding a subgraph appends its inner exposed nodes after existing
  // exposed nodes, preserving the inner relative display order.
  {
    galah::iplug::GraphDocument inner;
    const std::uint64_t innerSecond = inner.AddNode("exposed_value", {0.f, 0.f});
    galah::ExposureConfig secondExposure;
    secondExposure.id = "second";
    CHECK(inner.SetNodeExposure(innerSecond, secondExposure));
    const std::uint64_t innerFirst = inner.AddNode("exposed_value", {0.f, 50.f});
    galah::ExposureConfig firstExposure;
    firstExposure.id = "first";
    CHECK(inner.SetNodeExposure(innerFirst, firstExposure));
    CHECK(inner.MoveExposedNode(innerFirst, -1));

    galah::iplug::GraphDocument document;
    const std::uint64_t topFirst = document.AddNode("exposed_value", {0.f, 0.f});
    galah::ExposureConfig topExposure;
    topExposure.id = "top";
    CHECK(document.SetNodeExposure(topFirst, topExposure));
    const std::uint64_t subgraph = document.AddNode("subgraph", {100.f, 0.f});
    CHECK(document.SetNodeSubgraph(subgraph, "inner.galahlab.json"));
    const std::uint64_t topSecond = document.AddNode("exposed_value", {0.f, 50.f});
    galah::ExposureConfig topSecondExposure;
    topSecondExposure.id = "top_second";
    CHECK(document.SetNodeExposure(topSecond, topSecondExposure));

    CHECK(document.ExplodeSubgraph(subgraph, inner.Description()));
    const std::vector<std::uint64_t> exposedIds = document.ExposedNodeIds();
    CHECK_EQ(exposedIds.size(), std::size_t{4});

    if (exposedIds.size() == 4)
    {
      CHECK(exposedIds[0] == topFirst);
      CHECK(exposedIds[1] == topSecond);
      const galah::NodeDesc* firstNode = document.Node(exposedIds[2]);
      const galah::NodeDesc* secondNode = document.Node(exposedIds[3]);
      CHECK(firstNode != nullptr);
      CHECK(secondNode != nullptr);

      if (firstNode != nullptr && secondNode != nullptr)
      {
        CHECK_EQ(firstNode->exposure.id, std::string("first"));
        CHECK_EQ(secondNode->exposure.id, std::string("second"));
        CHECK_EQ(firstNode->displayOrder, 2);
        CHECK_EQ(secondNode->displayOrder, 3);
      }
    }
  }

  // File wires resolve to loader state, round-trip through the lab document,
  // and are removed with either endpoint.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t exposed = document.AddNode("exposed_file", {0.f, 0.f});
    const std::uint64_t loader = document.AddNode("nam_loader", {100.f, 0.f});
    galah::FileExposureConfig config;
    config.id = "model";
    config.extension = "nam";
    CHECK(document.SetNodeName(exposed, "Amp model"));
    CHECK(document.SetNodeFileExposure(exposed, config));
    CHECK(document.ConnectFile(exposed, loader, "file"));
    CHECK(document.SetState(loader, "file", "C:/models/amp.nam"));
    CHECK(document.SetState(loader, "default", "resources/amp.nam"));
    CHECK(document.RemoveState(loader, "default"));
    CHECK(!document.RemoveState(loader, "default"));
    CHECK(document.Description().nodes[1].state.find("default") ==
          document.Description().nodes[1].state.end());
    CHECK_EQ(document.Description().fileWires.size(), std::size_t{1});
    CHECK_EQ(document.ExposedFiles().size(), std::size_t{1});

    if (document.ExposedFiles().size() == 1)
    {
      CHECK_EQ(document.ExposedFiles()[0].id, std::string("model"));
      CHECK_EQ(document.ExposedFiles()[0].path, std::string("C:/models/amp.nam"));
    }

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadGraphDocumentJson(document.SaveGraphDocumentJson(), error));
    CHECK_EQ(loaded.Description().fileWires.size(), std::size_t{1});
    CHECK_EQ(loaded.ExposedFiles().size(), std::size_t{1});
    CHECK(loaded.RemoveNode(loader));
    CHECK(loaded.Description().fileWires.empty());
  }

  // Action wires round-trip through the lab document and are removed with
  // either endpoint.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t exposed = document.AddNode("exposed_action", {0.f, 0.f});
    const std::uint64_t normalize = document.AddNode("level_normalize", {100.f, 0.f});
    galah::ActionExposureConfig config;
    config.id = "normalize_nam";
    CHECK(document.SetNodeName(exposed, "Normalize NAM"));
    CHECK(document.SetNodeActionExposure(exposed, config));
    CHECK(document.ConnectAction(exposed, normalize, "calibrate"));
    CHECK_EQ(document.ExposedActions().size(), std::size_t{1});

    if (document.ExposedActions().size() == 1)
    {
      CHECK_EQ(document.ExposedActions()[0].id, std::string("normalize_nam"));
      CHECK_EQ(document.ExposedActions()[0].targetSlot, std::string("calibrate"));
    }

    galah::iplug::GraphDocument loaded;
    std::string error;
    CHECK(loaded.LoadGraphDocumentJson(document.SaveGraphDocumentJson(), error));
    CHECK_EQ(loaded.Description().actionWires.size(), std::size_t{1});
    CHECK_EQ(loaded.ExposedActions().size(), std::size_t{1});
    CHECK(loaded.RemoveNode(normalize));
    CHECK(loaded.Description().actionWires.empty());
  }

  // Copy/paste clones nodes with fresh ids/positions and remaps every wire
  // kind between copied nodes; pasted exposed nodes get unique ids.
  {
    galah::iplug::GraphDocument document;
    const std::uint64_t gainA = document.AddNode("gain", {10.f, 20.f});
    const std::uint64_t gainB = document.AddNode("gain", {110.f, 20.f});
    const std::uint64_t macro = document.AddNode("value", {10.f, 120.f});
    const std::uint64_t target = document.AddNode("gain", {110.f, 120.f});
    const std::uint64_t exposedFile = document.AddNode("exposed_file", {10.f, 220.f});
    const std::uint64_t loader = document.AddNode("nam_loader", {110.f, 220.f});
    const std::uint64_t exposedAction = document.AddNode("exposed_action", {10.f, 320.f});
    const std::uint64_t normalizer = document.AddNode("level_normalize", {110.f, 320.f});
    CHECK(document.SetNodeName(gainA, "Gain A"));
    CHECK(document.SetParameter(gainA, "gain", 0.75));
    CHECK(document.SetNodeEnabled(gainB, false));
    galah::FileExposureConfig fileConfig;
    fileConfig.id = "model";
    CHECK(document.SetNodeFileExposure(exposedFile, fileConfig));
    CHECK(document.ConnectFile(exposedFile, loader, "file"));
    CHECK(document.SetState(loader, "file", "C:/models/amp.nam"));
    galah::ActionExposureConfig actionConfig;
    actionConfig.id = "normalize_nam";
    CHECK(document.SetNodeActionExposure(exposedAction, actionConfig));
    CHECK(document.ConnectAction(exposedAction, normalizer, "calibrate"));
    CHECK(document.Connect(gainA, 0, gainB, 0));
    CHECK(document.ConnectControl(macro, "value", target, "gain"));
    const int revision = document.Revision();

    galah::iplug::GraphDocument::NodeClipboard clipboard = document.CopyNodes(
      {gainA, gainB, macro, target, exposedFile, loader, exposedAction, normalizer, 999});
    CHECK_EQ(clipboard.nodes.size(), std::size_t{8});
    CHECK_EQ(clipboard.positions.size(), std::size_t{8});
    CHECK_EQ(clipboard.wires.size(), std::size_t{1});
    CHECK_EQ(clipboard.controlWires.size(), std::size_t{1});
    CHECK_EQ(clipboard.fileWires.size(), std::size_t{1});
    CHECK_EQ(clipboard.actionWires.size(), std::size_t{1});

    const std::vector<std::uint64_t> pasted = document.PasteNodes(clipboard, {24.f, 48.f});
    CHECK_EQ(pasted.size(), std::size_t{8});
    CHECK(document.Revision() > revision);
    CHECK_EQ(document.Description().nodes.size(), std::size_t{16});
    CHECK_EQ(document.Description().wires.size(), std::size_t{2});
    CHECK_EQ(document.Description().controlWires.size(), std::size_t{2});
    CHECK_EQ(document.Description().fileWires.size(), std::size_t{2});
    CHECK_EQ(document.Description().actionWires.size(), std::size_t{2});

    std::set<std::uint64_t> ids;

    for (const galah::NodeDesc& node : document.Description().nodes)
      CHECK(ids.insert(node.id).second);

    CHECK_EQ(ids.size(), std::size_t{16});
    CHECK_NEAR(document.NodePosition(pasted[0]).x, 34.f, 1e-6f);
    CHECK_NEAR(document.NodePosition(pasted[0]).y, 68.f, 1e-6f);
    const galah::NodeDesc* pastedGain = document.Node(pasted[0]);
    CHECK(pastedGain != nullptr);

    if (pastedGain != nullptr)
    {
      CHECK_EQ(pastedGain->name, std::string("Gain A"));
      CHECK_EQ(pastedGain->parameters.size(), std::size_t{1});

      if (!pastedGain->parameters.empty())
        CHECK_NEAR(pastedGain->parameters[0].value, 0.75, 1e-9);
    }

    const galah::NodeDesc* pastedDisabled = document.Node(pasted[1]);

    if (pastedDisabled != nullptr)
      CHECK(!pastedDisabled->enabled);

    CHECK_EQ(document.Description().wires[1].fromNode, 8);
    CHECK_EQ(document.Description().wires[1].toNode, 9);
    CHECK_EQ(document.Description().controlWires[1].fromNode, 10);
    CHECK_EQ(document.Description().controlWires[1].toNode, 11);
    CHECK_EQ(document.Description().fileWires[1].fromNode, 12);
    CHECK_EQ(document.Description().fileWires[1].toNode, 13);
    CHECK_EQ(document.Description().actionWires[1].fromNode, 14);
    CHECK_EQ(document.Description().actionWires[1].toNode, 15);

    const galah::NodeDesc* pastedLoader = document.Node(pasted[5]);

    if (pastedLoader != nullptr)
    {
      const auto state = pastedLoader->state.find("file");
      CHECK(state != pastedLoader->state.end());

      if (state != pastedLoader->state.end())
        CHECK_EQ(state->second, std::string("C:/models/amp.nam"));
    }

    const std::vector<galah::ExposedFile> files = document.ExposedFiles();
    CHECK_EQ(files.size(), std::size_t{2});

    if (files.size() == 2)
      CHECK(files[0].id != files[1].id);

    const std::vector<galah::ExposedAction> actions = document.ExposedActions();
    CHECK_EQ(actions.size(), std::size_t{2});

    if (actions.size() == 2)
      CHECK(actions[0].id != actions[1].id);

    // Unknown ids copy nothing and an empty clipboard pastes nothing.
    CHECK(document.CopyNodes({0, 1, 999}).Empty());
    CHECK(document.PasteNodes({}, {10.f, 10.f}).empty());

    // Duplicated exposed parameters also get unique product ids.
    galah::iplug::GraphDocument exposedDocument;
    const std::uint64_t exposed =
      exposedDocument.AddNode("exposed_value", {5.f, 6.f});
    galah::ExposureConfig exposure;
    exposure.id = "drive";
    CHECK(exposedDocument.SetNodeExposure(exposed, exposure));
    const std::vector<std::uint64_t> pastedExposed =
      exposedDocument.PasteNodes(exposedDocument.CopyNodes({exposed}), {10.f, 10.f});
    CHECK_EQ(pastedExposed.size(), std::size_t{1});
    CHECK_EQ(exposedDocument.ExposedParameters().size(), std::size_t{2});

    if (exposedDocument.ExposedParameters().size() == 2)
      CHECK(exposedDocument.ExposedParameters()[0].id !=
            exposedDocument.ExposedParameters()[1].id);
  }

  // The studio archive round-trips the project, main lab file, dependency
  // labs and resources.
  {
    const galah::iplug::StudioProject project = MakeProject();
    std::string error;
    std::vector<unsigned char> archive;
    CHECK(project.SaveArchive(archive, error));
    CHECK(!archive.empty());

    galah::iplug::StudioProject loaded;
    CHECK(loaded.LoadArchive(archive, error));
    CHECK_EQ(loaded.Product().name, std::string("Test Product"));
    CHECK_EQ(loaded.Product().uniqueId, std::string("TstP"));
    CHECK_EQ(loaded.Product().version, std::string("1.2.3"));
    CHECK_EQ(loaded.Product().formats.size(), std::size_t{2});
    CHECK_EQ(loaded.Ui().elements.size(), std::size_t{1});
    CHECK_EQ(loaded.Ui().elements[0].parameter, std::string("drive"));
    CHECK(loaded.Ui().elements[0].centerFill);
    CHECK(loaded.Ui().meter.idealLowDb.has_value());
    CHECK(loaded.Ui().meter.idealHighDb.has_value());
    CHECK_EQ(loaded.Graph().Description().nodes.size(), std::size_t{1});
    CHECK_EQ(loaded.Graph().ExposedParameters().size(), std::size_t{1});
    CHECK_EQ(loaded.Labs().size(), std::size_t{1});
    CHECK_EQ(loaded.Labs().at("components/amp.galahlab.json").size(), std::size_t{3});
    CHECK_EQ(loaded.Resources().size(), std::size_t{1});
    CHECK_EQ(loaded.Resources().at("img/bg.png").size(), std::size_t{4});

    // Saving again is byte-for-byte deterministic.
    std::vector<unsigned char> again;
    CHECK(project.SaveArchive(again, error));
    CHECK(again == archive);
  }

  // Unsafe archive paths are refused; corrupt archives keep the target.
  {
    galah::iplug::StudioProject project = MakeProject();
    project.Resources()["../escape.txt"] = {1};
    std::string error;
    std::vector<unsigned char> archive;
    CHECK(!project.SaveArchive(archive, error));
    CHECK(error.find("unsafe") != std::string::npos);

    galah::iplug::StudioProject loaded = MakeProject();
    const std::string before = loaded.Product().name;
    CHECK(!loaded.LoadArchive({0, 1, 2}, error));
    CHECK_EQ(loaded.Product().name, before);
  }

  // A corrupt payload fails CRC checking rather than loading damaged data.
  {
    const galah::iplug::StudioProject project = MakeProject();
    std::string error;
    std::vector<unsigned char> archive;
    CHECK(project.SaveArchive(archive, error));

    // Flip a byte in the main lab payload (right after its name in the local
    // header).
    const std::string name = "main.galahlab.json";
    const auto found = std::search(archive.begin(), archive.end(), name.begin(), name.end());
    CHECK(found != archive.end());

    if (found != archive.end())
    {
      const std::size_t payload = static_cast<std::size_t>(found - archive.begin()) +
                                  name.size();
      CHECK(payload < archive.size());

      if (payload < archive.size())
        archive[payload] ^= 0xFF;
    }

    galah::iplug::StudioProject loaded;
    CHECK(!loaded.LoadArchive(archive, error));
    CHECK(error.find("CRC") != std::string::npos ||
          error.find("truncated") != std::string::npos);
  }

  // Project JSON writes version 5, upgrades v4, and rejects v1-v3 drafts and
  // newer versions.
  {
    galah::iplug::StudioProject project;
    std::string error;
    CHECK(!project.LoadProjectJson("{\"version\": 99}", error));
    CHECK(error.find("version") != std::string::npos);

    CHECK(!project.LoadProjectJson(
      "{\"version\": 1, \"product\": {\"name\": \"Old\", "
      "\"manufacturer\": \"Mfr\", \"uniqueId\": \"OldP\"}}",
      error));
    CHECK(project.Product().name.empty());

    CHECK(!project.LoadProjectJson(
      "{\"version\": 2, \"product\": {\"name\": \"Draft\", "
      "\"manufacturer\": \"Mfr\", \"uniqueId\": \"DrfT\", "
      "\"version\": \"0.1.0\"}}",
      error));
    CHECK(project.Product().name.empty());

    CHECK(!project.LoadProjectJson(
      "{\"version\": 3, \"product\": {\"name\": \"OldNew\", "
      "\"manufacturer\": \"Mfr\", \"uniqueId\": \"OldN\", "
      "\"version\": \"0.9.0\"}}",
      error));
    CHECK(project.Product().name.empty());

    CHECK(project.LoadProjectJson(
      "{\"version\": 4, \"product\": {\"name\": \"New\", "
      "\"manufacturer\": \"Mfr\", \"uniqueId\": \"NewP\", "
      "\"version\": \"2.4.6\"}}",
      error));
    CHECK_EQ(project.Product().name, std::string("New"));
    CHECK_EQ(project.Product().version, std::string("2.4.6"));
    CHECK(project.SaveProjectJson().find("\"version\": 5") != std::string::npos);
    CHECK(project.SaveProjectJson().find("\"version\": \"2.4.6\"") !=
          std::string::npos);
  }

  // The checked-in BinChicken archive is current and validates against its
  // own exposed parameters/files/actions.
  {
#ifdef GALAH_SOURCE_DIR
    const std::string file =
      std::string(GALAH_SOURCE_DIR) +
      "/examples/std-effects/BinChicken/BinChicken.galahstudio.zip";
    galah::iplug::StudioProject project;
    std::string error;
    CHECK(project.LoadArchiveFile(file, error));
    CHECK(!project.Ui().elements.empty());
    std::vector<std::string> errors;
    const auto exposed = project.Graph().ExposedParameters();
    CHECK(galah::iplug::ValidateUi(project.Ui(), exposed,
                                   project.Graph().ExposedFiles(),
                                   project.Graph().ExposedActions(), errors));
    CHECK(errors.empty());
    bool foundDrive = false;

    for (const galah::ExposedParameter& parameter : exposed)
    {
      if (parameter.id == "drive")
      {
        foundDrive = true;
        CHECK_EQ(parameter.name, std::string("Drive"));
      }
    }

    CHECK(foundDrive);
#endif
  }

  // Subgraph paths resolve relative to the containing lab and cannot escape
  // the lab root.
  {
    std::string resolved;
    std::string error;
    CHECK(galah::ResolveSubgraphPath("main.galahlab.json",
                                     "components/amp.galahlab.json", resolved, error));
    CHECK_EQ(resolved, std::string("components/amp.galahlab.json"));
    CHECK(galah::ResolveSubgraphPath("components/amp.galahlab.json",
                                     "../shared/eq.galahlab.json", resolved, error));
    CHECK_EQ(resolved, std::string("shared/eq.galahlab.json"));
    CHECK(galah::ResolveSubgraphPath("", "./a/./b.galahlab.json", resolved, error));
    CHECK_EQ(resolved, std::string("a/b.galahlab.json"));
    CHECK(!galah::ResolveSubgraphPath("main.galahlab.json", "../escape.galahlab.json",
                                      resolved, error));
    CHECK(!galah::ResolveSubgraphPath("main.galahlab.json", "/abs.galahlab.json",
                                      resolved, error));
    CHECK(!galah::ResolveSubgraphPath("main.galahlab.json", "C:/abs.galahlab.json",
                                      resolved, error));
    CHECK(!galah::ResolveSubgraphPath("main.galahlab.json", "", resolved, error));
  }

  // Exploding a subgraph replaces the node with fresh-id cloned inner nodes and
  // reconnects external wires through the referenced graph inputs/outputs.
  {
    galah::GraphDesc referenced;
    galah::NodeDesc inner;
    inner.id = 9;
    inner.typeId = "gain";
    inner.parameters = {{"gain", 0.5}};
    referenced.nodes = {inner};
    referenced.inputs = {{0, 0, galah::ChannelLayout::Mono}};
    referenced.outputs = {{0, 0}};

    galah::iplug::GraphDocument document;
    const std::uint64_t src = document.AddNode("gain", {0.f, 0.f});
    const std::uint64_t sub = document.AddNode("subgraph", {100.f, 0.f});
    const std::uint64_t dest = document.AddNode("gain", {200.f, 0.f});
    CHECK(document.SetNodeSubgraph(sub, "components/gain.galahlab.json"));
    CHECK(document.Connect(src, 0, sub, 0));
    CHECK(document.Connect(sub, 0, dest, 0));
    CHECK(document.SetGraphInput(src, 0));
    CHECK(document.SetGraphOutput(dest, 0));

    CHECK(document.ExplodeSubgraph(sub, referenced));
    CHECK_EQ(document.Description().nodes.size(), std::size_t{3});
    CHECK_EQ(document.Description().wires.size(), std::size_t{2});
    CHECK_EQ(document.Description().nodes[0].id, src);
    CHECK_EQ(document.Description().nodes[1].id, dest);
    const std::uint64_t childId = document.Description().nodes[2].id;
    CHECK(childId != src && childId != dest && childId != sub);
    CHECK_EQ(document.Description().nodes[2].typeId, std::string("gain"));
    CHECK_EQ(document.Description().nodes[2].parameters[0].value, 0.5);

    if (document.Description().wires.size() == 2)
    {
      CHECK_EQ(document.Description().wires[0].fromNode, 0);
      CHECK_EQ(document.Description().wires[0].toNode, 2);
      CHECK_EQ(document.Description().wires[1].fromNode, 2);
      CHECK_EQ(document.Description().wires[1].toNode, 1);
    }

    CHECK_EQ(document.Description().inputs[0].node, 0);
    CHECK_EQ(document.Description().outputs[0].node, 1);
    CHECK_NEAR(document.NodePosition(childId).x, 380.f, 1e-6f);
    CHECK(!document.ExplodeSubgraph(src, referenced));
  }
}


