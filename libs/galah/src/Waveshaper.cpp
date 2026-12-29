#include "galah/Waveshaper.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>

namespace galah
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

/**
 * Blackman-windowed ideal half-band: even taps other than the center are
 * exactly zero, h[center] is exactly 0.5 and the DC gain is exactly 1 (the
 * mirrored odd taps carry the other 0.5).
 */
void DesignHalfBand(double* taps, int count)
{
  const int center = (count - 1) / 2;

  for (int tap = 0; tap < count; ++tap)
  {
    const int offset = tap - center;
    double value = 0.0;

    if (offset % 2 != 0)
    {
      const double x = 0.5 * static_cast<double>(offset);
      value = 0.5 * std::sin(kPi * x) / (kPi * x);
    }

    const double phase =
      2.0 * kPi * static_cast<double>(tap) / static_cast<double>(count - 1);
    const double window = 0.42 - 0.5 * std::cos(phase) + 0.08 * std::cos(2.0 * phase);
    taps[tap] = value * window;
  }

  taps[center] = 0.5;

  double oddSum = 0.0;

  for (int tap = 0; tap < count; ++tap)
  {
    if ((tap - center) % 2 != 0)
      oddSum += taps[tap];
  }

  const double scale = oddSum != 0.0 ? 0.5 / oddSum : 0.0;

  for (int tap = 0; tap < count; ++tap)
  {
    if ((tap - center) % 2 != 0)
      taps[tap] *= scale;
  }
}
} // namespace

void WaveshaperProcessor::HalfBand::SetTaps(const double* source)
{
  std::copy(source, source + kHalfBandTaps, taps);
}

void WaveshaperProcessor::HalfBand::Reset()
{
  std::fill(history, history + kHalfBandTaps, 0.0);
  write = 0;
}

double WaveshaperProcessor::HalfBand::Process(double input)
{
  history[write] = input;

  double sum = 0.0;
  int index = write;

  for (int tap = 0; tap < kHalfBandTaps; ++tap)
  {
    if (taps[tap] != 0.0)
      sum += taps[tap] * history[index];

    index = index == 0 ? kHalfBandTaps - 1 : index - 1;
  }

  write = (write + 1) % kHalfBandTaps;
  return sum;
}

WaveshaperProcessor::WaveshaperProcessor(ChannelLayout layout) : mLayout(layout) {}

double WaveshaperProcessor::Shape(double sample, Mode mode)
{
  switch (mode)
  {
    case Mode::Soft: return std::tanh(sample);
    case Mode::Hard: return std::clamp(sample, -1.0, 1.0);
    case Mode::Cubic:
    {
      const double clamped = std::clamp(sample, -1.0, 1.0);
      // Normalized so the curve reaches +/- 1 at +/- 1.
      return 1.5 * (clamped - clamped * clamped * clamped / 3.0);
    }
    case Mode::Fold:
    {
      // Triangle fold: identity inside +/- 1, reflected back beyond it.
      const double shifted = (sample + 1.0) / 4.0;
      return 4.0 * std::fabs(shifted - std::floor(shifted + 0.5)) - 1.0;
    }
    case Mode::Diode:
    {
      // Asymmetric exponential clipping: the negative side saturates sooner
      // (slope 1 at 0, limiting at -2/3) for diode-like even harmonics.
      if (sample >= 0.0)
        return 1.0 - std::exp(-sample);

      return -(1.0 - std::exp(1.5 * sample)) / 1.5;
    }
    case Mode::Tube:
    {
      // Smooth algebraic saturation, gentler than tanh around the knee.
      return sample / std::sqrt(1.0 + sample * sample);
    }
    case Mode::Rectify:
      return std::fabs(sample);
  }

  return sample;
}

std::vector<ParameterDesc> WaveshaperProcessor::GetParameterDescs() const
{
  ParameterDesc mode;
  mode.id = "mode";
  mode.name = "Mode";
  mode.minValue = 0.0;
  mode.maxValue = static_cast<double>(Mode::Rectify);
  mode.defaultValue = static_cast<double>(Mode::Soft);
  mode.flags = ParameterFlags::Stepped;
  mode.valueLabels = {"Soft", "Hard", "Cubic", "Fold", "Diode", "Tube", "Rectify"};
  mode.description =
    "The distortion curve: Soft rounds gently, Hard clips, Cubic is a milder polynomial, Fold "
    "wraps, Diode clips asymmetrically like diodes, Tube saturates smoothly, and Rectify flips "
    "negative peaks up for octave-up fuzz.";

  // Read in Prepare(): the factor sizes the buffers and sets the latency.
  ParameterDesc oversample;
  oversample.id = "oversample";
  oversample.name = "Oversample";
  oversample.minValue = 0.0;
  oversample.maxValue = 2.0;
  oversample.defaultValue = 2.0;
  oversample.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  oversample.valueLabels = {"1x", "2x", "4x"};
  oversample.description =
    "Runs the curve at a higher rate to reduce aliasing; costs a little latency.";

  return {mode, oversample};
}

void WaveshaperProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 &&
         "WaveshaperProcessor needs a sample rate from the project");
  assert(setup.maxBlockSize > 0 &&
         "WaveshaperProcessor needs a block size from the project");

  double taps[kHalfBandTaps];
  DesignHalfBand(taps, kHalfBandTaps);

  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    mUp1[channel].SetTaps(taps);
    mDown1[channel].SetTaps(taps);
    mUp2[channel].SetTaps(taps);
    mDown2[channel].SetTaps(taps);
  }

  const int index =
    mParameters != nullptr
      ? static_cast<int>(std::lround(mParameters[1].load(std::memory_order_relaxed)))
      : 2;
  mOversampling = index <= 0 ? 1 : index == 1 ? 2 : 4;
  mLatency = mOversampling == 4 ? kLatency4x : mOversampling == 2 ? kLatency2x : 0;

  if (mOversampling >= 2)
    mBuffer2x.resize(static_cast<std::size_t>(2 * setup.maxBlockSize));
  else
    mBuffer2x.clear();

  if (mOversampling == 4)
    mBuffer4x.resize(static_cast<std::size_t>(4 * setup.maxBlockSize));
  else
    mBuffer4x.clear();

  Reset();
}

void WaveshaperProcessor::Reset()
{
  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    mUp1[channel].Reset();
    mDown1[channel].Reset();
    mUp2[channel].Reset();
    mDown2[channel].Reset();
  }
}

void WaveshaperProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "WaveshaperProcessor needs its parameter value");

  const int frames = context.numFrames;
  const int rawMode =
    static_cast<int>(std::lround(mParameters[0].load(std::memory_order_relaxed)));
  const Mode mode = static_cast<Mode>(std::clamp(rawMode, 0, static_cast<int>(Mode::Rectify)));

  const int channels = ChannelCount(mLayout);

  for (int channel = 0; channel < channels; ++channel)
  {
    const Sample* input = inputs[0]->Channel(channel);
    Sample* output = outputs[0]->Channel(channel);
    HalfBand& up1 = mUp1[channel];
    HalfBand& down1 = mDown1[channel];
    HalfBand& up2 = mUp2[channel];
    HalfBand& down2 = mDown2[channel];

    if (mOversampling == 1)
    {
      for (int frame = 0; frame < frames; ++frame)
        output[frame] = Shape(input[frame], mode);

      continue;
    }

    assert(2 * frames <= static_cast<int>(mBuffer2x.size()) &&
           "block larger than the prepared maxBlockSize");

    // 2x up. The half-band has h[center] = 0.5, so scaling the input by two
    // makes the even phase the delayed input and the odd phase the
    // interpolated samples.
    for (int frame = 0; frame < frames; ++frame)
    {
      mBuffer2x[static_cast<std::size_t>(2 * frame)] = up1.Process(2.0 * input[frame]);
      mBuffer2x[static_cast<std::size_t>(2 * frame + 1)] = up1.Process(0.0);
    }

    if (mOversampling == 2)
    {
      for (int frame = 0; frame < 2 * frames; ++frame)
      {
        const std::size_t index = static_cast<std::size_t>(frame);
        mBuffer2x[index] = Shape(mBuffer2x[index], mode);
      }

      // 2x down: filter, then keep every other sample.
      for (int frame = 0; frame < 2 * frames; ++frame)
      {
        const double filtered = down1.Process(mBuffer2x[static_cast<std::size_t>(frame)]);

        if ((frame & 1) == 0)
          output[frame / 2] = filtered;
      }

      continue;
    }

    assert(4 * frames <= static_cast<int>(mBuffer4x.size()) &&
           "block larger than the prepared maxBlockSize");

    for (int frame = 0; frame < 2 * frames; ++frame)
    {
      mBuffer4x[static_cast<std::size_t>(2 * frame)] = up2.Process(2.0 * mBuffer2x[frame]);
      mBuffer4x[static_cast<std::size_t>(2 * frame + 1)] = up2.Process(0.0);
    }

    for (int frame = 0; frame < 4 * frames; ++frame)
    {
      const std::size_t index = static_cast<std::size_t>(frame);
      mBuffer4x[index] = Shape(mBuffer4x[index], mode);
    }

    // 2x down, twice: filter, then keep every other sample.
    for (int frame = 0; frame < 4 * frames; ++frame)
    {
      const double filtered = down2.Process(mBuffer4x[static_cast<std::size_t>(frame)]);

      if ((frame & 1) == 0)
        mBuffer2x[static_cast<std::size_t>(frame / 2)] = filtered;
    }

    for (int frame = 0; frame < 2 * frames; ++frame)
    {
      const double filtered = down1.Process(mBuffer2x[static_cast<std::size_t>(frame)]);

      if ((frame & 1) == 0)
        output[frame / 2] = filtered;
    }
  }
}
} // namespace galah
