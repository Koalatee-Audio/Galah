#include "LabRegistry.h"

#include <memory>
#include <string>

#include "galah/Bias.h"
#include "galah/DcBlocker.h"
#include "galah/Delay.h"
#include "galah/Echo.h"
#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/SvfProcessor.h"
#include "galah/Switch.h"
#include "galah/Waveshaper.h"
#include "galahnam/NamProcessors.h"

namespace galah::lab
{
ProcessorRegistry MakeLabRegistry()
{
  ProcessorRegistry registry;

  registry.Register("gain", [](const NodeDesc&)
                    { return std::make_unique<LinearGainProcessor>(ChannelLayout::Mono); });
  registry.Register("gain_db", [](const NodeDesc&)
                    { return std::make_unique<DecibelGainProcessor>(ChannelLayout::Mono); });
  registry.Register("svf", [](const NodeDesc&) { return std::make_unique<SvfProcessor>(); });
  registry.Register("waveshaper", [](const NodeDesc&)
                    { return std::make_unique<WaveshaperProcessor>(); });
  registry.Register("bias", [](const NodeDesc&) { return std::make_unique<BiasProcessor>(); });
  registry.Register("dc_block", [](const NodeDesc&)
                    { return std::make_unique<DcBlockerProcessor>(); });
  registry.Register("delay", [](const NodeDesc&)
                    { return std::make_unique<SampleDelayProcessor>(192000); });
  registry.Register("delay_ms", [](const NodeDesc&)
                    { return std::make_unique<MillisecondDelayProcessor>(4000); });
  registry.Register("echo", [](const NodeDesc&) { return std::make_unique<EchoProcessor>(1000); });
  registry.Register("mixer2", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(2); });
  registry.Register("mixer4", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(4); });
  registry.Register("downmix", [](const NodeDesc&) { return std::make_unique<DownmixProcessor>(); });
  registry.Register("upmix", [](const NodeDesc&) { return std::make_unique<UpmixProcessor>(); });
  registry.Register("switch", [](const NodeDesc& node)
                    { return std::make_unique<SwitchProcessor>(SwitchOutputsFromNode(node)); });
  registry.Register("router", [](const NodeDesc& node)
                    { return std::make_unique<RouterProcessor>(RouterInputsFromNode(node)); });

  // File-backed nodes load from their opaque state. A failed load leaves the
  // node silent; the canvas shows the file name so a typo is visible.
  registry.Register("nam_model", [](const NodeDesc& node)
  {
    auto processor = std::make_unique<NamModelProcessor>();
    const auto it = node.state.find("model");

    if (it != node.state.end())
    {
      std::string error;
      processor->LoadModel(it->second, error);
    }

    return processor;
  });

  registry.Register("ir", [](const NodeDesc& node)
  {
    auto processor = std::make_unique<IrProcessor>();
    const auto it = node.state.find("ir");

    if (it != node.state.end())
    {
      std::string error;
      processor->LoadIR(it->second, error);
    }

    return processor;
  });

  return registry;
}

const std::vector<galah::iplug::NodeTypeSource>& LabTypes()
{
  static const std::vector<galah::iplug::NodeTypeSource> types = {
    {"gain", "", "", "Utility", "linear gain (%)"},
    {"gain_db", "", "", "Utility", "gain in dB"},
    {"delay", "", "", "Utility", "sample delay; alignment latency"},
    {"delay_ms", "", "", "Utility", "delay in ms at the project rate"},
    {"echo", "", "", "Utility", "short echo; crossfades time changes"},
    {"bias", "", "", "Utility", "DC offset before a nonlinearity"},
    {"dc_block", "", "", "Utility", "one-pole DC blocker"},
    {"svf", "", "", "Filters", "one filter stage; mode as data"},
    {"waveshaper", "", "", "Distortion", "nonlinear curve; oversampled"},
    {"mixer2", "", "", "Routing", "sums 2 inputs with gains"},
    {"mixer4", "", "", "Routing", "sums 4 inputs with gains"},
    {"downmix", "", "", "Routing", "stereo to mono (average)"},
    {"upmix", "", "", "Routing", "mono to stereo (duplicate)"},
    {"switch", "", "", "Routing", "gates input into one of N outputs"},
    {"router", "", "", "Routing", "picks one of N inputs"},
    {"nam_model", "model", "nam", "Models", "neural amp model"},
    {"ir", "ir", "wav", "Models", "cab impulse response"},
  };

  return types;
}
} // namespace galah::lab
