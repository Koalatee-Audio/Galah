#pragma once

#include <atomic>
#include <string>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Sums N inputs into one output, each scaled by its own gain parameter
 * ("gain0", "gain1", ... in port order). The port layout (mono or stereo) is
 * derived from the graph. The port count is fixed at construction; a registry
 * entry decides it.
 */
class MixerProcessor final : public Processor
{
public:
  explicit MixerProcessor(int inputs, ChannelLayout layout = ChannelLayout::Mono);

  /** "mixer" plus the configured input count, e.g. "mixer2". */
  std::string_view TypeId() const override { return mTypeId; }
  int NumInputPorts() const override { return mInputs; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  int mInputs = 1;
  ChannelLayout mLayout = ChannelLayout::Mono;
  std::string mTypeId;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Averages a stereo input into a mono output: the documented downmix policy
 * for connecting a stereo source to a mono consumer.
 */
class DownmixProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "downmix"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;
};

/**
 * Duplicates a mono input into both channels of a stereo output: the
 * complement of the averaging downmix.
 */
class UpmixProcessor final : public Processor
{
public:
  std::string_view TypeId() const override { return "upmix"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Stereo; }

  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;
};
} // namespace galah
