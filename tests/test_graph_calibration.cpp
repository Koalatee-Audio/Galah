#include "galah/GraphCalibration.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "galah/Delay.h"
#include "galah/Gain.h"
#include "galah/LevelCalibration.h"
#include "galah/LevelCalibrationNodes.h"
#include "galah/Logic.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/Reverb.h"
#include "galah/RuntimeGraph.h"
#include "galah/Switch.h"
#include "test_harness.h"

#ifdef GALAH_TESTS_HAVE_NAM
#include "galahnam/NamProcessors.h"
#endif

#ifdef GALAH_TESTS_HAVE_GALAHHOST
#include "galahhost/ArchiveResources.h"
#include "galahhost/StandardRegistry.h"
#include "galahiplug/CalibrationRunner.h"
#include "galahiplug/GraphDocument.h"
#endif

namespace
{
constexpr double kSampleRate = 48000.0;
constexpr int kMaxBlock = 256;
const galah::ProcessSetup kSetup{kSampleRate, kMaxBlock};

galah::NodeDesc Node(std::uint64_t id, const char* type,
                     std::vector<galah::ParameterValue> parameters = {},
                     std::map<std::string, std::string> state = {})
{
  galah::NodeDesc node;
  node.id = id;
  node.typeId = type;
  node.parameters = std::move(parameters);
  node.state = std::move(state);
  return node;
}

galah::NodeDesc NormalizeNode(std::uint64_t id, std::uint64_t probeId,
                              std::vector<galah::ParameterValue> extra = {})
{
  std::vector<galah::ParameterValue> parameters;
  parameters.push_back({"probe", static_cast<double>(probeId)});
  for (galah::ParameterValue& value : extra)
    parameters.push_back(std::move(value));

  // Always keep probe first; duplicate id would replace the probe reference.
  return Node(id, "level_normalize", std::move(parameters));
}

galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("level_probe", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LevelProbeProcessor>(); });
  registry.Register("level_normalize", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LevelNormalizeProcessor>(); });
  registry.Register("gain_db", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DecibelGainProcessor>(
                        galah::ChannelLayout::Mono); });
  registry.Register("delay", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SampleDelayProcessor>(192000); });
  registry.Register("mixer2", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(2); });
  registry.Register("mixer3", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(3); });
  registry.Register("reverb", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ReverbProcessor>(); });
  registry.Register("exposed_value", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ExposedValueNode>(); });
  registry.Register("switch_structural", [](const galah::NodeDesc& node)
                    { return std::make_unique<galah::SwitchProcessor>(
                        galah::SwitchOutputsFromNode(node), true,
                        galah::SwitchSelectFromNode(node)); });
#ifdef GALAH_TESTS_HAVE_NAM
  registry.Register("nam_model", [](const galah::NodeDesc& node)
  {
    auto processor = std::make_unique<galah::NamModelProcessor>();
    const auto it = node.state.find("model");

    if (it != node.state.end())
    {
      std::string error;

      if (!processor->LoadModel(it->second, error))
        processor->SetDiagnostic(error);
    }

    return processor;
  });
  registry.Register("ir", [](const galah::NodeDesc& node)
  {
    auto processor = std::make_unique<galah::IrProcessor>();
    const auto it = node.state.find("ir");

    if (it != node.state.end())
    {
      std::string error;

      if (!processor->LoadIR(it->second, error))
        processor->SetDiagnostic(error);
    }

    return processor;
  });
#endif
  return registry;
}

std::unique_ptr<galah::RuntimeGraph> CompilePrepared(
  const galah::GraphDesc& desc, const galah::ProcessorRegistry& registry,
  const galah::ProcessSetup& setup = kSetup)
{
  galah::CompileResult compiled = galah::Compile(desc, registry);

  if (!compiled.graph)
  {
    for (const galah::GraphError& error : compiled.errors)
      std::fprintf(stderr, "compile error: %s\n", error.message.c_str());

    return nullptr;
  }

  compiled.graph->Prepare(setup);
  compiled.graph->Reset();
  return std::move(compiled.graph);
}

