#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "galah/Product.h"

#include "galahiplug/GraphDocument.h"
#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/**
 * The product-layer project edited by GalahStudio and hosted by GalahHost:
 * a main pure-graph document, its product metadata, UI spec/theme and the
 * extra lab files/resources packaged in the `.galahstudio.zip` archive.
 *
 * Archive v1 layout:
 * - `project.galahstudio.json` - project v4: product metadata (including the
 *   semantic product version), UI spec/theme
 * - `main.galahlab.json`       - the main pure graph document (v11)
 * - `labs/<path>`              - dependency lab files
 * - `resources/<path>`         - UI fonts/images and other assets
 *
 * Only the current project version is accepted; older project files are
 * rejected without migration.
 */
class StudioProject
{
public:
  static constexpr int kProjectVersion = 4;
  static constexpr int kArchiveVersion = 1;

  GraphDocument& Graph() { return mGraph; }
  const GraphDocument& Graph() const { return mGraph; }

  UiSpec& Ui() { return mUi; }
  const UiSpec& Ui() const { return mUi; }

  galah::ProductMetadata& Product() { return mProduct; }
  const galah::ProductMetadata& Product() const { return mProduct; }

  /** Dependency lab files keyed by path relative to `labs/`. */
  std::map<std::string, std::vector<unsigned char>>& Labs() { return mLabs; }
  const std::map<std::string, std::vector<unsigned char>>& Labs() const { return mLabs; }

  /** Resources keyed by path relative to `resources/`. */
  std::map<std::string, std::vector<unsigned char>>& Resources() { return mResources; }
  const std::map<std::string, std::vector<unsigned char>>& Resources() const
  {
    return mResources;
  }

  /** Serializes `project.galahstudio.json` (metadata and UI, no graph). */
  std::string SaveProjectJson() const;

  /** Parses `project.galahstudio.json` into metadata and UI. The target is
   *  kept on failure. */
  bool LoadProjectJson(const std::string& json, std::string& error);

  /** Serializes the whole `.galahstudio.zip` archive (store method). */
  bool SaveArchive(std::vector<unsigned char>& bytes, std::string& error) const;

  /** Parses a `.galahstudio.zip` archive; keeps the current project on
   *  failure. */
  bool LoadArchive(const std::vector<unsigned char>& bytes, std::string& error);

  bool SaveArchiveFile(const std::filesystem::path& file, std::string& error) const;
  bool LoadArchiveFile(const std::filesystem::path& file, std::string& error);

private:
  GraphDocument mGraph;
  UiSpec mUi;
  galah::ProductMetadata mProduct;
  std::map<std::string, std::vector<unsigned char>> mLabs;
  std::map<std::string, std::vector<unsigned char>> mResources;
};
} // namespace galah::iplug
