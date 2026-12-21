#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * One-pole DC blocker as a graph node: mono in, mono out.
 *
 * A high-pass at the `frequency` corner (default 10 Hz) that removes the DC
 * offset a bias or an asymmetric nonlinearity leaves behind while barely
 * touching the audio band.
 */
class DcBlockerProcessor final : public Processor
{
public:
  DcBlockerProcessor() = default;

  std::string_view TypeId() const override { return "dc_block"; }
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
  // No default: Prepare() takes it from the project's ProcessSetup.
  double mSampleRate = 0.0;
  double mPreviousInput = 0.0;
  double mPreviousOutput = 0.0;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
