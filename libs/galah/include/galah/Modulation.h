#pragma once

#include <atomic>
#include <cstdint>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Sample-rate modulation source: one mono audio output in -1..1.
 *
 * Fixed ports: no audio inputs, one mono output. The waveform, rate (finite
 * positive Hz) and phase offset (degrees) are read at the start of each block
 * and the phase advances per sample without allocation. `Sample & Hold` uses a
 * deterministic internal generator so a render is reproducible.
 */
class LfoProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "lfo"; }
  int NumInputPorts() const override { return 0; }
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
  double NextRandom();
  double WaveformValue(double phase, int waveform) const;

  const std::atomic<double>* mParameters = nullptr;
  double mSampleRate = 0.0;
  double mPhase = 0.0;
  double mHeld = 0.0;
  std::uint32_t mRandomState = 0;
};

/**
 * Smooths an input signal into a positive modulation envelope.
 *
 * Flexible layout: one audio input and one output with the same layout; each
 * channel has independent detector state. `mode` selects Peak (|x|) or RMS
 * (square-rooted power), `attack` and `release` set the one-pole smoothing
 * times, and `gain` scales the resulting envelope. Zero added latency.
 */
class EnvelopeFollowerProcessor final : public Processor
{
public:
  explicit EnvelopeFollowerProcessor(ChannelLayout layout = ChannelLayout::Mono)
  : mLayout(layout)
  {
  }

  std::string_view TypeId() const override { return "envelope_follower"; }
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
  std::atomic<double>* mOutputs = nullptr;
  double mSampleRate = 0.0;
  double mEnvelope[kMaxChannels] = {};
};

/**
 * Voltage-controlled amplifier: multiplies the signal by a sample-rate
 * modulation signal.
 *
 * Flexible layout: input port 0 is the signal, input port 1 is `Mod`
 * (silence when unconnected), output port 0 matches the layout. `out = in *
 * (bias + depth * mod)` per sample; negative depth or bias allows inversion
 * and phase-opposite stereo modulation. Depth and bias are smoothed over
 * 10 ms. An unconnected Mod reads 0, so with the default bias 0 the output is
 * silent; set `bias` to 1 for a pass-through with modulation on top.
 */
class VcaProcessor final : public Processor
{
public:
  explicit VcaProcessor(ChannelLayout layout = ChannelLayout::Mono) : mLayout(layout) {}

  std::string_view TypeId() const override { return "vca"; }
  int NumInputPorts() const override { return 2; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }
  std::string_view InputPortName(int port) const override
  {
    return port == 1 ? std::string_view("Mod") : std::string_view();
  }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  double Depth() const;
  double Bias() const;

  ChannelLayout mLayout = ChannelLayout::Mono;
  LinearSmoother mDepthSmoother;
  LinearSmoother mBiasSmoother;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Fractional, smoothly modulated delay with feedback and dry/wet mix.
 *
 * Flexible layout: input port 0 is the signal, input port 1 is `Mod`
 * (silence when unconnected), output port 0 matches the layout. The read time
 * in samples is `time + depth * mod` (base and depth are read once per block
 * and smoothed per sample; modulation is added per sample), clamped to at
 * least 1 sample and at most the prepared ring capacity minus two. Reads use
 * linear interpolation. Each channel has its own ring and write position.
 *
 * `feedback` feeds the delayed signal back into the ring (up to 0.95) and
 * `mix` blends dry and wet (0 = dry, 1 = wet). For a feedback cycle use
 * `mix = 1` (no immediate dry path); `FeedbackBreakSamples()` reports 0 when
 * the dry path is present and otherwise the shortest guaranteed delay: the
 * floor of `time - depth` in samples, at least 1; before `Prepare()` (sample
 * rate unknown, as in Compile's cycle check) it reports 1 when `mix = 1`.
 */
class ModDelayProcessor final : public Processor
{
public:
  explicit ModDelayProcessor(int maxDelayMs = 2000, double maxDepthMs = 200.0,
                             ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "mod_delay"; }
  int NumInputPorts() const override { return 2; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }
  std::string_view InputPortName(int port) const override
  {
    return port == 1 ? std::string_view("Mod") : std::string_view();
  }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;
  int FeedbackBreakSamples() const override;

private:
  double TimeMs() const;
  double DepthMs() const;
  double Feedback() const;
  double Mix() const;

  int mMaxDelayMs;
  double mMaxDepthMs;
  ChannelLayout mLayout = ChannelLayout::Mono;
  int mCapacity = 0;
  int mWrite[kMaxChannels] = {};
  std::vector<Sample> mRings[kMaxChannels];
  double mSampleRate = 0.0;
  LinearSmoother mDelaySmoother;
  LinearSmoother mDepthSmoother;
  LinearSmoother mFeedbackSmoother;
  LinearSmoother mMixSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
