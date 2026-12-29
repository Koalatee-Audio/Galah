#include "galah/PitchDetector.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace galah
{
namespace
{
constexpr double kWindowSeconds = 0.040;
constexpr double kYinThreshold = 0.15;
constexpr double kSilenceLevel = 1e-9;

double FiniteOr(double value, double fallback)
{
  return std::isfinite(value) ? value : fallback;
}
} // namespace

std::vector<ParameterDesc> PitchDetectorProcessor::GetParameterDescs() const
{
  ParameterDesc minHz;
  minHz.id = "min_hz";
  minHz.name = "Min Frequency";
  minHz.description =
    "Lowest pitch the detector searches for. Very low values are limited by the analysis "
    "window length.";
  minHz.minValue = 1.0;
  minHz.maxValue = 5000.0;
  minHz.defaultValue = 50.0;
  minHz.unit = "Hz";

  ParameterDesc maxHz;
  maxHz.id = "max_hz";
  maxHz.name = "Max Frequency";
  maxHz.description = "Highest pitch the detector searches for.";
  maxHz.minValue = 1.0;
  maxHz.maxValue = 20000.0;
  maxHz.defaultValue = 2000.0;
  maxHz.unit = "Hz";

  ParameterDesc frequency;
  frequency.id = "frequency";
  frequency.name = "Frequency";
  frequency.description =
    "Detected pitch in Hz, updated once per block; 0 when no stable pitch is found.";
  frequency.minValue = 0.0;
  frequency.maxValue = 20000.0;
  frequency.defaultValue = 0.0;
  frequency.unit = "Hz";
  frequency.flags = ParameterFlags::Output;

  ParameterDesc level;
  level.id = "level";
  level.name = "Level";
  level.description = "Linear RMS level of the analysed input.";
  level.minValue = 0.0;
  level.maxValue = std::numeric_limits<double>::infinity();
  level.defaultValue = 0.0;
  level.flags = ParameterFlags::Output;

  ParameterDesc confidence;
  confidence.id = "confidence";
  confidence.name = "Confidence";
  confidence.description =
    "How clearly a pitch was found, from 0 (none) to 1 (strong periodic signal).";
  confidence.minValue = 0.0;
  confidence.maxValue = 1.0;
  confidence.defaultValue = 0.0;
  confidence.flags = ParameterFlags::Output;

  return {minHz, maxHz, frequency, level, confidence};
}

void PitchDetectorProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 &&
         "PitchDetectorProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mWindowSize = std::max(64, static_cast<int>(std::lround(kWindowSeconds * mSampleRate)));
  mMaxLag = mWindowSize / 2;
  mIntegrationSize = mWindowSize - mMaxLag;
  mWindow.assign(static_cast<std::size_t>(mWindowSize), 0.0);
  mDifference.assign(static_cast<std::size_t>(mMaxLag + 1), 0.0);
  mCumulative.assign(static_cast<std::size_t>(mMaxLag + 1), 0.0);
  Reset();
}

void PitchDetectorProcessor::Reset()
{
  std::fill(mWindow.begin(), mWindow.end(), 0.0);
  std::fill(mDifference.begin(), mDifference.end(), 0.0);
  std::fill(mCumulative.begin(), mCumulative.end(), 0.0);

  if (mOutputs != nullptr)
  {
    mOutputs[2].store(0.0, std::memory_order_relaxed);
    mOutputs[3].store(0.0, std::memory_order_relaxed);
    mOutputs[4].store(0.0, std::memory_order_relaxed);
  }
}

