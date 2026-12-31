#include "galah/LevelCalibrationNodes.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Gain.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "test_harness.h"

#ifdef GALAH_TESTS_HAVE_GALAHHOST
#include "galahhost/StandardRegistry.h"
#endif

namespace
{
constexpr double kPlusSixDb = 6.020599913279624;

galah::NodeDesc Node(std::uint64_t id, const char* type,
                     std::vector<galah::ParameterValue> parameters = {})
{
  galah::NodeDesc node;
  node.id = id;
  node.typeId = type;
  node.parameters = std::move(parameters);
  return node;
}

galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("level_probe", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LevelProbeProcessor>(); });
  registry.Register("level_normalize", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LevelNormalizeProcessor>(); });
  registry.Register("gain_db", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DecibelGainProcessor>(galah::ChannelLayout::Mono); });
  return registry;
}

void FillNormalizeStore(const galah::LevelNormalizeProcessor& processor, double gainDb,
                        galah::ParameterStore& store)
{
  const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
  store.Resize(static_cast<int>(descs.size()));

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
    store.Set(index, descs[static_cast<std::size_t>(index)].defaultValue);

  int gainIndex = -1;

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
  {
    if (descs[static_cast<std::size_t>(index)].id == "gain_db")
      gainIndex = index;
  }

  store.Set(gainIndex, gainDb);
}

void ProcessMono(galah::Processor& processor, const std::vector<double>& input,
                 std::vector<double>& output)
{
  std::vector<double> in = input;
  output.assign(input.size(), 0.0);
  double* inChannels[1] = {in.data()};
  double* outChannels[1] = {output.data()};
  galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  processor.Process(galah::ProcessContext{static_cast<int>(input.size())}, inPointers,
                    outPointers);
}

void ProcessStereo(galah::Processor& processor, const std::vector<double>& leftIn,
                   const std::vector<double>& rightIn, std::vector<double>& leftOut,
                   std::vector<double>& rightOut)
{
  std::vector<double> left = leftIn;
  std::vector<double> right = rightIn;
  leftOut.assign(leftIn.size(), 0.0);
  rightOut.assign(rightIn.size(), 0.0);
  double* inChannels[2] = {left.data(), right.data()};
  double* outChannels[2] = {leftOut.data(), rightOut.data()};
  const int frames = static_cast<int>(leftIn.size());
  galah::AudioBlock inBlock{inChannels, 2, frames};
  galah::AudioBlock outBlock{outChannels, 2, frames};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  processor.Process(galah::ProcessContext{frames}, inPointers, outPointers);
}

void ProcessGraphStereo(galah::RuntimeGraph& graph, const std::vector<double>& leftIn,
                        const std::vector<double>& rightIn, std::vector<double>& leftOut,
                        std::vector<double>& rightOut)
{
  std::vector<double> left = leftIn;
  std::vector<double> right = rightIn;
  leftOut.assign(leftIn.size(), 0.0);
  rightOut.assign(rightIn.size(), 0.0);
  double* inChannels[2] = {left.data(), right.data()};
  double* outChannels[2] = {leftOut.data(), rightOut.data()};
  const int frames = static_cast<int>(leftIn.size());
  galah::AudioBlock inBlock{inChannels, 2, frames};
  galah::AudioBlock outBlock{outChannels, 2, frames};
  galah::AudioBlock* inPointer[1] = {&inBlock};
  galah::AudioBlock* outPointer[1] = {&outBlock};
  graph.Process(galah::ProcessContext{frames}, inPointer, outPointer);
}

bool HasProbeError(const galah::CompileResult& result, const std::string& fragment)
{
  for (const galah::GraphError& error : result.errors)
  {
    if (error.code == galah::GraphErrorCode::InvalidParameter &&
        error.message.find("probe") != std::string::npos &&
        error.message.find(fragment) != std::string::npos)
      return true;
  }

  return false;
}

bool HasError(const galah::CompileResult& result, galah::GraphErrorCode code)
{
  for (const galah::GraphError& error : result.errors)
  {
    if (error.code == code)
      return true;
  }

  return false;
}
} // namespace

