#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "galah/Gain.h"
#include "galah/GraphJson.h"
#include "galah/GraphState.h"
#include "galah/Logic.h"
#include "galah/Mixer.h"
#include "galah/Modulation.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "test_harness.h"

namespace
{
/** A passthrough node whose parameters have discrete domains, for control-wire
 *  snapping and RequiresPrepare reporting. */
class DomainProcessor final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "domain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  galah::ChannelLayout InputLayout(int /*port*/) const override
  {
    return galah::ChannelLayout::Mono;
  }
  galah::ChannelLayout OutputLayout(int /*port*/) const override
  {
    return galah::ChannelLayout::Mono;
  }

  std::vector<galah::ParameterDesc> GetParameterDescs() const override
  {
    const auto make = [](const char* id, double maxValue, double defaultValue,
                         galah::ParameterFlags flags, std::vector<std::string> labels)
    {
      galah::ParameterDesc desc;
      desc.id = id;
      desc.name = id;
      desc.minValue = 0.0;
      desc.maxValue = maxValue;
      desc.defaultValue = defaultValue;
      desc.flags = flags;
      desc.valueLabels = std::move(labels);
      return desc;
    };

    return {
      make("flag", 1.0, 0.0,
           galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean, {"Off", "On"}),
      make("step", 2.0, 0.0, galah::ParameterFlags::Stepped, {"A", "B", "C"}),
      make("stage", 2.0, 0.0,
           galah::ParameterFlags::Stepped | galah::ParameterFlags::RequiresPrepare,
           {"A", "B", "C"}),
    };
  }

  void Prepare(const galah::ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const galah::ProcessContext& context, galah::AudioBlock* const* inputs,
               galah::AudioBlock* const* outputs) override
  {
    for (int frame = 0; frame < context.numFrames; ++frame)
      outputs[0]->Channel(0)[frame] = inputs[0]->Channel(0)[frame];
  }
};

galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("domain", [](const galah::NodeDesc&)
                    { return std::make_unique<DomainProcessor>(); });
  registry.Register("mixer2", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(2); });
  registry.Register("value", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ValueNode>(); });
  registry.Register("exposed_value", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ExposedValueNode>(); });
  registry.Register("exposed_output", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ExposedOutputNode>(); });
  registry.Register("scale_offset", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ScaleOffsetNode>(); });
  registry.Register("is_mono", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::IsMonoNode>(); });
  registry.Register("is_stereo", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::IsStereoNode>(); });
  registry.Register("lfo", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LfoProcessor>(); });
  return registry;
}

