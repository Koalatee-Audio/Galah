#include "galah/SvfProcessor.h"

#include <cassert>
#include <limits>
#include <vector>

namespace galah
{
SvfProcessor::SvfProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> SvfProcessor::GetParameterDescs() const
{
  ParameterDesc mode;
  mode.id = "mode";
  mode.name = "Mode";
  mode.minValue = 0.0;
  mode.maxValue = static_cast<double>(Svf::Mode::AllPass);
  mode.defaultValue = static_cast<double>(Svf::Mode::LowPass);
  mode.flags = ParameterFlags::Stepped;
  mode.valueLabels = {"LP", "HP", "BP", "Notch", "Peak", "Bell", "LP Shelf", "HP Shelf",
                      "All-Pass"};
  mode.description =
    "Which filter shape is applied. All-Pass keeps the level flat and shifts phase: "
    "use it for phaser stages.";

  ParameterDesc frequency;
  frequency.id = "frequency";
  frequency.name = "Frequency";
  frequency.minValue = 0.0;
  frequency.maxValue = std::numeric_limits<double>::infinity();
  frequency.defaultValue = 1000.0;
  frequency.unit = "Hz";
  frequency.description = "Corner or center frequency of the filter.";

  ParameterDesc q;
  q.id = "q";
  q.name = "Q";
  q.minValue = 0.0;
  q.maxValue = std::numeric_limits<double>::infinity();
  q.defaultValue = 0.7071067811865476;
  q.description = "Resonance: higher values narrow the peak and ring longer.";

  ParameterDesc gain;
  gain.id = "gain";
  gain.name = "Gain";
  gain.minValue = -std::numeric_limits<double>::infinity();
  gain.maxValue = std::numeric_limits<double>::infinity();
  gain.defaultValue = 0.0;
  gain.unit = "dB";
  gain.description = "Boost or cut in dB for the peak and shelf modes; ignored by the others.";

  ParameterDesc modDepth;
  modDepth.id = "mod_depth";
  modDepth.name = "Mod Depth";
  modDepth.minValue = -8.0;
  modDepth.maxValue = 8.0;
  modDepth.defaultValue = 0.0;
  modDepth.unit = "oct";
  modDepth.description =
    "How far the Mod input moves the frequency, in octaves: frequency * 2^(mod * mod_depth). "
    "0 leaves the filter unmodulated.";

  return {mode, frequency, q, gain, modDepth};
}

void SvfProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "SvfProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;

  for (Svf& filter : mFilters)
    filter.Reset();
}

void SvfProcessor::Reset()
{
  for (Svf& filter : mFilters)
    filter.Reset();
}

void SvfProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "SvfProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "SvfProcessor needs its parameter values");

  const Svf::Mode mode =
    static_cast<Svf::Mode>(static_cast<int>(mParameters[0].load(std::memory_order_relaxed)));
  const double frequency = mParameters[1].load(std::memory_order_relaxed);
  const double q = mParameters[2].load(std::memory_order_relaxed);
  const double gain = mParameters[3].load(std::memory_order_relaxed);
  const double modDepth = mParameters[4].load(std::memory_order_relaxed);

  const int channels = ChannelCount(mLayout);
  const AudioBlock* modBlock = inputs[1];

  for (int channel = 0; channel < channels; ++channel)
  {
    Svf& filter = mFilters[channel];
    filter.SetMode(mode);
    filter.SetFreqCps(frequency);
    filter.SetQ(q);
    filter.SetGain(gain);
    filter.SetSampleRate(mSampleRate);

    const Sample* modulation = nullptr;

    if (modBlock != nullptr && modBlock->numChannels > 0)
    {
      const int modChannel = std::min(channel, modBlock->numChannels - 1);
      modulation = modBlock->Channel(modChannel);
    }

    if (modDepth == 0.0 || modulation == nullptr)
    {
      filter.ProcessBlock(inputs[0]->Channel(channel), outputs[0]->Channel(channel),
                           context.numFrames);
    }
    else
    {
      filter.ProcessBlockModulated(inputs[0]->Channel(channel), modulation, modDepth,
                                   outputs[0]->Channel(channel), context.numFrames);
    }
  }
}
} // namespace galah
