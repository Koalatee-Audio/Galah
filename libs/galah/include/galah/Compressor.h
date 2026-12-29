#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Feed-forward compressor as a graph node: mono or stereo in/out (`channels`,
 * each channel has its own detector).
 *
 * A short RMS detector feeds a dB-domain envelope follower with separate
 * attack and release, and a soft-knee static curve applies gain reduction as
 * a wet/dry mix. The `amount` control lowers the threshold and raises makeup
 * together, so the level at the reference stays roughly constant while louder
 * material is turned down. Opto/FET-style variants are this same node at
 * different parameter values (plus a gain node in front for input drive).
 *
 * Parameters: amount (%), attack (ms), release (ms), ratio, mix (%), channels.
 */
class CompressorProcessor final : public Processor
{
public:
  explicit CompressorProcessor(ChannelLayout layout = ChannelLayout::Mono);
  ~CompressorProcessor() override;

  std::string_view TypeId() const override { return "compressor"; }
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
  struct ChannelState;
  ChannelLayout mLayout = ChannelLayout::Mono;
  std::vector<ChannelState> mChannels;
  double mSampleRate = 0.0;
  const std::atomic<double>* mParameters = nullptr;
  std::atomic<double>* mOutputs = nullptr;
};
} // namespace galah
