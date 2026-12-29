#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Stateless nonlinearity as a graph node; the port layout (mono or stereo) is
 * derived from the graph, and each channel keeps its own oversampling filter
 * state.
 *
 * One node, curve as data: `mode` selects the shape, while drive, bias and
 * filtering stay their own nodes around it. Any oversampling lives here
 * because this is the only nonlinearity: `oversample` picks 1x, 2x or 4x
 * through cascaded half-band stages so the harmonics the curve generates do
 * not fold back into the audio band, and the filters' latency is reported to
 * the graph. The factor is read in Prepare(), so changing it needs a new
 * Prepare() (the parameter carries RequiresPrepare).
 */
class WaveshaperProcessor final : public Processor
{
public:
  enum class Mode : int
  {
    Soft = 0,    // tanh saturation
    Hard = 1,    // clip at +/- 1
    Cubic = 2,   // x - x^3/3, normalized to +/- 1
    Fold = 3,    // fold back at +/- 1
    Diode = 4,   // asymmetric exponential diode clipping
    Tube = 5,    // smooth algebraic saturation
    Rectify = 6  // full-wave rectification (|x|)
  };

  explicit WaveshaperProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "waveshaper"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override { return mLatency; }

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  // Linear-phase half-band FIR shared by both 2x stages.
  static constexpr int kHalfBandTaps = 33;
  // One 2x stage is an up and a down filter at twice the rate: (taps - 1) / 2
  // base samples. The second stage runs at four times the rate and adds a
  // quarter of that.
  static constexpr int kLatency2x = (kHalfBandTaps - 1) / 2;
  static constexpr int kLatency4x = kLatency2x + (kHalfBandTaps - 1) / 4;

  /** One half-band FIR with its history; one sample in, one out. */
  struct HalfBand
  {
    void SetTaps(const double* source);
    void Reset();
    double Process(double input);

    double taps[kHalfBandTaps] = {};
    double history[kHalfBandTaps] = {};
    int write = 0;
  };

  static double Shape(double sample, Mode mode);

  ChannelLayout mLayout = ChannelLayout::Mono;
  HalfBand mUp1[kMaxChannels];
  HalfBand mDown1[kMaxChannels];
  HalfBand mUp2[kMaxChannels];
  HalfBand mDown2[kMaxChannels];
  // 2x and 4x scratch, sized in Prepare (shared across channels, processed one
  // channel at a time).
  std::vector<Sample> mBuffer2x;
  std::vector<Sample> mBuffer4x;
  // Oversampling factor (1, 2 or 4) and the latency it implies, from Prepare.
  int mOversampling = 1;
  int mLatency = 0;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
