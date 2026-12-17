#include "galah/GainProcessor.h"

#include <cassert>
#include <limits>
#include <vector>

namespace galah
{
std::vector<ParameterDesc> GainProcessor::GetParameterDescs() const
{
  return {{"gain", "Gain", -std::numeric_limits<double>::infinity(),
           std::numeric_limits<double>::infinity(), 1.0, ""}};
}

void GainProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                            AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "GainProcessor needs its parameter value");

  const double gain = mParameters[0].load(std::memory_order_relaxed);
  const Sample* input = inputs[0]->Channel(0);
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
    output[frame] = input[frame] * gain;
}
} // namespace galah
