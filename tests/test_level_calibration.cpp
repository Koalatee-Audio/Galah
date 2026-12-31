#include "galah/LevelCalibration.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "test_harness.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

std::vector<galah::Sample> MakeConstant(int frames, double value)
{
  return std::vector<galah::Sample>(static_cast<std::size_t>(frames), value);
}

std::vector<galah::Sample> MakeSine(double sampleRate, double frequency, double amplitude,
                                    double seconds, double phase = 0.0)
{
  const int frames = static_cast<int>(std::llround(sampleRate * seconds));
  std::vector<galah::Sample> samples(static_cast<std::size_t>(frames), 0.0);
  for (int i = 0; i < frames; ++i)
  {
    const double t = static_cast<double>(i) / sampleRate;
    samples[static_cast<std::size_t>(i)] =
      amplitude * std::sin(2.0 * kPi * frequency * t + phase);
  }
  return samples;
}

void PushMonoChunk(galah::CalibrationMeter& meter, std::vector<galah::Sample>& samples,
                   int begin, int count)
{
  galah::Sample* input[] = {samples.data() + begin};
  galah::AudioBlock block{input, 1, count};
  meter.PushBlock(block);
}

double MeanSquare(const std::vector<galah::Sample>& samples)
{
  double sum = 0.0;
  for (const double sample : samples)
    sum += sample * sample;
  return samples.empty() ? 0.0 : sum / static_cast<double>(samples.size());
}

void TestProbe()
{
  const auto mono = galah::GenerateCalibrationProbe(48000.0, -12.0, galah::ChannelLayout::Mono);
  CHECK_EQ(mono.ChannelCount(), 1);
  CHECK_EQ(mono.Frames(), 144000);
  CHECK_NEAR(std::sqrt(MeanSquare(mono.channels[0])), std::pow(10.0, -12.0 / 20.0), 1e-9);

  const auto again = galah::GenerateCalibrationProbe(48000.0, -12.0, galah::ChannelLayout::Mono);
  CHECK_EQ(again.channels[0].size(), mono.channels[0].size());
  bool identical = true;
  for (std::size_t i = 0; i < mono.channels[0].size() && identical; ++i)
    identical = again.channels[0][i] == mono.channels[0][i];
  CHECK(identical);

  const auto stereo = galah::GenerateCalibrationProbe(48000.0, -12.0, galah::ChannelLayout::Stereo);
  CHECK_EQ(stereo.ChannelCount(), 2);
  CHECK_EQ(stereo.Frames(), 144000);

  bool leftShared = true;
  for (std::size_t i = 0; i < mono.channels[0].size() && leftShared; ++i)
    leftShared = stereo.channels[0][i] == mono.channels[0][i];
  CHECK(leftShared);

  bool rightDiffers = false;
  double cross = 0.0;
  for (std::size_t i = 0; i < mono.channels[0].size(); ++i)
  {
    if (stereo.channels[1][i] != stereo.channels[0][i])
      rightDiffers = true;
    cross += stereo.channels[0][i] * stereo.channels[1][i];
  }
  CHECK(rightDiffers);
  CHECK(std::abs(cross / static_cast<double>(stereo.Frames())) < 0.01 * MeanSquare(stereo.channels[0]));

  CHECK_NEAR(std::sqrt(MeanSquare(stereo.channels[0])), std::pow(10.0, -12.0 / 20.0), 1e-9);
  CHECK_NEAR(std::sqrt(MeanSquare(stereo.channels[1])), std::pow(10.0, -12.0 / 20.0), 1e-9);

  const auto quiet = galah::GenerateCalibrationProbe(44100.0, -24.0, galah::ChannelLayout::Mono);
  CHECK_EQ(quiet.Frames(), 132300);
  CHECK_NEAR(std::sqrt(MeanSquare(quiet.channels[0])), std::pow(10.0, -24.0 / 20.0), 1e-10);

  const auto invalid = galah::GenerateCalibrationProbe(0.0, -12.0, galah::ChannelLayout::Stereo);
  CHECK_EQ(invalid.ChannelCount(), 2);
  CHECK_EQ(invalid.Frames(), 0);
}

