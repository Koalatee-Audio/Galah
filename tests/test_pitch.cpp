#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/PitchDetector.h"
#include "galah/PitchShift.h"
#include "test_harness.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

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

std::vector<double> Sine(int frames, double frequency, double amplitude = 1.0)
{
  std::vector<double> values(static_cast<std::size_t>(frames), 0.0);

  for (int frame = 0; frame < frames; ++frame)
    values[static_cast<std::size_t>(frame)] =
      amplitude * std::sin(2.0 * kPi * frequency * frame / 48000.0);

  return values;
}

void RunDetector(galah::PitchDetectorProcessor& detector, galah::ParameterStore& store,
                 const std::vector<double>& input, std::vector<double>& output, int chunkSize = 512)
{
  detector.SetParameterValues(store.Data(0));
  detector.SetOutputParameterValues(store.Data(0));
  detector.Prepare({48000.0, chunkSize});
  std::vector<double> in = input;
  output.assign(input.size(), 0.0);

  for (int offset = 0; offset < static_cast<int>(input.size()); offset += chunkSize)
  {
    const int chunk = std::min(chunkSize, static_cast<int>(input.size()) - offset);
    double* inChannels[1] = {in.data() + offset};
    double* outChannels[1] = {output.data() + offset};
    galah::AudioBlock inBlock{inChannels, 1, chunk};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    detector.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }
}

double MaxDifference(const std::vector<double>& a, const std::vector<double>& b)
{
  double diff = 0.0;

  for (std::size_t index = 0; index < std::min(a.size(), b.size()); ++index)
    diff = std::max(diff, std::abs(a[index] - b[index]));

  return diff;
}

void ProcessPrepared(galah::PitchShiftProcessor& processor, const std::vector<double>& input,
                     std::vector<double>& output, int chunkSize = 512)
{
  const int frames = static_cast<int>(input.size());
  std::vector<double> in = input;
  output.assign(input.size(), 0.0);

  for (int offset = 0; offset < frames; offset += chunkSize)
  {
    const int chunk = std::min(chunkSize, frames - offset);
    double* inChannels[1] = {in.data() + offset};
    double* outChannels[1] = {output.data() + offset};
    galah::AudioBlock inBlock{inChannels, 1, chunk};
    galah::AudioBlock outBlock{outChannels, 1, chunk};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    processor.Process(galah::ProcessContext{chunk}, inputs, outputs);
  }
}

double EstimateFrequency(const std::vector<double>& samples, int begin, int end)
{
  std::vector<double> crossings;

  for (int index = begin + 1; index < end; ++index)
  {
    const double previous = samples[static_cast<std::size_t>(index - 1)];
    const double current = samples[static_cast<std::size_t>(index)];

    if (previous <= 0.0 && current > 0.0)
    {
      const double fraction = -previous / (current - previous);
      crossings.push_back(static_cast<double>(index - 1) + fraction);
    }
  }

  if (crossings.size() < 2)
    return 0.0;

  const double span = crossings.back() - crossings.front();
  return span > 0.0 ? 48000.0 * static_cast<double>(crossings.size() - 1) / span : 0.0;
}

double PeakAbs(const std::vector<double>& samples, int begin, int end)
{
  double peak = 0.0;

  for (int index = begin; index < end; ++index)
    peak = std::max(peak, std::abs(samples[static_cast<std::size_t>(index)]));

  return peak;
}
} // namespace

