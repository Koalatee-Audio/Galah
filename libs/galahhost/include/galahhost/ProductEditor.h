#pragma once

#include <functional>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galahiplug/GraphDocument.h"
#include "galahiplug/GainMeterControl.h"
#include "galahiplug/Theme.h"

namespace galah::host
{
/** Maps an exposed parameter id to its host parameter index, or -1. */
using HostParameterIndex = std::function<int(const std::string&)>;

/** One attached meter and the store entries it displays. */
struct ProductMeter
{
  galah::iplug::GainMeterControl* control = nullptr;
  int left = -1;
  int right = -1;
  double lastLeft = -1.0;
  double lastRight = -1.0;
};

/** What the product editor needs from its host. */
struct ProductUiBinding
{
  HostParameterIndex parameterIndex;
  /** Store index of an exposed parameter id, or -1 (meters read it). */
  std::function<int(const std::string&)> storeIndex;
  /** Bitmap for an embedded asset name; may be empty. */
  std::function<::iplug::igraphics::IBitmap(const std::string&)> bitmap;
  /** Host parameter a footswitch toggles and an LED shows; -1 disables both. */
  int bypassParameter = -1;
};

/**
 * Attaches the controls declared by the document's UI spec and returns the
 * meters so the host can feed them from the graph store.
 *
 * Element types that have no control yet (buttons until the logic blocks
 * land) are skipped so a document written ahead of the kit still opens.
 */
std::vector<ProductMeter> AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                                          const iplug::GraphDocument& document,
                                          const iplug::Theme& theme,
                                          const ProductUiBinding& binding);
} // namespace galah::host
