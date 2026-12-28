#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <memory>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
using PortData = std::vector<std::vector<double>>; // channels x frames.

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
                    [](const galah::NodeDesc&) { return std::make_unique<galah::LinearGainProcessor>(galah::ChannelLayout::Mono); });
  registry.Register("mixer2", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(2); });
  registry.Register("downmix",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::DownmixProcessor>(); });
  registry.Register("upmix",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::UpmixProcessor>(); });
  registry.Register("stereo.gain",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::LinearGainProcessor>(galah::ChannelLayout::Stereo); });
  return registry;
}

/** Runs one block and returns one port of channel data per output port. */
std::vector<PortData> RunGraph(galah::RuntimeGraph& graph, std::vector<PortData> inputs, int frames)
{
  const int inPorts = graph.NumInputPorts();
  const int outPorts = graph.NumOutputPorts();

  std::vector<std::vector<double*>> inputChannels(static_cast<std::size_t>(inPorts));
  std::vector<galah::AudioBlock> inputBlocks(static_cast<std::size_t>(inPorts));
  std::vector<galah::AudioBlock*> inputPointers(static_cast<std::size_t>(inPorts));

  for (int port = 0; port < inPorts; ++port)
  {
    for (std::vector<double>& channel : inputs[static_cast<std::size_t>(port)])
      inputChannels[static_cast<std::size_t>(port)].push_back(channel.data());

    inputBlocks[static_cast<std::size_t>(port)] = {
      inputChannels[static_cast<std::size_t>(port)].data(),
      static_cast<int>(inputChannels[static_cast<std::size_t>(port)].size()), frames};
    inputPointers[static_cast<std::size_t>(port)] = &inputBlocks[static_cast<std::size_t>(port)];
  }

  std::vector<PortData> outputData(static_cast<std::size_t>(outPorts));
  std::vector<std::vector<double*>> outputChannels(static_cast<std::size_t>(outPorts));
  std::vector<galah::AudioBlock> outputBlocks(static_cast<std::size_t>(outPorts));
  std::vector<galah::AudioBlock*> outputPointers(static_cast<std::size_t>(outPorts));

  for (int port = 0; port < outPorts; ++port)
  {
    const int channels = galah::ChannelCount(graph.OutputLayout(port));
    outputData[static_cast<std::size_t>(port)].assign(static_cast<std::size_t>(channels),
                                                     std::vector<double>(static_cast<std::size_t>(frames), 0.0));

    for (int channel = 0; channel < channels; ++channel)
    {
      outputChannels[static_cast<std::size_t>(port)].push_back(
        outputData[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)].data());
    }

    outputBlocks[static_cast<std::size_t>(port)] = {
      outputChannels[static_cast<std::size_t>(port)].data(), channels, frames};
    outputPointers[static_cast<std::size_t>(port)] = &outputBlocks[static_cast<std::size_t>(port)];
  }

  graph.Process(galah::ProcessContext{frames}, inputPointers.data(), outputPointers.data());
  return outputData;
}
} // namespace

void RunMixerChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // The mixer sums its inputs with per-input gains.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", 1.0}}), Node("gain", {{"gain", 1.0}}), Node("mixer2", {{"gain0", 0.5}, {"gain1", 2.0}})};
    desc.wires = {{0, 0, 2, 0}, {1, 0, 2, 1}};
    desc.inputs = {{0, 0}, {1, 0}};
    desc.outputs = {{2, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    graph.Prepare({48000.0, 8});

    const std::vector<PortData> output =
      RunGraph(graph, {{{1.0, 2.0}}, {{3.0, 4.0}}}, 2);
    CHECK_EQ(output[0][0][0], 6.5);
    CHECK_EQ(output[0][0][1], 9.0);

    // Gain parameters are graph-owned: change them between blocks.
    graph.SetParameter(2, 1.0);
    graph.SetParameter(3, 1.0);
    const std::vector<PortData> second =
      RunGraph(graph, {{{1.0, 2.0}}, {{3.0, 4.0}}}, 2);
    CHECK_EQ(second[0][0][0], 4.0);
    CHECK_EQ(second[0][0][1], 6.0);
  }

  // The downmix averages stereo into mono, as the contract says.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("downmix")};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    graph.Prepare({48000.0, 8});
    CHECK(graph.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(graph.OutputLayout(0) == galah::ChannelLayout::Mono);

    const std::vector<PortData> output = RunGraph(graph, {{{1.0, 2.0, 3.0}, {3.0, 4.0, 5.0}}}, 3);
    CHECK_EQ(output[0][0][0], 2.0);
    CHECK_EQ(output[0][0][1], 3.0);
    CHECK_EQ(output[0][0][2], 4.0);
  }

  // The upmix duplicates mono into both channels, and gain handles stereo.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("upmix"), Node("stereo.gain", {{"gain", 0.5}})};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    graph.Prepare({48000.0, 8});
    CHECK(graph.OutputLayout(0) == galah::ChannelLayout::Stereo);

    const std::vector<PortData> output = RunGraph(graph, {{{2.0, 4.0}}}, 2);
    CHECK_EQ(output[0].size(), 2u);
    CHECK_EQ(output[0][0][0], 1.0);
    CHECK_EQ(output[0][0][1], 2.0);
    CHECK_EQ(output[0][1][0], 1.0);
    CHECK_EQ(output[0][1][1], 2.0);
  }
}
