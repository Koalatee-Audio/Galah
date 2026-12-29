#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Mono audio-rate oscillator: Sine, Triangle, Saw, Square or Pulse.
 *
 * The optional `Mod` input shifts pitch in octaves:
 * frequency * 2^(mod * mod_depth). The base frequency is smoothed over 10 ms
 * so control-wire steps do not click; modulation is applied per sample.
 * Phase runs continuously and resets to zero on Prepare/Reset. Zero allocation
 * in Process().
 */
class OscillatorProcessor final : public Processor
{
public:
  enum class Waveform : int
  {
    Sine = 0,
    Triangle = 1,
    Saw = 2,
    Square = 3,
    Pulse = 4
  };

  std::string_view TypeId() const override { return "oscillator"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::string_view InputPortName(int port) const override
  {
    return port == 0 ? std::string_view("Mod") : std::string_view();
  }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  double WaveformValue(double phase, int waveform, double pulseWidth) const;

  const std::atomic<double>* mParameters = nullptr;
  double mSampleRate = 0.0;
  double mPhase = 0.0;
  LinearSmoother mFrequencySmoother;
};
} // namespace galah
