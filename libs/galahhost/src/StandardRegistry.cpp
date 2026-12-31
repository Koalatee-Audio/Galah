#include "galahhost/StandardRegistry.h"

#include <memory>
#include <string>

#include "galah/BandSplitter.h"
#include "galah/Bias.h"
#include "galah/Bitcrusher.h"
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

#ifdef GALAH_HAVE_NAM
#include "galahnam/NamProcessors.h"
#endif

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
  registry.Register("delay", [](const NodeDesc&)
                    { return std::make_unique<SampleDelayProcessor>(192000); });
  registry.Register("delay_ms", [](const NodeDesc&)
                    { return std::make_unique<MillisecondDelayProcessor>(4000); });
  registry.Register("echo", [](const NodeDesc&)
                    { return std::make_unique<EchoProcessor>(2000); });
  registry.Register("mixer2", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(2); });
  registry.Register("mixer3", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(3); });
  registry.Register("mixer4", [](const NodeDesc&)
                    { return std::make_unique<MixerProcessor>(4); });
  registry.Register("downmix", [](const NodeDesc&)
                    { return std::make_unique<DownmixProcessor>(); });
  registry.Register("upmix", [](const NodeDesc&)
                    { return std::make_unique<UpmixProcessor>(); });
  registry.Register("stereo_split", [](const NodeDesc&)
                    { return std::make_unique<StereoSplitProcessor>(); });
  registry.Register("stereo_merge", [](const NodeDesc&)
                    { return std::make_unique<StereoMergeProcessor>(); });
  registry.Register("pan", [](const NodeDesc&)
                    { return std::make_unique<PanProcessor>(); });
  registry.Register("lfo", [](const NodeDesc&)
                    { return std::make_unique<LfoProcessor>(); });
  registry.Register("envelope_follower", [](const NodeDesc&)
                    { return std::make_unique<EnvelopeFollowerProcessor>(); });
  registry.Register("vca", [](const NodeDesc&)
                    { return std::make_unique<VcaProcessor>(); });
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

#ifdef GALAH_HAVE_NAM
  // File-backed nodes load from their opaque state; a failed load leaves the
  // node silent, like the lab registry.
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
#endif

  return registry;
}
} // namespace galah::host
