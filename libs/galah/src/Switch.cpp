#include "galah/Switch.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>

namespace galah
{
namespace
{
int ClampPorts(int count)
{
  return std::clamp(count, 2, kMaxSwitchPorts);
}

int PortsFromNode(const NodeDesc& node, const char* id)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == id)
      return ClampPorts(static_cast<int>(std::lround(value.value)));
  }

  return 2;
}

ParameterDesc SelectDesc(const char* countParameter)
{
  ParameterDesc select;
  select.id = "select";
  select.name = "Select";
  select.description = "Which path is open; the others are silenced.";
  select.minValue = 0.0;
  // The full range; the node's port count narrows it for editors and the
  // processor clamps at runtime.
  select.maxValue = static_cast<double>(kMaxSwitchPorts - 1);
  select.defaultValue = 0.0;
  select.flags = ParameterFlags::Stepped;
  select.countParameter = countParameter;

  for (int index = 0; index < kMaxSwitchPorts; ++index)
    select.valueLabels.push_back(std::string(1, static_cast<char>('A' + index)));

  return select;
}

ParameterDesc PortCountDesc(const char* id, const char* name, int count)
{
  ParameterDesc desc;
  desc.id = id;
  desc.name = name;
  desc.description = std::string("How many ") +
                     (std::string(id) == "outputs" ? "outputs" : "inputs") +
                     " the node has; changing it shapes the graph.";
  desc.minValue = 2.0;
  desc.maxValue = static_cast<double>(kMaxSwitchPorts);
  desc.defaultValue = static_cast<double>(count);
  // The port count shapes the graph, so a change needs a rebuild.
  desc.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  return desc;
}

int SelectIndex(const std::atomic<double>* parameters, int count)
{
  return std::clamp(
    static_cast<int>(std::lround(parameters[0].load(std::memory_order_relaxed))), 0, count - 1);
}

std::string_view PortLetter(int port)
{
  static constexpr std::string_view kLetters[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
  return port >= 0 && port < kMaxSwitchPorts ? kLetters[port] : std::string_view{};
}
} // namespace

SwitchProcessor::SwitchProcessor(int outputs) : mOutputs(ClampPorts(outputs)) {}

RouterProcessor::RouterProcessor(int inputs) : mInputs(ClampPorts(inputs)) {}

int SwitchOutputsFromNode(const NodeDesc& node)
{
  return PortsFromNode(node, "outputs");
}

int RouterInputsFromNode(const NodeDesc& node)
{
  return PortsFromNode(node, "inputs");
}

std::vector<ParameterDesc> SwitchProcessor::GetParameterDescs() const
{
  return {SelectDesc("outputs"), PortCountDesc("outputs", "Outputs", mOutputs)};
}

std::vector<ParameterDesc> RouterProcessor::GetParameterDescs() const
{
  return {SelectDesc("inputs"), PortCountDesc("inputs", "Inputs", mInputs)};
}

std::string_view SwitchProcessor::OutputPortName(int port) const
{
  return PortLetter(port);
}

std::string_view RouterProcessor::InputPortName(int port) const
{
  return PortLetter(port);
}

void SwitchProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "SwitchProcessor needs its parameter value");

  const int selected = SelectIndex(mParameters, mOutputs);
  const Sample* input = inputs[0]->Channel(0);

  for (int port = 0; port < mOutputs; ++port)
  {
    Sample* output = outputs[port]->Channel(0);

    if (port == selected)
      std::copy(input, input + context.numFrames, output);
    else
      std::fill(output, output + context.numFrames, 0.0);
  }
}

void RouterProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "RouterProcessor needs its parameter value");

  const Sample* source = inputs[SelectIndex(mParameters, mInputs)]->Channel(0);
  Sample* output = outputs[0]->Channel(0);
  std::copy(source, source + context.numFrames, output);
}
} // namespace galah