void TestTail()
{
  CHECK_NEAR(galah::CalibrationTailSeconds(), 0.25, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(-2.0), 0.25, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(0.1), 0.25, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(0.5), 0.5, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(8.0), 8.0, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(30.0), 8.0, 1e-12);
  CHECK_NEAR(galah::CalibrationTailSeconds(1e300), 8.0, 1e-12);

  CHECK_EQ(galah::CalibrationTailFrames(48000.0), 12000);
  CHECK_EQ(galah::CalibrationTailFrames(48000.0, 0.5), 24000);
  CHECK_EQ(galah::CalibrationTailFrames(44100.0, 0.25), 11025);
  CHECK_EQ(galah::CalibrationTailFrames(0.0, 0.5), 0);

  // Level ignores the mandatory minimum silent tail padding; a known tail is
  // included only up to its real length (capped at the rendered tail).
  CHECK_EQ(galah::CalibrationLevelFrames(144000, 48000.0, 0.0), 144000);
  CHECK_EQ(galah::CalibrationLevelFrames(144000, 48000.0, -1.0), 144000);
  CHECK_EQ(galah::CalibrationLevelFrames(144000, 48000.0, 0.1), 148800);
  CHECK_EQ(galah::CalibrationLevelFrames(144000, 48000.0, 0.5), 168000);
  CHECK_EQ(galah::CalibrationLevelFrames(144000, 48000.0, 30.0), 528000);
}

void TestLevelWindow()
{
  const auto probe =
    galah::GenerateCalibrationProbe(48000.0, -12.0, galah::ChannelLayout::Mono);
  std::vector<galah::Sample> rendered = probe.channels[0];
  rendered.insert(rendered.end(), 12000, 0.0);
  galah::Sample* channels[] = {rendered.data()};

  galah::CalibrationMeter whole(48000.0, galah::ChannelLayout::Mono);
  whole.PushBlock(channels, 1, static_cast<int>(rendered.size()));
  const auto wholeResult = whole.Finish();
  CHECK_NEAR(wholeResult.levelDb, -12.3476, 0.001);

  galah::CalibrationMeter dry(48000.0, galah::ChannelLayout::Mono, 0, probe.Frames());
  dry.PushBlock(channels, 1, static_cast<int>(rendered.size()));
  const auto dryResult = dry.Finish();
  CHECK_NEAR(dryResult.levelDb, -12.0, 1e-9);
  CHECK_NEAR(dryResult.loudnessDb, wholeResult.loudnessDb, 1e-12);
  CHECK_NEAR(dryResult.peakDb, wholeResult.peakDb, 1e-12);
}

void TestLevelAndStereo()
{
  const auto fullSine = MakeSine(48000.0, 1000.0, 1.0, 1.0);
  const auto measured = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {fullSine});
  CHECK_NEAR(measured.levelDb, -3.0103, 0.001);

  const auto constant = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeConstant(48000, 1.0)});
  CHECK_NEAR(constant.levelDb, 0.0, 0.0001);

  const auto half = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeConstant(48000, -0.5)});
  CHECK_NEAR(half.levelDb, -6.0206, 0.001);

  // Stereo averages channel power, so the same signal on both channels reads
  // the same level as mono; one-sided stereo is 3 dB lower.
  const auto stereoBoth = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Stereo, {fullSine, fullSine});
  CHECK_NEAR(stereoBoth.levelDb, measured.levelDb, 0.001);

  auto rightZero = std::vector<galah::Sample>(fullSine.size(), 0.0);
  const auto stereoLeft = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Stereo, {fullSine, rightZero});
  CHECK_NEAR(stereoLeft.levelDb, measured.levelDb - 3.0103, 0.001);

  const auto silence = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeConstant(48000, 0.0)});
  CHECK_EQ(silence.levelDb, galah::kCalibrationSilenceDb);
  CHECK_EQ(silence.loudnessDb, galah::kCalibrationSilenceDb);
  CHECK_EQ(silence.peakDb, galah::kCalibrationSilenceDb);
}

