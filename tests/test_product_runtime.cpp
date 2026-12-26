#include "galahhost/ProductRuntime.h"

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "galah/GraphJson.h"
#include "galahhost/StandardRegistry.h"
#include "test_harness.h"

namespace
{
using galah::host::ProductRuntime;
using galah::iplug::GraphDocument;

/**
 * A one-node product: the waveshaper exposes `oversample` (RequiresPrepare)
 * and `mode` (a plain live value). The paths use the node index, which is 0.
 */
GraphDocument MakeDocument(bool enableShaper = true)
{
  GraphDocument document;
  const std::uint64_t shaper = document.AddNode("waveshaper", {40.f, 40.f});
  document.SetGraphInput(shaper, 0);
  document.SetGraphOutput(shaper, 0);
  document.SetNodeEnabled(shaper, enableShaper);

  galah::ExposedParameter oversample;
  oversample.id = "oversample";
  oversample.path = "n0/oversample";
  oversample.name = "Oversample";
  oversample.minValue = 0.0;
  oversample.maxValue = 2.0;
  oversample.defaultValue = 2.0;
  oversample.flags = galah::ParameterFlags::Stepped;

  galah::ExposedParameter mode;
  mode.id = "mode";
  mode.path = "n0/mode";
  mode.name = "Mode";
  mode.minValue = 0.0;
  mode.maxValue = 3.0;
  mode.defaultValue = 0.0;
  mode.flags = galah::ParameterFlags::Stepped;

  document.Product().parameters = {oversample, mode};
  document.Product().product.name = "Test Product";
  document.Product().product.uniqueId = "TstP";
  return document;
}

/** The document's stored value of a node parameter, or NaN when missing. */
double DocumentValue(const GraphDocument& document, const std::string& id)
{
  for (const galah::NodeDesc& node : document.Description().nodes)
    for (const galah::ParameterValue& parameter : node.parameters)
      if (parameter.id == id)
        return parameter.value;

  return std::numeric_limits<double>::quiet_NaN();
}
} // namespace

