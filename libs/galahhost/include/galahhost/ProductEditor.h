#pragma once

#include <functional>
#include <string>

#include "IPlug_include_in_plug_hdr.h"

#include "galahiplug/GraphDocument.h"
#include "galahiplug/Theme.h"

namespace galah::host
{
/** Maps an exposed parameter id to its host parameter index, or -1. */
using HostParameterIndex = std::function<int(const std::string&)>;

/**
 * Attaches the controls declared by the document's UI spec.
 *
 * bypassParameter is the host parameter a footswitch toggles and an LED shows
 * (-1 disables both). Element types that have no control yet (buttons,
 * meters, tabs) are skipped so a document written ahead of the kit still
 * opens.
 */
void AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                     const iplug::GraphDocument& document, const iplug::Theme& theme,
                     const HostParameterIndex& parameterIndex,
                     int bypassParameter = -1);
} // namespace galah::host
