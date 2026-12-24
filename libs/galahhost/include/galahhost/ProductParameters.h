#pragma once

#include "IPlugEditorDelegate.h"

#include "galahiplug/GraphDocument.h"

namespace galah::host
{
/** Host parameter count of a product: exposed parameters, then macros, then
 *  the footswitch. */
int ProductParameterCount(const iplug::GraphDocument& document);

/**
 * Registers the document's host parameters on a plugin: exposed parameters
 * and macros in document order, then the footswitch as a boolean. Exposed
 * parameters flagged Output (meter levels) are display-only and get no host
 * index. Macros come after the exposed parameters so host indices match
 * ProductRuntime.
 */
void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const iplug::GraphDocument& document);
} // namespace galah::host
