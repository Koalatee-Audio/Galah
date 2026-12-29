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

  // Expanded math, compare, threshold, boolean logic, lookup, remap and
  // stateful control helpers.
  {
    const auto prepare = [](galah::LogicNodeBase& node, galah::ParameterStore& store,
                            const std::vector<std::pair<int, double>>& values = {})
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
    };

    const auto step = [](galah::LogicNodeBase& node, int frames = 0, double tempo = 120.0)
    {
      node.ProcessControl(galah::ProcessContext{frames, tempo});
    };

    // Every added node has a plain-language description and an Output.
    {
      const auto checkNode = [&](std::unique_ptr<galah::LogicNodeBase> node,
                                 std::string_view typeId)
      {
        CHECK_EQ(node->TypeId(), typeId);
        CHECK(node->HasControlProcessing());
        const std::vector<galah::ParameterDesc> descs = node->GetParameterDescs();
        CHECK(!descs.empty());
        bool hasOutput = false;

        for (const galah::ParameterDesc& desc : descs)
        {
          CHECK(!desc.id.empty());
          CHECK(!desc.description.empty());

          if (galah::HasFlag(desc.flags, galah::ParameterFlags::Output))
            hasOutput = true;
        }

        CHECK(hasOutput);
      };

      checkNode(std::make_unique<galah::CompareNode>(), "compare");
      checkNode(std::make_unique<galah::ThresholdNode>(), "threshold");
      checkNode(std::make_unique<galah::LogicOperationNode>(), "logic");
      checkNode(std::make_unique<galah::LookupNode>(), "lookup");
      checkNode(std::make_unique<galah::RemapNode>(), "remap");
      checkNode(std::make_unique<galah::SlewNode>(), "slew");
      checkNode(std::make_unique<galah::LatchNode>(), "latch");
      checkNode(std::make_unique<galah::EdgeNode>(), "edge");
      checkNode(std::make_unique<galah::SampleHoldNode>(), "sample_hold");
      checkNode(std::make_unique<galah::ClockNode>(), "clock");
      checkNode(std::make_unique<galah::CounterNode>(), "counter");
      checkNode(std::make_unique<galah::RandomNode>(), "random");
    }

    // Tempo divisions keep old indices and append longer, dotted, triplet
    // and 1/64 values; multiplier scales the time and Tempo publishes BPM.
    {
      galah::TempoSyncNode tempoSync;
      galah::ParameterStore store;
      const double nan = std::numeric_limits<double>::quiet_NaN();
      prepare(tempoSync, store, {{0, 6.0}});
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 2000.0, 1e-9); // 1/1 whole note
      CHECK_NEAR(store.Get(3), 120.0, 1e-12);
      store.Set(2, 2.0);
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 4000.0, 1e-9);
      store.Set(0, 16.0); // 1/64
      store.Set(2, 1.0);
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 31.25, 1e-9);
      store.Set(0, 7.0); // 1/2
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 1000.0, 1e-9);
      store.Set(0, 10.0); // 1/4 dotted
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 750.0, 1e-9);
      store.Set(0, 11.0); // 1/4 triplet
      step(tempoSync, 0, 120.0);
      CHECK_NEAR(store.Get(1), 1000.0 / 3.0, 1e-9);
      store.Set(2, nan);
      step(tempoSync, 0, 0.0);
      CHECK_NEAR(store.Get(1), 0.0, 1e-12);
      CHECK_NEAR(store.Get(3), 0.0, 1e-12);
    }

    // Expanded unit conversions across amplitude, frequency, time and pitch.
    {
      galah::UnitConversionNode conversion;
      galah::ParameterStore store;
      const double nan = std::numeric_limits<double>::quiet_NaN();
      // Indices: percent0 linear1 db2 hz3 khz4 samples5 ms6 s7 bpm8
      // period_ms9 midi10 semitones11 cents12 ratio13.
      prepare(conversion, store, {{0, 50.0}, {1, 0.0}, {2, 2.0}});
      step(conversion);
      CHECK_NEAR(store.Get(3), 20.0 * std::log10(0.5), 1e-9); // percent -> dB
      store.Set(0, 20.0 * std::log10(0.5));
      store.Set(1, 2.0);
      store.Set(2, 0.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 50.0, 1e-9); // dB -> percent
      store.Set(0, 0.0);
      store.Set(1, 1.0);
      store.Set(2, 2.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), -100.0, 1e-12); // linear 0 -> dB floor

      store.Set(0, 2.0);
      store.Set(1, 3.0);
      store.Set(2, 9.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 500.0, 1e-9); // Hz -> period ms
      store.Set(0, 500.0);
      store.Set(1, 9.0);
      store.Set(2, 3.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 2.0, 1e-9); // period ms -> Hz
      store.Set(0, 120.0);
      store.Set(1, 8.0);
      store.Set(2, 3.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 2.0, 1e-9); // BPM -> Hz
      store.Set(1, 8.0);
      store.Set(2, 9.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 500.0, 1e-9); // BPM -> period ms
      store.Set(0, 69.0);
      store.Set(1, 10.0);
      store.Set(2, 3.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 440.0, 1e-9); // MIDI -> Hz
      store.Set(0, 880.0);
      store.Set(1, 3.0);
      store.Set(2, 10.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 81.0, 1e-9); // Hz -> MIDI
      store.Set(0, 12.0);
      store.Set(1, 11.0);
      store.Set(2, 13.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 2.0, 1e-12); // semitones -> ratio
      store.Set(0, 2.0);
      store.Set(1, 13.0);
      store.Set(2, 12.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 1200.0, 1e-9); // ratio -> cents
      store.Set(0, 1200.0);
      store.Set(1, 12.0);
      store.Set(2, 13.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 2.0, 1e-12); // cents -> ratio
      store.Set(0, 1.0);
      store.Set(1, 7.0);
      store.Set(2, 6.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 1000.0, 1e-9); // seconds -> ms
      store.Set(0, 48000.0);
      store.Set(1, 5.0);
      store.Set(2, 7.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 1.0, 1e-12); // samples -> seconds
      store.Set(0, nan);
      store.Set(1, 3.0);
      store.Set(2, 4.0);
      step(conversion);
      CHECK_NEAR(store.Get(3), 0.0, 1e-12);
    }

    // Expanded math operations, including guards for domain errors.
    {
      galah::MathNode math;
      galah::ParameterStore store;
      const double nan = std::numeric_limits<double>::quiet_NaN();
      const double inf = std::numeric_limits<double>::infinity();

      prepare(math, store, {{0, 4.0}, {1, 3.0}, {2, 5.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 3.0, 1e-12); // Min

      store.Set(0, 5.0);
      step(math);
      CHECK_NEAR(store.Get(3), 5.0, 1e-12); // Max

      store.Set(0, 6.0);
      store.Set(1, -2.5);
      step(math);
      CHECK_NEAR(store.Get(3), 2.5, 1e-12); // Abs

      prepare(math, store, {{0, 7.0}, {1, 2.0}, {2, 3.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 8.0, 1e-12); // Pow

      prepare(math, store, {{0, 8.0}, {1, 0.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 1.0, 1e-12); // Exp

      prepare(math, store, {{0, 9.0}, {1, 1.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 0.0, 1e-12); // Log(1)

      store.Set(1, -1.0);
      step(math);
      CHECK_NEAR(store.Get(3), 0.0, 1e-12); // Log of non-positive

      prepare(math, store, {{0, 10.0}, {1, 9.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 3.0, 1e-12); // Sqrt

      prepare(math, store, {{0, 11.0}, {1, 2.6}});
      step(math);
      CHECK_NEAR(store.Get(3), 3.0, 1e-12); // Round

      prepare(math, store, {{0, 12.0}, {1, -0.4}});
      step(math);
      CHECK_NEAR(store.Get(3), -1.0, 1e-12); // Sign

      prepare(math, store, {{0, 13.0}, {1, 5.5}, {2, 2.0}});
      step(math);
      CHECK_NEAR(store.Get(3), 1.5, 1e-12); // Modulo

      // Non-finite or out-of-domain inputs produce a finite value.
      prepare(math, store, {{0, 7.0}, {1, -2.0}, {2, 0.5}});
      step(math);
      CHECK_NEAR(store.Get(3), 0.0, 1e-12); // Pow negative fractional -> NaN -> 0

      prepare(math, store, {{0, 8.0}, {1, 1000.0}});
      step(math);
      CHECK(std::isfinite(store.Get(3)));

      prepare(math, store, {{0, 0.0}, {1, nan}, {2, inf}});
      step(math);
      CHECK(std::isfinite(store.Get(3)));
    }

    // Comparison operators and non-finite fallback.
    {
      galah::CompareNode compare;
      galah::ParameterStore store;
      const double nan = std::numeric_limits<double>::quiet_NaN();
      prepare(compare, store, {{1, 2.0}, {2, 3.0}});

      step(compare);
      CHECK_EQ(store.Get(3), 0.0); // 2 == 3 false
      store.Set(0, 1.0);
      step(compare);
      CHECK_EQ(store.Get(3), 1.0); // 2 != 3 true
      store.Set(0, 2.0);
      step(compare);
      CHECK_EQ(store.Get(3), 1.0); // 2 < 3
      store.Set(0, 3.0);
      step(compare);
      CHECK_EQ(store.Get(3), 1.0); // 2 <= 3
      store.Set(0, 4.0);
      step(compare);
      CHECK_EQ(store.Get(3), 0.0); // 2 > 3 false
      store.Set(0, 5.0);
      step(compare);
      CHECK_EQ(store.Get(3), 0.0); // 2 >= 3 false
      store.Set(1, 3.0);
      store.Set(2, 3.0);
      store.Set(0, 0.0);
      step(compare);
      CHECK_EQ(store.Get(3), 1.0); // equal
      store.Set(1, nan);
      store.Set(0, 1.0);
      step(compare);
      CHECK_EQ(store.Get(3), 0.0); // non-finite never matches
      CHECK(galah::HasFlag(compare.GetParameterDescs()[3].flags,
                           galah::ParameterFlags::Output));
      CHECK(galah::HasFlag(compare.GetParameterDescs()[3].flags,
                           galah::ParameterFlags::Boolean));
    }

    // Threshold with hysteresis stops chatter and retains state until Reset.
    {
      galah::ThresholdNode threshold;
      galah::ParameterStore store;
      prepare(threshold, store, {{1, 0.5}, {2, 0.2}});
      store.Set(0, 0.4);
      step(threshold);
      CHECK_EQ(store.Get(3), 0.0); // below threshold stays off
      store.Set(0, 0.6);
      step(threshold);
      CHECK_EQ(store.Get(3), 1.0);
      store.Set(0, 0.4);
      step(threshold);
      CHECK_EQ(store.Get(3), 1.0); // still above 0.3: holds on
      store.Set(0, 0.29);
      step(threshold);
      CHECK_EQ(store.Get(3), 0.0);
      store.Set(0, std::numeric_limits<double>::quiet_NaN());
      step(threshold);
      CHECK_EQ(store.Get(3), 0.0);

      galah::ThresholdNode resetThreshold;
      prepare(resetThreshold, store, {{1, 0.5}, {2, 0.2}});
      store.Set(0, 1.0);
      step(resetThreshold);
      CHECK_EQ(store.Get(3), 1.0);
      resetThreshold.Reset();
      step(resetThreshold);
      CHECK_EQ(store.Get(3), 1.0); // high input turns it back on
      store.Set(0, 0.0);
      step(resetThreshold);
      CHECK_EQ(store.Get(3), 0.0);
    }

    // Boolean operations.
    {
      galah::LogicOperationNode logic;
      galah::ParameterStore store;
      prepare(logic, store, {{1, 1.0}, {2, 0.0}});
      step(logic);
      CHECK_EQ(store.Get(3), 0.0); // AND 1,0
      store.Set(0, 1.0);
      step(logic);
      CHECK_EQ(store.Get(3), 1.0); // OR
      store.Set(2, 1.0);
      store.Set(0, 2.0);
      step(logic);
      CHECK_EQ(store.Get(3), 0.0); // XOR 1,1
      store.Set(0, 3.0);
      step(logic);
      CHECK_EQ(store.Get(3), 0.0); // NOT 1
      store.Set(1, 0.0);
      step(logic);
      CHECK_EQ(store.Get(3), 1.0); // NOT 0
      store.Set(1, std::numeric_limits<double>::quiet_NaN());
      store.Set(0, 0.0);
      step(logic);
      CHECK_EQ(store.Get(3), 0.0); // non-finite reads false
    }

    // Lookup selects one of eight stored values and clamps the selector.
    {
      galah::LookupNode lookup;
      galah::ParameterStore store;
      std::vector<std::pair<int, double>> values;

      for (int index = 0; index < 8; ++index)
        values.emplace_back(1 + index, 10.0 * static_cast<double>(index + 1));

      prepare(lookup, store, values);
      store.Set(0, 3.0);
      step(lookup);
      CHECK_NEAR(store.Get(9), 40.0, 1e-12);
      store.Set(0, 9.0);
      step(lookup);
      CHECK_NEAR(store.Get(9), 80.0, 1e-12); // clamped to 7
      store.Set(0, std::numeric_limits<double>::quiet_NaN());
      step(lookup);
      CHECK_NEAR(store.Get(9), 10.0, 1e-12);
      store.Set(3, std::numeric_limits<double>::quiet_NaN());
      store.Set(0, 2.0);
      step(lookup);
      CHECK_NEAR(store.Get(9), 0.0, 1e-12);
    }

    // Remap maps ranges, clamps input, and supports the four curves.
    {
      galah::RemapNode remap;
      galah::ParameterStore store;
      prepare(remap, store, {{0, 0.5}, {1, 0.0}, {2, 1.0}, {3, 10.0}, {4, 20.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), 15.0, 1e-12);
      store.Set(0, 2.0);
      step(remap);
      CHECK_NEAR(store.Get(7), 20.0, 1e-12);
      store.Set(0, -1.0);
      step(remap);
      CHECK_NEAR(store.Get(7), 10.0, 1e-12);

      prepare(remap, store, {{0, 0.5}, {3, 20.0}, {4, 10.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), 15.0, 1e-12); // reversed output range

      prepare(remap, store, {{0, 0.5}, {5, 3.0}, {6, 2.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), 0.25, 1e-12); // Power t^2

      prepare(remap, store, {{0, 0.5}, {5, 1.0}, {6, 1.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), (std::exp(0.5) - 1.0) / (std::exp(1.0) - 1.0), 1e-12);

      prepare(remap, store, {{0, 0.5}, {5, 2.0}, {6, 1.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), std::log(1.0 + (std::exp(1.0) - 1.0) * 0.5), 1e-12);

      prepare(remap, store, {{0, std::numeric_limits<double>::quiet_NaN()},
                             {1, 0.0}, {2, 1.0}, {3, 10.0}, {4, 20.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), 10.0, 1e-12);

      prepare(remap, store, {{0, 0.4}, {1, 5.0}, {2, 5.0}});
      step(remap);
      CHECK_NEAR(store.Get(7), 0.0, 1e-12); // equal input bounds map to output min
    }

    // Slew glides at the configured rates.
    {
      galah::SlewNode slew;
      galah::ParameterStore store;
      prepare(slew, store, {{0, 1.0}, {1, 100.0}, {2, 50.0}});
      step(slew, 2400); // 50 ms of a 100 ms rise
      CHECK_NEAR(store.Get(3), 0.5, 1e-9);
      step(slew, 2400);
      CHECK_NEAR(store.Get(3), 1.0, 1e-9);
      store.Set(0, 0.0);
      step(slew, 1200); // 25 ms of a 50 ms fall
      CHECK_NEAR(store.Get(3), 0.5, 1e-9);
      step(slew, 1200);
      CHECK_NEAR(store.Get(3), 0.0, 1e-9);
      slew.Reset();
      store.Set(0, 1.0);
      store.Set(1, 0.0);
      step(slew, 480);
      CHECK_NEAR(store.Get(3), 1.0, 1e-9); // zero rise time follows immediately
    }

    // Latch remembers set/reset/toggle state.
    {
      galah::LatchNode latch;
      galah::ParameterStore store;
      prepare(latch, store);
      store.Set(0, 1.0);
      step(latch);
      CHECK_EQ(store.Get(3), 1.0);
      store.Set(0, 0.0);
      step(latch);
      CHECK_EQ(store.Get(3), 1.0);
      store.Set(2, 1.0);
      step(latch);
      CHECK_EQ(store.Get(3), 0.0);
      step(latch);
      CHECK_EQ(store.Get(3), 0.0); // held toggle does not flip again
      store.Set(2, 0.0);
      step(latch);
      store.Set(2, 1.0);
      step(latch);
      CHECK_EQ(store.Get(3), 1.0);
      store.Set(1, 1.0);
      store.Set(0, 1.0);
      step(latch);
      CHECK_EQ(store.Get(3), 0.0); // Reset wins over Set
      latch.Reset();
      store.Set(0, 0.0);
      store.Set(1, 0.0);
      store.Set(2, 0.0);
      step(latch);
      CHECK_EQ(store.Get(3), 0.0);
    }

    // Edge emits a one-block pulse for rising, falling or any change.
    {
      galah::EdgeNode edge;
      galah::ParameterStore store;
      prepare(edge, store);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(0, 1.0);
      step(edge);
      CHECK_EQ(store.Get(2), 1.0);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(0, 0.0);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(1, 1.0);
      store.Set(0, 1.0);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(0, 0.0);
      step(edge);
      CHECK_EQ(store.Get(2), 1.0);
      store.Set(1, 2.0);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(0, 1.0);
      step(edge);
      CHECK_EQ(store.Get(2), 1.0);
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
      store.Set(0, 0.0);
      step(edge);
      CHECK_EQ(store.Get(2), 1.0);
      store.Set(0, 0.3); // below 0.5 is false
      step(edge);
      CHECK_EQ(store.Get(2), 0.0);
    }

    // Sample and hold captures on rising trigger edges.
    {
      galah::SampleHoldNode hold;
      galah::ParameterStore store;
      prepare(hold, store, {{0, 5.0}, {1, 0.0}});
      step(hold);
      CHECK_NEAR(store.Get(2), 0.0, 1e-12);
      store.Set(1, 1.0);
      step(hold);
      CHECK_NEAR(store.Get(2), 5.0, 1e-12);
      store.Set(0, 7.0);
      store.Set(1, 0.0);
      step(hold);
      CHECK_NEAR(store.Get(2), 5.0, 1e-12);
      store.Set(1, 1.0);
      step(hold);
      CHECK_NEAR(store.Get(2), 7.0, 1e-12);
      store.Set(0, std::numeric_limits<double>::quiet_NaN());
      store.Set(1, 0.0);
      step(hold);
      store.Set(1, 1.0);
      step(hold);
      CHECK_NEAR(store.Get(2), 0.0, 1e-12);
    }

    // Clock advances phase and pulses once per cycle.
    {
      galah::ClockNode clock;
      galah::ParameterStore store;
      prepare(clock, store, {{0, 2.0}});
      step(clock, 12000); // 0.25 s at 48 kHz = half a cycle at 2 Hz
      CHECK_NEAR(store.Get(2), 0.5, 1e-9);
      CHECK_EQ(store.Get(1), 0.0);
      step(clock, 12000);
      CHECK_EQ(store.Get(1), 1.0);
      CHECK_NEAR(store.Get(2), 0.0, 1e-9);
      step(clock, 4800); // 0.1 s -> 0.2 cycles
      CHECK_EQ(store.Get(1), 0.0);
      CHECK_NEAR(store.Get(2), 0.2, 1e-9);
    }

    // Counter steps and wraps or clamps.
    {
      galah::CounterNode counter;
      galah::ParameterStore store;
      prepare(counter, store, {{2, 0.0}, {3, 2.0}, {4, 1.0}, {5, 0.0}});
      step(counter);
      CHECK_NEAR(store.Get(6), 0.0, 1e-12);
      store.Set(0, 1.0);
      step(counter);
      CHECK_NEAR(store.Get(6), 1.0, 1e-12);
      step(counter);
      CHECK_NEAR(store.Get(6), 1.0, 1e-12); // held trigger does not count twice
      store.Set(0, 0.0);
      step(counter);
      store.Set(0, 1.0);
      step(counter);
      CHECK_NEAR(store.Get(6), 2.0, 1e-12);
      store.Set(0, 0.0);
      step(counter);
      store.Set(0, 1.0);
      step(counter);
      CHECK_NEAR(store.Get(6), 0.0, 1e-12); // wrapped 2 -> 0
      store.Set(0, 0.0);
      step(counter);
      store.Set(1, 1.0);
      step(counter);
      CHECK_NEAR(store.Get(6), 0.0, 1e-12);

      prepare(counter, store, {{2, 0.0}, {3, 2.0}, {4, 1.0}, {5, 1.0}});
      for (int count = 0; count < 4; ++count)
      {
        store.Set(0, 1.0);
        step(counter);
        store.Set(0, 0.0);
        step(counter);
      }
      CHECK_NEAR(store.Get(6), 2.0, 1e-12); // clamped at max
    }

    // Random holds deterministic values refreshed on rising edges.
    {
      galah::RandomNode randomA;
      galah::RandomNode randomB;
      galah::ParameterStore storeA;
      galah::ParameterStore storeB;
      prepare(randomA, storeA, {{0, 0.0}});
      prepare(randomB, storeB, {{0, 0.0}});
      step(randomA);
      step(randomB);
      CHECK_NEAR(storeA.Get(1), 0.0, 1e-12);
      storeA.Set(0, 1.0);
      storeB.Set(0, 1.0);
      step(randomA);
      step(randomB);
      const double first = storeA.Get(1);
      CHECK(first >= -1.0 && first <= 1.0);
      CHECK_NEAR(first, storeB.Get(1), 1e-12);
      step(randomA);
      CHECK_NEAR(storeA.Get(1), first, 1e-12); // held trigger does not change value
      storeA.Set(0, 0.0);
      step(randomA);
      storeA.Set(0, 1.0);
      step(randomA);
      CHECK(std::abs(storeA.Get(1) - first) > 1e-9);

      galah::RandomNode resetRandom;
      galah::ParameterStore resetStore;
      prepare(resetRandom, resetStore, {{0, 0.0}});
      resetStore.Set(0, 1.0);
      step(resetRandom);
      CHECK_NEAR(resetStore.Get(1), first, 1e-12);
    }
  }
}
