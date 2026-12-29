#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "galah/BandSplitter.h"
#include "galah/Compressor.h"
#include "galah/NoiseGate.h"
#include "galah/Reverb.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "test_harness.h"

namespace
{
using Processor = std::unique_ptr<galah::Processor>;

void FillStore(const galah::Processor& processor, const std::vector<std::pair<int, double>>& values,
                galah::ParameterStore& store)
{
  const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
  store.Resize(static_cast<int>(descs.size()));

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
    store.Set(index, descs[static_cast<std::size_t>(index)].defaultValue);

  for (const auto& [index, value] : values)
    store.Set(index, value);
}

std::vector<double> RunMono(galah::Processor& processor, galah::ParameterStore& store,
                              const std::vector<double>& input)
{
  processor.SetParameterValues(store.Data(0));
  processor.Prepare({48000.0, 512});
  const int frames = static_cast<int>(input.size());
  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);

  for (int offset = 0; offset < frames; offset += 512)
  {
    const int chunk = std::min(512, frames - offset);
    double* inChannels[1] = {in.data() + offset};
    double* outChannels[1] = {out.data() + offset};
    galah::AudioBlock inBlock{inChannels, 1, chunk};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* inPointers[1] = {&inBlock};
    galah::AudioBlock* outPointers[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inPointers, outPointers);
  }

  return out;
}

std::vector<double> Sine(int frames, double amplitude, double frequency = 220.0)
{
  std::vector<double> values(static_cast<std::size_t>(frames));

  for (int frame = 0; frame < frames; ++frame)
    values[static_cast<std::size_t>(frame)] =
      amplitude * std::sin(2.0 * 3.141592653589793 * frequency * frame / 48000.0);

  return values;
}

double MaxDifference(const std::vector<double>& a, const std::vector<double>& b)
{
  double diff = 0.0;

  for (std::size_t index = 0; index < std::min(a.size(), b.size()); ++index)
    diff = std::max(diff, std::abs(a[index] - b[index]));

  return diff;
}

struct StereoBuffers
{
  std::vector<double> left;
  std::vector<double> right;
};

StereoBuffers RunStereo(galah::Processor& processor, galah::ParameterStore& store,
                          const std::vector<double>& leftIn, const std::vector<double>& rightIn)
{
  processor.SetParameterValues(store.Data(0));
  const int frames = static_cast<int>(leftIn.size());
  processor.Prepare({48000.0, 512});
  std::vector<double> left = leftIn;
  std::vector<double> right = rightIn;
  StereoBuffers out{std::vector<double>(left.size(), 0.0), std::vector<double>(right.size(), 0.0)};

  for (int offset = 0; offset < frames; offset += 512)
  {
    const int chunk = std::min(512, frames - offset);
    double* inChannels[2] = {left.data() + offset, right.data() + offset};
    double* outChannels[2] = {out.left.data() + offset, out.right.data() + offset};
    galah::AudioBlock inBlock{inChannels, 2, chunk};
    galah::AudioBlock outBlock{outChannels, 2, chunk};
    galah::AudioBlock* inPointers[1] = {&inBlock};
    galah::AudioBlock* outPointers[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inPointers, outPointers);
  }

  return out;
}
} // namespace

