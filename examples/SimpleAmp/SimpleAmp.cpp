#include "SimpleAmp.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/GainProcessor.h"
#include "galah/ProcessorRegistry.h"
#include "galahnam/NamProcessors.h"

namespace
{
constexpr int kMaxBlockSize = 1024;

std::string ResourcePath(const char* name)
{
#ifdef __EMSCRIPTEN__
  // Web builds read from the Emscripten virtual filesystem; the wasm target
  // preloads the data files at its root.
  return std::string("/") + name;
#else
  WDL_String directory;
  iplug::BundleResourcePath(directory);
  std::string path = directory.Get();

  if (!path.empty())
    path += "/";

  return path + name;
#endif
}

int FindParameter(const galah::RuntimeGraph& graph, const std::string& path)
{
  const std::vector<galah::ParameterInfo>& parameters = graph.GetParameters();

  for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
  {
    if (parameters[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

/**
 * Assembles input -> NAM model -> IR -> gain -> output. The model and IR are
 * loaded by the factories; a load failure leaves the node empty (silence) and
 * is reported in status.
 */
std::unique_ptr<galah::RuntimeGraph> BuildGraph(const std::string& modelPath,
                                               const std::string& irPath, double sampleRate,
                                               int maxBlockSize, int& gainParameter,
                                               std::string& status)
{
  const auto errors = std::make_shared<std::vector<std::string>>();

  galah::ProcessorRegistry registry;
  registry.Register("nam_model", [modelPath, errors](const galah::NodeDesc&) {
    auto processor = std::make_unique<galah::NamModelProcessor>();
    std::string error;

    if (!processor->LoadModel(modelPath, error))
      errors->push_back("model: " + error);

    return processor;
  });
  registry.Register("ir", [irPath, errors](const galah::NodeDesc&) {
    auto processor = std::make_unique<galah::IrProcessor>();
    std::string error;

    if (!processor->LoadIR(irPath, error))
      errors->push_back("IR: " + error);

    return processor;
  });
  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::GainProcessor>(galah::ChannelLayout::Mono); });

  galah::GraphDesc desc;
  desc.nodes = {{.typeId = "nam_model"}, {.typeId = "ir"}, {.typeId = "gain"}};
  desc.wires = {{0, 0, 1, 0}, {1, 0, 2, 0}};
  desc.inputs = {{0, 0}};
  desc.outputs = {{2, 0}};

  galah::CompileResult compiled = galah::Compile(desc, registry);

  for (const std::string& error : *errors)
    status += (status.empty() ? "" : ", ") + error;

  if (!compiled.graph)
  {
    if (status.empty())
      status = "graph did not compile";

    return nullptr;
  }

  compiled.graph->Prepare({sampleRate, maxBlockSize});
  gainParameter = FindParameter(*compiled.graph, "n2/gain");
  return std::move(compiled.graph);
}
} // namespace

SimpleAmp::SimpleAmp(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  GetParam(kOutputGain)->InitDouble("Output", 0.0, -60.0, 12.0, 0.1, "dB");

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };

  mLayoutFunc = [&](IGraphics* pGraphics)
  {
    pGraphics->AttachCornerResizer(EUIResizerMode::Scale, false);
    pGraphics->AttachPanelBackground(COLOR_GRAY);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    const IRECT bounds = pGraphics->GetBounds().GetPadded(-10.0f);
    pGraphics->AttachControl(
      new ITextControl(bounds.GetFromTop(40.0f), "Galah Simple Amp", IText(24)));
    pGraphics->AttachControl(new IVKnobControl(bounds.GetCentredInside(110.0f), kOutputGain));
  };
#endif
}

#if IPLUG_DSP
void SimpleAmp::OnReset()
{
  std::string status;

  mGraph = BuildGraph(ResourcePath("wavenet.nam"), ResourcePath("cab.wav"), GetSampleRate(),
                      kMaxBlockSize, mGainParameter, status);

  if (!status.empty())
    DBGMSG("%s\n", status.c_str());

  SetLatency(mGraph ? mGraph->LatencySamples() : 0);
  ApplyGain();
}
#endif

void SimpleAmp::OnParamChange(int paramIdx)
{
  if (paramIdx == kOutputGain)
    ApplyGain();
}

void SimpleAmp::ApplyGain()
{
  const double gain = std::pow(10.0, GetParam(kOutputGain)->Value() / 20.0);

  if (mGraph && mGainParameter >= 0)
    mGraph->SetParameter(mGainParameter, gain);
}

#if IPLUG_DSP
void SimpleAmp::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int numOut = NOutChansConnected();
  const bool hasInput = NInChansConnected() > 0;

  if (mInputScratch.size() < static_cast<std::size_t>(kMaxBlockSize))
  {
    mInputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    mOutputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
  }

  // A guitar amp has a mono input: the first input channel drives every
  // output channel (the graph itself is mono until stereo IR paths land).
  int offset = 0;

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockSize);

    for (int frame = 0; frame < chunk; ++frame)
      mInputScratch[static_cast<std::size_t>(frame)] =
        hasInput ? static_cast<double>(inputs[0][offset + frame]) : 0.0;

    if (mGraph != nullptr)
    {
      double* inputChannels[1] = {mInputScratch.data()};
      double* outputChannels[1] = {mOutputScratch.data()};
      galah::AudioBlock inputBlock{inputChannels, 1, chunk};
      galah::AudioBlock outputBlock{outputChannels, 1, chunk};
      galah::AudioBlock* inputBlocks[1] = {&inputBlock};
      galah::AudioBlock* outputBlocks[1] = {&outputBlock};
      mGraph->Process(galah::ProcessContext{chunk}, inputBlocks, outputBlocks);
    }
    else
    {
      std::copy(mInputScratch.begin(), mInputScratch.begin() + chunk, mOutputScratch.begin());
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
        outputs[channel][offset + frame] = static_cast<sample>(mOutputScratch[static_cast<std::size_t>(frame)]);
    }

    offset += chunk;
  }
}
#endif
