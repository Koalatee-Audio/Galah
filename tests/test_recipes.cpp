#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Graph.h"
#include "galah/RuntimeGraph.h"
#include "galahhost/StandardRegistry.h"
#include "test_harness.h"

namespace
{
using galah::AudioBlock;
using galah::ChannelLayout;
using galah::GraphDesc;
using galah::RuntimeGraph;

constexpr double kSampleRate = 48000.0;
constexpr int kBlockFrames = 512;
constexpr double kPi = 3.14159265358979323846;

/** Small graph-description builder for the recipe fixtures. */
struct Builder
{
  GraphDesc desc;

  int Add(const char* type, std::initializer_list<galah::ParameterValue> parameters = {})
  {
    galah::NodeDesc node;
    node.id = desc.nodes.size() + 1;
    node.typeId = type;

    for (const galah::ParameterValue& parameter : parameters)
      node.parameters.push_back(parameter);

    desc.nodes.push_back(std::move(node));
    return static_cast<int>(desc.nodes.size()) - 1;
  }

  int AddExposedValue(const char* id, const char* name, double minValue, double maxValue,
                      double value)
  {
    galah::NodeDesc node;
    node.id = desc.nodes.size() + 1;
    node.typeId = "exposed_value";
    node.parameters.push_back({"value", value});
    node.exposure.id = id;
    node.exposure.name = name;
    node.exposure.minValue = minValue;
    node.exposure.maxValue = maxValue;
    desc.nodes.push_back(std::move(node));
    return static_cast<int>(desc.nodes.size()) - 1;
  }

  int AddExposedOutput(const char* id, const char* name, double minValue, double maxValue)
  {
    galah::NodeDesc node;
    node.id = desc.nodes.size() + 1;
    node.typeId = "exposed_output";
    node.parameters.push_back({"value", 0.0});
    node.exposure.id = id;
    node.exposure.name = name;
    node.exposure.minValue = minValue;
    node.exposure.maxValue = maxValue;
    desc.nodes.push_back(std::move(node));
    return static_cast<int>(desc.nodes.size()) - 1;
  }

  void Wire(int fromNode, int fromPort, int toNode, int toPort)
  {
    desc.wires.push_back({fromNode, fromPort, toNode, toPort});
  }

  void Control(int fromNode, const char* fromParameter, int toNode, const char* toParameter)
  {
    desc.controlWires.push_back({fromNode, fromParameter, toNode, toParameter});
  }

  void Input(int node, int port, ChannelLayout layout = ChannelLayout::Mono)
  {
    desc.inputs.push_back({node, port, layout});
  }

