#include "LabRegistry.h"

#include <memory>
#include <string>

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
  registry.Register("meter", [](const NodeDesc& node)
                    { return std::make_unique<MeterProcessor>(MeterChannelsFromNode(node)); });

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
    {"gain", "", "", "Utility",
     "Volume as a factor. 1.0 leaves the signal unchanged, 0.5 halves it."},
    {"gain_db", "", "", "Utility",
     "Volume in decibels. 0 dB is unchanged, +6 dB doubles, -6 dB halves."},
    {"delay", "", "", "Utility",
     "Delays the signal by a number of samples. Adds that delay to the path's latency."},
    {"delay_ms", "", "", "Utility",
     "Delays the signal by milliseconds at the project sample rate."},
    {"echo", "", "", "Utility",
     "A short repeating delay. Its time can follow the tempo; a change crossfades instead "
     "of clicking."},
    {"bias", "", "", "Utility",
     "Pushes the signal off-center before a distortion, changing where it clips."},
    {"dc_block", "", "", "Utility",
     "Removes DC offset (a constant shift) left by asymmetric distortion."},
    {"svf", "", "", "Filters",
     "One filter stage: low-pass, high-pass, band-pass, notch, peak/bell or shelves."},
    {"waveshaper", "", "", "Distortion",
     "Distorts the signal with a nonlinear curve. Oversampling reduces aliasing."},
    {"mixer2", "", "", "Routing", "Sums two inputs, each with its own level."},
    {"mixer4", "", "", "Routing", "Sums four inputs, each with its own level."},
    {"downmix", "", "", "Routing", "Turns stereo into mono by averaging the channels."},
    {"upmix", "", "", "Routing", "Turns mono into stereo by copying the channel to both sides."},
    {"switch", "", "", "Routing",
     "Gates one input into one of N outputs, like a selector switch: exactly one output "
     "is open."},
    {"router", "", "", "Routing",
     "Picks one of N inputs to pass on - the other half of a selector switch."},
    {"meter", "", "", "Utility",
     "Measures the signal's level without changing it; a product's UI can display it."},
    {"nam_model", "model", "nam", "Models",
     "A neural amp model: emulates an amp or pedal from a trained model."},
    {"ir", "ir", "wav", "Models",
     "An impulse response, usually a speaker cabinet, convolved with the signal."},
  };

  return types;
}
} // namespace galah::lab
