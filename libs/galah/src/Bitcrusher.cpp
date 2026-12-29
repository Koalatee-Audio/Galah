#include "galah/Bitcrusher.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace galah
{
namespace
{
constexpr int kMinBits = 1;
constexpr int kMaxBits = 16;
constexpr int kMaxDownsample = 64;

double FiniteOr(double value, double fallback)
{
  return std::isfinite(value) ? value : fallback;
}
} // namespace

std::vector<ParameterDesc> BitcrusherProcessor::GetParameterDescs() const
{
  ParameterDesc bits;
  bits.id = "bits";
  bits.name = "Bits";
  bits.minValue = static_cast<double>(kMinBits);
  bits.maxValue = static_cast<double>(kMaxBits);
  bits.defaultValue = static_cast<double>(kMaxBits);
  bits.flags = ParameterFlags::Stepped;
  bits.description =
    "Quantization resolution in bits. Lower values step the signal coarsely for a grittier, "
    "digital distortion; 16 is almost transparent.";

  ParameterDesc downsample;
  downsample.id = "downsample";
  downsample.name = "Downsample";
  downsample.minValue = 1.0;
  downsample.maxValue = static_cast<double>(kMaxDownsample);
  downsample.defaultValue = 1.0;
  downsample.flags = ParameterFlags::Stepped;
  downsample.description =
    "Sample-rate reduction: holds each quantized sample for this many samples. 1 is off; higher "
    "values add metallic aliasing and crunch.";

  return {bits, downsample};
}

void BitcrusherProcessor::Reset()
{
  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    mHeld[channel] = 0.0;
    mHoldCounter[channel] = 0;
  }
}

void BitcrusherProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "BitcrusherProcessor needs its parameter values");

  const int bits = std::clamp(
    static_cast<int>(std::lround(FiniteOr(mParameters[0].load(std::memory_order_relaxed), 16.0))),
    kMinBits, kMaxBits);
  const int holdLength = std::clamp(
    static_cast<int>(std::lround(FiniteOr(mParameters[1].load(std::memory_order_relaxed), 1.0))),
    1, kMaxDownsample);
  const double step = 1.0 / std::ldexp(1.0, bits - 1);
  const int channels = ChannelCount(mLayout);

  for (int channel = 0; channel < channels; ++channel)
  {
    const int sourceChannel = std::min(channel, inputs[0]->numChannels - 1);
    const Sample* input = inputs[0]->Channel(sourceChannel);
    Sample* output = outputs[0]->Channel(channel);
    double held = mHeld[channel];
    int counter = mHoldCounter[channel];

    for (int frame = 0; frame < context.numFrames; ++frame)
    {
      if (counter == 0)
      {
        const double sample = static_cast<double>(input[frame]);

        if (std::isfinite(sample))
          held = std::round(sample / step) * step;
        else
          held = 0.0;

        counter = holdLength;
      }

      output[frame] = static_cast<Sample>(held);
      --counter;
    }

    mHeld[channel] = held;
    mHoldCounter[channel] = counter;
  }
}
} // namespace galah
