#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/Svf.h"
#include "galah/SvfProcessor.h"
#include "test_harness.h"

namespace
{
void FillStore(const galah::Processor& processor,
               const std::vector<std::pair<int, double>>& values, galah::ParameterStore& store)
{
  const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
  store.Resize(static_cast<int>(descs.size()));

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
    store.Set(index, descs[static_cast<std::size_t>(index)].defaultValue);

  for (const auto& [index, value] : values)
    store.Set(index, value);
}

double MaxDifference(const std::vector<double>& a, const std::vector<double>& b)
{
  double diff = 0.0;

  for (std::size_t index = 0; index < std::min(a.size(), b.size()); ++index)
    diff = std::max(diff, std::abs(a[index] - b[index]));

  return diff;
}

std::vector<double> Sine(int frames, double frequency, double amplitude = 1.0)
{
  std::vector<double> values(static_cast<std::size_t>(frames), 0.0);

  for (int frame = 0; frame < frames; ++frame)
    values[static_cast<std::size_t>(frame)] =
      amplitude * std::sin(2.0 * 3.141592653589793 * frequency * frame / 48000.0);

  return values;
}

// Params are in declaration order: mode, frequency, q, gain, mod_depth.
std::vector<double> RunSvf(const std::vector<double>& input,
                           const std::vector<std::pair<int, double>>& params,
                           const std::vector<double>* mod, int chunkSize = 256)
{
  galah::SvfProcessor processor;
  galah::ParameterStore store;
  FillStore(processor, params, store);
  processor.SetParameterValues(store.Data(0));
  processor.Prepare({48000.0, chunkSize});
  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);

  for (int offset = 0; offset < static_cast<int>(input.size()); offset += chunkSize)
  {
    const int chunk = std::min(chunkSize, static_cast<int>(input.size()) - offset);
    double* inChannels[1] = {in.data() + offset};
    galah::AudioBlock inBlock{inChannels, 1, chunk};
    std::vector<double> modChunk;

    if (mod != nullptr)
    {
      modChunk.assign(mod->begin() + offset, mod->begin() + offset + chunk);
    }

    double* modChannels[1] = {modChunk.empty() ? nullptr : modChunk.data()};
    galah::AudioBlock modBlock{modChannels, 1, chunk};
    galah::AudioBlock* inputs[2] = {&inBlock, mod != nullptr ? &modBlock : nullptr};
    double* outChannels[1] = {out.data() + offset};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* outputs[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }

  return out;
}
} // namespace

