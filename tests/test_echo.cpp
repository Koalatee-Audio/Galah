#include "galah/Echo.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "test_harness.h"

namespace
{
std::vector<double> Process(galah::EchoProcessor& echo, galah::ParameterStore& store,
                            const std::vector<double>& input)
{
  std::vector<double> in = input;
  std::vector<double> out(input.size(), 0.0);
  double* inChannels[1] = {in.data()};
  double* outChannels[1] = {out.data()};
  galah::AudioBlock inBlock{inChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outBlock{outChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock* inPointers[1] = {&inBlock};
  galah::AudioBlock* outPointers[1] = {&outBlock};
  echo.Process(galah::ProcessContext{static_cast<int>(input.size())}, inPointers, outPointers);
  (void)store;
  return out;
}
} // namespace

void RunEchoChecks()
{
  galah::EchoProcessor echo(1000);
  const std::vector<galah::ParameterDesc> descs = echo.GetParameterDescs();
  CHECK_EQ(descs.size(), std::size_t{3});
  CHECK_EQ(descs[0].id, std::string("time"));
  CHECK_EQ(descs[0].unit, std::string("ms"));
  CHECK_EQ(echo.LatencySamples(), 0);

  // A wet-only echo repeats an impulse at the time and its multiples, scaled
  // by the feedback.
  {
    galah::ParameterStore store;
    store.Resize(3);
    store.Set(0, 10.0); // 10 ms = 480 samples at 48 kHz
    store.Set(1, 0.5);
    store.Set(2, 1.0);
    echo.SetParameterValues(store.Data(0));
    echo.Prepare({48000.0, 2048});

    std::vector<double> impulse(2000, 0.0);
    impulse[0] = 1.0;
    const std::vector<double> out = Process(echo, store, impulse);
    CHECK_NEAR(out[0], 0.0, 1e-12);   // wet only
    CHECK_NEAR(out[480], 1.0, 1e-12); // first echo
    CHECK_NEAR(out[960], 0.5, 1e-12); // feedback repeat
    CHECK_NEAR(out[1440], 0.25, 1e-12);
  }

  // Changing the time crossfades: a constant signal stays constant through the
  // transition instead of clicking or shifting.
  {
    galah::ParameterStore store;
    store.Resize(3);
    store.Set(0, 10.0);
    store.Set(1, 0.0);
    store.Set(2, 1.0);
    echo.SetParameterValues(store.Data(0));
    echo.Prepare({48000.0, 2048});

    Process(echo, store, std::vector<double>(2000, 1.0));

    store.Set(0, 20.0);
    const std::vector<double> out = Process(echo, store, std::vector<double>(4000, 1.0));

    double minValue = out[0];
    double maxValue = out[0];

    for (const double value : out)
    {
      minValue = std::min(minValue, value);
      maxValue = std::max(maxValue, value);
    }

    CHECK(minValue > 0.99);
    CHECK(maxValue < 1.01);
  }
}