void RunProductRuntimeChecks()
{
  const galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
  const galah::ProcessSetup setup{48000.0, 512};

  // A RequiresPrepare change rebuilds the graph instead of only writing the
  // store, and the rebuild keeps every live value.
  {
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(MakeDocument().SaveDocumentJson(), error));
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 2);
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int oversample = runtime.StoreIndex("oversample");
    const int mode = runtime.StoreIndex("mode");
    CHECK(oversample >= 0);
    CHECK(mode >= 0);

    // A plain parameter goes straight into the store: no rebuild.
    runtime.SetParameter(1, 1.0);
    CHECK_EQ(runtime.Graph()->GetParameter(mode), 1.0);
    CHECK(!runtime.RebuildRequested());

    // A RequiresPrepare parameter asks for a rebuild.
    runtime.SetParameter(0, 0.0);
    CHECK(runtime.RebuildRequested());

    // The audio thread keeps running the old graph until the handoff.
    galah::RuntimeGraph* before = runtime.BeginBlock();
    CHECK(before != nullptr);

    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());

    // The next block gets the rebuilt graph, with the new oversampling and
    // the live mode value carried over.
    galah::RuntimeGraph* after = runtime.BeginBlock();
    CHECK(after != nullptr);
    CHECK(after != before);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("oversample")), 0.0);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("mode")), 1.0);

    // The RequiresPrepare value is persisted in the document so the next
    // Prepare() (a state restore, for example) starts from it too.
    CHECK_EQ(DocumentValue(runtime.Document(), "oversample"), 0.0);

    runtime.Collect();
    CHECK(runtime.Graph() != nullptr);
  }

  // A disabled node keeps its parameter paths in the namespace as inactive:
  // the host-to-store mapping never shifts across a structural switch.
  {
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(MakeDocument(false).SaveDocumentJson(), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int oversample = runtime.StoreIndex("oversample");
    CHECK(oversample >= 0);
    CHECK(!runtime.Graph()->GetParameters()[static_cast<std::size_t>(oversample)].active);

    // The inactive path still resolves after a rebuild.
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK_EQ(runtime.StoreIndex("oversample"), oversample);
    CHECK(runtime.Graph() != nullptr);
    runtime.Collect();
  }

  // An output-only parameter (a meter level) keeps a store index for the UI
  // but takes no host parameter slot, so host indices never point at it.
  {
    GraphDocument document;
    const std::uint64_t gain = document.AddNode("gain", {40.f, 40.f});
    const std::uint64_t meter = document.AddNode("meter", {240.f, 40.f});
    document.SetGraphInput(gain, 0);
    document.Connect(gain, 0, meter, 0);
    document.SetGraphOutput(meter, 0);

    galah::ExposedParameter drive;
    drive.id = "drive";
    drive.path = "n0/gain";
    drive.name = "Drive";

    galah::ExposedParameter level;
    level.id = "level";
    level.path = "n1/levelL";
    level.name = "Level";
    level.flags = galah::ParameterFlags::Output;

    document.Product().parameters = {level, drive};
    document.Product().product.name = "Meter Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(document.SaveDocumentJson(), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    // Host order skips the meter level; the store still resolves it.
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 1);

    if (!runtime.ParameterIds().empty())
      CHECK_EQ(runtime.ParameterIds()[0], std::string("drive"));

    CHECK(runtime.StoreIndex("level") >= 0);
    CHECK(runtime.StoreIndex("drive") >= 0);

    if (runtime.Graph() != nullptr && runtime.StoreIndex("drive") >= 0)
    {
      runtime.SetParameter(0, 0.5);
      CHECK_EQ(runtime.Graph()->GetParameter(runtime.StoreIndex("drive")), 0.5);
    }

    runtime.Collect();
  }

  // Restoring a graph from its JSON (the state path) replaces the document's
  // graph and re-resolves the exposed parameters on the next Prepare().
  {
    ProductRuntime runtime;
    std::string error;
    const GraphDocument document = MakeDocument();
    CHECK(runtime.Load(document.SaveDocumentJson(), error));
    CHECK(runtime.Prepare(registry, setup, error));

    const std::string graph = galah::SaveGraphJson(runtime.Document().Description());
    CHECK(runtime.RestoreGraph(graph, error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.StoreIndex("oversample") >= 0);
    CHECK(runtime.Graph() != nullptr);
  }

  // An unknown state version is rejected as a whole by the host-facing codec
  // contract: LoadDocumentJson reports and keeps the current document.
  {
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(MakeDocument().SaveDocumentJson(), error));
    const std::string before = runtime.Document().SaveDocumentJson();
    CHECK(!runtime.Load("{ \"version\": 999 }", error));
    CHECK(!error.empty());
    CHECK_EQ(runtime.Document().SaveDocumentJson(), before);
  }

  // The standard registry knows the logic and core-path nodes.
  {
    const galah::ProcessorRegistry standard = galah::host::MakeStandardRegistry();
    CHECK(standard.Contains("switch_structural"));
    CHECK(standard.Contains("noise_gate"));
    CHECK(standard.Contains("compressor"));
    CHECK(standard.Contains("reverb"));
    CHECK(standard.Contains("band_splitter"));
    CHECK(standard.Contains("svf"));
    CHECK(standard.Contains("mixer3"));
#ifdef GALAH_HAVE_NAM
    CHECK(standard.Contains("nam_model"));
    CHECK(standard.Contains("ir"));
    CHECK(standard.Contains("ir_stereo"));
#endif
  }

  // A structural switch rebuilds through ProductRuntime: its select parameter
  // is RequiresPrepare, inactive branch parameters report inactive and the
  // host-to-store mapping never shifts.
  {
    GraphDocument document;
    const std::uint64_t sw = document.AddNode("switch_structural", {40.f, 40.f});
    document.SetParameter(sw, "outputs", 2.0);
    document.SetParameter(sw, "select", 0.0);
    const std::uint64_t gainA = document.AddNode("gain", {240.f, 40.f});
    document.SetParameter(gainA, "gain", 2.0);
    const std::uint64_t gainB = document.AddNode("gain", {240.f, 180.f});
    document.SetParameter(gainB, "gain", 3.0);
    const std::uint64_t mix = document.AddNode("mixer2", {440.f, 40.f});
    document.SetParameter(mix, "gain0", 1.0);
    document.SetParameter(mix, "gain1", 1.0);
    document.SetGraphInput(sw, 0);
    document.Connect(sw, 0, gainA, 0);
    document.Connect(sw, 1, gainB, 0);
    document.Connect(gainA, 0, mix, 0);
    document.Connect(gainB, 0, mix, 1);
    document.SetGraphOutput(mix, 0);

    galah::ExposedParameter select;
    select.id = "select";
    select.path = "n0/select";
    select.name = "Select";
    select.minValue = 0.0;
    select.maxValue = 1.0;
    select.defaultValue = 0.0;
    select.flags = galah::ParameterFlags::Stepped;

    galah::ExposedParameter branchA;
    branchA.id = "branchA";
    branchA.path = "n1/gain";
    branchA.name = "Branch A";
    branchA.minValue = 0.0;
    branchA.maxValue = 4.0;
    branchA.defaultValue = 2.0;

    galah::ExposedParameter branchB;
    branchB.id = "branchB";
    branchB.path = "n2/gain";
    branchB.name = "Branch B";
    branchB.minValue = 0.0;
    branchB.maxValue = 4.0;
    branchB.defaultValue = 3.0;

    document.Product().parameters = {select, branchA, branchB};
    document.Product().product.name = "Structural Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(document.SaveDocumentJson(), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK(runtime.IsActive("select"));
    CHECK(runtime.IsActive("branchA"));
    CHECK(!runtime.IsActive("branchB"));
    const int storeA = runtime.StoreIndex("branchA");
    const int storeB = runtime.StoreIndex("branchB");
    CHECK(storeA >= 0 && storeB >= 0 && storeA != storeB);

    // Host index 0 is select.
    runtime.SetParameter(0, 1.0);
    CHECK(runtime.RebuildRequested());
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());
    CHECK(runtime.IsActive("branchA") == false);
    CHECK(runtime.IsActive("branchB"));
    CHECK_EQ(runtime.StoreIndex("branchA"), storeA);
    CHECK_EQ(runtime.StoreIndex("branchB"), storeB);

    runtime.Collect();
  }

  // A macro logic node drives a target parameter through its exposed value;
  // the graph's control pass applies the wire each block.
  {
    GraphDocument document;
    const std::uint64_t mixer = document.AddNode("mixer2", {40.f, 40.f});
    document.SetParameter(mixer, "gain0", 1.0);
    document.SetParameter(mixer, "gain1", 0.0);
    const std::uint64_t macro = document.AddNode("value", {240.f, 40.f});
    document.SetParameter(macro, "value", 0.5);
    document.SetGraphInput(mixer, 0);
    document.SetGraphOutput(mixer, 0);
    CHECK(document.ConnectControl(macro, "value", mixer, "gain0"));

    galah::ExposedParameter mix;
    mix.id = "mix";
    mix.path = "n1/value";
    mix.name = "Mix";
    mix.minValue = 0.0;
    mix.maxValue = 1.0;
    mix.defaultValue = 0.5;
    document.Product().parameters = {mix};
    document.Product().product.name = "Macro Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.Load(document.SaveDocumentJson(), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.IsActive("mix"));
    CHECK(runtime.Graph() != nullptr);

    if (runtime.Graph() != nullptr)
    {
      const int target = runtime.StoreIndex("mix");
      CHECK(target >= 0);
      double input = 1.0;
      double output = 0.0;
      double* inChannels[1] = {&input};
      double* outChannels[1] = {&output};
      galah::AudioBlock inBlock{inChannels, 1, 1};
      galah::AudioBlock outBlock{outChannels, 1, 1};
      galah::AudioBlock* inPointers[1] = {&inBlock};
      galah::AudioBlock* outPointers[1] = {&outBlock};
      runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
      CHECK_NEAR(output, 0.5, 1e-12);
      runtime.SetParameter(0, 0.25);
      runtime.Graph()->Process(galah::ProcessContext{1}, inPointers, outPointers);
      CHECK_NEAR(output, 0.25, 1e-12);
      CHECK(target >= 0);
    }

    runtime.Collect();
  }
}
