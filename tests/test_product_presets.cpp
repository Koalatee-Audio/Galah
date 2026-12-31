#include "galahhost/ProductPresets.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "galah/GraphJson.h"
#include "galah/GraphState.h"
#include "test_harness.h"

namespace
{
galah::GraphDesc MakeGraph()
{
  galah::GraphDesc graph;

  galah::NodeDesc gain;
  gain.id = 5;
  gain.typeId = "gain";
  gain.name = "Input trim";
  gain.parameters = {{"gain", 6.0}};
  gain.state["name"] = "Trim";
  graph.nodes.push_back(gain);

  galah::NodeDesc disabled;
  disabled.id = 6;
  disabled.typeId = "svf";
  disabled.enabled = false;
  graph.nodes.push_back(disabled);

  graph.wires = {{0, 0, 1, 0}};
  graph.inputs = {{0, 0}};
  graph.outputs = {{1, 0}};
  return graph;
}
} // namespace

void RunProductPresetsChecks()
{
  using galah::host::DeleteUserPreset;
  using galah::host::kDefaultPresetName;
  using galah::host::ListUserPresets;
  using galah::host::LoadPresetFile;
  using galah::host::LoadPresetJson;
  using galah::host::PresetFileName;
  using galah::host::ProductState;
  using galah::host::SavePresetJson;
  using galah::host::SaveUserPreset;
  using galah::host::UserPresetDirectory;

  // A named product state round-trips through the preset JSON, including the
  // graph (nodes, ids, disabled flag, state) and every parameter value.
  {
    ProductState state;
    state.graph = galah::SaveGraphState(MakeGraph());
    state.parameters = {18.0, -6.5, 1.0};

    const std::string json = SavePresetJson("Tight Low End", state);
    // Outer preset stays v2; the embedded graph JSON is current v10.
    CHECK(json.find("\"version\": 2") != std::string::npos);
    CHECK(json.find("\"version\": 10") != std::string::npos);
    std::string name;
    ProductState loaded;
    std::string error;
    CHECK(LoadPresetJson(json, name, loaded, error));
    CHECK(error.empty());
    CHECK_EQ(name, std::string("Tight Low End"));
    CHECK(loaded.parameters == state.parameters);
    CHECK(!loaded.graph.empty());

    galah::GraphDesc graph;
    galah::GraphStateError graphError;
    CHECK(galah::LoadGraphState(loaded.graph, graph, graphError));
    CHECK_EQ(static_cast<int>(graph.nodes.size()), 2);
    CHECK_EQ(graph.nodes[0].id, 5u);
    CHECK_EQ(graph.nodes[0].typeId, std::string("gain"));
    CHECK_EQ(graph.nodes[0].name, std::string("Input trim"));
    CHECK_EQ(graph.nodes[0].state.at("name"), std::string("Trim"));
    CHECK(!graph.nodes[1].enabled);

    // A v2 preset embedding a v9 graph JSON upgrades with empty node names.
    const std::string legacy =
      "{\"version\": 2, \"name\": \"Legacy\", \"graph\": {\"version\": 9, \"nodes\": "
      "[{\"id\": 5, \"type\": \"gain\", \"parameters\": {\"gain\": 6.0}, \"state\": {}}], "
      "\"wires\": []}, \"parameters\": [1.0]}";
    CHECK(LoadPresetJson(legacy, name, loaded, error));
    CHECK(error.empty());
    CHECK(!loaded.graph.empty());
    CHECK(galah::LoadGraphState(loaded.graph, graph, graphError));
    CHECK_EQ(static_cast<int>(graph.nodes.size()), 1);
    CHECK_EQ(graph.nodes[0].name, std::string(""));
    CHECK_EQ(graph.nodes[0].parameters[0].value, 6.0);
  }

  // The preset version is checked like every other state format: a newer
  // version is rejected as a whole, never reinterpreted.
  {
    ProductState state;
    state.graph = galah::SaveGraphState(MakeGraph());
    state.parameters = {1.0};
    const std::string json = SavePresetJson("Preset", state);

    const std::string newer = [&json]()
    {
      std::string copy = json;
      const std::size_t version = copy.find("\"version\": 2");
      CHECK(version != std::string::npos);

      if (version != std::string::npos)
        copy.replace(version, std::string("\"version\": 2").size(), "\"version\": 99");

      return copy;
    }();

    std::string name;
    ProductState loaded;
    std::string error;
    CHECK(!LoadPresetJson(newer, name, loaded, error));
    CHECK(error.find("newer") != std::string::npos);
    CHECK(error.find("99") != std::string::npos);

    CHECK(!LoadPresetJson("not json", name, loaded, error));
    CHECK(!error.empty());

    CHECK(!LoadPresetJson("{\"version\": 2, \"name\": \"\", \"graph\": {}, \"parameters\": []}",
                           name, loaded, error));
    CHECK(!error.empty());

    CHECK(!LoadPresetJson("{\"version\": 2, \"name\": \"x\", \"graph\": {}, \"parameters\": "
                           "[\"bad\"]}",
                           name, loaded, error));
    CHECK(!error.empty());
  }

  // Preset names become safe file names.
  {
    CHECK_EQ(PresetFileName("A/B:C*D?"), std::string("A_B_C_D_.galahpreset"));
    CHECK_EQ(PresetFileName("  pad  "), std::string("pad.galahpreset"));
    CHECK_EQ(PresetFileName("..."), std::string("preset.galahpreset"));
    CHECK_EQ(PresetFileName(""), std::string("preset.galahpreset"));
    CHECK_EQ(PresetFileName("CON"), std::string("_CON.galahpreset"));
    CHECK_EQ(std::string(kDefaultPresetName), std::string("Default"));
  }

  // The user preset folder is per manufacturer and product.
  {
    const std::filesystem::path directory =
      UserPresetDirectory("Koalatee Audio", "Bin Chicken");
    CHECK_EQ(directory.filename().string(), std::string("presets"));
    CHECK_EQ(directory.parent_path().filename().string(), std::string("Bin Chicken"));
    CHECK_EQ(directory.parent_path().parent_path().filename().string(),
             std::string("Koalatee Audio"));

    const std::filesystem::path sanitized = UserPresetDirectory("A/B", "C:D");
    CHECK_EQ(sanitized.parent_path().filename().string(), std::string("C_D"));
    CHECK_EQ(sanitized.parent_path().parent_path().filename().string(), std::string("A_B"));
  }

  // Listing, loading, overwriting and deleting user preset files.
  {
    const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "galah_test_presets";
    std::error_code cleanupError;
    std::filesystem::remove_all(directory, cleanupError);

    ProductState state;
    state.graph = galah::SaveGraphState(MakeGraph());
    state.parameters = {18.0, 0.2};
    std::string error;

    CHECK(SaveUserPreset(directory, "Tight Low End", state, error));
    CHECK(SaveUserPreset(directory, "bright", state, error));
    CHECK(SaveUserPreset(directory, "Alpha: One?", state, error));
    CHECK(!SaveUserPreset(directory, "", state, error));

    const std::vector<galah::host::PresetEntry> entries = ListUserPresets(directory);
    CHECK_EQ(static_cast<int>(entries.size()), 3);

    if (entries.size() == 3)
    {
      // Case-insensitive sort by display name.
      CHECK_EQ(entries[0].name, std::string("Alpha: One?"));
      CHECK_EQ(entries[1].name, std::string("bright"));
      CHECK_EQ(entries[2].name, std::string("Tight Low End"));
      CHECK(entries[0].user);
      CHECK(entries[1].user);
      CHECK(entries[2].user);
    }

    std::string loadedName;
    ProductState loadedState;
    CHECK(LoadPresetFile(directory / PresetFileName("Tight Low End"), loadedName, loadedState,
                          error));
    CHECK_EQ(loadedName, std::string("Tight Low End"));
    CHECK(loadedState.parameters == state.parameters);

    // Saving under an existing name overwrites it.
    ProductState changed = state;
    changed.parameters[0] = 24.0;
    CHECK(SaveUserPreset(directory, "Tight Low End", changed, error));
    CHECK_EQ(static_cast<int>(ListUserPresets(directory).size()), 3);
    CHECK(LoadPresetFile(directory / PresetFileName("Tight Low End"), loadedName, loadedState,
                          error));
    CHECK_EQ(loadedState.parameters[0], 24.0);

    // A broken file is skipped instead of hiding the rest.
    {
      std::ofstream broken(directory / "broken.galahpreset");
      broken << "not a preset";
    }
    CHECK_EQ(static_cast<int>(ListUserPresets(directory).size()), 3);

    CHECK(DeleteUserPreset(directory, "bright", error));
    CHECK_EQ(static_cast<int>(ListUserPresets(directory).size()), 2);
    CHECK(!DeleteUserPreset(directory, "bright", error));
    CHECK(!error.empty());

    std::filesystem::remove_all(directory, cleanupError);
  }
}

