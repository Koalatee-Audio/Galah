#pragma once

#include <filesystem>
#include <string>

namespace galah::host
{
/** Version of the standalone app settings file. */
inline constexpr int kProductSettingsVersion = 1;

/**
 * Standalone app preferences for one product, stored next to its preset folder
 * (`<user config>/<manufacturer>/<product>/settings.json`). These are app
 * preferences, not product state: they are not part of host state or presets.
 */
struct ProductAppSettings
{
  /** Feed both host input channels to the graph; false feeds channel 1 only
   *  (duplicated when the graph input is stereo). */
  bool inputStereo = true;
};

/** Path of the per-product standalone settings file. */
std::filesystem::path UserSettingsFile(const std::string& manufacturer,
                                        const std::string& productName);

/** Serializes settings as versioned JSON. */
std::string SaveProductSettingsJson(const ProductAppSettings& settings);

/** Parses settings JSON. A newer version or invalid field is an error and
 *  leaves the target untouched. */
bool LoadProductSettingsJson(const std::string& json, ProductAppSettings& settings,
                              std::string& error);

/** Reads a settings file; false with error on I/O or format failure. */
bool LoadSettingsFile(const std::filesystem::path& file, ProductAppSettings& settings,
                        std::string& error);

/** Writes a settings file, creating parent folders; false with error on I/O
 *  failure. */
bool SaveSettingsFile(const std::filesystem::path& file, const ProductAppSettings& settings,
                        std::string& error);

/** Loads the product's standalone settings, returning defaults when the file is
 *  missing or invalid. */
ProductAppSettings LoadUserSettings(const std::string& manufacturer,
                                      const std::string& productName);

/** Saves the product's standalone settings next to its presets. */
bool SaveUserSettings(const std::string& manufacturer, const std::string& productName,
                        const ProductAppSettings& settings, std::string& error);
} // namespace galah::host
