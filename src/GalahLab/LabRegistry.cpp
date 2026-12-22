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
  registry.Register("switch", [](const NodeDesc&) { return std::make_unique<SwitchProcessor>(); });
  registry.Register("router", [](const NodeDesc&) { return std::make_unique<RouterProcessor>(); });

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
    {"gain", "", "", "Utility"},     {"gain_db", "", "", "Utility"},
    {"delay", "", "", "Utility"},    {"delay_ms", "", "", "Utility"},
    {"echo", "", "", "Utility"},     {"bias", "", "", "Utility"},
    {"dc_block", "", "", "Utility"},
    {"svf", "", "", "Filters"},       {"waveshaper", "", "", "Distortion"},
    {"mixer2", "", "", "Routing"},    {"mixer4", "", "", "Routing"},
    {"downmix", "", "", "Routing"},   {"upmix", "", "", "Routing"},
    {"switch", "", "", "Routing"},    {"router", "", "", "Routing"},
    {"nam_model", "model", "nam", "Models"},
    {"ir", "ir", "wav", "Models"},
  };

  return types;
}
} // namespace galah::lab
