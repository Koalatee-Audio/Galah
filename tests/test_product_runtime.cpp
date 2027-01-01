#include "galahhost/ProductRuntime.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "galah/GraphJson.h"
#include "galah/GraphState.h"
#include "galah/Logic.h"
#include "galahhost/StandardRegistry.h"
#include "test_harness.h"

namespace
{
using galah::host::ProductRuntime;
using galah::iplug::StudioProject;

std::vector<unsigned char> ArchiveOf(const StudioProject& project)
{
  std::vector<unsigned char> bytes;
  std::string error;
  CHECK(project.SaveArchive(bytes, error));
  return bytes;
}

std::uint64_t AddExposedValue(StudioProject& project, const std::string& id,
                              const std::string& name, double minValue, double maxValue,
                              double value, galah::ParameterFlags flags)
{
  galah::iplug::GraphDocument& graph = project.Graph();
  const std::uint64_t node = graph.AddNode("exposed_value", {0.f, 0.f});
  graph.SetParameter(node, "value", value);

  CHECK(graph.SetNodeName(node, name));
  galah::ExposureConfig config;
  config.id = id;
  config.minValue = minValue;
  config.maxValue = maxValue;
  config.flags = flags;
  CHECK(graph.SetNodeExposure(node, config));
  return node;
}

/**
 * A one-node product: exposed value nodes drive the waveshaper's `oversample`
 * (RequiresPrepare) and `mode` (live) targets through control wires.
 */
StudioProject MakeProject(bool enableShaper = true)
{
  StudioProject project;
  galah::iplug::GraphDocument& graph = project.Graph();
  const std::uint64_t shaper = graph.AddNode("waveshaper", {40.f, 40.f});
  graph.SetGraphInput(shaper, 0);
  graph.SetGraphOutput(shaper, 0);
  graph.SetNodeEnabled(shaper, enableShaper);

  const std::uint64_t oversample = AddExposedValue(
    project, "oversample", "Oversample", 0.0, 2.0, 2.0, galah::ParameterFlags::Stepped);
  CHECK(graph.ConnectControl(oversample, "value", shaper, "oversample"));

  const std::uint64_t mode = AddExposedValue(
    project, "mode", "Mode", 0.0, 3.0, 0.0, galah::ParameterFlags::Stepped);
  CHECK(graph.ConnectControl(mode, "value", shaper, "mode"));

  project.Product().name = "Test Product";
  project.Product().uniqueId = "TstP";
  return project;
}

double DocumentValue(const galah::iplug::GraphDocument& document, const std::string& id)
{
  for (const galah::NodeDesc& node : document.Description().nodes)
    for (const galah::ParameterValue& parameter : node.parameters)
      if (parameter.id == id)
        return parameter.value;

  return std::numeric_limits<double>::quiet_NaN();
}

int ParameterIndexAtPath(const galah::RuntimeGraph& graph, const std::string& path)
{
  for (int index = 0; index < graph.NumParameters(); ++index)
  {
    if (graph.GetParameters()[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

std::vector<unsigned char> ReadBytes(const std::string& path)
{
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

StudioProject MakeCalibrationProject(bool autoRecalibrate, bool exposeGain)
{
  StudioProject project;
  galah::iplug::GraphDocument& graph = project.Graph();
  const std::uint64_t probe = graph.AddNode("level_probe", {0.f, 0.f});
  const std::uint64_t gain = graph.AddNode("gain_db", {100.f, 0.f});
  const std::uint64_t normalize = graph.AddNode("level_normalize", {200.f, 0.f});
  graph.SetParameter(gain, "gain", 6.0);
  graph.SetParameter(normalize, "probe", static_cast<double>(probe));
  graph.SetParameter(normalize, "output_target_db", -20.0);
  if (autoRecalibrate)
    graph.SetParameter(normalize, "auto_recalibrate", 1.0);
  graph.SetState(gain, "tag", "a");
  CHECK(graph.Connect(probe, 0, gain, 0));
  CHECK(graph.Connect(gain, 0, normalize, 0));
  CHECK(graph.SetGraphInput(probe, 0));
  CHECK(graph.SetGraphOutput(normalize, 0));

  if (exposeGain)
  {
    const std::uint64_t exposed =
      AddExposedValue(project, "gain", "Gain", -60.0, 60.0, 0.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(exposed, "value", normalize, "gain_db"));
  }

  project.Product().name = "Calibration Product";
  project.Product().uniqueId = "ClPr";
  return project;
}

std::uint64_t NodeIdOfType(const galah::iplug::GraphDocument& document, const char* type)
{
  for (const galah::NodeDesc& node : document.Description().nodes)
  {
    if (node.typeId == type)
      return node.id;
  }

  return 0;
}

double NodeParameter(const galah::iplug::GraphDocument& document, std::uint64_t nodeId,
                     const std::string& parameterId)
{
  const galah::NodeDesc* node = document.Node(nodeId);

  if (node == nullptr)
    return std::numeric_limits<double>::quiet_NaN();

  for (const galah::ParameterValue& value : node->parameters)
  {
    if (value.id == parameterId)
      return value.value;
  }

  return std::numeric_limits<double>::quiet_NaN();
}

bool WaitForCalibration(ProductRuntime& runtime, ProductRuntime::CalibrationOutcome& outcome)
{
  for (int attempt = 0; attempt < 10000; ++attempt)
  {
    ProductRuntime::CalibrationOutcome polled = runtime.PollCalibration();

    if (polled.completed)
    {
      outcome = polled;
      return true;
    }

    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  return false;
}
} // namespace

void RunProductRuntimeChecks()
{
  const galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
  const galah::ProcessSetup setup{48000.0, 512};

  // An exposed_file selection writes the loader node's state and requests a
  // rebuild; the product runtime exposes the resolved path.
  {
    class ProbeLoader final : public galah::Processor
    {
    public:
      std::string_view TypeId() const override { return "probe_loader"; }
      int NumInputPorts() const override { return 1; }
      int NumOutputPorts() const override { return 1; }
      galah::ChannelLayout InputLayout(int) const override { return galah::ChannelLayout::Mono; }
      galah::ChannelLayout OutputLayout(int) const override { return galah::ChannelLayout::Mono; }
      bool HasFileSlot(std::string_view slot) const override { return slot == "file"; }
      void Prepare(const galah::ProcessSetup&) override {}
      void Reset() override {}
      void Process(const galah::ProcessContext& context, galah::AudioBlock* const* inputs,
                   galah::AudioBlock* const* outputs) override
      {
        for (int frame = 0; frame < context.numFrames; ++frame)
          outputs[0]->Channel(0)[frame] = inputs[0]->Channel(0)[frame];
      }
    };

    galah::ProcessorRegistry probeRegistry;
    probeRegistry.Register("exposed_file",
                           [](const galah::NodeDesc&) {
                             return std::make_unique<galah::ExposedFileNode>();
                           });
    probeRegistry.Register("probe_loader",
                           [](const galah::NodeDesc&) {
                             return std::make_unique<ProbeLoader>();
                           });

    StudioProject project;
    project.Product().name = "File Test";
    project.Product().uniqueId = "FlTe";
    galah::iplug::GraphDocument& document = project.Graph();
    const std::uint64_t exposed = document.AddNode("exposed_file", {0.f, 0.f});
    const std::uint64_t loader = document.AddNode("probe_loader", {100.f, 0.f});
    galah::FileExposureConfig config;
    config.id = "model";
    config.extension = "nam";
    CHECK(document.SetNodeName(exposed, "Amp model"));
    CHECK(document.SetNodeFileExposure(exposed, config));
    CHECK(document.ConnectFile(exposed, loader, "file"));
    document.SetGraphInput(loader, 0);
    document.SetGraphOutput(loader, 0);

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK_EQ(runtime.ExposedFiles().size(), std::size_t{1});
    CHECK(runtime.ExposedFilePath("model").empty());
    CHECK(runtime.Prepare(probeRegistry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    CHECK(!runtime.SetExposedFile("missing", "C:/models/other.nam"));
    CHECK(runtime.SetExposedFile("model", "C:/models/amp.nam"));
    CHECK(runtime.RebuildRequested());
    CHECK_EQ(runtime.ExposedFilePath("model"), std::string("C:/models/amp.nam"));
    CHECK_EQ(runtime.Document().Description().nodes[1].state.at("file"),
             std::string("C:/models/amp.nam"));

    CHECK(runtime.Rebuild(probeRegistry, setup, error));
    CHECK(!runtime.RebuildRequested());
    CHECK(runtime.Graph() != nullptr);
    CHECK_EQ(runtime.Graph()->GetDescription().nodes[1].state.at("file"),
             std::string("C:/models/amp.nam"));
  }

  // Host parameter order follows exposed display order, while each parameter
  // keeps addressing its original graph node path.
  {
    StudioProject project = MakeProject();
    galah::iplug::GraphDocument& document = project.Graph();
    const std::vector<std::uint64_t> exposedIds = document.ExposedNodeIds();
    CHECK_EQ(exposedIds.size(), std::size_t{2});

    if (exposedIds.size() == 2)
    {
      CHECK_EQ(document.Node(exposedIds[0])->exposure.id, std::string("oversample"));
      CHECK_EQ(document.Node(exposedIds[1])->exposure.id, std::string("mode"));
      CHECK(document.MoveExposedNode(exposedIds[1], -1));
      const std::vector<galah::ExposedParameter> parameters = document.ExposedParameters();
      CHECK_EQ(parameters.size(), std::size_t{2});

      if (parameters.size() == 2)
      {
        CHECK_EQ(parameters[0].id, std::string("mode"));
        CHECK_EQ(parameters[1].id, std::string("oversample"));
      }
    }

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.ParameterIds() == std::vector<std::string>({"mode", "oversample"}));
    CHECK_EQ(runtime.ExposedParameters().size(), std::size_t{2});

    if (runtime.ExposedParameters().size() == 2 && exposedIds.size() == 2)
    {
      CHECK_EQ(runtime.ExposedParameters()[0].id, std::string("mode"));
      // Paths stay tied to the real graph node indices, not the display order.
      CHECK_EQ(runtime.ExposedParameters()[0].path,
               "n" + std::to_string(document.IndexOf(exposedIds[1])) + "/value");
      CHECK_EQ(runtime.ExposedParameters()[1].path,
               "n" + std::to_string(document.IndexOf(exposedIds[0])) + "/value");
    }

    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const int modeStore = runtime.StoreIndex("mode");
      const int oversampleStore = runtime.StoreIndex("oversample");
      CHECK(modeStore >= 0);
      CHECK(oversampleStore >= 0);
      runtime.SetParameter(0, 2.0);
      runtime.SetParameter(1, 1.0);
      CHECK_NEAR(runtime.Graph()->GetParameter(modeStore), 2.0, 1e-9);
      CHECK_NEAR(runtime.Graph()->GetParameter(oversampleStore), 1.0, 1e-9);
    }

    runtime.Collect();
  }

  // External input layout is supplied per Prepare/Rebuild and is not written
  // into the product document.
  {
    const StudioProject project = MakeProject();
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
      CHECK(runtime.Graph()->InputLayout(0) == galah::ChannelLayout::Mono);

    CHECK(runtime.Prepare(registry, setup, error, galah::ChannelLayout::Stereo));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
      CHECK(runtime.Graph()->InputLayout(0) == galah::ChannelLayout::Stereo);

    CHECK_EQ(runtime.Document().Description().inputs.size(), 1u);

    if (runtime.Document().Description().inputs.size() == 1)
      CHECK(runtime.Document().Description().inputs[0].layout ==
            galah::ChannelLayout::Mono);

    CHECK(runtime.Rebuild(registry, setup, error, galah::ChannelLayout::Mono));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
      CHECK(runtime.Graph()->InputLayout(0) == galah::ChannelLayout::Mono);

    runtime.Collect();
  }

#ifdef GALAH_TESTS_HAVE_NAM
  // Real NAM and IR loaders: selecting a different file through an exposed
  // file and rebuilding actually changes the rendered audio.
  {
    const std::string firstModel = std::string(GALAH_NAM_MODELS_DIR) + "/wavenet.nam";
    const std::string secondModel = std::string(GALAH_NAM_MODELS_DIR) + "/lstm.nam";

    StudioProject project;
    project.Product().name = "Loader Runtime Test";
    project.Product().uniqueId = "LdRt";
    galah::iplug::GraphDocument& document = project.Graph();
    const std::uint64_t loader = document.AddNode("nam_loader", {100.f, 0.f});
    const std::uint64_t exposed = document.AddNode("exposed_file", {0.f, 0.f});
    galah::FileExposureConfig config;
    config.id = "model";
    config.extension = "nam";
    CHECK(document.SetNodeName(exposed, "Amp model"));
    CHECK(document.SetNodeFileExposure(exposed, config));
    CHECK(document.ConnectFile(exposed, loader, "file"));
    CHECK(document.SetState(loader, "file", firstModel));
    document.SetGraphInput(loader, 0);
    document.SetGraphOutput(loader, 0);

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    auto render = [&runtime]()
    {
      galah::RuntimeGraph* graph = runtime.Graph();
      if (graph == nullptr)
        return std::vector<double>{};

      constexpr int frames = 256;
      std::vector<double> input(frames, 0.0);
      std::vector<double> output(frames, 0.0);
      input[0] = 1.0;

      for (int frame = 1; frame < frames; ++frame)
        input[static_cast<std::size_t>(frame)] = 0.25 * std::sin(0.1 * frame);

      double* inChannels[1] = {input.data()};
      double* outChannels[1] = {output.data()};
      galah::AudioBlock inBlock{inChannels, 1, frames};
      galah::AudioBlock outBlock{outChannels, 1, frames};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      graph->Process(galah::ProcessContext{frames}, inputs, outputs);
      return output;
    };

    runtime.Graph()->Prepare(setup);
    const std::vector<double> before = render();
    CHECK(runtime.SetExposedFile("model", secondModel));
    CHECK(runtime.RebuildRequested());
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    const std::vector<double> after = render();

    bool differs = false;

    for (std::size_t index = 0; index < before.size() && index < after.size(); ++index)
    {
      if (std::abs(before[index] - after[index]) > 1e-9)
        differs = true;
    }

    CHECK(differs);
    CHECK(runtime.Graph()->GetDescription().nodes[0].state.at("file") == secondModel);
  }

  // A loader's state["default"] can name a product archive resource. Both NAM
  // and IR defaults load from the archive bytes; a user-selected state["file"]
  // still overrides the default; missing and malformed resources report errors
  // without crashing.
  {
    const std::vector<unsigned char> modelBytes =
      ReadBytes(std::string(GALAH_NAM_MODELS_DIR) + "/wavenet.nam");
    const std::vector<unsigned char> irBytes =
      ReadBytes(std::string(GALAH_SOURCE_DIR) + "/examples/assets/cab.wav");
    const std::string secondModel =
      std::string(GALAH_NAM_MODELS_DIR) + "/lstm.nam";
    CHECK(!modelBytes.empty());
    CHECK(!irBytes.empty());

    StudioProject project;
    project.Product().name = "Bundled Default Test";
    project.Product().uniqueId = "BndD";
    project.Resources()["models/wavenet.nam"] = modelBytes;
    project.Resources()["irs/cab.wav"] = irBytes;

    galah::iplug::GraphDocument& document = project.Graph();
    const std::uint64_t model = document.AddNode("nam_loader", {100.f, 0.f});
    const std::uint64_t ir = document.AddNode("ir_loader", {200.f, 0.f});
    const std::uint64_t modelExposed = document.AddNode("exposed_file", {0.f, 0.f});
    const std::uint64_t irExposed = document.AddNode("exposed_file", {0.f, 120.f});

    galah::FileExposureConfig modelConfig;
    modelConfig.id = "model";
    modelConfig.extension = "nam";
    CHECK(document.SetNodeName(modelExposed, "Amp model"));
    CHECK(document.SetNodeFileExposure(modelExposed, modelConfig));
    CHECK(document.ConnectFile(modelExposed, model, "file"));
    CHECK(document.SetState(model, "default", "resources/models/wavenet.nam"));

    galah::FileExposureConfig irConfig;
    irConfig.id = "ir";
    irConfig.extension = "wav";
    CHECK(document.SetNodeName(irExposed, "Cabinet IR"));
    CHECK(document.SetNodeFileExposure(irExposed, irConfig));
    CHECK(document.ConnectFile(irExposed, ir, "file"));
    CHECK(document.SetState(ir, "default", "resources/irs/cab.wav"));

    document.SetGraphInput(model, 0);
    document.Connect(model, 0, ir, 0);
    document.SetGraphOutput(ir, 0);

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.ExposedFilePath("model") == "resources/models/wavenet.nam");
    CHECK(runtime.ExposedFilePath("ir") == "resources/irs/cab.wav");
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    auto render = [&runtime]()
    {
      std::vector<double> output;
      galah::RuntimeGraph* graph = runtime.Graph();

      if (graph == nullptr)
        return output;

      constexpr int frames = 256;
      std::vector<double> input(frames, 0.0);
      output.assign(frames, 0.0);
      input[0] = 1.0;

      for (int frame = 1; frame < frames; ++frame)
        input[static_cast<std::size_t>(frame)] =
          0.25 * std::sin(0.1 * frame);

      double* inChannels[1] = {input.data()};
      double* outChannels[1] = {output.data()};
      galah::AudioBlock inBlock{inChannels, 1, frames};
      galah::AudioBlock outBlock{outChannels, 1, frames};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      graph->Process(galah::ProcessContext{frames}, inputs, outputs);
      return output;
    };

    const std::vector<double> defaultOutput = render();
    bool nonZero = false;
    bool finite = true;

    for (const double value : defaultOutput)
    {
      if (!std::isfinite(value))
        finite = false;
      if (std::abs(value) > 1e-9)
        nonZero = true;
    }

    CHECK(finite);
    CHECK(nonZero);

    // A user selection overrides the bundled default while keeping it in state.
    CHECK(runtime.SetExposedFile("model", secondModel));
    CHECK(runtime.RebuildRequested());
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK(runtime.ExposedFilePath("model") == secondModel);
    CHECK(runtime.ExposedFilePath("ir") == "resources/irs/cab.wav");
    const std::vector<double> selectedOutput = render();
    bool differs = false;

    for (std::size_t index = 0;
         index < defaultOutput.size() && index < selectedOutput.size(); ++index)
    {
      if (std::abs(defaultOutput[index] - selectedOutput[index]) > 1e-9)
        differs = true;
    }

    CHECK(differs);
    CHECK(runtime.Graph()->GetDescription().nodes[0].state.at("file") == secondModel);
    CHECK(runtime.Graph()->GetDescription().nodes[0].state.at("default") ==
          "resources/models/wavenet.nam");
    runtime.Collect();

    // Missing archive resources are reported and leave a usable graph.
    {
      StudioProject missingProject;
      missingProject.Product().name = "Missing Resource Test";
      missingProject.Product().uniqueId = "MssR";
      const std::uint64_t loader = missingProject.Graph().AddNode("nam_loader", {0.f, 0.f});
      CHECK(missingProject.Graph().SetState(loader, "default",
                                            "resources/models/missing.nam"));
      missingProject.Graph().SetGraphInput(loader, 0);
      missingProject.Graph().SetGraphOutput(loader, 0);

      ProductRuntime missingRuntime;
      std::string missingError;
      CHECK(missingRuntime.LoadArchive(ArchiveOf(missingProject), missingError));
      CHECK(!missingRuntime.Prepare(registry, setup, missingError));
      CHECK(missingRuntime.Graph() != nullptr);
      CHECK(missingError.find("nam_loader") != std::string::npos);
      CHECK(missingError.find("missing archive resource") != std::string::npos);
      CHECK(missingError.find("resources/models/missing.nam") != std::string::npos);
    }

    // Malformed NAM and IR archive resources are reported without crashing.
    {
      StudioProject brokenProject;
      brokenProject.Product().name = "Malformed Resource Test";
      brokenProject.Product().uniqueId = "MlfR";
      const std::string badNam = "not a nam model";
      const std::string badWav = "not a wav";
      brokenProject.Resources()["models/broken.nam"] =
        std::vector<unsigned char>(badNam.begin(), badNam.end());
      brokenProject.Resources()["irs/broken.wav"] =
        std::vector<unsigned char>(badWav.begin(), badWav.end());

      const std::uint64_t modelLoader =
        brokenProject.Graph().AddNode("nam_loader", {0.f, 0.f});
      CHECK(brokenProject.Graph().SetState(modelLoader, "default",
                                           "resources/models/broken.nam"));
      brokenProject.Graph().SetGraphInput(modelLoader, 0);
      brokenProject.Graph().SetGraphOutput(modelLoader, 0);

      ProductRuntime brokenRuntime;
      std::string brokenError;
      CHECK(brokenRuntime.LoadArchive(ArchiveOf(brokenProject), brokenError));
      CHECK(!brokenRuntime.Prepare(registry, setup, brokenError));
      CHECK(brokenRuntime.Graph() != nullptr);
      CHECK(brokenError.find("nam_loader") != std::string::npos);
      CHECK(brokenError.find("resources/models/broken.nam") != std::string::npos);
      brokenRuntime.Collect();

      StudioProject brokenIrProject;
      brokenIrProject.Product().name = "Malformed IR Resource Test";
      brokenIrProject.Product().uniqueId = "MlIR";
      brokenIrProject.Resources()["irs/broken.wav"] =
        std::vector<unsigned char>(badWav.begin(), badWav.end());
      const std::uint64_t irLoader =
        brokenIrProject.Graph().AddNode("ir_loader", {0.f, 0.f});
      CHECK(brokenIrProject.Graph().SetState(irLoader, "default",
                                             "resources/irs/broken.wav"));
      brokenIrProject.Graph().SetGraphInput(irLoader, 0);
      brokenIrProject.Graph().SetGraphOutput(irLoader, 0);

      ProductRuntime brokenIrRuntime;
      std::string brokenIrError;
      CHECK(brokenIrRuntime.LoadArchive(ArchiveOf(brokenIrProject), brokenIrError));
      CHECK(!brokenIrRuntime.Prepare(registry, setup, brokenIrError));
      CHECK(brokenIrRuntime.Graph() != nullptr);
      CHECK(brokenIrError.find("ir_loader") != std::string::npos);
      CHECK(brokenIrError.find("resources/irs/broken.wav") != std::string::npos);
      brokenIrRuntime.Collect();
    }
  }

  // Host state/presets persist only runtime user selections: design-owned
  // loader defaults and fixed model/IR paths are omitted on capture and
  // overlaid from the current archive on restore.
  {
    const auto makeProject = [](const std::string& namDefault,
                                const std::string& irDefault,
                                const std::string& fixedModel,
                                const std::string& fixedIr)
    {
      StudioProject project;
      project.Product().name = "Design State Test";
      project.Product().uniqueId = "DsSt";
      galah::iplug::GraphDocument& document = project.Graph();
      const std::uint64_t namLoader = document.AddNode("nam_loader", {0.f, 0.f});
      const std::uint64_t irLoader = document.AddNode("ir_loader", {0.f, 80.f});
      const std::uint64_t namModel = document.AddNode("nam_model", {0.f, 160.f});
      const std::uint64_t fixedIrNode = document.AddNode("ir", {0.f, 240.f});

      if (!namDefault.empty())
        CHECK(document.SetState(namLoader, "default", namDefault));
      if (!irDefault.empty())
        CHECK(document.SetState(irLoader, "default", irDefault));
      if (!fixedModel.empty())
        CHECK(document.SetState(namModel, "model", fixedModel));
      if (!fixedIr.empty())
        CHECK(document.SetState(fixedIrNode, "ir", fixedIr));

      return project;
    };

    ProductRuntime runtime;
    std::string error;
    const StudioProject oldProject =
      makeProject("resources/models/old.nam", "resources/irs/old.wav",
                  "C:/models/fixed-old.nam", "C:/irs/fixed-old.wav");
    CHECK(runtime.LoadArchive(ArchiveOf(oldProject), error));

    // Capture removes all design-owned state.
    galah::GraphDesc saved = runtime.CaptureGraph();
    CHECK_EQ(saved.nodes.size(), std::size_t{4});

    for (const galah::NodeDesc& node : saved.nodes)
      CHECK(node.state.empty());

    // Simulate a user selection, which is runtime state and must persist.
    const std::string chosenNam = "C:/Users/test/chosen.nam";
    const std::string chosenIr = "C:/Users/test/chosen.wav";

    for (galah::NodeDesc& node : saved.nodes)
    {
      if (node.typeId == "nam_loader")
        node.state["file"] = chosenNam;
      else if (node.typeId == "ir_loader")
        node.state["file"] = chosenIr;
    }

    // A pre-change payload could carry stale design-owned values as well.
    galah::GraphDesc oldSaved = saved;

    for (galah::NodeDesc& node : oldSaved.nodes)
    {
      if (node.typeId == "nam_loader")
        node.state["default"] = "resources/models/stale.nam";
      else if (node.typeId == "ir_loader")
        node.state["default"] = "resources/irs/stale.wav";
      else if (node.typeId == "nam_model")
        node.state["model"] = "C:/models/stale.nam";
      else if (node.typeId == "ir")
        node.state["ir"] = "C:/irs/stale.wav";
    }

    // Restoring into an updated archive uses the current archive's design
    // state while keeping the saved user selections.
    const StudioProject newProject =
      makeProject("resources/models/new.nam", "resources/irs/new.wav",
                  "C:/models/fixed-new.nam", "C:/irs/fixed-new.wav");
    CHECK(runtime.LoadArchive(ArchiveOf(newProject), error));
    runtime.RestoreGraph(oldSaved);

    for (const galah::NodeDesc& node : runtime.Document().Description().nodes)
    {
      if (node.typeId == "nam_loader")
      {
        CHECK(node.state.at("default") == "resources/models/new.nam");
        CHECK(node.state.at("file") == chosenNam);
      }
      else if (node.typeId == "ir_loader")
      {
        CHECK(node.state.at("default") == "resources/irs/new.wav");
        CHECK(node.state.at("file") == chosenIr);
      }
      else if (node.typeId == "nam_model")
        CHECK(node.state.at("model") == "C:/models/fixed-new.nam");
      else if (node.typeId == "ir")
        CHECK(node.state.at("ir") == "C:/irs/fixed-new.wav");
    }

    // Capture after restore again omits design state.
    const galah::GraphDesc recaptured = runtime.CaptureGraph();

    for (const galah::NodeDesc& node : recaptured.nodes)
    {
      if (node.typeId == "nam_loader")
        CHECK(node.state.at("file") == chosenNam);
      else if (node.typeId == "ir_loader")
        CHECK(node.state.at("file") == chosenIr);

      CHECK(node.state.find("default") == node.state.end());
      CHECK(node.state.find("model") == node.state.end());
      CHECK(node.state.find("ir") == node.state.end());
    }

    // Restoring into an archive that no longer defines a design value removes
    // the stale value instead of resurrecting it from the saved graph.
    const StudioProject emptyProject = makeProject("", "", "", "");
    CHECK(runtime.LoadArchive(ArchiveOf(emptyProject), error));
    runtime.RestoreGraph(oldSaved);

    for (const galah::NodeDesc& node : runtime.Document().Description().nodes)
    {
      CHECK(node.state.find("default") == node.state.end());
      CHECK(node.state.find("model") == node.state.end());
      CHECK(node.state.find("ir") == node.state.end());

      if (node.typeId == "nam_loader")
        CHECK(node.state.at("file") == chosenNam);
      else if (node.typeId == "ir_loader")
        CHECK(node.state.at("file") == chosenIr);
    }
  }
#endif

  // A host parameter change on an exposed value driving a RequiresPrepare
  // target requests a rebuild, keeps every live value and updates the document
  // so the first Prepare() after the rebuild sees the new value.
  {
    const StudioProject project = MakeProject();
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 2);
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int oversample = runtime.StoreIndex("oversample");
    const int mode = runtime.StoreIndex("mode");
    CHECK(oversample >= 0);
    CHECK(mode >= 0);

    // A plain parameter goes straight into the exposed value store: no rebuild.
    runtime.SetParameter(1, 1.0);
    CHECK_EQ(runtime.Graph()->GetParameter(mode), 1.0);
    CHECK(!runtime.RebuildRequested());

    // A parameter driving a RequiresPrepare target asks for a rebuild.
    runtime.SetParameter(0, 0.0);
    CHECK(runtime.RebuildRequested());
    CHECK_EQ(runtime.Graph()->GetParameter(oversample), 0.0);

    galah::RuntimeGraph* before = runtime.BeginBlock();
    CHECK(before != nullptr);

    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());

    galah::RuntimeGraph* after = runtime.BeginBlock();
    CHECK(after != nullptr);
    CHECK(after != before);
    CHECK_EQ(after->GetParameter(ParameterIndexAtPath(*after, "n0/oversample")), 0.0);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("oversample")), 0.0);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("mode")), 1.0);

