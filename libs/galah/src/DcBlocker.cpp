#include "galah/DcBlocker.h"

#include <cassert>
#include <cmath>
#include <limits>

namespace galah
{
namespace
{
constexpr double kTwoPi = 6.28318530717958647692;
} // namespace

DcBlockerProcessor::DcBlockerProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> DcBlockerProcessor::GetParameterDescs() const
{
  // A corner above zero: at 0 Hz the pole sits exactly on the unit circle and
  // a DC input would drift instead of settling.
  ParameterDesc frequency;
  frequency.id = "frequency";
  frequency.name = "Frequency";
  frequency.description = "The corner below which DC and very low frequencies are removed.";
  frequency.minValue = 0.1;
  frequency.maxValue = std::numeric_limits<double>::infinity();
  frequency.defaultValue = 10.0;
  frequency.unit = "Hz";
  return {frequency};
}

void DcBlockerProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "DcBlockerProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  Reset();
}

void DcBlockerProcessor::Reset()
{
  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    mPreviousInput[channel] = 0.0;
    mPreviousOutput[channel] = 0.0;
  }
}

void DcBlockerProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                 AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "DcBlockerProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "DcBlockerProcessor needs its parameter value");

  const double frequency = mParameters[0].load(std::memory_order_relaxed);
  const double pole = std::exp(-kTwoPi * frequency / mSampleRate);

  const int channels = ChannelCount(mLayout);

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* input = inputs[0]->Channel(channel);
    Sample* output = outputs[0]->Channel(channel);
    double previousInput = mPreviousInput[channel];
    double previousOutput = mPreviousOutput[channel];

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      const double sample = input[frame];
      const double blocked = sample - previousInput + pole * previousOutput;
      previousInput = sample;
      previousOutput = blocked;
      output[frame] = blocked;
    }

    mPreviousInput[channel] = previousInput;
    mPreviousOutput[channel] = previousOutput;
  }
}
} // namespace galah
