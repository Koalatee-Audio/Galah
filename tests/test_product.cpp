#include "galah/Product.h"

#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "galah/Gain.h"
#include "galah/GraphJson.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/SvfProcessor.h"
#include "test_harness.h"

namespace
{
/** Test processor whose one parameter is read in Prepare(). */
class PrepareParamProcessor final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "prepare_param"; }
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
    galah::ParameterDesc desc;
    desc.id = "length";
    desc.name = "Length";
    desc.minValue = 0.0;
    desc.maxValue = 1000.0;
    desc.defaultValue = 10.0;
    desc.flags = galah::ParameterFlags::RequiresPrepare;
    return {desc};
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
  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DecibelGainProcessor>(
                        galah::ChannelLayout::Mono); });
  registry.Register("svf", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SvfProcessor>(); });
  return registry;
}

galah::GraphDesc MakeGraph()
{
  galah::GraphDesc graph;
  graph.nodes = {{.typeId = "gain"}, {.typeId = "svf"}};
  graph.wires = {{0, 0, 1, 0}};
  graph.inputs = {{0, 0}};
  graph.outputs = {{1, 0}};
  return graph;
}

galah::ProductDescriptor MakeDescriptor()
{
  galah::ProductDescriptor descriptor;
  descriptor.graph = MakeGraph();

  galah::ExposedParameter drive;
  drive.id = "drive";
  drive.path = "n0/gain";
  drive.name = "Drive";
  drive.group = "Gain";
  drive.minValue = -24.0;
  drive.maxValue = 24.0;
  drive.defaultValue = 6.0;
  drive.unit = "dB";
  descriptor.parameters.push_back(drive);

  galah::ExposedParameter tone;
  tone.id = "tone";
  tone.path = "n1/frequency";
  tone.name = "Tone";
  tone.minValue = 200.0;
  tone.maxValue = 8000.0;
  tone.defaultValue = 1200.0;
  tone.unit = "Hz";
  tone.skew = 0.5;
  tone.flags = galah::ParameterFlags::Stepped;
  descriptor.parameters.push_back(tone);

  galah::Macro macro;
  macro.id = "brightness";
  macro.name = "Brightness";
  macro.targets = {{"n1/q", 1.0, 0.0}};
  descriptor.macros.push_back(macro);

  descriptor.calculations.push_back({"n1/q", "tempo_sync", {{"division", "1/32"}}});

  descriptor.product.name = "Bin Chicken";
  descriptor.product.manufacturer = "Koalatee Audio";
  descriptor.product.uniqueId = "BnCk";
  descriptor.product.formats = {"app", "vst3"};
  return descriptor;
}
} // namespace

