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
 * Adds a DC offset to the signal; the port layout (mono or stereo) is derived
 * from the graph.
 *
 * A plain addition with no clamping; pair it with a DcBlockerProcessor after a
 * nonlinearity to remove the DC it creates. The value is smoothed so moving
 * the control does not click.
 */
class BiasProcessor final : public Processor
{
public:
  explicit BiasProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "bias"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout = ChannelLayout::Mono;
  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
