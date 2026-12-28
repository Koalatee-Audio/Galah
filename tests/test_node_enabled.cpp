#include <memory>
#include <string>
#include <vector>

#include "galah/Gain.h"
#include "galah/GraphJson.h"
#include "galah/GraphState.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/SvfProcessor.h"
#include "test_harness.h"

namespace
{
galah::ProcessorRegistry MakeRegistry()
{
  galah::ProcessorRegistry registry;
  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DecibelGainProcessor>(
                        galah::ChannelLayout::Mono); });
  registry.Register("svf", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SvfProcessor>(); });
  return registry;
}
} // namespace

void RunNodeEnabledChecks()
{
  // A disabled node stays in the document but compiles to silence. Its
  // parameters stay in the runtime namespace (inactive), so disabling and
  // re-enabling a branch never shifts a path or its index.
  {
    galah::GraphDesc desc;
    desc.nodes = {{.typeId = "gain"}, {.typeId = "svf"}};
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    galah::CompileResult enabled = galah::Compile(desc, MakeRegistry());
    CHECK(enabled.Succeeded());

    desc.nodes[0].enabled = false;
    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (!compiled.graph || !enabled.graph)
      return;

    compiled.graph->Prepare({48000.0, 8});
    enabled.graph->Prepare({48000.0, 8});

    // Same namespace positions: same path and index in both graphs.
    CHECK_EQ(compiled.graph->GetParameters().size(), enabled.graph->GetParameters().size());

    bool hasInactive = false;

    for (int index = 0; index < compiled.graph->NumParameters(); ++index)
    {
      const galah::ParameterInfo& disabledInfo =
        compiled.graph->GetParameters()[static_cast<std::size_t>(index)];
      const galah::ParameterInfo& enabledInfo =
        enabled.graph->GetParameters()[static_cast<std::size_t>(index)];
      CHECK_EQ(disabledInfo.path, enabledInfo.path);
      CHECK_EQ(disabledInfo.index, enabledInfo.index);
      CHECK_EQ(disabledInfo.active, disabledInfo.node != 0);
      CHECK(enabledInfo.active);
      hasInactive = hasInactive || !disabledInfo.active;
    }

    CHECK(hasInactive);

    std::vector<double> input(8, 1.0);
    std::vector<double> output(8, 1.0);
    double* inChannels[1] = {input.data()};
    double* outChannels[1] = {output.data()};
    galah::AudioBlock inBlock{inChannels, 1, 8};
    galah::AudioBlock outBlock{outChannels, 1, 8};
    galah::AudioBlock* inPointers[1] = {&inBlock};
    galah::AudioBlock* outPointers[1] = {&outBlock};
    compiled.graph->Process({8}, inPointers, outPointers);

    for (const double value : output)
      CHECK_NEAR(value, 0.0, 1e-12);
  }

  // The enabled flag round-trips through both graph codecs.
  {
    galah::GraphDesc graph;
    graph.nodes = {{.typeId = "gain"}, {.typeId = "svf"}};
    graph.nodes[1].enabled = false;

    galah::GraphStateError error;
    galah::GraphDesc fromJson;
    CHECK(galah::LoadGraphJson(galah::SaveGraphJson(graph), fromJson, error));
    CHECK(fromJson.nodes[0].enabled);
    CHECK(!fromJson.nodes[1].enabled);

    galah::GraphDesc fromChunk;
    CHECK(galah::LoadGraphState(galah::SaveGraphState(graph), fromChunk, error));
    CHECK(fromChunk.nodes[0].enabled);
    CHECK(!fromChunk.nodes[1].enabled);
  }
}
