#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "galah/ProcessorRegistry.h"

namespace galah::host
{
/** Looks up an archive resource by its path relative to `resources/`; returns
 *  null when the resource is missing. The pointer must stay valid while the
 *  compiled graph is being built. */
using ArchiveResourceLookup =
  std::function<const std::vector<unsigned char>*(const std::string& relativePath)>;

/** Receives loader diagnostics while a graph using archive resources is
 *  compiled. */
using ArchiveResourceError = std::function<void(const std::string& message)>;

/**
 * Overrides the NAM/IR loader factories so a loader's `state["default"]` can
 * name an archive resource (`resources/<path>`), loaded from the resource
 * bytes with the in-memory loaders. A user-selected `state["file"]` still
 * takes precedence and loads from the filesystem; a `state["default"]` that is
 * not a `resources/...` path also stays a filesystem path.
 *
 * Missing or malformed resources are reported through `onError` and leave the
 * loader unloaded (pass-through) instead of failing compilation.
 */
void RegisterArchiveResourceLoaders(
  ProcessorRegistry& registry,
  const std::map<std::string, std::vector<unsigned char>>& resources,
  const ArchiveResourceError& onError);

/** As above, with an on-demand resource lookup (for a document's local
 *  `resources/` folder). */
void RegisterArchiveResourceLoaders(ProcessorRegistry& registry,
                                    const ArchiveResourceLookup& lookup,
                                    const ArchiveResourceError& onError);
} // namespace galah::host