void TestLatencyChunkingAndOverloads()
{
  const auto sine = MakeSine(48000.0, 997.0, 0.5, 1.0);
  const auto reference = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {sine});

  std::vector<galah::Sample> delayed(4800, 0.0);
  delayed.insert(delayed.end(), sine.begin(), sine.end());
  const auto compensated = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {delayed}, 4800);
  CHECK_NEAR(compensated.levelDb, reference.levelDb, 1e-12);
  CHECK_NEAR(compensated.loudnessDb, reference.loudnessDb, 1e-12);
  CHECK_NEAR(compensated.peakDb, reference.peakDb, 1e-12);

  const auto uncompensated = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {delayed});
  CHECK(uncompensated.levelDb < reference.levelDb - 0.3);

  galah::CalibrationMeter chunked(48000.0, galah::ChannelLayout::Mono);
  std::vector<galah::Sample> working = sine;
  const int chunkSizes[] = {37, 251, 1000, 4096};
  int position = 0;
  int chunkIndex = 0;
  while (position < static_cast<int>(working.size()))
  {
    const int count =
      std::min(chunkSizes[chunkIndex % 4], static_cast<int>(working.size()) - position);
    PushMonoChunk(chunked, working, position, count);
    position += count;
    ++chunkIndex;
  }
  const auto chunkedResult = chunked.Finish();
  CHECK_NEAR(chunkedResult.levelDb, reference.levelDb, 1e-12);
  CHECK_NEAR(chunkedResult.loudnessDb, reference.loudnessDb, 1e-12);
  CHECK_NEAR(chunkedResult.peakDb, reference.peakDb, 1e-12);

  // Finish() is idempotent and the pointer overload matches the AudioBlock overload.
  const auto finishAgain = chunked.Finish();
  CHECK_EQ(finishAgain.levelDb, chunkedResult.levelDb);
  CHECK_EQ(finishAgain.loudnessDb, chunkedResult.loudnessDb);
  CHECK_EQ(finishAgain.peakDb, chunkedResult.peakDb);

  const galah::Sample* channels[] = {working.data()};
  galah::CalibrationMeter pointerMeter(48000.0, galah::ChannelLayout::Mono);
  pointerMeter.PushBlock(channels, 1, static_cast<int>(working.size()));
  const auto pointerResult = pointerMeter.Finish();
  CHECK_NEAR(pointerResult.levelDb, reference.levelDb, 1e-12);
  CHECK_NEAR(pointerResult.loudnessDb, reference.loudnessDb, 1e-12);
  CHECK_NEAR(pointerResult.peakDb, reference.peakDb, 1e-12);
}

void TestLoudness()
{
  const auto sine = MakeSine(48000.0, 997.0, 1.0, 5.0);
  const auto reference = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {sine});
  CHECK_NEAR(reference.loudnessDb, -3.0103, 0.05);

  const auto quiet = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeSine(48000.0, 997.0, 0.1, 5.0)});
  CHECK_NEAR(quiet.loudnessDb, -23.0103, 0.05);

  const auto stereo = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Stereo, {sine, sine});
  CHECK_NEAR(stereo.loudnessDb, reference.loudnessDb, 0.05);

  // K-weighting boosts 10 kHz relative to 997 Hz.
  const auto high = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeSine(48000.0, 10000.0, 1.0, 5.0)});
  CHECK_NEAR(high.loudnessDb, 0.34, 0.2);

  // Gating drops the silent tail rather than averaging it into the result.
  // The 400 ms overlapping blocks bleed at most one block past the edge, so
  // with a 5 s tone the gated result stays within a few tenths of a dB while
  // the ungated mean (levelDb) falls by the full 8/5 power ratio.
  std::vector<galah::Sample> withTail = MakeSine(48000.0, 997.0, 0.5, 5.0);
  withTail.insert(withTail.end(), 144000, 0.0);
  const auto gated = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {withTail});
  CHECK_NEAR(gated.loudnessDb, -9.0303, 0.3);
  CHECK(gated.loudnessDb > gated.levelDb + 1.5);

  // Below the absolute gate: reported as silence.
  const auto tooQuiet = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeSine(48000.0, 997.0, 1e-4, 2.0)});
  CHECK_EQ(tooQuiet.loudnessDb, galah::kCalibrationSilenceDb);

  // Shorter than one 400 ms gating block falls back to ungated K-weighted power.
  const auto shortSignal = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeSine(48000.0, 997.0, 1.0, 0.2)});
  CHECK(shortSignal.loudnessDb > -4.0);
  CHECK(shortSignal.loudnessDb < -2.0);
}

void TestPeak()
{
  // An fs/4 sine at 45 degrees has samples at +/-0.7071 but a true peak of 1.
  const auto interSample = MakeSine(48000.0, 12000.0, 1.0, 0.25, kPi / 4.0);
  double samplePeak = 0.0;
  for (const double sample : interSample)
    samplePeak = std::max(samplePeak, std::abs(sample));
  CHECK_NEAR(samplePeak, 0.70710678, 1e-4);

  const auto measured = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {interSample});
  CHECK(measured.peakDb > -0.6);
  CHECK(measured.peakDb < 0.6);

  // A short mid-cycle ending still flushes the oversampling filter.
  auto shortBurst = MakeSine(48000.0, 12000.0, 1.0, 8.0 / 12000.0, kPi / 4.0);
  const auto burst = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {shortBurst});
  CHECK(burst.peakDb > -0.6);

  const auto sampleSine = MakeSine(48000.0, 1000.0, 1.0, 1.0);
  const auto sampleMeasured = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {sampleSine});
  CHECK_NEAR(sampleMeasured.peakDb, 0.0, 0.05);

  const auto left = MakeSine(48000.0, 1000.0, 0.25, 1.0);
  const auto right = MakeSine(48000.0, 1000.0, 0.5, 1.0);
  const auto stereo = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Stereo, {left, right});
  CHECK_NEAR(stereo.peakDb, -6.0206, 0.05);

  const auto tiny = galah::MeasureCalibrationOutput(
    48000.0, galah::ChannelLayout::Mono, {MakeConstant(48000, 1e-7)});
  CHECK_EQ(tiny.peakDb, galah::kCalibrationSilenceDb);
}

