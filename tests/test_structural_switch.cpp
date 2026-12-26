#include <memory>
#include <string>
#include <vector>

#include "galah/Gain.h"
#include "galah/GraphJson.h"
#include "galah/GraphState.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/Switch.h"
#include "galah/Logic.h"
#include "test_harness.h"

namespace
{
galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("switch_structural", [](const galah::NodeDesc& node)
                    { return std::make_unique<galah::SwitchProcessor>(
                        galah::SwitchOutputsFromNode(node), true,
                        galah::SwitchSelectFromNode(node)); });
  registry.Register("switch", [](const galah::NodeDesc& node)
                    { return std::make_unique<galah::SwitchProcessor>(
                        galah::SwitchOutputsFromNode(node), false,
                        galah::SwitchSelectFromNode(node)); });
  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LinearGainProcessor>(
                        galah::ChannelLayout::Mono); });
  registry.Register("mixer2", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MixerProcessor>(2); });
  registry.Register("value", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::ValueNode>(); });
  return registry;
}

double RunMono(galah::RuntimeGraph& graph, double input)
{
  double in = input;
  double out = 0.0;
  double* inChannels[1] = {&in};
  double* outChannels[1] = {&out};
  galah::AudioBlock inBlock{inChannels, 1, 1};
  galah::AudioBlock outBlock{outChannels, 1, 1};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  graph.Process(galah::ProcessContext{1}, inPointers, outPointers);
  return out;
}

galah::GraphDesc MakeBranchGraph(double select)
{
  galah::GraphDesc desc;
  galah::NodeDesc sw;
  sw.typeId = "switch_structural";
  sw.parameters = {{"outputs", 2.0}, {"select", select}};
  galah::NodeDesc gainA;
  gainA.typeId = "gain";
  gainA.parameters = {{"gain", 2.0}};
  galah::NodeDesc gainB;
  gainB.typeId = "gain";
  gainB.parameters = {{"gain", 3.0}};
  galah::NodeDesc mix;
  mix.typeId = "mixer2";
  mix.parameters = {{"gain0", 1.0}, {"gain1", 1.0}};
  desc.nodes = {sw, gainA, gainB, mix};
  desc.wires = {{0, 0, 1, 0}, {0, 1, 2, 0}, {1, 0, 3, 0}, {2, 0, 3, 1}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{3, 0}};
  return desc;
}

