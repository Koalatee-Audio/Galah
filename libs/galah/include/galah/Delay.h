#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Integer signal delay: one mono input, one mono output, delayed by the
 * "delay" parameter. The maximum delay is fixed at construction so Prepare()
 * can allocate the ring.
 *
 * The delay is a latency - it is read in Prepare() and reported through
 * LatencySamples(), so changing it requires a new Prepare(). A musical echo
 * (feedback, wet/dry) is a different processor built on top of this one.
 */
class DelayProcessor final : public Processor
{
public:
  explicit DelayProcessor(int maxDelaySamples);

  std::string_view TypeId() const override { return "delay"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  int LatencySamples() const override { return mDelay; }
  int FeedbackBreakSamples() const override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  int mMaxDelay = 0;
  int mDelay = 0;
  int mCapacity = 0;
  int mWrite = 0;
  std::vector<Sample> mRing;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