void TestGainRules()
{
  CHECK_NEAR(galah::kCalibrationDefaultCeilingDb, 0.0, 1e-12);
  galah::CalibrationSettings settings;
  galah::CalibrationMeasurement measured;
  measured.levelDb = -24.0;
  measured.loudnessDb = -18.0;
  measured.peakDb = -30.0;

  const auto level = galah::ComputeCalibrationGain(measured, settings);
  CHECK_NEAR(level.gainDb, 12.0, 1e-12);
  CHECK_NEAR(level.measuredDb, -24.0, 1e-12);
  CHECK_NEAR(level.peakDb, -30.0, 1e-12);
  CHECK(!level.clamped);

  settings.metric = galah::CalibrationMetric::Loudness;
  const auto loudness = galah::ComputeCalibrationGain(measured, settings);
  CHECK_NEAR(loudness.gainDb, 6.0, 1e-12);
  CHECK_NEAR(loudness.measuredDb, -18.0, 1e-12);
  CHECK(!loudness.clamped);
  settings.metric = galah::CalibrationMetric::Level;

  // max_gain_db cap.
  galah::CalibrationMeasurement quiet;
  quiet.levelDb = -40.0;
  quiet.peakDb = -40.0;
  const auto capped = galah::ComputeCalibrationGain(quiet, settings);
  CHECK_NEAR(capped.gainDb, 24.0, 1e-12);
  CHECK(capped.clamped);

  // Ceiling lowers the gain when the peak after gain exceeds it. The default
  // ceiling is 0 dB (full scale).
  galah::CalibrationMeasurement hotPeak;
  hotPeak.levelDb = -24.0;
  hotPeak.peakDb = -10.0;
  const auto ceiling = galah::ComputeCalibrationGain(hotPeak, settings);
  CHECK_NEAR(ceiling.gainDb, 10.0, 1e-12); // ceiling 0 minus peak -10
  CHECK(ceiling.clamped);

  // Ceiling can require reducing an otherwise zero gain.
  galah::CalibrationMeasurement clipped;
  clipped.levelDb = -12.0;
  clipped.peakDb = 1.0;
  const auto reduced = galah::ComputeCalibrationGain(clipped, settings);
  CHECK_NEAR(reduced.gainDb, -1.0, 1e-12);
  CHECK(reduced.clamped);

  // The most restrictive of max_gain_db and ceiling applies.
  galah::CalibrationMeasurement both;
  both.levelDb = -40.0;
  both.peakDb = -10.0;
  const auto combined = galah::ComputeCalibrationGain(both, settings);
  CHECK_NEAR(combined.gainDb, 10.0, 1e-12);
  CHECK(combined.clamped);

  // Parameter-domain floor.
  galah::CalibrationMeasurement loud;
  loud.levelDb = 0.0;
  loud.peakDb = -120.0;
  galah::CalibrationSettings floorSettings;
  floorSettings.outputTargetDb = -80.0;
  floorSettings.ceilingDb = 0.0;
  const auto floored = galah::ComputeCalibrationGain(loud, floorSettings);
  CHECK_NEAR(floored.gainDb, galah::kCalibrationMinGainDb, 1e-12);
  CHECK(floored.clamped);

  // Exactly at the floor is not considered clamped.
  galah::CalibrationSettings exactFloor = floorSettings;
  exactFloor.outputTargetDb = -60.0;
  const auto exact = galah::ComputeCalibrationGain(loud, exactFloor);
  CHECK_NEAR(exact.gainDb, galah::kCalibrationMinGainDb, 1e-12);
  CHECK(!exact.clamped);

  // Silence sits at the floor and takes the maximum positive gain.
  galah::CalibrationMeasurement silence;
  const auto fromSilence = galah::ComputeCalibrationGain(silence, settings);
  CHECK_NEAR(fromSilence.measuredDb, galah::kCalibrationSilenceDb, 1e-12);
  CHECK_NEAR(fromSilence.gainDb, galah::kCalibrationDefaultMaxGainDb, 1e-12);
  CHECK(fromSilence.clamped);
}
} // namespace

void RunLevelCalibrationChecks()
{
  TestProbe();
  TestTail();
  TestLevelWindow();
  TestLevelAndStereo();
  TestLatencyChunkingAndOverloads();
  TestLoudness();
  TestPeak();
  TestGainRules();
}
