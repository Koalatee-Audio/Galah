#include "galahhost/ProductParameters.h"

#include <algorithm>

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
} // namespace

int ProductParameterCount(const iplug::GraphDocument& document)
{
  int count = 1; // The footswitch.

  for (const ExposedParameter& parameter : document.Product().parameters)
  {
    if (!IsOutputOnly(parameter))
      ++count;
  }

  return count + static_cast<int>(document.Product().macros.size());
}

void RegisterProductParameters(::iplug::IEditorDelegate& plugin,
                               const iplug::GraphDocument& document)
{
  int index = 0;

  for (const ExposedParameter& parameter : document.Product().parameters)
  {
    if (IsOutputOnly(parameter))
      continue;

    plugin.GetParam(index)
      ->InitDouble(parameter.name.c_str(), parameter.defaultValue, parameter.minValue,
                   parameter.maxValue, 0.01, parameter.unit.c_str());
    ++index;
  }

  for (const Macro& macro : document.Product().macros)
  {
    const double step = std::max((macro.maxValue - macro.minValue) / 1000.0, 1e-6);
    plugin.GetParam(index)->InitDouble(macro.name.c_str(), macro.defaultValue, macro.minValue,
                                       macro.maxValue, step, "");
    ++index;
  }

  // The footswitch stands in for iPlug's own "Bypass" host parameter, so its
  // title is distinct from it.
  plugin.GetParam(index)->InitBool("Footswitch", false);
}
} // namespace galah::host
