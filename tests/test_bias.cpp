#include "galah/Bias.h"

#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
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

void RunBiasChecks()
{
  galah::BiasProcessor bias;
  const std::vector<galah::ParameterDesc> descs = bias.GetParameterDescs();
  CHECK_EQ(descs.size(), std::size_t{1});
  CHECK_EQ(descs[0].id, std::string("bias"));
  CHECK_EQ(descs[0].defaultValue, 0.0);

  galah::ParameterStore store;
  store.Resize(1);
  store.Set(0, 0.25);
  bias.SetParameterValues(store.Data(0));
  bias.Prepare({48000.0, 512});

  // A fresh Prepare starts settled at the parameter value.
  std::vector<double> output;
  ProcessBlock(bias, std::vector<double>(4, 1.0), output);
  CHECK_NEAR(output[0], 1.25, 1e-12);

  // A parameter jump ramps instead of stepping: neither the old nor the new
  // value on the first sample, the exact target after the 10 ms ramp.
  store.Set(0, 0.75);
  ProcessBlock(bias, std::vector<double>(4, 1.0), output);
  CHECK(output[0] > 1.25);
  CHECK(output[0] < 1.75);

  ProcessBlock(bias, std::vector<double>(480, 1.0), output);
  CHECK_NEAR(output.back(), 1.75, 1e-12);
}
