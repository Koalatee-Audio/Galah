#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Adds a DC offset to the signal: mono in, mono out.
 *
 * A plain addition with no clamping; pair it with a DcBlockerProcessor after a
 * nonlinearity to remove the DC it creates. The value is smoothed so moving
 * the control does not click.
 */
class BiasProcessor final : public Processor
{
public:
  BiasProcessor() = default;

  std::string_view TypeId() const override { return "bias"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
