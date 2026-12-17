#pragma once

#include <string_view>
#include <vector>

#include "galah/Processor.h"
#include "galah/Svf.h"

namespace galah
{
/**
 * One state-variable filter stage as a graph node: mono in, mono out.
 *
 * Parameters (NodeDesc::parameters order): mode (Svf::Mode), frequency in Hz,
 * Q and gain in dB. The graph owns the values; Process reads them once per
 * block through ProcessContext.
 */
class SvfProcessor final : public Processor
{
public:
  SvfProcessor() = default;

  std::string_view TypeId() const override { return "svf"; }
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
  Svf mFilter;
  const std::atomic<double>* mParameters = nullptr;
  // No default: Prepare() takes it from the project's ProcessSetup.
  double mSampleRate = 0.0;
};
} // namespace galah
