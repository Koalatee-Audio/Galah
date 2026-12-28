#pragma once

#include <vector>

#include "galah/ProcessorRegistry.h"
#include "galahiplug/NodeCatalog.h"

namespace galah::lab
{
/**
 * The processor types the lab can put in a graph. Each entry is a plain
 * Galah processor; the tool adds no product-specific behaviour.
 */
ProcessorRegistry MakeLabRegistry();

/** Types offered by the registry, in palette order. */
const std::vector<galah::iplug::NodeTypeSource>& LabTypes();
} // namespace galah::lab
