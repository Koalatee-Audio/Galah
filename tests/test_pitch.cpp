#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/PitchDetector.h"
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
