#include "galah/Modulation.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>

namespace galah
{
namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kSmoothingMs = 10.0;
constexpr double kMaxFeedback = 0.95;
// An accumulating phase can land a few ulps below 1.0 at the end of a cycle
// (for example 100 Hz at 48 kHz after exactly 480 steps). Treat a phase this
// close to the boundary as a wrap so the cycle length does not slip by a
// sample.
constexpr double kWrapTolerance = 1e-12;

double FiniteOr(double value, double fallback)
{
  return std::isfinite(value) ? value : fallback;
}
} // namespace

// ---- LfoProcessor ----

std::vector<ParameterDesc> LfoProcessor::GetParameterDescs() const
{
  ParameterDesc waveform;
  waveform.id = "waveform";
  waveform.name = "Waveform";
  waveform.minValue = 0.0;
  waveform.maxValue = 5.0;
  waveform.defaultValue = 0.0;
  waveform.flags = ParameterFlags::Stepped;
  waveform.valueLabels = {"Sine", "Triangle", "Square", "Saw Up", "Saw Down", "Sample & Hold"};
  waveform.description =
    "Shape of the repeating modulation cycle. Sample & Hold jumps to a new random level "
    "each cycle.";

  ParameterDesc rate;
  rate.id = "rate";
  rate.name = "Rate";
  rate.minValue = 0.01;
  rate.maxValue = 1000.0;
  rate.defaultValue = 1.0;
  rate.unit = "Hz";
  rate.description =
    "How many cycles per second. Wire a tempo-synced control computation to this to lock "
    "the LFO to the song tempo.";

  ParameterDesc phase;
  phase.id = "phase";
  phase.name = "Phase";
  phase.minValue = 0.0;
  phase.maxValue = 360.0;
  phase.defaultValue = 0.0;
  phase.unit = "deg";
  phase.description =
    "Starts the cycle this many degrees later. Two LFOs with a 180 degree offset give "
    "opposite stereo movement.";

  return {waveform, rate, phase};
}

void LfoProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "LfoProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  Reset();
}

void LfoProcessor::Reset()
{
  mPhase = 0.0;
  mRandomState = 0x1234567u;
  mHeld = NextRandom();
}

double LfoProcessor::NextRandom()
{
  mRandomState ^= mRandomState << 13;
  mRandomState ^= mRandomState >> 17;
  mRandomState ^= mRandomState << 5;
  return static_cast<double>(mRandomState & 0xFFFFFFu) / 8388607.5 - 1.0;
}

double LfoProcessor::WaveformValue(double phase, int waveform) const
{
  switch (waveform)
  {
    case 0:
      return std::sin(2.0 * kPi * phase);
    case 1:
      return 1.0 - 4.0 * std::abs(phase - 0.5);
    case 2:
      return phase < 0.5 ? 1.0 : -1.0;
    case 3:
      return 2.0 * phase - 1.0;
    case 4:
      return 1.0 - 2.0 * phase;
    default:
      return mHeld;
  }
}

void LfoProcessor::Process(const ProcessContext& context, AudioBlock* const* /*inputs*/,
                           AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "LfoProcessor::Prepare must run before Process");
  assert(outputs[0] != nullptr && "LfoProcessor needs its output block");

  const int waveform = std::clamp(
    static_cast<int>(std::lround(FiniteOr(mParameters != nullptr
                                            ? mParameters[0].load(std::memory_order_relaxed)
                                            : 0.0,
                                          0.0))),
    0, 5);
  const double rate = std::clamp(
    FiniteOr(mParameters != nullptr ? mParameters[1].load(std::memory_order_relaxed) : 1.0, 1.0),
    0.01, 1000.0);
  const double phaseDegrees = std::clamp(
    FiniteOr(mParameters != nullptr ? mParameters[2].load(std::memory_order_relaxed) : 0.0, 0.0),
    0.0, 360.0);
  const double phaseOffset = phaseDegrees / 360.0;
  const double increment = rate / mSampleRate;
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    double phase = mPhase + phaseOffset;
    phase -= std::floor(phase);
    output[frame] = static_cast<Sample>(WaveformValue(phase, waveform));

    mPhase += increment;

    if (mPhase >= 1.0 - kWrapTolerance)
    {
      const double wraps = std::floor(mPhase + kWrapTolerance);
      mPhase -= wraps;

      if (mPhase < 0.0)
        mPhase = 0.0;

      for (int wrap = 0; wrap < static_cast<int>(wraps); ++wrap)
      {
        if (waveform == 5)
          mHeld = NextRandom();
      }
    }
  }
}