void RunProductChecks()
{
  // Round-trip through JSON keeps every entry.
  {
    const galah::ProductDescriptor descriptor = MakeDescriptor();
    const std::string json = galah::SaveProductJson(descriptor);

    galah::ProductDescriptor loaded;
    galah::ProductError error;
    CHECK(galah::LoadProductJson(json, loaded, error));
    CHECK_EQ(loaded.parameters.size(), std::size_t{2});
    CHECK_EQ(loaded.parameters[0].id, std::string("drive"));
    CHECK_EQ(loaded.parameters[0].path, std::string("n0/gain"));
    CHECK_EQ(loaded.parameters[0].unit, std::string("dB"));
    CHECK_EQ(loaded.parameters[1].flags, galah::ParameterFlags::Stepped);
    CHECK_EQ(loaded.parameters[1].skew, 0.5);
    CHECK_EQ(loaded.macros.size(), std::size_t{1});
    CHECK_EQ(loaded.macros[0].targets.size(), std::size_t{1});
    CHECK_EQ(loaded.macros[0].targets[0].path, std::string("n1/q"));
    CHECK_EQ(loaded.calculations.size(), std::size_t{1});
    CHECK_EQ(loaded.calculations[0].arguments.at("division"), std::string("1/32"));
    CHECK_EQ(loaded.product.name, std::string("Bin Chicken"));
    CHECK_EQ(loaded.product.uniqueId, std::string("BnCk"));
    CHECK_EQ(loaded.product.formats.size(), std::size_t{2});
    CHECK_EQ(loaded.graph.nodes.size(), std::size_t{2});
  }

  // A valid descriptor passes validation, with and without the graph.
  {
    const galah::ProductDescriptor descriptor = MakeDescriptor();
    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateProduct(descriptor, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{0});

    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());
    CHECK(galah::ValidateProduct(descriptor, compiled.graph.get(), errors));
    CHECK_EQ(errors.size(), std::size_t{0});
  }

  // Validation against the graph catches stale paths and widened domains.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());

    descriptor.parameters[0].path = "n9/gain";
    // The Svf frequency domain starts at 0; -1 would widen it.
    descriptor.parameters[1].minValue = -1.0;

    std::vector<galah::ProductError> errors;
    CHECK(!galah::ValidateProduct(descriptor, compiled.graph.get(), errors));
    CHECK_EQ(errors.size(), std::size_t{2});
  }

  // A parameter in a disabled branch is inactive, not an error.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.graph.nodes[0].enabled = false;

    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());

    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateProduct(descriptor, compiled.graph.get(), errors));
    CHECK_EQ(errors.size(), std::size_t{0});
  }

  // Duplicate ids and paths, and a bad range, fail without a graph too.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.parameters[1].id = descriptor.parameters[0].id;
    descriptor.parameters[1].path = descriptor.parameters[0].path;
    descriptor.parameters[0].defaultValue = 100.0;

    std::vector<galah::ProductError> errors;
    CHECK(!galah::ValidateProduct(descriptor, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{3});
  }

  // Loading rejects malformed documents and keeps the target on failure.
  {
    galah::ProductDescriptor target;
    target.product.name = "keep";
    galah::ProductError error;

    CHECK(!galah::LoadProductJson("[]", target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 99}", target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 1}", target, error));
    CHECK_EQ(target.product.name, std::string("keep"));
  }

  // Section type errors name the section.
  {
    const std::string graph = galah::SaveGraphJson(MakeGraph());
    galah::ProductDescriptor target;
    galah::ProductError error;

    CHECK(!galah::LoadProductJson("{\"version\": 1, \"graph\": " + graph +
                                    ", \"parameters\": 5}",
                                  target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 1, \"graph\": " + graph +
                                    ", \"macros\": 5}",
                                  target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 1, \"graph\": " + graph +
                                    ", \"product\": 5}",
                                  target, error));
  }

  // Note divisions are shared by the calculation and the UI labels.
  {
    CHECK_NEAR(galah::NoteDivisionFraction("1/4"), 0.25, 1e-12);
    CHECK_NEAR(galah::NoteDivisionFraction("1/8."), 0.1875, 1e-12);
    CHECK_NEAR(galah::NoteDivisionFraction("1/8t"), 1.0 / 12.0, 1e-12);
    CHECK_EQ(galah::NoteDivisionFraction("1/7x"), 0.0);
  }

  // Calculations resolve once, then write per tempo: a 1/32 note at 120 BPM
  // is 62.5 ms.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());

    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));
    CHECK(error.empty());

    calculations.Process(*compiled.graph, 120.0);
    const int index = galah::FindParameterIndex(*compiled.graph, "n1/q");
    CHECK(index >= 0);
    CHECK_NEAR(compiled.graph->GetParameter(index), 62.5, 1e-9);
  }

  // Unit conversion: a linear source turned into dB.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.calculations.clear();
    descriptor.calculations.push_back(
      {"n1/q", "unit_conversion", {{"source", "n0/gain"}, {"from", "linear"}, {"to", "db"}}});

    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());

    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));

    const int source = galah::FindParameterIndex(*compiled.graph, "n0/gain");
    const int target = galah::FindParameterIndex(*compiled.graph, "n1/q");
    CHECK(source >= 0);
    CHECK(target >= 0);

    compiled.graph->SetParameter(source, 2.0);
    calculations.Process(*compiled.graph, 120.0);
    CHECK_NEAR(compiled.graph->GetParameter(target), 20.0 * std::log10(2.0), 1e-9);
  }

  // Time conversion uses the sample rate: 480 samples at 48 kHz is 10 ms.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.calculations.clear();
    descriptor.calculations.push_back({"n1/frequency", "unit_conversion",
                                       {{"source", "n0/gain"},
                                        {"from", "samples"},
                                        {"to", "ms"}}});

    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));

    compiled.graph->SetParameter(galah::FindParameterIndex(*compiled.graph, "n0/gain"), 480.0);
    calculations.Process(*compiled.graph, 120.0);
    CHECK_NEAR(
      compiled.graph->GetParameter(galah::FindParameterIndex(*compiled.graph, "n1/frequency")),
      10.0, 1e-9);
  }

  // An unknown division is reported, not silently skipped.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.calculations[0].arguments["division"] = "1/7x";
    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());

    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(!calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));
    CHECK(!error.empty());
  }

  // An unknown flag is a load error, not a silently dropped bit.
  {
    std::string json = galah::SaveProductJson(MakeDescriptor());
    const std::string from = "\"stepped\"";
    const std::size_t position = json.find(from);
    CHECK(position != std::string::npos);
    json.replace(position, from.size(), "\"nope\"");

    galah::ProductDescriptor target;
    galah::ProductError error;
    CHECK(!galah::LoadProductJson(json, target, error));
    CHECK(!error.message.empty());
  }

  // A calculation never widens the target's declared domain: n1/mode is
  // [0, 7], so a 1/4 note at 120 BPM (500 ms) lands on 7, not 500.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.calculations.clear();
    descriptor.calculations.push_back({"n1/mode", "tempo_sync", {{"division", "1/4"}}});

    const galah::CompileResult compiled = galah::Compile(descriptor.graph, MakeRegistry());
    CHECK(compiled.Succeeded());

    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));
    calculations.Process(*compiled.graph, 120.0);
    CHECK_NEAR(compiled.graph->GetParameter(galah::FindParameterIndex(*compiled.graph, "n1/mode")),
               7.0, 1e-12);
  }

  // A macro target is clamped to its declared domain too (mode again).
  {
    const galah::CompileResult compiled = galah::Compile(MakeGraph(), MakeRegistry());
    CHECK(compiled.Succeeded());

    galah::Macro macro;
    macro.id = "mode";
    macro.targets = {{"n1/mode", 10.0, 0.0}};
    CHECK(!galah::ApplyMacro(macro, 1.0, *compiled.graph));
    CHECK_NEAR(compiled.graph->GetParameter(galah::FindParameterIndex(*compiled.graph, "n1/mode")),
               7.0, 1e-12);
  }

  // A changed RequiresPrepare target is reported once, so the runtime can
  // rebuild the graph; an unchanged value is not.
  {
    galah::ProcessorRegistry registry = MakeRegistry();
    registry.Register("prepare_param", [](const galah::NodeDesc&)
                      { return std::make_unique<PrepareParamProcessor>(); });

    galah::GraphDesc graph;
    graph.nodes = {{.typeId = "gain"}, {.typeId = "prepare_param"}};
    graph.wires = {{0, 0, 1, 0}};
    graph.inputs = {{0, 0}};
    graph.outputs = {{1, 0}};

    galah::ProductDescriptor descriptor;
    descriptor.graph = graph;
    descriptor.calculations.push_back({"n1/length", "tempo_sync", {{"division", "1/4"}}});

    const galah::CompileResult compiled = galah::Compile(graph, registry);
    CHECK(compiled.Succeeded());

    galah::CalculationRuntime calculations;
    std::string error;
    CHECK(calculations.Prepare(descriptor, *compiled.graph, 48000.0, error));
    CHECK(calculations.Process(*compiled.graph, 120.0));  // 500 ms: first change
    CHECK(!calculations.Process(*compiled.graph, 120.0)); // same value: no rebuild
    CHECK(calculations.Process(*compiled.graph, 60.0));   // tempo change
  }
}
