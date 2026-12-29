#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "galah/Bitcrusher.h"
#include "galah/Oscillator.h"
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

std::vector<double> RunOscillator(const std::vector<std::pair<int, double>>& values, int frames,
                                  const std::vector<double>* mod = nullptr,
                                  int chunkSize = 512, int sampleRate = 48000)
{
  galah::OscillatorProcessor oscillator;
  galah::ParameterStore store;
  FillStore(oscillator, values, store);
  oscillator.SetParameterValues(store.Data(0));
  oscillator.Prepare({static_cast<double>(sampleRate), chunkSize});
  std::vector<double> modData;
  if (mod != nullptr)
    modData = *mod;
  std::vector<double> output(static_cast<std::size_t>(frames), 0.0);

  for (int offset = 0; offset < frames; offset += chunkSize)
  {
    const int chunk = std::min(chunkSize, frames - offset);
    std::vector<double> modChunk;
    if (mod != nullptr)
      modChunk.assign(modData.begin() + offset, modData.begin() + offset + chunk);
    double* modChannels[1] = {modChunk.empty() ? nullptr : modChunk.data()};
    galah::AudioBlock modBlock{modChannels, 1, chunk};
    galah::AudioBlock* inputs[1] = {mod != nullptr ? &modBlock : nullptr};
    double* outChannels[1] = {output.data() + offset};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* outputs[1] = {&outBlock};
    oscillator.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }

  return output;
}

std::vector<double> RunBitcrusher(galah::Processor& processor, galah::ParameterStore& store,
                                  const std::vector<double>& input, int chunkSize = 512)
{
  processor.SetParameterValues(store.Data(0));
  processor.Prepare({48000.0, chunkSize});
  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);

  for (int offset = 0; offset < static_cast<int>(input.size()); offset += chunkSize)
  {
    const int chunk = std::min(chunkSize, static_cast<int>(input.size()) - offset);
    double* inChannels[1] = {in.data() + offset};
    double* outChannels[1] = {out.data() + offset};
    galah::AudioBlock inBlock{inChannels, 1, chunk};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }

  return out;
}

double MaxDifference(const std::vector<double>& a, const std::vector<double>& b)
{
  double diff = 0.0;

  for (std::size_t index = 0; index < std::min(a.size(), b.size()); ++index)
    diff = std::max(diff, std::abs(a[index] - b[index]));

  return diff;
}
} // namespace

