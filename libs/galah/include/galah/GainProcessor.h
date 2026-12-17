#pragma once

#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Scales a mono signal. A gain of 1 is a copy, -1 is a polarity inversion and
 * 0 is silence, which makes it the graph's basic utility node. The gain is a
 * graph-owned parameter.
 */
class GainProcessor final : public Processor
{
public:
  GainProcessor() = default;

  std::string_view TypeId() const override { return "gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;

  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