    // The RequiresPrepare value is persisted in the document so the next
    // Prepare() (a state restore, for example) starts from it too.
    CHECK_EQ(DocumentValue(runtime.Document(), "oversample"), 0.0);

    runtime.Collect();
    CHECK(runtime.Graph() != nullptr);
  }

  // A disabled target keeps its parameter paths in the namespace as inactive:
  // the host-to-store mapping never shifts across a structural switch.
  {
    const StudioProject project = MakeProject(false);
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int target = ParameterIndexAtPath(*runtime.Graph(), "n0/oversample");
    CHECK(target >= 0);

    if (target >= 0)
      CHECK(!runtime.Graph()->GetParameters()[static_cast<std::size_t>(target)].active);

    const int oversampleIndex = runtime.StoreIndex("oversample");
    CHECK(oversampleIndex >= 0);
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK_EQ(runtime.StoreIndex("oversample"), oversampleIndex);
    CHECK(runtime.Graph() != nullptr);
    runtime.Collect();
  }

  // An exposed_output node (meter/logic display) keeps a store index for the
  // UI but takes no host parameter slot.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t gain = graph.AddNode("gain", {40.f, 40.f});
    const std::uint64_t meter = graph.AddNode("meter", {240.f, 40.f});
    graph.SetGraphInput(gain, 0);
    graph.Connect(gain, 0, meter, 0);
    graph.SetGraphOutput(meter, 0);

    const std::uint64_t drive =
      AddExposedValue(project, "drive", "Drive", 0.0, 2.0, 1.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(drive, "value", gain, "gain"));

    const std::uint64_t level = graph.AddNode("exposed_output", {440.f, 40.f});
    graph.SetParameter(level, "value", 0.0);
    CHECK(graph.SetNodeName(level, "Level"));
    galah::ExposureConfig levelConfig;
    levelConfig.id = "level";
    levelConfig.minValue = 0.0;
    levelConfig.maxValue = 1.0;
    CHECK(graph.SetNodeExposure(level, levelConfig));
    CHECK(graph.ConnectControl(meter, "levelL", level, "value"));

    project.Product().name = "Meter Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 1);

    if (!runtime.ParameterIds().empty())
      CHECK_EQ(runtime.ParameterIds()[0], std::string("drive"));

    CHECK(runtime.StoreIndex("level") >= 0);
    CHECK(runtime.StoreIndex("drive") >= 0);

    if (runtime.Graph() != nullptr && runtime.StoreIndex("drive") >= 0)
    {
      runtime.SetParameter(0, 0.5);
      CHECK_EQ(runtime.Graph()->GetParameter(runtime.StoreIndex("drive")), 0.5);
      runtime.Graph()->ProcessControl(galah::ProcessContext{0});
      const int gainIndex = ParameterIndexAtPath(*runtime.Graph(), "n0/gain");
      CHECK(gainIndex >= 0);

      if (gainIndex >= 0)
        CHECK_EQ(runtime.Graph()->GetParameter(gainIndex), 0.5);
    }

    runtime.Collect();
  }

  // Restoring a graph from its JSON (the state path) replaces the project's
  // graph and re-resolves the exposed nodes on the next Prepare().
  {
    const StudioProject project = MakeProject();
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));

    const std::string graph = galah::SaveGraphJson(runtime.Document().Description());
    CHECK(runtime.RestoreGraph(graph, error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.StoreIndex("oversample") >= 0);
    CHECK(runtime.Graph() != nullptr);
  }

  // A bad archive is rejected as a whole and keeps the current project:
  // LoadArchive reports and the project is unchanged.
  {
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(MakeProject()), error));
    const std::string before = runtime.Project().Graph().SaveGraphDocumentJson();
    CHECK(!runtime.LoadArchive(std::vector<unsigned char>{0, 1, 2}, error));
    CHECK(!error.empty());
    CHECK_EQ(runtime.Project().Graph().SaveGraphDocumentJson(), before);
  }

  // The standard registry knows the logic, exposed and core-path nodes.
  {
    const galah::ProcessorRegistry standard = galah::host::MakeStandardRegistry();
    CHECK(standard.Contains("switch_structural"));
    CHECK(standard.Contains("noise_gate"));
    CHECK(standard.Contains("compressor"));
    CHECK(standard.Contains("reverb"));
    CHECK(standard.Contains("level_probe"));
    CHECK(standard.Contains("level_normalize"));
    CHECK(standard.Contains("band_splitter"));
    CHECK(standard.Contains("svf"));
    CHECK(standard.Contains("mixer3"));
    CHECK(standard.Contains("stereo_split"));
    CHECK(standard.Contains("stereo_merge"));
    CHECK(standard.Contains("pan"));
    CHECK(standard.Contains("lfo"));
    CHECK(standard.Contains("envelope_follower"));
    CHECK(standard.Contains("vca"));
    CHECK(standard.Contains("mod_delay"));
    CHECK(standard.Contains("is_mono"));
    CHECK(standard.Contains("is_stereo"));
    CHECK(standard.Contains("oscillator"));
    CHECK(standard.Contains("bitcrusher"));
    CHECK(standard.Contains("pitch_detector"));
    CHECK(standard.Contains("pitch_shift"));
    CHECK(standard.Contains("compare"));
    CHECK(standard.Contains("threshold"));
    CHECK(standard.Contains("logic"));
    CHECK(standard.Contains("lookup"));
    CHECK(standard.Contains("remap"));
    CHECK(standard.Contains("slew"));
    CHECK(standard.Contains("latch"));
    CHECK(standard.Contains("edge"));
    CHECK(standard.Contains("sample_hold"));
    CHECK(standard.Contains("clock"));
    CHECK(standard.Contains("counter"));
    CHECK(standard.Contains("random"));
    CHECK(standard.Contains("exposed_value"));
    CHECK(standard.Contains("exposed_output"));
#ifdef GALAH_HAVE_NAM
    CHECK(standard.Contains("nam_model"));
    CHECK(standard.Contains("ir"));
    CHECK(!standard.Contains("ir_stereo"));
#endif
  }

  // A structural switch driven by an exposed value rebuilds through
  // ProductRuntime: its select parameter requests a rebuild, inactive branch
  // targets report inactive and the host-to-store mapping never shifts.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t sw = graph.AddNode("switch_structural", {40.f, 40.f});
    graph.SetParameter(sw, "outputs", 2.0);
    graph.SetParameter(sw, "select", 0.0);
    const std::uint64_t gainA = graph.AddNode("gain", {240.f, 40.f});
    graph.SetParameter(gainA, "gain", 2.0);
    const std::uint64_t gainB = graph.AddNode("gain", {240.f, 180.f});
    graph.SetParameter(gainB, "gain", 3.0);
    const std::uint64_t mix = graph.AddNode("mixer2", {440.f, 40.f});
    graph.SetParameter(mix, "gain0", 1.0);
    graph.SetParameter(mix, "gain1", 1.0);
    graph.SetGraphInput(sw, 0);
    graph.Connect(sw, 0, gainA, 0);
    graph.Connect(sw, 1, gainB, 0);
    graph.Connect(gainA, 0, mix, 0);
    graph.Connect(gainB, 0, mix, 1);
    graph.SetGraphOutput(mix, 0);

    const std::uint64_t select =
      AddExposedValue(project, "select", "Select", 0.0, 1.0, 0.0, galah::ParameterFlags::Stepped);
    CHECK(graph.ConnectControl(select, "value", sw, "select"));
    const std::uint64_t branchA =
      AddExposedValue(project, "branchA", "Branch A", 0.0, 4.0, 2.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(branchA, "value", gainA, "gain"));
    const std::uint64_t branchB =
      AddExposedValue(project, "branchB", "Branch B", 0.0, 4.0, 3.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(branchB, "value", gainB, "gain"));
    project.Product().name = "Structural Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 3);

    const int storeA = runtime.StoreIndex("branchA");
    const int storeB = runtime.StoreIndex("branchB");
    CHECK(storeA >= 0 && storeB >= 0 && storeA != storeB);

    // Host index 0 is select: changing it requests a rebuild and persists the
    // new switch value into the document.
    runtime.SetParameter(0, 1.0);
    CHECK(runtime.RebuildRequested());
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());
    CHECK_EQ(runtime.StoreIndex("branchA"), storeA);
    CHECK_EQ(runtime.StoreIndex("branchB"), storeB);
    CHECK_EQ(DocumentValue(runtime.Document(), "select"), 1.0);

    const int targetA = ParameterIndexAtPath(*runtime.Graph(), "n1/gain");
    const int targetB = ParameterIndexAtPath(*runtime.Graph(), "n2/gain");
    CHECK(targetA >= 0 && targetB >= 0);

    if (targetA >= 0 && targetB >= 0)
    {
      CHECK(!runtime.Graph()->GetParameters()[static_cast<std::size_t>(targetA)].active);
      CHECK(runtime.Graph()->GetParameters()[static_cast<std::size_t>(targetB)].active);
    }

    runtime.Collect();
  }

  // A packaged subgraph node loads its referenced lab from Labs() and compiles
  // as a nested RuntimeGraph composite with nested parameter paths.
  {
    galah::iplug::GraphDocument innerGraph;
    const std::uint64_t innerGain = innerGraph.AddNode("gain", {0.f, 0.f});
    innerGraph.SetParameter(innerGain, "gain", 0.5);
    innerGraph.SetGraphInput(innerGain, 0);
    innerGraph.SetGraphOutput(innerGain, 0);
    const std::string innerJson = innerGraph.SaveGraphDocumentJson();

    StudioProject project;
    const std::uint64_t sub =
      project.Graph().AddNode("subgraph", {0.f, 0.f});
    CHECK(project.Graph().SetNodeSubgraph(sub, "components/gain.galahlab.json"));
    project.Graph().SetGraphInput(sub, 0);
    project.Graph().SetGraphOutput(sub, 0);
    project.Labs()["components/gain.galahlab.json"] =
      std::vector<unsigned char>(innerJson.begin(), innerJson.end());
    project.Product().name = "Subgraph Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const int innerParam =
        ParameterIndexAtPath(*runtime.Graph(), "n0/n0/gain");
      CHECK(innerParam >= 0);

      auto process = [&runtime](double input)
      {
        double output = 0.0;
        double* inChannels[1] = {&input};
        double* outChannels[1] = {&output};
        galah::AudioBlock inBlock{inChannels, 1, 1};
        galah::AudioBlock outBlock{outChannels, 1, 1};
        galah::AudioBlock* inPointers[1] = {&inBlock};
        galah::AudioBlock* outPointers[1] = {&outBlock};
        runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
        return output;
      };

      CHECK_NEAR(process(2.0), 1.0, 1e-12);

      if (innerParam >= 0)
      {
        runtime.Graph()->SetParameter(innerParam, 0.25);

        // The gain node smooths parameter jumps over 10 ms; render enough
        // samples for the new value to settle.
        std::vector<double> input(1024, 2.0);
        std::vector<double> output(1024, 0.0);
        double* inChannels[1] = {input.data()};
        double* outChannels[1] = {output.data()};
        galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
        galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(output.size())};
        galah::AudioBlock* inPointers[1] = {&inBlock};
        galah::AudioBlock* outPointers[1] = {&outBlock};
        runtime.Graph()->Process(galah::ProcessContext{static_cast<int>(input.size())},
                                 inPointers, outPointers);
        CHECK_NEAR(output.back(), 0.5, 1e-3);
      }
    }

    runtime.Collect();
  }

  // A control wire on the parent can bind to an exposed node inside a
  // subgraph: the composite exposes the inner path ("n<inner>/value") as its
  // parameter id, so the inner graph's own control pass follows it.
  {
    galah::iplug::GraphDocument innerGraph;
    const std::uint64_t innerMix = innerGraph.AddNode("exposed_value", {0.f, 0.f});
    innerGraph.SetParameter(innerMix, "value", 0.5);
    galah::ExposureConfig innerExposure;
    innerExposure.id = "innerMix";
    innerExposure.minValue = 0.0;
    innerExposure.maxValue = 1.0;
    CHECK(innerGraph.SetNodeName(innerMix, "Inner Mix"));
    CHECK(innerGraph.SetNodeExposure(innerMix, innerExposure));
    const std::uint64_t innerGain = innerGraph.AddNode("gain", {100.f, 0.f});
    innerGraph.SetParameter(innerGain, "gain", 0.5);
    CHECK(innerGraph.ConnectControl(innerMix, "value", innerGain, "gain"));
    innerGraph.SetGraphInput(innerGain, 0);
    innerGraph.SetGraphOutput(innerGain, 0);
    const std::string innerJson = innerGraph.SaveGraphDocumentJson();

    StudioProject project;
    const std::uint64_t mix =
      AddExposedValue(project, "mix", "Mix", 0.0, 1.0, 0.25, galah::ParameterFlags::None);
    const std::uint64_t sub = project.Graph().AddNode("subgraph", {200.f, 0.f});
    CHECK(project.Graph().SetNodeSubgraph(sub, "components/drive.galahlab.json"));
    CHECK(project.Graph().ConnectControl(mix, "value", sub, "n0/value"));
    project.Graph().SetGraphInput(sub, 0);
    project.Graph().SetGraphOutput(sub, 0);
    project.Labs()["components/drive.galahlab.json"] =
      std::vector<unsigned char>(innerJson.begin(), innerJson.end());
    project.Product().name = "Subgraph Bind Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      CHECK(ParameterIndexAtPath(*runtime.Graph(), "n1/n0/value") >= 0);

      auto render = [&runtime](double input)
      {
        std::vector<double> inputs(1024, input);
        std::vector<double> outputs(1024, 0.0);
        double* inChannels[1] = {inputs.data()};
        double* outChannels[1] = {outputs.data()};
        galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(inputs.size())};
        galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(outputs.size())};
        galah::AudioBlock* inPointers[1] = {&inBlock};
        galah::AudioBlock* outPointers[1] = {&outBlock};
        runtime.Graph()->Process(galah::ProcessContext{static_cast<int>(inputs.size())},
                                 inPointers, outPointers);
        return outputs.back();
      };

      CHECK_NEAR(render(2.0), 0.5, 1e-3);

      runtime.SetParameter(0, 0.75);
      CHECK_NEAR(render(2.0), 1.5, 1e-3);
    }

    runtime.Collect();
  }

  // A subgraph exposes inner exposed_file nodes as file slots ("n<index>");
  // a parent exposed_file wired to that slot writes the parent subgraph state
  // and propagates the path into the inner loader on rebuild.
  {
    class StateGainProcessor final : public galah::Processor
    {
    public:
      explicit StateGainProcessor(double gain) : mGain(gain) {}

      std::string_view TypeId() const override { return "state_gain"; }
      int NumInputPorts() const override { return 1; }
      int NumOutputPorts() const override { return 1; }
      galah::ChannelLayout InputLayout(int) const override { return galah::ChannelLayout::Mono; }
      galah::ChannelLayout OutputLayout(int) const override { return galah::ChannelLayout::Mono; }
      bool HasFileSlot(std::string_view slot) const override { return slot == "file"; }
      void Prepare(const galah::ProcessSetup&) override {}
      void Reset() override {}
      void Process(const galah::ProcessContext& context, galah::AudioBlock* const* inputs,
                   galah::AudioBlock* const* outputs) override
      {
        for (int frame = 0; frame < context.numFrames; ++frame)
          outputs[0]->Channel(0)[frame] = inputs[0]->Channel(0)[frame] * mGain;
      }

    private:
      double mGain = 1.0;
    };

    galah::ProcessorRegistry probeRegistry;
    probeRegistry.Register("exposed_file", [](const galah::NodeDesc&)
                           { return std::make_unique<galah::ExposedFileNode>(); });
    probeRegistry.Register("state_gain", [](const galah::NodeDesc& node)
    {
      const auto it = node.state.find("file");
      const double gain = it != node.state.end() && it->second == "selected.nam" ? 0.5 : 1.0;
      return std::make_unique<StateGainProcessor>(gain);
    });

    galah::iplug::GraphDocument innerGraph;
    const std::uint64_t innerExposed = innerGraph.AddNode("exposed_file", {0.f, 0.f});
    const std::uint64_t innerLoader = innerGraph.AddNode("state_gain", {100.f, 0.f});
    galah::FileExposureConfig innerExposure;
    innerExposure.id = "innerFile";
    innerExposure.extension = ".nam";
    CHECK(innerGraph.SetNodeName(innerExposed, "Inner File"));
    CHECK(innerGraph.SetNodeFileExposure(innerExposed, innerExposure));
    CHECK(innerGraph.SetState(innerLoader, "file", "default.nam"));
    CHECK(innerGraph.ConnectFile(innerExposed, innerLoader, "file"));
    innerGraph.SetGraphInput(innerLoader, 0);
    innerGraph.SetGraphOutput(innerLoader, 0);
    const std::string innerJson = innerGraph.SaveGraphDocumentJson();

    StudioProject project;
    project.Product().name = "Subgraph File Product";
    project.Product().uniqueId = "SbFl";
    const std::uint64_t outerExposed = project.Graph().AddNode("exposed_file", {0.f, 0.f});
    galah::FileExposureConfig outerExposure;
    outerExposure.id = "innerFile";
    outerExposure.extension = ".nam";
    CHECK(project.Graph().SetNodeName(outerExposed, "Inner File"));
    CHECK(project.Graph().SetNodeFileExposure(outerExposed, outerExposure));
    const std::uint64_t sub = project.Graph().AddNode("subgraph", {100.f, 0.f});
    CHECK(project.Graph().SetNodeSubgraph(sub, "inner.galahlab.json"));
    CHECK(project.Graph().ConnectFile(outerExposed, sub, "n0"));
    project.Graph().SetGraphInput(sub, 0);
    project.Graph().SetGraphOutput(sub, 0);
    project.Labs()["inner.galahlab.json"] =
      std::vector<unsigned char>(innerJson.begin(), innerJson.end());

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(probeRegistry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK_EQ(runtime.ExposedFiles().size(), std::size_t{1});
    CHECK(runtime.ExposedFilePath("innerFile").empty());

    if (runtime.Graph() != nullptr)
    {
      auto render = [&runtime]()
      {
        double input = 1.0;
        double output = 0.0;
        double* inChannels[1] = {&input};
        double* outChannels[1] = {&output};
        galah::AudioBlock inBlock{inChannels, 1, 1};
        galah::AudioBlock outBlock{outChannels, 1, 1};
        galah::AudioBlock* inPointers[1] = {&inBlock};
        galah::AudioBlock* outPointers[1] = {&outBlock};
        runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
        return output;
      };

      CHECK_NEAR(render(), 1.0, 1e-12);
      CHECK(runtime.SetExposedFile("innerFile", "selected.nam"));
      CHECK(runtime.RebuildRequested());
      CHECK(runtime.Rebuild(probeRegistry, setup, error));
      CHECK_NEAR(render(), 0.5, 1e-12);
      CHECK_EQ(runtime.Document().Description().nodes[1].state.at("n0"),
               std::string("selected.nam"));
    }

    runtime.Collect();
  }

  // A missing packaged subgraph is reported clearly before compile fails.
  {
    StudioProject project;
    const std::uint64_t sub = project.Graph().AddNode("subgraph", {0.f, 0.f});
    CHECK(project.Graph().SetNodeSubgraph(sub, "components/missing.galahlab.json"));
    project.Graph().SetGraphInput(sub, 0);
    project.Graph().SetGraphOutput(sub, 0);
    project.Product().name = "Missing Subgraph Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(!runtime.Prepare(registry, setup, error));
    CHECK(error.find("subgraph") != std::string::npos);
    CHECK(error.find("missing.galahlab.json") != std::string::npos);
  }

  // An exposed value drives a target parameter through the control pass.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t mixer = graph.AddNode("mixer2", {40.f, 40.f});
    graph.SetParameter(mixer, "gain0", 1.0);
    graph.SetParameter(mixer, "gain1", 0.0);
    graph.SetGraphInput(mixer, 0);
    graph.SetGraphOutput(mixer, 0);

    const std::uint64_t mix =
      AddExposedValue(project, "mix", "Mix", 0.0, 1.0, 0.5, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(mix, "value", mixer, "gain0"));
    project.Product().name = "Mix Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.IsActive("mix"));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const int target = runtime.StoreIndex("mix");
      CHECK(target >= 0);
      double input = 1.0;
      double output = 0.0;
      double* inChannels[1] = {&input};
      double* outChannels[1] = {&output};
      galah::AudioBlock inBlock{inChannels, 1, 1};
      galah::AudioBlock outBlock{outChannels, 1, 1};
      galah::AudioBlock* inPointers[1] = {&inBlock};
      galah::AudioBlock* outPointers[1] = {&outBlock};
      runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
      CHECK_NEAR(output, 0.5, 1e-12);
      runtime.SetParameter(0, 0.25);
      runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
      CHECK_NEAR(output, 0.25, 1e-12);
      CHECK(target >= 0);
    }

    runtime.Collect();
  }

  // Manual calibration action path: async run, apply to the document/live
  // graph and exposed gain, and persist through a graph-state round-trip.
  {
    StudioProject project = MakeCalibrationProject(false, true);
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const std::uint64_t normalizeId = NodeIdOfType(runtime.Document(), "level_normalize");
      const std::uint64_t exposedId = NodeIdOfType(runtime.Document(), "exposed_value");
      CHECK(normalizeId != 0);
      CHECK(exposedId != 0);
      CHECK(runtime.StartCalibration(normalizeId, registry, setup, galah::ChannelLayout::Mono,
                                     error));

      ProductRuntime::CalibrationOutcome outcome;

      if (WaitForCalibration(runtime, outcome))
      {
        CHECK(outcome.applied);
        CHECK(!outcome.stale);
        CHECK(!outcome.autoCalibration);
        CHECK(outcome.appliedNodes == std::vector<std::uint64_t>{normalizeId});
        CHECK(outcome.gainDb < -10.0);
        CHECK(outcome.gainDb > -17.0);
        CHECK_NEAR(NodeParameter(runtime.Document(), normalizeId, "gain_db"), outcome.gainDb,
                   1e-12);
        CHECK_NEAR(NodeParameter(runtime.Document(), normalizeId, "measured_level_db"),
                   outcome.measuredDb, 1e-12);
        CHECK_NEAR(NodeParameter(runtime.Document(), exposedId, "value"), outcome.gainDb,
                   1e-12);

        bool foundGainUpdate = false;

        for (const auto& [id, value] : outcome.exposedUpdates)
        {
          if (id == "gain")
          {
            foundGainUpdate = true;
            CHECK_NEAR(value, outcome.gainDb, 1e-12);
          }
        }

        CHECK(foundGainUpdate);
        CHECK(runtime.CalibrationFingerprint(normalizeId) != 0);

        const int normalizeIndex = runtime.Document().IndexOf(normalizeId);
        const int exposedIndex = runtime.Document().IndexOf(exposedId);
        const int normalizeStore = ParameterIndexAtPath(
          *runtime.Graph(), "n" + std::to_string(normalizeIndex) + "/gain_db");
        const int exposedStore = ParameterIndexAtPath(
          *runtime.Graph(), "n" + std::to_string(exposedIndex) + "/value");
        CHECK(normalizeStore >= 0);
        CHECK(exposedStore >= 0);

        if (normalizeStore >= 0)
          CHECK_NEAR(runtime.Graph()->GetParameter(normalizeStore), outcome.gainDb, 1e-12);

        if (exposedStore >= 0)
          CHECK_NEAR(runtime.Graph()->GetParameter(exposedStore), outcome.gainDb, 1e-12);

        const std::vector<unsigned char> chunk =
          galah::SaveGraphState(runtime.CaptureGraph());
        galah::GraphDesc restoredGraph;
        galah::GraphStateError stateError;
        CHECK(galah::LoadGraphState(chunk, restoredGraph, stateError));

        ProductRuntime restored;
        std::string restoreError;
        CHECK(restored.LoadArchive(ArchiveOf(project), restoreError));
        restored.RestoreGraph(restoredGraph);
        CHECK(restored.Prepare(registry, setup, restoreError));
        CHECK_NEAR(NodeParameter(restored.Document(), normalizeId, "gain_db"), outcome.gainDb,
                   1e-12);
        CHECK_NEAR(NodeParameter(restored.Document(), exposedId, "value"), outcome.gainDb,
                   1e-12);
        restored.Collect();
      }
      else
      {
        CHECK(false);
      }
    }

    runtime.Collect();
  }

  // An exposed action propagated through a subgraph calibrates the inner
  // level_normalize node and stores the result as an override on the parent
  // subgraph node.
  {
    galah::iplug::GraphDocument innerGraph;
    const std::uint64_t innerProbe = innerGraph.AddNode("level_probe", {0.f, 0.f});
    const std::uint64_t innerGain = innerGraph.AddNode("gain_db", {100.f, 0.f});
    const std::uint64_t innerNormalize = innerGraph.AddNode("level_normalize", {200.f, 0.f});
    innerGraph.SetParameter(innerGain, "gain", 6.0);
    innerGraph.SetParameter(innerNormalize, "probe", static_cast<double>(innerProbe));
    innerGraph.SetParameter(innerNormalize, "output_target_db", -20.0);
    CHECK(innerGraph.Connect(innerProbe, 0, innerGain, 0));
    CHECK(innerGraph.Connect(innerGain, 0, innerNormalize, 0));
    innerGraph.SetGraphInput(innerProbe, 0);
    innerGraph.SetGraphOutput(innerNormalize, 0);

    const std::uint64_t innerAction = innerGraph.AddNode("exposed_action", {0.f, 0.f});
    galah::ActionExposureConfig innerActionConfig;
    innerActionConfig.id = "inner_normalize";
    CHECK(innerGraph.SetNodeName(innerAction, "Normalize NAM"));
    CHECK(innerGraph.SetNodeActionExposure(innerAction, innerActionConfig));
    CHECK(innerGraph.ConnectAction(innerAction, innerNormalize, "calibrate"));
    const int innerActionIndex = innerGraph.IndexOf(innerAction);
    const int innerNormalizeIndex = innerGraph.IndexOf(innerNormalize);
    const std::string innerJson = innerGraph.SaveGraphDocumentJson();

    StudioProject project;
    project.Product().name = "Subgraph Calibration Product";
    project.Product().uniqueId = "SbCl";
    const std::uint64_t sub = project.Graph().AddNode("subgraph", {100.f, 0.f});
    CHECK(project.Graph().SetNodeSubgraph(sub, "inner.galahlab.json"));
    project.Graph().SetGraphInput(sub, 0);
    project.Graph().SetGraphOutput(sub, 0);

    const std::uint64_t outerAction = project.Graph().AddNode("exposed_action", {0.f, 0.f});
    galah::ActionExposureConfig outerActionConfig;
    outerActionConfig.id = "normalize_nam";
    CHECK(project.Graph().SetNodeName(outerAction, "Normalize NAM"));
    CHECK(project.Graph().SetNodeActionExposure(outerAction, outerActionConfig));
    CHECK(project.Graph().ConnectAction(
      outerAction, sub, "n" + std::to_string(innerActionIndex)));
    project.Labs()["inner.galahlab.json"] =
      std::vector<unsigned char>(innerJson.begin(), innerJson.end());

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK_EQ(runtime.ExposedActions().size(), std::size_t{1});

    if (!runtime.ExposedActions().empty())
    {
      CHECK_EQ(runtime.ExposedActions()[0].id, std::string("normalize_nam"));
      CHECK_EQ(runtime.ExposedActions()[0].name, std::string("Normalize NAM"));
      CHECK_EQ(runtime.ExposedActions()[0].targetNode,
               runtime.Document().IndexOf(sub));
      CHECK_EQ(runtime.ExposedActions()[0].targetSlot,
               std::string("n") + std::to_string(innerActionIndex));
    }

    if (runtime.Graph() != nullptr)
    {
      CHECK(runtime.StartExposedAction("normalize_nam", registry, setup,
                                       galah::ChannelLayout::Mono, error));
      ProductRuntime::CalibrationOutcome outcome;

      if (WaitForCalibration(runtime, outcome))
      {
        CHECK(outcome.applied);
        CHECK(!outcome.stale);
        CHECK(outcome.gainDb < -10.0);
        CHECK(outcome.gainDb > -17.0);
        const std::string innerGainPath =
          "n" + std::to_string(innerNormalizeIndex) + "/gain_db";
        CHECK_NEAR(NodeParameter(runtime.Document(), sub, innerGainPath),
                   outcome.gainDb, 1e-12);
        const int subIndex = runtime.Document().IndexOf(sub);
        const int liveGain = ParameterIndexAtPath(
          *runtime.Graph(),
          "n" + std::to_string(subIndex) + "/" + innerGainPath);
        CHECK(liveGain >= 0);

        if (liveGain >= 0)
          CHECK_NEAR(runtime.Graph()->GetParameter(liveGain), outcome.gainDb, 1e-12);

        CHECK_NEAR(NodeParameter(runtime.Document(), sub,
                                 "n" + std::to_string(innerNormalizeIndex) +
                                   "/measured_level_db"),
                   outcome.measuredDb, 1e-12);
      }
      else
      {
        CHECK(false);
      }
    }

    runtime.Collect();
  }

  // auto_recalibrate schedules dirty slices on build, skips clean rebuilds and
  // recalibrates after a slice-affecting state change.
  {
    StudioProject project = MakeCalibrationProject(true, false);
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const std::uint64_t normalizeId = NodeIdOfType(runtime.Document(), "level_normalize");
      const std::uint64_t gainId = NodeIdOfType(runtime.Document(), "gain_db");
      CHECK(normalizeId != 0);
      CHECK(gainId != 0);

      ProductRuntime::CalibrationOutcome first;

      if (WaitForCalibration(runtime, first))
      {
        CHECK(first.autoCalibration);
        CHECK(first.applied);
        const std::uint64_t firstFingerprint =
          runtime.CalibrationFingerprint(normalizeId);
        CHECK(firstFingerprint != 0);

        // Rebuilding with the same slice does not schedule another run.
        CHECK(runtime.Rebuild(registry, setup, error));
        CHECK(!runtime.CalibrationBusy());
        bool extraCompleted = false;

        for (int attempt = 0; attempt < 30; ++attempt)
        {
          ProductRuntime::CalibrationOutcome polled = runtime.PollCalibration();
          extraCompleted = extraCompleted || polled.completed;
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }

        CHECK(!extraCompleted);

        // A changed file/state inside the slice dirties the tracked fingerprint.
        galah::GraphDesc changed = runtime.CaptureGraph();

        for (galah::NodeDesc& node : changed.nodes)
        {
          if (node.id == gainId)
            node.state["tag"] = "b";
        }

        runtime.RestoreGraph(changed);
        CHECK(runtime.Rebuild(registry, setup, error));

        ProductRuntime::CalibrationOutcome second;

        if (WaitForCalibration(runtime, second))
        {
          CHECK(second.autoCalibration);
          CHECK(second.applied);
          CHECK(runtime.CalibrationFingerprint(normalizeId) != firstFingerprint);
        }
        else
        {
          CHECK(false);
        }
      }
      else
      {
        CHECK(false);
      }
    }

    runtime.Collect();
  }

  // With auto_recalibrate off nothing is scheduled automatically.
  {
    StudioProject project = MakeCalibrationProject(false, false);
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    bool completed = false;

    for (int attempt = 0; attempt < 30; ++attempt)
    {
      ProductRuntime::CalibrationOutcome polled = runtime.PollCalibration();
      completed = completed || polled.completed;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    CHECK(!completed);
    CHECK(!runtime.CalibrationBusy());
    runtime.Collect();
  }
}
