#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

#include "test_harness.h"

namespace
{
using galah::AudioBlock;
using galah::ChannelLayout;
using galah::ProcessContext;
using galah::ProcessSetup;

// ---- Trivial processors used to exercise the runner ----

/** One mono input, one mono output. */
class MonoGain final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::vector<galah::ParameterDesc> GetParameterDescs() const override
  {
    return {{"gain", "Gain", -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(), 1.0, ""}};
  }
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    const double gain = mParameters[0].load(std::memory_order_relaxed);

    for (int frame = 0; frame < context.numFrames; ++frame)
      outputs[0]->channels[0][frame] = inputs[0]->channels[0][frame] * gain;
  }

private:
  const std::atomic<double>* mParameters = nullptr;
};

/** One mono input, one mono output, delayed by a parameterised amount. */
class MonoDelay final : public galah::Processor
{
public:
  static constexpr int kMaxDelay = 64;

  std::string_view TypeId() const override { return "test.delay"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::vector<galah::ParameterDesc> GetParameterDescs() const override
  {
    return {{"delay", "Delay", 0.0, static_cast<double>(kMaxDelay), 0.0, ""}};
  }

  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override
  {
    mDelay = static_cast<int>(std::min(mParameters[0].load(std::memory_order_relaxed),
                                      static_cast<double>(kMaxDelay)));
    mCapacity = kMaxDelay + setup.maxBlockSize;
    mRing.assign(static_cast<std::size_t>(mCapacity), 0.0);
    mWrite = 0;
  }

  int LatencySamples() const override { return mDelay; }

  int FeedbackBreakSamples() const override
  {
    if (mParameters == nullptr)
      return 0;

    return static_cast<int>(std::max(
      0.0, std::min(mParameters[0].load(std::memory_order_relaxed), static_cast<double>(kMaxDelay))));
  }

  void Reset() override
  {
    std::fill(mRing.begin(), mRing.end(), 0.0);
    mWrite = 0;
  }

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      mRing[static_cast<std::size_t>(mWrite)] = inputs[0]->channels[0][frame];
      const int read = (mWrite - mDelay + mCapacity) % mCapacity;
      outputs[0]->channels[0][frame] = mRing[static_cast<std::size_t>(read)];
      mWrite = (mWrite + 1) % mCapacity;
    }
  }

private:
  const std::atomic<double>* mParameters = nullptr;
  int mDelay = 0;
  int mCapacity = 0;
  int mWrite = 0;
  std::vector<double> mRing;
};

/** Two mono inputs summed into one mono output. */
class MonoMixer final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.mixer"; }
  int NumInputPorts() const override { return 2; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      double sum = 0.0;

      for (int port = 0; port < 2; ++port)
        sum += inputs[port]->channels[0][frame];

      outputs[0]->channels[0][frame] = sum;
    }
  }
};

/** One mono input fanned out to two mono outputs. */
class MonoSplitter final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.splitter"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 2; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    for (int port = 0; port < 2; ++port)
    {
      for (int frame = 0; frame < context.numFrames; ++frame)
        outputs[port]->channels[0][frame] = inputs[0]->channels[0][frame];
    }
  }
};

/** One stereo input, one stereo output. */
class StereoGain final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.stereo.gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  std::vector<galah::ParameterDesc> GetParameterDescs() const override
  {
    return {{"gain", "Gain", -std::numeric_limits<double>::infinity(),
             std::numeric_limits<double>::infinity(), 1.0, ""}};
  }
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    const double gain = mParameters[0].load(std::memory_order_relaxed);

    for (int channel = 0; channel < 2; ++channel)
    {
      for (int frame = 0; frame < context.numFrames; ++frame)
        outputs[0]->channels[channel][frame] = inputs[0]->channels[channel][frame] * gain;
    }
  }

private:
  const std::atomic<double>* mParameters = nullptr;
};

