#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "galah/Bias.h"
#include "galah/Channels.h"
#include "galah/DcBlocker.h"
#include "galah/Delay.h"
#include "galah/Echo.h"
#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"
#include "galah/SvfProcessor.h"
#include "galah/Switch.h"
#include "galah/Waveshaper.h"
#include "test_harness.h"

namespace
{
using Processors = std::function<std::unique_ptr<galah::Processor>(galah::ChannelLayout)>;

void FillStore(const galah::Processor& processor, const std::vector<double>& values,
                galah::ParameterStore& store)
{
  const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
  store.Resize(static_cast<int>(descs.size()));

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
  {
    const double value = index < static_cast<int>(values.size())
                             ? values[static_cast<std::size_t>(index)]
                             : descs[static_cast<std::size_t>(index)].defaultValue;
    store.Set(index, value);
  }
}

std::vector<double> RunMono(const Processors& make, const std::vector<double>& params,
                              const std::vector<double>& input)
{
  std::unique_ptr<galah::Processor> processor = make(galah::ChannelLayout::Mono);
  galah::ParameterStore store;
  FillStore(*processor, params, store);
  processor->SetParameterValues(store.Data(0));
  processor->Prepare({48000.0, static_cast<int>(input.size())});

  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);
  double* inChannels[1] = {in.data()};
  double* outChannels[1] = {out.data()};
  galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(input.size())};
  // Extra input ports (such as a modulation input) are left unconnected.
  std::vector<galah::AudioBlock*> inPointers(
    static_cast<std::size_t>(std::max(processor->NumInputPorts(), 1)), nullptr);
  inPointers[0] = &inBlock;
  std::vector<galah::AudioBlock*> outPointers(
    static_cast<std::size_t>(std::max(processor->NumOutputPorts(), 1)), nullptr);
  outPointers[0] = &outBlock;
  processor->Process(galah::ProcessContext{static_cast<int>(input.size())}, inPointers.data(),
                      outPointers.data());
  return out;
}

struct StereoResult
{
  std::vector<double> left;
  std::vector<double> right;
};

StereoResult RunStereo(const Processors& make, const std::vector<double>& params,
                         const std::vector<double>& leftIn, const std::vector<double>& rightIn)
{
  std::unique_ptr<galah::Processor> processor = make(galah::ChannelLayout::Stereo);
  galah::ParameterStore store;
  FillStore(*processor, params, store);
  processor->SetParameterValues(store.Data(0));
  const int frames = static_cast<int>(leftIn.size());
  processor->Prepare({48000.0, frames});

  std::vector<double> left = leftIn;
  std::vector<double> right = rightIn;
  StereoResult result{std::vector<double>(left.size(), 0.0),
                       std::vector<double>(right.size(), 0.0)};
  double* inChannels[2] = {left.data(), right.data()};
  double* outChannels[2] = {result.left.data(), result.right.data()};
  galah::AudioBlock inBlock{inChannels, 2, frames};
  galah::AudioBlock outBlock{outChannels, 2, frames};
  // Extra input ports (such as a modulation input) are left unconnected.
  std::vector<galah::AudioBlock*> inPointers(
    static_cast<std::size_t>(std::max(processor->NumInputPorts(), 1)), nullptr);
  inPointers[0] = &inBlock;
  std::vector<galah::AudioBlock*> outPointers(
    static_cast<std::size_t>(std::max(processor->NumOutputPorts(), 1)), nullptr);
  outPointers[0] = &outBlock;
  processor->Process(galah::ProcessContext{frames}, inPointers.data(), outPointers.data());
  return result;
}

void CheckMatchesMono(const Processors& make, const std::vector<double>& params,
                        const std::vector<double>& left, const std::vector<double>& right)
{
  const std::vector<double> monoLeft = RunMono(make, params, left);
  const std::vector<double> monoRight = RunMono(make, params, right);
  const StereoResult stereo = RunStereo(make, params, left, right);

  for (std::size_t index = 0; index < left.size(); ++index)
  {
    CHECK_NEAR(stereo.left[index], monoLeft[index], 1e-12);
    CHECK_NEAR(stereo.right[index], monoRight[index], 1e-12);
  }
}

std::vector<double> Signal(int frames, double seed)
{
  std::vector<double> values(static_cast<std::size_t>(frames));

  for (int frame = 0; frame < frames; ++frame)
    values[static_cast<std::size_t>(frame)] =
      seed * std::sin(0.13 * frame + seed) + 0.2 * std::cos(0.037 * frame);

  return values;
}

} // namespace