void RunNewProcessorChecks()
{
  // ---- Noise gate ----
  {
    galah::NoiseGateProcessor gate;
    const std::vector<galah::ParameterDesc> descs = gate.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{8});
    CHECK_EQ(descs[0].id, std::string("enabled"));
    CHECK_EQ(descs[7].id, std::string("gain"));
    CHECK(galah::HasFlag(descs[7].flags, galah::ParameterFlags::Output));

    galah::ParameterStore store;
    FillStore(gate, {{0, 0.0}}, store);
    const std::vector<double> signal = Sine(256, 0.5);
    const std::vector<double> disabled = RunMono(gate, store, signal);
    CHECK_EQ(MaxDifference(disabled, signal), 0.0);

    // Enabled: a loud signal opens the gate, silence closes it.
    galah::NoiseGateProcessor gate2;
    FillStore(gate2, {{0, 1.0}, {1, -40.0}, {2, 1.0}, {3, 5.0}, {4, 2.0}, {5, 0.0}, {6, 6.0}},
              store);
    gate2.SetParameterValues(store.Data(0));
    gate2.SetOutputParameterValues(store.Data(0));
    gate2.Prepare({48000.0, 512});
    const std::vector<double> loud = Sine(2048, 0.5);
    std::vector<double> out(loud.size(), 0.0);

    const auto processBlock = [&](galah::Processor& processor, const std::vector<double>& input,
                                   std::vector<double>& output)
    {
      const int frames = static_cast<int>(input.size());
      std::vector<double> in = input;

      for (int offset = 0; offset < frames; offset += 512)
      {
        const int chunk = std::min(512, frames - offset);
        double* inChannels[1] = {in.data() + offset};
        double* outChannels[1] = {output.data() + offset};
        galah::AudioBlock inBlock{inChannels, 1, chunk};
        galah::AudioBlock outBlock{outChannels, 1, chunk};
        galah::AudioBlock* inPointers[1] = {&inBlock};
        galah::AudioBlock* outPointers[1] = {&outBlock};
        processor.Process(galah::ProcessContext{chunk}, inPointers, outPointers);
      }
    };
    processBlock(gate2, loud, out);
    CHECK_NEAR(out.back(), loud.back(), 1e-3);
    CHECK(store.Get(7) > 0.8);

    std::vector<double> quiet(4096, 1e-4);
    std::vector<double> quietOut(quiet.size(), 0.0);
    processBlock(gate2, quiet, quietOut);
    CHECK(std::abs(quietOut.back()) < 1e-6);
    CHECK_NEAR(store.Get(7), 0.0, 1e-9);
  }

  // Stereo gate uses a linked detector: a loud left channel opens the right.
  {
    galah::NoiseGateProcessor gate(galah::ChannelLayout::Stereo);
    galah::ParameterStore store;
    FillStore(gate, {{0, 1.0}, {1, -40.0}, {2, 1.0}, {3, 5.0}, {4, 2.0}, {5, 0.0}, {6, 6.0}},
              store);
    const std::vector<double> loud = Sine(2048, 0.5);
    const std::vector<double> faint = Sine(2048, 0.001);
    const StereoBuffers out = RunStereo(gate, store, loud, faint);
    CHECK_NEAR(out.left.back(), loud.back(), 1e-3);
    CHECK_NEAR(out.right.back(), faint.back(), 1e-4);
    CHECK(std::abs(out.right.back()) > 1e-5);
  }

  // ---- Compressor ----
  {
    galah::CompressorProcessor compressor;
    const std::vector<galah::ParameterDesc> descs = compressor.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{6});
    CHECK_EQ(descs[0].id, std::string("amount"));
    CHECK_EQ(descs[5].id, std::string("gain_reduction"));
    CHECK(galah::HasFlag(descs[5].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[5].unit, std::string("dB"));

    galah::ParameterStore store;
    FillStore(compressor, {{0, 0.0}}, store);
    compressor.SetOutputParameterValues(store.Data(0));
    const std::vector<double> signal = Sine(512, 0.5);
    const std::vector<double> transparent = RunMono(compressor, store, signal);
    CHECK_EQ(MaxDifference(transparent, signal), 0.0);
    CHECK_NEAR(store.Get(5), 0.0, 1e-12);

    // Full amount changes the signal; stereo channels match two mono runs.
    galah::CompressorProcessor compL;
    galah::CompressorProcessor compR;
    galah::CompressorProcessor compStereo(galah::ChannelLayout::Stereo);
    galah::ParameterStore storeMono, storeStereo;
    FillStore(compL, {{0, 100.0}, {1, 3.0}, {2, 600.0}, {3, 4.0}, {4, 100.0}}, storeMono);
    compL.SetOutputParameterValues(storeMono.Data(0));
    FillStore(compStereo, {{0, 100.0}, {1, 3.0}, {2, 600.0}, {3, 4.0}, {4, 100.0}}, storeStereo);
    compStereo.SetOutputParameterValues(storeStereo.Data(0));
    const std::vector<double> left = Sine(512, 0.5);
    const std::vector<double> right = Sine(512, 0.1);
    const std::vector<double> outLeft = RunMono(compL, storeMono, left);
    const double leftReduction = storeMono.Get(5);
    CHECK(leftReduction > 0.0);
    FillStore(compR, {{0, 100.0}, {1, 3.0}, {2, 600.0}, {3, 4.0}, {4, 100.0}}, storeMono);
    const std::vector<double> outRight = RunMono(compR, storeMono, right);
    const StereoBuffers outStereo = RunStereo(compStereo, storeStereo, left, right);
    CHECK(storeStereo.Get(5) >= leftReduction - 1e-12);
    CHECK(MaxDifference(outLeft, left) > 1e-4);
    CHECK_NEAR(MaxDifference(outStereo.left, outLeft), 0.0, 1e-12);
    CHECK_NEAR(MaxDifference(outStereo.right, outRight), 0.0, 1e-12);
  }

  // ---- Reverb ----
  {
    galah::ReverbProcessor reverb;
    const std::vector<galah::ParameterDesc> descs = reverb.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{6});
    CHECK_EQ(descs[0].id, std::string("mode"));
    CHECK_EQ(descs[1].id, std::string("reverb"));
    CHECK_EQ(descs[2].id, std::string("decay"));
    CHECK_EQ(descs[3].id, std::string("damping"));
    CHECK_EQ(descs[4].id, std::string("pre_delay"));
    CHECK_EQ(descs[5].id, std::string("low_cut"));
    CHECK_EQ(descs[2].defaultValue, 50.0);
    CHECK_EQ(descs[3].defaultValue, 50.0);
    CHECK_EQ(descs[4].defaultValue, 0.0);
    CHECK_EQ(descs[4].unit, std::string("ms"));
    CHECK_EQ(descs[5].defaultValue, 0.0);
    CHECK_EQ(descs[5].unit, std::string("Hz"));

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());

    galah::ParameterStore store;
    FillStore(reverb, {{1, 0.0}}, store);
    const std::vector<double> signal = Sine(256, 0.5);
    const std::vector<double> dry = RunMono(reverb, store, signal);
    CHECK_EQ(MaxDifference(dry, signal), 0.0);

    galah::ReverbProcessor hall;
    FillStore(hall, {{0, 1.0}, {1, 100.0}}, store);
    std::vector<double> impulse(8192, 0.0);
    impulse[0] = 1.0;
    const std::vector<double> tail = RunMono(hall, store, impulse);
    double energy = 0.0;

    for (std::size_t index = 4096; index < tail.size(); ++index)
      energy += std::abs(tail[index]);

    CHECK(energy > 0.0);
    CHECK(std::isfinite(tail.back()));

    galah::ReverbProcessor room;
    FillStore(room, {{0, 3.0}, {1, 100.0}}, store);
    const std::vector<double> roomTail = RunMono(room, store, impulse);
    CHECK(MaxDifference(tail, roomTail) > 1e-4);

    // Stereo channels are independent and match two mono runs.
    galah::ReverbProcessor reverbL;
    galah::ReverbProcessor reverbR;
    galah::ReverbProcessor reverbStereo(galah::ChannelLayout::Stereo);
    galah::ParameterStore monoStore, stereoStore;
    const std::vector<std::pair<int, double>> params = {{0, 1.0}, {1, 50.0}};
    FillStore(reverbL, params, monoStore);
    const std::vector<double> left = Sine(128, 0.5);
    const std::vector<double> right = Sine(128, 0.2);
    const std::vector<double> outLeft = RunMono(reverbL, monoStore, left);
    FillStore(reverbR, params, monoStore);
    const std::vector<double> outRight = RunMono(reverbR, monoStore, right);
    FillStore(reverbStereo, params, stereoStore);
    const StereoBuffers outStereo = RunStereo(reverbStereo, stereoStore, left, right);
    CHECK_NEAR(MaxDifference(outStereo.left, outLeft), 0.0, 1e-12);
    CHECK_NEAR(MaxDifference(outStereo.right, outRight), 0.0, 1e-12);

    const auto tailEnergy = [](const std::vector<double>& values, int first) {
      double energy = 0.0;

      for (int index = first; index < static_cast<int>(values.size()); ++index)
        energy += std::abs(values[static_cast<std::size_t>(index)]);

      return energy;
    };

    // Decay scales the tail length around the mode's default (50%).
    {
      galah::ReverbProcessor shortVerb;
      galah::ReverbProcessor longVerb;
      galah::ParameterStore shortStore;
      galah::ParameterStore longStore;
      FillStore(shortVerb, {{0, 1.0}, {1, 100.0}, {2, 10.0}}, shortStore);
      FillStore(longVerb, {{0, 1.0}, {1, 100.0}, {2, 100.0}}, longStore);
      const std::vector<double> shortTail = RunMono(shortVerb, shortStore, impulse);
      const std::vector<double> longTail = RunMono(longVerb, longStore, impulse);
      const double shortEnergy = tailEnergy(shortTail, 1024);
      const double defaultEnergy = tailEnergy(tail, 1024);
      const double longEnergy = tailEnergy(longTail, 1024);
      CHECK(shortEnergy < defaultEnergy);
      CHECK(defaultEnergy < longEnergy);
      CHECK(longEnergy > shortEnergy * 1.5);
    }

    // Damping darkens the tail: a fully damped impulse response has less
    // high-frequency energy (first-difference power) than a bright one.
    {
      galah::ReverbProcessor bright;
      galah::ReverbProcessor dark;
      galah::ParameterStore brightStore;
      galah::ParameterStore darkStore;
      FillStore(bright, {{0, 1.0}, {1, 100.0}, {3, 0.0}}, brightStore);
      FillStore(dark, {{0, 1.0}, {1, 100.0}, {3, 100.0}}, darkStore);
      const std::vector<double> brightOut = RunMono(bright, brightStore, impulse);
      const std::vector<double> darkOut = RunMono(dark, darkStore, impulse);
      double brightHighFrequency = 0.0;
      double darkHighFrequency = 0.0;

      for (int index = 1; index < static_cast<int>(impulse.size()); ++index)
      {
        const double brightDiff =
          brightOut[static_cast<std::size_t>(index)] -
          brightOut[static_cast<std::size_t>(index - 1)];
        const double darkDiff =
          darkOut[static_cast<std::size_t>(index)] -
          darkOut[static_cast<std::size_t>(index - 1)];
        brightHighFrequency += brightDiff * brightDiff;
        darkHighFrequency += darkDiff * darkDiff;
      }

      CHECK(brightHighFrequency > darkHighFrequency);
      CHECK(MaxDifference(brightOut, darkOut) > 1e-3);
    }

    // Pre-delay holds the wet onset back while the dry signal stays immediate.
    {
      galah::ReverbProcessor immediate;
      galah::ReverbProcessor delayed;
      galah::ParameterStore immediateStore;
      galah::ParameterStore delayedStore;
      FillStore(immediate, {{0, 3.0}, {1, 100.0}}, immediateStore); // Room
      FillStore(delayed, {{0, 3.0}, {1, 100.0}, {4, 20.0}}, delayedStore);
      const std::vector<double> immediateOut = RunMono(immediate, immediateStore, impulse);
      const std::vector<double> delayedOut = RunMono(delayed, delayedStore, impulse);
      CHECK_NEAR(immediateOut[0], 1.0, 1e-12);
      CHECK_NEAR(delayedOut[0], 1.0, 1e-12);
      // The first Room comb is 830 samples long; the 20 ms pre-delay moves
      // the wet onset past that first echo.
      CHECK(std::abs(immediateOut[830]) > 1e-6);
      CHECK_NEAR(delayedOut[830], 0.0, 1e-12);
      CHECK(MaxDifference(immediateOut, delayedOut) > 1e-3);
    }

    // Low cut removes low-frequency content from the reverb input.
    {
      galah::ReverbProcessor full;
      galah::ReverbProcessor cut;
      galah::ParameterStore fullStore;
      galah::ParameterStore cutStore;
      FillStore(full, {{0, 1.0}, {1, 100.0}, {5, 0.0}}, fullStore);
      FillStore(cut, {{0, 1.0}, {1, 100.0}, {5, 500.0}}, cutStore);
      const std::vector<double> fullOut =
        RunMono(full, fullStore, std::vector<double>(4096, 1.0));
      const std::vector<double> cutOut =
        RunMono(cut, cutStore, std::vector<double>(4096, 1.0));
      double fullMean = 0.0;
      double cutMean = 0.0;

      for (int index = 3072; index < 4096; ++index)
      {
        fullMean += fullOut[static_cast<std::size_t>(index)];
        cutMean += cutOut[static_cast<std::size_t>(index)];
      }

      fullMean /= 1024.0;
      cutMean /= 1024.0;
      CHECK(fullMean > cutMean + 0.05);
      CHECK(cutMean >= 1.0); // dry DC stays untouched
    }
  }

  // ---- Band splitter composite node ----
  {
    galah::NodeDesc node;
    node.typeId = "band_splitter";
    node.parameters = {{"split_mode", 2.0}, {"alignment", 2.0}, {"low_hz", 250.0},
                        {"high_hz", 2500.0}};
    const galah::BandSplitterSettings settings = galah::BandSplitterSettingsFromNode(node);
    CHECK_EQ(settings.splitMode, 2);
    CHECK_EQ(settings.alignment, 2);
    CHECK_NEAR(settings.lowHz, 250.0, 1e-12);
    CHECK_NEAR(settings.highHz, 2500.0, 1e-12);
    CHECK_EQ(settings.channels, 1);

    galah::BandSplitterProcessor splitter(settings);
    CHECK_EQ(std::string(splitter.TypeId()), std::string("band_splitter"));
    CHECK_EQ(splitter.NumInputPorts(), 1);
    CHECK_EQ(splitter.NumOutputPorts(), 3);
    CHECK_EQ(std::string(splitter.OutputPortName(0)), std::string("Low"));
    CHECK_EQ(std::string(splitter.OutputPortName(1)), std::string("Mid"));
    CHECK_EQ(std::string(splitter.OutputPortName(2)), std::string("High"));

    const std::vector<galah::ParameterDesc> descs = splitter.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{4});
    CHECK_EQ(descs[0].id, std::string("split_mode"));

    galah::ParameterStore store;
    FillStore(splitter, {}, store);
    splitter.SetParameterValues(store.Data(0));
    splitter.Prepare({48000.0, 512});
    CHECK(splitter.InnerGraph() != nullptr);
    CHECK_EQ(splitter.LatencySamples(), 0);

    const std::vector<double> input = Sine(512, 0.5);
    std::vector<double> in = input;
    std::vector<double> low(512, 0.0);
    std::vector<double> mid(512, 0.0);
    std::vector<double> high(512, 0.0);
    double* inChannels[1] = {in.data()};
    double* lowChannels[1] = {low.data()};
    double* midChannels[1] = {mid.data()};
    double* highChannels[1] = {high.data()};
    galah::AudioBlock inBlock{inChannels, 1, 512};
    galah::AudioBlock lowBlock{lowChannels, 1, 512};
    galah::AudioBlock midBlock{midChannels, 1, 512};
    galah::AudioBlock highBlock{highChannels, 1, 512};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[3] = {&lowBlock, &midBlock, &highBlock};
    splitter.Process(galah::ProcessContext{512}, inputs, outputs);

    const auto energy = [](const std::vector<double>& buffer)
    {
      double sum = 0.0;

      for (const double value : buffer)
        sum += std::abs(value);

      return sum;
    };
    CHECK(energy(low) > 0.0);
    CHECK(energy(mid) > 0.0);
    CHECK(energy(high) > 0.0);
    CHECK(std::isfinite(low.back()) && std::isfinite(mid.back()) && std::isfinite(high.back()));

    // Stereo layout: the composite's ports follow the resolved graph layout.
    galah::BandSplitterProcessor stereoSplitter(settings);
    stereoSplitter.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(stereoSplitter.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(stereoSplitter.OutputLayout(0) == galah::ChannelLayout::Stereo);
  }
}
