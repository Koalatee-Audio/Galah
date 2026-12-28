#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "galahhost/ProductState.h"

namespace galah::host
{
/** Version of the preset file written by SavePresetJson(). Version 2 belongs
 *  to the split formats and carries the v7 graph JSON; pre-split v1 preset
 *  files are rejected. */
inline constexpr int kPresetFileVersion = 2;

/** File extension of a user preset. */
inline constexpr const char* kPresetFileExtension = ".galahpreset";

/** Name of the built-in preset that restores the document's defaults. */
inline constexpr const char* kDefaultPresetName = "Default";

/** One entry in the product's preset browser. */
struct PresetEntry
{
  std::string name;
  /** False for the built-in Default preset, true for a user preset file. */
  bool user = false;
};

/**
 * Serializes a named product state as a preset file: version, name, the graph
 * as JSON (the `galah/GraphJson.h` model) and every host parameter value in
 * host order. The graph is stored as JSON rather than the binary graph chunk
 * so a preset stays readable and hand-editable; LoadPresetJson() converts it
 * back to the chunk the runtime restores from.
 */
std::string SavePresetJson(const std::string& name, const ProductState& state);

/**
 * Parses a preset file written by SavePresetJson(). The target is only
 * replaced on success; malformed files, a newer version and invalid fields
 * are reported through error.
 *
 * Migration path: a newer preset version is rejected as a whole (a build
 * cannot know what it would drop); pre-split v1 files are rejected and a
 * future layout change adds an explicit upgrade for every older version.
 */
bool LoadPresetJson(const std::string& json, std::string& name, ProductState& state,
                     std::string& error);

/**
 * User preset folder for a product: `%APPDATA%/<manufacturer>/<product>/presets`
 * on Windows, `~/Library/Application Support/<manufacturer>/<product>/presets`
 * on macOS and `<XDG_CONFIG_HOME or ~/.config>/<manufacturer>/<product>/presets`
 * elsewhere. Empty manufacturer/product fall back to "Koalatee Audio"/"Product".
 */
std::filesystem::path UserPresetDirectory(const std::string& manufacturer,
                                           const std::string& productName);

/** File name for a preset name: path-illegal characters are replaced, leading
 *  and trailing whitespace and trailing dots are trimmed, and the extension
 *  is appended. Never empty. */
std::string PresetFileName(const std::string& name);

/** Lists the user presets in directory, sorted by name (case-insensitive).
 *  Missing folders and files that fail to parse are skipped. */
std::vector<PresetEntry> ListUserPresets(const std::filesystem::path& directory);

/** Reads a preset file. Same failure rules as LoadPresetJson(). */
bool LoadPresetFile(const std::filesystem::path& file, std::string& name, ProductState& state,
                     std::string& error);

/** Writes (or overwrites) a user preset under directory, creating it when
 *  missing. Returns false with error on I/O failure. */
bool SaveUserPreset(const std::filesystem::path& directory, const std::string& name,
                     const ProductState& state, std::string& error);

/** Deletes a user preset file. Returns false with error when it is missing or
 *  cannot be removed. */
bool DeleteUserPreset(const std::filesystem::path& directory, const std::string& name,
                       std::string& error);
} // namespace galah::host
