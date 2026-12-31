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
 * Level calibration probe marker: a zero-latency, bit-identical mono/stereo
 * passthrough with no parameters. A `level_normalize` node references its
 * stable node id to mark where the offline calibration probe is injected.
 */
class LevelProbeProcessor final : public Processor
{
public:
  explicit LevelProbeProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "level_probe"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout = ChannelLayout::Mono;
};

/**
 * Level calibration gain node: a zero-latency mono/stereo passthrough that
 * applies its `gain_db` parameter with the same 10 ms linear smoothing as
 * `gain_db`. The calibration service computes `gain_db`; the other parameters
 * hold the probe reference, target levels, limits and metric, and the Output
 * parameters report the last calibration result for meters and UI readouts.
 */
class LevelNormalizeProcessor final : public Processor
{
public:
  explicit LevelNormalizeProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "level_normalize"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }
  /** Exposes the "calibrate" action slot used by exposed_action wires. */
  bool HasActionSlot(std::string_view slot) const override { return slot == "calibrate"; }

  /** Compile-time check that `probe` names a level_probe node in the graph. */
  void ValidateNodeReferences(const GraphDesc& graph, NodeId nodeId,
                              std::vector<GraphError>& errors) const override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  ChannelLayout mLayout = ChannelLayout::Mono;
  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
