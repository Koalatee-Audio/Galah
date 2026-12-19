#pragma once

#include <string>
#include <vector>

#include "galah/ProcessorRegistry.h"

namespace galah::lab
{
/** One processor type offered by the lab, with its file-loading metadata. */
struct LabTypeInfo
{
  std::string typeId;
  /** Opaque node state key that holds a file path; empty when none. */
  std::string fileStateKey;
  /** File extension for the open dialog (e.g. "nam" or "wav"). */
  std::string fileExtension;
};

/**
 * The processor types the lab can put in a graph. Each entry is a plain
 * Galah processor; the tool adds no product-specific behaviour.
 */
ProcessorRegistry MakeLabRegistry();

/** Types offered by the registry, in palette order. */
const std::vector<LabTypeInfo>& LabTypes();
} // namespace galah::lab