// ---- EnvelopeFollowerProcessor ----

std::vector<ParameterDesc> EnvelopeFollowerProcessor::GetParameterDescs() const
{
  ParameterDesc mode;
  mode.id = "mode";
  mode.name = "Mode";
  mode.minValue = 0.0;
  mode.maxValue = 1.0;
  mode.defaultValue = 0.0;
  mode.flags = ParameterFlags::Stepped;
  mode.valueLabels = {"Peak", "RMS"};
  mode.description =
    "How level is measured: Peak follows the signal's absolute value, RMS follows its "
    "average power and feels steadier on bright or noisy sources.";

  ParameterDesc attack;
  attack.id = "attack";
  attack.name = "Attack";
  attack.minValue = 0.0;
  attack.maxValue = 10000.0;
  attack.defaultValue = 10.0;
  attack.unit = "ms";
  attack.description = "How quickly the envelope rises when the input gets louder.";

  ParameterDesc release;
  release.id = "release";
  release.name = "Release";
  release.minValue = 0.0;
  release.maxValue = 10000.0;
  release.defaultValue = 100.0;
  release.unit = "ms";
  release.description = "How slowly the envelope falls after the input gets quieter.";

  ParameterDesc gain;
  gain.id = "gain";
  gain.name = "Gain";
  gain.minValue = 0.0;
  gain.maxValue = std::numeric_limits<double>::infinity();
  gain.defaultValue = 1.0;
  gain.unit = "%";
  gain.displayScale = 100.0;
  gain.description =
    "Scales the envelope output. 1.0 sends the measured level unchanged; larger values make "
    "it easier to drive filters or VCAs.";

  ParameterDesc level;
  level.id = "level";
  level.name = "Level";
  level.minValue = 0.0;
  level.maxValue = std::numeric_limits<double>::infinity();
  level.defaultValue = 0.0;
  level.flags = ParameterFlags::Output;
  level.description =
    "Block-rate envelope level of the loudest channel after Gain, for control wires and "
    "meters. The audio output stays sample-rate accurate.";

  return {mode, attack, release, gain, level};
}

void EnvelopeFollowerProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 &&
         "EnvelopeFollowerProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  Reset();
}

void EnvelopeFollowerProcessor::Reset()
{
  for (double& envelope : mEnvelope)
    envelope = 0.0;

  if (mOutputs != nullptr)
    mOutputs[4].store(0.0, std::memory_order_relaxed);
}

void EnvelopeFollowerProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                        AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "EnvelopeFollowerProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "EnvelopeFollowerProcessor needs its parameter values");

  const bool rms = mParameters[0].load(std::memory_order_relaxed) >= 0.5;
  const double attackMs =
    std::clamp(FiniteOr(mParameters[1].load(std::memory_order_relaxed), 10.0), 0.0, 10000.0);
  const double releaseMs =
    std::clamp(FiniteOr(mParameters[2].load(std::memory_order_relaxed), 100.0), 0.0, 10000.0);
  const double gain =
    std::max(0.0, FiniteOr(mParameters[3].load(std::memory_order_relaxed), 1.0));

  const double attackCoef =
    attackMs > 0.0 ? std::exp(-1.0 / (attackMs * 0.001 * mSampleRate)) : 0.0;
  const double releaseCoef =
    releaseMs > 0.0 ? std::exp(-1.0 / (releaseMs * 0.001 * mSampleRate)) : 0.0;

  if (inputs[0] == nullptr || outputs[0] == nullptr ||
      inputs[0]->numChannels <= 0 || outputs[0]->numChannels <= 0)
    return;

  const int channels = std::min(ChannelCount(mLayout), outputs[0]->numChannels);
  double level = 0.0;

  for (int channel = 0; channel < channels; ++channel)
  {
    const int inputChannel = std::min(channel, inputs[0]->numChannels - 1);
    const Sample* input = inputs[0]->Channel(inputChannel);
    Sample* output = outputs[0]->Channel(channel);
    double envelope = mEnvelope[channel];

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      const double magnitude = std::abs(input[frame]);
      const double target = rms ? magnitude * magnitude : magnitude;
      const double coefficient = target > envelope ? attackCoef : releaseCoef;
      envelope = target + coefficient * (envelope - target);
      const double value = rms ? std::sqrt(std::max(envelope, 0.0)) : envelope;
      output[frame] = static_cast<Sample>(value * gain);

      if (frame + 1 == context.numFrames)
        level = std::max(level, value * gain);
    }

    mEnvelope[channel] = envelope;
  }

  if (mOutputs != nullptr)
    mOutputs[4].store(std::isfinite(level) ? level : 0.0, std::memory_order_relaxed);
}

// ---- VcaProcessor ----

std::vector<ParameterDesc> VcaProcessor::GetParameterDescs() const
{
  ParameterDesc depth;
  depth.id = "depth";
  depth.name = "Depth";
  depth.minValue = -std::numeric_limits<double>::infinity();
  depth.maxValue = std::numeric_limits<double>::infinity();
  depth.defaultValue = 1.0;
  depth.unit = "%";
  depth.displayScale = 100.0;
  depth.description =
    "How much the Mod input changes the level. 1.0 uses the modulation directly; negative "
    "values invert it.";

  ParameterDesc bias;
  bias.id = "bias";
  bias.name = "Bias";
  bias.minValue = -std::numeric_limits<double>::infinity();
  bias.maxValue = std::numeric_limits<double>::infinity();
  bias.defaultValue = 0.0;
  bias.unit = "%";
  bias.displayScale = 100.0;
  bias.description =
    "Level when Mod is 0. The output is in * (bias + depth * mod); set 1.0 for pass-through "
    "when nothing is connected to Mod.";

  return {depth, bias};
}

double VcaProcessor::Depth() const
{
  return FiniteOr(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed) : 1.0,
                  1.0);
}

double VcaProcessor::Bias() const
{
  return FiniteOr(mParameters != nullptr ? mParameters[1].load(std::memory_order_relaxed) : 0.0,
                  0.0);
}

void VcaProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "VcaProcessor needs a sample rate from the project");
  const int ramp = std::max(1, static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));
  mDepthSmoother.Prepare(ramp);
  mBiasSmoother.Prepare(ramp);
  Reset();
}

void VcaProcessor::Reset()
{
  mDepthSmoother.Reset(Depth());
  mBiasSmoother.Reset(Bias());
}

void VcaProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "VcaProcessor needs its parameter values");

  if (inputs[0] == nullptr || outputs[0] == nullptr || inputs[0]->numChannels <= 0 ||
      outputs[0]->numChannels <= 0)
    return;

  mDepthSmoother.SetTarget(Depth());
  mBiasSmoother.SetTarget(Bias());

  const AudioBlock* modBlock = inputs[1];
  const int channels = std::min(ChannelCount(mLayout), outputs[0]->numChannels);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double depth = mDepthSmoother.Next();
    const double bias = mBiasSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
    {
      const int signalChannel = std::min(channel, inputs[0]->numChannels - 1);
      double mod = 0.0;

      if (modBlock != nullptr && modBlock->numChannels > 0)
        mod = FiniteOr(modBlock->Channel(std::min(channel, modBlock->numChannels - 1))[frame], 0.0);

      const double signal = inputs[0]->Channel(signalChannel)[frame];
      outputs[0]->Channel(channel)[frame] =
        static_cast<Sample>(signal * (bias + depth * mod));
    }
  }
}

