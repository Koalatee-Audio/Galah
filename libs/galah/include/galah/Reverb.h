#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/** Reverb character, matching Dropbear Loader's BasicReverb modes. */
enum class ReverbMode : int
{
  Spring = 0,
  Hall = 1,
  Plate = 2,
  Room = 3,
  Chamber = 4
};

/**
 * Schroeder-style reverb as a graph node: mono or stereo in/out (`channels`,
 * each channel keeps its own comb/allpass state).
 *
 * Four damped comb filters feed two allpass filters; the wet signal is added
 * to the dry one, so the dry level is never attenuated. `mode` picks the
 * character (Spring, Hall, Plate, Room, Chamber) and `reverb` is the wet
 * amount in percent. `decay` and `damping` (both 0..100, default 50) adjust
 * the mode's built-in tail length and high-frequency damping around its
 * default; `pre_delay` (0..200 ms) delays the wet path and `low_cut`
 * (0..1000 Hz) removes lows from the reverb input. With the defaults the
 * output matches the original mode character. Zero latency, no allocation in
 * Process().
 */
class ReverbProcessor final : public Processor
{
public:
  explicit ReverbProcessor(ChannelLayout layout = ChannelLayout::Mono);
  ~ReverbProcessor() override;

  std::string_view TypeId() const override { return "reverb"; }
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
  double TailSeconds() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  struct ChannelState;
  ChannelLayout mLayout = ChannelLayout::Mono;
  std::vector<ChannelState> mChannels;
  double mSampleRate = 0.0;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
