#include "galah/Switch.h"

#include <cassert>

namespace galah
{
namespace
{
ParameterDesc SelectDesc()
{
  ParameterDesc select;
  select.id = "select";
  select.name = "Select";
  select.minValue = 0.0;
  select.maxValue = 1.0;
  select.defaultValue = 0.0;
  select.flags = ParameterFlags::Stepped;
  select.valueLabels = {"A", "B"};
  return select;
}

bool SelectsB(const std::atomic<double>* parameters)
{
  return parameters[0].load(std::memory_order_relaxed) >= 0.5;
}
} // namespace

std::vector<ParameterDesc> SwitchProcessor::GetParameterDescs() const
{
  return {SelectDesc()};
}

void SwitchProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "SwitchProcessor needs its parameter value");

  const bool selectB = SelectsB(mParameters);
  const Sample* input = inputs[0]->Channel(0);
  Sample* a = outputs[0]->Channel(0);
  Sample* b = outputs[1]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double sample = input[frame];
    a[frame] = selectB ? 0.0 : sample;
    b[frame] = selectB ? sample : 0.0;
  }
}

std::vector<ParameterDesc> RouterProcessor::GetParameterDescs() const
{
  return {SelectDesc()};
}

void RouterProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "RouterProcessor needs its parameter value");

  const bool selectB = SelectsB(mParameters);
  const Sample* a = inputs[0]->Channel(0);
  const Sample* b = inputs[1]->Channel(0);
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
    output[frame] = selectB ? b[frame] : a[frame];
}
} // namespace galah