// ---- ModDelayProcessor ----

ModDelayProcessor::ModDelayProcessor(int maxDelayMs, double maxDepthMs, ChannelLayout layout)
: mMaxDelayMs(std::max(maxDelayMs, 1))
, mMaxDepthMs(std::max(maxDepthMs, 0.0))
, mLayout(layout)
{
}

std::vector<ParameterDesc> ModDelayProcessor::GetParameterDescs() const
{
  ParameterDesc time;
  time.id = "time";
  time.name = "Time";
  time.minValue = 0.0;
  time.maxValue = static_cast<double>(mMaxDelayMs);
  time.defaultValue = 20.0;
  time.unit = "ms";
  time.description =
    "Base delay time in ms. The actual read time is this plus depth * the Mod signal.";

  ParameterDesc depth;
  depth.id = "depth";
  depth.name = "Depth";
  depth.minValue = 0.0;
  depth.maxValue = mMaxDepthMs;
  depth.defaultValue = std::min(5.0, mMaxDepthMs);
  depth.unit = "ms";
  depth.description =
    "How far the Mod input moves the read time, in ms. At Mod = 1 the delay is time + depth; "
    "at Mod = -1 it is time - depth.";

  ParameterDesc feedback;
  feedback.id = "feedback";
  feedback.name = "Feedback";
  feedback.minValue = 0.0;
  feedback.maxValue = kMaxFeedback;
  feedback.defaultValue = 0.0;
  feedback.unit = "%";
  feedback.displayScale = 100.0;
  feedback.description =
    "How much of the delayed signal is fed back into the delay for repeating echoes.";

  ParameterDesc mix;
  mix.id = "mix";
  mix.name = "Mix";
  mix.minValue = 0.0;
  mix.maxValue = 1.0;
  mix.defaultValue = 0.5;
  mix.unit = "%";
  mix.displayScale = 100.0;
  mix.description =
    "Dry/wet balance: 0 is dry only, 1 is wet only. Use 1 for a pure delay inside a feedback "
    "cycle.";

  return {time, depth, feedback, mix};
}

double ModDelayProcessor::TimeMs() const
{
  const double value =
    FiniteOr(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed) : 20.0,
             20.0);
  return std::clamp(value, 0.0, static_cast<double>(mMaxDelayMs));
}

double ModDelayProcessor::DepthMs() const
{
  const double value =
    FiniteOr(mParameters != nullptr ? mParameters[1].load(std::memory_order_relaxed) : 5.0, 5.0);
  return std::clamp(value, 0.0, mMaxDepthMs);
}

double ModDelayProcessor::Feedback() const
{
  const double value =
    FiniteOr(mParameters != nullptr ? mParameters[2].load(std::memory_order_relaxed) : 0.0,
             0.0);
  return std::clamp(value, 0.0, kMaxFeedback);
}

double ModDelayProcessor::Mix() const
{
  const double value =
    FiniteOr(mParameters != nullptr ? mParameters[3].load(std::memory_order_relaxed) : 0.5, 0.5);
  return std::clamp(value, 0.0, 1.0);
}

void ModDelayProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "ModDelayProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;

  const double maxDelaySamples =
    (static_cast<double>(mMaxDelayMs) + mMaxDepthMs) * 0.001 * mSampleRate;
  mCapacity = std::max(4, static_cast<int>(std::ceil(maxDelaySamples)) + 2);

  for (std::vector<Sample>& ring : mRings)
    ring.assign(static_cast<std::size_t>(mCapacity), 0.0);

  const int ramp = std::max(1, static_cast<int>(kSmoothingMs * 0.001 * mSampleRate));
  mDelaySmoother.Prepare(ramp);
  mDepthSmoother.Prepare(ramp);
  mFeedbackSmoother.Prepare(ramp);
  mMixSmoother.Prepare(ramp);
  Reset();
}