/** One stereo input, one mono output: averages the channels (the contract). */
class StereoDownmix final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.downmix"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override
  {
    for (int frame = 0; frame < context.numFrames; ++frame)
      outputs[0]->channels[0][frame] = 0.5 * (inputs[0]->channels[0][frame] + inputs[0]->channels[1][frame]);
  }
};

// ---- Helpers ----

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

  registry.Register("test.gain",
                    [](const galah::NodeDesc&) { return std::make_unique<MonoGain>(); });
  registry.Register("test.delay",
                    [](const galah::NodeDesc&) { return std::make_unique<MonoDelay>(); });
  registry.Register("test.mixer",
                    [](const galah::NodeDesc&) { return std::make_unique<MonoMixer>(); });
  registry.Register("test.splitter",
                    [](const galah::NodeDesc&) { return std::make_unique<MonoSplitter>(); });
  registry.Register("test.stereo.gain",
                    [](const galah::NodeDesc&) { return std::make_unique<StereoGain>(); });
  registry.Register("test.downmix",
                    [](const galah::NodeDesc&) { return std::make_unique<StereoDownmix>(); });
  return registry;
}

galah::CompileResult CompileChecked(const galah::GraphDesc& desc, const galah::ProcessorRegistry& registry)
{
  galah::CompileResult result = galah::Compile(desc, registry);
  CHECK(result.Succeeded());

  for (const galah::GraphError& error : result.errors)
    std::fprintf(stderr, "  compile error: %s\n", error.message.c_str());

  return result;
}

bool HasError(const std::vector<galah::GraphError>& errors, galah::GraphErrorCode code)
{
  for (const galah::GraphError& error : errors)
  {
    if (error.code == code)
      return true;
  }

  return false;
}

using ChannelData = std::vector<double>;
using PortData = std::vector<ChannelData>; // One entry per channel.
using GraphData = std::vector<PortData>;   // One entry per port.

/** Runs one block through a graph and returns the output port data. */
GraphData RunGraph(galah::RuntimeGraph& graph, GraphData inputs, int frames)
{
  const int inPorts = graph.NumInputPorts();
  const int outPorts = graph.NumOutputPorts();

  std::vector<std::vector<double*>> inputChannels(static_cast<std::size_t>(inPorts));
  std::vector<AudioBlock> inputBlocks(static_cast<std::size_t>(inPorts));
  std::vector<AudioBlock*> inputPointers(static_cast<std::size_t>(inPorts));

  for (int port = 0; port < inPorts; ++port)
  {
    PortData& data = inputs[static_cast<std::size_t>(port)];
    std::vector<double*>& channels = inputChannels[static_cast<std::size_t>(port)];
    channels.resize(data.size());

    for (int channel = 0; channel < static_cast<int>(data.size()); ++channel)
      channels[static_cast<std::size_t>(channel)] = data[static_cast<std::size_t>(channel)].data();

    inputBlocks[static_cast<std::size_t>(port)] = {channels.data(), static_cast<int>(channels.size()), frames};
    inputPointers[static_cast<std::size_t>(port)] = &inputBlocks[static_cast<std::size_t>(port)];
  }

  GraphData outputData(static_cast<std::size_t>(outPorts));
  std::vector<std::vector<double*>> outputChannels(static_cast<std::size_t>(outPorts));
  std::vector<AudioBlock> outputBlocks(static_cast<std::size_t>(outPorts));
  std::vector<AudioBlock*> outputPointers(static_cast<std::size_t>(outPorts));

  for (int port = 0; port < outPorts; ++port)
  {
    const int channels = galah::ChannelCount(graph.OutputLayout(port));
    outputData[static_cast<std::size_t>(port)].assign(static_cast<std::size_t>(channels),
                                                     ChannelData(static_cast<std::size_t>(frames), 0.0));
    outputChannels[static_cast<std::size_t>(port)].resize(static_cast<std::size_t>(channels));

    for (int channel = 0; channel < channels; ++channel)
    {
      outputChannels[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)] =
        outputData[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)].data();
    }

    outputBlocks[static_cast<std::size_t>(port)] = {
      outputChannels[static_cast<std::size_t>(port)].data(), channels, frames};
    outputPointers[static_cast<std::size_t>(port)] = &outputBlocks[static_cast<std::size_t>(port)];
  }

  graph.Process(ProcessContext{frames}, inputPointers.data(), outputPointers.data());
  return outputData;
}

