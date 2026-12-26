#include "galah/Gain.h"

#include <cassert>
#include <cmath>
#include <limits>
#include <vector>

#include "galah/Channels.h"

namespace galah
{
namespace
{
// Long enough to remove a click, short enough to feel immediate.
constexpr double kSmoothingMs = 10.0;
} // namespace

GainProcessorBase::GainProcessorBase(ChannelLayout layout) : mLayout(layout) {}

void GainProcessorBase::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "GainProcessorBase needs a sample rate from the project");
  mSmoother.Prepare(static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));

  // Start settled so a freshly prepared graph renders its parameter values
  // exactly.
  mSmoother.Reset(mParameters != nullptr ? ToAmplitude(mParameters[0].load(std::memory_order_relaxed))
                                        : 1.0);
}

void GainProcessorBase::Reset()
{
  mSmoother.Reset(mParameters != nullptr
                    ? ToAmplitude(mParameters[0].load(std::memory_order_relaxed))
                    : mSmoother.Target());
}

void GainProcessorBase::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "GainProcessorBase needs its parameter value");

  mSmoother.SetTarget(ToAmplitude(mParameters[0].load(std::memory_order_relaxed)));

  const int channels = ChannelCount(mLayout);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double gain = mSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
      outputs[0]->channels[channel][frame] = inputs[0]->channels[channel][frame] * gain;
  }
}

std::vector<ParameterDesc> LinearGainProcessor::GetParameterDescs() const
{
  // Linear amplitude, shown as a percentage (1.0 = 100%) so it cannot be
  // mistaken for decibels.
  ParameterDesc gain;
  gain.id = "gain";
  gain.name = "Gain";
  gain.description = "Volume as a factor: 1.0 leaves the signal unchanged, 0.5 halves it.";
  gain.minValue = -std::numeric_limits<double>::infinity();
  gain.maxValue = std::numeric_limits<double>::infinity();
  gain.defaultValue = 1.0;
  gain.unit = "%";
  gain.displayScale = 100.0;
  return {gain};
}

std::vector<ParameterDesc> DecibelGainProcessor::GetParameterDescs() const
{
  ParameterDesc gain;
  gain.id = "gain";
  gain.name = "Gain";
  gain.description = "Volume in decibels: 0 dB is unchanged, +6 dB doubles, -6 dB halves.";
  gain.minValue = -std::numeric_limits<double>::infinity();
  gain.maxValue = std::numeric_limits<double>::infinity();
  gain.defaultValue = 0.0;
  gain.unit = "dB";
  return {gain};
}

double DecibelGainProcessor::ToAmplitude(double value) const
{
  return std::pow(10.0, value / 20.0);
}
} // namespace galah