void ModDelayProcessor::Reset()
{
  for (std::vector<Sample>& ring : mRings)
    std::fill(ring.begin(), ring.end(), 0.0);

  for (int& write : mWrite)
    write = 0;

  mDelaySmoother.Reset(TimeMs() * 0.001 * mSampleRate);
  mDepthSmoother.Reset(DepthMs() * 0.001 * mSampleRate);
  mFeedbackSmoother.Reset(Feedback());
  mMixSmoother.Reset(Mix());
}

int ModDelayProcessor::FeedbackBreakSamples() const
{
  if (mParameters == nullptr || Mix() < 1.0)
    return 0;

  if (mSampleRate <= 0.0)
    return 1;

  const double base = TimeMs() * 0.001 * mSampleRate;
  const double depth = DepthMs() * 0.001 * mSampleRate;
  const double shortest = std::max(1.0, base - depth);
  return std::max(1, static_cast<int>(std::floor(shortest)));
}

void ModDelayProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "ModDelayProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "ModDelayProcessor needs its parameter values");
  assert(mCapacity > 0 && "ModDelayProcessor::Prepare must allocate its ring");

  if (inputs[0] == nullptr || outputs[0] == nullptr || inputs[0]->numChannels <= 0 ||
      outputs[0]->numChannels <= 0)
    return;

  mDelaySmoother.SetTarget(TimeMs() * 0.001 * mSampleRate);
  mDepthSmoother.SetTarget(DepthMs() * 0.001 * mSampleRate);
  mFeedbackSmoother.SetTarget(Feedback());
  mMixSmoother.SetTarget(Mix());

  const AudioBlock* signal = inputs[0];
  const AudioBlock* modBlock = inputs[1];
  const int channels = std::min(ChannelCount(mLayout), outputs[0]->numChannels);
  int write[kMaxChannels] = {};

  for (int channel = 0; channel < channels; ++channel)
    write[channel] = mWrite[channel];

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double baseSamples = mDelaySmoother.Next();
    const double depthSamples = mDepthSmoother.Next();
    const double feedback = mFeedbackSmoother.Next();
    const double mix = mMixSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
    {
      double modValue = 0.0;

      if (modBlock != nullptr && modBlock->numChannels > 0)
        modValue = FiniteOr(
          modBlock->Channel(std::min(channel, modBlock->numChannels - 1))[frame], 0.0);

      const double delaySamples =
        std::clamp(baseSamples + depthSamples * modValue, 1.0,
                   static_cast<double>(mCapacity - 2));
      const int signalChannel = std::min(channel, signal->numChannels - 1);
      const double dry = signal->Channel(signalChannel)[frame];
      std::vector<Sample>& ring = mRings[channel];

      double position = static_cast<double>(write[channel]) - delaySamples;

      while (position < 0.0)
        position += static_cast<double>(mCapacity);

      while (position >= static_cast<double>(mCapacity))
        position -= static_cast<double>(mCapacity);

      const int baseIndex = static_cast<int>(position);
      const double fraction = position - static_cast<double>(baseIndex);
      const int next = baseIndex + 1 == mCapacity ? 0 : baseIndex + 1;
      const double delayed = static_cast<double>(ring[static_cast<std::size_t>(baseIndex)]) *
                               (1.0 - fraction) +
                             static_cast<double>(ring[static_cast<std::size_t>(next)]) * fraction;

      ring[static_cast<std::size_t>(write[channel])] =
        static_cast<Sample>(dry + feedback * delayed);
      write[channel] = (write[channel] + 1 == mCapacity) ? 0 : write[channel] + 1;
      outputs[0]->Channel(channel)[frame] =
        static_cast<Sample>(dry * (1.0 - mix) + delayed * mix);
    }
  }

  for (int channel = 0; channel < channels; ++channel)
    mWrite[channel] = write[channel];
}
} // namespace galah
