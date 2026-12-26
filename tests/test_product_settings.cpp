#include "galahhost/ProductSettings.h"

#include <filesystem>
#include <string>

#include "test_harness.h"

void RunProductSettingsChecks()
{
  using galah::host::kProductSettingsVersion;
  using galah::host::LoadProductSettingsJson;
  using galah::host::LoadSettingsFile;
  using galah::host::LoadUserSettings;
  using galah::host::ProductAppSettings;
  using galah::host::SaveProductSettingsJson;
  using galah::host::SaveSettingsFile;
  using galah::host::UserSettingsFile;

  // Settings round-trip as versioned JSON.
  {
    ProductAppSettings settings;
    settings.inputStereo = false;
    const std::string json = SaveProductSettingsJson(settings);
    CHECK(json.find("\"version\": 1") != std::string::npos);

    ProductAppSettings loaded;
    std::string error;
    CHECK(LoadProductSettingsJson(json, loaded, error));
    CHECK(!loaded.inputStereo);
    CHECK(error.empty());

    settings.inputStereo = true;
    CHECK(LoadProductSettingsJson(SaveProductSettingsJson(settings), loaded, error));
    CHECK(loaded.inputStereo);
  }

  // Newer versions and malformed fields are rejected; missing fields default
  // to stereo.
  {
    ProductAppSettings target;
    target.inputStereo = false;
    std::string error;
    CHECK(!LoadProductSettingsJson("not json", target, error));
    CHECK(!target.inputStereo);
    CHECK(!LoadProductSettingsJson("{\"version\": 99}", target, error));
    CHECK(!LoadProductSettingsJson(
      std::string("{\"version\": ") + std::to_string(kProductSettingsVersion) +
        ", \"inputStereo\": 1}",
      target, error));
    CHECK(!error.empty());
    CHECK(LoadProductSettingsJson(
      std::string("{\"version\": ") + std::to_string(kProductSettingsVersion) + "}", target,
      error));
    CHECK(target.inputStereo);
  }

  // File-level load/save round-trip in a temporary folder.
  {
    const std::filesystem::path directory =
      std::filesystem::temp_directory_path() / "galah_test_settings";
    const std::filesystem::path file = directory / "settings.json";
    std::error_code cleanup;
    std::filesystem::remove_all(directory, cleanup);

    ProductAppSettings settings;
    settings.inputStereo = false;
    std::string error;
    CHECK(SaveSettingsFile(file, settings, error));
    CHECK(std::filesystem::exists(file));

    ProductAppSettings loaded;
    CHECK(LoadSettingsFile(file, loaded, error));
    CHECK(!loaded.inputStereo);

    // Missing file fails at the file level; the user helper falls back to
    // defaults.
    std::filesystem::remove(file, cleanup);
    CHECK(!LoadSettingsFile(file, loaded, error));
    CHECK(!error.empty());

    ProductAppSettings fallback = LoadUserSettings("Koalatee Audio", "No Such Product");
    CHECK(fallback.inputStereo);
    std::filesystem::remove_all(directory, cleanup);
  }

  // The per-product settings file sits next to the presets folder.
  {
    const std::filesystem::path file = UserSettingsFile("Koalatee Audio", "Bin Chicken");
    CHECK_EQ(file.filename().string(), std::string("settings.json"));
    CHECK_EQ(file.parent_path().filename().string(), std::string("Bin Chicken"));
    CHECK_EQ(file.parent_path().parent_path().filename().string(), std::string("Koalatee Audio"));
  }
}
