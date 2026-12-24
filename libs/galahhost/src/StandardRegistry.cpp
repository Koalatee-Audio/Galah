#include "galahhost/StandardRegistry.h"

#include <memory>

#include "galah/Bias.h"
#include "galah/DcBlocker.h"
#include "galah/Delay.h"
#include "galah/Echo.h"
#include "galah/Gain.h"
#include "galah/Meter.h"
#include "galah/Mixer.h"
#include "galah/SvfProcessor.h"
#include "galah/Switch.h"
#include "galah/Waveshaper.h"

namespace galah::host
{
ProcessorRegistry MakeStandardRegistry()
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
  registry.Register("mixer2", [](const NodeDesc&) { return std::make_unique<MixerProcessor>(2); });
  registry.Register("mixer4", [](const NodeDesc&) { return std::make_unique<MixerProcessor>(4); });
  registry.Register("downmix", [](const NodeDesc&) { return std::make_unique<DownmixProcessor>(); });
  registry.Register("upmix", [](const NodeDesc&) { return std::make_unique<UpmixProcessor>(); });
  registry.Register("switch", [](const NodeDesc& node)
                    { return std::make_unique<SwitchProcessor>(SwitchOutputsFromNode(node)); });
  registry.Register("router", [](const NodeDesc& node)
                    { return std::make_unique<RouterProcessor>(RouterInputsFromNode(node)); });
  registry.Register("meter", [](const NodeDesc& node)
                    { return std::make_unique<MeterProcessor>(MeterChannelsFromNode(node)); });

  return registry;
}
} // namespace galah::host
