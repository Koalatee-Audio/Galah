#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/Modulation.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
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

std::vector<double> RunLfo(const std::vector<std::pair<int, double>>& params, int frames,
                            double sampleRate = 48000.0)
{
  galah::LfoProcessor lfo;
  galah::ParameterStore store;
  FillStore(lfo, params, store);
  lfo.SetParameterValues(store.Data(0));
  lfo.Prepare({sampleRate, 512});
  std::vector<double> output(static_cast<std::size_t>(frames), 0.0);

  for (int offset = 0; offset < frames; offset += 512)
  {
    const int chunk = std::min(512, frames - offset);
    double* outChannels[1] = {output.data() + offset};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* outputs[1] = {&outBlock};
    lfo.Process(galah::ProcessContext{chunk}, nullptr, outputs);
  }

  return output;
}

std::vector<double> RunEnvelope(galah::Processor& processor, galah::ParameterStore& store,
                                 const std::vector<double>& input, int sampleRate = 48000)
{
  processor.SetParameterValues(store.Data(0));
  processor.SetOutputParameterValues(store.Data(0));
  processor.Prepare({static_cast<double>(sampleRate), 512});
  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);

  for (int offset = 0; offset < static_cast<int>(input.size()); offset += 512)
  {
    const int chunk = std::min(512, static_cast<int>(input.size()) - offset);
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

std::vector<double> RunVca(galah::Processor& processor, galah::ParameterStore& store,
                            const std::vector<double>& signal, const std::vector<double>* mod,
                            bool modPortConnected)
{
  processor.SetParameterValues(store.Data(0));
  const int frames = static_cast<int>(signal.size());
  processor.Prepare({48000.0, 512});
  std::vector<double> inSignal = signal;
  std::vector<double> inMod = mod != nullptr ? *mod : std::vector<double>();
  std::vector<double> out(signal.size(), 0.0);

  for (int offset = 0; offset < frames; offset += 512)
  {
    const int chunk = std::min(512, frames - offset);
    double* signalChannels[1] = {inSignal.data() + offset};
    galah::AudioBlock signalBlock{signalChannels, 1, chunk};
    std::vector<double> zeroMod = modPortConnected && mod == nullptr
                                    ? std::vector<double>(static_cast<std::size_t>(chunk), 0.0)
                                    : std::vector<double>();
    double* modChannels[1] = {nullptr};

    if (mod != nullptr)
      modChannels[0] = inMod.data() + offset;
    else if (!zeroMod.empty())
      modChannels[0] = zeroMod.data();

    galah::AudioBlock modBlock{modChannels, 1, chunk};
    galah::AudioBlock* inputs[2] = {&signalBlock,
                                    modPortConnected || mod != nullptr ? &modBlock : nullptr};
    double* outChannels[1] = {out.data() + offset};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* outputs[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }

  return out;
}

std::vector<double> RunModDelay(galah::Processor& processor, galah::ParameterStore& store,
                                 const std::vector<double>& signal, const std::vector<double>* mod,
                                 bool modPortConnected = true)
{
  processor.SetParameterValues(store.Data(0));
  const int frames = static_cast<int>(signal.size());
  processor.Prepare({48000.0, 512});
  std::vector<double> inSignal = signal;
  std::vector<double> inMod = mod != nullptr ? *mod : std::vector<double>();
  std::vector<double> out(signal.size(), 0.0);

  for (int offset = 0; offset < frames; offset += 512)
  {
    const int chunk = std::min(512, frames - offset);
    double* signalChannels[1] = {inSignal.data() + offset};
    galah::AudioBlock signalBlock{signalChannels, 1, chunk};
    std::vector<double> zeroMod = modPortConnected && mod == nullptr
                                    ? std::vector<double>(static_cast<std::size_t>(chunk), 0.0)
                                    : std::vector<double>();
    double* modChannels[1] = {nullptr};

    if (mod != nullptr)
      modChannels[0] = inMod.data() + offset;
    else if (!zeroMod.empty())
      modChannels[0] = zeroMod.data();

    galah::AudioBlock modBlock{modChannels, 1, chunk};
    galah::AudioBlock* inputs[2] = {&signalBlock,
                                    modPortConnected || mod != nullptr ? &modBlock : nullptr};
    double* outChannels[1] = {out.data() + offset};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* outputs[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }

  return out;
}
} // namespace

void RunModulationChecks()
{
  // ---- LFO ----
  {
    galah::LfoProcessor lfo;
    CHECK_EQ(lfo.TypeId(), "lfo");
    CHECK_EQ(lfo.NumInputPorts(), 0);
    CHECK_EQ(lfo.NumOutputPorts(), 1);
    CHECK(lfo.OutputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(!lfo.IsLayoutFlexible());
    const std::vector<galah::ParameterDesc> descs = lfo.GetParameterDescs();
    CHECK_EQ(descs.size(), 3u);
    CHECK_EQ(descs[0].id, "waveform");
    CHECK_EQ(descs[1].id, "rate");
    CHECK_EQ(descs[2].id, "phase");
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Stepped));
    CHECK_EQ(descs[0].valueLabels.size(), 6u);
    CHECK_EQ(descs[0].valueLabels[0], "Sine");
    CHECK_EQ(descs[0].valueLabels[1], "Triangle");
    CHECK_EQ(descs[0].valueLabels[2], "Square");
    CHECK_EQ(descs[0].valueLabels[3], "Saw Up");
    CHECK_EQ(descs[0].valueLabels[4], "Saw Down");
    CHECK_EQ(descs[0].valueLabels[5], "Sample & Hold");
    CHECK(descs[1].minValue > 0.0 && std::isfinite(descs[1].maxValue));
    CHECK_EQ(descs[1].unit, "Hz");
    CHECK_EQ(descs[2].minValue, 0.0);
    CHECK_EQ(descs[2].maxValue, 360.0);
    CHECK_EQ(descs[2].unit, "deg");

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());

    // Sine, triangle, square and both saw directions over one 1 Hz cycle.
    const std::vector<double> sine = RunLfo({{0, 0.0}, {1, 1.0}, {2, 0.0}}, 48001);
    CHECK_NEAR(std::abs(sine[0]), 0.0, 1e-12);
    CHECK_NEAR(sine[12000], 1.0, 1e-9);
    CHECK_NEAR(sine[24000], 0.0, 1e-9);
    CHECK_NEAR(sine[36000], -1.0, 1e-9);
    CHECK_NEAR(sine[48000], 0.0, 1e-9);

    const std::vector<double> triangle = RunLfo({{0, 1.0}, {1, 1.0}}, 48001);
    CHECK_NEAR(triangle[0], -1.0, 1e-12);
    CHECK_NEAR(triangle[12000], 0.0, 1e-9);
    CHECK_NEAR(triangle[24000], 1.0, 1e-9);
    CHECK_NEAR(triangle[36000], 0.0, 1e-9);
    CHECK_NEAR(triangle[48000], -1.0, 1e-9);

    const std::vector<double> square = RunLfo({{0, 2.0}, {1, 1.0}}, 48000);
    CHECK_EQ(square[0], 1.0);
    CHECK_EQ(square[23999], 1.0);
    CHECK_EQ(square[24000], -1.0);

    const std::vector<double> sawUp = RunLfo({{0, 3.0}, {1, 1.0}}, 48000);
    CHECK_NEAR(sawUp[0], -1.0, 1e-12);
    CHECK_NEAR(sawUp[24000], 0.0, 1e-9);
    CHECK_NEAR(sawUp[47999], 1.0 - 2.0 / 48000.0, 1e-9);

    const std::vector<double> sawDown = RunLfo({{0, 4.0}, {1, 1.0}}, 48000);
    CHECK_NEAR(sawDown[0], 1.0, 1e-12);
    CHECK_NEAR(sawDown[24000], 0.0, 1e-9);
    CHECK_NEAR(sawDown[47999], -1.0 + 2.0 / 48000.0, 1e-9);

    // Sample & hold is constant within a cycle, steps at the boundary and is
    // deterministic across runs.
    const std::vector<double> hold = RunLfo({{0, 5.0}, {1, 100.0}}, 960);
    const std::vector<double> holdAgain = RunLfo({{0, 5.0}, {1, 100.0}}, 960);
    CHECK(MaxDifference(hold, holdAgain) == 0.0);

    for (int frame = 0; frame < 480; ++frame)
      CHECK_EQ(hold[static_cast<std::size_t>(frame)], hold[0]);

    for (int frame = 480; frame < 960; ++frame)
      CHECK_EQ(hold[static_cast<std::size_t>(frame)], hold[480]);

    CHECK(hold[0] != hold[480]);
    CHECK(hold[0] >= -1.0 && hold[0] <= 1.0);
    CHECK(hold[480] >= -1.0 && hold[480] <= 1.0);

    // Phase offset shifts the waveform: a 90 degree sine starts at its peak,
    // and a 180 degree square starts negative.
    const std::vector<double> shiftedSine = RunLfo({{0, 0.0}, {1, 1.0}, {2, 90.0}}, 480);
    CHECK_NEAR(shiftedSine[0], 1.0, 1e-9);
    const std::vector<double> shiftedSquare = RunLfo({{0, 2.0}, {1, 1.0}, {2, 180.0}}, 480);
    CHECK_EQ(shiftedSquare[0], -1.0);
    const std::vector<double> fullTurn = RunLfo({{0, 0.0}, {1, 1.0}, {2, 360.0}}, 480);
    CHECK_NEAR(fullTurn[0], 0.0, 1e-12);

    // Non-finite values fall back to defaults and a zero rate clamps to the
    // positive minimum instead of producing NaNs.
    const std::vector<double> fallback =
      RunLfo({{0, 0.0},
              {1, std::numeric_limits<double>::quiet_NaN()},
              {2, std::numeric_limits<double>::quiet_NaN()}},
             48001);
    CHECK_NEAR(fallback[12000], 1.0, 1e-9);

    const std::vector<double> slowRate = RunLfo({{0, 0.0}, {1, -5.0}, {2, 0.0}}, 48000);
    CHECK(std::isfinite(slowRate.back()));
    CHECK_NEAR(slowRate[48000 - 1], std::sin(2.0 * 3.141592653589793 * 0.01 * 47999 / 48000),
               1e-9);

    // Reset returns the generator to its start state.
    galah::LfoProcessor resetLfo;
    galah::ParameterStore resetStore;
    FillStore(resetLfo, {{0, 0.0}, {1, 1.0}}, resetStore);
    resetLfo.SetParameterValues(resetStore.Data(0));
    resetLfo.Prepare({48000.0, 512});
    std::vector<double> before(512, 0.0);
    std::vector<double> discard(512, 0.0);
    std::vector<double> after(512, 0.0);
    double* beforeChannels[1] = {before.data()};
    double* discardChannels[1] = {discard.data()};
    double* afterChannels[1] = {after.data()};
    galah::AudioBlock beforeBlock{beforeChannels, 1, 512};
    galah::AudioBlock discardBlock{discardChannels, 1, 512};
    galah::AudioBlock afterBlock{afterChannels, 1, 512};
    galah::AudioBlock* outputs[1] = {&beforeBlock};
    resetLfo.Process(galah::ProcessContext{512}, nullptr, outputs);
    outputs[0] = &discardBlock;
    resetLfo.Process(galah::ProcessContext{512}, nullptr, outputs);
    resetLfo.Reset();
    outputs[0] = &afterBlock;
    resetLfo.Process(galah::ProcessContext{512}, nullptr, outputs);
    CHECK_NEAR(after[0], 0.0, 1e-12);
    CHECK_NEAR(after[10], before[10], 1e-12);
  }

  // ---- Envelope follower ----
  {
    galah::EnvelopeFollowerProcessor follower;
    CHECK_EQ(follower.TypeId(), "envelope_follower");
    CHECK_EQ(follower.NumInputPorts(), 1);
    CHECK_EQ(follower.NumOutputPorts(), 1);
    CHECK(follower.IsLayoutFlexible());
    follower.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(follower.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(follower.OutputLayout(0) == galah::ChannelLayout::Stereo);
    const std::vector<galah::ParameterDesc> descs = follower.GetParameterDescs();
    CHECK_EQ(descs.size(), 5u);
    CHECK_EQ(descs[0].id, "mode");
    CHECK_EQ(descs[1].id, "attack");
    CHECK_EQ(descs[2].id, "release");
    CHECK_EQ(descs[3].id, "gain");
    CHECK_EQ(descs[4].id, "level");
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Stepped));
    CHECK(galah::HasFlag(descs[4].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[0].valueLabels.size(), 2u);
    CHECK_EQ(descs[0].valueLabels[0], "Peak");
    CHECK_EQ(descs[0].valueLabels[1], "RMS");
    CHECK_EQ(descs[1].unit, "ms");
    CHECK_EQ(descs[2].unit, "ms");
    CHECK_EQ(descs[3].unit, "%");
    CHECK_EQ(descs[3].displayScale, 100.0);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());

    // Peak mode with zero times follows |x| immediately.
    {
      galah::EnvelopeFollowerProcessor peak;
      galah::ParameterStore store;
      FillStore(peak, {{0, 0.0}, {1, 0.0}, {2, 0.0}, {3, 1.0}}, store);
      const std::vector<double> out =
        RunEnvelope(peak, store, {0.5, -0.25, -0.75, 0.0, 1.0});
      CHECK_NEAR(out[0], 0.5, 1e-12);
      CHECK_NEAR(out[1], 0.25, 1e-12);
      CHECK_NEAR(out[2], 0.75, 1e-12);
      CHECK_NEAR(out[3], 0.0, 1e-12);
      CHECK_NEAR(out[4], 1.0, 1e-12);

      // Gain scales the output.
      galah::EnvelopeFollowerProcessor scaled;
      FillStore(scaled, {{0, 0.0}, {1, 0.0}, {2, 0.0}, {3, 2.0}}, store);
      const std::vector<double> scaledOut = RunEnvelope(scaled, store, {0.5, 0.25});
      CHECK_NEAR(scaledOut[0], 1.0, 1e-12);
      CHECK_NEAR(scaledOut[1], 0.5, 1e-12);
      CHECK_NEAR(store.Get(4), 0.5, 1e-12);
    }

    // Attack rises quickly; release falls slowly.
    {
      galah::EnvelopeFollowerProcessor smoothed;
      galah::ParameterStore store;
      FillStore(smoothed, {{0, 0.0}, {1, 10.0}, {2, 100.0}, {3, 1.0}}, store);
      std::vector<double> input(9600, 0.0);
      std::fill(input.begin(), input.begin() + 4800, 1.0);
      const std::vector<double> out = RunEnvelope(smoothed, store, input);
      CHECK_NEAR(out[0], 1.0 - std::exp(-1.0 / 480.0), 1e-9);
      CHECK(out[4799] > 0.9999);
      // One release time constant later the envelope has fallen to ~1/e.
      CHECK_NEAR(out[4799 + 4800], std::exp(-1.0), 0.02);
      // After 100 ms the release has only dropped to about 0.9, much slower
      // than the attack reaches ~0.63 in the same number of samples.
      CHECK(out[4799 + 480] > 0.85);
    }

    // RMS mode averages power, so a sine settles near its RMS level while
    // Peak settles near its amplitude.
    {
      constexpr int kFrames = 48000;
      std::vector<double> sine(kFrames, 0.0);

      for (int frame = 0; frame < kFrames; ++frame)
        sine[static_cast<std::size_t>(frame)] =
          std::sin(2.0 * 3.141592653589793 * 220.0 * frame / 48000.0);

      galah::EnvelopeFollowerProcessor rms;
      galah::ParameterStore rmsStore;
      FillStore(rms, {{0, 1.0}, {1, 50.0}, {2, 50.0}, {3, 1.0}}, rmsStore);
      const std::vector<double> rmsOut = RunEnvelope(rms, rmsStore, sine);
      double rmsTail = 0.0;

      for (int frame = kFrames - 1024; frame < kFrames; ++frame)
        rmsTail += rmsOut[static_cast<std::size_t>(frame)] * rmsOut[static_cast<std::size_t>(frame)];

      rmsTail = std::sqrt(rmsTail / 1024.0);
      CHECK_NEAR(rmsTail, std::sqrt(0.5), 0.02);

      galah::EnvelopeFollowerProcessor peak;
      galah::ParameterStore peakStore;
      FillStore(peak, {{0, 0.0}, {1, 0.0}, {2, 50.0}, {3, 1.0}}, peakStore);
      const std::vector<double> peakOut = RunEnvelope(peak, peakStore, sine);
      double peakTail = 0.0;

      for (int frame = kFrames - 1024; frame < kFrames; ++frame)
        peakTail = std::max(peakTail, peakOut[static_cast<std::size_t>(frame)]);

      CHECK(peakTail > 0.95);
    }

    // Stereo follows each channel independently and matches two mono runs.
    {
      const std::vector<double> left = {0.8, -0.8, 0.4, -0.2, 0.0, 0.0, 0.0, 0.0};
      const std::vector<double> right = {0.1, 0.0, 0.5, -0.1, 0.0, 0.0, 0.0, 0.0};
      galah::EnvelopeFollowerProcessor monoLeft;
      galah::EnvelopeFollowerProcessor monoRight;
      galah::EnvelopeFollowerProcessor stereo(galah::ChannelLayout::Stereo);
      galah::ParameterStore monoStore;
      FillStore(monoLeft, {{0, 0.0}, {1, 0.0}, {2, 100.0}, {3, 1.0}}, monoStore);
      const std::vector<double> outLeft = RunEnvelope(monoLeft, monoStore, left);
      FillStore(monoRight, {{0, 0.0}, {1, 0.0}, {2, 100.0}, {3, 1.0}}, monoStore);
      const std::vector<double> outRight = RunEnvelope(monoRight, monoStore, right);

      galah::ParameterStore stereoStore;
      FillStore(stereo, {{0, 0.0}, {1, 0.0}, {2, 100.0}, {3, 1.0}}, stereoStore);
      stereo.SetParameterValues(stereoStore.Data(0));
      const int frames = static_cast<int>(left.size());
      stereo.Prepare({48000.0, frames});
      std::vector<double> leftIn = left;
      std::vector<double> rightIn = right;
      std::vector<double> stereoLeft(left.size(), 0.0);
      std::vector<double> stereoRight(right.size(), 0.0);
      double* inChannels[2] = {leftIn.data(), rightIn.data()};
      double* outChannels[2] = {stereoLeft.data(), stereoRight.data()};
      galah::AudioBlock inBlock{inChannels, 2, frames};
      galah::AudioBlock outBlock{outChannels, 2, frames};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      stereo.Process(galah::ProcessContext{frames}, inputs, outputs);
      CHECK(MaxDifference(stereoLeft, outLeft) < 1e-12);
      CHECK(MaxDifference(stereoRight, outRight) < 1e-12);
      CHECK(MaxDifference(stereoLeft, stereoRight) > 0.1);

      // Reset clears the detector.
      stereo.Reset();
      std::vector<double> zeros(left.size(), 0.0);
      std::fill(leftIn.begin(), leftIn.end(), 0.0);
      std::fill(rightIn.begin(), rightIn.end(), 0.0);
      stereo.Process(galah::ProcessContext{frames}, inputs, outputs);
      CHECK_NEAR(stereoLeft.back(), 0.0, 1e-12);
      CHECK_NEAR(stereoRight.back(), 0.0, 1e-12);
    }
  }

  // ---- VCA ----
  {
    galah::VcaProcessor vca;
    CHECK_EQ(vca.TypeId(), "vca");
    CHECK_EQ(vca.NumInputPorts(), 2);
    CHECK_EQ(vca.NumOutputPorts(), 1);
    CHECK(vca.IsLayoutFlexible());
    CHECK(vca.InputPortName(0).empty());
    CHECK_EQ(vca.InputPortName(1), "Mod");
    const std::vector<galah::ParameterDesc> descs = vca.GetParameterDescs();
    CHECK_EQ(descs.size(), 2u);
    CHECK_EQ(descs[0].id, "depth");
    CHECK_EQ(descs[1].id, "bias");
    CHECK_EQ(descs[0].defaultValue, 1.0);
    CHECK_EQ(descs[1].defaultValue, 0.0);
    CHECK_EQ(descs[0].displayScale, 100.0);
    CHECK_EQ(descs[1].displayScale, 100.0);
    CHECK(!descs[0].description.empty());
    CHECK(!descs[1].description.empty());

    vca.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(vca.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(vca.InputLayout(1) == galah::ChannelLayout::Stereo);
    CHECK(vca.OutputLayout(0) == galah::ChannelLayout::Stereo);

    galah::ParameterStore store;

    // out = in * (bias + depth * mod), including negative depth/bias.
    {
      galah::VcaProcessor amp;
      FillStore(amp, {{0, 2.0}, {1, 0.25}}, store);
      const std::vector<double> signal = {1.0, 2.0, 3.0, 4.0};
      const std::vector<double> mod = {0.5, -0.5, 1.0, 0.0};
      const std::vector<double> out = RunVca(amp, store, signal, &mod, true);
      CHECK_NEAR(out[0], 1.25, 1e-12);
      CHECK_NEAR(out[1], -1.5, 1e-12);
      CHECK_NEAR(out[2], 6.75, 1e-12);
      CHECK_NEAR(out[3], 1.0, 1e-12);

      galah::VcaProcessor inverted;
      FillStore(inverted, {{0, -1.0}, {1, 0.5}}, store);
      const std::vector<double> ones = {1.0, -2.0};
      const std::vector<double> modOnes = {1.0, 1.0};
      const std::vector<double> invertedOut = RunVca(inverted, store, ones, &modOnes, true);
      CHECK_NEAR(invertedOut[0], -0.5, 1e-12);
      CHECK_NEAR(invertedOut[1], 1.0, 1e-12);
    }

    // An unconnected Mod reads as silence: default bias 0 silences the output;
    // bias 1 passes the signal through unchanged.
    {
      galah::VcaProcessor silent;
      FillStore(silent, {{0, 1.0}, {1, 0.0}}, store);
      const std::vector<double> signal = {0.5, -0.25, 1.0};
      const std::vector<double> outNull = RunVca(silent, store, signal, nullptr, false);
      CHECK(MaxDifference(outNull, {0.0, 0.0, 0.0}) == 0.0);

      galah::VcaProcessor silentBlock;
      FillStore(silentBlock, {{0, 1.0}, {1, 0.0}}, store);
      const std::vector<double> outSilent = RunVca(silentBlock, store, signal, nullptr, true);
      CHECK(MaxDifference(outSilent, {0.0, 0.0, 0.0}) == 0.0);

      galah::VcaProcessor pass;
      FillStore(pass, {{0, 1.0}, {1, 1.0}}, store);
      const std::vector<double> outPass = RunVca(pass, store, signal, nullptr, false);
      CHECK(MaxDifference(outPass, signal) == 0.0);
    }

    // Depth and bias ramp smoothly over 10 ms (480 samples at 48 kHz).
    {
      galah::VcaProcessor amp;
      galah::ParameterStore liveStore;
      FillStore(amp, {{0, 1.0}, {1, 0.0}}, liveStore);
      amp.SetParameterValues(liveStore.Data(0));
      amp.Prepare({48000.0, 512});

      std::vector<double> signal(600, 1.0);
      std::vector<double> mod(600, 1.0);
      std::vector<double> out(600, 0.0);
      double* signalChannels[1] = {signal.data()};
      double* modChannels[1] = {mod.data()};
      galah::AudioBlock signalBlock{signalChannels, 1, 600};
      galah::AudioBlock modBlock{modChannels, 1, 600};
      galah::AudioBlock* inputs[2] = {&signalBlock, &modBlock};
      double* outChannels[1] = {out.data()};
      galah::AudioBlock outBlock{outChannels, 1, 600};
      galah::AudioBlock* outputs[1] = {&outBlock};
      amp.Process(galah::ProcessContext{600}, inputs, outputs);
      CHECK_NEAR(out[599], 1.0, 1e-12);

      liveStore.Set(0, 0.0);
      amp.Process(galah::ProcessContext{600}, inputs, outputs);
      CHECK_NEAR(out[0], 1.0 - 1.0 / 480.0, 1e-9);
      CHECK_NEAR(out[239], 0.5, 0.01);
      CHECK_NEAR(out[479], 0.0, 1e-12);
      CHECK_NEAR(out[599], 0.0, 1e-12);
    }

    // Stereo VCA channels are independent and match two mono instances.
    {
      galah::VcaProcessor stereo(galah::ChannelLayout::Stereo);
      galah::ParameterStore stereoStore;
      FillStore(stereo, {{0, 0.7}, {1, 0.2}}, stereoStore);
      stereo.SetParameterValues(stereoStore.Data(0));
      stereo.Prepare({48000.0, 4});
      std::vector<double> signalLeft = {1.0, 2.0, 3.0, 4.0};
      std::vector<double> signalRight = {-1.0, 0.5, 0.25, -2.0};
      std::vector<double> modLeft = {0.5, -0.5, 1.0, 0.0};
      std::vector<double> modRight = {-1.0, 0.25, 0.5, -0.75};
      std::vector<double> outLeft(4, 0.0);
      std::vector<double> outRight(4, 0.0);
      double* signalChannels[2] = {signalLeft.data(), signalRight.data()};
      double* modChannels[2] = {modLeft.data(), modRight.data()};
      double* outChannels[2] = {outLeft.data(), outRight.data()};
      galah::AudioBlock signalBlock{signalChannels, 2, 4};
      galah::AudioBlock modBlock{modChannels, 2, 4};
      galah::AudioBlock outBlock{outChannels, 2, 4};
      galah::AudioBlock* inputs[2] = {&signalBlock, &modBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      stereo.Process(galah::ProcessContext{4}, inputs, outputs);

      galah::VcaProcessor mono;
      galah::ParameterStore monoStore;
      FillStore(mono, {{0, 0.7}, {1, 0.2}}, monoStore);
      const std::vector<double> expectedLeft = RunVca(mono, monoStore, signalLeft, &modLeft, true);
      FillStore(mono, {{0, 0.7}, {1, 0.2}}, monoStore);
      const std::vector<double> expectedRight =
        RunVca(mono, monoStore, signalRight, &modRight, true);
      CHECK(MaxDifference(outLeft, expectedLeft) < 1e-12);
      CHECK(MaxDifference(outRight, expectedRight) < 1e-12);
    }
  }

  // ---- Modulated delay ----
  {
    galah::ModDelayProcessor delay;
    CHECK_EQ(delay.TypeId(), "mod_delay");
    CHECK_EQ(delay.NumInputPorts(), 2);
    CHECK_EQ(delay.NumOutputPorts(), 1);
    CHECK(delay.IsLayoutFlexible());
    CHECK(delay.InputPortName(0).empty());
    CHECK_EQ(delay.InputPortName(1), "Mod");
    CHECK_EQ(delay.LatencySamples(), 0);
    const std::vector<galah::ParameterDesc> descs = delay.GetParameterDescs();
    CHECK_EQ(descs.size(), 4u);
    CHECK_EQ(descs[0].id, "time");
    CHECK_EQ(descs[1].id, "depth");
    CHECK_EQ(descs[2].id, "feedback");
    CHECK_EQ(descs[3].id, "mix");
    CHECK_EQ(descs[0].maxValue, 2000.0);
    CHECK_EQ(descs[1].maxValue, 200.0);
    CHECK_EQ(descs[2].maxValue, 0.95);
    CHECK_EQ(descs[3].maxValue, 1.0);
    CHECK_EQ(descs[0].defaultValue, 20.0);
    CHECK_EQ(descs[3].defaultValue, 0.5);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());

    delay.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(delay.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(delay.InputLayout(1) == galah::ChannelLayout::Stereo);
    CHECK(delay.OutputLayout(0) == galah::ChannelLayout::Stereo);

    galah::ParameterStore store;

    // Pure integer delay: a 4 ms (192 sample) delay passes an impulse at frame
    // 192 with mix = 1 and feedback = 0.
    {
      galah::ModDelayProcessor pure;
      FillStore(pure, {{0, 4.0}, {1, 0.0}, {2, 0.0}, {3, 1.0}}, store);
      std::vector<double> impulse(512, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> out = RunModDelay(pure, store, impulse, nullptr, false);
      CHECK_NEAR(out[191], 0.0, 1e-12);
      CHECK_NEAR(out[192], 1.0, 1e-9);
      CHECK_NEAR(out[193], 0.0, 1e-9);
      CHECK_NEAR(out[0], 0.0, 1e-12);
    }

    // Fractional read time interpolates between neighbouring samples: 2.51 ms
    // at 48 kHz is 120.48 samples, so a unit impulse at sample 0 spreads
    // across samples 120 and 121 with weights 0.52 and 0.48.
    {
      galah::ModDelayProcessor fractional;
      FillStore(fractional, {{0, 2.51}, {1, 0.0}, {2, 0.0}, {3, 1.0}}, store);
      std::vector<double> impulse(512, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> out = RunModDelay(fractional, store, impulse, nullptr, false);
      CHECK_NEAR(out[120], 0.52, 1e-9);
      CHECK_NEAR(out[121], 0.48, 1e-9);
      CHECK_NEAR(out[119], 0.0, 1e-9);
      CHECK_NEAR(out[122], 0.0, 1e-9);
      CHECK_NEAR(out[120] + out[121], 1.0, 1e-9);
    }

    // Feedback repeats decay geometrically; mix blends dry and delayed.
    {
      galah::ModDelayProcessor repeating;
      FillStore(repeating, {{0, 1.0}, {1, 0.0}, {2, 0.5}, {3, 1.0}}, store);
      std::vector<double> impulse(512, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> out = RunModDelay(repeating, store, impulse, nullptr, false);
      CHECK_NEAR(out[0], 0.0, 1e-9);
      CHECK_NEAR(out[48], 1.0, 1e-9);
      CHECK_NEAR(out[96], 0.5, 1e-9);
      CHECK_NEAR(out[144], 0.25, 1e-9);
      CHECK_NEAR(out[192], 0.125, 1e-9);

      galah::ModDelayProcessor mixed;
      FillStore(mixed, {{0, 1.0}, {1, 0.0}, {2, 0.0}, {3, 0.5}}, store);
      const std::vector<double> mixedOut = RunModDelay(mixed, store, impulse, nullptr, false);
      CHECK_NEAR(mixedOut[0], 0.5, 1e-9);
      CHECK_NEAR(mixedOut[48], 0.5, 1e-9);

      galah::ModDelayProcessor dry;
      FillStore(dry, {{0, 1.0}, {1, 0.0}, {2, 0.0}, {3, 0.0}}, store);
      const std::vector<double> dryOut = RunModDelay(dry, store, impulse, nullptr, false);
      CHECK_NEAR(dryOut[0], 1.0, 1e-12);
      CHECK_NEAR(dryOut[48], 0.0, 1e-12);
    }

    // The Mod input shifts read time by depth * mod (per sample).
    {
      galah::ModDelayProcessor positive;
      FillStore(positive, {{0, 2.0}, {1, 1.0}, {2, 0.0}, {3, 1.0}}, store);
      std::vector<double> impulse(512, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> modPositive(512, 1.0);
      const std::vector<double> positiveOut =
        RunModDelay(positive, store, impulse, &modPositive, true);
      CHECK_NEAR(positiveOut[96], 0.0, 1e-9);
      CHECK_NEAR(positiveOut[144], 1.0, 1e-9);

      galah::ModDelayProcessor negative;
      FillStore(negative, {{0, 2.0}, {1, 1.0}, {2, 0.0}, {3, 1.0}}, store);
      const std::vector<double> modNegative(512, -1.0);
      const std::vector<double> negativeOut =
        RunModDelay(negative, store, impulse, &modNegative, true);
      CHECK_NEAR(negativeOut[48], 1.0, 1e-9);
      CHECK_NEAR(negativeOut[144], 0.0, 1e-9);

      // Unconnected Mod behaves like a zero mod signal.
      galah::ModDelayProcessor unmodulated;
      FillStore(unmodulated, {{0, 2.0}, {1, 1.0}, {2, 0.0}, {3, 1.0}}, store);
      const std::vector<double> unmodOut =
        RunModDelay(unmodulated, store, impulse, nullptr, false);
      CHECK_NEAR(unmodOut[96], 1.0, 1e-9);
    }

    // Changing TimeMs ramps the read time over 10 ms rather than jumping.
    {
      galah::ModDelayProcessor ramped;
      galah::ParameterStore liveStore;
      FillStore(ramped, {{0, 1.0}, {1, 0.0}, {2, 0.0}, {3, 1.0}}, liveStore);
      ramped.SetParameterValues(liveStore.Data(0));
      ramped.Prepare({48000.0, 512});
      liveStore.Set(0, 2.0);
      std::vector<double> impulse(512, 0.0);
      impulse[0] = 1.0;
      std::vector<double> out(512, 0.0);
      double* inChannels[1] = {impulse.data()};
      double* outChannels[1] = {out.data()};
      galah::AudioBlock inBlock{inChannels, 1, 512};
      galah::AudioBlock outBlock{outChannels, 1, 512};
      galah::AudioBlock* inputs[2] = {&inBlock, nullptr};
      galah::AudioBlock* outputs[1] = {&outBlock};
      ramped.Process(galah::ProcessContext{512}, inputs, outputs);
      double early = 0.0;

      for (int frame = 48; frame <= 60; ++frame)
        early += std::abs(out[static_cast<std::size_t>(frame)]);

      double late = 0.0;

      for (int frame = 90; frame <= 100; ++frame)
        late += std::abs(out[static_cast<std::size_t>(frame)]);

      CHECK_NEAR(out[54], 0.5, 1e-6);
      CHECK(early > 0.5);
      CHECK_NEAR(late, 0.0, 1e-9);
    }

    // FeedbackBreakSamples reports the shortest guaranteed delay only when no
    // dry path exists.
    {
      galah::ModDelayProcessor breaker;
      galah::ParameterStore breakerStore;
      FillStore(breaker, {{0, 2.0}, {1, 0.5}, {2, 0.0}, {3, 1.0}}, breakerStore);
      breaker.SetParameterValues(breakerStore.Data(0));
      CHECK_EQ(breaker.FeedbackBreakSamples(), 1);
      breaker.Prepare({48000.0, 512});
      CHECK_EQ(breaker.FeedbackBreakSamples(), 72);

      galah::ModDelayProcessor deeper;
      FillStore(deeper, {{0, 1.0}, {1, 5.0}, {2, 0.0}, {3, 1.0}}, breakerStore);
      deeper.SetParameterValues(breakerStore.Data(0));
      deeper.Prepare({48000.0, 512});
      CHECK_EQ(deeper.FeedbackBreakSamples(), 1);

      galah::ModDelayProcessor dryMix;
      FillStore(dryMix, {{0, 2.0}, {1, 0.5}, {2, 0.0}, {3, 0.5}}, breakerStore);
      dryMix.SetParameterValues(breakerStore.Data(0));
      dryMix.Prepare({48000.0, 512});
      CHECK_EQ(dryMix.FeedbackBreakSamples(), 0);
    }

    // Constructor limits size the parameter domains and the delay buffer.
    {
      galah::ModDelayProcessor small(10, 2.0);
      const std::vector<galah::ParameterDesc> smallDescs = small.GetParameterDescs();
      CHECK_EQ(smallDescs[0].maxValue, 10.0);
      CHECK_EQ(smallDescs[1].maxValue, 2.0);
      galah::ParameterStore smallStore;
      FillStore(small, {{0, 10.0}, {1, 2.0}, {2, 0.0}, {3, 1.0}}, smallStore);
      std::vector<double> impulse(700, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> mod(700, 1.0);
      const std::vector<double> out = RunModDelay(small, smallStore, impulse, &mod, true);
      // Base 10 ms + full depth 2 ms = 576 samples at 48 kHz.
      CHECK_NEAR(out[576], 1.0, 1e-9);
    }

    // A modulation peak beyond the depth domain clamps to the prepared ring
    // capacity instead of reading outside the allocated buffer.
    {
      galah::ModDelayProcessor bounded(2, 1.0);
      galah::ParameterStore boundedStore;
      FillStore(bounded, {{0, 2.0}, {1, 1.0}, {2, 0.0}, {3, 1.0}}, boundedStore);
      std::vector<double> impulse(400, 0.0);
      impulse[0] = 1.0;
      const std::vector<double> hugeMod(400, 1000.0);
      const std::vector<double> out =
        RunModDelay(bounded, boundedStore, impulse, &hugeMod, true);
      // Capacity is ceil((2 + 1) ms * 48 samples/ms) + 2 = 146; the read time
      // clamps to capacity - 2 = 144 samples, so the impulse lands there.
      CHECK_NEAR(out[143], 0.0, 1e-12);
      CHECK_NEAR(out[144], 1.0, 1e-9);
      CHECK_NEAR(out[145], 0.0, 1e-9);
    }

    // Stereo channels are independent.
    {
      galah::ModDelayProcessor stereo(2000, 200.0, galah::ChannelLayout::Stereo);
      galah::ParameterStore stereoStore;
      FillStore(stereo, {{0, 1.0}, {1, 0.0}, {2, 0.0}, {3, 1.0}}, stereoStore);
      stereo.SetParameterValues(stereoStore.Data(0));
      stereo.Prepare({48000.0, 128});
      std::vector<double> left(128, 0.0);
      std::vector<double> right(128, 0.0);
      left[0] = 1.0;
      std::vector<double> outLeft(128, 0.0);
      std::vector<double> outRight(128, 0.0);
      double* inChannels[2] = {left.data(), right.data()};
      double* outChannels[2] = {outLeft.data(), outRight.data()};
      galah::AudioBlock inBlock{inChannels, 2, 128};
      galah::AudioBlock outBlock{outChannels, 2, 128};
      galah::AudioBlock* inputs[2] = {&inBlock, nullptr};
      galah::AudioBlock* outputs[1] = {&outBlock};
      stereo.Process(galah::ProcessContext{128}, inputs, outputs);
      CHECK_NEAR(outLeft[47], 0.0, 1e-12);
      CHECK_NEAR(outLeft[48], 1.0, 1e-9);
      CHECK_NEAR(outRight[48], 0.0, 1e-12);
    }
  }

  // ---- Graph wiring for modulation ports ----
  {
    galah::ProcessorRegistry registry;
    registry.Register("gain", [](const galah::NodeDesc&)
                      {
                        return std::make_unique<galah::LinearGainProcessor>(
                          galah::ChannelLayout::Mono);
                      });
    registry.Register("lfo", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::LfoProcessor>(); });
    registry.Register("vca", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::VcaProcessor>(); });
    registry.Register("svf", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::SvfProcessor>(); });
    registry.Register("mod_delay", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::ModDelayProcessor>(); });
    registry.Register("mixer2", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::MixerProcessor>(2); });

    // An external input wired directly to a Mod port drives the VCA.
    {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "vca", .parameters = {{"depth", 2.0}, {"bias", 0.5}}}};
      desc.inputs = {{0, 0, galah::ChannelLayout::Mono},
                     {0, 1, galah::ChannelLayout::Mono}};
      desc.outputs = {{0, 0}};
      galah::CompileResult compiled = galah::Compile(desc, registry);
      CHECK(compiled.Succeeded());

      if (compiled.graph)
      {
        compiled.graph->Prepare({48000.0, 2});
        std::vector<double> signal = {2.0, -4.0};
        std::vector<double> mod = {0.5, -0.25};
        std::vector<double> out(2, 0.0);
        double* signalChannels[1] = {signal.data()};
        double* modChannels[1] = {mod.data()};
        double* outChannels[1] = {out.data()};
        galah::AudioBlock signalBlock{signalChannels, 1, 2};
        galah::AudioBlock modBlock{modChannels, 1, 2};
        galah::AudioBlock outBlock{outChannels, 1, 2};
        galah::AudioBlock* inputs[2] = {&signalBlock, &modBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{2}, inputs, outputs);
        CHECK_NEAR(out[0], 2.0 * (0.5 + 2.0 * 0.5), 1e-12);
        CHECK_NEAR(out[1], -4.0 * (0.5 + 2.0 * -0.25), 1e-12);
      }
    }

    // An unconnected Mod input compiles and reads as silence.
    {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "vca", .parameters = {{"depth", 1.0}, {"bias", 1.0}}}};
      desc.inputs = {{0, 0, galah::ChannelLayout::Mono}};
      desc.outputs = {{0, 0}};
      galah::CompileResult compiled = galah::Compile(desc, registry);
      CHECK(compiled.Succeeded());

      if (compiled.graph)
      {
        compiled.graph->Prepare({48000.0, 3});
        std::vector<double> signal = {0.5, -1.0, 2.0};
        std::vector<double> out(3, 0.0);
        double* inChannels[1] = {signal.data()};
        double* outChannels[1] = {out.data()};
        galah::AudioBlock inBlock{inChannels, 1, 3};
        galah::AudioBlock outBlock{outChannels, 1, 3};
        galah::AudioBlock* inputs[1] = {&inBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{3}, inputs, outputs);
        CHECK_NEAR(out[0], 0.5, 1e-12);
        CHECK_NEAR(out[1], -1.0, 1e-12);
        CHECK_NEAR(out[2], 2.0, 1e-12);
      }
    }

    // A mono Mod source feeding a stereo VCA is duplicated to both channels.
    {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "vca", .parameters = {{"depth", 1.0}, {"bias", 0.0}}}};
      desc.inputs = {{0, 0, galah::ChannelLayout::Stereo},
                     {0, 1, galah::ChannelLayout::Mono}};
      desc.outputs = {{0, 0}};
      galah::CompileResult compiled = galah::Compile(desc, registry);
      CHECK(compiled.Succeeded());

      if (compiled.graph)
      {
        compiled.graph->Prepare({48000.0, 1});
        CHECK(compiled.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
        CHECK(compiled.graph->InputLayout(1) == galah::ChannelLayout::Mono);
        CHECK(compiled.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

        double left = 2.0;
        double right = -3.0;
        double mod = 0.5;
        double outLeft = 0.0;
        double outRight = 0.0;
        double* stereoChannels[2] = {&left, &right};
        double* monoChannels[1] = {&mod};
        double* outChannels[2] = {&outLeft, &outRight};
        galah::AudioBlock stereoBlock{stereoChannels, 2, 1};
        galah::AudioBlock monoBlock{monoChannels, 1, 1};
        galah::AudioBlock outBlock{outChannels, 2, 1};
        galah::AudioBlock* inputs[2] = {&stereoBlock, &monoBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{1}, inputs, outputs);
        CHECK_NEAR(outLeft, 1.0, 1e-12);
        CHECK_NEAR(outRight, -1.5, 1e-12);
      }
    }

    // LFO output wired to a VCA Mod port drives tremolo.
    {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "lfo", .parameters = {{"waveform", 2.0}, {"rate", 1.0}}},
                    {.typeId = "vca", .parameters = {{"depth", 1.0}, {"bias", 0.0}}}};
      desc.inputs = {{1, 0, galah::ChannelLayout::Mono}};
      desc.wires = {{0, 0, 1, 1}};
      desc.outputs = {{1, 0}};
      galah::CompileResult compiled = galah::Compile(desc, registry);
      CHECK(compiled.Succeeded());

      if (compiled.graph)
      {
        compiled.graph->Prepare({48000.0, 24000});
        std::vector<double> signal(24001, 2.0);
        std::vector<double> out(24001, 0.0);
        double* inChannels[1] = {signal.data()};
        double* outChannels[1] = {out.data()};
        galah::AudioBlock inBlock{inChannels, 1, 24001};
        galah::AudioBlock outBlock{outChannels, 1, 24001};
        galah::AudioBlock* inputs[1] = {&inBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{24001}, inputs, outputs);
        CHECK_NEAR(out[0], 2.0, 1e-12);
        CHECK_NEAR(out[23999], 2.0, 1e-12);
        CHECK_NEAR(out[24000], -2.0, 1e-12);
      }
    }

    // Unconnected SVF Mod port: a node with mod_depth set still matches the
    // unmodulated filter bit for bit.
    {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "svf",
                     .parameters = {{"mode", 0.0},
                                    {"frequency", 1000.0},
                                    {"q", 0.707},
                                    {"gain", 0.0},
                                    {"mod_depth", 2.0}}}};
      desc.inputs = {{0, 0, galah::ChannelLayout::Mono}};
      desc.outputs = {{0, 0}};
      galah::CompileResult compiled = galah::Compile(desc, registry);
      CHECK(compiled.Succeeded());

      if (compiled.graph)
      {
        compiled.graph->Prepare({48000.0, 256});
        std::vector<double> input(256, 0.0);
        std::vector<double> out(256, 0.0);

        for (int frame = 0; frame < 256; ++frame)
          input[static_cast<std::size_t>(frame)] = std::sin(0.1 * frame);

        double* inChannels[1] = {input.data()};
        double* outChannels[1] = {out.data()};
        galah::AudioBlock inBlock{inChannels, 1, 256};
        galah::AudioBlock outBlock{outChannels, 1, 256};
        galah::AudioBlock* inputs[1] = {&inBlock};
        galah::AudioBlock* outputs[1] = {&outBlock};
        compiled.graph->Process(galah::ProcessContext{256}, inputs, outputs);

        galah::Svf reference(galah::Svf::Mode::LowPass, 1000.0);
        reference.SetQ(0.707);
        reference.SetGain(0.0);
        reference.SetSampleRate(48000.0);
        std::vector<double> expected(256, 0.0);
        reference.ProcessBlock(input.data(), expected.data(), 256);
        CHECK(MaxDifference(out, expected) == 0.0);
      }
    }

    // A mod_delay with mix=1 and a real delay breaks a graph feedback cycle;
    // with a dry path (mix < 1) the cycle is rejected.
    {
      galah::GraphDesc feedback;
      feedback.nodes = {
        {.typeId = "mixer2", .parameters = {{"gain0", 1.0}, {"gain1", 1.0}}},
        {.typeId = "mod_delay",
         .parameters = {{"time", 1.0}, {"depth", 0.0}, {"feedback", 0.0}, {"mix", 1.0}}},
        {.typeId = "gain", .parameters = {{"gain", 0.5}}}};
      feedback.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 0, 1}};
      feedback.inputs = {{0, 0, galah::ChannelLayout::Mono}};
      feedback.outputs = {{1, 0}};
      galah::CompileResult cycled = galah::Compile(feedback, registry);
      CHECK(cycled.Succeeded());

      feedback.nodes[1].parameters[3].value = 0.5;
      galah::CompileResult dryCycle = galah::Compile(feedback, registry);
      CHECK(!dryCycle.Succeeded());
      bool cycleError = false;

      for (const galah::GraphError& error : dryCycle.errors)
      {
        if (error.code == galah::GraphErrorCode::Cycle)
          cycleError = true;
      }

      CHECK(cycleError);
    }
  }
}
