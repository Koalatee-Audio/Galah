#include "galah/Waveshaper.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
constexpr double kPi = 3.14159265358979323846;

struct Runner
{
  galah::WaveshaperProcessor processor;
  galah::ParameterStore store;

  explicit Runner(double mode, double oversample = 2.0)
  {
    store.Resize(2);
    store.Set(0, mode);
    store.Set(1, oversample);
    processor.SetParameterValues(store.Data(0));
    processor.Prepare({48000.0, 4096});
  }

  /** Processes in chunks of chunkFrames (0 = one block) to exercise state
   *  across block boundaries. */
  std::vector<double> Process(const std::vector<double>& input, int chunkFrames = 0)
  {
    std::vector<double> in = input;
    std::vector<double> out(input.size(), 0.0);
    const int frames = static_cast<int>(input.size());
    const int block = chunkFrames > 0 ? chunkFrames : frames;

    for (int start = 0; start < frames; start += block)
    {
      const int count = std::min(block, frames - start);
      double* inChannels[1] = {in.data() + start};
      double* outChannels[1] = {out.data() + start};
      galah::AudioBlock inBlock{inChannels, 1, count};
      galah::AudioBlock outBlock{outChannels, 1, count};
      galah::AudioBlock* inPointers[1] = {&inBlock};
      galah::AudioBlock* outPointers[1] = {&outBlock};
      processor.Process(galah::ProcessContext{count}, inPointers, outPointers);
    }

    return out;
  }
};
} // namespace

