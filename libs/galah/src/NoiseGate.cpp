#include "galah/NoiseGate.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

#include "DspMath.h"

namespace galah
{
namespace
{
constexpr double kDefaultThresholdDb = -60.0;
constexpr double kDefaultAttackMs = 1.5;
constexpr double kDefaultCloseFadeMs = 50.0;
constexpr double kDefaultDetectSmoothMs = 2.0;
constexpr double kDefaultHoldMs = 10.0;
constexpr double kDefaultHysteresisDb = 6.0;

// Parameter order in the node's contiguous store range.
constexpr int kParamEnabled = 0;
constexpr int kParamThreshold = 1;
constexpr int kParamAttack = 2;
constexpr int kParamCloseFade = 3;
constexpr int kParamDetectSmooth = 4;
constexpr int kParamHold = 5;
constexpr int kParamHysteresis = 6;

ParameterDesc MakeDesc(const char* id, const char* name, const char* description, double minValue,
                       double maxValue, double defaultValue, const char* unit,
                       ParameterFlags flags = ParameterFlags::None)
{
  ParameterDesc desc;
  desc.id = id;
  desc.name = name;
  desc.description = description;
  desc.minValue = minValue;
  desc.maxValue = maxValue;
  desc.defaultValue = defaultValue;
  desc.unit = unit;
  desc.flags = flags;
  return desc;
}
} // namespace

/** One channel's gate state, ported from Dropbear Loader's NoiseGate. */
struct NoiseGateProcessor::ChannelState
{
  void Reset()
  {
    mPeakEnvelope = 0.0;
    mRmsEnvelope = 0.0;
    mGain = mEnabled ? 0.0 : 1.0;
    mHoldCounter = 0;
    mOpen = false;
    mClosing = false;
    mFadeStep = 0;
    mFadeStartGain = 0.0;
  }

  void SetEnabled(bool enabled)
  {
    if (mEnabled == enabled)
      return;

    mGain = enabled ? 0.0 : 1.0;
    mPeakEnvelope = 0.0;
    mRmsEnvelope = 0.0;
    mHoldCounter = 0;
    mOpen = false;
    mClosing = false;
    mFadeStep = 0;
    mEnabled = enabled;
  }

  void UpdateCoefficients(double sampleRate, double detectSmoothMs, double attackMs,
                           double holdMs, double closeFadeMs)
  {
    mDetectSmoothCoeff = dspmath::ExpCoeff(detectSmoothMs, sampleRate);
    mAttack = dspmath::ExpCoeff(attackMs, sampleRate);
    mHoldSamples = static_cast<int>(holdMs * 0.001 * sampleRate);
    mFadeSteps = std::max(1, static_cast<int>(closeFadeMs * 0.001 * sampleRate));
  }

  void Process(const Sample* sidechain, const Sample* input, Sample* output, int nFrames,
                double thresholdDb, double hysteresisDb)
  {
    if (!mEnabled)
    {
      mGain = 1.0;
      mPeakEnvelope = 0.0;
      mRmsEnvelope = 0.0;
      mOpen = false;
      mClosing = false;
      mHoldCounter = 0;
      std::copy(input, input + nFrames, output);
      return;
    }

    const double openThreshold = dspmath::DbToAmpClamped(thresholdDb, -120.0, 36.0);
    const double closeThreshold = dspmath::DbToAmpClamped(thresholdDb - hysteresisDb, -120.0, 36.0);

    for (int i = 0; i < nFrames; ++i)
    {
      const double x = std::abs(static_cast<double>(sidechain[i]));

      if (x > mPeakEnvelope)
        mPeakEnvelope = x;
      else
        mPeakEnvelope = (1.0 - mDetectSmoothCoeff) * mPeakEnvelope + mDetectSmoothCoeff * x;

      mRmsEnvelope = (1.0 - mDetectSmoothCoeff) * mRmsEnvelope + mDetectSmoothCoeff * x * x;

      if (mPeakEnvelope >= openThreshold)
      {
        if (!mOpen)
        {
          mOpen = true;
          mClosing = false;
          mHoldCounter = mHoldSamples;
        }
      }
      else if (mOpen)
      {
        if (mHoldCounter > 0)
        {
          --mHoldCounter;
        }
        else if (mRmsEnvelope < closeThreshold * closeThreshold && mPeakEnvelope < closeThreshold)
        {
          mOpen = false;
          mClosing = true;
          mFadeStep = 0;
          mFadeStartGain = mGain;
        }
      }

      if (mOpen)
      {
        mClosing = false;
        mGain += (1.0 - mGain) * mAttack;
      }
      else if (mClosing)
      {
        ++mFadeStep;
        const double progress =
          std::min(1.0, static_cast<double>(mFadeStep) / static_cast<double>(mFadeSteps));
        mGain = mFadeStartGain * (1.0 - progress);

        if (progress >= 1.0)
        {
          mGain = 0.0;
          mClosing = false;
        }
      }
      else
      {
        mGain = 0.0;
      }

      mPeakEnvelope = dspmath::SanitizeState(mPeakEnvelope);
      mRmsEnvelope = dspmath::SanitizeState(mRmsEnvelope);
      mGain = dspmath::SanitizeState(mGain);

      output[i] = static_cast<Sample>(static_cast<double>(input[i]) * mGain);
    }
  }

