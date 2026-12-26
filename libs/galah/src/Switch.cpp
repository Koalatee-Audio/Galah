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

int SelectFromNode(const NodeDesc& node, int outputs)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == "select")
      return std::clamp(static_cast<int>(std::lround(value.value)), 0, outputs - 1);
  }

  return 0;
}

ParameterDesc SelectDesc(const char* countParameter, bool structural)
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

  if (structural)
  {
    // The selection decides which branch of the graph is active, so it needs
    // a rebuild rather than a plain store write.
    select.flags = select.flags | ParameterFlags::RequiresPrepare;
    select.description =
      "Which output is active; the branches behind the other outputs are turned off.";
  }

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

int SelectIndex(const std::atomic<double>* parameters, int initialSelect, int count)
{
  const int selected =
    parameters != nullptr
      ? static_cast<int>(std::lround(parameters[0].load(std::memory_order_relaxed)))
      : initialSelect;
  return std::clamp(selected, 0, count - 1);
}

std::string_view PortLetter(int port)
{
  static constexpr std::string_view kLetters[] = {"A", "B", "C", "D", "E", "F", "G", "H"};
  return port >= 0 && port < kMaxSwitchPorts ? kLetters[port] : std::string_view{};
}
} // namespace

SwitchProcessor::SwitchProcessor(int outputs, bool structural, int initialSelect,
                                 ChannelLayout layout)
: mOutputs(ClampPorts(outputs))
, mStructural(structural)
, mInitialSelect(std::clamp(initialSelect, 0, mOutputs - 1))
, mLayout(layout)
{
}

RouterProcessor::RouterProcessor(int inputs, ChannelLayout layout)
: mInputs(ClampPorts(inputs))
, mLayout(layout)
{
}

int SwitchOutputsFromNode(const NodeDesc& node)
{
  return PortsFromNode(node, "outputs");
}

int SwitchSelectFromNode(const NodeDesc& node)
{
  const int outputs = SwitchOutputsFromNode(node);
  return SelectFromNode(node, outputs);
}

int RouterInputsFromNode(const NodeDesc& node)
{
  return PortsFromNode(node, "inputs");
}

int SwitchProcessor::SelectedIndex() const
{
  return SelectIndex(mParameters, mInitialSelect, mOutputs);
}

bool SwitchProcessor::StructuralActiveOutputs(std::vector<bool>& activeOutputs) const
{
  if (!mStructural)
    return false;

  activeOutputs.assign(static_cast<std::size_t>(mOutputs), false);
  activeOutputs[static_cast<std::size_t>(SelectedIndex())] = true;
  return true;
}

std::vector<ParameterDesc> SwitchProcessor::GetParameterDescs() const
{
  return {SelectDesc("outputs", mStructural), PortCountDesc("outputs", "Outputs", mOutputs)};
}

std::vector<ParameterDesc> RouterProcessor::GetParameterDescs() const
{
  return {SelectDesc("inputs", false), PortCountDesc("inputs", "Inputs", mInputs)};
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

  const int selected = SelectedIndex();
  const int channels = ChannelCount(mLayout);

  for (int port = 0; port < mOutputs; ++port)
  {
    for (int channel = 0; channel < channels; ++channel)
    {
      Sample* output = outputs[port]->Channel(channel);

      if (port == selected)
        std::copy(inputs[0]->Channel(channel),
                  inputs[0]->Channel(channel) + context.numFrames, output);
      else
        std::fill(output, output + context.numFrames, 0.0);
    }
  }
}

void RouterProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "RouterProcessor needs its parameter value");

  const int selected =
    SelectIndex(mParameters, 0, mInputs);
  const int channels = ChannelCount(mLayout);

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* source = inputs[selected]->Channel(channel);
    Sample* output = outputs[0]->Channel(channel);
    std::copy(source, source + context.numFrames, output);
  }
}
} // namespace galah
