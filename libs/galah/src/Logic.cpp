#include "galah/Logic.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace galah
{
namespace
{
ParameterDesc MakeParam(const char* id, const char* name, const char* description, double minValue,
                         double maxValue, double defaultValue, const char* unit = "",
                         ParameterFlags flags = ParameterFlags::None)
{
  ParameterDesc desc;
  desc.id = id;
  desc.name = name;
  desc.description = description;
  desc.minValue = minValue;
  desc.maxValue = maxValue;
  desc.defaultValue = defaultValue;
  desc.unit = unit;
  desc.flags = flags;
  return desc;
}

ParameterDesc MakeOutput(const char* id, const char* name, const char* description,
                           const char* unit = "")
{
  return MakeParam(id, name, description, -std::numeric_limits<double>::infinity(),
                    std::numeric_limits<double>::infinity(), 0.0, unit, ParameterFlags::Output);
}

ParameterDesc MakeBooleanOutput(const char* id, const char* name, const char* description)
{
  ParameterDesc desc = MakeParam(id, name, description, 0.0, 1.0, 0.0, "",
                                 ParameterFlags::Stepped | ParameterFlags::Boolean |
                                   ParameterFlags::Output);
  desc.valueLabels = {"No", "Yes"};
  return desc;
}

double Param(const std::atomic<double>* values, int index)
{
  return values != nullptr ? values[index].load(std::memory_order_relaxed) : 0.0;
}
} // namespace

// ---- LogicNodeBase ----

void LogicNodeBase::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "LogicNodeBase needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  Reset();
}

bool LogicNodeBase::ProcessControl(const ProcessContext& context)
{
  if (mParameters == nullptr || mOutputs == nullptr)
    return false;

  Evaluate(context);
  return false;
}

// ---- ValueNode ----

std::vector<ParameterDesc> ValueNode::GetParameterDescs() const
{
  return {MakeParam("value", "Value",
                      "An internal number; wire it to parameters or other logic. Add an "
                      "exposed value node to show a value to the host or UI.",
                      -std::numeric_limits<double>::infinity(),
                      std::numeric_limits<double>::infinity(), 0.0)};
}

std::vector<ParameterDesc> ExposedValueNode::GetParameterDescs() const
{
  return {MakeParam("value", "Value",
                      "A control value exposed to the host and UI. Wire it to parameters "
                      "or other logic.",
                      -std::numeric_limits<double>::infinity(),
                      std::numeric_limits<double>::infinity(), 0.0)};
}

std::vector<ParameterDesc> ExposedOutputNode::GetParameterDescs() const
{
  return {MakeParam("value", "Value",
                      "A display-only output exposed to the product UI. Drive it from a "
                      "control wire such as a meter level.",
                      -std::numeric_limits<double>::infinity(),
                      std::numeric_limits<double>::infinity(), 0.0)};
}

// ---- ScaleOffsetNode ----