  void Output(int node, int port)
  {
    desc.outputs.push_back({node, port});
  }
};

std::vector<double> Sine(int frames, double frequency, double amplitude = 0.5,
                         double phase = 0.0)
{
  std::vector<double> values(static_cast<std::size_t>(frames), 0.0);

  for (int frame = 0; frame < frames; ++frame)
    values[static_cast<std::size_t>(frame)] =
      amplitude * std::sin(2.0 * kPi * frequency * frame / kSampleRate + phase);

  return values;
}

std::vector<double> Impulse(int frames)
{
  std::vector<double> values(static_cast<std::size_t>(frames), 0.0);
  values[0] = 1.0;
  return values;
}

double Peak(const std::vector<double>& values, int begin = 0, int end = -1)
{
  if (end < 0 || end > static_cast<int>(values.size()))
    end = static_cast<int>(values.size());

  double peak = 0.0;

  for (int index = std::max(0, begin); index < end; ++index)
    peak = std::max(peak, std::abs(values[static_cast<std::size_t>(index)]));

  return peak;
}

bool AllFinite(const std::vector<double>& values)
{
  for (double value : values)
  {
    if (!std::isfinite(value))
      return false;
  }

  return true;
}

int FindPath(const RuntimeGraph& graph, const std::string& path)
{
  for (int index = 0; index < graph.NumParameters(); ++index)
  {
    if (graph.GetParameters()[static_cast<std::size_t>(index)].path == path)
      return index;
  }

  return -1;
}

using Signal = std::vector<std::vector<std::vector<double>>>;

/** Runs a compiled graph with the given per-port, per-channel signals. */
Signal Render(RuntimeGraph& graph, const Signal& inputs, int frames, double tempo = 120.0)
{
  const int inputPorts = graph.NumInputPorts();
  const int outputPorts = graph.NumOutputPorts();
  Signal outputs(static_cast<std::size_t>(outputPorts));

  for (int port = 0; port < outputPorts; ++port)
  {
    const int channels = galah::ChannelCount(graph.OutputLayout(port));
    outputs[static_cast<std::size_t>(port)].assign(
      static_cast<std::size_t>(channels), std::vector<double>(static_cast<std::size_t>(frames), 0.0));
  }

  std::vector<std::array<galah::Sample*, 2>> inputStorage(static_cast<std::size_t>(inputPorts));
  std::vector<std::array<galah::Sample*, 2>> outputStorage(static_cast<std::size_t>(outputPorts));
  std::vector<AudioBlock> inputBlocks(static_cast<std::size_t>(inputPorts));
  std::vector<AudioBlock> outputBlocks(static_cast<std::size_t>(outputPorts));
  std::vector<AudioBlock*> inputPointers(static_cast<std::size_t>(inputPorts));
  std::vector<AudioBlock*> outputPointers(static_cast<std::size_t>(outputPorts));

  for (int offset = 0; offset < frames; offset += kBlockFrames)
  {
    const int chunk = std::min(kBlockFrames, frames - offset);

    for (int port = 0; port < inputPorts; ++port)
    {
      const int channels = galah::ChannelCount(graph.InputLayout(port));

      for (int channel = 0; channel < channels; ++channel)
      {
        inputStorage[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)] =
          const_cast<double*>(
            inputs[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)].data() +
            offset);
      }

      inputBlocks[static_cast<std::size_t>(port)] = {
        inputStorage[static_cast<std::size_t>(port)].data(), channels, chunk};
      inputPointers[static_cast<std::size_t>(port)] =
        &inputBlocks[static_cast<std::size_t>(port)];
    }

    for (int port = 0; port < outputPorts; ++port)
    {
      const int channels = galah::ChannelCount(graph.OutputLayout(port));

      for (int channel = 0; channel < channels; ++channel)
      {
        outputStorage[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)] =
          outputs[static_cast<std::size_t>(port)][static_cast<std::size_t>(channel)].data() + offset;
      }

      outputBlocks[static_cast<std::size_t>(port)] = {
        outputStorage[static_cast<std::size_t>(port)].data(), channels, chunk};
      outputPointers[static_cast<std::size_t>(port)] =
        &outputBlocks[static_cast<std::size_t>(port)];
    }

    graph.Process(galah::ProcessContext{chunk, tempo},
                  inputPorts > 0 ? inputPointers.data() : nullptr,
                  outputPorts > 0 ? outputPointers.data() : nullptr);
  }

  return outputs;
}

Signal SignalFor(const GraphDesc& desc, int frames, double frequency = 220.0)
{
  Signal signal(desc.inputs.size());

  for (std::size_t port = 0; port < desc.inputs.size(); ++port)
  {
    const int channels = galah::ChannelCount(desc.inputs[port].layout);

    for (int channel = 0; channel < channels; ++channel)
      signal[port].push_back(Sine(frames, frequency * (channel == 0 ? 1.0 : 1.5), 0.4,
                                  0.2 * channel));
  }

  return signal;
}

// ---- Recipe fixtures -------------------------------------------------------

GraphDesc TunerRecipe()
{
  Builder b;
  const int detector = b.Add("pitch_detector", {{"min_hz", 50.0}, {"max_hz", 2000.0}});
  const int frequency = b.AddExposedOutput("tuner.frequency", "Frequency", 0.0, 2000.0);
  const int level = b.AddExposedOutput("tuner.level", "Level", 0.0, 4.0);
  const int confidence = b.AddExposedOutput("tuner.confidence", "Confidence", 0.0, 1.0);
  b.Input(detector, 0);
  b.Output(detector, 0);
  b.Control(detector, "frequency", frequency, "value");
  b.Control(detector, "level", level, "value");
  b.Control(detector, "confidence", confidence, "value");
  return std::move(b.desc);
}

