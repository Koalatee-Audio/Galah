#include "galah/Delay.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>

namespace galah
{
void DelayProcessorBase::Prepare(const ProcessSetup& setup)
{
  assert(mParameters != nullptr && "DelayProcessor needs its parameter values");

  mSampleRate = setup.sampleRate;
  mMaxDelay = std::max(0, MaxDelaySamples(mSampleRate));
  mDelay = std::clamp(
    DelaySamples(mParameters[0].load(std::memory_order_relaxed), mSampleRate), 0, mMaxDelay);
  // The ring must hold the whole delay plus one block so a block never
  // overwrites samples it has not read yet.
  mCapacity = mMaxDelay + setup.maxBlockSize;
  mRing.assign(static_cast<std::size_t>(mCapacity) * static_cast<std::size_t>(ChannelCount(mLayout)),
                0.0);
  mWrite = 0;
}

int DelayProcessorBase::FeedbackBreakSamples() const
{
  if (mParameters == nullptr)
    return 0;

  const double value = mParameters[0].load(std::memory_order_relaxed);

  if (mSampleRate > 0.0)
    return std::clamp(DelaySamples(value, mSampleRate), 0, mMaxDelay);

  // Compile asks this before Prepare, when the sample rate is unknown. The
  // exact break needs the rate, but a non-zero delay breaks a cycle at any
  // practical rate, so answer structurally instead of reporting zero.
  return value > 0.0 ? 1 : 0;
}

void DelayProcessorBase::Reset()
{
  std::fill(mRing.begin(), mRing.end(), 0.0);
  mWrite = 0;
}

void DelayProcessorBase::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                 AudioBlock* const* outputs)
{
  const int channels = ChannelCount(mLayout);
  const int startWrite = mWrite;

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* input = inputs[0]->Channel(channel);
    Sample* output = outputs[0]->Channel(channel);
    Sample* ring = mRing.data() + static_cast<std::size_t>(channel) * mCapacity;
    int write = startWrite;

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      ring[static_cast<std::size_t>(write)] = input[frame];

      int read = write - mDelay;

      if (read < 0)
        read += mCapacity;

      output[frame] = ring[static_cast<std::size_t>(read)];
      write = (write + 1 == mCapacity) ? 0 : write + 1;
    }

    mWrite = write;
  }
}

SampleDelayProcessor::SampleDelayProcessor(int maxDelaySamples, ChannelLayout layout)
: DelayProcessorBase(layout)
, mMaxDelaySamples(std::max(maxDelaySamples, 0))
{
}

std::vector<ParameterDesc> SampleDelayProcessor::GetParameterDescs() const
{
  ParameterDesc delay;
  delay.id = "delay";
  delay.name = "Delay";
  delay.description =
    "How many samples the signal is delayed. This is also added to the path's latency.";
  delay.minValue = 0.0;
  delay.maxValue = static_cast<double>(mMaxDelaySamples);
  delay.defaultValue = 0.0;
  delay.unit = "samples";
  delay.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  return {delay};
}

MillisecondDelayProcessor::MillisecondDelayProcessor(int maxDelayMs, ChannelLayout layout)
: DelayProcessorBase(layout)
, mMaxDelayMs(std::max(maxDelayMs, 0))
{
}

std::vector<ParameterDesc> MillisecondDelayProcessor::GetParameterDescs() const
{
  ParameterDesc delay;
  delay.id = "delay";
  delay.name = "Delay";
  delay.description =
    "How long the signal is delayed, in milliseconds at the project sample rate. Also added to "
    "the path's latency.";
  delay.minValue = 0.0;
  delay.maxValue = static_cast<double>(mMaxDelayMs);
  delay.defaultValue = 0.0;
  delay.unit = "ms";
  delay.flags = ParameterFlags::RequiresPrepare;
  return {delay};
}

int MillisecondDelayProcessor::MaxDelaySamples(double sampleRate) const
{
  return static_cast<int>(static_cast<double>(mMaxDelayMs) * sampleRate / 1000.0);
}

int MillisecondDelayProcessor::DelaySamples(double value, double sampleRate) const
{
  return static_cast<int>(std::lround(value * sampleRate / 1000.0));
}
} // namespace galah