int FindParameter(const galah::RuntimeGraph& graph, const std::string& path)
{
  const std::vector<galah::ParameterInfo>& parameters = graph.GetParameters();

  for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
  {
    if (parameters[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

bool SetGraphParameter(galah::RuntimeGraph& graph, galah::NodeId node, const char* id, double value)
{
  const std::string path = "n" + std::to_string(node) + "/" + id;
  const int index = FindParameter(graph, path);

  if (index < 0)
    return false;

  graph.SetParameter(index, value);
  return true;
}

void SetSnapshotParameter(galah::GraphDesc& desc, galah::NodeId node, const char* id, double value)
{
  for (galah::ParameterValue& parameter : desc.nodes[static_cast<std::size_t>(node)].parameters)
  {
    if (parameter.id == id)
    {
      parameter.value = value;
      return;
    }
  }

  desc.nodes[static_cast<std::size_t>(node)].parameters.push_back({id, value});
}

galah::CalibrationMeasurement RenderFullGraph(galah::RuntimeGraph& graph,
                                              const galah::ProcessSetup& setup,
                                              double knownTailSeconds)
{
  const galah::CalibrationProbe probe =
    galah::GenerateCalibrationProbe(setup.sampleRate, galah::kCalibrationDefaultInputTargetDb,
                                    graph.InputLayout(0));
  const int tailFrames = galah::CalibrationTailFrames(setup.sampleRate, knownTailSeconds);
  const int latency = std::max(0, graph.LatencySamples());
  const int totalFrames = probe.Frames() + tailFrames + latency;
  const int inputChannels = std::max(1, probe.ChannelCount());
  const int outputChannels = galah::ChannelCount(graph.OutputLayout(0));
  std::vector<std::vector<double>> inputData(
    static_cast<std::size_t>(inputChannels),
    std::vector<double>(static_cast<std::size_t>(totalFrames), 0.0));

  for (int channel = 0; channel < inputChannels; ++channel)
  {
    const int sourceChannel = std::min(channel, probe.ChannelCount() - 1);

    if (sourceChannel >= 0)
    {
      const std::vector<double>& source =
        probe.channels[static_cast<std::size_t>(sourceChannel)];
      std::copy_n(source.begin(), std::min(probe.Frames(), totalFrames),
                  inputData[static_cast<std::size_t>(channel)].begin());
    }
  }

  std::vector<std::vector<double>> outputData(
    static_cast<std::size_t>(outputChannels),
    std::vector<double>(static_cast<std::size_t>(setup.maxBlockSize), 0.0));
  std::vector<double*> outputPointers(static_cast<std::size_t>(outputChannels));

  for (int channel = 0; channel < outputChannels; ++channel)
    outputPointers[static_cast<std::size_t>(channel)] =
      outputData[static_cast<std::size_t>(channel)].data();

  std::vector<double*> inputPointers(static_cast<std::size_t>(inputChannels));
  const int levelFrames =
    galah::CalibrationLevelFrames(probe.Frames(), setup.sampleRate, knownTailSeconds);
  galah::CalibrationMeter meter(setup.sampleRate, graph.OutputLayout(0), latency,
                                levelFrames);
  graph.Reset();

  for (int rendered = 0; rendered < totalFrames;)
  {
    const int frames = std::min(setup.maxBlockSize, totalFrames - rendered);

    for (int channel = 0; channel < inputChannels; ++channel)
    {
      inputPointers[static_cast<std::size_t>(channel)] =
        inputData[static_cast<std::size_t>(channel)].data() + rendered;
    }

    galah::AudioBlock inputBlock{inputPointers.data(), inputChannels, frames};
    galah::AudioBlock outputBlock{outputPointers.data(), outputChannels, frames};
    galah::AudioBlock* inputBlocks[1] = {&inputBlock};
    galah::AudioBlock* outputBlocks[1] = {&outputBlock};
    graph.Process(galah::ProcessContext{frames}, inputBlocks, outputBlocks);
    meter.PushBlock(outputBlock);
    rendered += frames;
  }

  return meter.Finish();
}

bool WriteWav(const std::filesystem::path& path, int channels, int frames = 64)
{
  constexpr int kWavSampleRate = 48000;
  std::vector<short> samples(static_cast<std::size_t>(frames * channels), 0);

  if (channels == 1)
  {
    samples[0] = 30000;
    samples[1] = 15000;
  }
  else
  {
    samples[0 * 2 + 0] = 30000;
    samples[0 * 2 + 1] = 12000;
    samples[2 * 2 + 0] = 8000;
    samples[5 * 2 + 1] = -4000;
  }

  std::ofstream stream(path, std::ios::binary);

  if (!stream)
    return false;

  const int blockAlign = channels * 2;
  const int dataBytes = frames * blockAlign;
  const auto write32 = [&stream](int value)
  { stream.write(reinterpret_cast<const char*>(&value), 4); };
  const auto write16 = [&stream](short value)
  { stream.write(reinterpret_cast<const char*>(&value), 2); };

  stream.write("RIFF", 4);
  write32(36 + dataBytes);
  stream.write("WAVE", 4);
  stream.write("fmt ", 4);
  write32(16);
  write16(1);
  write16(static_cast<short>(channels));
  write32(kWavSampleRate);
  write32(kWavSampleRate * blockAlign);
  write16(static_cast<short>(blockAlign));
  write16(16);
  stream.write("data", 4);
  write32(dataBytes);

  for (const short sample : samples)
    write16(sample);

  return stream.good();
}

void TestGainChainAndLayoutQueries()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 6.0}}),
    NormalizeNode(3, 1, {{"output_target_db", -20.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  CHECK_EQ(live->GetNodeInputPortCount(0), 1);
  CHECK_EQ(live->GetNodeOutputPortCount(0), 1);
  CHECK_EQ(live->GetNodeInputLayout(0, 0), galah::ChannelLayout::Mono);
  CHECK_EQ(live->GetNodeOutputLayout(0, 0), galah::ChannelLayout::Mono);
  CHECK_EQ(live->GetNodeInputPortCount(-1), 0);
  CHECK_EQ(live->GetNodeInputPortCount(99), 0);
  CHECK_EQ(live->GetNodeInputLayout(0, 99), galah::ChannelLayout::Mono);
  CHECK(live->GetNodeDiagnostic(0).empty());
  CHECK_NEAR(live->GetNodeTailSeconds(0), 0.0, 1e-12);
  CHECK_NEAR(live->TailSeconds(), 0.0, 1e-12);

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);

  CHECK_EQ(result.nodes.size(), std::size_t{1});
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  const galah::NodeCalibrationResult& calibrated = result.nodes[0];
  CHECK_EQ(calibrated.node, 2);
  CHECK_EQ(calibrated.stableId, std::uint64_t{3});
  CHECK(calibrated.fingerprint != 0);
  CHECK(calibrated.measuredDb > -7.0);
  CHECK(calibrated.measuredDb < -5.5);
  CHECK_NEAR(calibrated.gainDb, -20.0 - calibrated.measuredDb, 1e-9);
  CHECK(!calibrated.clamped);
  CHECK(result.FindByStableId(3) == &calibrated);
  CHECK(result.FindByNode(2) == &calibrated);
  CHECK(result.FindByStableId(99) == nullptr);

  const galah::GraphCalibrationResult cancelled =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup, []() { return true; });
  CHECK(!cancelled.Succeeded());

  if (!cancelled.nodes.empty())
    CHECK(cancelled.nodes[0].error.find("cancelled") != std::string::npos);

  // Applying the computed gain lands the full graph at the output target.
  CHECK(SetGraphParameter(*live, 2, "gain_db", calibrated.gainDb));
  const galah::CalibrationMeasurement full = RenderFullGraph(*live, kSetup, live->TailSeconds());
  CHECK_NEAR(full.levelDb, -20.0, 0.02);
}

void TestDryUnityChain()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 0.0}}),
    NormalizeNode(3, 1),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  // The dry slice measures the probe without the mandatory silent tail
  // padding, so a unity chain requests exactly 0 dB gain with the default
  // 0 dB ceiling.
  CHECK_NEAR(result.nodes[0].measuredDb, -12.0, 1e-9);
  CHECK_NEAR(result.nodes[0].gainDb, 0.0, 1e-9);
  CHECK(!result.nodes[0].clamped);
  CHECK(result.nodes[0].fingerprint != 0);
}

