#include "galah/Product.h"

#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "galah/Gain.h"
#include "galah/GraphJson.h"
#include "galah/Logic.h"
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
    CHECK(json.find("\"version\": 3") != std::string::npos);

    galah::ProductDescriptor loaded;
    galah::ProductError error;
    CHECK(galah::LoadProductJson(json, loaded, error));
    CHECK_EQ(loaded.parameters.size(), std::size_t{2});
    CHECK_EQ(loaded.parameters[0].id, std::string("drive"));
    CHECK_EQ(loaded.parameters[0].path, std::string("n0/gain"));
    CHECK_EQ(loaded.parameters[0].unit, std::string("dB"));
    CHECK_EQ(loaded.parameters[1].flags, galah::ParameterFlags::Stepped);
    CHECK_EQ(loaded.parameters[1].skew, 0.5);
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
    CHECK(!galah::IsParameterActive(*compiled.graph, "n0/gain"));
    CHECK(galah::IsParameterActive(*compiled.graph, "n1/frequency"));
    CHECK(!galah::IsParameterActive(*compiled.graph, "n9/gain"));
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
    CHECK(!galah::LoadProductJson("{\"version\": 4}", target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 3}", target, error));
    CHECK_EQ(target.product.name, std::string("keep"));
  }

  // Section type errors name the section.
  {
    const std::string graph = galah::SaveGraphJson(MakeGraph());
    galah::ProductDescriptor target;
    galah::ProductError error;

    CHECK(!galah::LoadProductJson("{\"version\": 3, \"graph\": " + graph +
                                   ", \"parameters\": 5}",
                                  target, error));
    CHECK(!galah::LoadProductJson("{\"version\": 3, \"graph\": " + graph +
                                   ", \"product\": 5}",
                                  target, error));
  }

  // Exposed display scale is part of the descriptor (v3); a v2 descriptor
  // without the field loads with the neutral scale 1.0.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    galah::ExposedParameter gain;
    gain.id = "gain";
    gain.path = "n0/gain";
    gain.name = "Gain";
    gain.minValue = 0.0;
    gain.maxValue = 1.0;
    gain.defaultValue = 0.5;
    gain.unit = "%";
    gain.displayScale = 100.0;
    descriptor.parameters = {gain};

    const std::string json = galah::SaveProductJson(descriptor);
    CHECK(json.find("\"displayScale\": 100.0") != std::string::npos);

    galah::ProductDescriptor loaded;
    galah::ProductError error;
    CHECK(galah::LoadProductJson(json, loaded, error));
    CHECK_EQ(loaded.parameters.size(), std::size_t{1});

    if (loaded.parameters.size() == 1)
    {
      CHECK_EQ(loaded.parameters[0].displayScale, 100.0);
      CHECK_EQ(loaded.parameters[0].unit, std::string("%"));
    }

    std::string legacy = json;
    const std::string version = "\"version\": 3";
    const std::size_t versionPos = legacy.find(version);
    CHECK(versionPos != std::string::npos);

    if (versionPos != std::string::npos)
      legacy.replace(versionPos, version.size(), "\"version\": 2");

    const std::string scale = "\"displayScale\": 100.0,";
    const std::size_t scalePos = legacy.find(scale);
    CHECK(scalePos != std::string::npos);

    if (scalePos != std::string::npos)
      legacy.erase(scalePos, scale.size());

    galah::ProductDescriptor migrated;
    CHECK(galah::LoadProductJson(legacy, migrated, error));
    CHECK_EQ(migrated.parameters.size(), std::size_t{1});

    if (migrated.parameters.size() == 1)
      CHECK_EQ(migrated.parameters[0].displayScale, 1.0);
  }

  // A non-positive or non-finite display scale is a validation error.
  {
    galah::ProductDescriptor descriptor = MakeDescriptor();
    descriptor.parameters[0].displayScale = 0.0;
    descriptor.parameters[1].displayScale =
      std::numeric_limits<double>::quiet_NaN();

    std::vector<galah::ProductError> errors;
    CHECK(!galah::ValidateProduct(descriptor, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{2});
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

  // Host domain classification: Boolean is a toggle, a labelled stepped
  // integer range is a choice (labels follow the range, default snaps), and
  // anything else stays continuous.
  {
    galah::ExposedParameter toggle;
    toggle.flags =
      galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean;
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.defaultValue = 0.7;
    const galah::HostParameterDomain toggleDomain =
      galah::HostParameterDomainOf(toggle);
    CHECK(toggleDomain.kind == galah::HostParameterDomain::Kind::Toggle);
    CHECK_EQ(toggleDomain.defaultValue, 1.0);
    CHECK_EQ(toggleDomain.valueLabels.size(), std::size_t{2});

    if (toggleDomain.valueLabels.size() == 2)
    {
      CHECK_EQ(toggleDomain.valueLabels[0], std::string("Off"));
      CHECK_EQ(toggleDomain.valueLabels[1], std::string("On"));
    }

    galah::ExposedParameter choice;
    choice.flags = galah::ParameterFlags::Stepped;
    choice.valueLabels = {"One", "Two", "Three"};
    choice.minValue = 1.0;
    choice.maxValue = 3.0;
    choice.defaultValue = 99.0;
    const galah::HostParameterDomain choiceDomain =
      galah::HostParameterDomainOf(choice);
    CHECK(choiceDomain.kind == galah::HostParameterDomain::Kind::Choice);
    CHECK_EQ(choiceDomain.minValue, 1.0);
    CHECK_EQ(choiceDomain.maxValue, 3.0);
    CHECK_EQ(choiceDomain.defaultValue, 3.0);
    CHECK_EQ(choiceDomain.valueLabels.size(), std::size_t{3});

    // A range narrower than the label list truncates the choice domain.
    galah::ExposedParameter truncated;
    truncated.flags = galah::ParameterFlags::Stepped;
    truncated.valueLabels = {"A", "B", "C"};
    truncated.minValue = 0.0;
    truncated.maxValue = 1.0;
    truncated.defaultValue = 1.9;
    const galah::HostParameterDomain truncatedDomain =
      galah::HostParameterDomainOf(truncated);
    CHECK(truncatedDomain.kind == galah::HostParameterDomain::Kind::Choice);
    CHECK_EQ(truncatedDomain.maxValue, 1.0);
    CHECK_EQ(truncatedDomain.defaultValue, 1.0);
    CHECK_EQ(truncatedDomain.valueLabels.size(), std::size_t{2});

    galah::ExposedParameter fractional;
    fractional.flags = galah::ParameterFlags::Stepped;
    fractional.valueLabels = {"A", "B"};
    fractional.minValue = 0.0;
    fractional.maxValue = 0.5;
    fractional.defaultValue = 0.0;
    CHECK(galah::HostParameterDomainOf(fractional).kind ==
          galah::HostParameterDomain::Kind::Continuous);
  }

  // Exposed flags and value labels round-trip through the product codec.
  {
    galah::ExposedParameter toggle;
    toggle.id = "bypass";
    toggle.path = "n0/value";
    toggle.name = "Bypass";
    toggle.minValue = 0.0;
    toggle.maxValue = 1.0;
    toggle.defaultValue = 1.0;
    toggle.flags =
      galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean;
    toggle.valueLabels = {"Off", "On"};

    galah::ProductDescriptor descriptor;
    descriptor.parameters.push_back(toggle);

    galah::ProductDescriptor loaded;
    galah::ProductError error;
    CHECK(galah::LoadProductJson(galah::SaveProductJson(descriptor), loaded, error));
    CHECK_EQ(loaded.parameters.size(), std::size_t{1});

    if (loaded.parameters.size() == 1)
    {
      CHECK(galah::HasFlag(loaded.parameters[0].flags,
                           galah::ParameterFlags::Boolean));
      CHECK(galah::HasFlag(loaded.parameters[0].flags,
                           galah::ParameterFlags::Stepped));
      CHECK_EQ(loaded.parameters[0].valueLabels.size(), std::size_t{2});
      CHECK_EQ(loaded.parameters[0].valueLabels[1], std::string("On"));
    }
  }

  // The exposed parameter view is derived from explicit exposed graph nodes in
  // node order, with the default coming from the node's value parameter.
  {
    galah::GraphDesc graph;
    galah::NodeDesc mix;
    mix.typeId = "exposed_value";
    mix.id = 3;
    mix.parameters = {{"value", 0.25}};
    mix.exposure.id = "mix";
    mix.exposure.name = "Mix";
    mix.exposure.group = "Amp";
    mix.exposure.minValue = 0.0;
    mix.exposure.maxValue = 1.0;
    mix.exposure.skew = 2.0;
    mix.exposure.unit = "%";
    mix.exposure.displayScale = 100.0;
    mix.exposure.flags = galah::ParameterFlags::Stepped;
    mix.exposure.valueLabels = {"Dry", "Wet"};

    galah::NodeDesc level;
    level.typeId = "exposed_output";
    level.id = 4;
    level.exposure.id = "level";
    level.exposure.name = "Level";
    level.exposure.minValue = 0.0;
    level.exposure.maxValue = 1.0;
    level.exposure.flags = galah::ParameterFlags::Output;

    galah::NodeDesc internal;
    internal.typeId = "value";
    internal.id = 5;
    internal.parameters = {{"value", 0.5}};
    internal.exposure.id = "ignored";

    graph.nodes = {mix, level, internal};

    const std::vector<galah::ExposedParameter> parameters =
      galah::DeriveExposedParameters(graph);
    CHECK_EQ(parameters.size(), std::size_t{2});

    if (parameters.size() == 2)
    {
      CHECK_EQ(parameters[0].id, std::string("mix"));
      CHECK_EQ(parameters[0].path, std::string("n0/value"));
      CHECK_EQ(parameters[0].defaultValue, 0.25);
      CHECK_EQ(parameters[0].displayScale, 100.0);
      CHECK_EQ(parameters[0].valueLabels.size(), std::size_t{2});
      CHECK(!galah::HasFlag(parameters[0].flags, galah::ParameterFlags::Output));
      CHECK_EQ(parameters[1].id, std::string("level"));
      CHECK_EQ(parameters[1].path, std::string("n1/value"));
      CHECK(galah::HasFlag(parameters[1].flags, galah::ParameterFlags::Output));
    }

    std::vector<galah::ProductError> errors;
    CHECK(galah::ValidateExposedParameters(graph, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{0});

    graph.nodes[0].exposure.id = "level";
    graph.nodes[0].exposure.name.clear();
    graph.nodes[0].exposure.skew = 0.0;
    graph.nodes[0].parameters[0].value = 2.0;
    CHECK(!galah::ValidateExposedParameters(graph, nullptr, errors));
    CHECK_EQ(errors.size(), std::size_t{4});
  }

  // Metadata validation checks the name and four-character id.
  {
    galah::ProductMetadata metadata;
    std::vector<galah::ProductError> errors;
    CHECK(!galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{1});

    metadata.name = "Product";
    metadata.uniqueId = "TooLong";
    errors.clear();
    CHECK(!galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{1});

    metadata.uniqueId = "Prdt";
    errors.clear();
    CHECK(galah::ValidateProductMetadata(metadata, errors));
    CHECK_EQ(errors.size(), std::size_t{0});
  }
}
