#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Splits one stereo bus into two independent mono buses (L and R).
 *
 * Fixed ports: stereo input 0 -> mono outputs 0 (L) and 1 (R). Pair with
 * `stereo_merge` to process channels separately or to wire a ping-pong loop.
 */
class StereoSplitProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "stereo_split"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 2; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::string_view OutputPortName(int port) const override
  {
    return port == 0 ? std::string_view("L") : std::string_view("R");
  }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;
};

/**
 * Rebuilds one stereo bus from two independent mono buses (inputs 0 = L,
 * 1 = R).
 *
 * Fixed ports: mono inputs 0 (L) and 1 (R) -> stereo output 0. The inverse of
 * `stereo_split`.
 */
class StereoMergeProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "stereo_merge"; }
  int NumInputPorts() const override { return 2; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  std::string_view InputPortName(int port) const override
  {
    return port == 0 ? std::string_view("L") : std::string_view("R");
  }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;
};

/**
 * Places a mono signal in the stereo field.
 *
 * Fixed ports: mono input 0 -> stereo output 0. The `pan` parameter runs
 * -1 (hard left) .. +1 (hard right), default 0 (centre). It uses an
 * equal-power law: angle = (pan + 1) * pi / 4, left = cos(angle),
 * right = sin(angle). Centre is therefore 1/sqrt(2) (~-3 dB) on both sides
 * and the combined power stays constant across the sweep. The value is
 * smoothed over 10 ms so knob moves do not click.
 */
class PanProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "pan"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  double PanValue() const;

  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