void RunStereoChecks()
{
  const std::vector<double> left = Signal(128, 1.0);
  const std::vector<double> right = Signal(128, -0.7);

  // Directly constructed stereo processors keep independent per-channel state:
  // stereo output matches two mono instances bit for bit.
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::LinearGainProcessor>(layout); },
    {0.5}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::DecibelGainProcessor>(layout); },
    {3.0}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::SvfProcessor>(layout); },
    {0.0, 1000.0, 1.2, 2.0}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::WaveshaperProcessor>(layout); },
    {1.0, 2.0}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::BiasProcessor>(layout); },
    {0.1}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::DcBlockerProcessor>(layout); },
    {10.0}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::SampleDelayProcessor>(16, layout); },
    {4.0}, left, right);
  CheckMatchesMono(
    [](galah::ChannelLayout layout)
    { return std::make_unique<galah::EchoProcessor>(1000, layout); },
    {10.0, 0.4, 0.5}, left, right);

  // The mixer keeps the layout across every input and its output.
  {
    std::unique_ptr<galah::Processor> mixer =
      std::make_unique<galah::MixerProcessor>(2, galah::ChannelLayout::Stereo);
    galah::ParameterStore store;
    FillStore(*mixer, {0.5, 2.0}, store);
    mixer->SetParameterValues(store.Data(0));
    mixer->Prepare({48000.0, 4});

    std::vector<double> in0L = {1.0, 2.0};
    std::vector<double> in0R = {-1.0, 3.0};
    std::vector<double> in1L = {4.0, 6.0};
    std::vector<double> in1R = {8.0, -2.0};
    std::vector<double> outL(2, 0.0);
    std::vector<double> outR(2, 0.0);
    double* in0Channels[2] = {in0L.data(), in0R.data()};
    double* in1Channels[2] = {in1L.data(), in1R.data()};
    double* outChannels[2] = {outL.data(), outR.data()};
    galah::AudioBlock in0Block{in0Channels, 2, 2};
    galah::AudioBlock in1Block{in1Channels, 2, 2};
    galah::AudioBlock outBlock{outChannels, 2, 2};
    galah::AudioBlock* inPointers[2] = {&in0Block, &in1Block};
    galah::AudioBlock* outPointers[1] = {&outBlock};
    mixer->Process(galah::ProcessContext{2}, inPointers, outPointers);
    CHECK_NEAR(outL[0], 0.5 * 1.0 + 2.0 * 4.0, 1e-12);
    CHECK_NEAR(outL[1], 0.5 * 2.0 + 2.0 * 6.0, 1e-12);
    CHECK_NEAR(outR[0], 0.5 * -1.0 + 2.0 * 8.0, 1e-12);
    CHECK_NEAR(outR[1], 0.5 * 3.0 + 2.0 * -2.0, 1e-12);
  }

  // A stereo switch passes both channels to the selected output and silences
  // the other; the stereo router picks the selected input.
  {
    std::unique_ptr<galah::Processor> sw =
      std::make_unique<galah::SwitchProcessor>(2, false, 1, galah::ChannelLayout::Stereo);
    galah::ParameterStore store;
    FillStore(*sw, {1.0, 2.0}, store);
    sw->SetParameterValues(store.Data(0));
    sw->Prepare({48000.0, 2});

    std::vector<double> inL = {1.0, 2.0};
    std::vector<double> inR = {3.0, 4.0};
    std::vector<double> aL(2, 9.0), aR(2, 9.0), bL(2, 0.0), bR(2, 0.0);
    double* inChannels[2] = {inL.data(), inR.data()};
    double* aChannels[2] = {aL.data(), aR.data()};
    double* bChannels[2] = {bL.data(), bR.data()};
    galah::AudioBlock inBlock{inChannels, 2, 2};
    galah::AudioBlock aBlock{aChannels, 2, 2};
    galah::AudioBlock bBlock{bChannels, 2, 2};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[2] = {&aBlock, &bBlock};
    sw->Process(galah::ProcessContext{2}, inputs, outputs);
    CHECK_NEAR(aL[0], 0.0, 1e-12);
    CHECK_NEAR(aR[0], 0.0, 1e-12);
    CHECK_NEAR(bL[0], 1.0, 1e-12);
    CHECK_NEAR(bR[0], 3.0, 1e-12);
    CHECK_NEAR(bL[1], 2.0, 1e-12);
    CHECK_NEAR(bR[1], 4.0, 1e-12);

    std::unique_ptr<galah::Processor> router =
      std::make_unique<galah::RouterProcessor>(2, galah::ChannelLayout::Stereo);
    galah::ParameterStore routerStore;
    FillStore(*router, {1.0}, routerStore);
    router->SetParameterValues(routerStore.Data(0));
    router->Prepare({48000.0, 2});

    std::vector<double> rOutL(2, 0.0), rOutR(2, 0.0);
    double* rIn0Channels[2] = {inL.data(), inR.data()};
    double* rIn1Channels[2] = {inL.data(), inR.data()};
    double* rOutChannels[2] = {rOutL.data(), rOutR.data()};
    galah::AudioBlock rIn0{rIn0Channels, 2, 2};
    galah::AudioBlock rIn1{rIn1Channels, 2, 2};
    galah::AudioBlock rOut{rOutChannels, 2, 2};
    galah::AudioBlock* rInputs[2] = {&rIn0, &rIn1};
    galah::AudioBlock* rOutputs[1] = {&rOut};
    router->Process(galah::ProcessContext{2}, rInputs, rOutputs);
    CHECK_NEAR(rOutL[0], 1.0, 1e-12);
    CHECK_NEAR(rOutR[0], 3.0, 1e-12);
  }

  // Compile derives a flexible node's layout from the external input layout.
  {
    galah::ProcessorRegistry registry;
    registry.Register("gain", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::LinearGainProcessor>(
                          galah::ChannelLayout::Mono); });

    galah::GraphDesc desc;
    desc.nodes = {{.typeId = "gain"}};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{0, 0}};

    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({48000.0, 4});
      CHECK(compiled.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
      CHECK(compiled.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

      galah::RuntimeGraph& graph = *compiled.graph;
      graph.SetParameter(0, 0.25);
      graph.Prepare({48000.0, 4});

      std::vector<double> inL = {1.0, 2.0};
      std::vector<double> inR = {3.0, 4.0};
      std::vector<double> outL(2, 0.0);
      std::vector<double> outR(2, 0.0);
      double* inChannels[2] = {inL.data(), inR.data()};
      double* outChannels[2] = {outL.data(), outR.data()};
      galah::AudioBlock inBlock{inChannels, 2, 2};
      galah::AudioBlock outBlock{outChannels, 2, 2};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      graph.Process(galah::ProcessContext{2}, inputs, outputs);
      CHECK_NEAR(outL[0], 0.25, 1e-12);
      CHECK_NEAR(outR[0], 0.75, 1e-12);
    }
  }

  // A mono wire into a stereo flexible node is duplicated (auto-upmix), while
  // a fixed-layout node rejects a mismatched layout.
  {
    galah::ProcessorRegistry registry;
    registry.Register("upmix", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::UpmixProcessor>(); });
    registry.Register("gain", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::LinearGainProcessor>(
                          galah::ChannelLayout::Mono); });
    registry.Register("mixer2", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::MixerProcessor>(2); });

    // stereo input -> upmix? upmix is fixed mono in, so a stereo source is
    // a layout error.
    galah::GraphDesc mismatch;
    mismatch.nodes = {{.typeId = "upmix"}};
    mismatch.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    mismatch.outputs = {{0, 0}};
    galah::CompileResult bad = galah::Compile(mismatch, registry);
    CHECK(!bad.Succeeded());
    bool layoutError = false;

    for (const galah::GraphError& error : bad.errors)
    {
      if (error.code == galah::GraphErrorCode::LayoutMismatch)
        layoutError = true;
    }

    CHECK(layoutError);

    // A stereo flexible mixer with one stereo and one mono wire stays stereo
    // and duplicates the mono input onto both channels.
    galah::GraphDesc mixed;
    mixed.nodes = {{.typeId = "gain"}, {.typeId = "gain"}, {.typeId = "mixer2"}};
    mixed.inputs = {{0, 0, galah::ChannelLayout::Stereo},
                     {1, 0, galah::ChannelLayout::Mono}};
    mixed.wires = {{0, 0, 2, 0}, {1, 0, 2, 1}};
    mixed.outputs = {{2, 0}};
    galah::CompileResult ok = galah::Compile(mixed, registry);
    CHECK(ok.Succeeded());

    if (ok.graph)
    {
      CHECK(ok.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
      CHECK(ok.graph->InputLayout(1) == galah::ChannelLayout::Mono);
      CHECK(ok.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);
      ok.graph->Prepare({48000.0, 1});

      double stereoData[2] = {1.0, 2.0};
      double monoData = 10.0;
      double *stereoChannels[2] = {&stereoData[0], &stereoData[1]};
      double *monoChannels[1] = {&monoData};
      galah::AudioBlock stereoBlock{stereoChannels, 2, 1};
      galah::AudioBlock monoBlock{monoChannels, 1, 1};
      galah::AudioBlock* inputs[2] = {&stereoBlock, &monoBlock};
      double outData[2] = {0.0, 0.0};
      double *outChannels[2] = {&outData[0], &outData[1]};
      galah::AudioBlock outBlock{outChannels, 2, 1};
      galah::AudioBlock* outputs[1] = {&outBlock};
      ok.graph->Process(galah::ProcessContext{1}, inputs, outputs);
      CHECK_NEAR(outData[0], 11.0, 1e-12);
      CHECK_NEAR(outData[1], 12.0, 1e-12);
    }
  }
}
