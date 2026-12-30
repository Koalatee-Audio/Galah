#pragma once

#include <map>
#include <string>
#include <vector>

#include "galah/ProcessorRegistry.h"

namespace galah::host
{
/**
 * Overrides the NAM/IR loader factories so a loader's `state["default"]` can
 * name an archive resource (`resources/<path>`), loaded from the resource
 * bytes with the in-memory loaders. A user-selected `state["file"]` still
 * takes precedence and loads from the filesystem; a `state["default"]` that is
 * not a `resources/...` path also stays a filesystem path.
 *
 * `resources` is the archive's resource map keyed relative to `resources/`.
 * Missing or malformed resources are appended to `errors` and leave the loader
 * unloaded (pass-through) instead of failing compilation.
 */
void RegisterArchiveResourceLoaders(
  ProcessorRegistry& registry,
  const std::map<std::string, std::vector<unsigned char>>& resources,
  std::vector<std::string>& errors);
} // namespace galah::host