/** Single-input, single-output mono shortcut. */
std::vector<double> RunMono(galah::RuntimeGraph& graph, const std::vector<double>& input)
{
  const GraphData outputs =
    RunGraph(graph, GraphData{PortData{input}}, static_cast<int>(input.size()));
  return outputs.at(0).at(0);
}
} // namespace

void RunGraphRunnerChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // Two gains in series.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 0.5}}), Node("test.gain", {{"gain", 0.5}})};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 16});

    CHECK_EQ(graph.NumInputPorts(), 1);
    CHECK_EQ(graph.NumOutputPorts(), 1);
    CHECK(graph.InputLayout(0) == ChannelLayout::Mono);
    CHECK(graph.OutputLayout(0) == ChannelLayout::Mono);
    CHECK_EQ(graph.LatencySamples(), 0);
    CHECK_EQ(graph.GetStats().nodeCount, 2);

    const std::vector<double> output = RunMono(graph, {1.0, 2.0, 4.0, 8.0});
    CHECK_EQ(output.size(), 4u);
    CHECK_NEAR(output[0], 0.25, 1e-15);
    CHECK_NEAR(output[1], 0.5, 1e-15);
    CHECK_NEAR(output[2], 1.0, 1e-15);
    CHECK_NEAR(output[3], 2.0, 1e-15);
  }

  // A delay reports its latency and keeps state across blocks.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.delay", {{"delay", 3.0}})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});
    CHECK_EQ(graph.LatencySamples(), 3);

    const std::vector<double> first = RunMono(graph, {1, 2, 3, 4, 5, 6, 7, 8});
    const std::vector<double> second = RunMono(graph, {9, 10, 11, 12, 13, 14, 15, 16});
    const std::vector<double> expectedFirst = {0, 0, 0, 1, 2, 3, 4, 5};
    const std::vector<double> expectedSecond = {6, 7, 8, 9, 10, 11, 12, 13};

    for (std::size_t index = 0; index < first.size(); ++index)
      CHECK_EQ(first[index], expectedFirst[index]);

    for (std::size_t index = 0; index < second.size(); ++index)
      CHECK_EQ(second[index], expectedSecond[index]);
  }

  // Parallel paths with different latencies: inputs are aligned before the
  // mixer and the result is bit-identical to the hand-written chain.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.splitter"), Node("test.delay", {{"delay", 5.0}}), Node("test.gain", {{"gain", 1.0}}),
                  Node("test.mixer")};
    desc.wires = {{0, 0, 1, 0}, {0, 1, 2, 0}, {1, 0, 3, 0}, {2, 0, 3, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{3, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});

    CHECK_EQ(graph.LatencySamples(), 5);
    CHECK_EQ(graph.GetStats().delayLineCount, 1);
    CHECK_EQ(graph.GetStats().delaySamples, 5);

    const std::vector<double> input = {1, 2, 3, 4, 5, 6, 7, 8};
    const std::vector<double> output = RunMono(graph, input);

    std::vector<double> expected(input.size(), 0.0);
    for (std::size_t index = 5; index < input.size(); ++index)
      expected[index] = input[index - 5] + input[index - 5];

    for (std::size_t index = 0; index < output.size(); ++index)
      CHECK_EQ(output[index], expected[index]);
  }

  // Splitter fan-out through two gains.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.splitter"), Node("test.gain", {{"gain", 0.5}}), Node("test.gain", {{"gain", 0.25}}),
                  Node("test.mixer")};
    desc.wires = {{0, 0, 1, 0}, {0, 1, 2, 0}, {1, 0, 3, 0}, {2, 0, 3, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{3, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});

    const std::vector<double> input = {1, 2, 3, 4};
    const std::vector<double> output = RunMono(graph, input);

    for (std::size_t index = 0; index < input.size(); ++index)
      CHECK_NEAR(output[index], input[index] * 0.75, 1e-15);
  }

  // An unconnected input port reads as silence.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}}), Node("test.mixer")};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});

    const std::vector<double> input = {1, -2, 3, -4};
    const std::vector<double> output = RunMono(graph, input);

    for (std::size_t index = 0; index < input.size(); ++index)
      CHECK_EQ(output[index], input[index]);
  }

  // Two graph outputs with different path latencies are aligned at the boundary.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}}), Node("test.delay", {{"delay", 4.0}})};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}, {1, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});
    CHECK_EQ(graph.LatencySamples(), 4);
    CHECK_EQ(graph.GetStats().delayLineCount, 1);

    const std::vector<double> input = {1, 2, 3, 4, 5, 6, 7, 8};
    const GraphData outputs = RunGraph(graph, GraphData{PortData{input}}, 8);

    for (std::size_t index = 0; index < input.size(); ++index)
    {
      const double expected = index >= 4 ? input[index - 4] : 0.0;
      CHECK_EQ(outputs[0][0][index], expected);
      CHECK_EQ(outputs[1][0][index], expected);
    }
  }

  // An external input feeding a node that also sees a delayed path is itself
  // delayed, so both contributions stay aligned.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.delay", {{"delay", 2.0}}), Node("test.mixer")};
    desc.wires = {{0, 0, 1, 1}};
    desc.inputs = {{1, 0}, {0, 0}};
    desc.outputs = {{1, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});
    CHECK_EQ(graph.LatencySamples(), 2);
    CHECK_EQ(graph.GetStats().delayLineCount, 1);
    CHECK_EQ(graph.GetStats().delaySamples, 2);

    const std::vector<double> signal = {1, 2, 3, 4, 5, 6, 7, 8};
    const GraphData outputs = RunGraph(graph, GraphData{PortData{signal}, PortData{signal}}, 8);

    for (std::size_t index = 0; index < signal.size(); ++index)
    {
      const double expected = index >= 2 ? signal[index - 2] + signal[index - 2] : 0.0;
      CHECK_EQ(outputs[0][0][index], expected);
    }
  }

  // Liveness reuse: a four-gain chain needs two buffers, not four.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}}), Node("test.gain", {{"gain", 1.0}}), Node("test.gain", {{"gain", 1.0}}),
                  Node("test.gain", {{"gain", 1.0}})};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 3, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{3, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    CHECK_EQ(compiled.graph->GetStats().bufferCount, 2);
  }

  // A compiled graph is a processor itself: a subgraph node keeps working.
  {
    galah::GraphDesc inner;
    inner.nodes = {Node("test.delay", {{"delay", 2.0}})};
    inner.inputs = {{0, 0}};
    inner.outputs = {{0, 0}};

    galah::ProcessorRegistry outerRegistry = MakeRegistry();
    outerRegistry.Register("test.subgraph", [inner, base = MakeRegistry()](const galah::NodeDesc& /*node*/) {
      galah::CompileResult compiled = galah::Compile(inner, base);
      return std::move(compiled.graph);
    });

    galah::GraphDesc desc;
    desc.nodes = {Node("test.subgraph")};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, outerRegistry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});
    CHECK_EQ(graph.LatencySamples(), 2);

    const std::vector<double> output = RunMono(graph, {1, 2, 3, 4});
    CHECK_EQ(output[0], 0.0);
    CHECK_EQ(output[1], 0.0);
    CHECK_EQ(output[2], 1.0);
    CHECK_EQ(output[3], 2.0);
  }

  // Stereo path: both channels reach the output.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.stereo.gain", {{"gain", 0.5}})};
    desc.inputs = {{0, 0, ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});
    CHECK(graph.InputLayout(0) == ChannelLayout::Stereo);
    CHECK(graph.OutputLayout(0) == ChannelLayout::Stereo);

    const GraphData outputs = RunGraph(graph, GraphData{PortData{{1, 2, 3}, {4, 5, 6}}}, 3);
    CHECK_EQ(outputs[0][0][0], 0.5);
    CHECK_EQ(outputs[0][0][1], 1.0);
    CHECK_EQ(outputs[0][0][2], 1.5);
    CHECK_EQ(outputs[0][1][0], 2.0);
    CHECK_EQ(outputs[0][1][1], 2.5);
    CHECK_EQ(outputs[0][1][2], 3.0);
  }

  // Stereo to mono downmix averages the channels, as the contract says.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.downmix")};
    desc.inputs = {{0, 0, ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});

    const GraphData outputs = RunGraph(graph, GraphData{PortData{{1, 2, 3}, {3, 4, 5}}}, 3);
    CHECK_EQ(outputs[0][0][0], 2.0);
    CHECK_EQ(outputs[0][0][1], 3.0);
    CHECK_EQ(outputs[0][0][2], 4.0);
  }

  // Blocks larger than maxBlockSize are split into chunks without changing
  // the result.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.delay", {{"delay", 3.0}})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 4});

    const std::vector<double> output = RunMono(graph, {1, 2, 3, 4, 5, 6, 7, 8, 9, 10});
    const std::vector<double> expected = {0, 0, 0, 1, 2, 3, 4, 5, 6, 7};

    for (std::size_t index = 0; index < output.size(); ++index)
      CHECK_EQ(output[index], expected[index]);
  }

  // Reset clears processor tails and PDC delay lines.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.delay", {{"delay", 2.0}})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 8});

    const std::vector<double> first = RunMono(graph, {1, 2, 3, 4});
    graph.Reset();
    const std::vector<double> second = RunMono(graph, {1, 2, 3, 4});

    CHECK_EQ(first.size(), second.size());

    for (std::size_t index = 0; index < first.size(); ++index)
      CHECK_EQ(first[index], second[index]);

    CHECK_EQ(second[0], 0.0);
    CHECK_EQ(second[1], 0.0);
    CHECK_EQ(second[2], 1.0);
    CHECK_EQ(second[3], 2.0);
  }

  // An empty graph compiles and processes nothing.
  {
    auto compiled = CompileChecked(galah::GraphDesc{}, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    CHECK_EQ(graph.NumInputPorts(), 0);
    CHECK_EQ(graph.NumOutputPorts(), 0);
    graph.Prepare({48000.0, 8});
    graph.Process(ProcessContext{4}, nullptr, nullptr);
    CHECK_EQ(graph.LatencySamples(), 0);
  }

  // Compile diagnostics.
  {
    // Unknown processor type.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.nope")};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::UnknownType));
  }

  {
    // Wire to a port the processor does not have.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}}), Node("test.gain", {{"gain", 1.0}})};
    desc.wires = {{0, 0, 1, 3}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::InvalidPort));
  }

  {
    // Layout mismatch: stereo output into a mono input.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.stereo.gain", {{"gain", 1.0}}), Node("test.gain", {{"gain", 1.0}})};
    desc.wires = {{0, 0, 1, 0}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::LayoutMismatch));
  }

  {
    // Graph input endpoint references a missing node.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}})};
    desc.inputs = {{7, 0}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::UnknownNode));
  }

  {
    // Two external inputs into one port.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}})};
    desc.inputs = {{0, 0}, {0, 0}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::DuplicateInput));
  }

  {
    // Graph output port out of range.
    galah::GraphDesc desc;
    desc.nodes = {Node("test.gain", {{"gain", 1.0}})};
    desc.outputs = {{0, 2}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::InvalidPort));
  }

  // A feedback loop: mixer -> delay -> mixer is a comb filter. The feedback
  // edge is one sample (z^-1), so the echo period is delay + 1. Chunks of 3
  // frames also prove the carry survives across blocks.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.mixer"), Node("test.delay", {{"delay", 2.0}})};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 0, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 3});
    CHECK_EQ(graph.GetStats().feedbackWireCount, 1);

    std::vector<double> input(12, 0.0);
    input[0] = 1.0;
    const std::vector<double> output = RunMono(graph, input);

    // The external input is PDC-aligned to the loop, so check the loop period
    // from the first echo rather than an absolute position.
    int first = -1;

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      if (std::fabs(output[index]) > 1e-12)
      {
        first = index;
        break;
      }
    }

    CHECK(first > 0);

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      const bool onGrid = first >= 0 && index >= first && (index - first) % 3 == 0;
      CHECK_NEAR(output[static_cast<std::size_t>(index)], onGrid ? 1.0 : 0.0, 1e-15);
    }
  }

  // A decaying comb with a gain in the loop: three nodes in one cycle, no
  // buffer reuse inside it, and echoes scaled by the loop gain.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.mixer"), Node("test.delay", {{"delay", 2.0}}), Node("test.gain", {{"gain", 0.5}})};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {2, 0, 0, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 5});
    CHECK_EQ(graph.GetStats().feedbackWireCount, 1);
    CHECK_EQ(graph.GetStats().bufferCount, 3);

    std::vector<double> input(10, 0.0);
    input[0] = 1.0;
    const std::vector<double> output = RunMono(graph, input);

    int first = -1;

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      if (std::fabs(output[index]) > 1e-12)
      {
        first = index;
        break;
      }
    }

    CHECK(first > 0);

    double echo = 0.5;

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      const bool onGrid = first >= 0 && index >= first && (index - first) % 3 == 0;
      CHECK_NEAR(output[static_cast<std::size_t>(index)], onGrid ? echo : 0.0, 1e-15);

      if (onGrid)
        echo *= 0.5;
    }
  }

  // A cycle without a delay is rejected, and so is a delay whose parameter is
  // zero: the break is decided from live parameter values at compile time.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.mixer"), Node("test.gain", {{"gain", 1.0}})};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 0, 1}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::Cycle));
  }

  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.mixer"), Node("test.delay", {{"delay", 0.0}})};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 0, 1}};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());
    CHECK(HasError(result.errors, galah::GraphErrorCode::Cycle));
  }

  // A delay feeding itself is a valid (silent) loop.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("test.delay", {{"delay", 4.0}})};
    desc.wires = {{0, 0, 0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, registry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 4});
    CHECK_EQ(graph.GetStats().feedbackWireCount, 1);

    const std::vector<double> output = RunMono(graph, {1.0, 0.0, 0.0, 0.0});

    for (const double value : output)
      CHECK_EQ(value, 0.0);
  }

  // A composite node hides its own cycle: the outer graph stays acyclic.
  {
    galah::GraphDesc inner;
    inner.nodes = {Node("test.mixer"), Node("test.delay", {{"delay", 1.0}})};
    inner.wires = {{0, 0, 1, 0}, {1, 0, 0, 1}};
    inner.inputs = {{0, 0}};
    inner.outputs = {{1, 0}};

    galah::ProcessorRegistry outerRegistry = MakeRegistry();
    outerRegistry.Register("test.subgraph", [inner, base = MakeRegistry()](const galah::NodeDesc&) {
      galah::CompileResult compiled = galah::Compile(inner, base);
      return std::move(compiled.graph);
    });

    galah::GraphDesc desc;
    desc.nodes = {Node("test.subgraph")};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    auto compiled = CompileChecked(desc, outerRegistry);
    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 4});
    CHECK_EQ(graph.GetStats().feedbackWireCount, 0);

    std::vector<double> input(8, 0.0);
    input[0] = 1.0;
    const std::vector<double> output = RunMono(graph, input);

    int first = -1;

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      if (std::fabs(output[index]) > 1e-12)
      {
        first = index;
        break;
      }
    }

    CHECK(first > 0);

    for (int index = 0; index < static_cast<int>(output.size()); ++index)
    {
      const bool onGrid = first >= 0 && index >= first && (index - first) % 2 == 0;
      CHECK_NEAR(output[static_cast<std::size_t>(index)], onGrid ? 1.0 : 0.0, 1e-15);
    }
  }
}