void RunLevelNodeChecks()
{
  // level_probe: a layout-flexible, zero-latency, bit-identical passthrough
  // with no parameters.
  {
    galah::LevelProbeProcessor probe;
    CHECK_EQ(std::string(probe.TypeId()), std::string("level_probe"));
    CHECK_EQ(probe.NumInputPorts(), 1);
    CHECK_EQ(probe.NumOutputPorts(), 1);
    CHECK(probe.IsLayoutFlexible());
    CHECK(probe.GetParameterDescs().empty());
    CHECK_EQ(probe.LatencySamples(), 0);

    const std::vector<double> input = {1.0, -0.5, 0.25, -1.0e-7, 0.123456789};
    probe.Prepare({48000.0, 64});
    std::vector<double> output;
    ProcessMono(probe, input, output);

    for (std::size_t index = 0; index < input.size(); ++index)
      CHECK_EQ(output[index], input[index]);

    probe.SetChannelLayout(galah::ChannelLayout::Stereo);
    std::vector<double> leftOut;
    std::vector<double> rightOut;
    const std::vector<double> left = {0.25, -0.75, 0.125};
    const std::vector<double> right = {1.0, 0.5, -0.25};
    ProcessStereo(probe, left, right, leftOut, rightOut);

    for (std::size_t index = 0; index < left.size(); ++index)
    {
      CHECK_EQ(leftOut[index], left[index]);
      CHECK_EQ(rightOut[index], right[index]);
    }
  }

  // level_normalize declares the full calibration contract, with plain
  // language descriptions and labelled stepped values.
  {
    galah::LevelNormalizeProcessor normalize;
    CHECK_EQ(std::string(normalize.TypeId()), std::string("level_normalize"));
    CHECK_EQ(normalize.NumInputPorts(), 1);
    CHECK_EQ(normalize.NumOutputPorts(), 1);
    CHECK(normalize.IsLayoutFlexible());
    CHECK_EQ(normalize.LatencySamples(), 0);

    const std::vector<galah::ParameterDesc> descs = normalize.GetParameterDescs();
    const std::vector<std::string> expectedIds = {
      "probe",       "input_target_db", "output_target_db", "max_gain_db",
      "ceiling_db",  "metric",          "auto_recalibrate", "gain_db",
      "measured_level_db", "measured_peak_db", "gain_clamped"};
    CHECK_EQ(descs.size(), expectedIds.size());

    if (descs.size() != expectedIds.size())
      return;

    for (std::size_t index = 0; index < descs.size(); ++index)
    {
      CHECK_EQ(descs[index].id, expectedIds[index]);
      CHECK(!descs[index].description.empty());
    }

    CHECK_EQ(descs[0].defaultValue, 0.0);
    CHECK(!galah::HasFlag(descs[0].flags, galah::ParameterFlags::Output));

    CHECK_EQ(descs[1].minValue, -60.0);
    CHECK_EQ(descs[1].maxValue, 0.0);
    CHECK_EQ(descs[1].defaultValue, -12.0);
    CHECK_EQ(descs[1].unit, std::string("dB"));

    CHECK_EQ(descs[2].minValue, -60.0);
    CHECK_EQ(descs[2].maxValue, 0.0);
    CHECK_EQ(descs[2].defaultValue, -12.0);
    CHECK_EQ(descs[2].unit, std::string("dB"));

    CHECK_EQ(descs[3].minValue, 0.0);
    CHECK_EQ(descs[3].maxValue, 60.0);
    CHECK_EQ(descs[3].defaultValue, 24.0);
    CHECK_EQ(descs[3].unit, std::string("dB"));

    CHECK_EQ(descs[4].minValue, -24.0);
    CHECK_EQ(descs[4].maxValue, 0.0);
    CHECK_EQ(descs[4].defaultValue, -1.0);
    CHECK_EQ(descs[4].unit, std::string("dB"));

    CHECK(galah::HasFlag(descs[5].flags, galah::ParameterFlags::Stepped));
    CHECK(!galah::HasFlag(descs[5].flags, galah::ParameterFlags::Boolean));
    CHECK_EQ(descs[5].defaultValue, 0.0);
    CHECK_EQ(descs[5].valueLabels.size(), std::size_t{2});
    if (descs[5].valueLabels.size() == 2)
    {
      CHECK_EQ(descs[5].valueLabels[0], std::string("Level"));
      CHECK_EQ(descs[5].valueLabels[1], std::string("Loudness"));
    }

    CHECK(galah::HasFlag(descs[6].flags, galah::ParameterFlags::Stepped));
    CHECK(galah::HasFlag(descs[6].flags, galah::ParameterFlags::Boolean));
    CHECK(!galah::HasFlag(descs[6].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[6].defaultValue, 0.0);
    CHECK_EQ(descs[6].valueLabels.size(), std::size_t{2});
    if (descs[6].valueLabels.size() == 2)
    {
      CHECK_EQ(descs[6].valueLabels[0], std::string("Off"));
      CHECK_EQ(descs[6].valueLabels[1], std::string("On"));
    }

    CHECK_EQ(descs[7].minValue, -60.0);
    CHECK_EQ(descs[7].maxValue, 60.0);
    CHECK_EQ(descs[7].defaultValue, 0.0);
    CHECK_EQ(descs[7].unit, std::string("dB"));
    CHECK(!galah::HasFlag(descs[7].flags, galah::ParameterFlags::Output));

    CHECK(galah::HasFlag(descs[8].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[8].unit, std::string("dB"));
    CHECK(galah::HasFlag(descs[9].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[9].unit, std::string("dB"));

    CHECK(galah::HasFlag(descs[10].flags, galah::ParameterFlags::Output));
    CHECK(galah::HasFlag(descs[10].flags, galah::ParameterFlags::Boolean));
    CHECK(galah::HasFlag(descs[10].flags, galah::ParameterFlags::Stepped));
    CHECK_EQ(descs[10].valueLabels.size(), std::size_t{2});
    if (descs[10].valueLabels.size() == 2)
    {
      CHECK_EQ(descs[10].valueLabels[0], std::string("No"));
      CHECK_EQ(descs[10].valueLabels[1], std::string("Yes"));
    }
  }

  // level_normalize applies gain_db bit-identically at 0 dB, converts dB
  // correctly, processes stereo channels independently and smooths changes
  // over 10 ms.
  {
    galah::LevelNormalizeProcessor normalize;
    galah::ParameterStore store;
    FillNormalizeStore(normalize, 0.0, store);
    normalize.SetParameterValues(store.Data(0));
    normalize.Prepare({48000.0, 512});

    const std::vector<double> input = {1.0, -0.5, 0.25, -2.0};
    std::vector<double> output;
    ProcessMono(normalize, input, output);

    for (std::size_t index = 0; index < input.size(); ++index)
      CHECK_EQ(output[index], input[index]);

    store.Set(7, kPlusSixDb);
    normalize.Prepare({48000.0, 512});
    ProcessMono(normalize, {1.0, -2.0}, output);
    CHECK_NEAR(output[0], 2.0, 1e-12);
    CHECK_NEAR(output[1], -4.0, 1e-12);

    store.Set(7, -kPlusSixDb);
    normalize.Prepare({48000.0, 512});
    ProcessMono(normalize, {1.0, -2.0}, output);
    CHECK_NEAR(output[0], 0.5, 1e-12);
    CHECK_NEAR(output[1], -1.0, 1e-12);

    // 10 ms at 48 kHz is 480 samples: the ramp is audible at the start and
    // reaches the target exactly on its final sample.
    store.Set(7, 0.0);
    normalize.Prepare({48000.0, 512});
    ProcessMono(normalize, {1.0}, output);
    CHECK_NEAR(output[0], 1.0, 1e-12);

    store.Set(7, kPlusSixDb);
    ProcessMono(normalize, std::vector<double>(480, 1.0), output);
    CHECK(output[0] > 1.0);
    CHECK(output[0] < 1.01);
    CHECK_NEAR(output[479], 2.0, 1e-9);

    // Reset settles on the current parameter value without a ramp.
    normalize.Reset();
    ProcessMono(normalize, {1.0}, output);
    CHECK_NEAR(output[0], 2.0, 1e-9);

    // Stereo uses one shared gain and keeps the channels independent.
    normalize.SetChannelLayout(galah::ChannelLayout::Stereo);
    store.Set(7, kPlusSixDb);
    normalize.Prepare({48000.0, 512});
    std::vector<double> leftOut;
    std::vector<double> rightOut;
    ProcessStereo(normalize, {1.0, -0.5}, {0.25, 2.0}, leftOut, rightOut);
    CHECK_NEAR(leftOut[0], 2.0, 1e-12);
    CHECK_NEAR(leftOut[1], -1.0, 1e-12);
    CHECK_NEAR(rightOut[0], 0.5, 1e-12);
    CHECK_NEAR(rightOut[1], 4.0, 1e-12);
  }

  // Graph integration: layout propagates through probe and normalize, valid
  // probe reference compiles, and SetParameter writes through with smoothing.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(11, "level_probe"),
      Node(22, "level_normalize", {{"probe", 11.0}, {"gain_db", kPlusSixDb}}),
    };
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{1, 0}};

    galah::CompileResult result = galah::Compile(desc, MakeRegistry());
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    CHECK(graph.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(graph.OutputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK_EQ(graph.GetParameters().size(), std::size_t{11});
    CHECK_EQ(graph.GetParameters()[0].path, std::string("n1/probe"));
    CHECK_EQ(graph.GetParameters()[7].path, std::string("n1/gain_db"));
    CHECK_EQ(graph.GetParameters()[8].path, std::string("n1/measured_level_db"));
    CHECK_EQ(graph.GetParameters()[9].path, std::string("n1/measured_peak_db"));
    CHECK_EQ(graph.GetParameters()[10].path, std::string("n1/gain_clamped"));

    int gainIndex = -1;

    for (int index = 0; index < graph.NumParameters(); ++index)
    {
      if (graph.GetParameters()[static_cast<std::size_t>(index)].path == "n1/gain_db")
        gainIndex = index;
    }

    CHECK(gainIndex >= 0);
    graph.Prepare({48000.0, 512});

    std::vector<double> leftOut;
    std::vector<double> rightOut;
    ProcessGraphStereo(graph, {1.0, -0.5}, {0.25, 2.0}, leftOut, rightOut);
    CHECK_NEAR(leftOut[0], 2.0, 1e-12);
    CHECK_NEAR(rightOut[1], 4.0, 1e-12);

    graph.SetParameter(gainIndex, 0.0);
    CHECK_EQ(graph.GetParameter(gainIndex), 0.0);
    ProcessGraphStereo(graph, std::vector<double>(480, 1.0), std::vector<double>(480, 1.0),
                       leftOut, rightOut);
    CHECK(leftOut[0] < 2.0);
    CHECK(leftOut[0] > 1.0);
    CHECK_NEAR(leftOut[479], 1.0, 1e-9);
    CHECK_NEAR(rightOut[479], 1.0, 1e-9);
  }

  // Compile validates the probe reference: it must name an existing
  // level_probe node in the same graph.
  {
    const galah::ProcessorRegistry registry = MakeRegistry();

    // Missing probe parameter (defaults to 0) is rejected.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(11, "level_probe"), Node(22, "level_normalize")};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasProbeError(result, "must be"));
    }

    // Referencing an id that does not exist is rejected.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(11, "level_probe"),
                    Node(22, "level_normalize", {{"probe", 99.0}})};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasProbeError(result, "does not exist"));
    }

    // Referencing a node of another type is rejected.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(11, "gain_db"), Node(22, "level_normalize", {{"probe", 11.0}})};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasProbeError(result, "level_probe"));
    }

    // A fractional reference is rejected even when the integer id exists.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(11, "level_probe"),
                    Node(22, "level_normalize", {{"probe", 11.5}})};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasProbeError(result, "must be"));
    }

    // An unassigned (id 0) probe node cannot be referenced.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(0, "level_probe"), Node(22, "level_normalize", {{"probe", 0.0}})};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasProbeError(result, "must be"));
    }

    // A reference outside the declared numeric domain is a domain error.
    {
      galah::GraphDesc desc;
      desc.nodes = {Node(11, "level_probe"),
                    Node(22, "level_normalize", {{"probe", 1.0e16}})};
      desc.wires = {{0, 0, 1, 0}};
      desc.inputs = {{0, 0}};
      desc.outputs = {{1, 0}};
      const galah::CompileResult result = galah::Compile(desc, registry);
      CHECK(!result.Succeeded());
      CHECK(HasError(result, galah::GraphErrorCode::InvalidParameter));
    }
  }

#ifdef GALAH_TESTS_HAVE_GALAHHOST
  // The standard registry registers both calibration node types.
  {
    const galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
    CHECK(registry.Contains("level_probe"));
    CHECK(registry.Contains("level_normalize"));

    galah::NodeDesc probe;
    probe.typeId = "level_probe";
    std::unique_ptr<galah::Processor> probeProcessor = registry.Create(probe);
    CHECK(probeProcessor != nullptr);
    if (probeProcessor)
      CHECK_EQ(std::string(probeProcessor->TypeId()), std::string("level_probe"));

    galah::NodeDesc normalize;
    normalize.typeId = "level_normalize";
    std::unique_ptr<galah::Processor> normalizeProcessor = registry.Create(normalize);
    CHECK(normalizeProcessor != nullptr);
    if (normalizeProcessor)
      CHECK_EQ(std::string(normalizeProcessor->TypeId()), std::string("level_normalize"));
  }
#endif
}