void TestFrozenControlValues()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 0.0}}),
    NormalizeNode(3, 1, {{"output_target_db", -20.0}}),
    Node(4, "exposed_value", {{"value", 12.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.controlWires = {{3, "value", 1, "gain"}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  // The frozen gain parameter is 0 dB; the control source's +12 dB is not
  // re-evaluated during calibration.
  CHECK(result.nodes[0].measuredDb > -13.0);
  CHECK(result.nodes[0].measuredDb < -11.5);
  CHECK(result.nodes[0].gainDb > -9.0);

  // Control wires and non-slice control sources do not contribute to the
  // slice fingerprint.
  const std::uint64_t baseFingerprint =
    galah::ComputeCalibrationFingerprint(snapshot, *live, 2, kSetup);
  CHECK(baseFingerprint != 0);

  galah::GraphDesc changed = snapshot;
  SetSnapshotParameter(changed, 3, "value", -18.0);
  CHECK_EQ(galah::ComputeCalibrationFingerprint(changed, *live, 2, kSetup), baseFingerprint);
}

void TestParallelBranches()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 6.0}}),
    Node(3, "gain_db", {{"gain", -6.0}}),
    Node(4, "mixer2"),
    NormalizeNode(5, 1, {{"output_target_db", -30.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {0, 0, 2, 0}, {1, 0, 3, 0}, {2, 0, 3, 1}, {3, 0, 4, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{4, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  // +6 dB (2x) plus -6 dB (0.5x) sums to 2.5x (+7.96 dB) over the -12 dB probe.
  CHECK(result.nodes[0].measuredDb > -5.0);
  CHECK(result.nodes[0].measuredDb < -3.5);
  CHECK_NEAR(result.nodes[0].gainDb, -30.0 - result.nodes[0].measuredDb, 1e-9);
  CHECK(!result.nodes[0].clamped);

  const std::uint64_t base =
    galah::ComputeCalibrationFingerprint(snapshot, *live, 4, kSetup);
  galah::GraphDesc changed = snapshot;
  SetSnapshotParameter(changed, 2, "gain", -3.0);
  CHECK(galah::ComputeCalibrationFingerprint(changed, *live, 4, kSetup) != base);

  CHECK(SetGraphParameter(*live, 4, "gain_db", result.nodes[0].gainDb));
  const galah::CalibrationMeasurement full = RenderFullGraph(*live, kSetup, live->TailSeconds());
  CHECK_NEAR(full.levelDb, -30.0, 0.05);
}

void TestInternalFeedback()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "mixer2"),
    Node(3, "delay", {{"delay", 480.0}}),
    Node(4, "gain_db", {{"gain", -6.0}}),
    Node(5, "gain_db", {{"gain", -12.0}}),
    NormalizeNode(6, 1, {{"output_target_db", -20.0}}),
  };
  desc.wires = {
    {0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0},
    {3, 0, 1, 1}, {2, 0, 4, 0}, {4, 0, 5, 0},
  };
  desc.inputs = {{0, 0}};
  desc.outputs = {{5, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  CHECK_EQ(live->GetStats().feedbackWireCount, 1);

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  CHECK(result.nodes[0].fingerprint != 0);
  // The probe arrives at -12 dB, the output gain takes it to -24 dB and the
  // internal echoes add a little energy.
  CHECK(result.nodes[0].measuredDb > -26.0);
  CHECK(result.nodes[0].measuredDb < -20.0);
  CHECK_NEAR(result.nodes[0].gainDb, -20.0 - result.nodes[0].measuredDb, 1e-9);
  CHECK(!result.nodes[0].clamped);

  CHECK(SetGraphParameter(*live, 5, "gain_db", result.nodes[0].gainDb));
  const galah::CalibrationMeasurement full = RenderFullGraph(*live, kSetup, live->TailSeconds());
  CHECK_NEAR(full.levelDb, -20.0, 0.05);
}

void TestIgnoredExternalAndBoundaryWires()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // An audio node outside the slice feeds a mixer input; its external input
  // is not part of the slice and reads as silence during calibration.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "mixer2"),
      NormalizeNode(3, 1, {{"output_target_db", -20.0}}),
      Node(4, "gain_db", {{"gain", 12.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {3, 0, 1, 1}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0}, {3, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (!live)
      return;

    const galah::GraphCalibrationResult result =
      galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
    CHECK(result.Succeeded());

    if (result.nodes.size() == 1)
    {
      CHECK(result.nodes[0].measuredDb > -13.0);
      CHECK(result.nodes[0].measuredDb < -11.5);
      CHECK(result.nodes[0].gainDb > -9.0);
      CHECK(result.nodes[0].gainDb < -6.0);
    }
  }

  // A feedback edge crossing the slice boundary (from the normalize node to
  // a downstream delay that feeds back inside) is dropped. The delay node's
  // now-unwired input reads as silence, so only the probe is measured.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "mixer2"),
      NormalizeNode(3, 1, {{"output_target_db", -20.0}}),
      Node(4, "delay", {{"delay", 480.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0}, {3, 0, 1, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (!live)
      return;

    const galah::GraphCalibrationResult result =
      galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
    CHECK(result.Succeeded());

    if (result.nodes.size() == 1)
    {
      CHECK(result.nodes[0].fingerprint != 0);
      CHECK(result.nodes[0].measuredDb > -13.0);
      CHECK(result.nodes[0].measuredDb < -11.5);
      CHECK(result.nodes[0].gainDb > -9.0);
      CHECK(result.nodes[0].gainDb < -6.0);
    }
  }
}

void TestStructuralEffectiveEnabled()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  auto makeBranchGraph = [](double select)
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "switch_structural", {{"outputs", 2.0}, {"select", select}}),
      Node(3, "gain_db", {{"gain", 6.0}}),
      Node(4, "gain_db", {{"gain", -6.0}}),
      Node(5, "mixer2"),
      NormalizeNode(6, 1, {{"output_target_db", -20.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {1, 1, 3, 0},
                  {2, 0, 4, 0}, {3, 0, 4, 1}, {4, 0, 5, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{5, 0}};
    return desc;
  };

  std::unique_ptr<galah::RuntimeGraph> branchA = CompilePrepared(makeBranchGraph(0.0), registry);
  std::unique_ptr<galah::RuntimeGraph> branchB = CompilePrepared(makeBranchGraph(1.0), registry);
  CHECK(branchA != nullptr);
  CHECK(branchB != nullptr);

  if (!branchA || !branchB)
    return;

  CHECK(branchA->IsNodeEnabled(2));
  CHECK(!branchA->IsNodeEnabled(3));
  CHECK(!branchB->IsNodeEnabled(2));
  CHECK(branchB->IsNodeEnabled(3));

  const galah::GraphDesc snapshotA = branchA->CaptureState();
  const galah::GraphDesc snapshotB = branchB->CaptureState();
  const galah::GraphCalibrationResult resultA =
    galah::CalibrateGraph(snapshotA, *branchA, registry, kSetup);
  const galah::GraphCalibrationResult resultB =
    galah::CalibrateGraph(snapshotB, *branchB, registry, kSetup);
  CHECK(resultA.Succeeded());
  CHECK(resultB.Succeeded());

  if (resultA.nodes.size() != 1 || resultB.nodes.size() != 1)
    return;

  CHECK(resultA.nodes[0].measuredDb > -7.0);
  CHECK(resultA.nodes[0].measuredDb < -5.5);
  CHECK(resultB.nodes[0].measuredDb > -19.0);
  CHECK(resultB.nodes[0].measuredDb < -17.0);
  CHECK(resultA.nodes[0].fingerprint != 0);
  CHECK(resultB.nodes[0].fingerprint != 0);

  const std::uint64_t fingerprintA =
    galah::ComputeCalibrationFingerprint(snapshotA, *branchA, 5, kSetup);
  const std::uint64_t fingerprintB =
    galah::ComputeCalibrationFingerprint(snapshotB, *branchB, 5, kSetup);
  CHECK(fingerprintA != 0);
  CHECK(fingerprintB != 0);
  CHECK(fingerprintA != fingerprintB);

  // A structural switch outside the slice can disable every node inside it.
  galah::GraphDesc outside;
  outside.nodes = {
    Node(1, "switch_structural", {{"outputs", 2.0}, {"select", 0.0}}),
    Node(2, "level_probe"),
    Node(3, "gain_db", {{"gain", 6.0}}),
    NormalizeNode(4, 2, {{"output_target_db", -20.0}}),
  };
  outside.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0}};
  outside.inputs = {{0, 0}};
  outside.outputs = {{3, 0}};

  std::unique_ptr<galah::RuntimeGraph> active = CompilePrepared(outside, registry);
  galah::GraphDesc offDesc = outside;
  SetSnapshotParameter(offDesc, 0, "select", 1.0);
  std::unique_ptr<galah::RuntimeGraph> inactive = CompilePrepared(offDesc, registry);
  CHECK(active != nullptr);
  CHECK(inactive != nullptr);

  if (!active || !inactive)
    return;

  CHECK(active->IsNodeEnabled(1));
  CHECK(!inactive->IsNodeEnabled(1));
  CHECK(!inactive->IsNodeEnabled(2));
  CHECK(!inactive->IsNodeEnabled(3));

  const galah::GraphCalibrationResult activeResult =
    galah::CalibrateGraph(active->CaptureState(), *active, registry, kSetup);
  const galah::GraphCalibrationResult inactiveResult =
    galah::CalibrateGraph(inactive->CaptureState(), *inactive, registry, kSetup);
  CHECK(activeResult.Succeeded());
  CHECK(inactiveResult.Succeeded());

  if (activeResult.nodes.size() == 1 && inactiveResult.nodes.size() == 1)
  {
    CHECK(activeResult.nodes[0].measuredDb > -7.0);
    CHECK(inactiveResult.nodes[0].measuredDb == galah::kCalibrationSilenceDb);
    CHECK(inactiveResult.nodes[0].clamped);
    CHECK_NEAR(inactiveResult.nodes[0].gainDb, galah::kCalibrationDefaultMaxGainDb, 1e-9);
  }

  const std::uint64_t activeFingerprint =
    galah::ComputeCalibrationFingerprint(active->CaptureState(), *active, 3, kSetup);
  const std::uint64_t inactiveFingerprint =
    galah::ComputeCalibrationFingerprint(inactive->CaptureState(), *inactive, 3, kSetup);
  CHECK(activeFingerprint != 0);
  CHECK(inactiveFingerprint != 0);
  CHECK(activeFingerprint != inactiveFingerprint);
}

void TestNestedNormalizersAndCycle()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 6.0}}),
    Node(3, "level_probe"),
    Node(4, "gain_db", {{"gain", 0.0}}),
    NormalizeNode(5, 3, {{"output_target_db", -30.0}}),
    NormalizeNode(6, 1, {{"output_target_db", -40.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0},
                {3, 0, 4, 0}, {4, 0, 5, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{5, 0}};

  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());
  CHECK_EQ(result.nodes.size(), std::size_t{2});

  if (result.nodes.size() != 2)
    return;

  const galah::NodeCalibrationResult* inner = result.FindByStableId(5);
  const galah::NodeCalibrationResult* outer = result.FindByStableId(6);
  CHECK(inner != nullptr);
  CHECK(outer != nullptr);

  if (inner == nullptr || outer == nullptr)
    return;

  CHECK(inner->gainDb < -15.0);
  CHECK(outer->innerNormalizerIds == std::vector<std::uint64_t>{5});
  CHECK(inner->innerNormalizerIds.empty());
  CHECK(outer->measuredDb < -20.0);
  CHECK_NEAR(outer->measuredDb,
             -12.0 + 20.0 * std::log10(2.0) + inner->gainDb, 0.15);
  CHECK_NEAR(outer->gainDb, -40.0 - outer->measuredDb, 1e-9);

  // Changing the inner normalizer's gain changes the outer slice fingerprint
  // but not the inner node's own fingerprint.
  const std::uint64_t outerBase =
    galah::ComputeCalibrationFingerprint(snapshot, *live, 5, kSetup);
  const std::uint64_t innerBase =
    galah::ComputeCalibrationFingerprint(snapshot, *live, 4, kSetup);
  galah::GraphDesc changed = snapshot;
  SetSnapshotParameter(changed, 4, "gain_db", inner->gainDb);
  CHECK(galah::ComputeCalibrationFingerprint(changed, *live, 5, kSetup) != outerBase);
  CHECK_EQ(galah::ComputeCalibrationFingerprint(changed, *live, 4, kSetup), innerBase);

  // Two normalizers whose slices contain each other form a dependency cycle.
  galah::GraphDesc cyclic;
  cyclic.nodes = {
    Node(1, "level_probe"),
    Node(2, "level_probe"),
    Node(3, "mixer2"),
    NormalizeNode(4, 1, {{"output_target_db", -20.0}}),
    Node(5, "delay", {{"delay", 480.0}}),
    Node(6, "mixer2"),
    NormalizeNode(7, 2, {{"output_target_db", -20.0}}),
  };
  cyclic.wires = {
    {0, 0, 2, 0}, {6, 0, 2, 1}, {2, 0, 3, 0},
    {1, 0, 5, 0}, {3, 0, 4, 0}, {4, 0, 5, 1}, {5, 0, 6, 0},
  };
  cyclic.outputs = {{3, 0}};

  std::unique_ptr<galah::RuntimeGraph> cyclicLive = CompilePrepared(cyclic, registry);
  CHECK(cyclicLive != nullptr);

  if (!cyclicLive)
    return;

  const galah::GraphCalibrationResult cyclicResult =
    galah::CalibrateGraph(cyclicLive->CaptureState(), *cyclicLive, registry, kSetup);
  CHECK_EQ(cyclicResult.nodes.size(), std::size_t{2});
  CHECK(!cyclicResult.Succeeded());

  for (const galah::NodeCalibrationResult& node : cyclicResult.nodes)
  {
    CHECK(!node.Succeeded());
    CHECK(node.error.find("level_normalize node") != std::string::npos);
    CHECK(node.error.find("cycle") != std::string::npos);
  }
}

void TestInvalidReferences()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // The probe exists but does not reach the normalize node's input.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "gain_db", {{"gain", 0.0}}),
      NormalizeNode(3, 1),
    };
    desc.wires = {{1, 0, 2, 0}};
    desc.inputs = {{1, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (!live)
      return;

    const galah::GraphDesc snapshot = live->CaptureState();
    const galah::GraphCalibrationResult result =
      galah::CalibrateGraph(snapshot, *live, registry, kSetup);
    CHECK_EQ(result.nodes.size(), std::size_t{1});
    CHECK(!result.Succeeded());

    if (result.nodes.size() == 1)
    {
      CHECK(result.nodes[0].fingerprint == 0);
      CHECK(result.nodes[0].error.find("level_normalize node 2") != std::string::npos);
      CHECK(result.nodes[0].error.find("id 3") != std::string::npos);
    }

    CHECK_EQ(galah::ComputeCalibrationFingerprint(snapshot, *live, 2, kSetup), std::uint64_t{0});
  }

  // A snapshot whose probe reference no longer exists.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node(1, "level_probe"), NormalizeNode(2, 1)};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (!live)
      return;

    galah::GraphDesc snapshot = live->CaptureState();
    SetSnapshotParameter(snapshot, 1, "probe", 999.0);
    const galah::GraphCalibrationResult result =
      galah::CalibrateGraph(snapshot, *live, registry, kSetup);
    CHECK(!result.Succeeded());

    if (result.nodes.size() == 1)
    {
      CHECK(result.nodes[0].error.find("level_normalize node 1") != std::string::npos);
      CHECK(result.nodes[0].error.find("does not exist") != std::string::npos);
    }

    CHECK_EQ(galah::ComputeCalibrationFingerprint(snapshot, *live, 1, kSetup), std::uint64_t{0});
  }

  // An outer normalizer cannot freeze a fresh gain for an inner normalizer
  // whose reference became invalid; the outer node reports the inner failure.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      NormalizeNode(2, 1),
      Node(3, "gain_db", {{"gain", 0.0}}),
      NormalizeNode(4, 1),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{3, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (live)
    {
      galah::GraphDesc snapshot = live->CaptureState();
      SetSnapshotParameter(snapshot, 1, "probe", 999.0);
      const galah::GraphCalibrationResult result =
        galah::CalibrateGraph(snapshot, *live, registry, kSetup);
      CHECK_EQ(result.nodes.size(), std::size_t{2});
      CHECK(!result.Succeeded());

      const galah::NodeCalibrationResult* inner = result.FindByNode(1);
      const galah::NodeCalibrationResult* outer = result.FindByNode(3);
      CHECK(inner != nullptr);
      CHECK(outer != nullptr);

      if (inner != nullptr && outer != nullptr)
      {
        CHECK(!inner->Succeeded());
        CHECK(inner->error.find("level_normalize node 1") != std::string::npos);
        CHECK(!outer->Succeeded());
        CHECK(outer->error.find("level_normalize node 3") != std::string::npos);
        CHECK(outer->error.find("inner level_normalize node 1") != std::string::npos);
      }
    }
  }
}

