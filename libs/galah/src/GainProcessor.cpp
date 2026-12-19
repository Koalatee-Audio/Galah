#include "galah/GainProcessor.h"

#include <cassert>
#include <limits>
#include <vector>

namespace galah
{
namespace
{
// Long enough to remove a click, short enough to feel immediate.
constexpr double kSmoothingMs = 10.0;
} // namespace

GainProcessor::GainProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> GainProcessor::GetParameterDescs() const
{
  // Linear amplitude, shown as a percentage (1.0 = 100%) so it cannot be
  // mistaken for decibels.
  ParameterDesc gain;
  gain.id = "gain";
  gain.name = "Gain";
  gain.minValue = -std::numeric_limits<double>::infinity();
  gain.maxValue = std::numeric_limits<double>::infinity();
  gain.defaultValue = 1.0;
  gain.unit = "%";
  gain.displayScale = 100.0;
  return {gain};
}

void GainProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "GainProcessor needs a sample rate from the project");
  mSmoother.Prepare(static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));

  // Start settled so a freshly prepared graph renders its parameter values
  // exactly.
  mSmoother.Reset(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed) : 1.0);
}

void GainProcessor::Reset()
{
  mSmoother.Reset(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed)
                                         : mSmoother.Target());
}

void GainProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                            AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "GainProcessor needs its parameter value");

  mSmoother.SetTarget(mParameters[0].load(std::memory_order_relaxed));

  const int channels = ChannelCount(mLayout);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double gain = mSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
      outputs[0]->channels[channel][frame] = inputs[0]->channels[channel][frame] * gain;
  }
}
} // namespace galah
