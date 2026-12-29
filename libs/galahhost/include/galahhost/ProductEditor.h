#pragma once

#include <functional>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galahiplug/StudioProject.h"
#include "galahiplug/GainMeterControl.h"
#include "galahiplug/Theme.h"
#include "galahiplug/TunerControl.h"
#include "galahiplug/UiElementFactory.h"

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

/** One attached tuner and the store entries it reads. */
struct ProductTuner
{
  galah::iplug::TunerControl* control = nullptr;
  int frequency = -1;
  int level = -1;
  double lastFrequency = -1.0;
  double lastLevel = -1.0;
};

/** What the product editor needs from its host. */
struct ProductUiBinding
{
  HostParameterIndex parameterIndex;
  /** Whether an exposed parameter id exists (inputs or output-only). */
  std::function<bool(const std::string&)> parameterBound;
  /** Store index of an exposed parameter id, or -1 (meters read it). */
  std::function<int(const std::string&)> storeIndex;
  /** Whether an exposed parameter or macro is active in the running graph. */
  std::function<bool(const std::string&)> parameterActive;
  /** Runs a button's named action; may be empty. */
  std::function<void(const std::string&)> action;
  /** Bitmap for an embedded asset name; may be empty. */
  std::function<::iplug::igraphics::IBitmap(const std::string&)> bitmap;
  /** Whether an exposed file id exists. */
  std::function<bool(const std::string&)> fileBound;
  /** Whether an exposed file is active in the running graph. */
  std::function<bool(const std::string&)> fileActive;
  /** Current path for an exposed file id. */
  std::function<std::string(const std::string&)> filePath;
  /** Runs a file selector's browse action. */
  std::function<void(const std::string&)> chooseFile;
};

/** Controls the product editor attached: the meters to feed and every bound
 *  control so the host can refresh their disabled states after a rebuild. */
struct ProductUi
{
  std::vector<ProductMeter> meters;
  std::vector<ProductTuner> tuners;
  std::vector<galah::iplug::AttachedUiElement> elements;
};

/**
 * Attaches the controls declared by the document's UI spec.
 */
ProductUi AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                            const iplug::StudioProject& project,
                            const iplug::Theme& theme,
                            const ProductUiBinding& binding,
                            const ::iplug::igraphics::IRECT& frame, float scale = 1.f);
} // namespace galah::host