void RunSvfChecks()
{
  // Parameter metadata: existing modes keep their indices and All-Pass is
  // appended; mod_depth is in octaves, default 0.
  {
    galah::SvfProcessor filter;
    CHECK_EQ(filter.TypeId(), "svf");
    CHECK_EQ(filter.NumInputPorts(), 2);
    CHECK_EQ(filter.NumOutputPorts(), 1);
    CHECK(filter.IsLayoutFlexible());
    CHECK(filter.InputPortName(0).empty());
    CHECK_EQ(filter.InputPortName(1), "Mod");
    CHECK(filter.InputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(filter.InputLayout(1) == galah::ChannelLayout::Mono);
    CHECK(filter.OutputLayoutForInput(0, galah::ChannelLayout::Stereo) ==
          galah::ChannelLayout::Stereo);
    const std::vector<galah::ParameterDesc> descs = filter.GetParameterDescs();
    CHECK_EQ(descs.size(), 5u);
    CHECK_EQ(descs[0].id, "mode");
    CHECK_EQ(descs[0].maxValue, 8.0);
    CHECK_EQ(descs[0].valueLabels.size(), 9u);
    CHECK_EQ(descs[0].valueLabels[0], "LP");
    CHECK_EQ(descs[0].valueLabels[7], "HP Shelf");
    CHECK_EQ(descs[0].valueLabels[8], "All-Pass");
    CHECK_EQ(descs[1].id, "frequency");
    CHECK_EQ(descs[2].id, "q");
    CHECK_EQ(descs[3].id, "gain");
    CHECK_EQ(descs[4].id, "mod_depth");
    CHECK_EQ(descs[4].minValue, -8.0);
    CHECK_EQ(descs[4].maxValue, 8.0);
    CHECK_EQ(descs[4].defaultValue, 0.0);
    CHECK_EQ(descs[4].unit, "oct");

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());
  }

  // All-Pass keeps the level flat while shifting phase.
  {
    for (const double frequency : {250.0, 1000.0, 6000.0})
    {
      constexpr int kFrames = 4800;
      const std::vector<double> input = Sine(kFrames, frequency, 0.5);
      const std::vector<double> output =
        RunSvf(input, {{0, 8.0}, {1, 1000.0}, {2, 0.707}, {3, 0.0}}, nullptr);
      double inputPower = 0.0;
      double outputPower = 0.0;

      for (int frame = kFrames - 1024; frame < kFrames; ++frame)
      {
        inputPower += input[static_cast<std::size_t>(frame)] *
                      input[static_cast<std::size_t>(frame)];
        outputPower += output[static_cast<std::size_t>(frame)] *
                       output[static_cast<std::size_t>(frame)];
      }

      CHECK_NEAR(std::sqrt(outputPower / inputPower), 1.0, 1e-2);
      CHECK(MaxDifference(input, output) > 0.2);
    }
  }

  // Constant modulation of +1 octave at mod_depth 1 matches a static filter
  // at twice the base frequency bit for bit; -1 octave over 2 matches 1/4.
  {
    const std::vector<double> input = Sine(1024, 600.0, 0.7);
    const std::vector<double> modPlus(1024, 1.0);
    const std::vector<double> modMinus(1024, -1.0);

    const std::vector<double> modulatedPlus =
      RunSvf(input, {{0, 0.0}, {1, 1000.0}, {2, 0.8}, {3, 0.0}, {4, 1.0}}, &modPlus);
    const std::vector<double> staticPlus =
      RunSvf(input, {{0, 0.0}, {1, 2000.0}, {2, 0.8}}, nullptr);
    CHECK(MaxDifference(modulatedPlus, staticPlus) == 0.0);

    const std::vector<double> modulatedMinus =
      RunSvf(input, {{0, 0.0}, {1, 1000.0}, {2, 0.8}, {3, 0.0}, {4, 2.0}}, &modMinus);
    const std::vector<double> staticMinus =
      RunSvf(input, {{0, 0.0}, {1, 250.0}, {2, 0.8}}, nullptr);
    CHECK(MaxDifference(modulatedMinus, staticMinus) == 0.0);
  }

  // Modulation is clamped to [0.001 Hz, 0.499 * sampleRate] and matches a
  // static filter at the clamped frequency.
  {
    const std::vector<double> input = Sine(512, 1000.0, 0.5);
    const std::vector<double> modPlus(512, 1.0);
    const std::vector<double> modMinus(512, -1.0);

    const std::vector<double> high =
      RunSvf(input, {{0, 0.0}, {1, 20000.0}, {2, 0.707}, {3, 0.0}, {4, 1.0}}, &modPlus);
    const std::vector<double> staticHigh =
      RunSvf(input, {{0, 0.0}, {1, 0.499 * 48000.0}, {2, 0.707}}, nullptr);
    CHECK(MaxDifference(high, staticHigh) == 0.0);

    const std::vector<double> low =
      RunSvf(input, {{0, 0.0}, {1, 0.002}, {2, 0.707}, {3, 0.0}, {4, 2.0}}, &modMinus);
    const std::vector<double> staticLow =
      RunSvf(input, {{0, 0.0}, {1, 0.001}, {2, 0.707}}, nullptr);
    CHECK(MaxDifference(low, staticLow) == 0.0);
  }

  // Zero modulation with a non-zero mod_depth is bit-identical to the
  // unmodulated path, whether the Mod port is unconnected or fed silence.
  {
    for (const int mode : {0, 1, 2, 3, 4, 5, 6, 7, 8})
    {
      const std::vector<double> input = Sine(1024, 440.0, 0.8);
      const std::vector<double> zeros(1024, 0.0);
      const std::vector<double> unconnected = RunSvf(
        input, {{0, static_cast<double>(mode)}, {1, 1000.0}, {2, 1.2}, {3, 3.0}, {4, 2.0}},
        nullptr);
      const std::vector<double> connected = RunSvf(
        input, {{0, static_cast<double>(mode)}, {1, 1000.0}, {2, 1.2}, {3, 3.0}, {4, 2.0}},
        &zeros);
      const std::vector<double> noDepth = RunSvf(
        input, {{0, static_cast<double>(mode)}, {1, 1000.0}, {2, 1.2}, {3, 3.0}}, nullptr);
      CHECK(MaxDifference(unconnected, connected) == 0.0);
      CHECK(MaxDifference(unconnected, noDepth) == 0.0);
    }
  }

  // Time-varying modulation is sampled per sample and is independent of the
  // block size used to feed the processor.
  {
    const std::vector<double> input = Sine(1024, 440.0, 0.8);
    std::vector<double> mod(1024, 0.0);

    for (int frame = 0; frame < 1024; ++frame)
      mod[static_cast<std::size_t>(frame)] =
        std::sin(2.0 * 3.141592653589793 * 7.0 * frame / 48000.0);

    const std::vector<double> oneBlock = RunSvf(
      input, {{0, 0.0}, {1, 1000.0}, {2, 0.707}, {3, 0.0}, {4, 2.0}}, &mod, 1024);
    const std::vector<double> smallBlocks = RunSvf(
      input, {{0, 0.0}, {1, 1000.0}, {2, 0.707}, {3, 0.0}, {4, 2.0}}, &mod, 37);
    const std::vector<double> unmodulated = RunSvf(
      input, {{0, 0.0}, {1, 1000.0}, {2, 0.707}, {3, 0.0}, {4, 0.0}}, nullptr, 1024);
    CHECK(MaxDifference(oneBlock, smallBlocks) == 0.0);
    CHECK(MaxDifference(oneBlock, unmodulated) > 0.05);

    for (const double value : oneBlock)
      CHECK(std::isfinite(value));
    for (const double value : smallBlocks)
      CHECK(std::isfinite(value));
  }

  // A modulated block leaves the base frequency as the filter's setting for
  // the next unmodulated block.
  {
    const std::vector<double> input = Sine(1024, 700.0, 0.6);
    const std::vector<double> modOnes(512, 1.0);

    galah::Svf reference;
    reference.SetMode(galah::Svf::Mode::LowPass);
    reference.SetFreqCps(2000.0);
    reference.SetQ(0.8);
    reference.SetGain(0.0);
    reference.SetSampleRate(48000.0);
    std::vector<double> expected(1024, 0.0);
    reference.ProcessBlock(input.data(), expected.data(), 512);
    reference.SetFreqCps(1000.0);
    reference.ProcessBlock(input.data() + 512, expected.data() + 512, 512);

    galah::Svf filter;
    filter.SetMode(galah::Svf::Mode::LowPass);
    filter.SetFreqCps(1000.0);
    filter.SetQ(0.8);
    filter.SetGain(0.0);
    filter.SetSampleRate(48000.0);
    std::vector<double> actual(1024, 0.0);
    filter.ProcessBlockModulated(input.data(), modOnes.data(), 1.0, actual.data(), 512);
    filter.ProcessBlock(input.data() + 512, actual.data() + 512, 512);
    CHECK(MaxDifference(actual, expected) == 0.0);
  }

  // Graph-level modulation: an external Mod input wired to a stereo SVF drives
  // both channels independently, and an unconnected Mod port matches a static
  // filter exactly.
  {
    galah::ProcessorRegistry registry;
    registry.Register("svf", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::SvfProcessor>(); });

    galah::GraphDesc desc;
    desc.nodes = {{.typeId = "svf",
                   .parameters = {{"mode", 0.0}, {"frequency", 1000.0}, {"q", 0.707},
                                  {"gain", 0.0}, {"mod_depth", 1.0}}}};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo},
                   {0, 1, galah::ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({48000.0, 128});
      CHECK(compiled.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
      CHECK(compiled.graph->InputLayout(1) == galah::ChannelLayout::Stereo);
      CHECK(compiled.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

      const int frames = 512;
      std::vector<double> left = Sine(frames, 440.0, 0.5);
      std::vector<double> right = Sine(frames, 660.0, 0.4);
      std::vector<double> modLeft(frames, 1.0);
      std::vector<double> modRight(frames, -1.0);
      std::vector<double> outLeft(frames, 0.0);
      std::vector<double> outRight(frames, 0.0);

      for (int offset = 0; offset < frames; offset += 128)
      {
        const int chunk = 128;
        double* inChannels[2] = {left.data() + offset, right.data() + offset};
        double* modChannels[2] = {modLeft.data() + offset, modRight.data() + offset};
        double* outChannels[2] = {outLeft.data() + offset, outRight.data() + offset};
        galah::AudioBlock inBlock{inChannels, 2, chunk};
        galah::AudioBlock modBlock{modChannels, 2, chunk};
        galah::AudioBlock outBlock{outChannels, 2, chunk};
        galah::AudioBlock* inputs[2] = {&inBlock, &modBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{chunk}, inputs, outputs);
      }

      std::vector<double> expectedLeft(frames, 0.0);
      std::vector<double> expectedRight(frames, 0.0);
      galah::SvfProcessor leftFilter;
      galah::SvfProcessor rightFilter;
      galah::ParameterStore leftStore;
      galah::ParameterStore rightStore;
      FillStore(leftFilter, {{0, 0.0}, {1, 2000.0}, {2, 0.707}}, leftStore);
      FillStore(rightFilter, {{0, 0.0}, {1, 500.0}, {2, 0.707}}, rightStore);
      leftFilter.SetParameterValues(leftStore.Data(0));
      rightFilter.SetParameterValues(rightStore.Data(0));
      leftFilter.Prepare({48000.0, 128});
      rightFilter.Prepare({48000.0, 128});

      // Each channel's modulation is constant (+1/-1), so it matches a static
      // filter at doubled/halved frequency while preserving filter state.
      for (int offset = 0; offset < frames; offset += 128)
      {
        double* leftInChannels[1] = {left.data() + offset};
        double* leftOutChannels[1] = {expectedLeft.data() + offset};
        galah::AudioBlock leftInBlock{leftInChannels, 1, 128};
        galah::AudioBlock leftOutBlock{leftOutChannels, 1, 128};
        galah::AudioBlock* leftInputs[2] = {&leftInBlock, nullptr};
        galah::AudioBlock* leftOutputs[1] = {&leftOutBlock};
        leftFilter.Process(galah::ProcessContext{128}, leftInputs, leftOutputs);

        double* rightInChannels[1] = {right.data() + offset};
        double* rightOutChannels[1] = {expectedRight.data() + offset};
        galah::AudioBlock rightInBlock{rightInChannels, 1, 128};
        galah::AudioBlock rightOutBlock{rightOutChannels, 1, 128};
        galah::AudioBlock* rightInputs[2] = {&rightInBlock, nullptr};
        galah::AudioBlock* rightOutputs[1] = {&rightOutBlock};
        rightFilter.Process(galah::ProcessContext{128}, rightInputs, rightOutputs);
      }

      CHECK(MaxDifference(outLeft, expectedLeft) == 0.0);
      CHECK(MaxDifference(outRight, expectedRight) == 0.0);
    }

    // A mono Mod source is duplicated onto both stereo channels.
    galah::GraphDesc monoMod;
    monoMod.nodes = {{.typeId = "svf",
                      .parameters = {{"mode", 0.0}, {"frequency", 1000.0}, {"q", 0.707},
                                     {"gain", 0.0}, {"mod_depth", 1.0}}}};
    monoMod.inputs = {{0, 0, galah::ChannelLayout::Stereo},
                      {0, 1, galah::ChannelLayout::Mono}};
    monoMod.outputs = {{0, 0}};
    galah::CompileResult monoCompiled = galah::Compile(monoMod, registry);
    CHECK(monoCompiled.Succeeded());

    if (monoCompiled.graph)
    {
      monoCompiled.graph->Prepare({48000.0, 4});
      CHECK(monoCompiled.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
      CHECK(monoCompiled.graph->InputLayout(1) == galah::ChannelLayout::Mono);
      CHECK(monoCompiled.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

      std::vector<double> left(4, 0.5);
      std::vector<double> right(4, -0.25);
      std::vector<double> mod(4, 1.0);
      std::vector<double> outLeft(4, 0.0);
      std::vector<double> outRight(4, 0.0);
      double* inChannels[2] = {left.data(), right.data()};
      double* modChannels[1] = {mod.data()};
      double* outChannels[2] = {outLeft.data(), outRight.data()};
      galah::AudioBlock inBlock{inChannels, 2, 4};
      galah::AudioBlock modBlock{modChannels, 1, 4};
      galah::AudioBlock outBlock{outChannels, 2, 4};
      galah::AudioBlock* inputs[2] = {&inBlock, &modBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      monoCompiled.graph->Process(galah::ProcessContext{4}, inputs, outputs);

      std::vector<double> expectedLeft(4, 0.0);
      std::vector<double> expectedRight(4, 0.0);
      galah::SvfProcessor leftFilter;
      galah::ParameterStore leftStore;
      FillStore(leftFilter, {{0, 0.0}, {1, 2000.0}, {2, 0.707}}, leftStore);
      leftFilter.SetParameterValues(leftStore.Data(0));
      leftFilter.Prepare({48000.0, 4});
      double* leftInChannels[1] = {left.data()};
      double* leftOutChannels[1] = {expectedLeft.data()};
      galah::AudioBlock leftInBlock{leftInChannels, 1, 4};
      galah::AudioBlock leftOutBlock{leftOutChannels, 1, 4};
      galah::AudioBlock* leftInputs[2] = {&leftInBlock, nullptr};
      galah::AudioBlock* leftOutputs[1] = {&leftOutBlock};
      leftFilter.Process(galah::ProcessContext{4}, leftInputs, leftOutputs);

      galah::SvfProcessor rightFilter;
      galah::ParameterStore rightStore;
      FillStore(rightFilter, {{0, 0.0}, {1, 2000.0}, {2, 0.707}}, rightStore);
      rightFilter.SetParameterValues(rightStore.Data(0));
      rightFilter.Prepare({48000.0, 4});
      double* rightInChannels[1] = {right.data()};
      double* rightOutChannels[1] = {expectedRight.data()};
      galah::AudioBlock rightInBlock{rightInChannels, 1, 4};
      galah::AudioBlock rightOutBlock{rightOutChannels, 1, 4};
      galah::AudioBlock* rightInputs[2] = {&rightInBlock, nullptr};
      galah::AudioBlock* rightOutputs[1] = {&rightOutBlock};
      rightFilter.Process(galah::ProcessContext{4}, rightInputs, rightOutputs);

      CHECK(MaxDifference(outLeft, expectedLeft) == 0.0);
      CHECK(MaxDifference(outRight, expectedRight) == 0.0);
    }
  }
}