void RunWaveshaperChecks()
{
  {
    galah::WaveshaperProcessor shaper;
    const std::vector<galah::ParameterDesc> descs = shaper.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{2});
    CHECK_EQ(descs[0].id, std::string("mode"));
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::Stepped));
    CHECK_EQ(descs[0].valueLabels.size(), std::size_t{7});
    CHECK_EQ(descs[0].valueLabels[0], std::string("Soft"));
    CHECK_EQ(descs[0].valueLabels[3], std::string("Fold"));
    CHECK_EQ(descs[0].valueLabels[4], std::string("Diode"));
    CHECK_EQ(descs[0].valueLabels[5], std::string("Tube"));
    CHECK_EQ(descs[0].valueLabels[6], std::string("Rectify"));
    CHECK_EQ(descs[0].maxValue, 6.0);
    CHECK_EQ(descs[1].id, std::string("oversample"));
    CHECK(galah::HasFlag(descs[1].flags, galah::ParameterFlags::RequiresPrepare));
    CHECK_EQ(descs[1].valueLabels.size(), std::size_t{3});
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Soft), 0);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Hard), 1);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Cubic), 2);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Fold), 3);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Diode), 4);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Tube), 5);
    CHECK_EQ(static_cast<int>(galah::WaveshaperProcessor::Mode::Rectify), 6);
  }

  // The oversampling factor sets the latency; 1x is a plain curve.
  {
    Runner oneX(1.0, 0.0);
    CHECK_EQ(oneX.processor.LatencySamples(), 0);

    std::vector<double> input = {0.5, 2.0, -2.0, -0.25};
    const std::vector<double> out = oneX.Process(input);
    CHECK_NEAR(out[0], 0.5, 1e-12);
    CHECK_NEAR(out[1], 1.0, 1e-12);
    CHECK_NEAR(out[2], -1.0, 1e-12);
    CHECK_NEAR(out[3], -0.25, 1e-12);
  }

  {
    Runner twoX(1.0, 1.0);
    CHECK_EQ(twoX.processor.LatencySamples(), 16);
  }

  {
    Runner fourX(1.0, 2.0);
    CHECK_EQ(fourX.processor.LatencySamples(), 24);
  }

  // A constant input settles to the curve at that value: the oversampling
  // filters have DC gain 1.
  {
    Runner hard(1.0);
    const std::vector<double> out = hard.Process(std::vector<double>(2048, 3.0));
    CHECK_NEAR(out.back(), 1.0, 1e-9);
  }

  {
    Runner soft(0.0);
    const std::vector<double> out = soft.Process(std::vector<double>(2048, 1.0));
    CHECK_NEAR(out.back(), std::tanh(1.0), 1e-9);
  }

  {
    Runner cubic(2.0);
    const std::vector<double> out = cubic.Process(std::vector<double>(2048, 0.5));
    CHECK_NEAR(out.back(), 1.5 * (0.5 - 0.125 / 3.0), 1e-9);
  }

  {
    Runner fold(3.0);
    const std::vector<double> out = fold.Process(std::vector<double>(2048, 1.5));
    CHECK_NEAR(out.back(), 0.5, 1e-9);

    // The fold stays bounded however hot the input is.
    const std::vector<double> hot = fold.Process(std::vector<double>(2048, 10.0));
    CHECK_NEAR(hot.back(), 0.0, 1e-9);
  }

  // Appended curves: asymmetric exponential diode, smooth algebraic tube and
  // full-wave rectification. Existing curve indices above are unchanged.
  {
    Runner diode(4.0, 0.0);
    const std::vector<double> diodeOut = diode.Process({0.0, 1.0, 2.0, -1.0, -2.0});
    CHECK_NEAR(diodeOut[0], 0.0, 1e-12);
    CHECK_NEAR(diodeOut[1], 1.0 - std::exp(-1.0), 1e-12);
    CHECK_NEAR(diodeOut[2], 1.0 - std::exp(-2.0), 1e-12);
    CHECK_NEAR(diodeOut[3], -(1.0 - std::exp(-1.5)) / 1.5, 1e-12);
    CHECK_NEAR(diodeOut[4], -(1.0 - std::exp(-3.0)) / 1.5, 1e-12);
    CHECK(diodeOut[1] > 0.0 && diodeOut[2] < 1.0);
    CHECK(diodeOut[3] < 0.0 && diodeOut[4] > -2.0 / 3.0);

    // The diode curve is asymmetric: equal positive/negative inputs do not
    // produce equal magnitudes.
    CHECK(std::fabs(diodeOut[1]) > std::fabs(diodeOut[3]));

    Runner tube(5.0, 0.0);
    const std::vector<double> tubeOut = tube.Process({0.0, 1.0, -2.0, 4.0});
    CHECK_NEAR(tubeOut[0], 0.0, 1e-12);
    CHECK_NEAR(tubeOut[1], 1.0 / std::sqrt(2.0), 1e-12);
    CHECK_NEAR(tubeOut[2], -2.0 / std::sqrt(5.0), 1e-12);
    CHECK_NEAR(tubeOut[3], 4.0 / std::sqrt(17.0), 1e-12);
    CHECK(tubeOut[1] < std::tanh(1.0));

    Runner rectify(6.0, 0.0);
    const std::vector<double> rectifyOut = rectify.Process({0.5, -0.5, -2.0, 0.0});
    CHECK_NEAR(rectifyOut[0], 0.5, 1e-12);
    CHECK_NEAR(rectifyOut[1], 0.5, 1e-12);
    CHECK_NEAR(rectifyOut[2], 2.0, 1e-12);
    CHECK_NEAR(rectifyOut[3], 0.0, 1e-12);

    // Oversampling still settles to the new curves on a constant input.
    Runner oversampledDiode(4.0, 2.0);
    const std::vector<double> settled =
      oversampledDiode.Process(std::vector<double>(2048, 1.0));
    CHECK_NEAR(settled.back(), 1.0 - std::exp(-1.0), 1e-6);
  }

  // A small low-frequency sine passes almost unchanged, delayed by exactly the
  // reported latency.
  {
    Runner soft(0.0);
    const int frames = 4096;
    std::vector<double> input(frames);

    for (int i = 0; i < frames; ++i)
      input[static_cast<std::size_t>(i)] = 0.01 * std::sin(2.0 * kPi * 100.0 * i / 48000.0);

    const std::vector<double> out = soft.Process(input);
    const int latency = soft.processor.LatencySamples();
    double maxError = 0.0;

    for (int i = 1024; i + latency < frames; ++i)
      maxError = std::max(maxError, std::fabs(out[static_cast<std::size_t>(i + latency)] -
                                             input[static_cast<std::size_t>(i)]));

    CHECK(maxError < 1e-4);
  }

  // Block size must not change the result: the filter and shaper state carry
  // across calls exactly.
  {
    Runner whole(2.0);
    Runner split(2.0);
    std::vector<double> input(1024);

    for (int i = 0; i < 1024; ++i)
      input[static_cast<std::size_t>(i)] = 0.8 * std::sin(2.0 * kPi * 400.0 * i / 48000.0);

    const std::vector<double> a = whole.Process(input);
    const std::vector<double> b = split.Process(input, 61);

    bool identical = true;

    for (std::size_t i = 0; i < input.size(); ++i)
      identical = identical && a[i] == b[i];

    CHECK(identical);
  }
}
