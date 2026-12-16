#include "galah/GainProcessor.h"

namespace galah
{
void GainProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                            AudioBlock* const* outputs)
{
  const double gain = mGain.load(std::memory_order_relaxed);
  const Sample* input = inputs[0]->Channel(0);
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
    output[frame] = input[frame] * gain;
}
} // namespace galah