int FindPath(const galah::RuntimeGraph& graph, const std::string& path)
{
  for (int index = 0; index < graph.NumParameters(); ++index)
  {
    if (graph.GetParameters()[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

double RunMonoGraph(galah::RuntimeGraph& graph, double input, double tempo = 120.0)
{
  double in = input;
  double out = 0.0;
  double* inChannels[1] = {&in};
  double* outChannels[1] = {&out};
  galah::AudioBlock inBlock{inChannels, 1, 1};
  galah::AudioBlock outBlock{outChannels, 1, 1};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  graph.Process(galah::ProcessContext{1, tempo}, inPointers, outPointers);
  return out;
}
} // namespace

void RunLogicChecks()
{
  // Logic nodes are zero-audio-port processors with output parameters.
  {
    galah::MathNode math;
    CHECK_EQ(math.NumInputPorts(), 0);
    CHECK_EQ(math.NumOutputPorts(), 0);
    CHECK(math.HasControlProcessing());
    const std::vector<galah::ParameterDesc> descs = math.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{4});
    CHECK_EQ(descs[0].id, std::string("operation"));
    CHECK_EQ(descs[3].id, std::string("out"));
    CHECK(galah::HasFlag(descs[3].flags, galah::ParameterFlags::Output));
  }

  // Each primitive's arithmetic.
  {
    const auto runNode = [](galah::LogicNodeBase& node, const std::vector<std::pair<int, double>>& values,
                              galah::ParameterStore& store, double tempo = 120.0)
    {
      const std::vector<galah::ParameterDesc> descs = node.GetParameterDescs();
      store.Resize(static_cast<int>(descs.size()));

      for (int index = 0; index < static_cast<int>(descs.size()); ++index)
        store.Set(index, descs[static_cast<std::size_t>(index)].defaultValue);

      for (const auto& [index, value] : values)
        store.Set(index, value);

      node.SetParameterValues(store.Data(0));
      node.SetOutputParameterValues(store.Data(0));
      node.Prepare({48000.0, 16});
      node.ProcessControl(galah::ProcessContext{0, tempo});
    };

    galah::ParameterStore store;
    galah::ScaleOffsetNode scaleOffset;
    runNode(scaleOffset, {{0, 2.0}, {1, 3.0}, {2, 1.0}}, store);
    CHECK_NEAR(store.Get(3), 7.0, 1e-12);

    galah::MathNode math;
    runNode(math, {{0, 0.0}, {1, 2.0}, {2, 3.0}}, store);
    CHECK_NEAR(store.Get(3), 5.0, 1e-12);
    runNode(math, {{0, 1.0}, {1, 5.0}, {2, 2.0}}, store);
    CHECK_NEAR(store.Get(3), 3.0, 1e-12);
    runNode(math, {{0, 2.0}, {1, 4.0}, {2, 3.0}}, store);
    CHECK_NEAR(store.Get(3), 12.0, 1e-12);
    runNode(math, {{0, 3.0}, {1, 6.0}, {2, 3.0}}, store);
    CHECK_NEAR(store.Get(3), 2.0, 1e-12);
    runNode(math, {{0, 3.0}, {1, 6.0}, {2, 0.0}}, store);
    CHECK_NEAR(store.Get(3), 0.0, 1e-12);

    galah::ClampNode clamp;
    runNode(clamp, {{0, 5.0}, {1, 0.0}, {2, 1.0}}, store);
    CHECK_NEAR(store.Get(3), 1.0, 1e-12);
    runNode(clamp, {{0, -2.0}, {1, 0.0}, {2, 1.0}}, store);
    CHECK_NEAR(store.Get(3), 0.0, 1e-12);
    runNode(clamp, {{0, 0.5}, {1, 1.0}, {2, 0.0}}, store);
    CHECK_NEAR(store.Get(3), 0.5, 1e-12);

    galah::TempoSyncNode tempoSync;
    // Division index 2 is 1/8 dotted = 0.1875 of a whole note = 375 ms at 120 BPM.
    runNode(tempoSync, {{0, 2.0}}, store, 120.0);
    CHECK_NEAR(store.Get(1), 375.0, 1e-9);
    runNode(tempoSync, {{0, 2.0}}, store, 60.0);
    CHECK_NEAR(store.Get(1), 750.0, 1e-9);
    runNode(tempoSync, {{0, 2.0}}, store, 0.0);
    CHECK_NEAR(store.Get(1), 0.0, 1e-12);

    galah::UnitConversionNode conversion;
    runNode(conversion, {{0, 50.0}, {1, 0.0}, {2, 1.0}}, store); // percent -> linear
    CHECK_NEAR(store.Get(3), 0.5, 1e-12);
    runNode(conversion, {{0, 0.5}, {1, 1.0}, {2, 2.0}}, store); // linear -> dB
    CHECK_NEAR(store.Get(3), 20.0 * std::log10(0.5), 1e-9);
    runNode(conversion, {{0, 1000.0}, {1, 3.0}, {2, 4.0}}, store); // Hz -> kHz
    CHECK_NEAR(store.Get(3), 1.0, 1e-12);
    runNode(conversion, {{0, 480.0}, {1, 5.0}, {2, 6.0}}, store); // samples -> ms
    CHECK_NEAR(store.Get(3), 10.0, 1e-9);

    galah::SelectNode select;
    runNode(select, {{0, 0.0}, {1, 3.0}, {2, 5.0}}, store);
    CHECK_NEAR(store.Get(3), 3.0, 1e-12);
    runNode(select, {{0, 1.0}, {1, 3.0}, {2, 5.0}}, store);
    CHECK_NEAR(store.Get(3), 5.0, 1e-12);
  }

  // A control graph maps a macro value onto a target parameter. Disabling the
  // macro node drops its outgoing wire so the target keeps its document value.
  {
    galah::GraphDesc desc;
    galah::NodeDesc mix;
    mix.typeId = "mixer2";
    mix.parameters = {{"gain0", 0.75}, {"gain1", 0.0}};
    galah::NodeDesc macro;
    macro.id = 3;
    macro.typeId = "value";
    macro.parameters = {{"value", 0.25}};
    desc.nodes = {mix, macro};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};
    desc.controlWires = {{1, "value", 0, "gain0"}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      galah::RuntimeGraph& graph = *compiled.graph;
      graph.Prepare({48000.0, 4});
      const int target = FindPath(graph, "n0/gain0");
      const int macroValue = FindPath(graph, "n1/value");
      CHECK(target >= 0 && macroValue >= 0);
      // Plain wire: the destination receives the source value.
      CHECK_NEAR(RunMonoGraph(graph, 1.0), 0.25, 1e-12);
      graph.SetParameter(macroValue, 0.5);
      CHECK_NEAR(RunMonoGraph(graph, 1.0), 0.5, 1e-12);
    }

    desc.nodes[1].enabled = false;
    galah::CompileResult bypassed = galah::Compile(desc, MakeRegistry());
    CHECK(bypassed.Succeeded());

    if (bypassed.graph)
    {
      bypassed.graph->Prepare({48000.0, 4});
      // The disabled macro's wire is skipped, so the target stays at 0.75.
      CHECK_NEAR(RunMonoGraph(*bypassed.graph, 1.0), 0.75, 1e-12);
    }
  }

  // Control wires snap onto the destination domain: a Boolean becomes 0/1, a
  // stepped value rounds and clamps, and a RequiresPrepare change is reported
  // once when the snapped value moves.
  {
    galah::GraphDesc desc;
    galah::NodeDesc domain;
    domain.typeId = "domain";
    galah::NodeDesc flagSource;
    flagSource.typeId = "value";
    flagSource.parameters = {{"value", 0.75}};
    galah::NodeDesc stepSource;
    stepSource.typeId = "value";
    stepSource.parameters = {{"value", 1.6}};
    galah::NodeDesc stageSource;
    stageSource.typeId = "value";
    stageSource.parameters = {{"value", 0.2}};
    desc.nodes = {domain, flagSource, stepSource, stageSource};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};
    desc.controlWires = {{1, "value", 0, "flag"},
                         {2, "value", 0, "step"},
                         {3, "value", 0, "stage"}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      galah::RuntimeGraph& graph = *compiled.graph;
      graph.Prepare({48000.0, 4});

      const int flag = FindPath(graph, "n0/flag");
      const int step = FindPath(graph, "n0/step");
      const int stage = FindPath(graph, "n0/stage");
      const int flagSourceIndex = FindPath(graph, "n1/value");
      const int stepSourceIndex = FindPath(graph, "n2/value");
      const int stageSourceIndex = FindPath(graph, "n3/value");
      CHECK(flag >= 0 && step >= 0 && stage >= 0);
      CHECK(flagSourceIndex >= 0 && stepSourceIndex >= 0 && stageSourceIndex >= 0);

      // Initial sources: flag 0.75 -> 1, step 1.6 -> 2, stage 0.2 -> 0.
      CHECK(!graph.ProcessControl(galah::ProcessContext{0}));
      CHECK_EQ(graph.GetParameter(flag), 1.0);
      CHECK_EQ(graph.GetParameter(step), 2.0);
      CHECK_EQ(graph.GetParameter(stage), 0.0);

      graph.SetParameter(flagSourceIndex, 0.2);
      graph.SetParameter(stepSourceIndex, -5.0);
      graph.SetParameter(stageSourceIndex, 1.6);
      CHECK(graph.ProcessControl(galah::ProcessContext{0}));
      CHECK_EQ(graph.GetParameter(flag), 0.0);
      CHECK_EQ(graph.GetParameter(step), 0.0);
      CHECK_EQ(graph.GetParameter(stage), 2.0);

      // The same snapped value does not ask for another rebuild.
      CHECK(!graph.ProcessControl(galah::ProcessContext{0}));

      graph.SetParameter(stageSourceIndex, 1.2);
      CHECK(graph.ProcessControl(galah::ProcessContext{0}));
      CHECK_EQ(graph.GetParameter(stage), 1.0);

      // Non-finite inputs fall back to the destination's default.
      graph.SetParameter(flagSourceIndex, 0.8);
      graph.SetParameter(stepSourceIndex, std::numeric_limits<double>::infinity());
      CHECK(!graph.ProcessControl(galah::ProcessContext{0}));
      CHECK_EQ(graph.GetParameter(flag), 1.0);
      CHECK_EQ(graph.GetParameter(step), 0.0);

      graph.SetParameter(stageSourceIndex, std::numeric_limits<double>::quiet_NaN());
      CHECK(graph.ProcessControl(galah::ProcessContext{0}));
      CHECK_EQ(graph.GetParameter(stage), 0.0);
    }
  }

  // Chains of control wires and logic nodes evaluate in dependency order.
  {
    galah::GraphDesc desc;
    galah::NodeDesc mix;
    mix.typeId = "mixer2";
    mix.parameters = {{"gain0", 1.0}, {"gain1", 0.0}};
    galah::NodeDesc macro;
    macro.typeId = "value";
    macro.parameters = {{"value", 0.5}};
    galah::NodeDesc scale;
    scale.typeId = "scale_offset";
    scale.parameters = {{"scale", 2.0}, {"offset", 0.0}};
    desc.nodes = {mix, macro, scale};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};
    desc.controlWires = {{1, "value", 2, "input"},
                          {2, "out", 0, "gain0"}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({48000.0, 4});
      CHECK_NEAR(RunMonoGraph(*compiled.graph, 1.0), 1.0, 1e-12);
    }
  }

  // Bad control wires are diagnosed: a cycle, a duplicate destination and an
  // unknown parameter.
  {
    galah::GraphDesc desc;
    galah::NodeDesc first;
    first.typeId = "scale_offset";
    galah::NodeDesc second;
    second.typeId = "scale_offset";
    desc.nodes = {first, second};
    desc.controlWires = {{0, "out", 1, "input"},
                          {1, "out", 0, "input"}};
    galah::CompileResult cycle = galah::Compile(desc, MakeRegistry());
    CHECK(!cycle.Succeeded());
    bool cycleError = false;

    for (const galah::GraphError& error : cycle.errors)
    {
      if (error.code == galah::GraphErrorCode::Cycle)
        cycleError = true;
    }

    CHECK(cycleError);

    galah::GraphDesc duplicate;
    duplicate.nodes = {galah::NodeDesc{.typeId = "value"}, galah::NodeDesc{.typeId = "value"}};
    duplicate.controlWires = {{0, "value", 1, "value"},
                                {0, "value", 1, "value"}};
    galah::CompileResult duplicateResult = galah::Compile(duplicate, MakeRegistry());
    CHECK(!duplicateResult.Succeeded());
    bool duplicateError = false;

    for (const galah::GraphError& error : duplicateResult.errors)
    {
      if (error.code == galah::GraphErrorCode::InvalidControl)
        duplicateError = true;
    }

    CHECK(duplicateError);

    galah::GraphDesc unknown;
    unknown.nodes = {galah::NodeDesc{.typeId = "value"}};
    unknown.controlWires = {{0, "missing", 0, "value"}};
    galah::CompileResult unknownResult = galah::Compile(unknown, MakeRegistry());
    CHECK(!unknownResult.Succeeded());
  }

  // Control wires round-trip through both codecs. External input layout is
  // supplied at compile time (by the host or the GalahLab test toggle), so it
  // is never persisted; older payloads drop any stored layout.
  {
    galah::GraphDesc graph;
    graph.nodes = {{.typeId = "value"}, {.typeId = "gain"}};
    graph.inputs = {{1, 0, galah::ChannelLayout::Stereo}};
    graph.outputs = {{1, 0}};
    graph.controlWires = {{0, "value", 1, "gain"}};

    galah::GraphStateError error;
    const std::string json = galah::SaveGraphJson(graph);
    CHECK(json.find("\"layout\"") == std::string::npos);
    galah::GraphDesc fromJson;
    CHECK(galah::LoadGraphJson(json, fromJson, error));
    CHECK(fromJson.inputs.size() == 1);
    CHECK(fromJson.inputs[0].layout == galah::ChannelLayout::Mono);
    CHECK_EQ(fromJson.controlWires.size(), std::size_t{1});
    CHECK_EQ(fromJson.controlWires[0].fromParameter, std::string("value"));
    CHECK_EQ(fromJson.controlWires[0].toParameter, std::string("gain"));

    galah::GraphDesc fromState;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), fromState, error));
    CHECK(fromState.inputs.size() == 1);
    CHECK(fromState.inputs[0].layout == galah::ChannelLayout::Mono);
    CHECK_EQ(fromState.controlWires.size(), std::size_t{1});
    CHECK_EQ(fromState.controlWires[0].toParameter, std::string("gain"));

    // A v8 JSON payload with a stored stereo layout still loads, discarding it.
    CHECK(galah::LoadGraphJson(
      "{\"version\": 8, \"nodes\": [{\"id\": 1, \"type\": \"gain\"}], "
      "\"inputs\": [{\"node\": 0, \"port\": 0, \"layout\": \"stereo\"}]}",
      fromJson, error));
    CHECK(fromJson.inputs.size() == 1);
    CHECK(fromJson.inputs[0].layout == galah::ChannelLayout::Mono);
  }

  // Exposed value and output node types are explicit zero-port logic nodes.
  {
    galah::ExposedValueNode exposedValue;
    CHECK_EQ(exposedValue.TypeId(), std::string_view("exposed_value"));
    CHECK_EQ(exposedValue.GetParameterDescs().size(), std::size_t{1});
    CHECK(!exposedValue.HasControlProcessing());

    galah::ExposedOutputNode exposedOutput;
    CHECK_EQ(exposedOutput.TypeId(), std::string_view("exposed_output"));
    CHECK_EQ(exposedOutput.GetParameterDescs().size(), std::size_t{1});
    CHECK_EQ(exposedOutput.GetParameterDescs()[0].id, std::string("value"));
    CHECK(!galah::HasFlag(exposedOutput.GetParameterDescs()[0].flags,
                          galah::ParameterFlags::Output));
    CHECK(!exposedOutput.HasControlProcessing());
  }

  // A display output is driven by a control wire, never a host parameter.
  {
    galah::GraphDesc desc;
    galah::NodeDesc mixer;
    mixer.typeId = "mixer2";
    mixer.parameters = {{"gain0", 1.0}, {"gain1", 0.0}};
    galah::NodeDesc exposedValue;
    exposedValue.typeId = "exposed_value";
    exposedValue.parameters = {{"value", 0.25}};
    galah::NodeDesc exposedOutput;
    exposedOutput.typeId = "exposed_output";
    desc.nodes = {mixer, exposedValue, exposedOutput};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}};
    desc.controlWires = {{1, "value", 2, "value"}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({48000.0, 4});
      const int displayed = FindPath(*compiled.graph, "n2/value");
      CHECK(displayed >= 0);
      compiled.graph->ProcessControl(galah::ProcessContext{0});
      CHECK_NEAR(compiled.graph->GetParameter(displayed), 0.25, 1e-12);
    }
  }

  // Layout query sources publish one Boolean Output parameter and read the
  // graph layout delivered by Compile.
  {
    galah::IsMonoNode isMono;
    galah::IsStereoNode isStereo;
    CHECK_EQ(isMono.TypeId(), std::string_view("is_mono"));
    CHECK_EQ(isStereo.TypeId(), std::string_view("is_stereo"));

    const galah::LogicNodeBase* layoutNodes[2] = {&isMono, &isStereo};

    for (const galah::LogicNodeBase* node : layoutNodes)
    {
      const std::vector<galah::ParameterDesc> descs = node->GetParameterDescs();
      CHECK_EQ(descs.size(), std::size_t{1});
      CHECK_EQ(descs[0].id, std::string("out"));
      CHECK_EQ(descs[0].minValue, 0.0);
      CHECK_EQ(descs[0].maxValue, 1.0);
      CHECK_EQ(descs[0].defaultValue, 0.0);
      CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Output));
      CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Boolean));
      CHECK_EQ(descs[0].valueLabels.size(), std::size_t{2});
      CHECK(!descs[0].description.empty());
    }

    const auto evaluate = [](galah::LogicNodeBase& node, galah::ChannelLayout layout) {
      galah::ParameterStore store;
      store.Resize(1);
      store.Set(0, 0.0);
      node.SetParameterValues(store.Data(0));
      node.SetOutputParameterValues(store.Data(0));
      node.SetGraphInputLayout(layout);
      node.Prepare({48000.0, 16});
      node.ProcessControl(galah::ProcessContext{0});
      return store.Get(0);
    };

    CHECK_EQ(evaluate(isMono, galah::ChannelLayout::Mono), 1.0);
    CHECK_EQ(evaluate(isMono, galah::ChannelLayout::Stereo), 0.0);
    CHECK_EQ(evaluate(isStereo, galah::ChannelLayout::Mono), 0.0);
    CHECK_EQ(evaluate(isStereo, galah::ChannelLayout::Stereo), 1.0);
  }

  // Root graph queries follow the host-supplied external input layout, and a
  // control wire can consume the Boolean output.
  {
    const auto checkRoot = [](galah::ChannelLayout layout, double expectedMono,
                               double expectedStereo) {
      galah::GraphDesc desc;
      desc.nodes = {{.typeId = "is_mono"},
                    {.typeId = "is_stereo"},
                    {.typeId = "scale_offset", .parameters = {{"scale", 10.0}}},
                    {.typeId = "mixer2", .parameters = {{"gain0", 1.0}, {"gain1", 0.0}}}};
      desc.inputs = {{3, 0, layout}};
      desc.outputs = {{3, 0}};
      desc.controlWires = {{1, "out", 2, "input"}};

      galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
      CHECK(compiled.Succeeded());
      if (!compiled.graph)
        return;

      compiled.graph->Prepare({48000.0, 4});
      CHECK(!compiled.graph->ProcessControl(galah::ProcessContext{0}));
      const int monoOut = FindPath(*compiled.graph, "n0/out");
      const int stereoOut = FindPath(*compiled.graph, "n1/out");
      const int scaledOut = FindPath(*compiled.graph, "n2/out");
      CHECK(monoOut >= 0 && stereoOut >= 0 && scaledOut >= 0);
      CHECK_EQ(compiled.graph->GetParameter(monoOut), expectedMono);
      CHECK_EQ(compiled.graph->GetParameter(stereoOut), expectedStereo);
      CHECK_EQ(compiled.graph->GetParameter(scaledOut), expectedStereo * 10.0);
    };

    checkRoot(galah::ChannelLayout::Mono, 1.0, 0.0);
    checkRoot(galah::ChannelLayout::Stereo, 0.0, 1.0);
  }

  // A subgraph reports the external input layout it was compiled with (its
  // declared layout), even when the containing parent graph has a different
  // layout. The inner control pass wires is_stereo into an inner mixer gain;
  // an inner LFO at 90 degrees produces 1.0 at frame 0.
  {
    const auto checkSubgraph = [&](galah::ChannelLayout innerLayout, double expectedOutput) {
      galah::GraphDesc inner;
      inner.nodes = {{.typeId = "is_stereo"},
                     {.typeId = "lfo", .parameters = {{"waveform", 0.0}, {"rate", 1.0}, {"phase", 90.0}}},
                     {.typeId = "mixer2", .parameters = {{"gain0", 1.0}, {"gain1", 0.0}}}};
      inner.wires = {{1, 0, 2, 0}};
      inner.inputs = {{2, 1, innerLayout}};
      inner.outputs = {{2, 0}};
      inner.controlWires = {{0, "out", 2, "gain0"}};

      galah::ProcessorRegistry outerRegistry = MakeRegistry();
      outerRegistry.Register("subgraph", [inner, base = MakeRegistry()](const galah::NodeDesc&) {
        galah::CompileResult compiled = galah::Compile(inner, base);
        return std::move(compiled.graph);
      });

      galah::GraphDesc outer;
      outer.nodes = {{.typeId = "subgraph"}};
      outer.outputs = {{0, 0}};

      galah::CompileResult compiled = galah::Compile(outer, outerRegistry);
      CHECK(compiled.Succeeded());
      if (!compiled.graph)
        return;

      const galah::ChannelLayout outputLayout = compiled.graph->OutputLayout(0);
      compiled.graph->Prepare({48000.0, 4});
      const int channels = galah::ChannelCount(outputLayout);
      double leftOut = 0.0;
      double rightOut = 0.0;
      double* outChannels[2] = {&leftOut, &rightOut};
      galah::AudioBlock outBlock{outChannels, channels, 1};
      galah::AudioBlock* outputs[1] = {&outBlock};
      compiled.graph->Process(galah::ProcessContext{1}, nullptr, outputs);
      CHECK_NEAR(leftOut, expectedOutput, 1e-9);
      if (channels > 1)
        CHECK_NEAR(rightOut, expectedOutput, 1e-9);
    };

    checkSubgraph(galah::ChannelLayout::Mono, 0.0);
    checkSubgraph(galah::ChannelLayout::Stereo, 1.0);
  }
}