  double mPeakEnvelope = 0.0;
  double mRmsEnvelope = 0.0;
  double mGain = 0.0;
  double mDetectSmoothCoeff = 0.0;
  double mAttack = 0.0;
  int mHoldSamples = 0;
  int mFadeSteps = 1;
  int mHoldCounter = 0;
  bool mOpen = false;
  bool mClosing = false;
  int mFadeStep = 0;
  double mFadeStartGain = 0.0;
  bool mEnabled = true;
};

NoiseGateProcessor::NoiseGateProcessor(ChannelLayout layout) : mLayout(layout) {}

NoiseGateProcessor::~NoiseGateProcessor() = default;

std::vector<ParameterDesc> NoiseGateProcessor::GetParameterDescs() const
{
  ParameterDesc enabled = MakeDesc(
    "enabled", "Enabled",
    "Turns the gate on or off; off passes the signal through unchanged.", 0.0, 1.0, 1.0, "",
    ParameterFlags::Stepped | ParameterFlags::Boolean);
  enabled.valueLabels = {"Off", "On"};

  return {
    enabled,
    MakeDesc("threshold", "Threshold",
              "Level below which the signal is considered noise and faded out.", -90.0, 0.0,
              kDefaultThresholdDb, "dB"),
    MakeDesc("attack", "Attack", "How fast the gate opens when the signal gets loud.", 0.01, 50.0,
              kDefaultAttackMs, "ms"),
    MakeDesc("close_fade", "Close Fade",
              "How long the fade to silence takes once the signal has gone quiet.", 0.1, 1000.0,
              kDefaultCloseFadeMs, "ms"),
    MakeDesc("detect_smooth", "Detect Smooth",
              "How quickly the level detector follows the signal; larger is smoother.", 0.1, 200.0,
              kDefaultDetectSmoothMs, "ms"),
    MakeDesc("hold", "Hold",
              "How long the gate stays open after the signal drops below the threshold.", 0.0, 500.0,
              kDefaultHoldMs, "ms"),
    MakeDesc("hysteresis", "Hysteresis",
              "How far below the threshold the signal must fall before the gate closes.", 0.0, 24.0,
              kDefaultHysteresisDb, "dB"),
    MakeDesc("gain", "Gain",
              "Block-rate gate gain for meters and control wires: 1 means fully open, 0 means "
              "fully silent.",
              0.0, 1.0, 0.0, "", ParameterFlags::Output),
  };
}

void NoiseGateProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "NoiseGateProcessor needs a sample rate from the project");
  assert(setup.maxBlockSize > 0 &&
         "NoiseGateProcessor needs a block size from the project");
  mSampleRate = setup.sampleRate;
  mChannels.assign(static_cast<std::size_t>(ChannelCount(mLayout)), ChannelState{});
  mSidechain.assign(static_cast<std::size_t>(setup.maxBlockSize), 0.0);
  Reset();
}

void NoiseGateProcessor::Reset()
{
  for (ChannelState& channel : mChannels)
    channel.Reset();

  if (mOutputs != nullptr)
    mOutputs[7].store(0.0, std::memory_order_relaxed);
}

void NoiseGateProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                 AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "NoiseGateProcessor needs its parameter values");
  const int channels = ChannelCount(mLayout);
  const int frames = context.numFrames;

  const bool enabled = mParameters[kParamEnabled].load(std::memory_order_relaxed) >= 0.5;
  const double thresholdDb = mParameters[kParamThreshold].load(std::memory_order_relaxed);
  const double attackMs = mParameters[kParamAttack].load(std::memory_order_relaxed);
  const double closeFadeMs = mParameters[kParamCloseFade].load(std::memory_order_relaxed);
  const double detectSmoothMs = mParameters[kParamDetectSmooth].load(std::memory_order_relaxed);
  const double holdMs = mParameters[kParamHold].load(std::memory_order_relaxed);
  const double hysteresisDb = mParameters[kParamHysteresis].load(std::memory_order_relaxed);

  assert(frames <= static_cast<int>(mSidechain.size()) &&
         "block larger than the prepared maxBlockSize");

  for (int channel = 0; channel < channels; ++channel)
  {
    const std::size_t index = static_cast<std::size_t>(channel);
    mChannels[index].SetEnabled(enabled);
    mChannels[index].UpdateCoefficients(mSampleRate, detectSmoothMs, attackMs, holdMs,
                                         closeFadeMs);
  }

  // Linked detector: the signed sample with the largest magnitude across the
  // channels drives every gate, like Dropbear Loader's combined sidechain.
  const Sample* first = inputs[0]->Channel(0);

  for (int frame = 0; frame < frames; ++frame)
  {
    double best = first[frame];
    double bestAbs = std::abs(best);

    for (int channel = 1; channel < channels; ++channel)
    {
      const double value = inputs[0]->Channel(channel)[frame];
      const double magnitude = std::abs(value);

      if (magnitude > bestAbs)
      {
        best = value;
        bestAbs = magnitude;
      }
    }

    mSidechain[static_cast<std::size_t>(frame)] = best;
  }

  for (int channel = 0; channel < channels; ++channel)
  {
    mChannels[static_cast<std::size_t>(channel)].Process(
      mSidechain.data(), inputs[0]->Channel(channel), outputs[0]->Channel(channel), frames,
      thresholdDb, hysteresisDb);
  }

  if (mOutputs != nullptr)
  {
    const double gain = channels > 0 ? mChannels[0].mGain : 0.0;
    mOutputs[7].store(std::isfinite(gain) ? std::clamp(gain, 0.0, 1.0) : 0.0,
                      std::memory_order_relaxed);
  }
}
} // namespace galah
