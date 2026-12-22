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
  // A disabled node stays in the document but compiles to silence and has no
  // parameters in the runtime namespace.
  {
    galah::GraphDesc desc;
    desc.nodes = {{.typeId = "gain"}, {.typeId = "svf"}};
    desc.nodes[0].enabled = false;
    desc.wires = {{0, 0, 1, 0}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{1, 0}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (!compiled.graph)
      return;

    compiled.graph->Prepare({48000.0, 8});

    bool hasDisabledParameter = false;

    for (const galah::ParameterInfo& info : compiled.graph->GetParameters())
      hasDisabledParameter = hasDisabledParameter || info.path.rfind("n0/", 0) == 0;

    CHECK(!hasDisabledParameter);
    CHECK_EQ(compiled.graph->GetDescription().nodes[0].enabled, false);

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
