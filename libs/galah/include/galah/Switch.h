#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Boolean audio switch: one mono input gated into two mono outputs. The
 * stepped `select` parameter (0 = A, 1 = B) opens one output and silences the
 * other.
 *
 * Paired with a RouterProcessor on the same parameter it is a bypass or A/B
 * around a branch: the branch runs on one path and the other path stays
 * connected, and the graph's latency compensation keeps both aligned. It is a
 * parameter switch, so the topology never changes.
 */
class SwitchProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "switch"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 2; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Router: two mono inputs into one mono output, the counterpart of
 * SwitchProcessor. The stepped `select` parameter (0 = A, 1 = B) chooses which
 * input reaches the output.
 */
class RouterProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "router"; }
  int NumInputPorts() const override { return 2; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
