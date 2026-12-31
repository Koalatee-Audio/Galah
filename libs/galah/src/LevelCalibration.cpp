#include "galah/LevelCalibration.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace galah
{
namespace
{
constexpr int kMaxCalibrationChannels = 2;
constexpr int kOversample = 4;
constexpr int kTapsPerPhase = 16;
constexpr int kPeakTaps = kOversample * kTapsPerPhase;
constexpr double kLoudnessOffset = -0.691;
constexpr double kLoudnessAbsoluteGate = -70.0;
constexpr double kLoudnessRelativeGateLu = 10.0;
constexpr double kKWeightShelfHz = 1681.974450955533;
constexpr double kKWeightShelfGainDb = 3.999843853973347;
constexpr double kKWeightShelfQ = 0.7071752369554196;
constexpr double kKWeightShelfBeta = 0.4996667741545416;
constexpr double kKWeightHighPassHz = 38.13547087602444;
constexpr double kKWeightHighPassQ = 0.5003270373238773;

// Fixed seeds: channel 0 is shared between mono and stereo layouts so the
// calibration probe's left channel stays identical when a slice widens.
constexpr std::uint64_t kProbeSeedLeft = 0x9E3779B97F4A7C15ull;
constexpr std::uint64_t kProbeSeedRight = 0xD1B54A32D192ED03ull;

double DbToAmp(double db)
{
  return std::pow(10.0, db / 20.0);
}

double PowerToDb(double power)
{
  if (!(power > 0.0) || !std::isfinite(power))
    return kCalibrationSilenceDb;

  const double db = 10.0 * std::log10(power);
  return std::max(kCalibrationSilenceDb, db);
}

double LoudnessDb(double power)
{
  if (!(power > 0.0) || !std::isfinite(power))
    return kCalibrationSilenceDb;

  return std::max(kCalibrationSilenceDb, kLoudnessOffset + 10.0 * std::log10(power));
}

class SplitMix64
{
public:
  explicit SplitMix64(std::uint64_t seed) : mState(seed) {}

  std::uint64_t Next()
  {
    mState += 0x9E3779B97F4A7C15ull;
    std::uint64_t z = mState;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
  }

  /** Uniform value in [-1, 1). */
  double NextBipolar()
  {
    constexpr double kScale = 1.0 / 9007199254740992.0; // 2^53
    const double unit = static_cast<double>(Next() >> 11) * kScale;
    return unit * 2.0 - 1.0;
  }

private:
  std::uint64_t mState;
};

std::vector<Sample> GeneratePinkChannel(int frames, std::uint64_t seed)
{
  SplitMix64 rng(seed);
  double b0 = 0.0;
  double b1 = 0.0;
  double b2 = 0.0;
  double b3 = 0.0;
  double b4 = 0.0;
  double b5 = 0.0;
  double b6 = 0.0;

  std::vector<Sample> samples(static_cast<std::size_t>(frames), 0.0);

  for (int i = 0; i < frames; ++i)
  {
    const double white = rng.NextBipolar();
    b0 = 0.99886 * b0 + white * 0.0555179;
    b1 = 0.99332 * b1 + white * 0.0750759;
    b2 = 0.96900 * b2 + white * 0.1538520;
    b3 = 0.86650 * b3 + white * 0.3104856;
    b4 = 0.55000 * b4 + white * 0.5329522;
    b5 = -0.7616 * b5 - white * 0.0168980;
    b6 = white * 0.115926;
    const double pink = b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362;
    samples[static_cast<std::size_t>(i)] = pink;
  }

  return samples;
}

void NormalizeProbeChannel(std::vector<Sample>& samples, double targetAmp)
{
  if (samples.empty())
    return;

  double sumSquares = 0.0;
  for (const Sample sample : samples)
    sumSquares += sample * sample;

  const double rms = std::sqrt(sumSquares / static_cast<double>(samples.size()));
  if (!(rms > 0.0) || !std::isfinite(rms))
    return;

  const double scale = targetAmp / rms;
  for (Sample& sample : samples)
    sample *= scale;
}

struct Biquad
{
  double b0 = 1.0;
  double b1 = 0.0;
  double b2 = 0.0;
  double a1 = 0.0;
  double a2 = 0.0;
  double z1 = 0.0;
  double z2 = 0.0;

  double Process(double x)
  {
    const double y = b0 * x + z1;
    z1 = b1 * x - a1 * y + z2;
    z2 = b2 * x - a2 * y;
    return y;
  }
};

struct KWeightFilter
{
  Biquad shelf;
  Biquad highPass;

  explicit KWeightFilter(double sampleRate)
  {
    const double fs = sampleRate > 0.0 && std::isfinite(sampleRate) ? sampleRate : 48000.0;

    // BS.1770-style pre-filter (high shelf) and RLB high-pass, derived from
    // their analog prototypes at the current sample rate.
    {
      const double f0 = std::min(kKWeightShelfHz, 0.45 * fs);
      const double k = std::tan(3.14159265358979323846 * f0 / fs);
      const double vh = DbToAmp(kKWeightShelfGainDb);
      const double vb = std::pow(vh, kKWeightShelfBeta);
      const double a0 = 1.0 + k / kKWeightShelfQ + k * k;
      shelf.b0 = (vh + vb * k / kKWeightShelfQ + k * k) / a0;
      shelf.b1 = 2.0 * (k * k - vh) / a0;
      shelf.b2 = (vh - vb * k / kKWeightShelfQ + k * k) / a0;
      shelf.a1 = 2.0 * (k * k - 1.0) / a0;
      shelf.a2 = (1.0 - k / kKWeightShelfQ + k * k) / a0;
    }

    {
      const double f0 = std::min(kKWeightHighPassHz, 0.45 * fs);
      const double k = std::tan(3.14159265358979323846 * f0 / fs);
      const double a0 = 1.0 + k / kKWeightHighPassQ + k * k;
      highPass.b0 = 1.0;
      highPass.b1 = -2.0;
      highPass.b2 = 1.0;
      highPass.a1 = 2.0 * (k * k - 1.0) / a0;
      highPass.a2 = (1.0 - k / kKWeightHighPassQ + k * k) / a0;
    }
  }

  double Process(double x)
  {
    return highPass.Process(shelf.Process(x));
  }
};

/** Per-phase coefficients of a 4x Blackman-windowed sinc interpolator. */
using PeakPhaseCoefficients = std::array<std::array<double, kTapsPerPhase>, kOversample>;

const PeakPhaseCoefficients& GetPeakPhaseCoefficients()
{
  static const PeakPhaseCoefficients coefficients = []()
  {
    PeakPhaseCoefficients phases{};
    constexpr double kPi = 3.14159265358979323846;
    constexpr double kCenter = static_cast<double>(kPeakTaps - 1) * 0.5;

    std::array<double, kPeakTaps> taps{};

    for (int k = 0; k < kPeakTaps; ++k)
    {
      const double x = (static_cast<double>(k) - kCenter) / static_cast<double>(kOversample);
      const double sinc =
        std::abs(x) < 1e-12 ? 1.0 : std::sin(kPi * x) / (kPi * x);
      const double phase =
        static_cast<double>(k) / static_cast<double>(kPeakTaps - 1);
      const double window =
        0.42 - 0.5 * std::cos(2.0 * kPi * phase) + 0.08 * std::cos(4.0 * kPi * phase);
      taps[static_cast<std::size_t>(k)] = sinc * window;
    }

    for (int p = 0; p < kOversample; ++p)
    {
      double sum = 0.0;
      for (int d = 0; d < kTapsPerPhase; ++d)
      {
        const double value = taps[static_cast<std::size_t>(d * kOversample + p)];
        phases[static_cast<std::size_t>(p)][static_cast<std::size_t>(d)] = value;
        sum += value;
      }

      if (std::abs(sum) < 1e-12)
        continue;

      for (int d = 0; d < kTapsPerPhase; ++d)
        phases[static_cast<std::size_t>(p)][static_cast<std::size_t>(d)] /= sum;
    }

    return phases;
  }();

  return coefficients;
}

struct PeakTracker
{
  std::array<double, kTapsPerPhase> history{};
  double maxAbs = 0.0;

  void Push(double x)
  {
    for (int i = kTapsPerPhase - 1; i > 0; --i)
      history[static_cast<std::size_t>(i)] = history[static_cast<std::size_t>(i - 1)];
    history[0] = x;

    if (std::abs(x) > maxAbs)
      maxAbs = std::abs(x);

    const PeakPhaseCoefficients& phases = GetPeakPhaseCoefficients();
    for (int p = 0; p < kOversample; ++p)
    {
      const auto& coefficients = phases[static_cast<std::size_t>(p)];
      double y = 0.0;
      for (int d = 0; d < kTapsPerPhase; ++d)
        y += coefficients[static_cast<std::size_t>(d)] * history[static_cast<std::size_t>(d)];

      if (std::abs(y) > maxAbs)
        maxAbs = std::abs(y);
    }
  }
};
} // namespace

CalibrationProbe GenerateCalibrationProbe(double sampleRate, double inputTargetDb, ChannelLayout layout)
{
  CalibrationProbe probe;
  probe.sampleRate = sampleRate;
  probe.layout = layout;

  const int numChannels = ChannelCount(layout);
  probe.channels.resize(static_cast<std::size_t>(std::max(0, numChannels)));

  if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
    return probe;

  const double frameCount = sampleRate * kCalibrationProbeSeconds;
  if (!(frameCount >= 1.0) || frameCount > 1.0e9)
    return probe;

  const int frames = static_cast<int>(std::llround(frameCount));
  const double targetAmp = DbToAmp(inputTargetDb);

  if (numChannels >= 1)
  {
    probe.channels[0] = GeneratePinkChannel(frames, kProbeSeedLeft);
    NormalizeProbeChannel(probe.channels[0], targetAmp);
  }

  if (numChannels >= 2)
  {
    probe.channels[1] = GeneratePinkChannel(frames, kProbeSeedRight);
    NormalizeProbeChannel(probe.channels[1], targetAmp);
  }

  return probe;
}

double CalibrationTailSeconds(double knownTailSeconds)
{
  if (!(knownTailSeconds > 0.0))
    return kCalibrationMinTailSeconds;

  if (!(knownTailSeconds < kCalibrationMaxTailSeconds))
    return kCalibrationMaxTailSeconds;

  return std::max(kCalibrationMinTailSeconds, knownTailSeconds);
}

int CalibrationTailFrames(double sampleRate, double knownTailSeconds)
{
  const double seconds = CalibrationTailSeconds(knownTailSeconds);
  if (!(sampleRate > 0.0) || !std::isfinite(sampleRate))
    return 0;

  const double frames = sampleRate * seconds;
  if (!(frames >= 0.0) || frames > 1.0e9)
    return 0;

  return static_cast<int>(std::llround(frames));
}

int CalibrationLevelFrames(int probeFrames, double sampleRate, double knownTailSeconds)
{
  const int probe = std::max(0, probeFrames);

  if (!(knownTailSeconds > 0.0) || !std::isfinite(knownTailSeconds) ||
      !(sampleRate > 0.0) || !std::isfinite(sampleRate))
    return probe;

  const double tailFrames = sampleRate * knownTailSeconds;

  if (!(tailFrames > 0.0) || tailFrames > 1.0e9)
    return probe + CalibrationTailFrames(sampleRate, knownTailSeconds);

  const int knownFrames = static_cast<int>(std::llround(tailFrames));
  const int renderedTail = CalibrationTailFrames(sampleRate, knownTailSeconds);
  return probe + std::clamp(knownFrames, 0, renderedTail);
}

struct CalibrationMeter::Impl
{
  Impl(double rate, ChannelLayout channelLayout, int latency, int levelFrames)
  : sampleRate(rate > 0.0 && std::isfinite(rate) ? rate : 48000.0),
    layout(channelLayout),
    channels(std::clamp(ChannelCount(channelLayout), 1, kMaxCalibrationChannels)),
    latencyRemaining(std::max(0, latency)),
    hopFrames(std::max(1, static_cast<int>(std::llround(sampleRate * 0.1)))),
    levelWindowFrames(levelFrames >= 0 ? levelFrames : -1)
  {
    for (int c = 0; c < channels; ++c)
      kWeight[static_cast<std::size_t>(c)] = std::make_unique<KWeightFilter>(sampleRate);
  }

  double sampleRate = 48000.0;
  ChannelLayout layout = ChannelLayout::Mono;
  int channels = 1;
  int latencyRemaining = 0;
  int hopFrames = 4800;
  int levelWindowFrames = -1;
  int levelFramesCount = 0;
  int hopSamples = 0;
  double hopEnergy = 0.0;
  std::vector<double> hopPowers;
  double totalSquares = 0.0;
  double totalKWeightedSquares = 0.0;
  std::int64_t measuredFrames = 0;
  std::array<PeakTracker, kMaxCalibrationChannels> peak;
  std::array<std::unique_ptr<KWeightFilter>, kMaxCalibrationChannels> kWeight;
  bool finished = false;
  CalibrationMeasurement cached;

  void Push(const Sample* const* channelData, int availableChannels, int frames)
  {
    if (finished)
      return;

    if (channelData == nullptr || frames <= 0)
      return;

    const int usableChannels = std::min(std::max(availableChannels, 0), channels);

    for (int i = 0; i < frames; ++i)
    {
      if (latencyRemaining > 0)
      {
        --latencyRemaining;
        continue;
      }

      double frameSquares = 0.0;
      double kWeightedFrameSquares = 0.0;

      for (int c = 0; c < channels; ++c)
      {
        const double x =
          c < usableChannels ? static_cast<double>(channelData[c][i]) : 0.0;
        frameSquares += x * x;
        peak[static_cast<std::size_t>(c)].Push(x);
        const double filtered = kWeight[static_cast<std::size_t>(c)]->Process(x);
        kWeightedFrameSquares += filtered * filtered;
      }

      if (levelWindowFrames < 0 || measuredFrames < levelWindowFrames)
      {
        totalSquares += frameSquares;
        ++levelFramesCount;
      }

      totalKWeightedSquares += kWeightedFrameSquares;
      ++measuredFrames;

      hopEnergy += kWeightedFrameSquares;
      ++hopSamples;

      if (hopSamples == hopFrames)
      {
        hopPowers.push_back(hopEnergy / (static_cast<double>(hopFrames) * channels));
        hopEnergy = 0.0;
        hopSamples = 0;
      }
    }
  }

  double ComputePeakLinear() const
  {
    double peakLinear = 0.0;

    for (int c = 0; c < channels; ++c)
    {
      PeakTracker flushed = peak[static_cast<std::size_t>(c)];
      for (int i = 0; i < kTapsPerPhase; ++i)
        flushed.Push(0.0);
      peakLinear = std::max(peakLinear, flushed.maxAbs);
    }

    return peakLinear;
  }

  double ComputeLoudnessDb() const
  {
    const int numBlocks = static_cast<int>(hopPowers.size()) - 3;
    if (numBlocks <= 0)
    {
      if (measuredFrames <= 0)
        return kCalibrationSilenceDb;

      return LoudnessDb(totalKWeightedSquares /
                        (static_cast<double>(measuredFrames) * channels));
    }

    std::vector<double> blockPowers(static_cast<std::size_t>(numBlocks), 0.0);
    for (int i = 0; i < numBlocks; ++i)
    {
      const double sum = hopPowers[static_cast<std::size_t>(i)] +
                         hopPowers[static_cast<std::size_t>(i + 1)] +
                         hopPowers[static_cast<std::size_t>(i + 2)] +
                         hopPowers[static_cast<std::size_t>(i + 3)];
      blockPowers[static_cast<std::size_t>(i)] = sum / 4.0;
    }

    double absoluteSum = 0.0;
    int absoluteCount = 0;
    for (const double power : blockPowers)
    {
      if (LoudnessDb(power) >= kLoudnessAbsoluteGate)
      {
        absoluteSum += power;
        ++absoluteCount;
      }
    }

    if (absoluteCount == 0)
      return kCalibrationSilenceDb;

    const double absoluteMean = absoluteSum / static_cast<double>(absoluteCount);
    const double relativeGate = LoudnessDb(absoluteMean) - kLoudnessRelativeGateLu;

    double gatedSum = 0.0;
    int gatedCount = 0;
    for (const double power : blockPowers)
    {
      const double loudness = LoudnessDb(power);
      if (loudness >= kLoudnessAbsoluteGate && loudness >= relativeGate)
      {
        gatedSum += power;
        ++gatedCount;
      }
    }

    if (gatedCount == 0)
      return kCalibrationSilenceDb;

    return LoudnessDb(gatedSum / static_cast<double>(gatedCount));
  }

  CalibrationMeasurement Finish()
  {
    if (finished)
      return cached;

    CalibrationMeasurement measurement;
    measurement.levelDb =
      levelFramesCount > 0
        ? PowerToDb(totalSquares / (static_cast<double>(levelFramesCount) * channels))
        : kCalibrationSilenceDb;
    measurement.loudnessDb = ComputeLoudnessDb();

    const double peakLinear = ComputePeakLinear();
    measurement.peakDb = peakLinear > 0.0 ? PowerToDb(peakLinear * peakLinear)
                                          : kCalibrationSilenceDb;
    measurement.peakDb = std::max(kCalibrationSilenceDb, measurement.peakDb);

    cached = measurement;
    finished = true;
    return cached;
  }
};

CalibrationMeter::CalibrationMeter(double sampleRate, ChannelLayout layout, int latencySamples,
                                   int levelFrames)
: mImpl(std::make_unique<Impl>(sampleRate, layout, latencySamples, levelFrames))
{
}

CalibrationMeter::~CalibrationMeter() = default;
CalibrationMeter::CalibrationMeter(CalibrationMeter&&) noexcept = default;
CalibrationMeter& CalibrationMeter::operator=(CalibrationMeter&&) noexcept = default;

void CalibrationMeter::PushBlock(const AudioBlock& block)
{
  if (!block.IsValid() || mImpl == nullptr)
    return;

  mImpl->Push(block.channels, block.numChannels, block.numFrames);
}

void CalibrationMeter::PushBlock(const Sample* const* channels, int numChannels, int frames)
{
  if (mImpl == nullptr)
    return;

  mImpl->Push(channels, numChannels, frames);
}

CalibrationMeasurement CalibrationMeter::Finish()
{
  if (mImpl == nullptr)
    return CalibrationMeasurement{};

  return mImpl->Finish();
}

CalibrationMeasurement MeasureCalibrationOutput(
  double sampleRate, ChannelLayout layout,
  const std::vector<std::vector<Sample>>& channels, int latencySamples)
{
  CalibrationMeter meter(sampleRate, layout, latencySamples);

  const int layoutChannels = ChannelCount(layout);
  const int availableChannels =
    std::min(layoutChannels, static_cast<int>(channels.size()));

  if (availableChannels <= 0)
    return meter.Finish();

  int frames = static_cast<int>(channels.front().size());
  for (int c = 0; c < availableChannels; ++c)
    frames = std::min(frames, static_cast<int>(channels[static_cast<std::size_t>(c)].size()));

  if (frames <= 0)
    return meter.Finish();

  std::array<const Sample*, kMaxCalibrationChannels> pointers{};
  for (int c = 0; c < availableChannels; ++c)
    pointers[static_cast<std::size_t>(c)] =
      channels[static_cast<std::size_t>(c)].data();

  meter.PushBlock(pointers.data(), availableChannels, frames);
  return meter.Finish();
}

CalibrationResult ComputeCalibrationGain(const CalibrationMeasurement& measured,
                                         const CalibrationSettings& settings)
{
  CalibrationResult result;

  const double metricDb =
    settings.metric == CalibrationMetric::Loudness ? measured.loudnessDb : measured.levelDb;
  result.measuredDb = std::isfinite(metricDb) ? std::max(kCalibrationSilenceDb, metricDb)
                                              : kCalibrationSilenceDb;
  result.peakDb = std::isfinite(measured.peakDb)
                    ? std::max(kCalibrationSilenceDb, measured.peakDb)
                    : kCalibrationSilenceDb;

  const double targetDb = std::isfinite(settings.outputTargetDb)
                            ? settings.outputTargetDb
                            : kCalibrationDefaultOutputTargetDb;
  const double maxGainDb = std::isfinite(settings.maxGainDb)
                             ? std::max(0.0, settings.maxGainDb)
                             : kCalibrationDefaultMaxGainDb;
  const double ceilingDb = std::isfinite(settings.ceilingDb)
                             ? settings.ceilingDb
                             : kCalibrationDefaultCeilingDb;

  double gainDb = targetDb - result.measuredDb;
  bool clamped = false;

  if (gainDb > maxGainDb)
  {
    gainDb = maxGainDb;
    clamped = true;
  }

  const double ceilingGainDb = ceilingDb - result.peakDb;
  if (gainDb > ceilingGainDb)
  {
    gainDb = ceilingGainDb;
    clamped = true;
  }

  if (gainDb < kCalibrationMinGainDb)
  {
    gainDb = kCalibrationMinGainDb;
    clamped = true;
  }

  result.gainDb = gainDb;
  result.clamped = clamped;
  return result;
}
} // namespace galah
