#include "galah/BandSplitter.h"

#include <algorithm>
#include <cassert>
#include <memory>
#include <utility>
#include <vector>

#include "galah/GainProcessor.h"
#include "galah/Svf.h"
#include "galah/SvfProcessor.h"

namespace galah
{
namespace
{
constexpr double kButterworthQ = 0.7071067811865476;
constexpr double kLr2Q = 0.5;
constexpr double kPostBellQ = 2.0;
constexpr double kLrPostBellGainDb = 6.2;
constexpr double kBw2PostBellGainDb = 3.0;

/** The split settings resolved for one graph. */
struct SplitConfig
{
  int mode = 2;
  bool twoStages = true;
  bool invertHighPass = false;
  double q = kButterworthQ;
  double lowHz = 0.0;
  double highHz = 0.0;
  double bellGainDb = kLrPostBellGainDb;
};

SplitConfig MakeConfig(const BandSplitterSettings& settings)
{
  SplitConfig config;
  config.mode = std::clamp(settings.splitMode, 0, 2);
  const int alignment = std::clamp(settings.alignment, 0, 2);
  config.twoStages = alignment == 2;
  config.invertHighPass = alignment != 2;
  config.q = alignment == 1 ? kLr2Q : kButterworthQ;

  // No product-derived clamping: the caller owns its range policy. Only reject
  // values a filter cannot use (the SVF guards Nyquist per stage).
  assert(settings.lowHz > 0.0 && settings.highHz > settings.lowHz &&
         "crossovers must be positive and ordered");
  config.lowHz = settings.lowHz;
  config.highHz = settings.highHz;
  config.bellGainDb = alignment == 0 ? kBw2PostBellGainDb : kLrPostBellGainDb;
  return config;
}

/** Appends nodes and wires to a GraphDesc while a composite is built. */
class GraphBuilder
{
public:
  int AddSvf(Svf::Mode mode, double freqHz, double q, double gainDb = 0.0)
  {
    return AddNode("svf", {static_cast<double>(mode), freqHz, q, gainDb});
  }

  int AddGain(double gain) { return AddNode("gain", {gain}); }

  void Connect(int fromNode, int fromPort, int toNode, int toPort)
  {
    mDesc.wires.push_back(Wire{fromNode, fromPort, toNode, toPort});
  }

  void AddInput(int node, int port) { mDesc.inputs.push_back(GraphEndpoint{node, port}); }
  void AddOutput(int node, int port) { mDesc.outputs.push_back(GraphEndpoint{node, port}); }

  /**
   * Adds a filter stage fed by source and returns its last node. LR4 cascades
   * two stages of the same filter.
   */
  int AddFilterStage(int source, Svf::Mode mode, double freqHz, double q, bool twoStages,
                     double gainDb = 0.0)
  {
    int stage = AddSvf(mode, freqHz, q, gainDb);
    Connect(source, 0, stage, 0);

    if (twoStages)
    {
      const int second = AddSvf(mode, freqHz, q, gainDb);
      Connect(stage, 0, second, 0);
      stage = second;
    }

    return stage;
  }

  int AddInvert(int source)
  {
    const int gain = AddGain(-1.0);
    Connect(source, 0, gain, 0);
    return gain;
  }

  GraphDesc Take() { return std::move(mDesc); }

private:
  int AddNode(const char* typeId, std::vector<double> parameters)
  {
    NodeDesc node;
    node.typeId = typeId;
    node.parameters = std::move(parameters);
    mDesc.nodes.push_back(std::move(node));
    return static_cast<int>(mDesc.nodes.size()) - 1;
  }