int FindPath(const galah::RuntimeGraph& graph, const char* path)
{
  for (int index = 0; index < graph.NumParameters(); ++index)
  {
    if (graph.GetParameters()[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}
} // namespace

void RunStructuralSwitchChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // The structural switch type and its select parameter.
  {
    galah::SwitchProcessor processor(3, true);
    CHECK_EQ(std::string(processor.TypeId()), std::string("switch_structural"));
    const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{2});
    CHECK_EQ(descs[0].id, std::string("select"));
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::RequiresPrepare));

    std::vector<bool> active;
    CHECK(processor.StructuralActiveOutputs(active));
    CHECK_EQ(static_cast<int>(active.size()), 3);

    if (active.size() == 3)
    {
      CHECK(active[0]);
      CHECK(!active[1]);
      CHECK(!active[2]);
    }

    galah::SwitchProcessor plain(3, false);
    CHECK(!plain.StructuralActiveOutputs(active));
  }

  // With select A, branch A runs and branch B (reachable only from the
  // inactive output) is compiled to silence with inactive parameters; the
  // shared mixer stays active. Selecting B flips it without shifting paths.
  {
    galah::CompileResult first = galah::Compile(MakeBranchGraph(0.0), registry);
    CHECK(first.Succeeded());
    galah::CompileResult second = galah::Compile(MakeBranchGraph(1.0), registry);
    CHECK(second.Succeeded());

    if (!first.graph || !second.graph)
      return;

    CHECK_EQ(first.graph->NumParameters(), second.graph->NumParameters());
    CHECK(first.graph->IsNodeEnabled(0));
    CHECK(first.graph->IsNodeEnabled(1));
    CHECK(!first.graph->IsNodeEnabled(2));
    CHECK(first.graph->IsNodeEnabled(3));

    CHECK(second.graph->IsNodeEnabled(0));
    CHECK(!second.graph->IsNodeEnabled(1));
    CHECK(second.graph->IsNodeEnabled(2));
    CHECK(second.graph->IsNodeEnabled(3));

    first.graph->Prepare({48000.0, 64});
    second.graph->Prepare({48000.0, 64});

    const int branchA = FindPath(*first.graph, "n1/gain");
    const int branchB = FindPath(*first.graph, "n2/gain");
    const int shared = FindPath(*first.graph, "n3/gain0");
    CHECK(branchA >= 0 && branchB >= 0 && shared >= 0);

    if (branchA >= 0 && branchB >= 0 && shared >= 0)
    {
      CHECK(first.graph->GetParameters()[static_cast<std::size_t>(branchA)].active);
      CHECK(!first.graph->GetParameters()[static_cast<std::size_t>(branchB)].active);
      CHECK(first.graph->GetParameters()[static_cast<std::size_t>(shared)].active);

      CHECK(!second.graph->GetParameters()[static_cast<std::size_t>(branchA)].active);
      CHECK(second.graph->GetParameters()[static_cast<std::size_t>(branchB)].active);
      CHECK(second.graph->GetParameters()[static_cast<std::size_t>(shared)].active);

      CHECK_EQ(second.graph->GetParameters()[static_cast<std::size_t>(branchA)].path,
               std::string("n1/gain"));
      CHECK_EQ(second.graph->GetParameters()[static_cast<std::size_t>(branchB)].path,
               std::string("n2/gain"));
    }

    CHECK_NEAR(RunMono(*first.graph, 1.0), 2.0, 1e-9);
    CHECK_NEAR(RunMono(*second.graph, 1.0), 3.0, 1e-9);
  }

  // The node type and its parameters round-trip through both graph codecs.
  {
    const galah::GraphDesc graph = MakeBranchGraph(1.0);
    galah::GraphStateError error;
    galah::GraphDesc fromJson;

    CHECK(galah::LoadGraphJson(galah::SaveGraphJson(graph), fromJson, error));
    CHECK_EQ(fromJson.nodes[0].typeId, std::string("switch_structural"));

    galah::GraphDesc fromState;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), fromState, error));
    CHECK_EQ(fromState.nodes[0].typeId, std::string("switch_structural"));

    if (!fromState.nodes[0].parameters.empty())
    {
      CHECK_EQ(fromState.nodes[0].parameters[1].id, std::string("select"));
      CHECK_EQ(fromState.nodes[0].parameters[1].value, 1.0);
    }
  }

  // A plain switch does not structurally disable anything: every branch
  // stays compiled and active.
  {
    galah::GraphDesc desc = MakeBranchGraph(0.0);
    desc.nodes[0].typeId = "switch";
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      for (int node = 0; node < 4; ++node)
        CHECK(compiled.graph->IsNodeEnabled(node));
    }
  }

  // A control wire into a switch's select follows the switch's output count
  // (labels and max narrowed from the type's full eight ports).
  {
    galah::GraphDesc desc;
    galah::NodeDesc value;
    value.typeId = "value";
    value.parameters = {{"value", 2.7}};
    galah::NodeDesc sw;
    sw.typeId = "switch";
    sw.parameters = {{"outputs", 2.0}, {"select", 0.0}};
    desc.nodes = {sw, value};
    desc.inputs = {{0, 0}};
    desc.outputs = {{0, 0}, {0, 1}};
    desc.controlWires = {{1, "value", 0, "select"}};

    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      galah::RuntimeGraph& graph = *compiled.graph;
      graph.Prepare({48000.0, 4});
      const int select = FindPath(graph, "n0/select");
      const int source = FindPath(graph, "n1/value");
      CHECK(select >= 0 && source >= 0);

      graph.ProcessControl(galah::ProcessContext{0});
      CHECK_EQ(graph.GetParameter(select), 1.0);

      graph.SetParameter(source, 1.6);
      graph.ProcessControl(galah::ProcessContext{0});
      CHECK_EQ(graph.GetParameter(select), 1.0);

      graph.SetParameter(source, 0.4);
      graph.ProcessControl(galah::ProcessContext{0});
      CHECK_EQ(graph.GetParameter(select), 0.0);

      graph.SetParameter(source, -3.0);
      graph.ProcessControl(galah::ProcessContext{0});
      CHECK_EQ(graph.GetParameter(select), 0.0);
    }
  }
}
