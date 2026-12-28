#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Graph.h"
#include "galah/Processor.h"

namespace galah
{
/** Highest channel count a meter node measures. */
inline constexpr int kMaxMeterChannels = 2;

/**
 * Level meter tap: passes audio through unchanged and publishes the block's
 * peak level per channel into its output parameters (ParameterFlags::Output),
 * which the UI reads from the parameter store. It is a display node - it never
 * alters the signal, and its parameters are never host automation inputs.
 *
 * The port layout follows the graph's derived layout (mono or stereo). Mono
 * nodes publish the same peak on both level parameters so a stereo meter
 * display uses its whole width.
 */
class MeterProcessor final : public Processor
{
public:
  /** channels is clamped to [1, kMaxMeterChannels]; Compile overrides it with
   *  the resolved graph layout. */
  explicit MeterProcessor(int channels = 1);

  std::string_view TypeId() const override { return "meter"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }
  void SetOutputParameterValues(std::atomic<double>* values) override { mOutputs = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout = ChannelLayout::Mono;
  const std::atomic<double>* mParameters = nullptr;
  // Parameter store range: levelL, levelR.
  std::atomic<double>* mOutputs = nullptr;
  double mSampleRate = 0.0;
  // Held peak per channel, released between blocks.
  double mLevel[kMaxMeterChannels] = {0.0, 0.0};
};
} // namespace galah
