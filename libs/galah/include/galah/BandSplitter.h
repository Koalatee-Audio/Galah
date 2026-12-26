#pragma once

#include <atomic>
#include <memory>
#include <string_view>
#include <vector>

#include "galah/Graph.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

namespace galah
{
/** Crossover settings shared by the band composites. No defaults: the caller
 *  supplies the product's own policy. */
struct BandSplitterSettings
{
  /** 0 = no split, 1 = low/mid, 2 = low/mid/high. */
  int splitMode;
  /** 0 = BW2, 1 = LR2, 2 = LR4. */
  int alignment;
  double lowHz;
  double highHz;
  /** Port layout: 1 = mono, 2 = stereo. */
  int channels = 1;
};

/** Registry with the processors the band composites are assembled from. */
ProcessorRegistry MakeBandSplitterRegistry();

/**
 * Band-split composite: one input and one output per band, assembled from
 * SvfProcessor and LinearGainProcessor nodes.
 *
 * BW2/LR2 invert the high-pass side so the bands sum flat; LR4 cascades two
 * filter stages per edge instead. Unused bands output silence.
 */
GraphDesc MakeBandSplitterGraph(const BandSplitterSettings& settings);

/**
 * One band's post filter, re-applying its split response after a model:
 * one input, one output. Includes the crossover compensation bells.
 */
GraphDesc MakeBandPostFilterGraph(int band, const BandSplitterSettings& settings);

/** Settings read from a node's parameters (split_mode, alignment, low_hz,
 *  high_hz, channels), with honest fallbacks when a key is missing. */
BandSplitterSettings BandSplitterSettingsFromNode(const NodeDesc& node);

/**
 * The `band_splitter` composite node: one input, three outputs (Low, Mid,
 * High), internally a compiled RuntimeGraph built by MakeBandSplitterGraph().
 *
 * Its own parameters (all RequiresPrepare) shape the inner graph: split_mode
 * (0..2), alignment (0..2), low_hz, high_hz and channels. A change is a graph
 * rebuild, like every other structural parameter.
 */
class BandSplitterProcessor final : public Processor
{
public:
  explicit BandSplitterProcessor(const BandSplitterSettings& settings);

  std::string_view TypeId() const override { return "band_splitter"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 3; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }
  std::string_view OutputPortName(int port) const override;

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  /** The compiled inner graph, for editors that want to inspect it. */
  const RuntimeGraph* InnerGraph() const { return mGraph.get(); }

private:
  BandSplitterSettings mSettings;
  ChannelLayout mLayout = ChannelLayout::Mono;
  std::unique_ptr<RuntimeGraph> mGraph;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
