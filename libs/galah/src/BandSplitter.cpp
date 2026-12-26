#include "galah/BandSplitter.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

#include "galah/Channels.h"
#include "galah/Gain.h"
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
  int channels = 1;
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
  config.channels = std::clamp(settings.channels, 1, kMaxChannels);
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
  explicit GraphBuilder(int channels = 1)
  : mChannels(static_cast<ChannelLayout>(std::clamp(channels, 1, kMaxChannels)))
  {
  }

  int AddSvf(Svf::Mode mode, double freqHz, double q, double gainDb = 0.0)
  {
    return AddNode("svf", {{"mode", static_cast<double>(mode)},
                           {"frequency", freqHz},
                           {"q", q},
                           {"gain", gainDb}});
  }

  int AddGain(double gain) { return AddNode("gain", {{"gain", gain}}); }

  void Connect(int fromNode, int fromPort, int toNode, int toPort)
  {
    mDesc.wires.push_back(Wire{fromNode, fromPort, toNode, toPort});
  }

  void AddInput(int node, int port)
  {
    mDesc.inputs.push_back(GraphEndpoint{node, port, mChannels});
  }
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
  int AddNode(const char* typeId, std::vector<ParameterValue> parameters)
  {
    NodeDesc node;
    node.id = static_cast<std::uint64_t>(mDesc.nodes.size()) + 1;
    node.typeId = typeId;
    node.parameters = std::move(parameters);
    mDesc.nodes.push_back(std::move(node));
    return static_cast<int>(mDesc.nodes.size()) - 1;
  }

  ChannelLayout mChannels = ChannelLayout::Mono;
  GraphDesc mDesc;
};
} // namespace

ProcessorRegistry MakeBandSplitterRegistry()
{
  ProcessorRegistry registry;

  registry.Register("svf", [](const NodeDesc&)
                    { return std::make_unique<SvfProcessor>(); });

  registry.Register("gain", [](const NodeDesc&)
                    { return std::make_unique<LinearGainProcessor>(galah::ChannelLayout::Mono); });

  return registry;
}

GraphDesc MakeBandSplitterGraph(const BandSplitterSettings& settings)
{
  const SplitConfig config = MakeConfig(settings);
  GraphBuilder builder(config.channels);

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
  GraphBuilder builder(config.channels);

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

namespace
{
double NumberFromNode(const NodeDesc& node, const char* id, double fallback)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == id)
      return value.value;
  }

  return fallback;
}
} // namespace

BandSplitterSettings BandSplitterSettingsFromNode(const NodeDesc& node)
{
  BandSplitterSettings settings;
  settings.splitMode = std::clamp(
    static_cast<int>(std::lround(NumberFromNode(node, "split_mode", 2.0))), 0, 2);
  settings.alignment = std::clamp(
    static_cast<int>(std::lround(NumberFromNode(node, "alignment", 2.0))), 0, 2);
  settings.lowHz = NumberFromNode(node, "low_hz", 250.0);
  settings.highHz = NumberFromNode(node, "high_hz", 2500.0);
  settings.channels = 1;
  return settings;
}

BandSplitterProcessor::BandSplitterProcessor(const BandSplitterSettings& settings)
: mSettings(settings)
, mLayout(static_cast<ChannelLayout>(std::clamp(settings.channels, 1, kMaxChannels)))
{
}

std::string_view BandSplitterProcessor::OutputPortName(int port) const
{
  switch (port)
  {
    case 0: return "Low";
    case 1: return "Mid";
    case 2: return "High";
    default: return {};
  }
}

std::vector<ParameterDesc> BandSplitterProcessor::GetParameterDescs() const
{
  ParameterDesc splitMode;
  splitMode.id = "split_mode";
  splitMode.name = "Split Mode";
  splitMode.description = "How many bands the splitter produces: one, two or three.";
  splitMode.minValue = 0.0;
  splitMode.maxValue = 2.0;
  splitMode.defaultValue = static_cast<double>(std::clamp(mSettings.splitMode, 0, 2));
  splitMode.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  splitMode.valueLabels = {"1 Band", "2 Bands", "3 Bands"};

  ParameterDesc alignment;
  alignment.id = "alignment";
  alignment.name = "Alignment";
  alignment.description =
    "The crossover filter shape: BW2 (12 dB/oct with a lift), LR2 (12 dB/oct flat), or LR4 "
    "(24 dB/oct flat).";
  alignment.minValue = 0.0;
  alignment.maxValue = 2.0;
  alignment.defaultValue = static_cast<double>(std::clamp(mSettings.alignment, 0, 2));
  alignment.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  alignment.valueLabels = {"BW2", "LR2", "LR4"};

  ParameterDesc low;
  low.id = "low_hz";
  low.name = "Low Split";
  low.description = "Crossover between the low band and everything above it.";
  low.minValue = 20.0;
  low.maxValue = 20000.0;
  low.defaultValue = mSettings.lowHz;
  low.unit = "Hz";
  low.flags = ParameterFlags::RequiresPrepare;

  ParameterDesc high;
  high.id = "high_hz";
  high.name = "High Split";
  high.description = "Crossover between the mid and high bands.";
  high.minValue = 20.0;
  high.maxValue = 20000.0;
  high.defaultValue = mSettings.highHz;
  high.unit = "Hz";
  high.flags = ParameterFlags::RequiresPrepare;

  return {splitMode, alignment, low, high};
}

void BandSplitterProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "BandSplitterProcessor needs a sample rate from the project");

  BandSplitterSettings settings = mSettings;

  if (mParameters != nullptr)
  {
    settings.splitMode = std::clamp(
      static_cast<int>(std::lround(mParameters[0].load(std::memory_order_relaxed))), 0, 2);
    settings.alignment = std::clamp(
      static_cast<int>(std::lround(mParameters[1].load(std::memory_order_relaxed))), 0, 2);
    settings.lowHz = mParameters[2].load(std::memory_order_relaxed);
    settings.highHz = mParameters[3].load(std::memory_order_relaxed);
  }

  settings.channels = ChannelCount(mLayout);
  mSettings = settings;

  // Keep the crossovers usable even if a hand-edited document put them out of
  // order or past Nyquist.
  const double maxHz = std::max(20.0, std::min(20000.0, setup.sampleRate * 0.45));
  double low = std::clamp(settings.lowHz, 20.0, maxHz);
  double high = std::clamp(settings.highHz, 20.0, maxHz);

  if (high <= low)
    high = std::min(maxHz, low * 1.25);

  if (high <= low)
    low = std::max(20.0, high / 1.25);

  mSettings.lowHz = low;
  mSettings.highHz = high;

  mGraph.reset();
  CompileResult compiled = Compile(MakeBandSplitterGraph(mSettings), MakeBandSplitterRegistry());

  if (compiled.graph)
  {
    compiled.graph->Prepare(setup);
    compiled.graph->Reset();
    mGraph = std::move(compiled.graph);
  }
}

void BandSplitterProcessor::Reset()
{
  if (mGraph)
    mGraph->Reset();
}

int BandSplitterProcessor::LatencySamples() const
{
  return mGraph ? mGraph->LatencySamples() : 0;
}

void BandSplitterProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                    AudioBlock* const* outputs)
{
  if (mGraph)
  {
    mGraph->Process(context, inputs, outputs);
    return;
  }

  const int channels = ChannelCount(mLayout);

  for (int port = 0; port < NumOutputPorts(); ++port)
    for (int channel = 0; channel < channels; ++channel)
      std::fill(outputs[port]->Channel(channel),
                outputs[port]->Channel(channel) + context.numFrames, 0.0);
}
} // namespace galah
