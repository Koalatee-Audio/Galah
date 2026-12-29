#pragma once

#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"
#include "galah/Svf.h"

namespace galah
{
/**
 * One state-variable filter stage as a graph node; the port layout (mono or
 * stereo) is derived from the graph, and each channel keeps its own filter
 * state. Input port 0 is the audio to filter; optional input port 1 is a
 * sample-rate modulation signal (`Mod`, silence when unconnected) that shifts
 * the frequency by frequency * 2^(mod * mod_depth).
 *
 * Parameters (NodeDesc::parameters order): mode (Svf::Mode), frequency in Hz,
 * Q, gain in dB and mod depth in octaves. The graph owns the values; Process
 * reads them once per block.
 */
class SvfProcessor final : public Processor
{
public:
  explicit SvfProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "svf"; }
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
  ChannelLayout mLayout = ChannelLayout::Mono;
  Svf mFilters[kMaxChannels];
  const std::atomic<double>* mParameters = nullptr;
  // No default: Prepare() takes it from the project's ProcessSetup.
  double mSampleRate = 0.0;
};
} // namespace galah
