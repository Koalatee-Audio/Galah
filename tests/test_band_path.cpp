// Assembles one full band path the way a product would: split -> per-band NAM
// model -> post filter -> gain -> mix -> stereo IR output. The point is that
// every piece is a Galah processor (or a composite of them); no product code is
// involved. Dropbear Loader integration follows later in its own repository.

#include "galah/BandSplitter.h"
#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galahnam/NamProcessors.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
std::string ModelPath(const char* name)
{
  return std::string(GALAH_NAM_MODELS_DIR) + "/" + name;
}

bool WriteTestWav(const std::filesystem::path& path, int channels)
{
  constexpr int kFrames = 32;
  constexpr int kSampleRate = 48000;
  std::vector<short> samples(static_cast<std::size_t>(kFrames * channels), 0);
  samples[0] = 30000;
  samples[1] = 12000;

  if (channels == 2)
  {
    samples[2] = 8000;
    samples[5] = -4000;
  }

  std::ofstream stream(path, std::ios::binary);

  if (!stream)
    return false;

  const int blockAlign = channels * 2;
  const int dataBytes = kFrames * blockAlign;
  const auto write32 = [&stream](int value) { stream.write(reinterpret_cast<const char*>(&value), 4); };
  const auto write16 = [&stream](short value) { stream.write(reinterpret_cast<const char*>(&value), 2); };

  stream.write("RIFF", 4);
  write32(36 + dataBytes);
  stream.write("WAVE", 4);
  stream.write("fmt ", 4);
  write32(16);
  write16(1);
  write16(static_cast<short>(channels));
  write32(kSampleRate);
  write32(kSampleRate * blockAlign);
  write16(static_cast<short>(blockAlign));
  write16(16);
  stream.write("data", 4);
  write32(dataBytes);

  for (const short sample : samples)
    write16(sample);

  return stream.good();
}

struct StereoResult
{
  std::vector<double> left;
  std::vector<double> right;
};

StereoResult RunPath(galah::RuntimeGraph& graph, const std::vector<double>& input)
{
  const int frames = static_cast<int>(input.size());
  std::vector<double> inputCopy = input;
  double* inputChannels[1] = {inputCopy.data()};
  galah::AudioBlock inputBlock{inputChannels, 1, frames};
  galah::AudioBlock* inputPointers[1] = {&inputBlock};

  StereoResult result{std::vector<double>(input.size(), 0.0), std::vector<double>(input.size(), 0.0)};
  double* outputChannels[2] = {result.left.data(), result.right.data()};
  galah::AudioBlock outputBlock{outputChannels, 2, frames};
  galah::AudioBlock* outputPointers[1] = {&outputBlock};

  graph.Process(galah::ProcessContext{frames}, inputPointers, outputPointers);
  return result;
}

std::vector<double> TestSignal(int frames)
{
  std::vector<double> signal(static_cast<std::size_t>(frames));

  for (int frame = 0; frame < frames; ++frame)
    signal[static_cast<std::size_t>(frame)] = 0.5 * std::sin(0.05 * frame) + 0.25 * std::cos(0.011 * frame);

  return signal;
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

bool Same(const std::vector<double>& a, const std::vector<double>& b)
{
  if (a.size() != b.size())
    return false;

  for (std::size_t index = 0; index < a.size(); ++index)
  {
    if (a[index] != b[index])
      return false;
  }

  return true;
}
} // namespace

