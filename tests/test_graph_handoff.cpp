#include "galah/GainProcessor.h"
#include "galah/GraphHandoff.h"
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
  registry.Register("gain",
                    [](const galah::NodeDesc&) { return std::make_unique<galah::GainProcessor>(galah::ChannelLayout::Mono); });
  return registry;
}

std::unique_ptr<galah::RuntimeGraph> MakeGainGraph(const galah::ProcessorRegistry& registry,
                                                  double gain)
{
  galah::GraphDesc desc;
  desc.nodes = {Node("gain", {{"gain", gain}})};
  desc.inputs = {{0, 0}};
  desc.outputs = {{0, 0}};

  galah::CompileResult compiled = galah::Compile(desc, registry);
  CHECK(compiled.Succeeded());

  if (!compiled.graph)
    return nullptr;

  compiled.graph->Prepare({48000.0, 8});
  return std::move(compiled.graph);
}

double Render(galah::RuntimeGraph& graph, double input)
{
  double in = input;
  double out = 0.0;
  double* inputChannels[1] = {&in};
  double* outputChannels[1] = {&out};
  galah::AudioBlock inputBlock{inputChannels, 1, 1};
  galah::AudioBlock outputBlock{outputChannels, 1, 1};
  galah::AudioBlock* inputs[1] = {&inputBlock};
  galah::AudioBlock* outputs[1] = {&outputBlock};
  graph.Process(galah::ProcessContext{1}, inputs, outputs);
  return out;
}
} // namespace

void RunGraphHandoffChecks()
{
  const galah::ProcessorRegistry registry = MakeRegistry();

  // Nothing published: the audio thread gets null.
  {
    galah::GraphHandoff handoff;
    CHECK(handoff.BeginBlock() == nullptr);
    CHECK(!handoff.HasActive());
  }

  // A published graph is picked up by the next block.
  {
    galah::GraphHandoff handoff;
    std::unique_ptr<galah::RuntimeGraph> graph = MakeGainGraph(registry, 0.5);

    if (!graph)
      return;

    handoff.Publish(std::move(graph));
    CHECK(handoff.HasActive());

    galah::RuntimeGraph* active = handoff.BeginBlock();
    CHECK(active != nullptr);

    if (active != nullptr)
      CHECK_EQ(Render(*active, 4.0), 2.0);
  }

  // A replaced graph is not freed while the block that could still use it is
  // running; the next block releases it.
  {
    galah::GraphHandoff handoff;
    std::unique_ptr<galah::RuntimeGraph> first = MakeGainGraph(registry, 1.0);

    if (!first)
      return;

    handoff.Publish(std::move(first));

    galah::RuntimeGraph* block = handoff.BeginBlock();
    CHECK(block != nullptr);

    if (block != nullptr)
      CHECK_EQ(Render(*block, 3.0), 3.0);

    std::unique_ptr<galah::RuntimeGraph> second = MakeGainGraph(registry, 0.5);

    if (!second)
      return;

    handoff.Publish(std::move(second));
    CHECK_EQ(handoff.NumRetired(), 1);

    // The current block may still be using the old graph.
    handoff.Collect();
    CHECK_EQ(handoff.NumRetired(), 1);

    block = handoff.BeginBlock();
    CHECK(block != nullptr);

    if (block != nullptr)
      CHECK_EQ(Render(*block, 3.0), 1.5);

    handoff.Collect();
    CHECK_EQ(handoff.NumRetired(), 0);
  }
}
