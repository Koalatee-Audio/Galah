#include "galahhost/ProductSettings.h"

#include <fstream>
#include <iterator>
#include <utility>

#include <nlohmann/json.hpp>

#include "galahhost/ProductPresets.h"

namespace galah::host
{
namespace
{
using Json = nlohmann::json;

bool Fail(std::string& error, std::string message)
{
  error = std::move(message);
  return false;
}
} // namespace

std::filesystem::path UserSettingsFile(const std::string& manufacturer,
                                        const std::string& productName)
{
  return UserPresetDirectory(manufacturer, productName).parent_path() / "settings.json";
}

std::string SaveProductSettingsJson(const ProductAppSettings& settings)
{
  const Json root{{"version", kProductSettingsVersion}, {"inputStereo", settings.inputStereo}};
  return root.dump(2);
}

bool LoadProductSettingsJson(const std::string& json, ProductAppSettings& settings,
                              std::string& error)
{
  error.clear();
  const Json root = Json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
    return Fail(error, "settings are not a JSON object");

  const auto versionIt = root.find("version");

  if (versionIt == root.end() || !versionIt->is_number_integer())
    return Fail(error, "settings are missing an integer version");

  const int version = versionIt->get<int>();

  if (version > kProductSettingsVersion)
    return Fail(error, "settings version " + std::to_string(version) + " is newer than " +
                           std::to_string(kProductSettingsVersion));

  // Migration hook: version 1 is current. Older versions would be upgraded here
  // before their fields are read, never reinterpreted.
  if (version != kProductSettingsVersion)
    return Fail(error, "settings version " + std::to_string(version) + " is not supported");

  ProductAppSettings loaded;
  const auto inputStereo = root.find("inputStereo");

  if (inputStereo != root.end())
  {
    if (!inputStereo->is_boolean())
      return Fail(error, "settings field inputStereo must be a boolean");

    loaded.inputStereo = inputStereo->get<bool>();
  }

  settings = loaded;
  return true;
}

bool LoadSettingsFile(const std::filesystem::path& file, ProductAppSettings& settings,
                        std::string& error)
{
  error.clear();
  std::ifstream input(file, std::ios::binary);

  if (!input)
    return Fail(error, "could not open settings file: " + file.string());

  const std::string json{std::istreambuf_iterator<char>(input),
                          std::istreambuf_iterator<char>()};
  return LoadProductSettingsJson(json, settings, error);
}

bool SaveSettingsFile(const std::filesystem::path& file, const ProductAppSettings& settings,
                        std::string& error)
{
  error.clear();
  std::error_code directoryError;
  const std::filesystem::path parent = file.parent_path();

  if (!parent.empty())
    std::filesystem::create_directories(parent, directoryError);

  if (directoryError)
    return Fail(error, "could not create settings folder: " + directoryError.message());

  std::ofstream output(file, std::ios::binary | std::ios::trunc);

  if (!output)
    return Fail(error, "could not open settings file for writing: " + file.string());

  output << SaveProductSettingsJson(settings);

  if (!output.good())
    return Fail(error, "could not write settings file: " + file.string());

  return true;
}

ProductAppSettings LoadUserSettings(const std::string& manufacturer,
                                      const std::string& productName)
{
  ProductAppSettings settings;
  std::string error;
  LoadSettingsFile(UserSettingsFile(manufacturer, productName), settings, error);
  return settings;
}

bool SaveUserSettings(const std::string& manufacturer, const std::string& productName,
                        const ProductAppSettings& settings, std::string& error)
{
  return SaveSettingsFile(UserSettingsFile(manufacturer, productName), settings, error);
}
} // namespace galah::host