GraphDesc BoostBufferRecipe()
{
  Builder b;
  const int boost = b.AddExposedValue("boost", "Boost", 0.0, 4.0, 1.5);
  const int gain = b.Add("gain", {{"gain", 1.5}});
  b.Input(gain, 0);
  b.Output(gain, 0);
  b.Control(boost, "value", gain, "gain");
  return std::move(b.desc);
}

GraphDesc OverdriveFuzzRecipe()
{
  Builder b;
  const int drive = b.AddExposedValue("drive", "Drive", 1.0, 40.0, 8.0);
  const int pre = b.Add("gain", {{"gain", 8.0}});
  const int bias = b.Add("bias", {{"bias", 0.12}});
  const int shape = b.Add("waveshaper", {{"mode", 4.0}, {"oversample", 1.0}});
  const int block = b.Add("dc_block", {{"frequency", 10.0}});
  const int level = b.Add("gain", {{"gain", 0.45}});
  b.Input(pre, 0);
  b.Wire(pre, 0, bias, 0);
  b.Wire(bias, 0, shape, 0);
  b.Wire(shape, 0, block, 0);
  b.Wire(block, 0, level, 0);
  b.Output(level, 0);
  b.Control(drive, "value", pre, "gain");
  return std::move(b.desc);
}

GraphDesc AmpCabRecipe()
{
  Builder b;
  const int amp = b.Add("nam_model", {{"lite", 0.0}});
  const int cab = b.Add("ir");
  const int level = b.Add("gain", {{"gain", 1.0}});
  b.Input(amp, 0);
  b.Wire(amp, 0, cab, 0);
  b.Wire(cab, 0, level, 0);
  b.Output(level, 0);
  return std::move(b.desc);
}

GraphDesc CompressorGateRecipe()
{
  Builder b;
  const int gate = b.Add("noise_gate",
                         {{"enabled", 1.0}, {"threshold", -40.0}, {"attack", 1.0},
                          {"close_fade", 20.0}, {"detect_smooth", 2.0}, {"hold", 20.0},
                          {"hysteresis", 6.0}});
  const int compressor = b.Add("compressor",
                               {{"amount", 70.0}, {"attack", 5.0}, {"release", 150.0},
                                {"ratio", 4.0}, {"mix", 100.0}});
  const int makeup = b.Add("gain", {{"gain", 1.4}});
  b.Input(gate, 0);
  b.Wire(gate, 0, compressor, 0);
  b.Wire(compressor, 0, makeup, 0);
  b.Output(makeup, 0);
  return std::move(b.desc);
}

GraphDesc ThreeBandEqRecipe()
{
  Builder b;
  const int split = b.Add("band_splitter",
                          {{"split_mode", 2.0}, {"alignment", 2.0}, {"low_hz", 250.0},
                           {"high_hz", 2500.0}});
  const int low = b.Add("gain", {{"gain", 0.8}});
  const int mid = b.Add("gain", {{"gain", 1.2}});
  const int high = b.Add("gain", {{"gain", 0.9}});
  const int mix = b.Add("mixer3", {{"gain0", 1.0}, {"gain1", 1.0}, {"gain2", 1.0}});
  b.Input(split, 0);
  b.Wire(split, 0, low, 0);
  b.Wire(split, 1, mid, 0);
  b.Wire(split, 2, high, 0);
  b.Wire(low, 0, mix, 0);
  b.Wire(mid, 0, mix, 1);
  b.Wire(high, 0, mix, 2);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc AutoWahRecipe()
{
  Builder b;
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int envelope = b.Add("envelope_follower",
                             {{"mode", 0.0}, {"attack", 10.0}, {"release", 80.0},
                              {"gain", 2.0}});
  const int filter = b.Add("svf", {{"mode", 2.0}, {"frequency", 600.0}, {"q", 4.0},
                                   {"mod_depth", 2.5}});
  b.Input(input, 0);
  b.Wire(input, 0, envelope, 0);
  b.Wire(input, 0, filter, 0);
  b.Wire(envelope, 0, filter, 1);
  b.Output(filter, 0);
  return std::move(b.desc);
}

GraphDesc ExpressionWahRecipe()
{
  Builder b;
  const int pedal = b.AddExposedValue("pedal", "Expression", 0.0, 1.0, 0.5);
  const int mapping = b.Add("scale_offset", {{"scale", 1000.0}, {"offset", 200.0}});
  const int filter = b.Add("svf", {{"mode", 2.0}, {"frequency", 700.0}, {"q", 3.0}});
  b.Input(filter, 0);
  b.Output(filter, 0);
  b.Control(pedal, "value", mapping, "input");
  b.Control(mapping, "out", filter, "frequency");
  return std::move(b.desc);
}

GraphDesc TremoloPanRecipe()
{
  Builder b;
  const int lfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 5.0}, {"phase", 0.0}});
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int vca = b.Add("vca", {{"depth", 0.8}, {"bias", 0.2}});
  const int pan = b.Add("pan", {{"pan", -0.35}});
  b.Input(input, 0);
  b.Wire(input, 0, vca, 0);
  b.Wire(lfo, 0, vca, 1);
  b.Wire(vca, 0, pan, 0);
  b.Output(pan, 0);
  return std::move(b.desc);
}

