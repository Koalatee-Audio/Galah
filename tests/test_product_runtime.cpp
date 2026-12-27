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
using galah::iplug::StudioProject;

std::vector<unsigned char> ArchiveOf(const StudioProject& project)
{
  std::vector<unsigned char> bytes;
  std::string error;
  CHECK(project.SaveArchive(bytes, error));
  return bytes;
}

std::uint64_t AddExposedValue(StudioProject& project, const std::string& id,
                              const std::string& name, double minValue, double maxValue,
                              double value, galah::ParameterFlags flags)
{
  galah::iplug::GraphDocument& graph = project.Graph();
  const std::uint64_t node = graph.AddNode("exposed_value", {0.f, 0.f});
  graph.SetParameter(node, "value", value);

  galah::ExposureConfig config;
  config.id = id;
  config.name = name;
  config.minValue = minValue;
  config.maxValue = maxValue;
  config.flags = flags;
  CHECK(graph.SetNodeExposure(node, config));
  return node;
}

/**
 * A one-node product: exposed value nodes drive the waveshaper's `oversample`
 * (RequiresPrepare) and `mode` (live) targets through control wires.
 */
StudioProject MakeProject(bool enableShaper = true)
{
  StudioProject project;
  galah::iplug::GraphDocument& graph = project.Graph();
  const std::uint64_t shaper = graph.AddNode("waveshaper", {40.f, 40.f});
  graph.SetGraphInput(shaper, 0);
  graph.SetGraphOutput(shaper, 0);
  graph.SetNodeEnabled(shaper, enableShaper);

  const std::uint64_t oversample = AddExposedValue(
    project, "oversample", "Oversample", 0.0, 2.0, 2.0, galah::ParameterFlags::Stepped);
  CHECK(graph.ConnectControl(oversample, "value", shaper, "oversample"));

  const std::uint64_t mode = AddExposedValue(
    project, "mode", "Mode", 0.0, 3.0, 0.0, galah::ParameterFlags::Stepped);
  CHECK(graph.ConnectControl(mode, "value", shaper, "mode"));

  project.Product().name = "Test Product";
  project.Product().uniqueId = "TstP";
  return project;
}

double DocumentValue(const galah::iplug::GraphDocument& document, const std::string& id)
{
  for (const galah::NodeDesc& node : document.Description().nodes)
    for (const galah::ParameterValue& parameter : node.parameters)
      if (parameter.id == id)
        return parameter.value;

  return std::numeric_limits<double>::quiet_NaN();
}