void TestFingerprintSensitivity()
{
  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "gain_db", {{"gain", 0.0}}),
    NormalizeNode(3, 1, {{"output_target_db", -20.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  const galah::ProcessorRegistry registry = MakeRegistry();
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const galah::GraphDesc snapshot = live->CaptureState();
  const std::uint64_t base =
    galah::ComputeCalibrationFingerprint(snapshot, *live, 2, kSetup);
  CHECK(base != 0);
  CHECK_EQ(galah::ComputeCalibrationFingerprint(snapshot, *live, 1, kSetup), std::uint64_t{0});

  // Names are presentation-only.
  galah::GraphDesc renamed = snapshot;
  renamed.nodes[1].name = "Drive";
  renamed.nodes[2].name = "Target";
  CHECK_EQ(galah::ComputeCalibrationFingerprint(renamed, *live, 2, kSetup), base);

  // The target's own gain is excluded so applying a result stays clean.
  galah::GraphDesc ownGain = snapshot;
  SetSnapshotParameter(ownGain, 2, "gain_db", -12.0);
  CHECK_EQ(galah::ComputeCalibrationFingerprint(ownGain, *live, 2, kSetup), base);

  // Target settings, slice parameters, state and setup all affect it.
  galah::GraphDesc targetChanged = snapshot;
  SetSnapshotParameter(targetChanged, 2, "output_target_db", -18.0);
  CHECK(galah::ComputeCalibrationFingerprint(targetChanged, *live, 2, kSetup) != base);

  galah::GraphDesc parameterChanged = snapshot;
  SetSnapshotParameter(parameterChanged, 1, "gain", 3.0);
  CHECK(galah::ComputeCalibrationFingerprint(parameterChanged, *live, 2, kSetup) != base);

  galah::GraphDesc stateChanged = snapshot;
  stateChanged.nodes[1].state["model"] = "other.nam";
  CHECK(galah::ComputeCalibrationFingerprint(stateChanged, *live, 2, kSetup) != base);

  CHECK(galah::ComputeCalibrationFingerprint(snapshot, *live, 2, {44100.0, kMaxBlock}) != base);
  CHECK(galah::ComputeCalibrationFingerprint(snapshot, *live, 2, {kSampleRate, 512}) != base);

  // The full gain chain is a valid slice for the fingerprint.
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() == 1)
  {
    galah::GraphDesc applied = snapshot;
    SetSnapshotParameter(applied, 2, "gain_db", result.nodes[0].gainDb);
    CHECK_EQ(galah::ComputeCalibrationFingerprint(applied, *live, 2, kSetup),
             result.nodes[0].fingerprint);
  }
}

#ifdef GALAH_TESTS_HAVE_NAM
void TestNamModelAndMissingFile()
{
  const galah::ProcessorRegistry registry = MakeRegistry();
  const std::string modelPath = std::string(GALAH_NAM_MODELS_DIR) + "/wavenet.nam";

  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "nam_model", {}, {{"model", modelPath}}),
      NormalizeNode(3, 1, {{"output_target_db", -30.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (live)
    {
      CHECK(live->GetNodeDiagnostic(1).empty());
      const galah::GraphCalibrationResult result =
        galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
      CHECK(result.Succeeded());

      if (result.nodes.size() == 1)
      {
        CHECK(result.nodes[0].fingerprint != 0);
        CHECK(result.nodes[0].measuredDb > galah::kCalibrationSilenceDb);
        CHECK(std::isfinite(result.nodes[0].gainDb));
        CHECK_NEAR(result.nodes[0].gainDb, -30.0 - result.nodes[0].measuredDb, 1e-9);
      }
    }
  }

  // Missing model files stay silent in live compilation but surface as a
  // calibration diagnostic naming the level_normalize node.
  {
    const std::string missing = "definitely_missing_calibration_model.nam";
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "nam_model", {}, {{"model", missing}}),
      NormalizeNode(3, 1),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (live)
    {
      CHECK(!live->GetNodeDiagnostic(1).empty());
      const galah::GraphCalibrationResult result =
        galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
      CHECK(!result.Succeeded());

      if (result.nodes.size() == 1)
      {
        CHECK(result.nodes[0].error.find("level_normalize node 2") != std::string::npos);
        CHECK(result.nodes[0].error.find("nam_model") != std::string::npos);
      }
    }
  }
}

void TestIrLayoutsAndTail()
{
  const galah::ProcessorRegistry registry = MakeRegistry();
  const std::filesystem::path monoPath =
    std::filesystem::temp_directory_path() / "galah_calibration_mono_ir.wav";
  const std::filesystem::path stereoPath =
    std::filesystem::temp_directory_path() / "galah_calibration_stereo_ir.wav";
  CHECK(WriteWav(monoPath, 1));
  CHECK(WriteWav(stereoPath, 2));

  for (int channels = 1; channels <= 2; ++channels)
  {
    const std::filesystem::path& path = channels == 1 ? monoPath : stereoPath;
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "ir", {}, {{"ir", path.string()}}),
      NormalizeNode(3, 1, {{"output_target_db", -25.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (!live)
      continue;

    const galah::ChannelLayout expectedOutput =
      channels == 2 ? galah::ChannelLayout::Stereo : galah::ChannelLayout::Mono;
    CHECK_EQ(live->GetNodeInputLayout(1, 0), galah::ChannelLayout::Mono);
    CHECK_EQ(live->GetNodeOutputLayout(1, 0), expectedOutput);
    CHECK_EQ(live->GetNodeOutputLayout(2, 0), expectedOutput);
    CHECK_EQ(live->OutputLayout(0), expectedOutput);
    CHECK_NEAR(live->GetNodeTailSeconds(1), 64.0 / 48000.0, 1e-4);
    CHECK_NEAR(live->TailSeconds(), 64.0 / 48000.0, 1e-4);

    const galah::GraphDesc snapshot = live->CaptureState();
    const galah::GraphCalibrationResult result =
      galah::CalibrateGraph(snapshot, *live, registry, kSetup);
    CHECK(result.Succeeded());

    if (result.nodes.size() != 1)
      continue;

    CHECK(result.nodes[0].fingerprint != 0);
    CHECK(result.nodes[0].measuredDb > -20.0);
    CHECK(result.nodes[0].measuredDb < -5.0);
    CHECK_NEAR(result.nodes[0].gainDb, -25.0 - result.nodes[0].measuredDb, 1e-9);
    CHECK(!result.nodes[0].clamped);

    CHECK(SetGraphParameter(*live, 2, "gain_db", result.nodes[0].gainDb));
    const galah::CalibrationMeasurement full =
      RenderFullGraph(*live, kSetup, live->TailSeconds());
    CHECK_NEAR(full.levelDb, -25.0, 0.05);
  }

  // Stereo host input with a mono IR: the scratch slice preserves the live
  // resolved stereo layout all the way through.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "ir", {}, {{"ir", monoPath.string()}}),
      NormalizeNode(3, 1, {{"output_target_db", -25.0}}),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (live)
    {
      CHECK_EQ(live->GetNodeInputLayout(0, 0), galah::ChannelLayout::Stereo);
      CHECK_EQ(live->GetNodeOutputLayout(1, 0), galah::ChannelLayout::Stereo);
      CHECK_EQ(live->OutputLayout(0), galah::ChannelLayout::Stereo);
      const galah::GraphCalibrationResult result =
        galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
      CHECK(result.Succeeded());

      if (result.nodes.size() == 1)
      {
        CHECK(result.nodes[0].measuredDb > -20.0);
        CHECK(result.nodes[0].measuredDb < -5.0);
        CHECK(SetGraphParameter(*live, 2, "gain_db", result.nodes[0].gainDb));
        const galah::CalibrationMeasurement full =
          RenderFullGraph(*live, kSetup, live->TailSeconds());
        CHECK_NEAR(full.levelDb, -25.0, 0.05);
      }
    }
  }

  // Missing IR files surface as calibration diagnostics.
  {
    galah::GraphDesc desc;
    desc.nodes = {
      Node(1, "level_probe"),
      Node(2, "ir", {}, {{"ir", "definitely_missing_calibration_ir.wav"}}),
      NormalizeNode(3, 1),
    };
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
    CHECK(live != nullptr);

    if (live)
    {
      CHECK(!live->GetNodeDiagnostic(1).empty());
      const galah::GraphCalibrationResult result =
        galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
      CHECK(!result.Succeeded());

      if (result.nodes.size() == 1)
      {
        CHECK(result.nodes[0].error.find("level_normalize node 2") != std::string::npos);
        CHECK(result.nodes[0].error.find("ir") != std::string::npos);
      }
    }
  }

  std::filesystem::remove(monoPath);
  std::filesystem::remove(stereoPath);
}

void TestReverbLoudnessTail()
{
  galah::ProcessorRegistry registry = MakeRegistry();

  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "reverb", {{"mode", 1.0}, {"reverb", 35.0}, {"decay", 50.0}}),
    NormalizeNode(3, 1, {{"metric", 1.0}, {"output_target_db", -30.0},
                         {"max_gain_db", 60.0}, {"ceiling_db", 0.0}}),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  const double tail = live->GetNodeTailSeconds(1);
  CHECK(tail > 0.5);
  CHECK(tail < galah::kCalibrationMaxTailSeconds);
  CHECK_NEAR(live->TailSeconds(), tail, 1e-12);
  CHECK(galah::CalibrationTailSeconds(tail) > galah::kCalibrationMinTailSeconds);

  // With gain 0 the live graph is the full slice output; compare the meter's
  // long-tail loudness with a short-tail render and with calibration.
  const galah::CalibrationMeasurement longRender =
    RenderFullGraph(*live, kSetup, tail);
  const galah::CalibrationMeasurement shortRender =
    RenderFullGraph(*live, kSetup, 0.0);
  CHECK(std::fabs(longRender.loudnessDb - shortRender.loudnessDb) > 0.02);

  const galah::GraphDesc snapshot = live->CaptureState();
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  CHECK(result.Succeeded());

  if (result.nodes.size() != 1)
    return;

  CHECK(result.nodes[0].fingerprint != 0);
  CHECK_NEAR(result.nodes[0].measuredDb, longRender.loudnessDb, 0.02);
  CHECK_NEAR(result.nodes[0].gainDb, -30.0 - result.nodes[0].measuredDb, 1e-9);
  CHECK(!result.nodes[0].clamped);

  CHECK(SetGraphParameter(*live, 2, "gain_db", result.nodes[0].gainDb));
  const galah::CalibrationMeasurement full =
    RenderFullGraph(*live, kSetup, live->TailSeconds());
  CHECK_NEAR(full.loudnessDb, -30.0, 0.05);
}
#endif // GALAH_TESTS_HAVE_NAM

#ifdef GALAH_TESTS_HAVE_GALAHHOST
void TestCalibrationRunnerAndApply()
{
  const galah::ProcessorRegistry registry = MakeRegistry();
  galah::iplug::GraphDocument document;
  const std::uint64_t probeId = document.AddNode("level_probe", {20.f, 20.f});
  const std::uint64_t gainId = document.AddNode("gain_db", {160.f, 20.f});
  const std::uint64_t normalizeId = document.AddNode("level_normalize", {300.f, 20.f});
  CHECK(document.Connect(probeId, 0, gainId, 0));
  CHECK(document.Connect(gainId, 0, normalizeId, 0));
  CHECK(document.SetGraphInput(probeId, 0));
  CHECK(document.SetGraphOutput(normalizeId, 0));
  CHECK(document.SetParameter(gainId, "gain", 6.0));
  CHECK(document.SetParameter(normalizeId, "probe", static_cast<double>(probeId)));
  CHECK(document.SetParameter(normalizeId, "output_target_db", -20.0));

  galah::GraphDesc snapshot = document.Description();
  snapshot.inputs.front().layout = galah::ChannelLayout::Mono;
  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(snapshot, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  std::shared_ptr<const galah::RuntimeGraph> clone =
    std::shared_ptr<const galah::RuntimeGraph>(CompilePrepared(snapshot, registry));
  CHECK(clone != nullptr);

  if (!clone)
    return;

  galah::iplug::CalibrationRunner runner;
  bool completed = false;
  galah::iplug::CalibrationCompletion completion;
  int callbacks = 0;

  runner.Start(
    normalizeId, snapshot, clone, registry, kSetup,
    [&](const galah::GraphCalibrationResult& result)
    {
      const galah::GraphDesc current = live->CaptureState();
      return !galah::iplug::ConsistentCalibrationResults(current, *live, kSetup, result,
                                                         normalizeId)
                .empty();
    },
    [&](galah::iplug::CalibrationCompletion value)
    {
      completion = std::move(value);
      completed = true;
      ++callbacks;
    });

  for (int attempt = 0; attempt < 5000 && !completed; ++attempt)
  {
    runner.Poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  CHECK(completed);
  CHECK_EQ(callbacks, 1);
  CHECK(!completion.stale);
  CHECK(!runner.Busy());

  if (completed)
  {
    const galah::NodeCalibrationResult* target =
      completion.result.FindByStableId(normalizeId);
    CHECK(target != nullptr);

    if (target != nullptr && target->Succeeded())
    {
      const std::vector<int> accepted = galah::iplug::ConsistentCalibrationResults(
        live->CaptureState(), *live, kSetup, completion.result, normalizeId);
      CHECK(!accepted.empty());

      const galah::iplug::CalibrationApplyReport report =
        galah::iplug::ApplyCalibrationResults(document, live.get(), completion.result,
                                              accepted, normalizeId);
      CHECK(report.applied);
      CHECK(report.appliedNodes == std::vector<std::uint64_t>{normalizeId});

      const galah::NodeDesc* node = document.Node(normalizeId);
      CHECK(node != nullptr);

      if (node != nullptr)
      {
        double gain = 0.0;

        for (const galah::ParameterValue& parameter : node->parameters)
        {
          if (parameter.id == "gain_db")
            gain = parameter.value;
        }

        CHECK_NEAR(gain, target->gainDb, 1e-12);
      }

      const int normalizeIndex = document.IndexOf(normalizeId);
      const int liveGain =
        galah::FindParameterIndex(*live, "n" + std::to_string(normalizeIndex) + "/gain_db");
      CHECK(liveGain >= 0);

      if (liveGain >= 0)
        CHECK_NEAR(live->GetParameter(liveGain), target->gainDb, 1e-12);
    }
  }

  // A validation failure marks the completion stale but still delivers it.
  completed = false;
  completion = {};
  runner.Start(
    normalizeId, snapshot, clone, registry, kSetup,
    [](const galah::GraphCalibrationResult&) { return false; },
    [&](galah::iplug::CalibrationCompletion value)
    {
      completion = std::move(value);
      completed = true;
    });

  for (int attempt = 0; attempt < 5000 && !completed; ++attempt)
  {
    runner.Poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  CHECK(completed);
  CHECK(completion.stale);

  // Superseding a pending job drops the first result and delivers the second.
  completed = false;
  completion = {};
  callbacks = 0;
  const auto validator = [](const galah::GraphCalibrationResult&) { return true; };
  const auto callback = [&](galah::iplug::CalibrationCompletion value)
  {
    completion = std::move(value);
    completed = true;
    ++callbacks;
  };

  runner.Start(normalizeId, snapshot, clone, registry, kSetup, validator, callback);
  runner.Start(normalizeId, snapshot, clone, registry, kSetup, validator, callback);

  for (int attempt = 0; attempt < 5000 && !completed; ++attempt)
  {
    runner.Poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  CHECK(completed);
  CHECK_EQ(callbacks, 1);

  // Cancelling clears busy state and suppresses the result.
  completed = false;
  callbacks = 0;
  runner.Start(normalizeId, snapshot, clone, registry, kSetup, validator, callback);
  CHECK(runner.Busy());
  runner.Cancel();
  CHECK(!runner.Busy());

  for (int attempt = 0; attempt < 50; ++attempt)
  {
    runner.Poll();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  CHECK(!completed);
  CHECK_EQ(callbacks, 0);

  // A stale fingerprint result is rejected before applying.
  const auto result = galah::CalibrateGraph(snapshot, *live, registry, kSetup);
  galah::GraphDesc changed = snapshot;
  SetSnapshotParameter(changed, 1, "gain", 12.0);
  CHECK(galah::iplug::ConsistentCalibrationResults(changed, *live, kSetup, result,
                                                   normalizeId)
          .empty());
  CHECK(!galah::iplug::ConsistentCalibrationResults(snapshot, *live, kSetup, result,
                                                    normalizeId)
           .empty());
}

#if defined(GALAH_TESTS_HAVE_NAM)
void TestMissingArchiveResource()
{
  galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
  std::vector<std::string> errors;
  galah::host::RegisterArchiveResourceLoaders(
    registry, std::map<std::string, std::vector<unsigned char>>{},
    [&errors](const std::string& message) { errors.push_back(message); });

  galah::GraphDesc desc;
  desc.nodes = {
    Node(1, "level_probe"),
    Node(2, "nam_loader", {}, {{"default", "resources/missing_model.nam"}}),
    NormalizeNode(3, 1),
  };
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  std::unique_ptr<galah::RuntimeGraph> live = CompilePrepared(desc, registry);
  CHECK(live != nullptr);

  if (!live)
    return;

  CHECK(!errors.empty());
  CHECK(!live->GetNodeDiagnostic(1).empty());
  const galah::GraphCalibrationResult result =
    galah::CalibrateGraph(live->CaptureState(), *live, registry, kSetup);
  CHECK(!result.Succeeded());

  if (result.nodes.size() == 1)
  {
    CHECK(result.nodes[0].error.find("level_normalize node 2") != std::string::npos);
    CHECK(result.nodes[0].error.find("missing archive resource") != std::string::npos);
  }
}
#endif
#endif
} // namespace

void RunGraphCalibrationChecks()
{
  TestGainChainAndLayoutQueries();
  TestDryUnityChain();
  TestFrozenControlValues();
  TestParallelBranches();
  TestInternalFeedback();
  TestIgnoredExternalAndBoundaryWires();
  TestStructuralEffectiveEnabled();
  TestNestedNormalizersAndCycle();
  TestInvalidReferences();
  TestFingerprintSensitivity();
#ifdef GALAH_TESTS_HAVE_NAM
  TestNamModelAndMissingFile();
  TestIrLayoutsAndTail();
  TestReverbLoudnessTail();
#endif
#ifdef GALAH_TESTS_HAVE_GALAHHOST
  TestCalibrationRunnerAndApply();
#if defined(GALAH_TESTS_HAVE_NAM)
  TestMissingArchiveResource();
#endif
#endif
}
