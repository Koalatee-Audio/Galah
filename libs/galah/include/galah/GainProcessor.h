#pragma once

#include <atomic>
#include <string_view>

#include "galah/Processor.h"

namespace galah
{
/**
 * Scales a mono signal. A gain of 1 is a copy, -1 is a polarity inversion and
 * 0 is silence, which makes it the graph's basic utility node.
 */
class GainProcessor final : public Processor
{
public:
  GainProcessor() = default;
  explicit GainProcessor(double gain) : mGain(gain) {}

  std::string_view TypeId() const override { return "gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  void SetGain(double gain) { mGain.store(gain, std::memory_order_relaxed); }

private:
  std::atomic<double> mGain{1.0};
};
} // namespace galah
