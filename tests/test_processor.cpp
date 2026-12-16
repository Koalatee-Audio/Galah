#include "galah/Processor.h"

#include <string_view>

#include "test_harness.h"

namespace
{
/** Smallest possible processor: one mono input, one mono output, fixed gain. */
class GainProcessor final : public galah::Processor
{
public:
  std::string_view TypeId() const override { return "test.gain"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  galah::ChannelLayout InputLayout(int /*port*/) const override { return galah::ChannelLayout::Mono; }
  galah::ChannelLayout OutputLayout(int /*port*/) const override { return galah::ChannelLayout::Mono; }
  void Prepare(const galah::ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  int LatencySamples() const override { return 0; }

  void Process(const galah::ProcessContext& context, galah::AudioBlock* const* inputs,
               galah::AudioBlock* const* outputs) override
  {
    const galah::AudioBlock& in = *inputs[0];
    galah::AudioBlock& out = *outputs[0];

    for (int frame = 0; frame < context.numFrames; frame++)
      out.channels[0][frame] = in.channels[0][frame] * mGain;
  }

  double mGain = 0.5;
};
} // namespace

void RunProcessorChecks()
{
  GainProcessor gain;
  const galah::ProcessSetup setup{48000.0, 64};
  gain.Prepare(setup);

  CHECK_EQ(gain.NumInputPorts(), 1);
  CHECK_EQ(gain.NumOutputPorts(), 1);
  CHECK_EQ(gain.LatencySamples(), 0);
  CHECK(gain.InputLayout(0) == galah::ChannelLayout::Mono);

  double in[4] = {1.0, -1.0, 0.5, 0.0};
  double out[4] = {};
  double* inChannels[1] = {in};
  double* outChannels[1] = {out};

  galah::AudioBlock inputBlock{inChannels, 1, 4};
  galah::AudioBlock outputBlock{outChannels, 1, 4};
  galah::AudioBlock* inputs[1] = {&inputBlock};
  galah::AudioBlock* outputs[1] = {&outputBlock};

  const galah::ProcessContext context{4};
  gain.Process(context, inputs, outputs);

  CHECK_NEAR(out[0], 0.5, 1e-12);
  CHECK_NEAR(out[1], -0.5, 1e-12);
  CHECK_NEAR(out[2], 0.25, 1e-12);
  CHECK_NEAR(out[3], 0.0, 1e-12);
}
