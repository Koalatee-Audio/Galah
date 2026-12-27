#pragma once

#include "IPlugEditorDelegate.h"

#include "galahiplug/GraphDocument.h"

namespace galah::host
{
/** Host parameter count of a product: graph-exposed inputs in node order. */
int ProductParameterCount(const std::vector<galah::ExposedParameter>& parameters);

/**
 * Registers the exposed parameter view on a plugin in graph node order.
 * Exposed outputs (meter/logic levels) are display-only and get no host index.
 */
void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const std::vector<galah::ExposedParameter>& parameters);

/** Compatibility overload deriving the exposed view from a graph document. */
int ProductParameterCount(const iplug::GraphDocument& document);
void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const iplug::GraphDocument& document);
} // namespace galah::host
