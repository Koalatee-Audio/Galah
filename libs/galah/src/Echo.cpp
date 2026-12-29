#include "galah/Echo.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace galah
{
namespace
{
// Long enough to hide a jump, short enough to feel immediate.
constexpr double kCrossfadeSeconds = 0.03;
constexpr double kMaxFeedback = 0.95;
constexpr double kPi = 3.1415926535897932384626433832795;
} // namespace

EchoProcessor::EchoProcessor(int maxDelayMs, ChannelLayout layout)
: mLayout(layout)
, mMaxDelayMs(std::max(maxDelayMs, 1))
{
}

std::vector<ParameterDesc> EchoProcessor::GetParameterDescs() const
{
  ParameterDesc time;
  time.id = "time";
  time.name = "Time";
  time.description =
    "Spacing between echoes in ms. Read every block, so a tempo-synced calculation can drive it.";
  time.minValue = 0.0;
  time.maxValue = static_cast<double>(mMaxDelayMs);
  time.defaultValue = 60.0;
  time.unit = "ms";

  ParameterDesc feedback;
  feedback.id = "feedback";
  feedback.name = "Feedback";
  feedback.description = "How much of each echo is fed into the next (the repeat amount).";
  feedback.minValue = 0.0;
  feedback.maxValue = kMaxFeedback;
  feedback.defaultValue = 0.2;
  feedback.unit = "%";
  feedback.displayScale = 100.0;

  ParameterDesc mix;
  mix.id = "mix";
  mix.name = "Mix";
  mix.description = "Dry/wet: 0 is the dry signal, 1 is echo only.";
  mix.minValue = 0.0;
  mix.maxValue = 1.0;
  mix.defaultValue = 0.5;
  mix.unit = "%";
  mix.displayScale = 100.0;

  ParameterDesc damping;
  damping.id = "damping";
  damping.name = "Damping";
  damping.description =
    "How much the repeats darken each time they feed back. 0 keeps every repeat bright; higher "
    "values roll off the highs for a warmer, tape-like echo.";
  damping.minValue = 0.0;
  damping.maxValue = 100.0;
  damping.defaultValue = 0.0;
  damping.unit = "%";

  return {time, feedback, mix, damping};
}

double EchoProcessor::TargetDelay() const
{
  const double time =
    mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed) : 0.0;
  const double samples = time * 0.001 * mSampleRate;
  return std::clamp(samples, 1.0, static_cast<double>(mCapacity) - 2.0);
}

void EchoProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "EchoProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mCapacity = static_cast<int>(mMaxDelayMs * 0.001 * setup.sampleRate) + 2;

  for (int channel = 0; channel < kMaxChannels; ++channel)
    mRings[channel].assign(static_cast<std::size_t>(mCapacity), 0.0);

  mFadeLength = std::max(1, static_cast<int>(kCrossfadeSeconds * setup.sampleRate));
  mWrite = 0;
  mFadeRemaining = 0;
  mCurrentDelay = TargetDelay();
  mPreviousDelay = mCurrentDelay;
  Reset();
}

void EchoProcessor::Reset()
{
  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    std::fill(mRings[channel].begin(), mRings[channel].end(), 0.0);
    mDampingState[channel] = 0.0;
  }

  mWrite = 0;
  mFadeRemaining = 0;
}

double EchoProcessor::Read(int channel, int write, double delaySamples) const
{
  const std::vector<Sample>& ring = mRings[channel];
  double position = static_cast<double>(write) - delaySamples;

  while (position < 0.0)
    position += mCapacity;

  const int base = static_cast<int>(position);
  const double fraction = position - static_cast<double>(base);
  const int next = (base + 1) % mCapacity;
  return ring[static_cast<std::size_t>(base)] * (1.0 - fraction) +
         ring[static_cast<std::size_t>(next)] * fraction;
}

void EchoProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                            AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "EchoProcessor needs its parameter values");
  assert(mCapacity > 0 && "EchoProcessor::Prepare must run before Process");

  const double target = TargetDelay();

  // A new time starts a crossfade from the old read position.
  if (target != mCurrentDelay && mFadeRemaining == 0)
  {
    mPreviousDelay = mCurrentDelay;
    mCurrentDelay = target;
    mFadeRemaining = mFadeLength;
  }
  else if (mFadeRemaining == 0)
  {
    mCurrentDelay = target;
  }

  const double feedback = std::clamp(mParameters[1].load(std::memory_order_relaxed), 0.0,
                                     kMaxFeedback);
  const double mix = std::clamp(mParameters[2].load(std::memory_order_relaxed), 0.0, 1.0);
  const double dampingPercent =
    std::clamp(mParameters[3].load(std::memory_order_relaxed), 0.0, 100.0);

  // Repeat damping: the feedback copy goes through a one-pole low-pass. With
  // 0% damping the path is an exact bypass so existing echoes stay unchanged.
  double dampingCoeff = 0.0;

  if (dampingPercent > 0.0)
  {
    const double cutoffHz = std::min(20000.0 * std::pow(0.025, dampingPercent * 0.01),
                                     mSampleRate * 0.45);
    dampingCoeff = 1.0 - std::exp(-2.0 * kPi * cutoffHz / mSampleRate);
  }

  const int channels = ChannelCount(mLayout);
  const int startWrite = mWrite;
  const int startFade = mFadeRemaining;

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* input = inputs[0]->Channel(channel);
    Sample* output = outputs[0]->Channel(channel);
    std::vector<Sample>& ring = mRings[channel];
    double dampingState = mDampingState[channel];
    int write = startWrite;
    int fadeRemaining = startFade;

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      double delayed = Read(channel, write, mCurrentDelay);

      if (fadeRemaining > 0)
      {
        const double t = 1.0 - static_cast<double>(fadeRemaining) / mFadeLength;
        const double previous = Read(channel, write, mPreviousDelay);
        delayed = previous * (1.0 - t) + delayed * t;
        --fadeRemaining;
      }

      const double sample = input[frame];
      double feedbackSignal = delayed;

      if (dampingCoeff > 0.0)
      {
        dampingState += dampingCoeff * (delayed - dampingState);
        feedbackSignal = dampingState;
      }
      else
      {
        dampingState = delayed;
      }

      ring[static_cast<std::size_t>(write)] = sample + feedback * feedbackSignal;
      write = (write + 1) % mCapacity;
      output[frame] = sample * (1.0 - mix) + delayed * mix;
    }

    mDampingState[channel] = dampingState;
    mWrite = write;
    mFadeRemaining = fadeRemaining;
  }
}
} // namespace galah
