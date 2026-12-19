#include "LabRegistry.h"

#include <memory>

#include "galah/Delay.h"
#include "galah/GainProcessor.h"
#include "galah/Mixer.h"
#include "galah/SvfProcessor.h"

namespace galah::lab
{
ProcessorRegistry MakeLabRegistry()
{
  ProcessorRegistry registry;

  registry.Register("gain", [](const NodeDesc&)
                    { return std::make_unique<GainProcessor>(ChannelLayout::Mono); });
  registry.Register("svf", [](const NodeDesc&) { return std::make_unique<SvfProcessor>(); });
  registry.Register("delay", [](const NodeDesc&)
                    { return std::make_unique<DelayProcessor>(192000); });
  registry.Register("mixer2", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(2); });
  registry.Register("mixer4", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(4); });
  registry.Register("downmix", [](const NodeDesc&) { return std::make_unique<DownmixProcessor>(); });
  registry.Register("upmix", [](const NodeDesc&) { return std::make_unique<UpmixProcessor>(); });

  return registry;
}

const std::vector<std::string>& LabTypeIds()
{
  static const std::vector<std::string> ids = {"gain", "svf", "delay", "mixer2", "mixer4",
                                              "downmix", "upmix"};
  return ids;
}
} // namespace galah::lab