int ParameterIndexAtPath(const galah::RuntimeGraph& graph, const std::string& path)
{
  for (int index = 0; index < graph.NumParameters(); ++index)
  {
    if (graph.GetParameters()[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}
} // namespace

void RunProductRuntimeChecks()
{
  const galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
  const galah::ProcessSetup setup{48000.0, 512};

  // A host parameter change on an exposed value driving a RequiresPrepare
  // target requests a rebuild, keeps every live value and updates the document
  // so the first Prepare() after the rebuild sees the new value.
  {
    const StudioProject project = MakeProject();
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 2);
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int oversample = runtime.StoreIndex("oversample");
    const int mode = runtime.StoreIndex("mode");
    CHECK(oversample >= 0);
    CHECK(mode >= 0);

    // A plain parameter goes straight into the exposed value store: no rebuild.
    runtime.SetParameter(1, 1.0);
    CHECK_EQ(runtime.Graph()->GetParameter(mode), 1.0);
    CHECK(!runtime.RebuildRequested());

    // A parameter driving a RequiresPrepare target asks for a rebuild.
    runtime.SetParameter(0, 0.0);
    CHECK(runtime.RebuildRequested());
    CHECK_EQ(runtime.Graph()->GetParameter(oversample), 0.0);

    galah::RuntimeGraph* before = runtime.BeginBlock();
    CHECK(before != nullptr);

    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());

    galah::RuntimeGraph* after = runtime.BeginBlock();
    CHECK(after != nullptr);
    CHECK(after != before);
    CHECK_EQ(after->GetParameter(ParameterIndexAtPath(*after, "n0/oversample")), 0.0);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("oversample")), 0.0);
    CHECK_EQ(after->GetParameter(runtime.StoreIndex("mode")), 1.0);

    // The RequiresPrepare value is persisted in the document so the next
    // Prepare() (a state restore, for example) starts from it too.
    CHECK_EQ(DocumentValue(runtime.Document(), "oversample"), 0.0);

    runtime.Collect();
    CHECK(runtime.Graph() != nullptr);
  }

  // A disabled target keeps its parameter paths in the namespace as inactive:
  // the host-to-store mapping never shifts across a structural switch.
  {
    const StudioProject project = MakeProject(false);
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    const int target = ParameterIndexAtPath(*runtime.Graph(), "n0/oversample");
    CHECK(target >= 0);

    if (target >= 0)
      CHECK(!runtime.Graph()->GetParameters()[static_cast<std::size_t>(target)].active);

    const int oversampleIndex = runtime.StoreIndex("oversample");
    CHECK(oversampleIndex >= 0);
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK_EQ(runtime.StoreIndex("oversample"), oversampleIndex);
    CHECK(runtime.Graph() != nullptr);
    runtime.Collect();
  }

  // An exposed_output node (meter/logic display) keeps a store index for the
  // UI but takes no host parameter slot.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t gain = graph.AddNode("gain", {40.f, 40.f});
    const std::uint64_t meter = graph.AddNode("meter", {240.f, 40.f});
    graph.SetGraphInput(gain, 0);
    graph.Connect(gain, 0, meter, 0);
    graph.SetGraphOutput(meter, 0);

    const std::uint64_t drive =
      AddExposedValue(project, "drive", "Drive", 0.0, 2.0, 1.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(drive, "value", gain, "gain"));

    const std::uint64_t level = graph.AddNode("exposed_output", {440.f, 40.f});
    graph.SetParameter(level, "value", 0.0);
    galah::ExposureConfig levelConfig;
    levelConfig.id = "level";
    levelConfig.name = "Level";
    levelConfig.minValue = 0.0;
    levelConfig.maxValue = 1.0;
    CHECK(graph.SetNodeExposure(level, levelConfig));
    CHECK(graph.ConnectControl(meter, "levelL", level, "value"));

    project.Product().name = "Meter Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);

    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 1);

    if (!runtime.ParameterIds().empty())
      CHECK_EQ(runtime.ParameterIds()[0], std::string("drive"));

    CHECK(runtime.StoreIndex("level") >= 0);
    CHECK(runtime.StoreIndex("drive") >= 0);

    if (runtime.Graph() != nullptr && runtime.StoreIndex("drive") >= 0)
    {
      runtime.SetParameter(0, 0.5);
      CHECK_EQ(runtime.Graph()->GetParameter(runtime.StoreIndex("drive")), 0.5);
      runtime.Graph()->ProcessControl(galah::ProcessContext{0});
      const int gainIndex = ParameterIndexAtPath(*runtime.Graph(), "n0/gain");
      CHECK(gainIndex >= 0);

      if (gainIndex >= 0)
        CHECK_EQ(runtime.Graph()->GetParameter(gainIndex), 0.5);
    }

    runtime.Collect();
  }

  // Restoring a graph from its JSON (the state path) replaces the project's
  // graph and re-resolves the exposed nodes on the next Prepare().
  {
    const StudioProject project = MakeProject();
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));

    const std::string graph = galah::SaveGraphJson(runtime.Document().Description());
    CHECK(runtime.RestoreGraph(graph, error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.StoreIndex("oversample") >= 0);
    CHECK(runtime.Graph() != nullptr);
  }

  // A bad archive is rejected as a whole and keeps the current project:
  // LoadArchive reports and the project is unchanged.
  {
    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(MakeProject()), error));
    const std::string before = runtime.Project().Graph().SaveGraphDocumentJson();
    CHECK(!runtime.LoadArchive(std::vector<unsigned char>{0, 1, 2}, error));
    CHECK(!error.empty());
    CHECK_EQ(runtime.Project().Graph().SaveGraphDocumentJson(), before);
  }

  // The standard registry knows the logic, exposed and core-path nodes.
  {
    const galah::ProcessorRegistry standard = galah::host::MakeStandardRegistry();
    CHECK(standard.Contains("switch_structural"));
    CHECK(standard.Contains("noise_gate"));
    CHECK(standard.Contains("compressor"));
    CHECK(standard.Contains("reverb"));
    CHECK(standard.Contains("band_splitter"));
    CHECK(standard.Contains("svf"));
    CHECK(standard.Contains("mixer3"));
    CHECK(standard.Contains("exposed_value"));
    CHECK(standard.Contains("exposed_output"));
#ifdef GALAH_HAVE_NAM
    CHECK(standard.Contains("nam_model"));
    CHECK(standard.Contains("ir"));
    CHECK(standard.Contains("ir_stereo"));
#endif
  }

  // A structural switch driven by an exposed value rebuilds through
  // ProductRuntime: its select parameter requests a rebuild, inactive branch
  // targets report inactive and the host-to-store mapping never shifts.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t sw = graph.AddNode("switch_structural", {40.f, 40.f});
    graph.SetParameter(sw, "outputs", 2.0);
    graph.SetParameter(sw, "select", 0.0);
    const std::uint64_t gainA = graph.AddNode("gain", {240.f, 40.f});
    graph.SetParameter(gainA, "gain", 2.0);
    const std::uint64_t gainB = graph.AddNode("gain", {240.f, 180.f});
    graph.SetParameter(gainB, "gain", 3.0);
    const std::uint64_t mix = graph.AddNode("mixer2", {440.f, 40.f});
    graph.SetParameter(mix, "gain0", 1.0);
    graph.SetParameter(mix, "gain1", 1.0);
    graph.SetGraphInput(sw, 0);
    graph.Connect(sw, 0, gainA, 0);
    graph.Connect(sw, 1, gainB, 0);
    graph.Connect(gainA, 0, mix, 0);
    graph.Connect(gainB, 0, mix, 1);
    graph.SetGraphOutput(mix, 0);

    const std::uint64_t select =
      AddExposedValue(project, "select", "Select", 0.0, 1.0, 0.0, galah::ParameterFlags::Stepped);
    CHECK(graph.ConnectControl(select, "value", sw, "select"));
    const std::uint64_t branchA =
      AddExposedValue(project, "branchA", "Branch A", 0.0, 4.0, 2.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(branchA, "value", gainA, "gain"));
    const std::uint64_t branchB =
      AddExposedValue(project, "branchB", "Branch B", 0.0, 4.0, 3.0, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(branchB, "value", gainB, "gain"));
    project.Product().name = "Structural Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
    CHECK(runtime.Prepare(registry, setup, error));
    CHECK(runtime.Graph() != nullptr);
    CHECK_EQ(static_cast<int>(runtime.ParameterIds().size()), 3);

    const int storeA = runtime.StoreIndex("branchA");
    const int storeB = runtime.StoreIndex("branchB");
    CHECK(storeA >= 0 && storeB >= 0 && storeA != storeB);

    // Host index 0 is select: changing it requests a rebuild and persists the
    // new switch value into the document.
    runtime.SetParameter(0, 1.0);
    CHECK(runtime.RebuildRequested());
    CHECK(runtime.Rebuild(registry, setup, error));
    CHECK(!runtime.RebuildRequested());
    CHECK_EQ(runtime.StoreIndex("branchA"), storeA);
    CHECK_EQ(runtime.StoreIndex("branchB"), storeB);
    CHECK_EQ(DocumentValue(runtime.Document(), "select"), 1.0);

    const int targetA = ParameterIndexAtPath(*runtime.Graph(), "n1/gain");
    const int targetB = ParameterIndexAtPath(*runtime.Graph(), "n2/gain");
    CHECK(targetA >= 0 && targetB >= 0);

    if (targetA >= 0 && targetB >= 0)
    {
      CHECK(!runtime.Graph()->GetParameters()[static_cast<std::size_t>(targetA)].active);
      CHECK(runtime.Graph()->GetParameters()[static_cast<std::size_t>(targetB)].active);
    }

    runtime.Collect();
  }

  // An exposed value drives a target parameter through the control pass.
  {
    StudioProject project;
    galah::iplug::GraphDocument& graph = project.Graph();
    const std::uint64_t mixer = graph.AddNode("mixer2", {40.f, 40.f});
    graph.SetParameter(mixer, "gain0", 1.0);
    graph.SetParameter(mixer, "gain1", 0.0);
    graph.SetGraphInput(mixer, 0);
    graph.SetGraphOutput(mixer, 0);

    const std::uint64_t mix =
      AddExposedValue(project, "mix", "Mix", 0.0, 1.0, 0.5, galah::ParameterFlags::None);
    CHECK(graph.ConnectControl(mix, "value", mixer, "gain0"));
    project.Product().name = "Mix Product";

    ProductRuntime runtime;
    std::string error;
    CHECK(runtime.LoadArchive(ArchiveOf(project), error));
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