void RunPitchChecks()
{
  // Metadata: min/max search bounds and three block-rate Output parameters.
  {
    galah::PitchDetectorProcessor detector;
    CHECK_EQ(detector.TypeId(), "pitch_detector");
    CHECK_EQ(detector.NumInputPorts(), 1);
    CHECK_EQ(detector.NumOutputPorts(), 1);
    CHECK(detector.IsLayoutFlexible());
    CHECK(detector.LatencySamples() == 0);
    const std::vector<galah::ParameterDesc> descs = detector.GetParameterDescs();
    CHECK_EQ(descs.size(), 5u);
    CHECK_EQ(descs[0].id, "min_hz");
    CHECK_EQ(descs[1].id, "max_hz");
    CHECK_EQ(descs[2].id, "frequency");
    CHECK_EQ(descs[3].id, "level");
    CHECK_EQ(descs[4].id, "confidence");
    CHECK_EQ(descs[0].unit, "Hz");
    CHECK_EQ(descs[1].unit, "Hz");
    CHECK_EQ(descs[0].defaultValue, 50.0);
    CHECK_EQ(descs[1].defaultValue, 2000.0);
    CHECK(galah::HasFlag(descs[2].flags, galah::ParameterFlags::Output));
    CHECK(galah::HasFlag(descs[3].flags, galah::ParameterFlags::Output));
    CHECK(galah::HasFlag(descs[4].flags, galah::ParameterFlags::Output));
    CHECK_EQ(descs[4].minValue, 0.0);
    CHECK_EQ(descs[4].maxValue, 1.0);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());
  }

  // A sine passes through unchanged while frequency, level and confidence
  // are published.
  {
    constexpr int kFrames = 4096;
    const std::vector<double> input = Sine(kFrames, 440.0, 0.5);
    galah::PitchDetectorProcessor detector;
    galah::ParameterStore store;
    FillStore(detector, {}, store);
    std::vector<double> output;
    RunDetector(detector, store, input, output);
    CHECK(MaxDifference(input, output) == 0.0);
    CHECK_NEAR(store.Get(2), 440.0, 1.0);
    CHECK_NEAR(store.Get(3), 0.5 / std::sqrt(2.0), 0.05);
    CHECK(store.Get(4) > 0.9);

    // Other pitches in range track accurately; level scales with amplitude.
    for (const double frequency : {82.41, 110.0, 220.0, 880.0, 1318.51})
    {
      galah::PitchDetectorProcessor pitched;
      galah::ParameterStore pitchedStore;
      FillStore(pitched, {}, pitchedStore);
      const std::vector<double> pitchedInput = Sine(kFrames, frequency, 0.25);
      std::vector<double> pitchedOutput;
      RunDetector(pitched, pitchedStore, pitchedInput, pitchedOutput);
      CHECK_NEAR(pitchedStore.Get(2), frequency, 1.0);
      CHECK_NEAR(pitchedStore.Get(3), 0.25 / std::sqrt(2.0), 0.03);
      CHECK(pitchedStore.Get(4) > 0.9);
    }
  }

  // min_hz/max_hz restrict the search: a 220 Hz signal is ignored when the
  // range starts at 300 Hz.
  {
    constexpr int kFrames = 4096;
    const std::vector<double> input = Sine(kFrames, 220.0, 0.5);
    galah::PitchDetectorProcessor detector;
    galah::ParameterStore store;
    FillStore(detector, {{0, 300.0}, {1, 600.0}}, store);
    std::vector<double> output;
    RunDetector(detector, store, input, output);
    CHECK(MaxDifference(input, output) == 0.0);
    CHECK(std::abs(store.Get(2) - 220.0) > 20.0);
  }

  // Silence reports zero frequency, level and confidence; Reset clears both
  // the analysis window and the published outputs.
  {
    galah::PitchDetectorProcessor detector;
    galah::ParameterStore store;
    FillStore(detector, {}, store);
    std::vector<double> output;
    RunDetector(detector, store, std::vector<double>(4096, 0.0), output);
    CHECK_EQ(store.Get(2), 0.0);
    CHECK_EQ(store.Get(3), 0.0);
    CHECK_EQ(store.Get(4), 0.0);

    galah::PitchDetectorProcessor detectorReset;
    galah::ParameterStore resetStore;
    FillStore(detectorReset, {}, resetStore);
    detectorReset.SetParameterValues(resetStore.Data(0));
    detectorReset.SetOutputParameterValues(resetStore.Data(0));
    detectorReset.Prepare({48000.0, 512});
    std::vector<double> tone = Sine(4096, 440.0, 0.5);
    std::vector<double> out(4096, 0.0);
    double* inChannels[1] = {tone.data()};
    double* outChannels[1] = {out.data()};
    galah::AudioBlock inBlock{inChannels, 1, 4096};
    galah::AudioBlock outBlock{outChannels, 1, 4096};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    detectorReset.Process(galah::ProcessContext{4096}, inputs, outputs);
    CHECK(resetStore.Get(2) > 400.0);
    detectorReset.Reset();
    CHECK_EQ(resetStore.Get(2), 0.0);
    CHECK_EQ(resetStore.Get(3), 0.0);
    CHECK_EQ(resetStore.Get(4), 0.0);
  }

  // Stereo passthrough keeps both channels; the detector analyses channel 0.
  {
    constexpr int kFrames = 4096;
    std::vector<double> left = Sine(kFrames, 440.0, 0.4);
    std::vector<double> right = Sine(kFrames, 220.0, 0.2);
    std::vector<double> outLeft(kFrames, 0.0);
    std::vector<double> outRight(kFrames, 0.0);
    galah::PitchDetectorProcessor detector(galah::ChannelLayout::Stereo);
    galah::ParameterStore store;
    FillStore(detector, {}, store);
    detector.SetParameterValues(store.Data(0));
    detector.SetOutputParameterValues(store.Data(0));
    detector.Prepare({48000.0, 512});

    for (int offset = 0; offset < kFrames; offset += 512)
    {
      const int chunk = std::min(512, kFrames - offset);
      double* inChannels[2] = {left.data() + offset, right.data() + offset};
      double* outChannels[2] = {outLeft.data() + offset, outRight.data() + offset};
      galah::AudioBlock inBlock{inChannels, 2, chunk};
      galah::AudioBlock outBlock{outChannels, 2, chunk};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      detector.Process(galah::ProcessContext{chunk}, inputs, outputs);
    }

    CHECK(MaxDifference(left, outLeft) == 0.0);
    CHECK(MaxDifference(right, outRight) == 0.0);
    CHECK_NEAR(store.Get(2), 440.0, 1.0);
  }
}

