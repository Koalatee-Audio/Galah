#include "galah/SvfProcessor.h"

#include <cassert>
#include <limits>
#include <vector>

namespace galah
{
std::vector<ParameterDesc> SvfProcessor::GetParameterDescs() const
{
  ParameterDesc mode;
  mode.id = "mode";
  mode.name = "Mode";
  mode.minValue = 0.0;
  mode.maxValue = static_cast<double>(Svf::Mode::HighPassShelf);
  mode.defaultValue = static_cast<double>(Svf::Mode::LowPass);
  mode.flags = ParameterFlags::Stepped;
  mode.valueLabels = {"LP", "HP", "BP", "Notch", "Peak", "Bell", "LP Shelf", "HP Shelf"};

  return {
    mode,
    {"frequency", "Frequency", 0.0, std::numeric_limits<double>::infinity(), 1000.0, "Hz"},
    {"q", "Q", 0.0, std::numeric_limits<double>::infinity(), 0.7071067811865476, ""},
    {"gain", "Gain", -std::numeric_limits<double>::infinity(),
     std::numeric_limits<double>::infinity(), 0.0, "dB"},
  };
}

void SvfProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "SvfProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mFilter.Reset();
}

void SvfProcessor::Reset()
{
  mFilter.Reset();
}

void SvfProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  assert(mSampleRate > 0.0 && "SvfProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "SvfProcessor needs its parameter values");

  mFilter.SetMode(
    static_cast<Svf::Mode>(static_cast<int>(mParameters[0].load(std::memory_order_relaxed))));
  mFilter.SetFreqCps(mParameters[1].load(std::memory_order_relaxed));
  mFilter.SetQ(mParameters[2].load(std::memory_order_relaxed));
  mFilter.SetGain(mParameters[3].load(std::memory_order_relaxed));
  mFilter.SetSampleRate(mSampleRate);

  mFilter.ProcessBlock(inputs[0]->Channel(0), outputs[0]->Channel(0), context.numFrames);
}
} // namespace galah