void RunBandPathChecks()
{
  const std::filesystem::path irPath =
    std::filesystem::temp_directory_path() / "galah_band_path_ir.wav";
  CHECK(WriteTestWav(irPath, 2));

  const std::string modelPath = ModelPath("wavenet.nam");
  const std::string irFilePath = irPath.string();
  const galah::BandSplitterSettings settings{2, 2, 250.0, 2500.0};

  const auto errors = std::make_shared<std::vector<std::string>>();

  galah::ProcessorRegistry registry = galah::MakeBandSplitterRegistry();

  registry.Register("band_splitter", [settings, errors](const galah::NodeDesc&) {
    galah::CompileResult compiled =
      galah::Compile(galah::MakeBandSplitterGraph(settings), galah::MakeBandSplitterRegistry());

    if (!compiled.graph)
      errors->push_back("band_splitter did not compile");

    return std::move(compiled.graph);
  });

  for (int band = 0; band < 3; ++band)
  {
    registry.Register("band_post_filter_" + std::to_string(band),
                      [settings, band, errors](const galah::NodeDesc&) {
                        galah::CompileResult compiled = galah::Compile(
                          galah::MakeBandPostFilterGraph(band, settings),
                          galah::MakeBandSplitterRegistry());

                        if (!compiled.graph)
                          errors->push_back("band_post_filter did not compile");

                        return std::move(compiled.graph);
                      });
  }

  registry.Register("nam_model", [modelPath, errors](const galah::NodeDesc&) {
    auto processor = std::make_unique<galah::NamModelProcessor>();
    std::string error;

    if (!processor->LoadModel(modelPath, error))
      errors->push_back("nam_model: " + error);

    return processor;
  });

  registry.Register("ir", [irFilePath, errors](const galah::NodeDesc&) {
    auto processor = std::make_unique<galah::IrProcessor>();
    std::string error;

    if (!processor->LoadIR(irFilePath, error))
      errors->push_back("ir: " + error);

    return processor;
  });

  registry.Register("mixer3", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(3); });

  // split -> [model -> post -> gain] x3 -> mix -> stereo IR out. The mono
  // mixer output is widened to stereo by the stereo IR file.
  galah::GraphDesc desc;
  desc.nodes = {
    {.typeId = "band_splitter"},      // 0
    {.typeId = "nam_model"},          // 1
    {.typeId = "band_post_filter_0"}, // 2
    {.typeId = "gain"},              // 3
    {.typeId = "nam_model"},          // 4
    {.typeId = "band_post_filter_1"}, // 5
    {.typeId = "gain"},              // 6
    {.typeId = "nam_model"},          // 7
    {.typeId = "band_post_filter_2"}, // 8
    {.typeId = "gain"},              // 9
    {.typeId = "mixer3"},             // 10
    {.typeId = "ir"},                 // 11
  };
  desc.wires = {
    {0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0}, {3, 0, 10, 0},
    {0, 1, 4, 0}, {4, 0, 5, 0}, {5, 0, 6, 0}, {6, 0, 10, 1},
    {0, 2, 7, 0}, {7, 0, 8, 0}, {8, 0, 9, 0}, {9, 0, 10, 2},
    {10, 0, 11, 0},
  };
  desc.inputs = {{0, 0}};
  desc.outputs = {{11, 0}};

  const galah::CompileResult compiled = galah::Compile(desc, registry);
  CHECK(compiled.Succeeded());

  for (const galah::GraphError& error : compiled.errors)
    std::fprintf(stderr, "  compile error: %s\n", error.message.c_str());

  for (const std::string& error : *errors)
    std::fprintf(stderr, "  factory error: %s\n", error.c_str());

  CHECK(errors->empty());

  if (!compiled.graph)
  {
    std::filesystem::remove(irPath);
    return;
  }

  galah::RuntimeGraph& graph = *compiled.graph;
  graph.Prepare({48000.0, 128});

  CHECK_EQ(graph.NumInputPorts(), 1);
  CHECK_EQ(graph.NumOutputPorts(), 1);
  CHECK(graph.OutputLayout(0) == galah::ChannelLayout::Stereo);
  CHECK(graph.LatencySamples() >= 0);

  const std::vector<double> input = TestSignal(128);
  const StereoResult first = RunPath(graph, input);

  bool anyNonZero = false;
  bool allFinite = true;

  for (const double value : first.left)
  {
    anyNonZero = anyNonZero || value != 0.0;
    allFinite = allFinite && std::isfinite(value);
  }

  for (const double value : first.right)
  {
    anyNonZero = anyNonZero || value != 0.0;
    allFinite = allFinite && std::isfinite(value);
  }

  CHECK(allFinite);
  CHECK(anyNonZero);
  CHECK(!Same(first.left, first.right));

  // Parameter paths reach the individual nodes: muting band 0's gain changes
  // the mix.
  const int bandGain = FindParameter(graph, "n3/gain");
  CHECK(bandGain >= 0);

  if (bandGain >= 0)
  {
    graph.SetParameter(bandGain, 0.0);
    const StereoResult muted = RunPath(graph, input);
    CHECK(!Same(first.left, muted.left));
  }

  std::filesystem::remove(irPath);
}
