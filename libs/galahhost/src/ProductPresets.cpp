#include "galahhost/ProductPresets.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <utility>

#include <nlohmann/json.hpp>

#include "galah/GraphJson.h"
#include "galah/GraphState.h"

namespace galah::host
{
namespace
{
using Json = nlohmann::json;

std::string Lowercase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

  return text;
}

std::string Trim(const std::string& text)
{
  std::size_t start = 0;
  std::size_t end = text.size();

  while (start < end && std::isspace(static_cast<unsigned char>(text[start])) != 0)
    ++start;

  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0)
    --end;

  return text.substr(start, end - start);
}

/** Value of an environment variable, empty when unset. */
std::string EnvironmentValue(const char* name)
{
#if defined(_MSC_VER)
  char* buffer = nullptr;
  std::size_t size = 0;

  if (_dupenv_s(&buffer, &size, name) != 0 || buffer == nullptr)
    return {};

  std::string value(buffer);
  std::free(buffer);
  return value;
#else
  const char* value = std::getenv(name);
  return value != nullptr ? std::string(value) : std::string();
#endif
}

bool IsReservedWindowsName(const std::string& name)
{
  const std::string lower = Lowercase(name);
  static const char* const kReserved[] = {"con",  "prn",  "aux",  "nul",  "com1", "com2",
                                           "com3", "com4", "com5", "com6", "com7", "com8",
                                           "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5",
                                           "lpt6", "lpt7", "lpt8", "lpt9"};

  for (const char* reserved : kReserved)
  {
    if (lower == reserved)
      return true;
  }

  return false;
}

/** A file-system-safe form of a user-typed name. */
std::string SanitizeName(const std::string& name)
{
  std::string out;
  out.reserve(name.size());

  for (const char character : name)
  {
    const unsigned char code = static_cast<unsigned char>(character);

    if (code < 32 || character == '<' || character == '>' || character == ':' ||
        character == '"' || character == '/' || character == '\\' || character == '|' ||
        character == '?' || character == '*')
      out.push_back('_');
    else
      out.push_back(character);
  }

  out = Trim(out);

  while (!out.empty() && out.back() == '.')
    out.pop_back();

  if (out.empty())
    out = "preset";

  if (IsReservedWindowsName(out))
    out.insert(out.begin(), '_');

  return out;
}
} // namespace

std::string SavePresetJson(const std::string& name, const ProductState& state)
{
  galah::GraphDesc graph;

  if (!state.graph.empty())
  {
    galah::GraphStateError graphError;

    if (!galah::LoadGraphState(state.graph, graph, graphError))
      graph = galah::GraphDesc{};
  }

  const Json graphJson = Json::parse(galah::SaveGraphJson(graph));
  Json parameters = Json::array();

  for (const double value : state.parameters)
    parameters.push_back(value);

  const Json root{{"version", kPresetFileVersion},
                   {"name", name},
                   {"graph", graphJson},
                   {"parameters", parameters}};
  return root.dump(2);
}

bool LoadPresetJson(const std::string& json, std::string& name, ProductState& state,
                     std::string& error)
{
  error.clear();
  const Json root = Json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
  {
    error = "preset is not a JSON object";
    return false;
  }

  const auto versionIt = root.find("version");

  if (versionIt == root.end() || !versionIt->is_number_integer())
  {
    error = "preset is missing an integer version";
    return false;
  }

  const int version = versionIt->get<int>();

  if (version > kPresetFileVersion)
  {
    error = "preset version " + std::to_string(version) + " is newer than " +
            std::to_string(kPresetFileVersion);
    return false;
  }

  // Migration hook: version 1 is current. An older version is upgraded here
  // before its fields are read, never reinterpreted.
  if (version != kPresetFileVersion)
  {
    error = "preset version " + std::to_string(version) + " is not supported";
    return false;
  }

  const auto nameIt = root.find("name");

  if (nameIt == root.end() || !nameIt->is_string() || nameIt->get<std::string>().empty())
  {
    error = "preset is missing a name";
    return false;
  }

  const auto graphIt = root.find("graph");

  if (graphIt == root.end() || !graphIt->is_object())
  {
    error = "preset is missing its graph";
    return false;
  }

  galah::GraphDesc graph;
  galah::GraphStateError graphError;

  if (!galah::LoadGraphJson(graphIt->dump(), graph, graphError))
  {
    error = "preset graph: " + graphError.message;
    return false;
  }

  const auto parametersIt = root.find("parameters");

  if (parametersIt == root.end() || !parametersIt->is_array())
  {
    error = "preset is missing its parameter values";
    return false;
  }

  ProductState loaded;
  loaded.graph = galah::SaveGraphState(graph);
  loaded.parameters.reserve(parametersIt->size());

  for (const Json& value : *parametersIt)
  {
    if (!value.is_number())
    {
      error = "preset parameter value is not a number";
      return false;
    }

    const double number = value.get<double>();

    if (!std::isfinite(number))
    {
      error = "preset parameter value is not finite";
      return false;
    }

    loaded.parameters.push_back(number);
  }

  name = nameIt->get<std::string>();
  state = std::move(loaded);
  return true;
}

