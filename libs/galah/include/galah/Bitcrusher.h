#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Bit-depth quantization and sample-rate reduction for lo-fi/glitch effects.
 *
 * `bits` sets the quantizer resolution (1..16, default 16) and `downsample`
 * holds each quantized sample for that many frames (1..64, default 1, where 1
 * is no hold). Each channel keeps its own hold state. Zero added latency and
 * zero allocation in Process().
 */
class BitcrusherProcessor final : public Processor
{
public:
  explicit BitcrusherProcessor(ChannelLayout layout = ChannelLayout::Mono) : mLayout(layout) {}

  std::string_view TypeId() const override { return "bitcrusher"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override { Reset(); }
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout = ChannelLayout::Mono;
  double mHeld[kMaxChannels] = {};
  int mHoldCounter[kMaxChannels] = {};
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
