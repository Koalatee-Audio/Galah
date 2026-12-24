#include "galahhost/ProductEditor.h"

#include "IControls.h"

#include "galahiplug/UiElementFactory.h"

namespace galah::host
{
namespace
{
/** Labels for a multi-position element: the exposed parameter's value labels,
 *  or "Clean|Dirty" typed into the element text. */
std::vector<std::string> ElementLabels(const iplug::GraphDocument& document,
                                      const iplug::UiElement& element)
{
  for (const galah::ExposedParameter& parameter : document.Product().parameters)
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

std::vector<ProductMeter> AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                                          const iplug::GraphDocument& document,
                                          const iplug::Theme& theme,
                                          const ProductUiBinding& binding)
{
  using namespace ::iplug::igraphics;

  iplug::UiBinding uiBinding;
  uiBinding.parameterIndex = binding.parameterIndex;
  uiBinding.labels = [&document](const iplug::UiElement& element)
  { return ElementLabels(document, element); };
  uiBinding.bitmap = binding.bitmap;
  uiBinding.bypassParameter = binding.bypassParameter;
  // The product editor is the designed canvas: anything hanging past it is
  // clipped.
  uiBinding.clipBounds = graphics.GetBounds();

  // The product's spec coordinates are the editor's pixels.
  const std::vector<iplug::AttachedUiElement> attached = iplug::AttachUiElements(
    graphics, document.Ui(), theme, uiBinding,
    [](const iplug::UiElement& element)
    {
      return IRECT(element.x, element.y, element.x + element.width,
                   element.y + element.height);
    });

  std::vector<ProductMeter> meters;

  for (const iplug::AttachedUiElement& entry : attached)
  {
    if (entry.element->type != iplug::UiElementType::Meter)
      continue;

    ProductMeter meter;
    meter.control = static_cast<galah::iplug::GainMeterControl*>(entry.control);
    meter.left = binding.storeIndex ? binding.storeIndex(entry.element->parameter) : -1;
    meter.right = entry.element->parameterRight.empty()
                    ? meter.left
                    : (binding.storeIndex ? binding.storeIndex(entry.element->parameterRight)
                                          : -1);

    if (meter.control != nullptr && meter.left >= 0)
      meters.push_back(meter);
  }

  return meters;
}
} // namespace galah::host
