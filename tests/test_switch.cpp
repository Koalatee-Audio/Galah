#include "galah/Switch.h"

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include "galah/Delay.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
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
  registry.Register("switch", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SwitchProcessor>(); });
  registry.Register("router", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::RouterProcessor>(); });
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

int FindParam(const galah::RuntimeGraph& graph, const char* path)
{
  const std::vector<galah::ParameterInfo>& parameters = graph.GetParameters();

  for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
  {
    if (parameters[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}
} // namespace

void RunSwitchChecks()
{
  // The switch gates one output and silences the other.
  {
    galah::SwitchProcessor processor;
    galah::ParameterStore store;
    store.Resize(1);
    store.Set(0, 0.0);
    processor.SetParameterValues(store.Data(0));

    std::vector<double> in = {1.0, 2.0};
    double outA[2] = {};
    double outB[2] = {};
    double* inChannels[1] = {in.data()};
    double* aChannels[1] = {outA};
    double* bChannels[1] = {outB};
    galah::AudioBlock inBlock{inChannels, 1, 2};
    galah::AudioBlock aBlock{aChannels, 1, 2};
    galah::AudioBlock bBlock{bChannels, 1, 2};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[2] = {&aBlock, &bBlock};

    processor.Process({2}, inputs, outputs);
    CHECK_NEAR(outA[0], 1.0, 1e-12);
    CHECK_NEAR(outB[0], 0.0, 1e-12);

    store.Set(0, 1.0);
    processor.Process({2}, inputs, outputs);
    CHECK_NEAR(outA[1], 0.0, 1e-12);
    CHECK_NEAR(outB[1], 2.0, 1e-12);
  }

  // The router picks one of two inputs.
  {
    galah::RouterProcessor processor;
    galah::ParameterStore store;
    store.Resize(1);
    store.Set(0, 0.0);
    processor.SetParameterValues(store.Data(0));

    double inA[1] = {3.0};
    double inB[1] = {5.0};
    double out[1] = {};
    double* aChannels[1] = {inA};
    double* bChannels[1] = {inB};
    double* outChannels[1] = {out};
    galah::AudioBlock aBlock{aChannels, 1, 1};
    galah::AudioBlock bBlock{bChannels, 1, 1};
    galah::AudioBlock outBlock{outChannels, 1, 1};
    galah::AudioBlock* inputs[2] = {&aBlock, &bBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};

    processor.Process({1}, inputs, outputs);
    CHECK_NEAR(out[0], 3.0, 1e-12);

    store.Set(0, 1.0);
    processor.Process({1}, inputs, outputs);
    CHECK_NEAR(out[0], 5.0, 1e-12);
  }

  // The port count is configurable: four outputs, one selected.
  {
    galah::SwitchProcessor processor(4);
    const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{2});
    CHECK_EQ(descs[0].id, std::string("select"));
    // The full range is declared; the node's count narrows it for editors.
    CHECK_EQ(descs[0].maxValue, static_cast<double>(galah::kMaxSwitchPorts - 1));
    CHECK_EQ(descs[0].valueLabels.size(), static_cast<std::size_t>(galah::kMaxSwitchPorts));
    CHECK_EQ(descs[0].countParameter, std::string("outputs"));
    CHECK_EQ(descs[1].id, std::string("outputs"));
    CHECK_EQ(descs[1].defaultValue, 4.0);

    galah::ParameterStore store;
    store.Resize(2);
    store.Set(0, 2.0);
    store.Set(1, 4.0);
    processor.SetParameterValues(store.Data(0));

    std::vector<double> in = {1.0, 2.0};
    double out[4][2] = {};
    double* inChannels[1] = {in.data()};
    double* out0[1] = {out[0]};
    double* out1[1] = {out[1]};
    double* out2[1] = {out[2]};
    double* out3[1] = {out[3]};
    galah::AudioBlock inBlock{inChannels, 1, 2};
    galah::AudioBlock outBlocks[4] = {{out0, 1, 2}, {out1, 1, 2}, {out2, 1, 2}, {out3, 1, 2}};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[4] = {&outBlocks[0], &outBlocks[1], &outBlocks[2], &outBlocks[3]};

    processor.Process({2}, inputs, outputs);
    CHECK_NEAR(out[2][1], 2.0, 1e-12);
    CHECK_NEAR(out[0][1] + out[1][1] + out[3][1], 0.0, 1e-12);
  }

  // The router mirrors it, and the node's parameter picks the count.
  {
    galah::RouterProcessor processor(4);
    galah::NodeDesc node;
    node.typeId = "router";
    node.parameters = {{"inputs", 3.0}};
    CHECK_EQ(galah::RouterInputsFromNode(node), 3);
    CHECK_EQ(galah::RouterInputsFromNode(galah::NodeDesc{.typeId = "router"}), 2);
    CHECK_EQ(galah::SwitchOutputsFromNode(galah::NodeDesc{.typeId = "switch", .parameters = {{"outputs", 99.0}}}),
             galah::kMaxSwitchPorts);

    galah::ParameterStore store;
    store.Resize(2);
    store.Set(0, 3.0);
    processor.SetParameterValues(store.Data(0));

    double in[4][1] = {{1.0}, {2.0}, {3.0}, {4.0}};
    double output[1] = {};
    double* in0[1] = {in[0]};
    double* in1[1] = {in[1]};
    double* in2[1] = {in[2]};
    double* in3[1] = {in[3]};
    double* outChannels[1] = {output};
    galah::AudioBlock inBlocks[4] = {{in0, 1, 1}, {in1, 1, 1}, {in2, 1, 1}, {in3, 1, 1}};
    galah::AudioBlock outBlock{outChannels, 1, 1};
    galah::AudioBlock* inputs[4] = {&inBlocks[0], &inBlocks[1], &inBlocks[2], &inBlocks[3]};
    galah::AudioBlock* outputs[1] = {&outBlock};

    processor.Process({1}, inputs, outputs);
    CHECK_NEAR(output[0], 4.0, 1e-12);
  }

  // A switch around a delayed branch, back through the router: latency
  // compensation aligns the paths, so the selection does not change the result.
  {
    galah::GraphDesc desc;
    desc.nodes = {Node("switch"), Node("delay16", {{"delay", 8.0}}), Node("router")};
    desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}, {0, 1, 2, 1}};
    desc.inputs = {{0, 0}};
    desc.outputs = {{2, 0}};

    galah::CompileResult compiled = galah::Compile(desc, MakeRegistry());
    CHECK(compiled.Succeeded());

    if (!compiled.graph)
      return;

    galah::RuntimeGraph& graph = *compiled.graph;
    graph.Prepare({48000.0, 64});
    CHECK_EQ(graph.LatencySamples(), 8);

    const int switchSelect = FindParam(graph, "n0/select");
    const int routerSelect = FindParam(graph, "n2/select");
    CHECK(switchSelect >= 0);
    CHECK(routerSelect >= 0);

    std::vector<double> input(64, 0.0);
    input[0] = 1.0;

    graph.SetParameter(switchSelect, 0.0);
    graph.SetParameter(routerSelect, 0.0);
    graph.Reset();
    const std::vector<double> throughDelay = RunMono(graph, input);

    graph.SetParameter(switchSelect, 1.0);
    graph.SetParameter(routerSelect, 1.0);
    graph.Reset();
    const std::vector<double> direct = RunMono(graph, input);

    for (std::size_t index = 0; index < throughDelay.size(); ++index)
      CHECK_NEAR(throughDelay[index], direct[index], 1e-12);

    // Both are the impulse delayed by the branch's latency.
    CHECK_NEAR(throughDelay[8], 1.0, 1e-12);
  }
}
