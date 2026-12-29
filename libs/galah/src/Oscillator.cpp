#include "galah/Oscillator.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace galah
{
namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr double kSmoothingMs = 10.0;
constexpr double kMinFrequency = 0.01;
constexpr double kMaxFrequency = 20000.0;

double FiniteOr(double value, double fallback)
{
  return std::isfinite(value) ? value : fallback;
}

double ClampFrequency(double frequency, double sampleRate)
{
  const double nyquistLimit = std::max(kMinFrequency, sampleRate * 0.49);
  return std::clamp(frequency, kMinFrequency, std::min(kMaxFrequency, nyquistLimit));
}
} // namespace

std::vector<ParameterDesc> OscillatorProcessor::GetParameterDescs() const
{
  ParameterDesc waveform;
  waveform.id = "waveform";
  waveform.name = "Waveform";
  waveform.minValue = 0.0;
  waveform.maxValue = static_cast<double>(Waveform::Pulse);
  waveform.defaultValue = 0.0;
  waveform.flags = ParameterFlags::Stepped;
  waveform.valueLabels = {"Sine", "Triangle", "Saw", "Square", "Pulse"};
  waveform.description =
    "The oscillator shape. Pulse uses the Pulse Width control; Square is equivalent to a "
    "50% Pulse.";

  ParameterDesc frequency;
  frequency.id = "frequency";
  frequency.name = "Frequency";
  frequency.minValue = kMinFrequency;
  frequency.maxValue = kMaxFrequency;
  frequency.defaultValue = 440.0;
  frequency.unit = "Hz";
  frequency.description =
    "The pitch of the oscillator in cycles per second. Changed values glide over 10 ms to "
    "avoid clicks.";

  ParameterDesc pulseWidth;
  pulseWidth.id = "pulse_width";
  pulseWidth.name = "Pulse Width";
  pulseWidth.minValue = 0.0;
  pulseWidth.maxValue = 1.0;
  pulseWidth.defaultValue = 0.5;
  pulseWidth.unit = "%";
  pulseWidth.displayScale = 100.0;
  pulseWidth.description =
    "How much of each cycle the Pulse wave stays high. 0.5 is a square wave; values near 0 or "
    "1 get very thin. Ignored by the other shapes.";

  ParameterDesc modDepth;
  modDepth.id = "mod_depth";
  modDepth.name = "Mod Depth";
  modDepth.minValue = -8.0;
  modDepth.maxValue = 8.0;
  modDepth.defaultValue = 0.0;
  modDepth.unit = "oct";
  modDepth.description =
    "How far the Mod input shifts pitch, in octaves: frequency * 2^(mod * mod_depth). 0 "
    "ignores the Mod input.";

  return {waveform, frequency, pulseWidth, modDepth};
}

void OscillatorProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "OscillatorProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;

  const int ramp = std::max(1, static_cast<int>(kSmoothingMs * 0.001 * setup.sampleRate));
  mFrequencySmoother.Prepare(ramp);
  Reset();
}

void OscillatorProcessor::Reset()
{
  mPhase = 0.0;
  const double frequency = mParameters != nullptr
                             ? FiniteOr(mParameters[1].load(std::memory_order_relaxed), 440.0)
                             : 440.0;
  mFrequencySmoother.Reset(ClampFrequency(frequency, mSampleRate > 0.0 ? mSampleRate : 48000.0));
}

double OscillatorProcessor::WaveformValue(double phase, int waveform, double pulseWidth) const
{
  switch (static_cast<Waveform>(waveform))
  {
    case Waveform::Sine:
      return std::sin(2.0 * kPi * phase);
    case Waveform::Triangle:
      return 1.0 - 4.0 * std::abs(phase - 0.5);
    case Waveform::Saw:
      return 2.0 * phase - 1.0;
    case Waveform::Square:
      return phase < 0.5 ? 1.0 : -1.0;
    case Waveform::Pulse:
      return phase < pulseWidth ? 1.0 : -1.0;
  }

  return 0.0;
}

void OscillatorProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "OscillatorProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "OscillatorProcessor needs its parameter values");
  assert(outputs[0] != nullptr && "OscillatorProcessor needs its output block");

  const int waveform = std::clamp(
    static_cast<int>(std::lround(FiniteOr(mParameters[0].load(std::memory_order_relaxed), 0.0))),
    0, static_cast<int>(Waveform::Pulse));
  const double targetFrequency =
    ClampFrequency(FiniteOr(mParameters[1].load(std::memory_order_relaxed), 440.0), mSampleRate);
  const double pulseWidth =
    std::clamp(FiniteOr(mParameters[2].load(std::memory_order_relaxed), 0.5), 0.0, 1.0);
  const double modDepth =
    std::clamp(FiniteOr(mParameters[3].load(std::memory_order_relaxed), 0.0), -8.0, 8.0);

  mFrequencySmoother.SetTarget(targetFrequency);

  const AudioBlock* modBlock = inputs[0];
  Sample* output = outputs[0]->Channel(0);

  for (int frame = 0; frame < context.numFrames; ++frame)
  {
    const double baseFrequency = mFrequencySmoother.Next();
    double frequency = baseFrequency;

    if (modDepth != 0.0 && modBlock != nullptr && modBlock->numChannels > 0)
    {
      const double mod = FiniteOr(modBlock->Channel(0)[frame], 0.0);
      const double exponent = std::clamp(mod * modDepth, -30.0, 30.0);
      frequency = ClampFrequency(baseFrequency * std::exp2(exponent), mSampleRate);
    }

    output[frame] = static_cast<Sample>(WaveformValue(mPhase, waveform, pulseWidth));
    mPhase += frequency / mSampleRate;

    if (mPhase >= 1.0)
      mPhase -= std::floor(mPhase);
  }
}
} // namespace galah
