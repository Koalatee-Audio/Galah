#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Graph.h"
#include "galah/Processor.h"

namespace galah
{
/** Highest port count a switch or router accepts. */
inline constexpr int kMaxSwitchPorts = 8;

/**
 * Audio switch: one input gated into N outputs. The stepped `select`
 * parameter (0 = A, 1 = B, ...) opens one output and silences the others;
 * `outputs` sets N and is read in Prepare(), so changing it rebuilds the
 * graph. The port layout (mono or stereo) is derived from the graph.
 *
 * A plain `switch` (`structural == false`) is a parameter switch: every output
 * stays connected and running, so tails survive and latency never changes.
 *
 * `switch_structural` (`structural == true`) additionally marks its unselected
 * outputs as structurally inactive: nodes reachable only from them compile to
 * silence, keeping their parameters in the namespace as inactive. Its `select`
 * parameter is `RequiresPrepare`, so changing it schedules a graph rebuild.
 *
 * Paired with a RouterProcessor on the same parameter the plain switch is a
 * bypass or A/B around a branch: the branch runs on one path and the other
 * path stays connected, and the graph's latency compensation keeps both aligned.
 */
class SwitchProcessor final : public Processor
{
public:
  /**
   * outputs is the port count, clamped to [2, kMaxSwitchPorts]. structural
   * selects the `switch_structural` behavior; initialSelect is the node's
   * select value at compile time (the live value is read from the store in
   * Process()).
   */
  explicit SwitchProcessor(int outputs = 2, bool structural = false, int initialSelect = 0,
                            ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override
  {
    return mStructural ? "switch_structural" : "switch";
  }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return mOutputs; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }
  std::string_view OutputPortName(int port) const override;

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  bool StructuralActiveOutputs(std::vector<bool>& activeOutputs) const override;

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  bool IsStructural() const { return mStructural; }

private:
  int SelectedIndex() const;

  int mOutputs = 2;
  bool mStructural = false;
  int mInitialSelect = 0;
  ChannelLayout mLayout = ChannelLayout::Mono;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Router: N inputs into one output, the counterpart of SwitchProcessor. The
 * stepped `select` parameter (0 = A, 1 = B, ...) chooses which input reaches
 * the output; `inputs` sets N and is read in Prepare(). The port layout (mono
 * or stereo) is derived from the graph.
 */
class RouterProcessor final : public Processor
{
public:
  /** inputs is the port count, clamped to [2, kMaxSwitchPorts]. */
  explicit RouterProcessor(int inputs = 2, ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "router"; }
  int NumInputPorts() const override { return mInputs; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }
  std::string_view InputPortName(int port) const override;

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  int mInputs = 2;
  ChannelLayout mLayout = ChannelLayout::Mono;
  const std::atomic<double>* mParameters = nullptr;
};

/** Port count a switch node configures through "outputs" (default 2), clamped
 *  to the supported range. */
int SwitchOutputsFromNode(const NodeDesc& node);

/** The node's initial select position, clamped to its output count. */
int SwitchSelectFromNode(const NodeDesc& node);

/** Port count a router node configures through "inputs" (default 2), clamped
 *  to the supported range. */
int RouterInputsFromNode(const NodeDesc& node);
} // namespace galah