std::vector<ParameterDesc> ScaleOffsetNode::GetParameterDescs() const
{
  return {
    MakeParam("input", "Input", "The value to map.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("scale", "Scale", "Multiplier applied to the input.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 1.0),
    MakeParam("offset", "Offset", "Added after scaling.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeOutput("out", "Output", "The mapped value: offset + scale * input."),
  };
}

void ScaleOffsetNode::Evaluate(const ProcessContext& /*context*/)
{
  const double input = Param(mParameters, 0);
  const double scale = Param(mParameters, 1);
  const double offset = Param(mParameters, 2);
  WriteOutput(3, offset + scale * input);
}

// ---- MathNode ----

std::vector<ParameterDesc> MathNode::GetParameterDescs() const
{
  ParameterDesc operation = MakeParam("operation", "Operation",
                                       "The arithmetic applied to A and B.", 0.0, 3.0, 0.0, "",
                                       ParameterFlags::Stepped);
  operation.valueLabels = {"Add", "Subtract", "Multiply", "Divide"};

  return {
    operation,
    MakeParam("a", "A", "First operand.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("b", "B", "Second operand.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeOutput("out", "Output", "The result of the operation."),
  };
}

void MathNode::Evaluate(const ProcessContext& /*context*/)
{
  const int operation = std::clamp(
    static_cast<int>(std::lround(Param(mParameters, 0))), 0, 3);
  const double a = Param(mParameters, 1);
  const double b = Param(mParameters, 2);
  double result = 0.0;

  switch (static_cast<Operation>(operation))
  {
    case Operation::Add: result = a + b; break;
    case Operation::Subtract: result = a - b; break;
    case Operation::Multiply: result = a * b; break;
    case Operation::Divide: result = std::abs(b) > 1e-12 ? a / b : 0.0; break;
  }

  if (!std::isfinite(result))
    result = 0.0;

  WriteOutput(3, result);
}

// ---- ClampNode ----

std::vector<ParameterDesc> ClampNode::GetParameterDescs() const
{
  return {
    MakeParam("input", "Input", "The value to clamp.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("min", "Min", "Lower limit.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("max", "Max", "Upper limit.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 1.0),
    MakeOutput("out", "Output", "The value limited between Min and Max."),
  };
}

void ClampNode::Evaluate(const ProcessContext& /*context*/)
{
  const double input = Param(mParameters, 0);
  const double first = Param(mParameters, 1);
  const double second = Param(mParameters, 2);
  const double low = std::min(first, second);
  const double high = std::max(first, second);
  WriteOutput(3, std::clamp(input, low, high));
}

// ---- TempoSyncNode ----

std::vector<std::string> TempoSyncNode::DivisionLabels()
{
  return {"1/4", "1/8", "1/8D", "1/8T", "1/16", "1/32"};
}

std::vector<double> TempoSyncNode::DivisionFractions()
{
  // Fractions of a whole note: quarter, eighth, dotted eighth, eighth triplet,
  // sixteenth and thirty-second.
  return {0.25, 0.125, 0.1875, 1.0 / 12.0, 0.0625, 0.03125};
}

std::vector<ParameterDesc> TempoSyncNode::GetParameterDescs() const
{
  ParameterDesc division = MakeParam("division", "Division",
                                      "Note length in musical time; the output is that long at the "
                                      "current tempo.",
                                      0.0, static_cast<double>(DivisionLabels().size() - 1), 1.0, "",
                                      ParameterFlags::Stepped);
  division.valueLabels = DivisionLabels();

  return {
    division,
    MakeOutput("out", "Time", "The note length in milliseconds at the current host tempo.", "ms"),
  };
}

void TempoSyncNode::Evaluate(const ProcessContext& context)
{
  const int index = std::clamp(static_cast<int>(std::lround(Param(mParameters, 0))), 0,
                                static_cast<int>(DivisionFractions().size()) - 1);
  const double fraction = DivisionFractions()[static_cast<std::size_t>(index)];
  const double tempo = context.tempoBpm;
  const double wholeNoteMs = tempo > 0.0 ? 240000.0 / tempo : 0.0;
  WriteOutput(1, fraction * wholeNoteMs);
}

// ---- UnitConversionNode ----

std::vector<std::string> UnitConversionNode::UnitLabels()
{
  return {"percent", "linear", "db", "hz", "khz", "samples", "ms"};
}

std::vector<ParameterDesc> UnitConversionNode::GetParameterDescs() const
{
  ParameterDesc from = MakeParam("from", "From", "The unit of the input value.", 0.0,
                                   static_cast<double>(UnitLabels().size() - 1), 0.0, "",
                                   ParameterFlags::Stepped);
  from.valueLabels = UnitLabels();
  ParameterDesc to = MakeParam("to", "To", "The unit of the output value.", 0.0,
                                 static_cast<double>(UnitLabels().size() - 1), 1.0, "",
                                 ParameterFlags::Stepped);
  to.valueLabels = UnitLabels();

  return {
    MakeParam("input", "Input", "The value to convert.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    from,
    to,
    MakeOutput("out", "Output", "The converted value."),
  };
}

void UnitConversionNode::Evaluate(const ProcessContext& /*context*/)
{
  enum Unit
  {
    Percent = 0,
    Linear = 1,
    Db = 2,
    Hz = 3,
    Khz = 4,
    Samples = 5,
    Ms = 6
  };

  const double input = Param(mParameters, 0);
  const int from = std::clamp(static_cast<int>(std::lround(Param(mParameters, 1))), 0, 6);
  const int to = std::clamp(static_cast<int>(std::lround(Param(mParameters, 2))), 0, 6);
  double value = input;

  if (from != to)
  {
    switch (from)
    {
      case Percent:
        if (to == Linear)
          value = input * 0.01;
        break;
      case Linear:
        if (to == Percent)
          value = input * 100.0;
        else if (to == Db)
          value = input > 0.0 ? 20.0 * std::log10(input) : -100.0;
        break;
      case Db:
        if (to == Linear)
          value = std::pow(10.0, input / 20.0);
        break;
      case Hz:
        if (to == Khz)
          value = input * 0.001;
        break;
      case Khz:
        if (to == Hz)
          value = input * 1000.0;
        break;
      case Samples:
        if (to == Ms && mSampleRate > 0.0)
          value = input * 1000.0 / mSampleRate;
        break;
      case Ms:
        if (to == Samples && mSampleRate > 0.0)
          value = input * mSampleRate / 1000.0;
        break;
      default: break;
    }
  }

  WriteOutput(3, std::isfinite(value) ? value : 0.0);
}

// ---- SelectNode ----

std::vector<ParameterDesc> SelectNode::GetParameterDescs() const
{
  ParameterDesc select = MakeParam("select", "Select", "Which input is passed: A (0) or B (1).",
                                    0.0, 1.0, 0.0, "", ParameterFlags::Stepped);
  select.valueLabels = {"A", "B"};

  return {
    select,
    MakeParam("a", "A", "Value passed when Select is A.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("b", "B", "Value passed when Select is B.", -std::numeric_limits<double>::infinity(),
               std::numeric_limits<double>::infinity(), 0.0),
    MakeOutput("out", "Output", "The selected value."),
  };
}

void SelectNode::Evaluate(const ProcessContext& /*context*/)
{
  const int select = static_cast<int>(std::lround(Param(mParameters, 0)));
  WriteOutput(3, select >= 1 ? Param(mParameters, 2) : Param(mParameters, 1));
}

// ---- IsMonoNode / IsStereoNode ----

std::vector<ParameterDesc> IsMonoNode::GetParameterDescs() const
{
  return {MakeBooleanOutput(
    "out", "Mono",
    "1 when the containing graph's external input is mono, 0 when it is stereo. Use it to "
    "switch a stereo-aware control or branch.")};
}

void IsMonoNode::Evaluate(const ProcessContext& /*context*/)
{
  WriteOutput(0, mGraphInputLayout == ChannelLayout::Mono ? 1.0 : 0.0);
}

std::vector<ParameterDesc> IsStereoNode::GetParameterDescs() const
{
  return {MakeBooleanOutput(
    "out", "Stereo",
    "1 when the containing graph's external input is stereo, 0 when it is mono. Use it to "
    "switch a stereo-aware control or branch.")};
}

void IsStereoNode::Evaluate(const ProcessContext& /*context*/)
{
  WriteOutput(0, mGraphInputLayout == ChannelLayout::Stereo ? 1.0 : 0.0);
}
} // namespace galah
