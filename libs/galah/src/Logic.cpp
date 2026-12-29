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

double FiniteParam(const std::atomic<double>* values, int index, double fallback = 0.0)
{
  const double value = Param(values, index);
  return std::isfinite(value) ? value : fallback;
}

int SteppedIndex(const std::atomic<double>* values, int index, int count, int fallback = 0)
{
  if (count <= 0)
    return 0;

  const double raw = FiniteParam(values, index, static_cast<double>(fallback));
  return std::clamp(static_cast<int>(std::lround(raw)), 0, count - 1);
}

bool BooleanParam(const std::atomic<double>* values, int index)
{
  const double value = Param(values, index);
  return std::isfinite(value) && value >= 0.5;
}

double BooleanValue(bool value)
{
  return value ? 1.0 : 0.0;
}

ParameterDesc MakeBooleanInput(const char* id, const char* name, const char* description)
{
  ParameterDesc desc = MakeParam(id, name, description, 0.0, 1.0, 0.0, "",
                                 ParameterFlags::Stepped | ParameterFlags::Boolean);
  desc.valueLabels = {"Off", "On"};
  return desc;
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
  ParameterDesc operation = MakeParam(
    "operation", "Operation",
    "The calculation applied to A and B. Unary functions (Absolute, Exponential, Logarithm, "
    "Square Root, Round, Sign) use A only.",
    0.0, 13.0, 0.0, "", ParameterFlags::Stepped);
  operation.valueLabels = {"Add",     "Subtract", "Multiply", "Divide",  "Min",
                           "Max",     "Absolute", "Power",    "Exponential",
                           "Logarithm", "Square Root", "Round", "Sign", "Modulo"};

  return {
    operation,
    MakeParam("a", "A", "First operand (or the only operand for unary functions).",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("b", "B", "Second operand.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeOutput("out", "Output", "The result of the operation."),
  };
}

void MathNode::Evaluate(const ProcessContext& /*context*/)
{
  const int operation = SteppedIndex(mParameters, 0, 14);
  const double a = FiniteParam(mParameters, 1);
  const double b = FiniteParam(mParameters, 2);
  double result = 0.0;

  switch (static_cast<Operation>(operation))
  {
    case Operation::Add: result = a + b; break;
    case Operation::Subtract: result = a - b; break;
    case Operation::Multiply: result = a * b; break;
    case Operation::Divide: result = std::abs(b) > 1e-12 ? a / b : 0.0; break;
    case Operation::Min: result = std::min(a, b); break;
    case Operation::Max: result = std::max(a, b); break;
    case Operation::Abs: result = std::abs(a); break;
    case Operation::Pow: result = std::pow(a, b); break;
    case Operation::Exp: result = std::exp(a); break;
    case Operation::Log: result = a > 0.0 ? std::log(a) : 0.0; break;
    case Operation::Sqrt: result = a >= 0.0 ? std::sqrt(a) : 0.0; break;
    case Operation::Round: result = std::round(a); break;
    case Operation::Sign: result = a > 0.0 ? 1.0 : (a < 0.0 ? -1.0 : 0.0); break;
    case Operation::Modulo: result = std::abs(b) > 1e-12 ? std::fmod(a, b) : 0.0; break;
  }

  if (!std::isfinite(result))
    result = 0.0;

  WriteOutput(3, result);
}

// ---- CompareNode ----

std::vector<ParameterDesc> CompareNode::GetParameterDescs() const
{
  ParameterDesc operation = MakeParam(
    "operation", "Operation", "How A is compared with B; the result is 1 when true and 0 when false.",
    0.0, 5.0, 0.0, "", ParameterFlags::Stepped);
  operation.valueLabels = {"==", "!=", "<", "<=", ">", ">="};

  return {
    operation,
    MakeParam("a", "A", "First value.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("b", "B", "Second value.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeBooleanOutput("out", "Result", "1 when the comparison is true, otherwise 0."),
  };
}

void CompareNode::Evaluate(const ProcessContext& /*context*/)
{
  const double rawA = Param(mParameters, 1);
  const double rawB = Param(mParameters, 2);

  if (!std::isfinite(rawA) || !std::isfinite(rawB))
  {
    WriteOutput(3, 0.0);
    return;
  }

  const int operation = SteppedIndex(mParameters, 0, 6);
  bool result = false;

  switch (operation)
  {
    case 0: result = rawA == rawB; break;
    case 1: result = rawA != rawB; break;
    case 2: result = rawA < rawB; break;
    case 3: result = rawA <= rawB; break;
    case 4: result = rawA > rawB; break;
    default: result = rawA >= rawB; break;
  }

  WriteOutput(3, BooleanValue(result));
}

// ---- ThresholdNode ----

std::vector<ParameterDesc> ThresholdNode::GetParameterDescs() const
{
  return {
    MakeParam("input", "Input", "The value to test against the threshold.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("threshold", "Threshold",
              "Input level at which the output turns on. It stays on until the input falls "
              "below Threshold minus Hysteresis.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.5),
    MakeParam("hysteresis", "Hysteresis",
              "How far below the threshold the input must fall before the output turns off; "
              "stops a noisy signal from chattering on and off.",
              0.0, std::numeric_limits<double>::infinity(), 0.1),
    MakeBooleanOutput("out", "Result", "1 while the input is above the switching band."),
  };
}

void ThresholdNode::Reset()
{
  mOn = false;
}

void ThresholdNode::Evaluate(const ProcessContext& /*context*/)
{
  const double input = FiniteParam(mParameters, 0);
  const double threshold = FiniteParam(mParameters, 1, 0.5);
  const double hysteresis = std::max(0.0, FiniteParam(mParameters, 2, 0.1));

  if (input >= threshold)
    mOn = true;
  else if (input < threshold - hysteresis)
    mOn = false;

  WriteOutput(3, BooleanValue(mOn));
}

// ---- LogicOperationNode ----

std::vector<ParameterDesc> LogicOperationNode::GetParameterDescs() const
{
  ParameterDesc operation = MakeParam(
    "operation", "Operation", "The Boolean rule applied to A and B. NOT uses A only.",
    0.0, 3.0, 0.0, "", ParameterFlags::Stepped);
  operation.valueLabels = {"AND", "OR", "XOR", "NOT"};

  return {
    operation,
    MakeParam("a", "A", "First Boolean value: 1 or above is true, 0 is false.", 0.0, 1.0, 0.0),
    MakeParam("b", "B", "Second Boolean value: 1 or above is true, 0 is false.", 0.0, 1.0, 0.0),
    MakeBooleanOutput("out", "Result", "The Boolean result, 1 for true and 0 for false."),
  };
}

void LogicOperationNode::Evaluate(const ProcessContext& /*context*/)
{
  const int operation = SteppedIndex(mParameters, 0, 4);
  const bool a = BooleanParam(mParameters, 1);
  const bool b = BooleanParam(mParameters, 2);
  bool result = false;

  switch (operation)
  {
    case 0: result = a && b; break;
    case 1: result = a || b; break;
    case 2: result = a != b; break;
    default: result = !a; break;
  }

  WriteOutput(3, BooleanValue(result));
}

// ---- LookupNode ----

std::vector<ParameterDesc> LookupNode::GetParameterDescs() const
{
  ParameterDesc select = MakeParam(
    "select", "Select",
    "Which stored value is passed to the output. Use it for a multi-position mode switch "
    "without building a chain of A/B selectors.",
    0.0, 7.0, 0.0, "", ParameterFlags::Stepped);
  select.valueLabels = {"1", "2", "3", "4", "5", "6", "7", "8"};

  std::vector<ParameterDesc> descs;
  descs.push_back(select);

  for (int index = 0; index < 8; ++index)
  {
    const std::string number = std::to_string(index + 1);
    descs.push_back(MakeParam(("value" + std::to_string(index)).c_str(),
                              ("Value " + number).c_str(),
                              ("The value passed when Select is " + number + ".").c_str(),
                              -std::numeric_limits<double>::infinity(),
                              std::numeric_limits<double>::infinity(), 0.0));
  }

  descs.push_back(MakeOutput("out", "Output", "The stored value chosen by Select."));
  return descs;
}

void LookupNode::Evaluate(const ProcessContext& /*context*/)
{
  const int select = SteppedIndex(mParameters, 0, 8);
  WriteOutput(9, FiniteParam(mParameters, 1 + select));
}

// ---- RemapNode ----

std::vector<ParameterDesc> RemapNode::GetParameterDescs() const
{
  ParameterDesc shape = MakeParam(
    "shape", "Shape",
    "How the input position is curved between the two ends: Linear is even, Exponential "
    "packs changes near the top, Logarithmic packs them near the bottom, and Power follows "
    "the Curve exponent.",
    0.0, 3.0, 0.0, "", ParameterFlags::Stepped);
  shape.valueLabels = {"Linear", "Exponential", "Logarithmic", "Power"};

  return {
    MakeParam("input", "Input", "The value to remap.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("in_min", "Input Min", "Input value that maps to the bottom of the output range.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("in_max", "Input Max", "Input value that maps to the top of the output range.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 1.0),
    MakeParam("out_min", "Output Min", "Output value at the bottom of the input range.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("out_max", "Output Max", "Output value at the top of the input range.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 1.0),
    shape,
    MakeParam("curve", "Curve",
              "Bend amount for the non-linear shapes: higher values bend more strongly.",
              0.01, 10.0, 1.0),
    MakeOutput("out", "Output", "The remapped value."),
  };
}

void RemapNode::Evaluate(const ProcessContext& /*context*/)
{
  const double input = FiniteParam(mParameters, 0);
  const double inMin = FiniteParam(mParameters, 1, 0.0);
  const double inMax = FiniteParam(mParameters, 2, 1.0);
  const double outMin = FiniteParam(mParameters, 3, 0.0);
  const double outMax = FiniteParam(mParameters, 4, 1.0);
  const int shape = SteppedIndex(mParameters, 5, 4);
  const double curve = std::clamp(FiniteParam(mParameters, 6, 1.0), 0.01, 10.0);

  double t = 0.0;

  if (std::abs(inMax - inMin) > 1e-12)
    t = std::clamp((input - inMin) / (inMax - inMin), 0.0, 1.0);

  double curved = t;

  switch (shape)
  {
    case 1:
    {
      const double denominator = std::exp(curve) - 1.0;
      curved = denominator > 1e-12 ? (std::exp(curve * t) - 1.0) / denominator : t;
      break;
    }
    case 2:
    {
      const double numerator = std::exp(curve) - 1.0;
      curved = numerator > 1e-12 ? std::log(1.0 + numerator * t) / curve : t;
      break;
    }
    case 3:
      curved = std::pow(t, curve);
      break;
    default:
      curved = t;
      break;
  }

  double result = outMin + curved * (outMax - outMin);

  if (!std::isfinite(result))
    result = 0.0;

  WriteOutput(7, result);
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
  return {"1/4",   "1/8",   "1/8D",  "1/8T",  "1/16",  "1/32",  "1/1",
          "1/2",   "1/2D",  "1/2T",  "1/4D",  "1/4T",  "1/16D", "1/16T",
          "1/32D", "1/32T", "1/64"};
}

std::vector<double> TempoSyncNode::DivisionFractions()
{
  // Fractions of a whole note. Existing indices stay fixed; longer, dotted
  // and triplet values, plus 1/64, are appended.
  return {0.25,   0.125,  0.1875, 1.0 / 12.0, 0.0625, 0.03125, 1.0,
          0.5,    0.75,   1.0 / 3.0, 0.375, 1.0 / 6.0, 0.09375, 1.0 / 24.0,
          0.046875, 1.0 / 48.0, 0.015625};
}

std::vector<ParameterDesc> TempoSyncNode::GetParameterDescs() const
{
  ParameterDesc division = MakeParam("division", "Division",
                                      "Note length in musical time; the output is that long at the "
                                      "current tempo. D means dotted, T means triplet.",
                                      0.0, static_cast<double>(DivisionLabels().size() - 1), 1.0, "",
                                      ParameterFlags::Stepped);
  division.valueLabels = DivisionLabels();

  return {
    division,
    MakeOutput("out", "Time", "The note length in milliseconds at the current host tempo.", "ms"),
    MakeParam("multiplier", "Multiplier",
              "Scales the selected note length: 1 keeps it, 2 makes it twice as long, and 0.5 "
              "makes it half as long.",
              0.0, 64.0, 1.0),
    MakeOutput("bpm", "Tempo", "The current host tempo in beats per minute; 0 when no tempo is set.",
               "BPM"),
  };
}

void TempoSyncNode::Evaluate(const ProcessContext& context)
{
  const int index = SteppedIndex(mParameters, 0,
                                 static_cast<int>(DivisionFractions().size()), 1);
  const double fraction = DivisionFractions()[static_cast<std::size_t>(index)];
  const double multiplier = std::clamp(FiniteParam(mParameters, 2, 1.0), 0.0, 64.0);
  const double tempo = std::isfinite(context.tempoBpm) ? context.tempoBpm : 0.0;
  const double wholeNoteMs = tempo > 0.0 ? 240000.0 / tempo : 0.0;
  WriteOutput(1, fraction * multiplier * wholeNoteMs);
  WriteOutput(3, tempo > 0.0 ? tempo : 0.0);
}

// ---- UnitConversionNode ----

std::vector<std::string> UnitConversionNode::UnitLabels()
{
  return {"percent", "linear", "db", "hz", "khz", "samples", "ms", "s",
          "bpm", "period ms", "midi", "semitones", "cents", "ratio"};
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
    Ms = 6,
    Seconds = 7,
    Bpm = 8,
    PeriodMs = 9,
    Midi = 10,
    Semitones = 11,
    Cents = 12,
    Ratio = 13
  };

  const double input = Param(mParameters, 0);
  const int from = SteppedIndex(mParameters, 1, 14);
  const int to = SteppedIndex(mParameters, 2, 14, 1);
  double value = input;

  if (from != to)
  {
    const auto dimension = [](int unit) {
      if (unit <= Db)
        return 0; // amplitude: percent, linear, dB
      if (unit == Hz || unit == Khz || unit == Bpm || unit == PeriodMs || unit == Midi)
        return 1; // frequency / tempo / pitch
      if (unit == Samples || unit == Ms || unit == Seconds)
        return 2; // time
      return 3; // semitones, cents, ratio
    };

    if (dimension(from) == dimension(to))
    {
      const int kind = dimension(from);
      double canonical = input;

      if (kind == 0)
      {
        if (from == Percent)
          canonical = input * 0.01;
        else if (from == Db)
          canonical = std::pow(10.0, input / 20.0);
      }
      else if (kind == 1)
      {
        if (from == Khz)
          canonical = input * 1000.0;
        else if (from == Bpm)
          canonical = input / 60.0;
        else if (from == PeriodMs)
          canonical = input > 0.0 ? 1000.0 / input : 0.0;
        else if (from == Midi)
          canonical = 440.0 * std::pow(2.0, (input - 69.0) / 12.0);
      }
      else if (kind == 2)
      {
        if (from == Samples)
        {
          if (mSampleRate > 0.0)
            canonical = input / mSampleRate;
        }
        else if (from == Ms)
          canonical = input * 0.001;
      }
      else
      {
        if (from == Semitones)
          canonical = std::pow(2.0, input / 12.0);
        else if (from == Cents)
          canonical = std::pow(2.0, input / 1200.0);
      }

      value = canonical;

      if (kind == 0)
      {
        if (to == Percent)
          value = canonical * 100.0;
        else if (to == Db)
          value = canonical > 0.0 ? 20.0 * std::log10(canonical) : -100.0;
      }
      else if (kind == 1)
      {
        if (to == Khz)
          value = canonical * 0.001;
        else if (to == Bpm)
          value = canonical * 60.0;
        else if (to == PeriodMs)
          value = canonical > 0.0 ? 1000.0 / canonical : 0.0;
        else if (to == Midi)
          value = canonical > 0.0 ? 69.0 + 12.0 * std::log2(canonical / 440.0) : 0.0;
      }
      else if (kind == 2)
      {
        if (to == Samples)
        {
          if (mSampleRate > 0.0)
            value = canonical * mSampleRate;
          else
            value = input;
        }
        else if (to == Ms)
          value = canonical * 1000.0;
      }
      else
      {
        if (to == Semitones)
          value = canonical > 0.0 ? 12.0 * std::log2(canonical) : 0.0;
        else if (to == Cents)
          value = canonical > 0.0 ? 1200.0 * std::log2(canonical) : 0.0;
      }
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
  const bool selectB = BooleanParam(mParameters, 0);
  WriteOutput(3, FiniteParam(mParameters, selectB ? 2 : 1));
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

// ---- SlewNode ----

std::vector<ParameterDesc> SlewNode::GetParameterDescs() const
{
  return {
    MakeParam("input", "Input", "The control value to smooth.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("rise_ms", "Rise",
              "How long a full 0-to-1 jump upward takes. 0 follows the input immediately.",
              0.0, 10000.0, 100.0, "ms"),
    MakeParam("fall_ms", "Fall",
              "How long a full 1-to-0 jump downward takes. 0 follows the input immediately.",
              0.0, 10000.0, 100.0, "ms"),
    MakeOutput("out", "Output", "The smoothed value."),
  };
}

void SlewNode::Reset()
{
  mValue = 0.0;
}

void SlewNode::Evaluate(const ProcessContext& context)
{
  const double target = FiniteParam(mParameters, 0);
  const double riseMs = std::clamp(FiniteParam(mParameters, 1, 100.0), 0.0, 10000.0);
  const double fallMs = std::clamp(FiniteParam(mParameters, 2, 100.0), 0.0, 10000.0);
  const double deltaSeconds = mSampleRate > 0.0
                                ? static_cast<double>(std::max(0, context.numFrames)) / mSampleRate
                                : 0.0;

  if (target > mValue)
  {
    if (riseMs <= 0.0 || deltaSeconds <= 0.0)
      mValue = deltaSeconds > 0.0 ? target : mValue;
    else
      mValue = std::min(target, mValue + deltaSeconds / (riseMs * 0.001));
  }
  else if (target < mValue)
  {
    if (fallMs <= 0.0 || deltaSeconds <= 0.0)
      mValue = deltaSeconds > 0.0 ? target : mValue;
    else
      mValue = std::max(target, mValue - deltaSeconds / (fallMs * 0.001));
  }

  WriteOutput(3, std::isfinite(mValue) ? mValue : 0.0);
}

// ---- LatchNode ----

std::vector<ParameterDesc> LatchNode::GetParameterDescs() const
{
  return {
    MakeBooleanInput("set", "Set", "When on, turns the latch on."),
    MakeBooleanInput("reset", "Reset", "When on, turns the latch off and takes priority over Set."),
    MakeBooleanInput("toggle", "Toggle", "Each rising edge flips the latch between off and on."),
    MakeBooleanOutput("out", "Output", "The remembered on/off state."),
  };
}

void LatchNode::Reset()
{
  mValue = false;
  mPreviousToggle = false;
}

void LatchNode::Evaluate(const ProcessContext& /*context*/)
{
  const bool set = BooleanParam(mParameters, 0);
  const bool reset = BooleanParam(mParameters, 1);
  const bool toggle = BooleanParam(mParameters, 2);

  if (reset)
    mValue = false;
  else if (set)
    mValue = true;
  else if (toggle && !mPreviousToggle)
    mValue = !mValue;

  mPreviousToggle = toggle;
  WriteOutput(3, BooleanValue(mValue));
}

// ---- EdgeNode ----

std::vector<ParameterDesc> EdgeNode::GetParameterDescs() const
{
  ParameterDesc mode = MakeParam(
    "mode", "Mode",
    "Rising fires when the input turns on, Falling when it turns off, and Change on either "
    "change.",
    0.0, 2.0, 0.0, "", ParameterFlags::Stepped);
  mode.valueLabels = {"Rising", "Falling", "Change"};

  return {
    MakeBooleanInput("input", "Input", "The on/off signal watched for a change."),
    mode,
    MakeBooleanOutput("out", "Pulse",
                      "1 for the control pass in which the selected edge happened, otherwise 0."),
  };
}

void EdgeNode::Reset()
{
  mPrevious = false;
}

void EdgeNode::Evaluate(const ProcessContext& /*context*/)
{
  const bool current = BooleanParam(mParameters, 0);
  const int mode = SteppedIndex(mParameters, 1, 3);
  bool pulse = false;

  if (mode == 0)
    pulse = current && !mPrevious;
  else if (mode == 1)
    pulse = !current && mPrevious;
  else
    pulse = current != mPrevious;

  mPrevious = current;
  WriteOutput(2, BooleanValue(pulse));
}

// ---- SampleHoldNode ----

std::vector<ParameterDesc> SampleHoldNode::GetParameterDescs() const
{
  return {
    MakeParam("input", "Input", "The value captured when the trigger turns on.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeBooleanInput("trigger", "Trigger", "A rising edge captures Input and holds it."),
    MakeOutput("out", "Output", "The value captured at the last trigger."),
  };
}

void SampleHoldNode::Reset()
{
  mHeld = 0.0;
  mPreviousTrigger = false;
}

void SampleHoldNode::Evaluate(const ProcessContext& /*context*/)
{
  const bool trigger = BooleanParam(mParameters, 1);

  if (trigger && !mPreviousTrigger)
    mHeld = FiniteParam(mParameters, 0);

  mPreviousTrigger = trigger;
  WriteOutput(2, std::isfinite(mHeld) ? mHeld : 0.0);
}

// ---- ClockNode ----

std::vector<ParameterDesc> ClockNode::GetParameterDescs() const
{
  ParameterDesc phase = MakeParam("phase", "Phase",
                                  "Position through the current cycle, from 0 to 1.",
                                  0.0, 1.0, 0.0, "", ParameterFlags::Output);
  return {
    MakeParam("rate", "Rate", "How many cycles per second the clock runs.",
              0.01, 1000.0, 1.0, "Hz"),
    MakeBooleanOutput("pulse", "Pulse",
                      "1 for a control pass in which the clock finished a cycle."),
    phase,
  };
}

void ClockNode::Reset()
{
  mPhase = 0.0;
}

void ClockNode::Evaluate(const ProcessContext& context)
{
  const double rate = std::clamp(FiniteParam(mParameters, 0, 1.0), 0.01, 1000.0);
  const double deltaSeconds = mSampleRate > 0.0
                                ? static_cast<double>(std::max(0, context.numFrames)) / mSampleRate
                                : 0.0;
  mPhase += rate * deltaSeconds;
  bool pulse = false;

  if (mPhase >= 1.0)
  {
    const double wrapped = std::floor(mPhase);
    mPhase -= wrapped;
    pulse = true;
  }

  if (!std::isfinite(mPhase))
    mPhase = 0.0;

  mPhase -= std::floor(mPhase);
  WriteOutput(1, BooleanValue(pulse));
  WriteOutput(2, mPhase);
}

// ---- CounterNode ----

std::vector<ParameterDesc> CounterNode::GetParameterDescs() const
{
  ParameterDesc mode = MakeParam(
    "mode", "Mode",
    "Wrap jumps back to Min after Max; Clamp stops at the ends.", 0.0, 1.0, 0.0, "",
    ParameterFlags::Stepped);
  mode.valueLabels = {"Wrap", "Clamp"};

  return {
    MakeBooleanInput("trigger", "Trigger", "Each rising edge advances the count by Step."),
    MakeBooleanInput("reset", "Reset", "When on, returns the count to Min."),
    MakeParam("min", "Min", "Lowest count value.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 0.0),
    MakeParam("max", "Max", "Highest count value.", -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 7.0),
    MakeParam("step", "Step", "How much the count changes on each trigger.",
              -std::numeric_limits<double>::infinity(),
              std::numeric_limits<double>::infinity(), 1.0),
    mode,
    MakeOutput("out", "Output", "The current count."),
  };
}

void CounterNode::Reset()
{
  mValue = 0.0;
  mInitialized = false;
  mPreviousTrigger = false;
}

void CounterNode::Evaluate(const ProcessContext& /*context*/)
{
  double low = FiniteParam(mParameters, 2, 0.0);
  double high = FiniteParam(mParameters, 3, 7.0);

  if (high < low)
    std::swap(low, high);

  const double step = FiniteParam(mParameters, 4, 1.0);
  const int mode = SteppedIndex(mParameters, 5, 2);
  const bool trigger = BooleanParam(mParameters, 0);
  const bool reset = BooleanParam(mParameters, 1);

  if (!mInitialized)
  {
    mValue = low;
    mInitialized = true;
  }

  if (reset)
  {
    mValue = low;
  }
  else if (trigger && !mPreviousTrigger)
  {
    mValue += step;

    if (mode == 0)
    {
      const double span = high - low;
      const double magnitude = std::abs(step);

      if (span <= 1e-12 || magnitude <= 1e-12)
      {
        mValue = low;
      }
      else
      {
        const int positions =
          std::max(1, static_cast<int>(std::floor(span / magnitude + 1e-9)) + 1);
        double index = std::round((mValue - low) / magnitude);
        index = std::fmod(index, static_cast<double>(positions));

        if (index < 0.0)
          index += static_cast<double>(positions);

        if (step < 0.0)
          index = static_cast<double>(positions) - 1.0 - index;

        mValue = low + index * magnitude;
      }
    }
    else
    {
      mValue = std::clamp(mValue, low, high);
    }
  }

  if (!std::isfinite(mValue))
    mValue = low;

  mPreviousTrigger = trigger;
  WriteOutput(6, mValue);
}

// ---- RandomNode ----

std::vector<ParameterDesc> RandomNode::GetParameterDescs() const
{
  return {
    MakeBooleanInput("trigger", "Trigger", "Each rising edge picks a new random value."),
    MakeOutput("out", "Output", "The current random value, between -1 and 1."),
  };
}

void RandomNode::Reset()
{
  mHeld = 0.0;
  mPreviousTrigger = false;
  mState = 0x1234567u;
}

double RandomNode::NextRandom()
{
  mState ^= mState << 13;
  mState ^= mState >> 17;
  mState ^= mState << 5;
  return static_cast<double>(mState & 0xFFFFFFu) / 8388607.5 - 1.0;
}

void RandomNode::Evaluate(const ProcessContext& /*context*/)
{
  const bool trigger = BooleanParam(mParameters, 0);

  if (trigger && !mPreviousTrigger)
    mHeld = NextRandom();

  mPreviousTrigger = trigger;
  WriteOutput(1, mHeld);
}
} // namespace galah
