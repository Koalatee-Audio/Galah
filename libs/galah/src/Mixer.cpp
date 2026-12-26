#include "galah/Mixer.h"

#include <algorithm>
#include <cassert>
#include <string>
#include <utility>

namespace galah
{
MixerProcessor::MixerProcessor(int inputs, ChannelLayout layout)
: mInputs(std::max(inputs, 1))
, mLayout(layout)
, mTypeId("mixer" + std::to_string(mInputs))
{
}

std::vector<ParameterDesc> MixerProcessor::GetParameterDescs() const
{
  std::vector<ParameterDesc> descs;
  descs.reserve(static_cast<std::size_t>(mInputs));

  for (int input = 0; input < mInputs; ++input)
  {
    ParameterDesc desc;
    desc.id = "gain" + std::to_string(input);
    desc.name = "Gain " + std::to_string(input + 1);
    desc.description = "Level of input " + std::to_string(input + 1) + " (1.0 = 100%).";
    desc.defaultValue = 1.0;
    // Linear amplitude, shown as a percentage (1.0 = 100%).
    desc.unit = "%";
    desc.displayScale = 100.0;
    descs.push_back(std::move(desc));
  }

  return descs;
}

void MixerProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                             AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "MixerProcessor needs its parameter values");

  const int channels = ChannelCount(mLayout);

  for (int channel = 0; channel < channels; ++channel)
  {
    Sample* output = outputs[0]->Channel(channel);

    for (int frame = 0; frame < context.numFrames; ++frame)
      output[frame] = 0.0;

    for (int input = 0; input < mInputs; ++input)
    {
      const double gain = mParameters[input].load(std::memory_order_relaxed);
      const Sample* source = inputs[input]->Channel(channel);

      for (int frame = 0; frame < context.numFrames; ++frame)
        output[frame] += source[frame] * gain;
    }
  }
}

void DownmixProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                               AudioBlock* const* outputs)
{
  const Sample* left = inputs[0]->Channel(0);
  const Sample* right = inputs[0]->Channel(1);
  Sample* output = outputs[0]->Channel(0);

  // Average, per the contract's downmix decision.
  for (int frame = 0; frame < context.numFrames; ++frame)
    output[frame] = 0.5 * (left[frame] + right[frame]);
}

void UpmixProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                             AudioBlock* const* outputs)
{
  const Sample* input = inputs[0]->Channel(0);

  for (int channel = 0; channel < 2; ++channel)
  {
    Sample* output = outputs[0]->Channel(channel);

    for (int frame = 0; frame < context.numFrames; ++frame)
      output[frame] = input[frame];
  }
}
} // namespace galah