GraphDesc ChorusRecipe()
{
  Builder b;
  const int lfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 0.8}, {"phase", 0.0}});
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int delay = b.Add("mod_delay",
                          {{"time", 15.0}, {"depth", 4.0}, {"feedback", 0.1}, {"mix", 1.0}});
  const int mix = b.Add("mixer2", {{"gain0", 0.5}, {"gain1", 0.5}});
  b.Input(input, 0);
  b.Wire(input, 0, delay, 0);
  b.Wire(lfo, 0, delay, 1);
  b.Wire(input, 0, mix, 0);
  b.Wire(delay, 0, mix, 1);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc FlangerRecipe()
{
  Builder b;
  const int lfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 0.5}, {"phase", 0.0}});
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int delay = b.Add("mod_delay",
                          {{"time", 3.0}, {"depth", 2.0}, {"feedback", 0.6}, {"mix", 1.0}});
  const int mix = b.Add("mixer2", {{"gain0", 0.5}, {"gain1", 0.5}});
  b.Input(input, 0);
  b.Wire(input, 0, delay, 0);
  b.Wire(lfo, 0, delay, 1);
  b.Wire(input, 0, mix, 0);
  b.Wire(delay, 0, mix, 1);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc PhaserRecipe()
{
  Builder b;
  const int lfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 0.4}, {"phase", 0.0}});
  const int input = b.Add("gain", {{"gain", 1.0}});
  int previous = input;

  for (const double frequency : {400.0, 800.0, 1600.0, 3200.0})
  {
    const int stage = b.Add("svf", {{"mode", 8.0}, {"frequency", frequency}, {"q", 1.2},
                                    {"mod_depth", 1.0}});
    b.Wire(previous, 0, stage, 0);
    b.Wire(lfo, 0, stage, 1);
    previous = stage;
  }

  const int mix = b.Add("mixer2", {{"gain0", 0.5}, {"gain1", 0.5}});
  b.Input(input, 0);
  b.Wire(input, 0, mix, 0);
  b.Wire(previous, 0, mix, 1);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc VibratoRecipe()
{
  Builder b;
  const int lfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 5.0}, {"phase", 0.0}});
  const int delay = b.Add("mod_delay",
                          {{"time", 5.0}, {"depth", 4.0}, {"feedback", 0.0}, {"mix", 1.0}});
  b.Input(delay, 0);
  b.Wire(lfo, 0, delay, 1);
  b.Output(delay, 0);
  return std::move(b.desc);
}

