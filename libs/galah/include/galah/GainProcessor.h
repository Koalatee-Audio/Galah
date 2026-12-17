#pragma once

#include <string_view>
#include <vector>

#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Scales a signal of the given layout. A gain of 1 is a copy, -1 is a polarity
 * inversion and 0 is silence, which makes it the graph's basic utility node.
 * The gain is a graph-owned parameter, smoothed over 10 ms to avoid clicks.
 */
class GainProcessor final : public Processor
{
public:
  explicit GainProcessor(ChannelLayout layout);

  std::string_view TypeId() const override { return "gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout;
  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
