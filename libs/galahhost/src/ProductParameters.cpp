#include "galahhost/ProductParameters.h"

#include <cmath>
#include <vector>

#include "galah/Parameter.h"

namespace galah::host
{
namespace
{
/** A parameter the processor writes (a meter level) is display-only: the host
 *  must not automate it, so it gets no host parameter index. */
bool IsOutputOnly(const ExposedParameter& parameter)
{
  return HasFlag(parameter.flags, ParameterFlags::Output);
}

/** Continuous parameters use the shared readout: the stored value first, then
 *  the scaled value and unit when a scale applies ("0.5 (50%)"), or the value
 *  and its unit ("18 dB", "0.2"). The unit is part of that text, so the caller
 *  leaves the host label empty to avoid duplicating it. */
::iplug::IParam::DisplayFunc ParameterDisplayFunc(const ExposedParameter& parameter)
{
  const double scale =
    std::isfinite(parameter.displayScale) && parameter.displayScale > 0.0
      ? parameter.displayScale
      : 1.0;
  const std::string unit = parameter.unit;
  return [scale, unit](double value, WDL_String& display)
  {
    const std::string formatted = galah::FormatParameterValue(value, unit, scale);
    display.Set(formatted.c_str());
  };
}

double ValidSkew(const ExposedParameter& parameter)
{
  return std::isfinite(parameter.skew) && parameter.skew > 0.0 ? parameter.skew : 1.0;
}

/** Registers a toggle, a labelled choice or a continuous number, keeping the
 *  graph's own values: a choice starting at zero uses InitEnum (indices),
 *  any other integer range uses InitInt, and display texts are keyed to the
 *  real values. */
void InitializeHostParameter(::iplug::IParam& hostParameter,
                             const ExposedParameter& parameter)
{
  const HostParameterDomain domain = HostParameterDomainOf(parameter);

  if (domain.kind == HostParameterDomain::Kind::Toggle)
  {
    hostParameter.InitBool(parameter.name.c_str(), domain.defaultValue >= 0.5,
                           parameter.unit.c_str(), 0, parameter.group.c_str(),
                           domain.valueLabels[0].c_str(), domain.valueLabels[1].c_str());
    return;
  }

  if (domain.kind == HostParameterDomain::Kind::Choice)
  {
    const int minValue = static_cast<int>(std::lround(domain.minValue));
    const int maxValue = static_cast<int>(std::lround(domain.maxValue));
    const int defaultValue = static_cast<int>(std::lround(domain.defaultValue));
    const int count = static_cast<int>(domain.valueLabels.size());

    if (minValue == 0)
      hostParameter.InitEnum(parameter.name.c_str(), defaultValue, count,
                             parameter.unit.c_str(), 0, parameter.group.c_str());
    else
      hostParameter.InitInt(parameter.name.c_str(), defaultValue, minValue, maxValue,
                            parameter.unit.c_str(), 0, parameter.group.c_str());

    for (int item = 0; item < count; ++item)
      hostParameter.SetDisplayText(minValue + item,
                                   domain.valueLabels[static_cast<std::size_t>(item)].c_str());
    return;
  }

  const ::iplug::IParam::DisplayFunc display = ParameterDisplayFunc(parameter);
  hostParameter.InitDouble(parameter.name.c_str(), domain.defaultValue, domain.minValue,
                           domain.maxValue, 0.01, "", 0, parameter.group.c_str(),
                           ::iplug::IParam::ShapePowCurve(ValidSkew(parameter)),
                           ::iplug::IParam::kUnitCustom, display);
}
} // namespace

int ProductParameterCount(const std::vector<ExposedParameter>& parameters)
{
  int count = 0;

  for (const ExposedParameter& parameter : parameters)
  {
    if (!IsOutputOnly(parameter))
      ++count;
  }

  return count;
}

void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const std::vector<ExposedParameter>& parameters)
{
  int index = 0;

  for (const ExposedParameter& parameter : parameters)
  {
    if (IsOutputOnly(parameter))
      continue;

    ::iplug::IParam* hostParameter = plugin.GetParam(index++);
    InitializeHostParameter(*hostParameter, parameter);
  }
}

int ProductParameterCount(const iplug::GraphDocument& document)
{
  return ProductParameterCount(document.ExposedParameters());
}

void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const iplug::GraphDocument& document)
{
  RegisterProductParameters(plugin, document.ExposedParameters());
}
} // namespace galah::host
