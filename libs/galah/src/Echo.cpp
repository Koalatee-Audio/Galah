#include "galah/Echo.h"

#include <algorithm>
#include <cassert>

namespace galah
{
namespace
{
// Long enough to hide a jump, short enough to feel immediate.
constexpr double kCrossfadeSeconds = 0.03;
constexpr double kMaxFeedback = 0.95;
} // namespace

EchoProcessor::EchoProcessor(int maxDelayMs) : mMaxDelayMs(std::max(maxDelayMs, 1)) {}

std::vector<ParameterDesc> EchoProcessor::GetParameterDescs() const
{
  return {
    {"time", "Time", 0.0, static_cast<double>(mMaxDelayMs), 60.0, "ms"},
    {"feedback", "Feedback", 0.0, kMaxFeedback, 0.2, "%", ParameterFlags::None, {}, 100.0},
    {"mix", "Mix", 0.0, 1.0, 0.5, "%", ParameterFlags::None, {}, 100.0},
  };
}

double EchoProcessor::TargetDelay() const
{
  const double time = mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed)
                                             : 0.0;
  const double samples = time * 0.001 * mSampleRate;
  return std::clamp(samples, 1.0, static_cast<double>(mCapacity) - 2.0);
}

void EchoProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "EchoProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mCapacity = static_cast<int>(mMaxDelayMs * 0.001 * setup.sampleRate) + 2;
  mRing.assign(static_cast<std::size_t>(mCapacity), 0.0);
  mFadeLength = std::max(1, static_cast<int>(kCrossfadeSeconds * setup.sampleRate));
  mWrite = 0;
  mFadeRemaining = 0;
  mCurrentDelay = TargetDelay();
  mPreviousDelay = mCurrentDelay;
  Reset();
}

void EchoProcessor::Reset()
{
  std::fill(mRing.begin(), mRing.end(), 0.0);
  mWrite = 0;
  mFadeRemaining = 0;
}

double EchoProcessor::Read(double delaySamples) const
{
  double position = static_cast<double>(mWrite) - delaySamples;

  while (position < 0.0)
    position += mCapacity;

  const int base = static_cast<int>(position);
  const double fraction = position - static_cast<double>(base);
  const int next = (base + 1) % mCapacity;
  return mRing[static_cast<std::size_t>(base)] * (1.0 - fraction) +
         mRing[static_cast<std::size_t>(next)] * fraction;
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

  const Sample* input = inputs[0]->Channel(0);
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    double delayed = Read(mCurrentDelay);

    if (mFadeRemaining > 0)
    {
      const double t = 1.0 - static_cast<double>(mFadeRemaining) / mFadeLength;
      const double previous = Read(mPreviousDelay);
      delayed = previous * (1.0 - t) + delayed * t;
      --mFadeRemaining;
    }

    const double sample = input[frame];
    mRing[static_cast<std::size_t>(mWrite)] = sample + feedback * delayed;
    mWrite = (mWrite + 1) % mCapacity;
    output[frame] = sample * (1.0 - mix) + delayed * mix;
  }
}
} // namespace galah