GraphDesc RotaryRecipe()
{
  Builder b;
  const int leftLfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 0.8}, {"phase", 0.0}});
  const int rightLfo = b.Add("lfo", {{"waveform", 0.0}, {"rate", 0.8}, {"phase", 90.0}});
  const int split = b.Add("stereo_split");
  const int leftDelay = b.Add("mod_delay",
                              {{"time", 4.0}, {"depth", 3.0}, {"feedback", 0.0}, {"mix", 1.0}});
  const int rightDelay = b.Add("mod_delay",
                               {{"time", 4.0}, {"depth", 3.0}, {"feedback", 0.0}, {"mix", 1.0}});
  const int merge = b.Add("stereo_merge");
  b.Input(split, 0, ChannelLayout::Stereo);
  b.Wire(split, 0, leftDelay, 0);
  b.Wire(split, 1, rightDelay, 0);
  b.Wire(leftLfo, 0, leftDelay, 1);
  b.Wire(rightLfo, 0, rightDelay, 1);
  b.Wire(leftDelay, 0, merge, 0);
  b.Wire(rightDelay, 0, merge, 1);
  b.Output(merge, 0);
  return std::move(b.desc);
}

GraphDesc DigitalDelayRecipe()
{
  Builder b;
  const int echo = b.Add("echo",
                         {{"time", 300.0}, {"feedback", 0.35}, {"mix", 0.35}, {"damping", 0.0}});
  b.Input(echo, 0);
  b.Output(echo, 0);
  return std::move(b.desc);
}

GraphDesc TapeDelayRecipe()
{
  Builder b;
  const int echo = b.Add("echo",
                         {{"time", 320.0}, {"feedback", 0.5}, {"mix", 0.4}, {"damping", 60.0}});
  b.Input(echo, 0);
  b.Output(echo, 0);
  return std::move(b.desc);
}

GraphDesc PingPongDelayRecipe()
{
  Builder b;
  const int sum = b.Add("mixer2", {{"gain0", 1.0}, {"gain1", 1.0}});
  const int feedback = b.Add("gain", {{"gain", 0.45}});
  const int leftDelay = b.Add("delay_ms", {{"delay", 150.0}});
  const int rightDelay = b.Add("delay_ms", {{"delay", 150.0}});
  const int merge = b.Add("stereo_merge");
  b.Input(sum, 0);
  b.Wire(sum, 0, leftDelay, 0);
  b.Wire(leftDelay, 0, rightDelay, 0);
  b.Wire(leftDelay, 0, merge, 0);
  b.Wire(rightDelay, 0, merge, 1);
  b.Wire(rightDelay, 0, feedback, 0);
  b.Wire(feedback, 0, sum, 1);
  b.Output(merge, 0);
  return std::move(b.desc);
}

GraphDesc ReverbRecipe(int mode, double amount = 35.0, double decay = 50.0,
                       double damping = 50.0)
{
  Builder b;
  const int reverb = b.Add("reverb",
                           {{"mode", static_cast<double>(mode)}, {"reverb", amount},
                            {"decay", decay}, {"damping", damping}, {"pre_delay", 0.0},
                            {"low_cut", 0.0}});
  b.Input(reverb, 0);
  b.Output(reverb, 0);
  return std::move(b.desc);
}

