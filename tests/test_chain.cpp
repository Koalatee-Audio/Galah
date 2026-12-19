#include "galah/Chain.h"
#include "galah/GainProcessor.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <memory>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
galah::NodeDesc Node(const char* type, std::vector<galah::ParameterValue> parameters = {})
{
  galah::NodeDesc node;
  node.typeId = type;
  node.parameters = std::move(parameters);
  return node;
}

galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("gain",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::GainProcessor>(galah::ChannelLayout::Mono); });
  registry.Register("mixer2", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(2); });
  return registry;
}

std::vector<double> RunMono(galah::RuntimeGraph& graph, const std::vector<double>& input)
{
  const int frames = static_cast<int>(input.size());
  std::vector<double> inputCopy = input;
  double* inputChannels[1] = {inputCopy.data()};
  galah::AudioBlock inputBlock{inputChannels, 1, frames};
  galah::AudioBlock* inputPointers[1] = {&inputBlock};

  std::vector<double> output(input.size(), 0.0);
  double* outputChannels[1] = {output.data()};
  galah::AudioBlock outputBlock{outputChannels, 1, frames};
  galah::AudioBlock* outputPointers[1] = {&outputBlock};

  graph.Process(galah::ProcessContext{frames}, inputPointers, outputPointers);
  return output;
}
} // namespace

void RunChainChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // A mono chain wires each node to the next and exposes the ends.
  {
    const galah::GraphDesc desc =
      galah::MakeLinearChain({Node("gain", {{"gain", 0.5}}), Node("gain", {{"gain", 0.5}})});
    CHECK_EQ(desc.nodes.size(), 2u);
    CHECK_EQ(desc.wires.size(), 1u);
    CHECK_EQ(desc.inputs.size(), 1u);
    CHECK_EQ(desc.outputs.size(), 1u);

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    result.graph->Prepare({48000.0, 8});
    const std::vector<double> output = RunMono(*result.graph, {2.0, 4.0});
    CHECK_EQ(output[0], 0.5);
    CHECK_EQ(output[1], 1.0);
  }

  // Extra inputs of a later node stay unconnected and read as silence.
  {
    const galah::GraphDesc desc =
      galah::MakeLinearChain({Node("gain", {{"gain", 2.0}}), Node("mixer2", {{"gain0", 1.0}, {"gain1", 1.0}})});

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    result.graph->Prepare({48000.0, 8});
    const std::vector<double> output = RunMono(*result.graph, {1.0, -2.0});
    CHECK_EQ(output[0], 2.0);
    CHECK_EQ(output[1], -4.0);
  }

  // A chain wider than a node's port count fails to compile.
  {
    const galah::GraphDesc desc =
      galah::MakeLinearChain({Node("gain", {{"gain", 1.0}}), Node("gain", {{"gain", 1.0}})}, 2);
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
  }

  // An empty chain is an empty graph.
  {
    const galah::GraphDesc desc = galah::MakeLinearChain({});
    CHECK(desc.nodes.empty());
    CHECK(desc.inputs.empty());
    CHECK(desc.outputs.empty());

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());
    CHECK_EQ(result.graph->NumInputPorts(), 0);
    CHECK_EQ(result.graph->NumOutputPorts(), 0);
  }
}