void RunPitchShiftChecks()
{
  const int timeDomainLatency[3] = {256, 512, 1024};
  const int phaseVocoderLatency[3] = {1024, 2048, 4096};

  // Metadata: semitones and mix are live; method and quality require Prepare.
  {
    galah::PitchShiftProcessor shifter;
    CHECK_EQ(shifter.TypeId(), "pitch_shift");
    CHECK_EQ(shifter.NumInputPorts(), 1);
    CHECK_EQ(shifter.NumOutputPorts(), 1);
    CHECK(shifter.IsLayoutFlexible());
    const std::vector<galah::ParameterDesc> descs = shifter.GetParameterDescs();
    CHECK_EQ(descs.size(), 4u);
    CHECK_EQ(descs[0].id, "semitones");
    CHECK_EQ(descs[1].id, "mix");
    CHECK_EQ(descs[2].id, "method");
    CHECK_EQ(descs[3].id, "quality");
    CHECK(!galah::HasFlag(descs[0].flags, galah::ParameterFlags::RequiresPrepare));
    CHECK(!galah::HasFlag(descs[1].flags, galah::ParameterFlags::RequiresPrepare));
    CHECK(galah::HasFlag(descs[2].flags, galah::ParameterFlags::RequiresPrepare));
    CHECK(galah::HasFlag(descs[3].flags, galah::ParameterFlags::RequiresPrepare));
    CHECK_EQ(descs[0].minValue, -24.0);
    CHECK_EQ(descs[0].maxValue, 24.0);
    CHECK_EQ(descs[1].minValue, 0.0);
    CHECK_EQ(descs[1].maxValue, 1.0);
    CHECK_EQ(descs[2].valueLabels.size(), 2u);
    CHECK_EQ(descs[2].valueLabels[0], "Time Domain");
    CHECK_EQ(descs[2].valueLabels[1], "Phase Vocoder");
    CHECK_EQ(descs[3].valueLabels.size(), 3u);
    CHECK_EQ(descs[3].valueLabels[0], "Fast");
    CHECK_EQ(descs[3].valueLabels[1], "Balanced");
    CHECK_EQ(descs[3].valueLabels[2], "High");
    CHECK_EQ(descs[3].defaultValue, 1.0);

    for (const galah::ParameterDesc& desc : descs)
      CHECK(!desc.description.empty());
  }

  // Every method/quality pair reports its documented latency, and the dry
  // path is delayed by exactly that many samples when mix = 0.
  for (int method = 0; method <= 1; ++method)
  {
    for (int quality = 0; quality <= 2; ++quality)
    {
      const int latency =
        method == 0 ? timeDomainLatency[quality] : phaseVocoderLatency[quality];
      const int frames = latency + 64;
      galah::PitchShiftProcessor shifter;
      galah::ParameterStore store;
      FillStore(shifter,
                {{0, 0.0}, {1, 0.0}, {2, static_cast<double>(method)},
                 {3, static_cast<double>(quality)}},
                store);
      shifter.SetParameterValues(store.Data(0));
      shifter.Prepare({48000.0, 512});
      CHECK_EQ(shifter.LatencySamples(), latency);

      std::vector<double> impulse(static_cast<std::size_t>(frames), 0.0);
      impulse[0] = 1.0;
      std::vector<double> output;
      ProcessPrepared(shifter, impulse, output);
      CHECK_NEAR(output[static_cast<std::size_t>(latency)], 1.0, 1e-12);
      double total = 0.0;

      for (double value : output)
        total += std::abs(value);

      CHECK_NEAR(total, 1.0, 1e-12);
    }
  }

  // Pitch accuracy: every method/quality combination shifts 220 Hz up an
  // octave to 440 Hz, with a healthy output level.
  for (int method = 0; method <= 1; ++method)
  {
    for (int quality = 0; quality <= 2; ++quality)
    {
      const int latency =
        method == 0 ? timeDomainLatency[quality] : phaseVocoderLatency[quality];
      const int frames = latency + 6144;
      galah::PitchShiftProcessor shifter;
      galah::ParameterStore store;
      FillStore(shifter,
                {{0, 12.0}, {1, 1.0}, {2, static_cast<double>(method)},
                 {3, static_cast<double>(quality)}},
                store);
      shifter.SetParameterValues(store.Data(0));
      shifter.Prepare({48000.0, 512});
      const std::vector<double> input = Sine(frames, 220.0, 0.5);
      std::vector<double> output;
      ProcessPrepared(shifter, input, output);
      const int begin = latency + 1024;
      const double frequency = EstimateFrequency(output, begin, frames);
      CHECK_NEAR(frequency, 440.0, method == 0 ? 1.0 : 4.0);
      CHECK(PeakAbs(output, begin, frames) > 0.2);
      CHECK(PeakAbs(output, begin, frames) < 0.8);
    }
  }

  // Downward shifts also work for both methods.
  for (int method = 0; method <= 1; ++method)
  {
    const int latency = method == 0 ? timeDomainLatency[1] : phaseVocoderLatency[1];
    const int frames = latency + 6144;
    galah::PitchShiftProcessor shifter;
    galah::ParameterStore store;
    FillStore(shifter, {{0, -12.0}, {1, 1.0}, {2, static_cast<double>(method)}, {3, 1.0}},
              store);
    shifter.SetParameterValues(store.Data(0));
    shifter.Prepare({48000.0, 512});
    const std::vector<double> input = Sine(frames, 220.0, 0.5);
    std::vector<double> output;
    ProcessPrepared(shifter, input, output);
    const int begin = latency + 1024;
    const double frequency = EstimateFrequency(output, begin, frames);
    CHECK_NEAR(frequency, 110.0, method == 0 ? 1.0 : 4.0);
  }

  // Time Domain at unity pitch is an exact delayed copy of the input; Phase
  // Vocoder reconstructs the input to within its STFT precision at the same
  // latency.
  {
    const int frames = 4096;
    const std::vector<double> input = Sine(frames, 440.0, 0.5);

    galah::PitchShiftProcessor timeDomain;
    galah::ParameterStore timeStore;
    FillStore(timeDomain, {{0, 0.0}, {1, 1.0}, {2, 0.0}, {3, 1.0}}, timeStore);
    timeDomain.SetParameterValues(timeStore.Data(0));
    timeDomain.Prepare({48000.0, 512});
    std::vector<double> timeOut;
    ProcessPrepared(timeDomain, input, timeOut);
    const int timeLatency = timeDomain.LatencySamples();
    double timeError = 0.0;

    for (int index = timeLatency; index < frames; ++index)
      timeError = std::max(
        timeError,
        std::abs(timeOut[static_cast<std::size_t>(index)] -
                 input[static_cast<std::size_t>(index - timeLatency)]));

    CHECK_NEAR(timeError, 0.0, 1e-12);

    galah::PitchShiftProcessor vocoder;
    galah::ParameterStore vocoderStore;
    FillStore(vocoder, {{0, 0.0}, {1, 1.0}, {2, 1.0}, {3, 1.0}}, vocoderStore);
    vocoder.SetParameterValues(vocoderStore.Data(0));
    vocoder.Prepare({48000.0, 512});
    std::vector<double> vocoderOut;
    ProcessPrepared(vocoder, input, vocoderOut);
    const int vocoderLatency = vocoder.LatencySamples();
    const int begin = vocoderLatency + 1024;
    double vocoderError = 0.0;
    double inputPower = 0.0;
    double outputPower = 0.0;

    for (int index = begin; index < frames; ++index)
    {
      const double expected = input[static_cast<std::size_t>(index - vocoderLatency)];
      const double actual = vocoderOut[static_cast<std::size_t>(index)];
      vocoderError = std::max(vocoderError, std::abs(actual - expected));
      inputPower += expected * expected;
      outputPower += actual * actual;
    }

    CHECK(vocoderError < 0.05);
    CHECK_NEAR(std::sqrt(outputPower / inputPower), 1.0, 0.05);
  }

  // Semitones stay live without rebuilding: changing from 0 to 12 semitones
  // changes the output pitch for both methods.
  for (int method = 0; method <= 1; ++method)
  {
    galah::PitchShiftProcessor shifter;
    galah::ParameterStore store;
    FillStore(shifter, {{0, 0.0}, {1, 1.0}, {2, static_cast<double>(method)}, {3, 0.0}},
              store);
    shifter.SetParameterValues(store.Data(0));
    shifter.Prepare({48000.0, 512});
    const int latency = shifter.LatencySamples();
    std::vector<double> output1;
    ProcessPrepared(shifter, Sine(latency + 2048, 220.0, 0.5), output1, 512);
    store.Set(0, 12.0);
    const int frames = latency + 8192;
    std::vector<double> output2;
    ProcessPrepared(shifter, Sine(frames, 220.0, 0.5), output2, 512);
    const int begin = latency + 4096;
    const double frequency = EstimateFrequency(output2, begin, frames);
    CHECK_NEAR(frequency, 440.0, method == 0 ? 1.0 : 4.0);
  }

  // Reset clears both the delay lines and the shifter state.
  for (int method = 0; method <= 1; ++method)
  {
    galah::PitchShiftProcessor shifter;
    galah::ParameterStore store;
    FillStore(shifter, {{0, 0.0}, {1, 0.0}, {2, static_cast<double>(method)}, {3, 0.0}},
              store);
    shifter.SetParameterValues(store.Data(0));
    shifter.Prepare({48000.0, 512});
    const int latency = shifter.LatencySamples();
    std::vector<double> output;
    ProcessPrepared(shifter, std::vector<double>(latency + 32, 1.0), output);
    shifter.Reset();
    ProcessPrepared(shifter, std::vector<double>(64, 0.0), output);

    for (double value : output)
      CHECK_NEAR(value, 0.0, 1e-12);

    std::vector<double> impulse(static_cast<std::size_t>(latency + 32), 0.0);
    impulse[0] = 1.0;
    ProcessPrepared(shifter, impulse, output);
    CHECK_NEAR(output[static_cast<std::size_t>(latency)], 1.0, 1e-12);
  }
}
