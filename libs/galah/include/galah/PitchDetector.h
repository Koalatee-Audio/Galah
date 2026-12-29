#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Monophonic YIN pitch detector with transparent audio passthrough.
 *
 * Flexible mono/stereo in/out with identical layout. Channel 0 (left) drives
 * an analysis window of about 40 ms allocated in Prepare(); the audio passes
 * through unchanged with zero added latency. Once per block the detector
 * publishes block-rate `Output` parameters: `frequency` (Hz, 0 when no stable
 * pitch is found), `level` (linear RMS) and `confidence` (0..1).
 *
 * `min_hz`/`max_hz` bound the YIN lag search. Because the analysis window is
 * fixed, very low `min_hz` values are limited to the longest lag that fits in
 * the window.
 */
class PitchDetectorProcessor final : public Processor
{
public:
  explicit PitchDetectorProcessor(ChannelLayout layout = ChannelLayout::Mono) : mLayout(layout) {}

  std::string_view TypeId() const override { return "pitch_detector"; }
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
  void Analyze();

  ChannelLayout mLayout = ChannelLayout::Mono;
  const std::atomic<double>* mParameters = nullptr;
  std::atomic<double>* mOutputs = nullptr;
  double mSampleRate = 0.0;
  int mWindowSize = 0;
  int mIntegrationSize = 0;
  int mMaxLag = 0;
  std::vector<Sample> mWindow;
  std::vector<double> mDifference;
  std::vector<double> mCumulative;
};
} // namespace galah
