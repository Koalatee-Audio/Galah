#include "galah/Gain.h"

#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
std::vector<double> ProcessGain(galah::Processor& processor, double parameter,
                                const std::vector<double>& input)
{
  galah::ParameterStore store;
  store.Resize(1);
  store.Set(0, parameter);
  processor.SetParameterValues(store.Data(0));
  processor.Prepare({48000.0, static_cast<int>(input.size())});

  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);
  double* inChannels[1] = {in.data()};
  double* outChannels[1] = {out.data()};
  galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  processor.Process(galah::ProcessContext{static_cast<int>(input.size())}, inPointers,
                    outPointers);
  return out;
}
} // namespace

void RunGainChecks()
{
  // The linear variant keeps the raw factor and displays it as a percentage.
  {
    galah::LinearGainProcessor gain(galah::ChannelLayout::Mono);
    const std::vector<galah::ParameterDesc> descs = gain.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{1});
    CHECK_EQ(descs[0].unit, std::string("%"));
    CHECK_EQ(descs[0].displayScale, 100.0);

    const std::vector<double> out = ProcessGain(gain, 0.5, {1.0, -2.0});
    CHECK_NEAR(out[0], 0.5, 1e-9);
    CHECK_NEAR(out[1], -1.0, 1e-9);
  }

  // The decibel variant converts dB to amplitude: 0 dB is unity, -6.0206 dB
  // is half and +6.0206 dB is double.
  {
    galah::DecibelGainProcessor gain(galah::ChannelLayout::Mono);
    const std::vector<galah::ParameterDesc> descs = gain.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{1});
    CHECK_EQ(descs[0].unit, std::string("dB"));

    const std::vector<double> unity = ProcessGain(gain, 0.0, {1.0, -2.0});
    CHECK_NEAR(unity[0], 1.0, 1e-9);
    CHECK_NEAR(unity[1], -2.0, 1e-9);

    const std::vector<double> half = ProcessGain(gain, -6.020599913279624, {1.0});
    CHECK_NEAR(half[0], 0.5, 1e-9);

    const std::vector<double> twice = ProcessGain(gain, 6.020599913279624, {1.0});
    CHECK_NEAR(twice[0], 2.0, 1e-9);
  }
}
