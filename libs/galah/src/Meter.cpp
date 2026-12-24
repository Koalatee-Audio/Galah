#include "galah/Meter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <string>

namespace galah
{
namespace
{
// Parameter order in the node's contiguous store range.
constexpr int kLevelL = 0;
constexpr int kLevelR = 1;
constexpr int kChannels = 2;

// Meters show up to +12 dBFS; the domain only bounds the stored value.
constexpr double kMaxLevel = 4.0;

// Peak release: the displayed level falls by 1/e every 250 ms.
constexpr double kReleaseSeconds = 0.25;

ParameterDesc LevelDesc(const char* id, const char* name, const char* channel)
{
  ParameterDesc desc;
  desc.id = id;
  desc.name = name;
  desc.description = std::string("Peak level of the ") + channel +
                     " channel, written by the meter for the UI.";
  desc.minValue = 0.0;
  desc.maxValue = kMaxLevel;
  desc.defaultValue = 0.0;
  desc.flags = ParameterFlags::Output;
  return desc;
}

ParameterDesc ChannelsDesc(int channels)
{
  ParameterDesc desc;
  desc.id = "channels";
  desc.name = "Channels";
  desc.description = "1 for a mono signal, 2 for stereo; changing it reshapes the graph.";
  desc.minValue = 1.0;
  desc.maxValue = static_cast<double>(kMaxMeterChannels);
  desc.defaultValue = static_cast<double>(channels);
  desc.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  desc.valueLabels = {"Mono", "Stereo"};
  return desc;
}
} // namespace

MeterProcessor::MeterProcessor(int channels)
: mLayout(static_cast<ChannelLayout>(std::clamp(channels, 1, kMaxMeterChannels)))
{
}

int MeterChannelsFromNode(const NodeDesc& node)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == "channels")
      return std::clamp(static_cast<int>(std::lround(value.value)), 1, kMaxMeterChannels);
  }

  return 1;
}

std::vector<ParameterDesc> MeterProcessor::GetParameterDescs() const
{
  return {LevelDesc("levelL", "Level L", "left (or only)"),
          LevelDesc("levelR", "Level R", "right"),
          ChannelsDesc(ChannelCount(mLayout))};
}

void MeterProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "MeterProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
}

void MeterProcessor::Reset()
{
  mLevel[0] = 0.0;
  mLevel[1] = 0.0;
}

void MeterProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                             AudioBlock* const* outputs)
{
  const AudioBlock& input = *inputs[0];
  AudioBlock& output = *outputs[0];
  const int channels =
    std::min({input.numChannels, output.numChannels, ChannelCount(mLayout), kMaxMeterChannels});
  double peaks[kMaxMeterChannels] = {0.0, 0.0};

  // The tap is transparent: copy while measuring.
  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* source = input.Channel(channel);
    Sample* target = output.Channel(channel);
    double peak = 0.0;

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      const double value = source[frame];
      target[frame] = value;
      peak = std::max(peak, std::abs(value));
    }

    peaks[channel] = peak;
  }

  double decay = 0.0;

  if (mSampleRate > 0.0)
    decay = std::exp(-static_cast<double>(context.numFrames) / (mSampleRate * kReleaseSeconds));

  for (int channel = 0; channel < kMaxMeterChannels; ++channel)
    mLevel[channel] = std::max(peaks[channel], mLevel[channel] * decay);

  if (mOutputs == nullptr)
    return;

  // A mono signal fills both parameters so a stereo display reacts fully.
  mOutputs[kLevelL].store(mLevel[0], std::memory_order_relaxed);
  mOutputs[kLevelR].store(ChannelCount(mLayout) > 1 ? mLevel[1] : mLevel[0],
                         std::memory_order_relaxed);
}
} // namespace galah
