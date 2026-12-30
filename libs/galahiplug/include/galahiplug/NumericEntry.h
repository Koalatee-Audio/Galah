#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "IControls.h"

namespace galah::iplug
{
/**
 * Shared numeric-entry-on-value-click behavior for continuous controls.
 * Parameter-bound controls open iPlug's drawn text entry with a non-parameter
 * valIdx so the commit path calls OnTextEntryCompletion() with the raw string
 * instead of iPlug's permissive atof() path; that lets the control reject
 * invalid or non-finite text and match ParameterField.
 */

/** Parses a complete finite number; rejects empty, trailing or non-finite text. */
inline bool ParseNumericEntry(const char* text, double& value)
{
  if (text == nullptr)
    return false;

  char* end = nullptr;
  const double parsed = std::strtod(text, &end);

  if (end == text || end == nullptr)
    return false;

  while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
    ++end;

  if (*end != '\0' || !std::isfinite(parsed))
    return false;

  value = parsed;
  return true;
}

/** True for a continuous (non stepped/enum/Boolean) parameter. */
inline bool IsContinuousParameter(const ::iplug::IParam* pParam)
{
  return pParam != nullptr && pParam->Type() == ::iplug::IParam::kTypeDouble;
}

/** Opens a numeric text-property entry on a control with a custom editor. */
inline void OpenNumericTextEntry(::iplug::igraphics::IControl& control,
                                 const ::iplug::igraphics::IText& textStyle,
                                 const ::iplug::igraphics::IRECT& bounds,
                                 const char* currentText)
{
  ::iplug::igraphics::IGraphics* ui = control.GetUI();

  if (ui != nullptr)
    ui->CreateTextEntry(control, textStyle, bounds, currentText, ::iplug::kNoValIdx);
}

/** Formats a raw value for pre-filling a numeric entry field. */
inline void FormatNumericEntryValue(double value, char* buffer, int size)
{
  std::snprintf(buffer, static_cast<std::size_t>(size), "%g", value);
}

/**
 * Commits a raw numeric entry string to a parameter-bound control. Invalid or
 * non-finite text is rejected (returns false and leaves the value unchanged);
 * out-of-range values clamp through the parameter domain.
 */
inline bool CommitParameterNumericEntry(::iplug::igraphics::IControl& control, int valIdx,
                                        const char* text)
{
  double value = 0.0;

  if (!ParseNumericEntry(text, value))
    return false;

  const int paramValIdx = valIdx > ::iplug::kNoValIdx ? valIdx : 0;
  const ::iplug::IParam* pParam = control.GetParam(paramValIdx);

  if (pParam == nullptr)
    return false;

  const double constrained = pParam->Constrain(value);

  if (!std::isfinite(constrained))
    return false;

  control.SetValueFromUserInput(pParam->ToNormalized(constrained), paramValIdx);
  return true;
}
} // namespace galah::iplug
