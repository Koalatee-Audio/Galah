#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Noise gate as a graph node: mono or stereo in/out (`channels`).
 *
 * A downward expander: a peak follower opens the gate quickly and a short RMS
 * follower decides when it is safe to close, with hysteresis, hold and a finite
 * close fade so the configured release is the real time to silence. In stereo
 * the detector is linked (the louder channel feeds both), so one side's noise
 * cannot hold the other side's gate open while the stereo image stays stable.
 *
 * Parameters: enabled (0/1), threshold (dB), attack (ms), close_fade (ms),
 * detect_smooth (ms), hold (ms), hysteresis (dB), channels.
 */
class NoiseGateProcessor final : public Processor
{
public:
  explicit NoiseGateProcessor(ChannelLayout layout = ChannelLayout::Mono);
  ~NoiseGateProcessor() override;

  std::string_view TypeId() const override { return "noise_gate"; }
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
  std::vector<Sample> mSidechain;
  double mSampleRate = 0.0;
  const std::atomic<double>* mParameters = nullptr;
  std::atomic<double>* mOutputs = nullptr;
};
} // namespace galah
