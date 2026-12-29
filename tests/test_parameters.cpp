#include "galah/Gain.h"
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
                    [](const galah::NodeDesc&) { return std::make_unique<galah::LinearGainProcessor>(galah::ChannelLayout::Mono); });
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

  // An SVF node declares its five parameters in order; mod depth defaults to 0.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("svf", {{"mode", 2.0}, {"frequency", 500.0}, {"q", 0.5}, {"gain", 6.0}})};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};

    const galah::CompileResult result = galah::Compile(desc, registry);
    CHECK(result.Succeeded());

    if (!result.graph)
      return;

    CHECK_EQ(result.graph->NumParameters(), 5);
    CHECK_EQ(result.graph->GetParameters()[0].path, std::string("n0/mode"));
    CHECK_EQ(result.graph->GetParameters()[1].path, std::string("n0/frequency"));
    CHECK_EQ(result.graph->GetParameters()[2].path, std::string("n0/q"));
    CHECK_EQ(result.graph->GetParameters()[3].path, std::string("n0/gain"));
    CHECK_EQ(result.graph->GetParameters()[4].path, std::string("n0/mod_depth"));
    CHECK_EQ(result.graph->GetParameter(1), 500.0);
    CHECK_EQ(result.graph->GetParameter(4), 0.0);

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

  // Domain helpers: a sibling count narrows a labelled stepped parameter, and
  // values snap onto the declared domain (Boolean 0/1, Stepped rounded,
  // everything clamped).
  {
    galah::ParameterDesc select;
    select.id = "select";
    select.minValue = 0.0;
    select.maxValue = 7.0;
    select.flags = galah::ParameterFlags::Stepped;
    select.countParameter = "outputs";
    select.valueLabels = {"A", "B", "C", "D", "E", "F", "G", "H"};

    const galah::ParameterDesc three = galah::NarrowParameterDesc(select, 3);
    CHECK_EQ(three.maxValue, 2.0);
    CHECK_EQ(three.valueLabels.size(), std::size_t{3});
    CHECK_EQ(three.valueLabels[2], std::string("C"));

    const galah::ParameterDesc one = galah::NarrowParameterDesc(select, 0);
    CHECK_EQ(one.maxValue, 0.0);
    CHECK_EQ(one.valueLabels.size(), std::size_t{1});

    const galah::ParameterDesc full = galah::NarrowParameterDesc(select, 99);
    CHECK_EQ(full.maxValue, 7.0);
    CHECK_EQ(full.valueLabels.size(), std::size_t{8});

    galah::ParameterDesc plain;
    plain.id = "gain";
    plain.minValue = -60.0;
    plain.maxValue = 12.0;
    CHECK_EQ(galah::NarrowParameterDesc(plain, 3).maxValue, 12.0);

    galah::ParameterDesc toggle;
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.defaultValue = 0.0;
    toggle.flags = galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean;
    CHECK_EQ(galah::SnapToDomain(toggle, 0.2), 0.0);
    CHECK_EQ(galah::SnapToDomain(toggle, 0.7), 1.0);
    CHECK_EQ(galah::SnapToDomain(toggle, 4.0), 1.0);
    CHECK_EQ(galah::SnapToDomain(toggle, -4.0), 0.0);
    CHECK_EQ(galah::SnapToDomain(toggle, std::numeric_limits<double>::quiet_NaN()), 0.0);

    galah::ParameterDesc step;
    step.minValue = 0.0;
    step.maxValue = 2.0;
    step.defaultValue = 1.0;
    step.flags = galah::ParameterFlags::Stepped;
    CHECK_EQ(galah::SnapToDomain(step, 1.6), 2.0);
    CHECK_EQ(galah::SnapToDomain(step, -5.0), 0.0);
    CHECK_EQ(galah::SnapToDomain(step, std::numeric_limits<double>::quiet_NaN()), 1.0);

    galah::ParameterDesc continuous;
    continuous.minValue = 0.0;
    continuous.maxValue = 1.0;
    continuous.defaultValue = 0.25;
    CHECK_NEAR(galah::SnapToDomain(continuous, 0.7), 0.7, 1e-12);
    CHECK_EQ(galah::SnapToDomain(continuous, 4.0), 1.0);
    CHECK_EQ(galah::SnapToDomain(continuous, std::numeric_limits<double>::infinity()), 0.25);

    galah::ParameterDesc inverted;
    inverted.minValue = 2.0;
    inverted.maxValue = 1.0;
    inverted.flags = galah::ParameterFlags::Stepped;
    CHECK_EQ(galah::SnapToDomain(inverted, 2.6), 3.0);

    CHECK(!galah::HasFlag(~galah::ParameterFlags::Stepped,
                          galah::ParameterFlags::Stepped));
  }

  // One formatter keeps canvas fields, the preview and host readouts aligned:
  // a scale adds the scaled value and unit in parentheses; without a scale the
  // unit follows the value once; an invalid scale falls back to plain text.
  {
    CHECK_EQ(galah::FormatParameterValue(0.5, "%", 100.0),
             std::string("0.5 (50%)"));
    CHECK_EQ(galah::FormatParameterValue(1.0, "", 100.0),
             std::string("1 (100)"));
    CHECK_EQ(galah::FormatParameterValue(440.0, "Hz", 1.0),
             std::string("440 Hz"));
    CHECK_EQ(galah::FormatParameterValue(12.5, "dB", 1.0),
             std::string("12.5 dB"));
    CHECK_EQ(galah::FormatParameterValue(0.25, "", 1.0), std::string("0.25"));
    CHECK_EQ(galah::FormatParameterValue(0.5, "%",
                                         std::numeric_limits<double>::quiet_NaN()),
             std::string("0.5 %"));
    CHECK_EQ(galah::FormatParameterValue(0.5, "%", 0.0),
             std::string("0.5 %"));
  }
}
