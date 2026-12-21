#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Stateless nonlinearity as a graph node: mono in, mono out.
 *
 * One node, curve as data: `mode` selects the shape, while drive, bias and
 * filtering stay their own nodes around it. Any oversampling lives here
 * because this is the only nonlinearity: the curve runs 4x oversampled through
 * two half-band stages so the harmonics it generates do not fold back into the
 * audio band, and the filters' latency is reported to the graph.
 */
class WaveshaperProcessor final : public Processor
{
public:
  enum class Mode : int
  {
    Soft = 0,  // tanh saturation
    Hard = 1,  // clip at +/- 1
    Cubic = 2, // x - x^3/3, normalized to +/- 1
    Fold = 3   // fold back at +/- 1
  };

  WaveshaperProcessor() = default;

  std::string_view TypeId() const override { return "waveshaper"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override { return kLatencySamples; }

  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  // Linear-phase half-band FIR shared by both 2x stages.
  static constexpr int kHalfBandTaps = 33;
  // Two 2x stages: an up and a down filter each, 16 samples of delay per
  // filter at the stage's rate -> 24 samples at the base rate.
  static constexpr int kLatencySamples = 3 * (kHalfBandTaps - 1) / 4;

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

  HalfBand mUp1;
  HalfBand mDown1;
  HalfBand mUp2;
  HalfBand mDown2;
  // 2x and 4x scratch, sized in Prepare.
  std::vector<Sample> mBuffer2x;
  std::vector<Sample> mBuffer4x;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