  GraphDesc mDesc;
};
} // namespace

ProcessorRegistry MakeBandSplitterRegistry()
{
  ProcessorRegistry registry;

  registry.Register("svf", [](const NodeDesc& node) {
    auto processor = std::make_unique<SvfProcessor>();
    processor->SetMode(static_cast<Svf::Mode>(static_cast<int>(node.parameters.at(0))));
    processor->SetFrequency(node.parameters.at(1));
    processor->SetQ(node.parameters.at(2));
    processor->SetGain(node.parameters.at(3));
    return processor;
  });

  registry.Register("gain", [](const NodeDesc& node) {
    return std::make_unique<GainProcessor>(node.parameters.at(0));
  });

  return registry;
}

GraphDesc MakeBandSplitterGraph(const BandSplitterSettings& settings)
{
  const SplitConfig config = MakeConfig(settings);
  GraphBuilder builder;

  // The graph input feeds one port; this hub fans it out to every branch.
  const int input = builder.AddGain(1.0);
  builder.AddInput(input, 0);

  int low = input;
  int mid = -1;
  int high = -1;

  if (config.mode == 0)
  {
    // No split: the whole signal is the low band, the others are silent.
    mid = builder.AddGain(0.0);
    builder.Connect(input, 0, mid, 0);
    high = builder.AddGain(0.0);
    builder.Connect(input, 0, high, 0);
  }
  else
  {
    low = builder.AddFilterStage(input, Svf::Mode::LowPass, config.lowHz, config.q, config.twoStages);

    int highPass =
      builder.AddFilterStage(input, Svf::Mode::HighPass, config.lowHz, config.q, config.twoStages);

    if (config.invertHighPass)
      highPass = builder.AddInvert(highPass);

    if (config.mode == 1)
    {
      // Two-way: mid is everything above the low crossover, high is silent.
      mid = highPass;
      high = builder.AddGain(0.0);
      builder.Connect(input, 0, high, 0);
    }
    else
    {
      mid = builder.AddFilterStage(highPass, Svf::Mode::LowPass, config.highHz, config.q,
                                   config.twoStages);

      high = builder.AddFilterStage(highPass, Svf::Mode::HighPass, config.highHz, config.q,
                                    config.twoStages);

      if (config.invertHighPass)
        high = builder.AddInvert(high);
    }
  }

  builder.AddOutput(low, 0);
  builder.AddOutput(mid, 0);
  builder.AddOutput(high, 0);
  return builder.Take();
}

GraphDesc MakeBandPostFilterGraph(int band, const BandSplitterSettings& settings)
{
  const SplitConfig config = MakeConfig(settings);
  band = std::clamp(band, 0, 2);
  GraphBuilder builder;

  const int input = builder.AddGain(1.0);
  builder.AddInput(input, 0);

  int stage = input;

  if (config.mode == 0)
  {
    // No split: copy through.
  }
  else if (config.mode == 1)
  {
    if (band == 0)
    {
      stage = builder.AddFilterStage(input, Svf::Mode::LowPass, config.lowHz, config.q,
                                     config.twoStages);
    }
    else
    {
      stage = builder.AddFilterStage(input, Svf::Mode::HighPass, config.lowHz, config.q,
                                     config.twoStages);

      if (config.invertHighPass)
        stage = builder.AddInvert(stage);
    }

    // Only the low crossover exists in two-way mode.
    stage = builder.AddFilterStage(stage, Svf::Mode::Bell, config.lowHz, kPostBellQ, false,
                                   config.bellGainDb);
  }
  else
  {
    if (band == 0)
    {
      stage = builder.AddFilterStage(input, Svf::Mode::LowPass, config.lowHz, config.q,
                                     config.twoStages);
    }
    else if (band == 1)
    {
      stage = builder.AddFilterStage(input, Svf::Mode::HighPass, config.lowHz, config.q,
                                     config.twoStages);

      if (config.invertHighPass)
        stage = builder.AddInvert(stage);

      stage = builder.AddFilterStage(stage, Svf::Mode::LowPass, config.highHz, config.q,
                                     config.twoStages);
    }
    else
    {
      // The high band only re-applies its own HP(f2); its split polarity already
      // includes the shared HP(f1) inversion.
      stage = builder.AddFilterStage(input, Svf::Mode::HighPass, config.highHz, config.q,
                                     config.twoStages);
    }

    stage = builder.AddFilterStage(stage, Svf::Mode::Bell, config.lowHz, kPostBellQ, false,
                                   config.bellGainDb);
    stage = builder.AddFilterStage(stage, Svf::Mode::Bell, config.highHz, kPostBellQ, false,
                                   config.bellGainDb);
  }

  builder.AddOutput(stage, 0);
  return builder.Take();
}
} // namespace galah