std::filesystem::path UserPresetDirectory(const std::string& manufacturer,
                                           const std::string& productName)
{
  const std::string manufacturerFolder =
    SanitizeName(manufacturer.empty() ? "Koalatee Audio" : manufacturer);
  const std::string productFolder =
    SanitizeName(productName.empty() ? "Product" : productName);

#if defined(_WIN32)
  std::string appData = EnvironmentValue("APPDATA");

  if (appData.empty())
    appData = EnvironmentValue("LOCALAPPDATA");

  std::error_code error;
  const std::filesystem::path root =
    !appData.empty() ? std::filesystem::path(appData) : std::filesystem::current_path(error);
  return root / manufacturerFolder / productFolder / "presets";
#elif defined(__APPLE__)
  std::string home = EnvironmentValue("HOME");
  return std::filesystem::path(home.empty() ? "." : home) / "Library" / "Application Support" /
         manufacturerFolder / productFolder / "presets";
#else
  std::string xdg = EnvironmentValue("XDG_CONFIG_HOME");
  std::string home = EnvironmentValue("HOME");
  const std::filesystem::path root =
    !xdg.empty() ? std::filesystem::path(xdg)
                  : (std::filesystem::path(home.empty() ? "." : home) / ".config");
  return root / manufacturerFolder / productFolder / "presets";
#endif
}

std::string PresetFileName(const std::string& name)
{
  return SanitizeName(name) + kPresetFileExtension;
}

std::vector<PresetEntry> ListUserPresets(const std::filesystem::path& directory)
{
  std::vector<PresetEntry> entries;
  std::error_code error;

  if (!std::filesystem::is_directory(directory, error))
    return entries;

  for (const std::filesystem::directory_entry& item :
       std::filesystem::directory_iterator(directory, error))
  {
    if (error)
      break;

    if (!item.is_regular_file(error))
      continue;

    if (Lowercase(item.path().extension().string()) != kPresetFileExtension)
      continue;

    std::string name;
    std::string loadError;
    ProductState state;

    if (!LoadPresetFile(item.path(), name, state, loadError))
      continue;

    // A hand-renamed or duplicated file can carry the same display name; keep
    // the first (sorted by file name) so the browser never shows it twice.
    const bool duplicate = std::any_of(
      entries.begin(), entries.end(),
      [&name](const PresetEntry& entry) { return entry.name == name; });

    if (!duplicate)
      entries.push_back({std::move(name), true});
  }

  std::sort(entries.begin(), entries.end(),
            [](const PresetEntry& left, const PresetEntry& right)
            {
              const std::string leftLower = Lowercase(left.name);
              const std::string rightLower = Lowercase(right.name);

              if (leftLower != rightLower)
                return leftLower < rightLower;

              return left.name < right.name;
            });
  return entries;
}

bool LoadPresetFile(const std::filesystem::path& file, std::string& name, ProductState& state,
                     std::string& error)
{
  error.clear();
  std::ifstream input(file, std::ios::binary);

  if (!input)
  {
    error = "could not open preset file: " + file.string();
    return false;
  }

  const std::string json{std::istreambuf_iterator<char>(input),
                          std::istreambuf_iterator<char>()};
  return LoadPresetJson(json, name, state, error);
}

bool SaveUserPreset(const std::filesystem::path& directory, const std::string& name,
                     const ProductState& state, std::string& error)
{
  error.clear();

  if (Trim(name).empty())
  {
    error = "preset name is empty";
    return false;
  }

  std::error_code filesystemError;
  std::filesystem::create_directories(directory, filesystemError);

  if (filesystemError)
  {
    error = "could not create preset directory: " + filesystemError.message();
    return false;
  }

  const std::filesystem::path file = directory / PresetFileName(name);
  const std::string json = SavePresetJson(name, state);
  std::ofstream output(file, std::ios::binary | std::ios::trunc);

  if (!output)
  {
    error = "could not open preset file for writing: " + file.string();
    return false;
  }

  output.write(json.data(), static_cast<std::streamsize>(json.size()));

  if (!output.good())
  {
    error = "could not write preset file: " + file.string();
    return false;
  }

  return true;
}

bool DeleteUserPreset(const std::filesystem::path& directory, const std::string& name,
                       std::string& error)
{
  error.clear();
  const std::filesystem::path file = directory / PresetFileName(name);
  std::error_code filesystemError;

  if (!std::filesystem::remove(file, filesystemError) || filesystemError)
  {
    error = "could not remove preset file: " + file.string();
    return false;
  }

  return true;
}
} // namespace galah::host
