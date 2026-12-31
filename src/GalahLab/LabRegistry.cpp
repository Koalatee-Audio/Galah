#include "LabRegistry.h"

#include <memory>
#include <string>

#include "galah/BandSplitter.h"
#include "galah/Bias.h"
#include "galah/Bitcrusher.h"
#include "galah/Channels.h"
#include "galah/Compressor.h"
#include "galah/DcBlocker.h"
#include "galah/Delay.h"
#include "galah/Echo.h"
#include "galah/Gain.h"
#include "galah/LevelCalibrationNodes.h"
#include "galah/Logic.h"
#include "galah/Meter.h"
#include "galah/Mixer.h"
#include "galah/Modulation.h"
#include "galah/NoiseGate.h"
#include "galah/Oscillator.h"
#include "galah/PitchDetector.h"
#include "galah/PitchShift.h"
#include "galah/Reverb.h"
#include "galah/Routing.h"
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
  registry.Register("echo", [](const NodeDesc&) { return std::make_unique<EchoProcessor>(2000); });
  registry.Register("mixer2", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(2); });
  registry.Register("mixer3", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(3); });
  registry.Register("mixer4", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(4); });
  registry.Register("downmix", [](const NodeDesc&) { return std::make_unique<DownmixProcessor>(); });
  registry.Register("upmix", [](const NodeDesc&) { return std::make_unique<UpmixProcessor>(); });
  registry.Register("stereo_split", [](const NodeDesc&)
                    { return std::make_unique<StereoSplitProcessor>(); });
  registry.Register("stereo_merge", [](const NodeDesc&)
                    { return std::make_unique<StereoMergeProcessor>(); });
  registry.Register("pan", [](const NodeDesc&) { return std::make_unique<PanProcessor>(); });
  registry.Register("lfo", [](const NodeDesc&) { return std::make_unique<LfoProcessor>(); });
  registry.Register("envelope_follower", [](const NodeDesc&)
                    { return std::make_unique<EnvelopeFollowerProcessor>(); });
  registry.Register("vca", [](const NodeDesc&) { return std::make_unique<VcaProcessor>(); });
  registry.Register("mod_delay", [](const NodeDesc&)
                    { return std::make_unique<ModDelayProcessor>(); });
  registry.Register("oscillator", [](const NodeDesc&)
                    { return std::make_unique<OscillatorProcessor>(); });
  registry.Register("bitcrusher", [](const NodeDesc&)
                    { return std::make_unique<BitcrusherProcessor>(); });
  registry.Register("pitch_detector", [](const NodeDesc&)
                    { return std::make_unique<PitchDetectorProcessor>(); });
  registry.Register("pitch_shift", [](const NodeDesc&)
                    { return std::make_unique<PitchShiftProcessor>(); });
  registry.Register("switch", [](const NodeDesc& node)
                    { return std::make_unique<SwitchProcessor>(
                        SwitchOutputsFromNode(node), false, SwitchSelectFromNode(node)); });
  registry.Register("switch_structural", [](const NodeDesc& node)
                    { return std::make_unique<SwitchProcessor>(
                        SwitchOutputsFromNode(node), true, SwitchSelectFromNode(node)); });
  registry.Register("router", [](const NodeDesc& node)
                    { return std::make_unique<RouterProcessor>(RouterInputsFromNode(node)); });
  registry.Register("meter", [](const NodeDesc&)
                    { return std::make_unique<MeterProcessor>(); });
  registry.Register("noise_gate", [](const NodeDesc&)
                    { return std::make_unique<NoiseGateProcessor>(); });
  registry.Register("compressor", [](const NodeDesc&)
                    { return std::make_unique<CompressorProcessor>(); });
  registry.Register("reverb", [](const NodeDesc&)
                    { return std::make_unique<ReverbProcessor>(); });
  registry.Register("level_probe", [](const NodeDesc&)
                    { return std::make_unique<LevelProbeProcessor>(); });
  registry.Register("level_normalize", [](const NodeDesc&)
                    { return std::make_unique<LevelNormalizeProcessor>(); });
  registry.Register("band_splitter", [](const NodeDesc& node)
                    { return std::make_unique<BandSplitterProcessor>(
                        BandSplitterSettingsFromNode(node)); });
  registry.Register("value", [](const NodeDesc&)
                    { return std::make_unique<ValueNode>(); });
  registry.Register("exposed_value", [](const NodeDesc&)
                    { return std::make_unique<ExposedValueNode>(); });
  registry.Register("exposed_output", [](const NodeDesc&)
                    { return std::make_unique<ExposedOutputNode>(); });
  registry.Register("exposed_file", [](const NodeDesc&)
                    { return std::make_unique<ExposedFileNode>(); });
  registry.Register("exposed_action", [](const NodeDesc&)
                    { return std::make_unique<ExposedActionNode>(); });
  registry.Register("scale_offset", [](const NodeDesc&)
                    { return std::make_unique<ScaleOffsetNode>(); });
  registry.Register("math", [](const NodeDesc&)
                    { return std::make_unique<MathNode>(); });
  registry.Register("clamp", [](const NodeDesc&)
                    { return std::make_unique<ClampNode>(); });
  registry.Register("tempo_sync", [](const NodeDesc&)
                    { return std::make_unique<TempoSyncNode>(); });
  registry.Register("unit_conversion", [](const NodeDesc&)
                    { return std::make_unique<UnitConversionNode>(); });
  registry.Register("select", [](const NodeDesc&)
                    { return std::make_unique<SelectNode>(); });
  registry.Register("is_mono", [](const NodeDesc&)
                    { return std::make_unique<IsMonoNode>(); });
  registry.Register("is_stereo", [](const NodeDesc&)
                    { return std::make_unique<IsStereoNode>(); });
  registry.Register("compare", [](const NodeDesc&)
                    { return std::make_unique<CompareNode>(); });
  registry.Register("threshold", [](const NodeDesc&)
                    { return std::make_unique<ThresholdNode>(); });
  registry.Register("logic", [](const NodeDesc&)
                    { return std::make_unique<LogicOperationNode>(); });
  registry.Register("lookup", [](const NodeDesc&)
                    { return std::make_unique<LookupNode>(); });
  registry.Register("remap", [](const NodeDesc&)
                    { return std::make_unique<RemapNode>(); });
  registry.Register("slew", [](const NodeDesc&)
                    { return std::make_unique<SlewNode>(); });
  registry.Register("latch", [](const NodeDesc&)
                    { return std::make_unique<LatchNode>(); });
  registry.Register("edge", [](const NodeDesc&)
                    { return std::make_unique<EdgeNode>(); });
  registry.Register("sample_hold", [](const NodeDesc&)
                    { return std::make_unique<SampleHoldNode>(); });
  registry.Register("clock", [](const NodeDesc&)
                    { return std::make_unique<ClockNode>(); });
  registry.Register("counter", [](const NodeDesc&)
                    { return std::make_unique<CounterNode>(); });
  registry.Register("random", [](const NodeDesc&)
                    { return std::make_unique<RandomNode>(); });

  // File-backed nodes load from their opaque state. A failed load leaves the
  // node silent; the canvas shows the file name so a typo is visible.
  registry.Register("nam_model", [](const NodeDesc& node)
  {
    auto processor = std::make_unique<NamModelProcessor>();
    const auto it = node.state.find("model");

    if (it != node.state.end())
    {
      std::string error;

      if (!processor->LoadModel(it->second, error))
        processor->SetDiagnostic(error);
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

      if (!processor->LoadIR(it->second, error))
        processor->SetDiagnostic(error);
    }

    return processor;
  });

  registry.Register("nam_loader", [](const NodeDesc& node)
  {
    auto processor = std::make_unique<NamLoaderProcessor>();
    auto it = node.state.find("file");

    if (it == node.state.end())
      it = node.state.find("default");

    if (it != node.state.end())
    {
      std::string error;

      if (!processor->LoadModel(it->second, error))
        processor->SetDiagnostic(error);
    }

    return processor;
  });

  registry.Register("ir_loader", [](const NodeDesc& node)
  {
    auto processor = std::make_unique<IrLoaderProcessor>();
    auto it = node.state.find("file");

    if (it == node.state.end())
      it = node.state.find("default");

    if (it != node.state.end())
    {
      std::string error;

      if (!processor->LoadIR(it->second, error))
        processor->SetDiagnostic(error);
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
     "A repeating delay up to 2 seconds with feedback, mix and repeat damping; its time can "
     "follow the tempo and changes crossfade instead of clicking."},
    {"bias", "", "", "Utility",
     "Pushes the signal off-center before a distortion, changing where it clips."},
    {"dc_block", "", "", "Utility",
     "Removes DC offset (a constant shift) left by asymmetric distortion."},
    {"meter", "", "", "Utility",
     "Measures the signal's level without changing it; a product's UI can display it."},
    {"noise_gate", "", "", "Utility",
     "Silences quiet background noise: fades the signal out when it falls below the threshold."},
    {"level_probe", "", "", "Utility",
     "Marks where the calibration test signal enters a section. Passes audio through unchanged; "
     "a Level Normalize node refers to it."},
    {"level_normalize", "", "", "Utility",
     "Levels the section between a Level Probe and this node to a target by applying a gain, "
     "with input/output targets, gain and peak limits and a Level/Loudness metric."},
    {"svf", "", "", "Filters",
     "One filter stage: low-pass, high-pass, band-pass, notch, peak/bell, shelves or all-pass, "
     "with optional audio-rate frequency modulation."},
    {"band_splitter", "", "", "Filters",
     "Splits one input into low, mid and high bands with BW2, LR2 or LR4 crossovers; each band has its own output."},
    {"waveshaper", "", "", "Distortion",
     "Distorts the signal with a soft, hard, cubic, fold, diode, tube or rectify curve; "
     "oversampling reduces aliasing."},
    {"bitcrusher", "", "", "Distortion",
     "Lo-fi bit-depth reduction and sample hold for gritty digital distortion."},
    {"mixer2", "", "", "Routing", "Sums two inputs, each with its own level."},
    {"mixer3", "", "", "Routing", "Sums three inputs, each with its own level."},
    {"mixer4", "", "", "Routing", "Sums four inputs, each with its own level."},
    {"downmix", "", "", "Routing", "Turns stereo into mono by averaging the channels."},
    {"upmix", "", "", "Routing", "Turns mono into stereo by copying the channel to both sides."},
    {"stereo_split", "", "", "Routing",
     "Splits a stereo signal into separate left and right mono wires."},
    {"stereo_merge", "", "", "Routing",
     "Joins separate left and right mono wires back into a stereo signal."},
    {"pan", "", "", "Routing",
     "Places a mono signal between the left and right speakers with an equal-power pan law."},
    {"switch", "", "", "Routing",
     "Gates one input into one of N outputs, like a selector switch: exactly one output "
     "is open."},
    {"switch_structural", "", "", "Routing",
     "Like a selector switch, but the branches behind the unselected outputs are turned off "
     "to save processing. Selecting a path rebuilds the graph."},
    {"router", "", "", "Routing",
     "Picks one of N inputs to pass on - the other half of a selector switch."},
    {"lfo", "", "", "Modulation",
     "A repeating control signal (sine, triangle, square, saw or sample & hold) for tremolo, "
     "wobble and sweeps."},
    {"envelope_follower", "", "", "Modulation",
     "Turns the signal's loudness into a smooth control signal for auto-wah, filters and "
     "dynamic effects, and publishes its level for meters and logic."},
    {"vca", "", "", "Modulation",
     "Controls the signal's volume with a sample-rate control signal from the Mod input."},
    {"mod_delay", "", "", "Modulation",
     "A finely modulated delay for chorus, flanger, vibrato and tape-style wobble."},
    {"oscillator", "", "", "Synth",
     "A tone generator: sine, triangle, saw, square or pulse, with optional pitch modulation."},
    {"pitch_detector", "", "", "Pitch",
     "Measures the pitch of a signal and reports frequency, level and confidence while passing "
     "the audio through."},
    {"pitch_shift", "", "", "Pitch",
     "Shifts pitch in semitones with selectable Time Domain or Phase Vocoder methods and "
     "Fast/Balanced/High quality."},
    {"subgraph", "subgraph", "json", "Components",
     "A reusable graph from another lab file. Its ports come from that file's external inputs and outputs; use the explode action on the node to copy its nodes into this file."},
    {"value", "", "", "Logic",
     "An internal control value: wire it to parameters or other logic. Add an exposed value node "
     "to show a value to the host or UI."},
    {"exposed_value", "", "", "Logic",
     "A control value exposed to the host and product UI. Configure its name and range on the "
     "node; deleting it removes the exposure."},
    {"exposed_output", "", "", "Logic",
     "A display-only output exposed to the product UI. Drive it from a control wire such as a "
     "meter level; it is never a host parameter."},
    {"exposed_file", "", "", "Logic",
     "A file selection exposed to the product UI. Wire it to a loader node's file socket so "
     "the product UI can browse for a new file."},
    {"exposed_action", "", "", "Logic",
     "An action button exposed to the product UI. Wire it to an action socket such as a Level "
     "Normalize node's calibrate socket so the product UI can trigger it."},
    {"scale_offset", "", "", "Logic",
     "Maps a value linearly: offset + scale * input."},
    {"math", "", "", "Logic",
     "Does arithmetic, min/max, powers, roots, logarithms, rounding, signs and modulo on two values."},
    {"clamp", "", "", "Logic",
     "Limits a value between a minimum and a maximum."},
    {"tempo_sync", "", "", "Logic",
     "Turns a note division (with optional multiplier) into milliseconds using the host tempo "
     "and reports the tempo in BPM."},
    {"unit_conversion", "", "", "Logic",
     "Converts between percent/linear/dB, Hz/kHz/BPM/period/MIDI, samples/ms/s and "
     "semitones/cents/ratio."},
    {"select", "", "", "Logic",
     "Picks A or B by its Select value."},
    {"is_mono", "", "", "Logic",
     "Reports 1 when the containing graph's external input is mono, 0 when it is stereo."},
    {"is_stereo", "", "", "Logic",
     "Reports 1 when the containing graph's external input is stereo, 0 when it is mono."},
    {"compare", "", "", "Logic",
     "Compares two values (=, !=, <, <=, >, >=) and outputs 1 when true, 0 when false."},
    {"threshold", "", "", "Logic",
     "Turns on when a value reaches a threshold and stays on until it falls below a lower "
     "hysteresis point, stopping chatter."},
    {"logic", "", "", "Logic",
     "Boolean AND, OR, XOR or NOT on on/off control values."},
    {"lookup", "", "", "Logic",
     "Chooses one of eight stored values with a selector, for multi-position mode switches."},
    {"remap", "", "", "Logic",
     "Maps a value from one range to another with linear, exponential, logarithmic or power "
     "curves."},
    {"slew", "", "", "Logic",
     "Glides control changes with separate rise and fall times instead of jumping."},
    {"latch", "", "", "Logic",
     "Remembers an on/off state with Set, Reset and Toggle controls, like a footswitch."},
    {"edge", "", "", "Logic",
     "Outputs a one-block pulse when an on/off control rises, falls or changes."},
    {"sample_hold", "", "", "Logic",
     "Captures a value when a trigger turns on and holds it until the next trigger."},
    {"clock", "", "", "Logic",
     "A simple control-rate clock: pulses once per cycle and reports its cycle phase."},
    {"counter", "", "", "Logic",
     "Counts trigger pulses between a minimum and maximum, wrapping or clamping."},
    {"random", "", "", "Logic",
     "Holds a new random value between -1 and 1 each time its trigger rises."},
    {"compressor", "", "", "Dynamics",
     "Reduces loud peaks so the signal sounds more even; amount, attack, release, ratio and mix."},
    {"reverb", "", "", "Reverb",
     "Adds room-like reflections: Spring, Hall, Plate, Room or Chamber character, with decay, "
     "damping, pre-delay and low cut."},
    {"nam_model", "model", "nam", "Models",
     "A neural amp model: emulates an amp or pedal from a trained model."},
    {"nam_loader", "file", "nam", "Models",
     "A neural amp model with a bundled default or a file the product UI can change: wire "
     "an exposed file node to its file socket.", true, "default"},
    {"ir_loader", "file", "wav", "Models",
     "An impulse response with a bundled default or a file the product UI can change: wire "
     "an exposed file node to its file socket.", true, "default"},
    {"ir", "ir", "wav", "Models",
     "An impulse response, usually a speaker cabinet, convolved with the signal."},
  };

  return types;
}
} // namespace galah::lab

