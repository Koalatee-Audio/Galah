#include "galah/LevelCalibrationNodes.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "galah/LevelCalibration.h"

namespace galah
{
namespace
{
// Same de-click ramp as the gain nodes.
constexpr double kSmoothingMs = 10.0;

// Store index of gain_db (the only parameter Process reads).
constexpr int kParamGainDb = 7;

// Node ids are stored as doubles; 2^53 is the largest exactly representable
// integer (and far above the editor's small per-graph counter).
constexpr double kMaxProbeReference = 9007199254740992.0;

ParameterDesc MakeParam(const char* id, const char* name, const char* description, double minValue,
                        double maxValue, double defaultValue, const char* unit,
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

double DecibelsToAmplitude(double decibels)
{
  return std::pow(10.0, decibels / 20.0);
}
} // namespace

LevelProbeProcessor::LevelProbeProcessor(ChannelLayout layout) : mLayout(layout) {}

void LevelProbeProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  const int channels = ChannelCount(mLayout);
  const int frames = context.numFrames;

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* input = inputs[0]->channels[channel];
    Sample* output = outputs[0]->channels[channel];
    std::copy(input, input + frames, output);
  }
}

LevelNormalizeProcessor::LevelNormalizeProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> LevelNormalizeProcessor::GetParameterDescs() const
{
  ParameterDesc probe = MakeParam(
    "probe", "Probe",
    "The Level Probe marker that starts the section this node levels. It must be a Level "
    "Probe node in this graph; calibration renders the section between that probe and this "
    "node.",
    0.0, kMaxProbeReference, 0.0, "");

  ParameterDesc metric = MakeParam(
    "metric", "Metric",
    "How the calibrated level is measured: Level is the average level of noise-like sounds; "
    "Loudness is a K-weighted loudness measure that suits reverbs and long tails.",
    0.0, 1.0, 0.0, "", ParameterFlags::Stepped);
  metric.valueLabels = {"Level", "Loudness"};

  ParameterDesc autoRecalibrate = MakeParam(
    "auto_recalibrate", "Auto Recalibrate",
    "When On, recalibrates this node automatically whenever its section changes.",
    0.0, 1.0, 0.0, "", ParameterFlags::Stepped | ParameterFlags::Boolean);
  autoRecalibrate.valueLabels = {"Off", "On"};

  ParameterDesc gainClamped = MakeParam(
    "gain_clamped", "Gain Limited",
    "Yes when the last calibration hit Max Gain, the Ceiling, or the -60 dB minimum instead of "
    "reaching Output Target, so the result may be quieter than requested.",
    0.0, 1.0, 0.0, "", ParameterFlags::Stepped | ParameterFlags::Boolean | ParameterFlags::Output);
  gainClamped.valueLabels = {"No", "Yes"};

  return {
    std::move(probe),
    MakeParam("input_target_db", "Input Target",
              "The level of the test signal sent into the measured section; also the level the "
              "section's own input is assumed to have.",
              -60.0, 0.0, kCalibrationDefaultInputTargetDb, "dB"),
    MakeParam("output_target_db", "Output Target",
              "The level the measured section should reach after the calibration gain.",
              -60.0, 0.0, kCalibrationDefaultOutputTargetDb, "dB"),
    MakeParam("max_gain_db", "Max Gain",
              "The largest boost calibration may apply; it never raises the level by more than "
              "this.",
              0.0, 60.0, kCalibrationDefaultMaxGainDb, "dB"),
    MakeParam("ceiling_db", "Ceiling",
              "The highest peak the calibrated test signal may reach; calibration lowers the "
              "gain if it would go over this limit.",
              -24.0, 0.0, kCalibrationDefaultCeilingDb, "dB"),
    std::move(metric),
    std::move(autoRecalibrate),
    MakeParam("gain_db", "Gain",
              "The gain calibration applies to the signal. Calibration sets this; you can also "
              "adjust it by hand.",
              kCalibrationMinGainDb, 60.0, 0.0, "dB"),
    MakeParam("measured_level_db", "Measured Level",
              "The level measured by the last calibration, in dB (0 dB is a full-scale square "
              "wave; a full-scale sine is about -3 dB). Calibration updates this.",
              kCalibrationSilenceDb, std::numeric_limits<double>::infinity(),
              kCalibrationSilenceDb, "dB", ParameterFlags::Output),
    MakeParam("measured_peak_db", "Measured Peak",
              "The highest peak measured by the last calibration, in dB. Calibration updates "
              "this.",
              kCalibrationSilenceDb, std::numeric_limits<double>::infinity(),
              kCalibrationSilenceDb, "dB", ParameterFlags::Output),
    std::move(gainClamped),
  };
}

void LevelNormalizeProcessor::ValidateNodeReferences(const GraphDesc& graph, NodeId nodeId,
                                                     std::vector<GraphError>& errors) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(graph.nodes.size()))
    return;

  const NodeDesc& node = graph.nodes[static_cast<std::size_t>(nodeId)];
  double probe = 0.0;

  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == "probe")
      probe = value.value;
  }

  const auto fail = [&](std::string reason)
  {
    GraphError error;
    error.code = GraphErrorCode::InvalidParameter;
    error.node = nodeId;
    const std::string label =
      node.id != 0 ? "node #" + std::to_string(node.id) + " (index " +
                       std::to_string(nodeId) + ")"
                   : "node index " + std::to_string(nodeId);
    error.message = label + ": parameter 'probe' " + std::move(reason);
    errors.push_back(std::move(error));
  };

  if (!std::isfinite(probe) || probe < 1.0 || probe > kMaxProbeReference ||
      std::floor(probe) != probe)
  {
    fail("must be the node id of a level_probe node in this graph");
    return;
  }

  const std::uint64_t reference = static_cast<std::uint64_t>(probe);

  for (const NodeDesc& candidate : graph.nodes)
  {
    if (candidate.id != reference)
      continue;

    if (candidate.typeId == "level_probe")
      return;

    fail("references node " + std::to_string(reference) + " of type '" + candidate.typeId +
         "', not a level_probe node");
    return;
  }

  fail("references node " + std::to_string(reference) + ", which does not exist in this graph");
}

void LevelNormalizeProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "LevelNormalizeProcessor needs a sample rate from the project");
  mSmoother.Prepare(static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));

  // Start settled so a freshly prepared graph renders its gain exactly.
  mSmoother.Reset(mParameters != nullptr
                    ? DecibelsToAmplitude(mParameters[kParamGainDb].load(std::memory_order_relaxed))
                    : 1.0);
}

void LevelNormalizeProcessor::Reset()
{
  mSmoother.Reset(
    mParameters != nullptr
      ? DecibelsToAmplitude(mParameters[kParamGainDb].load(std::memory_order_relaxed))
      : mSmoother.Target());
}

void LevelNormalizeProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                      AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "LevelNormalizeProcessor needs its parameter values");

  const double target = DecibelsToAmplitude(
    mParameters[kParamGainDb].load(std::memory_order_relaxed));
  mSmoother.SetTarget(target);

  const int channels = ChannelCount(mLayout);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double gain = mSmoother.Next();

    for (int channel = 0; channel < channels; ++channel)
      outputs[0]->channels[channel][frame] = inputs[0]->channels[channel][frame] * gain;
  }
}
} // namespace galah
