#pragma once

#include "galah/ProcessorRegistry.h"

namespace galah::lab
{
/**
 * The processor types the lab can put in a graph. Each entry is a plain
 * Galah processor; the tool adds no product-specific behaviour.
 */
ProcessorRegistry MakeLabRegistry();

/** Type ids offered by the registry, in palette order. */
const std::vector<std::string>& LabTypeIds();
} // namespace galah::lab
