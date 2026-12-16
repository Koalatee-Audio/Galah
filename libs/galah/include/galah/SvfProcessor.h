#pragma once

#include <atomic>
#include <string_view>

#include "galah/Processor.h"
#include "galah/Svf.h"

namespace galah
{
/**
 * One state-variable filter stage as a graph node: mono in, mono out.
 *
 * Parameters (NodeDesc::parameters order): mode (Svf::Mode), frequency in Hz,
 * Q and gain in dB. The atomics are the interim parameter surface until the
 * graph-owned parameter store lands.
 */
class SvfProcessor final : public Processor
{
public:
  SvfProcessor() = default;
  explicit SvfProcessor(Svf::Mode mode, double freqHz = 1000.0,
                        double q = 0.7071067811865476, double gainDb = 0.0);

  std::string_view TypeId() const override { return "svf"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  void SetMode(Svf::Mode mode) { mMode.store(static_cast<int>(mode), std::memory_order_relaxed); }
  void SetFrequency(double hz) { mFrequency.store(hz, std::memory_order_relaxed); }
  void SetQ(double q) { mQ.store(q, std::memory_order_relaxed); }
  void SetGain(double gainDb) { mGain.store(gainDb, std::memory_order_relaxed); }

private:
  void ApplySettings();

  Svf mFilter;
  // No default: Prepare() takes it from the project's ProcessSetup.
  double mSampleRate = 0.0;
  std::atomic<int> mMode{static_cast<int>(Svf::Mode::LowPass)};
  std::atomic<double> mFrequency{1000.0};
  std::atomic<double> mQ{0.7071067811865476};
  std::atomic<double> mGain{0.0};
};
} // namespace galah
