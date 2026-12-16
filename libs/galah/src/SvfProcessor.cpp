#include "galah/SvfProcessor.h"

#include <cassert>

namespace galah
{
SvfProcessor::SvfProcessor(Svf::Mode mode, double freqHz, double q, double gainDb)
{
  SetMode(mode);
  SetFrequency(freqHz);
  SetQ(q);
  SetGain(gainDb);
}

void SvfProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "SvfProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  ApplySettings();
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
  ApplySettings();
  mFilter.ProcessBlock(inputs[0]->Channel(0), outputs[0]->Channel(0), context.numFrames);
}

void SvfProcessor::ApplySettings()
{
  mFilter.SetMode(static_cast<Svf::Mode>(mMode.load(std::memory_order_relaxed)));
  mFilter.SetFreqCps(mFrequency.load(std::memory_order_relaxed));
  mFilter.SetQ(mQ.load(std::memory_order_relaxed));
  mFilter.SetGain(mGain.load(std::memory_order_relaxed));
  mFilter.SetSampleRate(mSampleRate);
}
} // namespace galah