GraphDesc ShimmerReverbRecipe()
{
  Builder b;
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int pitch = b.Add("pitch_shift",
                          {{"semitones", 12.0}, {"mix", 1.0}, {"method", 0.0}, {"quality", 0.0}});
  const int reverb = b.Add("reverb",
                           {{"mode", 1.0}, {"reverb", 35.0}, {"decay", 65.0},
                            {"damping", 40.0}, {"pre_delay", 0.0}, {"low_cut", 0.0}});
  const int mix = b.Add("mixer2", {{"gain0", 0.6}, {"gain1", 0.4}});
  b.Input(input, 0);
  b.Wire(input, 0, pitch, 0);
  b.Wire(pitch, 0, reverb, 0);
  b.Wire(input, 0, mix, 0);
  b.Wire(reverb, 0, mix, 1);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc OctaveHarmonizerRecipe()
{
  Builder b;
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int octave = b.Add("pitch_shift",
                           {{"semitones", 12.0}, {"mix", 1.0}, {"method", 0.0}, {"quality", 0.0}});
  const int fifth = b.Add("pitch_shift",
                          {{"semitones", 7.0}, {"mix", 1.0}, {"method", 0.0}, {"quality", 0.0}});
  const int mix = b.Add("mixer3", {{"gain0", 0.5}, {"gain1", 0.35}, {"gain2", 0.25}});
  b.Input(input, 0);
  b.Wire(input, 0, mix, 0);
  b.Wire(input, 0, octave, 0);
  b.Wire(input, 0, fifth, 0);
  b.Wire(octave, 0, mix, 1);
  b.Wire(fifth, 0, mix, 2);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc SynthRingModRecipe()
{
  Builder b;
  const int oscillator = b.Add("oscillator",
                               {{"waveform", 0.0}, {"frequency", 220.0}, {"pulse_width", 0.5},
                                {"mod_depth", 0.0}});
  const int vca = b.Add("vca", {{"depth", 1.0}, {"bias", 0.0}});
  b.Input(vca, 0);
  b.Wire(oscillator, 0, vca, 1);
  b.Output(vca, 0);
  return std::move(b.desc);
}

GraphDesc BitcrusherGlitchRecipe()
{
  Builder b;
  const int crusher = b.Add("bitcrusher", {{"bits", 6.0}, {"downsample", 4.0}});
  const int level = b.Add("gain", {{"gain", 0.8}});
  b.Input(crusher, 0);
  b.Wire(crusher, 0, level, 0);
  b.Output(level, 0);
  return std::move(b.desc);
}

GraphDesc ParallelMixRecipe()
{
  Builder b;
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int dry = b.Add("gain", {{"gain", 1.0}});
  const int wet = b.Add("waveshaper", {{"mode", 1.0}, {"oversample", 0.0}});
  const int mix = b.Add("mixer2", {{"gain0", 0.5}, {"gain1", 0.5}});
  b.Input(input, 0);
  b.Wire(input, 0, dry, 0);
  b.Wire(input, 0, wet, 0);
  b.Wire(dry, 0, mix, 0);
  b.Wire(wet, 0, mix, 1);
  b.Output(mix, 0);
  return std::move(b.desc);
}

GraphDesc BypassRouterRecipe()
{
  Builder b;
  const int input = b.Add("gain", {{"gain", 1.0}});
  const int wet = b.Add("waveshaper", {{"mode", 2.0}, {"oversample", 0.0}});
  const int router = b.Add("router", {{"select", 0.0}, {"inputs", 2.0}});
  b.Input(input, 0);
  b.Wire(input, 0, router, 0);
  b.Wire(input, 0, wet, 0);
  b.Wire(wet, 0, router, 1);
  b.Output(router, 0);
  return std::move(b.desc);
}

std::vector<std::pair<std::string, GraphDesc>> MakeRecipes()
{
  std::vector<std::pair<std::string, GraphDesc>> recipes;
  recipes.emplace_back("tuner", TunerRecipe());
  recipes.emplace_back("boost_buffer", BoostBufferRecipe());
  recipes.emplace_back("overdrive_fuzz", OverdriveFuzzRecipe());
  recipes.emplace_back("compressor_gate", CompressorGateRecipe());
  recipes.emplace_back("three_band_eq", ThreeBandEqRecipe());
  recipes.emplace_back("wah_auto_wah", AutoWahRecipe());
  recipes.emplace_back("expression_wah", ExpressionWahRecipe());
  recipes.emplace_back("tremolo_pan", TremoloPanRecipe());
  recipes.emplace_back("chorus", ChorusRecipe());
  recipes.emplace_back("flanger", FlangerRecipe());
  recipes.emplace_back("phaser", PhaserRecipe());
  recipes.emplace_back("vibrato", VibratoRecipe());
  recipes.emplace_back("rotary", RotaryRecipe());
  recipes.emplace_back("digital_delay", DigitalDelayRecipe());
  recipes.emplace_back("tape_delay", TapeDelayRecipe());
  recipes.emplace_back("ping_pong_delay", PingPongDelayRecipe());
  recipes.emplace_back("reverb_spring", ReverbRecipe(0, 30.0, 45.0, 55.0));
  recipes.emplace_back("reverb_plate", ReverbRecipe(2, 35.0, 50.0, 40.0));
  recipes.emplace_back("reverb_hall", ReverbRecipe(1, 40.0, 60.0, 50.0));
  recipes.emplace_back("reverb_shimmer", ShimmerReverbRecipe());
  recipes.emplace_back("octave_harmonizer", OctaveHarmonizerRecipe());
  recipes.emplace_back("synth_ring_mod", SynthRingModRecipe());
  recipes.emplace_back("bitcrusher_glitch", BitcrusherGlitchRecipe());
  recipes.emplace_back("parallel_mix", ParallelMixRecipe());
  recipes.emplace_back("bypass_router", BypassRouterRecipe());
  return recipes;
}
} // namespace

void RunRecipeChecks()
{
  const galah::ProcessorRegistry registry = galah::host::MakeStandardRegistry();
  std::vector<std::pair<std::string, GraphDesc>> recipes = MakeRecipes();

  if (registry.Contains("nam_model") && registry.Contains("ir"))
    recipes.emplace_back("amp_cab", AmpCabRecipe());

  // Every family compiles from core primitives, prepares and renders a finite,
  // audible signal without adding a combined pedal processor.
  for (const auto& [name, desc] : recipes)
  {
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (!compiled.graph)
    {
      for (const galah::GraphError& error : compiled.errors)
        std::fprintf(stderr, "recipe %s: %s\n", name.c_str(), error.message.c_str());
      continue;
    }

    compiled.graph->Prepare({kSampleRate, kBlockFrames});
    constexpr int kFrames = 12000;
    const Signal inputs = SignalFor(desc, kFrames);
    const Signal outputs = Render(*compiled.graph, inputs, kFrames);
    CHECK(!outputs.empty());
    CHECK(!outputs[0].empty());

    bool nonSilent = false;

    for (const auto& port : outputs)
    {
      for (const std::vector<double>& channel : port)
      {
        CHECK(AllFinite(channel));
        nonSilent = nonSilent || Peak(channel) > 1e-6;
      }
    }

    CHECK(nonSilent);
  }

  // Tuner recipe: audio passes through and pitch/level/confidence reach the
  // exposed_output nodes through control wires.
  {
    const GraphDesc desc = TunerRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      constexpr int kFrames = 12288;
      Signal inputs(1);
      inputs[0].push_back(Sine(kFrames, 440.0, 0.5));
      const Signal outputs = Render(*compiled.graph, inputs, kFrames);
      CHECK_EQ(outputs[0][0].size(), static_cast<std::size_t>(kFrames));
      double difference = 0.0;

      for (int index = 0; index < kFrames; ++index)
      {
        difference = std::max(
          difference, std::abs(outputs[0][0][static_cast<std::size_t>(index)] -
                               inputs[0][0][static_cast<std::size_t>(index)]));
      }

      CHECK_NEAR(difference, 0.0, 1e-12);
      const int frequencyIndex = FindPath(*compiled.graph, "n1/value");
      const int levelIndex = FindPath(*compiled.graph, "n2/value");
      const int confidenceIndex = FindPath(*compiled.graph, "n3/value");
      CHECK(frequencyIndex >= 0 && levelIndex >= 0 && confidenceIndex >= 0);

      if (frequencyIndex >= 0 && levelIndex >= 0 && confidenceIndex >= 0)
      {
        CHECK_NEAR(compiled.graph->GetParameter(frequencyIndex), 440.0, 1.0);
        CHECK_NEAR(compiled.graph->GetParameter(levelIndex), 0.5 / std::sqrt(2.0), 0.05);
        CHECK(compiled.graph->GetParameter(confidenceIndex) > 0.9);
      }
    }
  }

  // Expression mapping: an exposed pedal value drives a filter parameter
  // through scale_offset/control wires (a block-rate expression recipe).
  {
    const GraphDesc desc = ExpressionWahRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      const int pedalIndex = FindPath(*compiled.graph, "n0/value");
      const int frequencyIndex = FindPath(*compiled.graph, "n2/frequency");
      CHECK(pedalIndex >= 0 && frequencyIndex >= 0);
      Signal inputs = SignalFor(desc, 2 * kBlockFrames);
      compiled.graph->SetParameter(pedalIndex, 0.2);
      Render(*compiled.graph, inputs, 2 * kBlockFrames);
      CHECK_NEAR(compiled.graph->GetParameter(frequencyIndex), 400.0, 1e-9);
      compiled.graph->SetParameter(pedalIndex, 0.8);
      Render(*compiled.graph, inputs, 2 * kBlockFrames);
      CHECK_NEAR(compiled.graph->GetParameter(frequencyIndex), 1000.0, 1e-9);
    }
  }

  // Feedback/tail case: a tape-style echo keeps repeating after the input
  // impulse has ended and the tail is still finite.
  {
    const GraphDesc desc = TapeDelayRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      constexpr int kFrames = 48000;
      Signal inputs(1);
      inputs[0].push_back(Impulse(kFrames));
      const Signal outputs = Render(*compiled.graph, inputs, kFrames);
      CHECK(AllFinite(outputs[0][0]));
      CHECK(Peak(outputs[0][0], 0, 4800) > 1e-3);
      CHECK(Peak(outputs[0][0], 16000, 32000) > 1e-4);
    }
  }

  // Stereo case: rotary speaker splits, modulates each side with a phase-
  // offset LFO and merges back to a stereo output with independent channels.
  {
    const GraphDesc desc = RotaryRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      CHECK(compiled.graph->OutputLayout(0) == ChannelLayout::Stereo);
      constexpr int kFrames = 8192;
      Signal inputs(1);
      inputs[0].push_back(Sine(kFrames, 220.0, 0.4));
      inputs[0].push_back(Sine(kFrames, 330.0, 0.4, 0.7));
      const Signal outputs = Render(*compiled.graph, inputs, kFrames);
      CHECK_EQ(outputs[0].size(), static_cast<std::size_t>(2));
      CHECK(AllFinite(outputs[0][0]));
      CHECK(AllFinite(outputs[0][1]));
      double difference = 0.0;

      for (int index = 0; index < kFrames; ++index)
      {
        difference = std::max(
          difference,
          std::abs(outputs[0][0][static_cast<std::size_t>(index)] -
                   outputs[0][1][static_cast<std::size_t>(index)]));
      }

      CHECK(difference > 1e-3);
    }
  }

  // Ping-pong stereo delay: echoes alternate left and right and the feedback
  // cycle is broken by the delay nodes.
  {
    const GraphDesc desc = PingPongDelayRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      constexpr int kFrames = 36000; // 0.75 s
      Signal inputs(1);
      inputs[0].push_back(Impulse(kFrames));
      const Signal outputs = Render(*compiled.graph, inputs, kFrames);
      CHECK_EQ(outputs[0].size(), static_cast<std::size_t>(2));
      // First echo (left) at 150 ms, second (right) at 300 ms.
      CHECK(Peak(outputs[0][0], 7000, 8000) > 1e-3);
      CHECK(Peak(outputs[0][1], 14000, 15000) > 1e-3);
      CHECK(Peak(outputs[0][0], 14000, 15000) < 1e-6);
      CHECK(Peak(outputs[0][1], 7000, 8000) < 1e-6);
    }
  }

  // Bypass router: select A passes the buffered input, select B takes the
  // waveshaper path; the router is the only switch in the recipe.
  {
    const GraphDesc desc = BypassRouterRecipe();
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({kSampleRate, kBlockFrames});
      const int selectIndex = FindPath(*compiled.graph, "n2/select");
      CHECK(selectIndex >= 0);
      Signal inputs(1);
      inputs[0].push_back(Sine(1024, 220.0, 0.5));
      const Signal dry = Render(*compiled.graph, inputs, 1024);
      compiled.graph->SetParameter(selectIndex, 1.0);
      const Signal wet = Render(*compiled.graph, inputs, 1024);
      double difference = 0.0;

      for (int index = 0; index < 1024; ++index)
      {
        difference = std::max(
          difference,
          std::abs(dry[0][0][static_cast<std::size_t>(index)] -
                   wet[0][0][static_cast<std::size_t>(index)]));
      }

      CHECK(difference > 1e-3);
      CHECK(AllFinite(wet[0][0]));
    }
  }
}
