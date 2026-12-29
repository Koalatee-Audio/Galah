#include "galahhost/ProductEditor.h"

#include "IControls.h"

#include "galahiplug/UiElementFactory.h"

namespace galah::host
{
namespace
{
/** Labels for a multi-position element: the exposed parameter's value labels,
 *  or "Clean|Dirty" typed into the element text. */
std::vector<std::string> ElementLabels(const iplug::StudioProject& project,
                                      const iplug::UiElement& element)
{
  for (const galah::ExposedParameter& parameter : project.Graph().ExposedParameters())
  {
    if (parameter.id == element.parameter)
      return parameter.valueLabels;
  }

  std::vector<std::string> labels;
  std::size_t start = 0;

  while (start < element.text.size())
  {
    const std::size_t bar = element.text.find('|', start);
    labels.push_back(element.text.substr(
      start, bar == std::string::npos ? std::string::npos : bar - start));

    if (bar == std::string::npos)
      break;

    start = bar + 1;
  }

  return labels;
}
} // namespace

ProductUi AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                            const iplug::StudioProject& project,
                            const iplug::Theme& theme,
                            const ProductUiBinding& binding,
                            const ::iplug::igraphics::IRECT& frame, float scale)
{
  using namespace ::iplug::igraphics;

  iplug::UiBinding uiBinding;
  uiBinding.parameterIndex = binding.parameterIndex;
  uiBinding.parameterBound = binding.parameterBound;
  uiBinding.parameterActive = binding.parameterActive;
  uiBinding.action = binding.action;
  uiBinding.fileBound = binding.fileBound;
  uiBinding.fileActive = binding.fileActive;
  uiBinding.filePath = binding.filePath;
  uiBinding.chooseFile = binding.chooseFile;
  uiBinding.labels = [&project](const iplug::UiElement& element)
  { return ElementLabels(project, element); };
  uiBinding.bitmap = binding.bitmap;
  // The product editor is the designed canvas: anything hanging past it is
  // clipped.
  uiBinding.clipBounds = frame;

  // The product's spec coordinates are fitted into the centred frame (the
  // same mapping GalahStudio's preview uses); the theme is already scaled.
  std::vector<iplug::AttachedUiElement> attached = iplug::AttachUiElements(
    graphics, project.Ui(), theme, uiBinding,
    [&frame, scale](const iplug::UiElement& element)
    {
      return IRECT(frame.L + element.x * scale, frame.T + element.y * scale,
                   frame.L + (element.x + element.width) * scale,
                   frame.T + (element.y + element.height) * scale);
    });

  ProductUi ui;

  for (const iplug::AttachedUiElement& entry : attached)
  {
    if (entry.element->type == iplug::UiElementType::Meter)
    {
      ProductMeter meter;
      meter.control = static_cast<galah::iplug::GainMeterControl*>(entry.control);
      meter.left = binding.storeIndex ? binding.storeIndex(entry.element->parameter) : -1;
      meter.right = entry.element->parameterRight.empty()
                      ? meter.left
                      : (binding.storeIndex ? binding.storeIndex(entry.element->parameterRight)
                                            : -1);

      if (meter.control != nullptr && meter.left >= 0)
        ui.meters.push_back(meter);
    }
    else if (entry.element->type == iplug::UiElementType::Tuner)
    {
      ProductTuner tuner;
      tuner.control = static_cast<galah::iplug::TunerControl*>(entry.control);
      tuner.frequency =
        binding.storeIndex ? binding.storeIndex(entry.element->parameter) : -1;
      tuner.level = entry.element->parameterRight.empty()
                      ? -1
                      : (binding.storeIndex ? binding.storeIndex(entry.element->parameterRight)
                                            : -1);

      if (tuner.control != nullptr && tuner.frequency >= 0)
        ui.tuners.push_back(tuner);
    }
  }

  ui.elements = std::move(attached);
  return ui;
}
} // namespace galah::host
