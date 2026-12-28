#pragma once

#include "galah/ProcessorRegistry.h"

namespace galah::host
{
/**
 * The processor types every product can build from: the core galah node set.
 * Products that link galahnam register its NAM and IR nodes on top.
 */
ProcessorRegistry MakeStandardRegistry();
} // namespace galah::host
