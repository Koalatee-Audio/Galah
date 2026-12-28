#include "galah/Delay.h"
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
  registry.Register("delay16", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SampleDelayProcessor>(16); });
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

void RunDelayChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  galah::GraphDesc desc;
  desc.nodes = {Node("delay16", {{"delay", 3.0}})};
  desc.inputs = {{0, 0}};
  desc.outputs = {{0, 0}};

  const galah::CompileResult result = galah::Compile(desc, registry);
  CHECK(result.Succeeded());

  if (!result.graph)
    return;

  galah::RuntimeGraph& graph = *result.graph;
  graph.Prepare({48000.0, 8});
  CHECK_EQ(graph.LatencySamples(), 3);

  // The delay shifts the signal and keeps state across blocks.
  const std::vector<double> first = RunMono(graph, {1, 2, 3, 4, 5, 6, 7, 8});
  const std::vector<double> expectedFirst = {0, 0, 0, 1, 2, 3, 4, 5};

  for (std::size_t index = 0; index < first.size(); ++index)
    CHECK_EQ(first[index], expectedFirst[index]);

  const std::vector<double> second = RunMono(graph, {9, 10, 11, 12});
  const std::vector<double> expectedSecond = {6, 7, 8, 9};

  for (std::size_t index = 0; index < second.size(); ++index)
    CHECK_EQ(second[index], expectedSecond[index]);

  // A zero delay is a pass-through with no reported latency.
  graph.SetParameter(0, 0.0);
  graph.Prepare({48000.0, 8});
  CHECK_EQ(graph.LatencySamples(), 0);

  const std::vector<double> through = RunMono(graph, {1, -2, 3});
  CHECK_EQ(through[0], 1.0);
  CHECK_EQ(through[1], -2.0);
  CHECK_EQ(through[2], 3.0);

  // Values above the construction maximum are clamped.
  graph.SetParameter(0, 1000.0);
  graph.Prepare({48000.0, 8});
  CHECK_EQ(graph.LatencySamples(), 16);

  // A delay can break a feedback cycle only while its delay is non-zero.
  {
    galah::SampleDelayProcessor delay(16);
    galah::ParameterStore store;
    store.Resize(1);
    store.Set(0, 4.0);
    delay.SetParameterValues(store.Data(0));
    delay.Prepare({48000.0, 8});
    CHECK_EQ(delay.FeedbackBreakSamples(), 4);
    store.Set(0, 0.0);
    CHECK_EQ(delay.FeedbackBreakSamples(), 0);
  }

  // The millisecond delay answers structurally before Prepare (compile time,
  // no sample rate yet) and exactly afterwards.
  {
    galah::MillisecondDelayProcessor delay(4000);
    galah::ParameterStore store;
    store.Resize(1);
    store.Set(0, 250.0);
    delay.SetParameterValues(store.Data(0));
    CHECK(delay.FeedbackBreakSamples() > 0);
    delay.Prepare({48000.0, 8});
    CHECK_EQ(delay.FeedbackBreakSamples(), 12000);
  }

  // The millisecond variant converts through the project sample rate: 10 ms
  // is 480 samples at 48 kHz and 960 at 96 kHz.
  {
    galah::ProcessorRegistry msRegistry;
    msRegistry.Register("delay_ms", [](const galah::NodeDesc&)
                        { return std::make_unique<galah::MillisecondDelayProcessor>(4000); });

    galah::GraphDesc msDesc;
    msDesc.nodes = {Node("delay_ms", {{"delay", 10.0}})};
    msDesc.inputs = {{0, 0}};
    msDesc.outputs = {{0, 0}};

    const galah::CompileResult msResult = galah::Compile(msDesc, msRegistry);
    CHECK(msResult.Succeeded());

    if (msResult.graph)
    {
      msResult.graph->Prepare({48000.0, 8});
      CHECK_EQ(msResult.graph->LatencySamples(), 480);
      msResult.graph->Prepare({96000.0, 8});
      CHECK_EQ(msResult.graph->LatencySamples(), 960);
    }
  }
}
