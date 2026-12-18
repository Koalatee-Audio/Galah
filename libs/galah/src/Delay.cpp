#include "galah/Delay.h"

#include <algorithm>
#include <cassert>
#include <cstddef>

namespace galah
{
DelayProcessor::DelayProcessor(int maxDelaySamples)
: mMaxDelay(std::max(maxDelaySamples, 0))
{
}

std::vector<ParameterDesc> DelayProcessor::GetParameterDescs() const
{
  return {{"delay", "Delay", 0.0, static_cast<double>(mMaxDelay), 0.0, "samples",
           ParameterFlags::Stepped}};
}

int DelayProcessor::FeedbackBreakSamples() const
{
  if (mParameters == nullptr)
    return 0;

  return std::clamp(static_cast<int>(mParameters[0].load(std::memory_order_relaxed)), 0,
                    mMaxDelay);
}

void DelayProcessor::Prepare(const ProcessSetup& setup)
{
  assert(mParameters != nullptr && "DelayProcessor needs its parameter values");

  mDelay = std::clamp(static_cast<int>(mParameters[0].load(std::memory_order_relaxed)), 0,
                      mMaxDelay);
  // The ring must hold the whole delay plus one block so a block never
  // overwrites samples it has not read yet.
  mCapacity = mMaxDelay + setup.maxBlockSize;
  mRing.assign(static_cast<std::size_t>(mCapacity), 0.0);
  mWrite = 0;
}

void DelayProcessor::Reset()
{
  std::fill(mRing.begin(), mRing.end(), 0.0);
  mWrite = 0;
}

void DelayProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                             AudioBlock* const* outputs)
{
  const Sample* input = inputs[0]->Channel(0);
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    mRing[static_cast<std::size_t>(mWrite)] = input[frame];

    int read = mWrite - mDelay;

    if (read < 0)
      read += mCapacity;

    output[frame] = mRing[static_cast<std::size_t>(read)];
    mWrite = (mWrite + 1 == mCapacity) ? 0 : mWrite + 1;
  }
}
} // namespace galah
