#include "galahhost/ProductEditor.h"

#include "IControls.h"

#include "galahiplug/ChoiceControls.h"
#include "galahiplug/DialKnobControl.h"
#include "galahiplug/PedalControls.h"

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

void AttachProductUi(::iplug::igraphics::IGraphics& graphics,
                     const iplug::GraphDocument& document, const iplug::Theme& theme,
                     const HostParameterIndex& parameterIndex, int bypassParameter)
{
  using namespace ::iplug::igraphics;

  for (const iplug::UiElement& element : document.Ui().elements)
  {
    const IRECT bounds(element.x, element.y, element.x + element.width,
                       element.y + element.height);

    switch (element.type)
    {
      case iplug::UiElementType::Knob:
      {
        const int index = parameterIndex(element.parameter);

        if (index >= 0)
          graphics.AttachControl(
            new iplug::DialKnobControl(bounds, index, theme, element.text.c_str()));

        break;
      }
      case iplug::UiElementType::Label:
      {
        IText text(theme.textNormal, EAlign::Center, theme.text);

        if (element.style == 1)
          text = IText(theme.textTitle, EAlign::Center, theme.text).WithFont(theme.fontDisplay);
        else if (element.style == 2)
          text = IText(theme.textSmall, EAlign::Center, theme.dimText).WithFont(theme.fontBody);
        else
          text = IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody);

        graphics.AttachControl(new ITextControl(bounds, element.text.c_str(), text));
        break;
      }
      case iplug::UiElementType::Panel:
        graphics.FillRect(theme.panel, bounds);
        break;
      case iplug::UiElementType::Footswitch:
        if (bypassParameter >= 0)
          graphics.AttachControl(new iplug::FootswitchControl(bounds, bypassParameter, theme));

        break;
      case iplug::UiElementType::Led:
        // The parameter is bypass: the light is on while the pedal is active.
        if (bypassParameter >= 0)
          graphics.AttachControl(
            new iplug::LedControl(bounds, bypassParameter, theme, /*invert*/ true));

        break;
      case iplug::UiElementType::Toggle:
      {
        const int index = parameterIndex(element.parameter);

        if (index >= 0)
          graphics.AttachControl(new iplug::ToggleSwitchControl(
            bounds, index, theme, ElementLabels(document, element)));

        break;
      }
      case iplug::UiElementType::Tab:
      {
        const int index = parameterIndex(element.parameter);

        if (index >= 0)
          graphics.AttachControl(new iplug::ChoiceStripControl(
            bounds, index,
            IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme,
            ElementLabels(document, element)));

        break;
      }
      default:
        // No control yet: the element stays in the document for later.
        break;
    }
  }
}
} // namespace galah::host
