#include "galah/DcBlocker.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

void ProcessBlock(galah::Processor& processor, const std::vector<double>& input,
                  std::vector<double>& output)
{
  std::vector<double> in = input;
  output.assign(input.size(), 0.0);
  double* inChannels[1] = {in.data()};
  double* outChannels[1] = {output.data()};
  galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  processor.Process(galah::ProcessContext{static_cast<int>(input.size())}, inPointers,
                    outPointers);
}
} // namespace

void RunDcBlockerChecks()
{
  galah::DcBlockerProcessor blocker;
  const std::vector<galah::ParameterDesc> descs = blocker.GetParameterDescs();
  CHECK_EQ(descs.size(), std::size_t{1});
  CHECK_EQ(descs[0].id, std::string("frequency"));
  CHECK_EQ(descs[0].defaultValue, 10.0);
  CHECK(descs[0].minValue > 0.0);

  galah::ParameterStore store;
  store.Resize(1);
  store.Set(0, 10.0);
  blocker.SetParameterValues(store.Data(0));
  blocker.Prepare({48000.0, 48000});

  std::vector<double> output;

  // DC is removed: after one second the constant input has decayed away.
  ProcessBlock(blocker, std::vector<double>(48000, 1.0), output);
  CHECK(std::fabs(output.back()) < 1e-3);

  // An audio-band sine passes: 1 kHz against a 10 Hz corner keeps its level.
  blocker.Reset();
  std::vector<double> sine(48000);

  for (int i = 0; i < 48000; ++i)
    sine[static_cast<std::size_t>(i)] = std::sin(2.0 * kPi * 1000.0 * i / 48000.0);

  ProcessBlock(blocker, sine, output);

  double peak = 0.0;

  for (int i = 38000; i < 48000; ++i)
    peak = std::max(peak, std::fabs(output[static_cast<std::size_t>(i)]));

  CHECK_NEAR(peak, 1.0, 0.01);
}
