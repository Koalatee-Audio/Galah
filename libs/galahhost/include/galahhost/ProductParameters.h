#pragma once

#include "IPlugEditorDelegate.h"

#include "galah/Product.h"

namespace galah::host
{
/** Host parameter count of a product: graph-exposed inputs in display order. */
int ProductParameterCount(const std::vector<galah::ExposedParameter>& parameters);

/**
 * Registers the exposed parameter view on a plugin in exposed display order
 * (NodeDesc::displayOrder, ties broken by node index).
 * Exposed outputs (meter/logic levels) are display-only and get no host index.
 */
void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const std::vector<galah::ExposedParameter>& parameters);
} // namespace galah::host
