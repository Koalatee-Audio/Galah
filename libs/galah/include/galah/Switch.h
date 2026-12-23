#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Graph.h"
#include "galah/Processor.h"

namespace galah
{
/** Highest port count a switch or router accepts. */
inline constexpr int kMaxSwitchPorts = 8;

/**
 * Boolean audio switch: one mono input gated into N mono outputs. The stepped
 * `select` parameter (0 = A, 1 = B, ...) opens one output and silences the
 * others; `outputs` sets N and is read in Prepare(), so changing it rebuilds
 * the graph.
 *
 * Paired with a RouterProcessor on the same parameter it is a bypass or A/B
 * around a branch: the branch runs on one path and the other path stays
 * connected, and the graph's latency compensation keeps both aligned. It is a
 * parameter switch, so the topology never changes.
 */
class SwitchProcessor final : public Processor
{
public:
  /** outputs is the port count, clamped to [2, kMaxSwitchPorts]. */
  explicit SwitchProcessor(int outputs = 2);

  std::string_view TypeId() const override { return "switch"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return mOutputs; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::string_view OutputPortName(int port) const override;

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  int mOutputs = 2;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Router: N mono inputs into one mono output, the counterpart of
 * SwitchProcessor. The stepped `select` parameter (0 = A, 1 = B, ...) chooses
 * which input reaches the output; `inputs` sets N and is read in Prepare().
 */
class RouterProcessor final : public Processor
{
public:
  /** inputs is the port count, clamped to [2, kMaxSwitchPorts]. */
  explicit RouterProcessor(int inputs = 2);

  std::string_view TypeId() const override { return "router"; }
  int NumInputPorts() const override { return mInputs; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  std::string_view InputPortName(int port) const override;

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  int mInputs = 2;
  const std::atomic<double>* mParameters = nullptr;
};

/** Port count a switch node configures through "outputs" (default 2), clamped
 *  to the supported range. */
int SwitchOutputsFromNode(const NodeDesc& node);

/** Port count a router node configures through "inputs" (default 2), clamped
 *  to the supported range. */
int RouterInputsFromNode(const NodeDesc& node);
} // namespace galah
