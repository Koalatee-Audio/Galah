#include "galah/Meter.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "test_harness.h"

namespace
{
galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("meter", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MeterProcessor>(); });
  return registry;
}

int FindParam(const galah::RuntimeGraph& graph, const char* path)
{
  const std::vector<galah::ParameterInfo>& parameters = graph.GetParameters();

  for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
  {
    if (parameters[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

void Process(galah::RuntimeGraph& graph, const std::vector<std::vector<double>>& input,
             std::vector<std::vector<double>>& output)
{
  const int frames = static_cast<int>(input.front().size());
  std::vector<std::vector<double>> inputCopy = input;
  std::vector<std::vector<double>> result(input.size(), std::vector<double>(input.front().size()));
  std::vector<double*> inputChannels;
  std::vector<double*> outputChannels;

  for (int channel = 0; channel < static_cast<int>(input.size()); ++channel)
  {
    inputChannels.push_back(inputCopy[static_cast<std::size_t>(channel)].data());
    outputChannels.push_back(result[static_cast<std::size_t>(channel)].data());
  }

  // One external stereo input port and one stereo output port.
  galah::AudioBlock inputBlock{inputChannels.data(), static_cast<int>(input.size()), frames};
  galah::AudioBlock outputBlock{outputChannels.data(), static_cast<int>(input.size()), frames};
  galah::AudioBlock* inputPointers[1] = {&inputBlock};
  galah::AudioBlock* outputPointers[1] = {&outputBlock};

  graph.Process(galah::ProcessContext{frames}, inputPointers, outputPointers);
  output = std::move(result);
}
} // namespace

void RunMeterChecks()
{
  // The tap is transparent and publishes per-channel peaks.
  {
    galah::MeterProcessor meter(2);
    galah::ParameterStore store;
    store.Resize(3);
    store.Set(2, 2.0);
    meter.SetParameterValues(store.Data(0));
    meter.SetOutputParameterValues(store.Data(0));
    meter.Prepare({48000.0, 64});

    std::vector<double> left = {0.5, -0.25, 0.1};
    std::vector<double> right = {0.05, -0.2, 0.0};
    std::vector<double> leftOut(3, 0.0);
    std::vector<double> rightOut(3, 0.0);
    double* inChannels[2] = {left.data(), right.data()};
    double* outChannels[2] = {leftOut.data(), rightOut.data()};
    galah::AudioBlock inputBlock{inChannels, 2, 3};
    galah::AudioBlock outputBlock{outChannels, 2, 3};
    galah::AudioBlock* inputs[1] = {&inputBlock};
    galah::AudioBlock* outputs[1] = {&outputBlock};

    meter.Process({3}, inputs, outputs);
    CHECK_NEAR(leftOut[1], -0.25, 1e-12);
    CHECK_NEAR(rightOut[1], -0.2, 1e-12);
    CHECK_NEAR(store.Get(0), 0.5, 1e-12);
    CHECK_NEAR(store.Get(1), 0.2, 1e-12);

    // Silence: the held peaks fall but do not jump to zero.
    std::fill(left.begin(), left.end(), 0.0);
    std::fill(right.begin(), right.end(), 0.0);
    meter.Process({3}, inputs, outputs);
    CHECK(store.Get(0) < 0.5);
    CHECK(store.Get(0) > 0.0);
    CHECK(store.Get(1) < 0.2);
    CHECK(store.Get(1) > 0.0);
  }

  // A mono node fills both level parameters with the same peak.
  {
    galah::MeterProcessor meter(1);
    galah::ParameterStore store;
    store.Resize(3);
    meter.SetParameterValues(store.Data(0));
    meter.SetOutputParameterValues(store.Data(0));
    meter.Prepare({48000.0, 64});

    std::vector<double> input = {0.1, -0.4, 0.2};
    std::vector<double> output(3, 0.0);
    double* inChannels[1] = {input.data()};
    double* outChannels[1] = {output.data()};
    galah::AudioBlock inputBlock{inChannels, 1, 3};
    galah::AudioBlock outputBlock{outChannels, 1, 3};
    galah::AudioBlock* inputs[1] = {&inputBlock};
    galah::AudioBlock* outputs[1] = {&outputBlock};

    meter.Process({3}, inputs, outputs);
    CHECK_NEAR(store.Get(0), 0.4, 1e-12);
    CHECK_NEAR(store.Get(1), 0.4, 1e-12);
  }

  // In a graph the level entries join the flattened namespace flagged Output,
  // and the external input layout gives the meter its stereo layout.
  {
    galah::GraphDesc desc;
    galah::NodeDesc node;
    node.typeId = "meter";
    desc.nodes = {node};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 64});

    const int levelL = FindParam(graph, "n0/levelL");
    const int levelR = FindParam(graph, "n0/levelR");
    CHECK(levelL >= 0);
    CHECK(levelR >= 0);

    if (levelL < 0 || levelR < 0)
      return;

    CHECK(galah::HasFlag(graph.GetParameters()[static_cast<std::size_t>(levelL)].desc.flags,
                         galah::ParameterFlags::Output));

    std::vector<std::vector<double>> input = {{0.3, -0.6}, {0.1, 0.2}};
    std::vector<std::vector<double>> output;
    Process(graph, input, output);
    CHECK_NEAR(graph.GetParameter(levelL), 0.6, 1e-12);
    CHECK_NEAR(graph.GetParameter(levelR), 0.2, 1e-12);
    CHECK_NEAR(output[0][1], -0.6, 1e-12);
    CHECK_NEAR(output[1][1], 0.2, 1e-12);
  }
}