void RunSynthesisChecks()
{
  // ---- Oscillator metadata ----
  {
    galah::OscillatorProcessor oscillator;
    CHECK_EQ(oscillator.TypeId(), "oscillator");
    CHECK_EQ(oscillator.NumInputPorts(), 1);
    CHECK_EQ(oscillator.NumOutputPorts(), 1);
    CHECK_EQ(oscillator.InputPortName(0), "Mod");
    CHECK(oscillator.InputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(oscillator.OutputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(!oscillator.IsLayoutFlexible());
    const std::vector<galah::ParameterDesc> descs = oscillator.GetParameterDescs();
    CHECK_EQ(descs.size(), 4u);
    CHECK_EQ(descs[0].id, "waveform");
    CHECK_EQ(descs[1].id, "frequency");
    CHECK_EQ(descs[2].id, "pulse_width");
    CHECK_EQ(descs[3].id, "mod_depth");
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Stepped));
    CHECK_EQ(descs[0].valueLabels.size(), 5u);
    CHECK_EQ(descs[0].valueLabels[4], "Pulse");
    CHECK_EQ(descs[1].unit, "Hz");
    CHECK_EQ(descs[1].defaultValue, 440.0);
    CHECK_EQ(descs[2].minValue, 0.0);
    CHECK_EQ(descs[2].maxValue, 1.0);
    CHECK_EQ(descs[3].unit, "oct");
    CHECK_EQ(descs[3].defaultValue, 0.0);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());
  }

  // Waveforms at 1500 Hz / 48 kHz (exact 32-sample period) have known shapes.
  {
    constexpr int kFrames = 40;
    const double pi = 3.14159265358979323846;

    const std::vector<double> sine = RunOscillator({{0, 0.0}, {1, 1500.0}}, kFrames);
    CHECK_NEAR(sine[0], 0.0, 1e-12);
    CHECK_NEAR(sine[8], 1.0, 1e-12);
    CHECK_NEAR(sine[16], std::sin(pi), 1e-12);
    CHECK_NEAR(sine[24], -1.0, 1e-12);
    CHECK_NEAR(sine[32], 0.0, 1e-12);

    const std::vector<double> triangle = RunOscillator({{0, 1.0}, {1, 1500.0}}, kFrames);
    CHECK_NEAR(triangle[0], -1.0, 1e-12);
    CHECK_NEAR(triangle[8], 0.0, 1e-12);
    CHECK_NEAR(triangle[16], 1.0, 1e-12);
    CHECK_NEAR(triangle[24], 0.0, 1e-12);
    CHECK_NEAR(triangle[32], -1.0, 1e-12);

    const std::vector<double> saw = RunOscillator({{0, 2.0}, {1, 1500.0}}, kFrames);
    CHECK_NEAR(saw[0], -1.0, 1e-12);
    CHECK_NEAR(saw[16], 0.0, 1e-12);
    CHECK_NEAR(saw[31], 15.0 / 16.0, 1e-12);
    CHECK_NEAR(saw[32], -1.0, 1e-12);

    const std::vector<double> square = RunOscillator({{0, 3.0}, {1, 1500.0}}, kFrames);
    CHECK_EQ(square[0], 1.0);
    CHECK_EQ(square[15], 1.0);
    CHECK_EQ(square[16], -1.0);
    CHECK_EQ(square[31], -1.0);
    CHECK_EQ(square[32], 1.0);

    const std::vector<double> pulse =
      RunOscillator({{0, 4.0}, {1, 1500.0}, {2, 0.25}}, kFrames);
    CHECK_EQ(pulse[0], 1.0);
    CHECK_EQ(pulse[7], 1.0);
    CHECK_EQ(pulse[8], -1.0);
    CHECK_EQ(pulse[24], -1.0);

    const std::vector<double> widePulse =
      RunOscillator({{0, 4.0}, {1, 1500.0}, {2, 0.75}}, kFrames);
    CHECK_EQ(widePulse[16], 1.0);
    CHECK_EQ(widePulse[24], -1.0);
  }

  // Mod input shifts pitch by mod_depth octaves per sample; unconnected Mod
  // reads as zero and mod_depth 0 ignores a connected Mod signal.
  {
    const std::vector<double> ones(64, 1.0);
    const std::vector<double> modulated =
      RunOscillator({{0, 0.0}, {1, 1500.0}, {3, 1.0}}, 64, &ones);
    const std::vector<double> doubled = RunOscillator({{0, 0.0}, {1, 3000.0}}, 64);
    CHECK(MaxDifference(modulated, doubled) == 0.0);

    const std::vector<double> minusOnes(64, -1.0);
    const std::vector<double> lowered =
      RunOscillator({{0, 0.0}, {1, 1500.0}, {3, 1.0}}, 64, &minusOnes);
    const std::vector<double> half = RunOscillator({{0, 0.0}, {1, 750.0}}, 64);
    CHECK(MaxDifference(lowered, half) == 0.0);

    const std::vector<double> zeros(64, 0.0);
    const std::vector<double> zeroMod =
      RunOscillator({{0, 0.0}, {1, 1500.0}, {3, 2.0}}, 64, &zeros);
    const std::vector<double> unconnected = RunOscillator({{0, 0.0}, {1, 1500.0}}, 64);
    CHECK(MaxDifference(zeroMod, unconnected) == 0.0);

    const std::vector<double> zeroDepth =
      RunOscillator({{0, 0.0}, {1, 1500.0}, {3, 0.0}}, 64, &ones);
    CHECK(MaxDifference(zeroDepth, unconnected) == 0.0);

    // Extreme modulation still produces finite, bounded output.
    const std::vector<double> huge(64, 100.0);
    const std::vector<double> clamped =
      RunOscillator({{0, 0.0}, {1, 1500.0}, {3, 8.0}}, 64, &huge);

    for (const double value : clamped)
      CHECK(std::isfinite(value) && std::abs(value) <= 1.0 + 1e-12);
  }

  // Frequency changes glide over 10 ms instead of stepping, and Reset returns
  // the oscillator to phase zero with the latest frequency.
  {
    galah::OscillatorProcessor oscillator;
    galah::ParameterStore store;
    FillStore(oscillator, {{0, 0.0}, {1, 1500.0}}, store);
    oscillator.SetParameterValues(store.Data(0));
    oscillator.Prepare({48000.0, 512});
    store.Set(1, 2400.0);

    std::vector<double> input(64, 0.0);
    std::vector<double> output(64, 0.0);
    double* outChannels[1] = {output.data()};
    galah::AudioBlock outBlock{outChannels, 1, 64};
    galah::AudioBlock* outputs[1] = {&outBlock};
    galah::AudioBlock* inputs[1] = {nullptr};
    oscillator.Process(galah::ProcessContext{64}, inputs, outputs);
    CHECK_NEAR(output[0], 0.0, 1e-12);
    // The first 10 ms ramp step is (2400 - 1500) / 480 = 1.875 Hz.
    const double expectedPhase = (1500.0 + 1.875) / 48000.0;
    CHECK_NEAR(output[1], std::sin(2.0 * 3.14159265358979323846 * expectedPhase), 1e-9);

    oscillator.Reset();
    std::vector<double> afterReset(64, 0.0);
    double* afterChannels[1] = {afterReset.data()};
    galah::AudioBlock afterBlock{afterChannels, 1, 64};
    galah::AudioBlock* afterOutputs[1] = {&afterBlock};
    oscillator.Process(galah::ProcessContext{64}, inputs, afterOutputs);

    const std::vector<double> fresh = RunOscillator({{0, 0.0}, {1, 2400.0}}, 64);
    CHECK(MaxDifference(afterReset, fresh) == 0.0);
  }

  // ---- Bitcrusher metadata ----
  {
    galah::BitcrusherProcessor crusher;
    CHECK_EQ(crusher.TypeId(), "bitcrusher");
    CHECK_EQ(crusher.NumInputPorts(), 1);
    CHECK_EQ(crusher.NumOutputPorts(), 1);
    CHECK(crusher.IsLayoutFlexible());
    const std::vector<galah::ParameterDesc> descs = crusher.GetParameterDescs();
    CHECK_EQ(descs.size(), 2u);
    CHECK_EQ(descs[0].id, "bits");
    CHECK_EQ(descs[1].id, "downsample");
    CHECK_EQ(descs[0].minValue, 1.0);
    CHECK_EQ(descs[0].maxValue, 16.0);
    CHECK_EQ(descs[0].defaultValue, 16.0);
    CHECK_EQ(descs[1].minValue, 1.0);
    CHECK_EQ(descs[1].maxValue, 64.0);
    CHECK_EQ(descs[1].defaultValue, 1.0);
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Stepped));
    CHECK(galah::HasFlag(descs[1].flags, galah::ParameterFlags::Stepped));
    CHECK(crusher.LatencySamples() == 0);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());
  }

  // Quantization steps by the bit depth; 2 bits gives 0.5 steps, 1 bit gives
  // a three-level sign quantizer.
  {
    galah::BitcrusherProcessor twoBits;
    galah::ParameterStore store;
    FillStore(twoBits, {{0, 2.0}, {1, 1.0}}, store);
    const std::vector<double> out =
      RunBitcrusher(twoBits, store, {0.3, -0.3, 0.76, -0.76, 1.2, -1.2});
    CHECK_NEAR(out[0], 0.5, 1e-12);
    CHECK_NEAR(out[1], -0.5, 1e-12);
    CHECK_NEAR(out[2], 1.0, 1e-12);
    CHECK_NEAR(out[3], -1.0, 1e-12);
    CHECK_NEAR(out[4], 1.0, 1e-12);
    CHECK_NEAR(out[5], -1.0, 1e-12);

    galah::BitcrusherProcessor oneBit;
    FillStore(oneBit, {{0, 1.0}, {1, 1.0}}, store);
    const std::vector<double> oneBitOut = RunBitcrusher(oneBit, store, {0.4, 0.6, -0.6});
    CHECK_NEAR(oneBitOut[0], 0.0, 1e-12);
    CHECK_NEAR(oneBitOut[1], 1.0, 1e-12);
    CHECK_NEAR(oneBitOut[2], -1.0, 1e-12);

    galah::BitcrusherProcessor sixteenBits;
    FillStore(sixteenBits, {}, store);
    const std::vector<double> clean =
      RunBitcrusher(sixteenBits, store, {0.5, -0.25, 1.0});
    CHECK_NEAR(clean[0], 0.5, 1e-12);
    CHECK_NEAR(clean[1], -0.25, 1e-12);
    CHECK_NEAR(clean[2], 1.0, 1e-12);
  }

  // Downsampling holds each value for the chosen number of frames and carries
  // the hold across block boundaries.
  {
    const std::vector<double> input = {0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 2.25};
    galah::BitcrusherProcessor whole;
    galah::ParameterStore store;
    FillStore(whole, {{0, 16.0}, {1, 4.0}}, store);
    const std::vector<double> wholeOut = RunBitcrusher(whole, store, input, 512);

    galah::BitcrusherProcessor split;
    FillStore(split, {{0, 16.0}, {1, 4.0}}, store);
    const std::vector<double> splitOut = RunBitcrusher(split, store, input, 3);
    CHECK(MaxDifference(wholeOut, splitOut) == 0.0);

    for (int frame = 0; frame < 9; ++frame)
    {
      const std::size_t held = static_cast<std::size_t>((frame / 4) * 4);
      CHECK_NEAR(wholeOut[static_cast<std::size_t>(frame)], input[held], 1e-12);
    }
  }

  // Stereo channels hold independently and match two mono instances.
  {
    galah::BitcrusherProcessor stereo(galah::ChannelLayout::Stereo);
    galah::ParameterStore store;
    FillStore(stereo, {{0, 16.0}, {1, 3.0}}, store);
    stereo.SetParameterValues(store.Data(0));
    stereo.Prepare({48000.0, 16});
    std::vector<double> left = {0.25, 0.5, 0.75, 1.0, 1.25, 1.5};
    std::vector<double> right = {-0.25, -0.5, -0.75, -1.0, -1.25, -1.5};
    std::vector<double> outLeft(6, 0.0);
    std::vector<double> outRight(6, 0.0);
    double* inChannels[2] = {left.data(), right.data()};
    double* outChannels[2] = {outLeft.data(), outRight.data()};
    galah::AudioBlock inBlock{inChannels, 2, 6};
    galah::AudioBlock outBlock{outChannels, 2, 6};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    stereo.Process(galah::ProcessContext{6}, inputs, outputs);

    galah::BitcrusherProcessor monoLeft;
    FillStore(monoLeft, {{0, 16.0}, {1, 3.0}}, store);
    const std::vector<double> expectedLeft = RunBitcrusher(monoLeft, store, left);
    galah::BitcrusherProcessor monoRight;
    FillStore(monoRight, {{0, 16.0}, {1, 3.0}}, store);
    const std::vector<double> expectedRight = RunBitcrusher(monoRight, store, right);
    CHECK(MaxDifference(outLeft, expectedLeft) == 0.0);
    CHECK(MaxDifference(outRight, expectedRight) == 0.0);
  }

  // Reset clears the hold state so the next block starts a fresh hold window.
  {
    galah::BitcrusherProcessor crusher;
    galah::ParameterStore store;
    FillStore(crusher, {{0, 16.0}, {1, 4.0}}, store);
    crusher.SetParameterValues(store.Data(0));
    crusher.Prepare({48000.0, 16});
    std::vector<double> first = {0.25, 0.5, 0.75, 1.0, 1.25};
    std::vector<double> out(first.size(), 0.0);
    double* inChannels[1] = {first.data()};
    double* outChannels[1] = {out.data()};
    galah::AudioBlock inBlock{inChannels, 1, 5};
    galah::AudioBlock outBlock{outChannels, 1, 5};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    crusher.Process(galah::ProcessContext{5}, inputs, outputs);
    crusher.Reset();
    std::vector<double> second = {0.5, 0.75, 1.0, 1.25, 1.5};
    std::vector<double> outSecond(second.size(), 0.0);
    double* in2Channels[1] = {second.data()};
    double* out2Channels[1] = {outSecond.data()};
    galah::AudioBlock in2Block{in2Channels, 1, 5};
    galah::AudioBlock out2Block{out2Channels, 1, 5};
    galah::AudioBlock* inputs2[1] = {&in2Block};
    galah::AudioBlock* outputs2[1] = {&out2Block};
    crusher.Process(galah::ProcessContext{5}, inputs2, outputs2);
    CHECK_NEAR(outSecond[0], 0.5, 1e-12);
    CHECK_NEAR(outSecond[3], 0.5, 1e-12);
    CHECK_NEAR(outSecond[4], 1.5, 1e-12);
  }
}
