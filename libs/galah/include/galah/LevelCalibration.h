#pragma once

#include <memory>
#include <vector>

#include "galah/AudioBlock.h"
#include "galah/Port.h"

namespace galah
{
/** Metrics that level calibration can target. */
enum class CalibrationMetric
{
  /** Deterministic probe RMS/power in dB. */
  Level,
  /** BS.1770-style K-weighted gated loudness. */
  Loudness,
};

/** Fixed calibration constants from the level-normalization contract. */
inline constexpr double kCalibrationProbeSeconds = 3.0;
inline constexpr double kCalibrationMinTailSeconds = 0.25;
inline constexpr double kCalibrationMaxTailSeconds = 8.0;
inline constexpr double kCalibrationDefaultInputTargetDb = -12.0;
inline constexpr double kCalibrationDefaultOutputTargetDb = -12.0;
inline constexpr double kCalibrationDefaultMaxGainDb = 24.0;
inline constexpr double kCalibrationDefaultCeilingDb = 0.0;
inline constexpr double kCalibrationMinGainDb = -60.0;
/** Reported level/peak floor for silence or immeasurably quiet signals. */
inline constexpr double kCalibrationSilenceDb = -120.0;

/**
 * Deterministic pink-noise calibration probe. Each channel is normalized to
 * exactly 10^(inputTargetDb/20) RMS. The left seed is shared across layouts
 * (stereo's left channel equals the mono probe); stereo uses a second,
 * decorrelated seed for the right channel.
 */
struct CalibrationProbe
{
  double sampleRate = 0.0;
  ChannelLayout layout = ChannelLayout::Mono;
  std::vector<std::vector<Sample>> channels;

  int ChannelCount() const { return static_cast<int>(channels.size()); }
  int Frames() const
  {
    return channels.empty() ? 0 : static_cast<int>(channels.front().size());
  }
};

/** Builds the 3-second deterministic pink-noise probe. */
CalibrationProbe GenerateCalibrationProbe(double sampleRate, double inputTargetDb,
                                          ChannelLayout layout = ChannelLayout::Mono);

/**
 * Silent tail after the probe: at least 0.25 s, at least the known IR/reverb
 * length when supplied, and capped at 8 s. A non-positive or unknown length
 * gives the 0.25 s minimum.
 */
double CalibrationTailSeconds(double knownTailSeconds = 0.0);
int CalibrationTailFrames(double sampleRate, double knownTailSeconds = 0.0);

/**
 * Frames contributing to the Level (RMS/power) metric: the probe plus the
 * slice's known tail when one is reported, and only the probe otherwise. This
 * keeps the mandatory minimum silent tail padding (used for peak/tail
 * rendering) out of a dry slice's power average.
 */
int CalibrationLevelFrames(int probeFrames, double sampleRate, double knownTailSeconds = 0.0);

/** Measured output levels for one probe render. */
struct CalibrationMeasurement
{
  /** Probe/power level in dB (0 = full-scale square; full-scale sine = -3.01). */
  double levelDb = kCalibrationSilenceDb;
  /** BS.1770-style K-weighted gated loudness in dB/LUFS-like units. */
  double loudnessDb = kCalibrationSilenceDb;
  /** True-peak-style estimate in dB (maximum across channels). */
  double peakDb = kCalibrationSilenceDb;
};

/**
 * Streaming meter for a calibration probe render. Push the rendered output
 * blocks in order, including the probe tail; Finish() returns all three
 * metrics. The first `latencySamples` samples are discarded so the slice's
 * reported latency does not shift or include the pre-roll silence.
 *
 * When `levelFrames` is non-negative, only the first `levelFrames` samples
 * after latency discard contribute to `levelDb`; loudness and peak still cover
 * the full render. -1 measures `levelDb` over all pushed samples.
 *
 * Stereo measurement averages channel power for both the RMS level and the
 * K-weighted gated loudness, keeping levels mono-compatible while using one
 * shared gain for both channels. Peak is the maximum across channels, estimated
 * with a 4x oversampled filter; Finish() flushes its tail so an abrupt end
 * still captures inter-sample peaks.
 */
class CalibrationMeter
{
public:
  CalibrationMeter(double sampleRate, ChannelLayout layout, int latencySamples = 0,
                   int levelFrames = -1);
  ~CalibrationMeter();

  CalibrationMeter(const CalibrationMeter&) = delete;
  CalibrationMeter& operator=(const CalibrationMeter&) = delete;
  CalibrationMeter(CalibrationMeter&&) noexcept;
  CalibrationMeter& operator=(CalibrationMeter&&) noexcept;

  void PushBlock(const AudioBlock& block);
  void PushBlock(const Sample* const* channels, int numChannels, int frames);

  /** Finalizes True-peak flushing and returns the measurement (idempotent). */
  CalibrationMeasurement Finish();

private:
  struct Impl;
  std::unique_ptr<Impl> mImpl;
};

/**
 * Convenience one-shot measurement over a complete rendered output. `channels`
 * holds the rendered planar buffer for the layout (mono or stereo).
 */
CalibrationMeasurement MeasureCalibrationOutput(
  double sampleRate, ChannelLayout layout,
  const std::vector<std::vector<Sample>>& channels, int latencySamples = 0);

/** Calibration target/limit settings (mirrors the level_normalize parameters). */
struct CalibrationSettings
{
  CalibrationMetric metric = CalibrationMetric::Level;
  double inputTargetDb = kCalibrationDefaultInputTargetDb;
  double outputTargetDb = kCalibrationDefaultOutputTargetDb;
  double maxGainDb = kCalibrationDefaultMaxGainDb;
  double ceilingDb = kCalibrationDefaultCeilingDb;
};

/** Result of applying the calibration gain rules to one measurement. */
struct CalibrationResult
{
  double gainDb = 0.0;
  double measuredDb = 0.0;
  double peakDb = 0.0;
  bool clamped = false;
};

/**
 * Computes the calibration gain: target minus measured metric, capped by
 * maxGainDb and, if needed, reduced so measuredPeakDb + gainDb stays at or
 * below ceilingDb. The parameter domain floor (-60 dB) is also enforced.
 */
CalibrationResult ComputeCalibrationGain(const CalibrationMeasurement& measured,
                                         const CalibrationSettings& settings);
} // namespace galah
