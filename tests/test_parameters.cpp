#include "galah/GainProcessor.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/Smoothing.h"
#include "galah/SvfProcessor.h"

#include <limits>
#include <memory>
#include <string>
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
  registry.Register("svf",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::SvfProcessor>(); });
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

void RunParameterChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // The flattened namespace follows node order with path-based ids, and values
  // come from NodeDesc or fall back to the declared default.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", 0.5}}), Node("gain")};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    const std::vector<galah::ParameterInfo>& parameters = result.graph->GetParameters();
    CHECK_EQ(parameters.size(), 2u);
    CHECK_EQ(parameters[0].path, std::string("n0/gain"));
    CHECK_EQ(parameters[1].path, std::string("n1/gain"));
    CHECK_EQ(parameters[0].index, 0);
    CHECK_EQ(parameters[1].index, 1);
    CHECK_EQ(parameters[0].desc.id, std::string("gain"));

    CHECK_EQ(result.graph->GetParameter(0), 0.5);
    CHECK_EQ(result.graph->GetParameter(1), 1.0);
  }

  // Values are read from the graph-owned store at process time, and gain
  // changes are ramped over 10 ms instead of clicking.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", 0.5}}), Node("gain")};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    graph.Prepare({48000.0, 512});

    const std::vector<double> first = RunMono(graph, std::vector<double>(64, 1.0));
    CHECK_EQ(first[0], 0.5);
    CHECK_EQ(first[63], 0.5);

    graph.SetParameter(0, -1.0);
    graph.SetParameter(1, 2.0);

    // 10 ms at 48 kHz is 480 samples: the ramp is audible early in the block
    // and the target is reached exactly by its end.
    const std::vector<double> ramping = RunMono(graph, std::vector<double>(512, 1.0));
    CHECK(ramping[0] < 0.5);
    CHECK(ramping[0] > -2.0);
    CHECK_EQ(ramping[511], -2.0);
  }

  // The smoother ramps linearly and lands exactly on its target.
  {
    galah::LinearSmoother smoother;
    smoother.Prepare(4);
    smoother.Reset(0.0);
    smoother.SetTarget(4.0);
    CHECK_EQ(smoother.Next(), 1.0);
    CHECK_EQ(smoother.Next(), 2.0);
    CHECK_EQ(smoother.Next(), 3.0);
    CHECK_EQ(smoother.Next(), 4.0);
    CHECK_EQ(smoother.Next(), 4.0);
    CHECK(!smoother.IsSmoothing());
  }

  // An SVF node declares its four parameters in order.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("svf", {{"mode", 2.0}, {"frequency", 500.0}, {"q", 0.5}, {"gain", 6.0}})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    CHECK_EQ(result.graph->NumParameters(), 4);
    CHECK_EQ(result.graph->GetParameters()[0].path, std::string("n0/mode"));
    CHECK_EQ(result.graph->GetParameters()[1].path, std::string("n0/frequency"));
    CHECK_EQ(result.graph->GetParameters()[2].path, std::string("n0/q"));
    CHECK_EQ(result.graph->GetParameters()[3].path, std::string("n0/gain"));
    CHECK_EQ(result.graph->GetParameter(1), 500.0);

    // Metadata flags distinguish stepped values from continuous ones.
    CHECK(galah::HasFlag(result.graph->GetParameters()[0].desc.flags,
                         galah::ParameterFlags::Stepped));
    CHECK(!galah::HasFlag(result.graph->GetParameters()[1].desc.flags,
                          galah::ParameterFlags::Stepped));
  }

  // More values than the node declares is a compile error.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", 1.0}, {"gain", 2.0}})};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());

    bool found = false;

    for (const galah::GraphError& error : result.errors)
    {
      if (error.code == galah::GraphErrorCode::InvalidParameter)
        found = true;
    }

    CHECK(found);
  }

  // Unknown parameter ids are a compile error.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"nope", 1.0}})};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());

    bool found = false;

    for (const galah::GraphError& error : result.errors)
    {
      if (error.code == galah::GraphErrorCode::InvalidParameter &&
          error.message.find("nope") != std::string::npos)
        found = true;
    }

    CHECK(found);
  }

  // Values outside the type's declared domain are a compile error naming the
  // node and the parameter.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("svf", {{"frequency", -1.0}})};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());

    bool found = false;

    for (const galah::GraphError& error : result.errors)
    {
      if (error.code == galah::GraphErrorCode::InvalidParameter &&
          error.message.find("frequency") != std::string::npos)
        found = true;
    }

    CHECK(found);
  }

  // Non-finite values are rejected even when the domain is unbounded.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("gain", {{"gain", std::numeric_limits<double>::quiet_NaN()}})};
    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(!result.Succeeded());

    bool found = false;

    for (const galah::GraphError& error : result.errors)
    {
      if (error.code == galah::GraphErrorCode::InvalidParameter)
        found = true;
    }

    CHECK(found);
  }

  // A composite node exposes its inner parameters under a nested path, and
  // the parent store stays the source of truth.
  {
    galah::GraphDesc inner;
    inner.nodes = {Node("gain")};
    inner.inputs = {{0, 0}};
    inner.outputs = {{0, 0}};

    galah::ProcessorRegistry outerRegistry = MakeRegistry();
    outerRegistry.Register("subgraph", [inner, base = MakeRegistry()](const galah::NodeDesc&) {
      galah::CompileResult compiled = galah::Compile(inner, base);
      return std::move(compiled.graph);
    });

    galah::GraphDesc desc;
    desc.nodes = {Node("subgraph")};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    const galah::CompileResult result = galah::Compile(desc, outerRegistry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    galah::RuntimeGraph& graph = *result.graph;
    CHECK_EQ(graph.NumParameters(), 1);
    CHECK_EQ(graph.GetParameters()[0].path, std::string("n0/n0/gain"));

    graph.Prepare({48000.0, 8});
    graph.SetParameter(0, 0.5);
    graph.Prepare({48000.0, 8}); // Settles the gain ramp at the new value.

    const std::vector<double> output = RunMono(graph, {2.0, 4.0});
    CHECK_EQ(output[0], 1.0);
    CHECK_EQ(output[1], 2.0);

    // The nested value is part of the captured state.
    const galah::GraphDesc captured = graph.CaptureState();
    CHECK_EQ(captured.nodes[0].parameters.size(), 1u);
    CHECK_EQ(captured.nodes[0].parameters[0].value, 0.5);
  }
}
