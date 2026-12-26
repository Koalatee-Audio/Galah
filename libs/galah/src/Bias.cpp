#include "galah/Bias.h"

#include <cassert>
#include <limits>

namespace galah
{
namespace
{
// Long enough to remove a click, short enough to feel immediate.
constexpr double kSmoothingMs = 10.0;
} // namespace

BiasProcessor::BiasProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> BiasProcessor::GetParameterDescs() const
{
  ParameterDesc bias;
  bias.id = "bias";
  bias.name = "Bias";
  bias.description =
    "DC offset added before a nonlinearity: shifts where the curve clips, making the distortion asymmetric.";
  bias.minValue = -std::numeric_limits<double>::infinity();
  bias.maxValue = std::numeric_limits<double>::infinity();
  bias.defaultValue = 0.0;
  return {bias};
}

void BiasProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "BiasProcessor needs a sample rate from the project");
  mSmoother.Prepare(static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));
  mSmoother.Reset(mParameters != nullptr
                    ? mParameters[0].load(std::memory_order_relaxed)
                    : 0.0);
}

void BiasProcessor::Reset()
{
  mSmoother.Reset(mParameters != nullptr
                    ? mParameters[0].load(std::memory_order_relaxed)
                    : mSmoother.Target());
}

void BiasProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                            AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "BiasProcessor needs its parameter value");

  mSmoother.SetTarget(mParameters[0].load(std::memory_order_relaxed));

  const int channels = ChannelCount(mLayout);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const Sample offset = mSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
      outputs[0]->Channel(channel)[frame] = inputs[0]->Channel(channel)[frame] + offset;
  }
}
} // namespace galah
