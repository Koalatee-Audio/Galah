#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Shared ring-buffer delay: one mono input, one mono output. Subclasses own
 * the parameter unit and convert it to samples for the current sample rate.
 *
 * The delay is a latency - it is read in Prepare() and reported through
 * LatencySamples(), so changing it requires a new Prepare(). A musical echo
 * (feedback, wet/dry) is a different processor built on top of this one.
 */
class DelayProcessorBase : public Processor
{
public:
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  int LatencySamples() const override { return mDelay; }
  int FeedbackBreakSamples() const override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

protected:
  /** Largest delay in samples at this sample rate. */
  virtual int MaxDelaySamples(double sampleRate) const = 0;
  /** Parameter value to delay in samples at this sample rate. */
  virtual int DelaySamples(double value, double sampleRate) const = 0;

private:
  int mMaxDelay = 0;
  int mDelay = 0;
  int mCapacity = 0;
  int mWrite = 0;
  double mSampleRate = 0.0;
  std::vector<Sample> mRing;
  const std::atomic<double>* mParameters = nullptr;
};

/** Integer signal delay in samples, for exact digital alignment. */
class SampleDelayProcessor final : public DelayProcessorBase
{
public:
  explicit SampleDelayProcessor(int maxDelaySamples);

  std::string_view TypeId() const override { return "delay"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  int MaxDelaySamples(double /*sampleRate*/) const override { return mMaxDelaySamples; }
  int DelaySamples(double value, double /*sampleRate*/) const override
  {
    return static_cast<int>(value);
  }

private:
  int mMaxDelaySamples;
};

/** Delay in milliseconds, converted to samples at the project sample rate. */
class MillisecondDelayProcessor final : public DelayProcessorBase
{
public:
  explicit MillisecondDelayProcessor(int maxDelayMs);

  std::string_view TypeId() const override { return "delay_ms"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  int MaxDelaySamples(double sampleRate) const override;
  int DelaySamples(double value, double sampleRate) const override;

private:
  int mMaxDelayMs;
};
} // namespace galah