void PitchDetectorProcessor::Analyze()
{
  const int windowSize = mWindowSize;
  const int integration = mIntegrationSize;
  const int maxLag = mMaxLag;

  for (int tau = 0; tau <= maxLag; ++tau)
  {
    double sum = 0.0;

    for (int j = 0; j < integration; ++j)
    {
      const double diff = static_cast<double>(mWindow[static_cast<std::size_t>(j)]) -
                          static_cast<double>(mWindow[static_cast<std::size_t>(j + tau)]);
      sum += diff * diff;
    }

    mDifference[static_cast<std::size_t>(tau)] = sum;
  }

  mCumulative[0] = 1.0;
  double running = 0.0;

  for (int tau = 1; tau <= maxLag; ++tau)
  {
    running += mDifference[static_cast<std::size_t>(tau)];
    mCumulative[static_cast<std::size_t>(tau)] =
      running > 1e-18
        ? mDifference[static_cast<std::size_t>(tau)] * static_cast<double>(tau) / running
        : 1.0;
  }

  double levelSquared = 0.0;

  for (const Sample sample : mWindow)
    levelSquared += static_cast<double>(sample) * static_cast<double>(sample);

  const double level = std::sqrt(levelSquared / static_cast<double>(windowSize));

  const double minHz =
    std::clamp(FiniteOr(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed)
                                              : 50.0,
                        50.0),
               1.0, mSampleRate * 0.45);
  const double maxHz =
    std::clamp(FiniteOr(mParameters != nullptr ? mParameters[1].load(std::memory_order_relaxed)
                                              : 2000.0,
                        2000.0),
               minHz, mSampleRate * 0.5);

  int tauMin = static_cast<int>(std::lround(mSampleRate / std::max(maxHz, 1.0)));
  int tauMax = static_cast<int>(std::lround(mSampleRate / std::max(minHz, 1.0)));
  tauMin = std::clamp(tauMin, 1, maxLag);
  tauMax = std::clamp(tauMax, tauMin, maxLag);

  double bestValue = std::numeric_limits<double>::infinity();
  int bestTau = -1;

  for (int tau = tauMin; tau <= tauMax; ++tau)
  {
    if (mCumulative[static_cast<std::size_t>(tau)] < bestValue)
    {
      bestValue = mCumulative[static_cast<std::size_t>(tau)];
      bestTau = tau;
    }
  }

  // Prefer the first local minimum below the YIN threshold; fall back to the
  // global minimum when nothing crosses it (lower confidence result).
  int chosen = -1;

  for (int tau = tauMin; tau <= tauMax; ++tau)
  {
    const double current = mCumulative[static_cast<std::size_t>(tau)];
    const double previous =
      tau > tauMin ? mCumulative[static_cast<std::size_t>(tau - 1)]
                   : std::numeric_limits<double>::infinity();
    const double next =
      tau < tauMax ? mCumulative[static_cast<std::size_t>(tau + 1)]
                   : std::numeric_limits<double>::infinity();

    if (current < kYinThreshold && current <= previous && current < next)
    {
      chosen = tau;
      break;
    }
  }

  if (chosen < 0 && bestTau > 0 && bestValue < 0.5)
    chosen = bestTau;

  double frequency = 0.0;
  double confidence = 0.0;

  if (chosen > 0 && level > kSilenceLevel)
  {
    double refined = static_cast<double>(chosen);

    if (chosen > tauMin && chosen < tauMax)
    {
      const double left = mDifference[static_cast<std::size_t>(chosen - 1)];
      const double center = mDifference[static_cast<std::size_t>(chosen)];
      const double right = mDifference[static_cast<std::size_t>(chosen + 1)];
      const double denominator = left - 2.0 * center + right;

      if (std::abs(denominator) > 1e-18)
      {
        const double offset = 0.5 * (left - right) / denominator;
        refined += std::clamp(offset, -1.0, 1.0);
      }
    }

    if (refined > 0.0)
      frequency = std::clamp(mSampleRate / refined, 0.0, 20000.0);

    confidence = std::clamp(1.0 - mCumulative[static_cast<std::size_t>(chosen)], 0.0, 1.0);
  }

  if (mOutputs != nullptr)
  {
    mOutputs[2].store(std::isfinite(frequency) ? frequency : 0.0, std::memory_order_relaxed);
    mOutputs[3].store(std::isfinite(level) ? level : 0.0, std::memory_order_relaxed);
    mOutputs[4].store(std::isfinite(confidence) ? confidence : 0.0, std::memory_order_relaxed);
  }
}

void PitchDetectorProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                     AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "PitchDetectorProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "PitchDetectorProcessor needs its parameter values");

  if (inputs == nullptr || inputs[0] == nullptr || outputs == nullptr || outputs[0] == nullptr)
    return;

  const int frames = context.numFrames;
  const int channels = std::min(ChannelCount(mLayout), outputs[0]->numChannels);

  for (int channel = 0; channel < channels; ++channel)
  {
    const int inputChannel = std::min(channel, inputs[0]->numChannels - 1);
    const Sample* input = inputs[0]->Channel(inputChannel);
    Sample* output = outputs[0]->Channel(channel);
    std::copy_n(input, frames, output);
  }

  if (frames <= 0)
    return;

  // Keep the newest windowSize samples of channel 0 for YIN analysis.
  const int analysisChannel = std::min(0, inputs[0]->numChannels - 1);
  const Sample* source = inputs[0]->Channel(analysisChannel);

  if (frames >= mWindowSize)
  {
    std::copy_n(source + frames - mWindowSize, mWindowSize, mWindow.begin());
  }
  else
  {
    std::move(mWindow.begin() + frames, mWindow.end(), mWindow.begin());
    std::copy_n(source, frames, mWindow.end() - frames);
  }

  Analyze();
}
} // namespace galah
