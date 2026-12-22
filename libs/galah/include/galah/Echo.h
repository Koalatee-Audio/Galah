#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Short echo as a graph node: mono in, mono out.
 *
 * A musical effect delay, not an alignment latency: it reports zero latency,
 * reads its time every block (so a tempo-synced calculation can write it), and
 * crossfades the read position when the time changes - a knob move or a BPM
 * jump neither clicks nor shifts pitch. Feedback and dry/wet mix are its own
 * parameters.
 */
class EchoProcessor final : public Processor
{
public:
  /** maxDelayMs bounds the time parameter and the ring allocation. */
  explicit EchoProcessor(int maxDelayMs);

  std::string_view TypeId() const override { return "echo"; }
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
  /** Fractional read, in samples behind the write position. */
  double Read(double delaySamples) const;
  /** Current time parameter in samples, clamped to the ring. */
  double TargetDelay() const;

  int mMaxDelayMs = 0;
  int mCapacity = 0;
  int mWrite = 0;
  std::vector<Sample> mRing;
  // No default: Prepare() takes it from the project's ProcessSetup.
  double mSampleRate = 0.0;
  double mCurrentDelay = 0.0;
  double mPreviousDelay = 0.0;
  int mFadeLength = 0;
  int mFadeRemaining = 0;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
