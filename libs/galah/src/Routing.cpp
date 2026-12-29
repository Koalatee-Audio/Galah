#include "galah/Routing.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace galah
{
namespace
{
constexpr double kSmoothingMs = 10.0;
constexpr double kQuarterPi = 0.78539816339744830962;
} // namespace

void StereoSplitProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                   AudioBlock* const* outputs)
{
  const Sample* left = inputs[0]->Channel(0);
  const Sample* right = inputs[0]->Channel(1);
  Sample* leftOut = outputs[0]->Channel(0);
  Sample* rightOut = outputs[1]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    leftOut[frame] = left[frame];
    rightOut[frame] = right[frame];
  }
}

void StereoMergeProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                   AudioBlock* const* outputs)
{
  const Sample* left = inputs[0]->Channel(0);
  const Sample* right = inputs[1]->Channel(0);
  Sample* leftOut = outputs[0]->Channel(0);
  Sample* rightOut = outputs[0]->Channel(1);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    leftOut[frame] = left[frame];
    rightOut[frame] = right[frame];
  }
}

std::vector<ParameterDesc> PanProcessor::GetParameterDescs() const
{
  ParameterDesc pan;
  pan.id = "pan";
  pan.name = "Pan";
  pan.description =
    "Places a mono signal in the stereo field: -1 is hard left, 0 is centre, +1 is hard "
    "right. Uses an equal-power law, so centre is about -3 dB on both sides.";
  pan.minValue = -1.0;
  pan.maxValue = 1.0;
  pan.defaultValue = 0.0;
  return {pan};
}

double PanProcessor::PanValue() const
{
  return std::clamp(mParameters != nullptr ? mParameters[0].load(std::memory_order_relaxed) : 0.0,
                    -1.0, 1.0);
}

void PanProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "PanProcessor needs a sample rate from the project");
  mSmoother.Prepare(static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));
  mSmoother.Reset(PanValue());
}

void PanProcessor::Reset()
{
  mSmoother.Reset(PanValue());
}

void PanProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "PanProcessor needs its parameter value");

  mSmoother.SetTarget(PanValue());

  const Sample* input = inputs[0]->Channel(0);
  Sample* leftOut = outputs[0]->Channel(0);
  Sample* rightOut = outputs[0]->Channel(1);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double pan = mSmoother.Next();
    const double angle = (pan + 1.0) * kQuarterPi;
    const Sample sample = input[frame];
    leftOut[frame] = sample * static_cast<Sample>(std::cos(angle));
    rightOut[frame] = sample * static_cast<Sample>(std::sin(angle));
  }
}
} // namespace galah
