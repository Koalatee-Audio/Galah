#include "galahnam/NamProcessors.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "dsp.h"
#include "get_dsp.h"

#include "test_harness.h"

namespace
{
std::string ModelPath(const char* name)
{
  return std::string(GALAH_NAM_MODELS_DIR) + "/" + name;
}

void ProcessMono(galah::Processor& processor, const std::vector<double>& input,
                 std::vector<double>& output)
{
  output.assign(input.size(), 0.0);
  std::vector<double> inputCopy = input;
  double* inputChannels[1] = {inputCopy.data()};
  double* outputChannels[1] = {output.data()};
  galah::AudioBlock inputBlock{inputChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock outputBlock{outputChannels, 1, static_cast<int>(input.size())};
  galah::AudioBlock* inputs[1] = {&inputBlock};
  galah::AudioBlock* outputs[1] = {&outputBlock};
  processor.Process(galah::ProcessContext{static_cast<int>(input.size())}, inputs, outputs);
}

std::vector<double> TestSignal(int frames)
{
  std::vector<double> signal(static_cast<std::size_t>(frames));

  for (int frame = 0; frame < frames; ++frame)
    signal[static_cast<std::size_t>(frame)] =
      0.5 * std::sin(0.05 * frame) + 0.25 * std::cos(0.011 * frame);

  return signal;
}

bool AllFinite(const std::vector<double>& values)
{
  for (const double value : values)
  {
    if (!std::isfinite(value))
      return false;
  }

  return true;
}

bool AnyNonZero(const std::vector<double>& values)
{
  for (const double value : values)
  {
    if (value != 0.0)
      return true;
  }

  return false;
}

bool WriteTestWav(const std::filesystem::path& path)
{
  constexpr int kFrames = 32;
  constexpr int kSampleRate = 48000;
  std::vector<short> samples(kFrames, 0);
  samples[0] = 30000;
  samples[1] = 15000;

  std::ofstream stream(path, std::ios::binary);

  if (!stream)
    return false;

  const int dataBytes = kFrames * 2;
  const auto write32 = [&stream](int value) { stream.write(reinterpret_cast<const char*>(&value), 4); };
  const auto write16 = [&stream](short value) { stream.write(reinterpret_cast<const char*>(&value), 2); };

  stream.write("RIFF", 4);
  write32(36 + dataBytes);
  stream.write("WAVE", 4);
  stream.write("fmt ", 4);
  write32(16);
  write16(1); // PCM
  write16(1); // mono
  write32(kSampleRate);
  write32(kSampleRate * 2);
  write16(2);
  write16(16);
  stream.write("data", 4);
  write32(dataBytes);

  for (const short sample : samples)
    write16(sample);

  return stream.good();
}
} // namespace

void RunNamChecks()
{
  const galah::ProcessSetup setup{48000.0, 512};

  // Without a model the node is a pass-through.
  {
    galah::NamModelProcessor processor;
    processor.Prepare(setup);

    const std::vector<double> input = {1.0, -0.5, 0.25, 0.0};
    std::vector<double> output;
    ProcessMono(processor, input, output);

    CHECK_EQ(processor.LatencySamples(), 0);
    CHECK(!processor.HasModel());

    for (std::size_t index = 0; index < input.size(); ++index)
      CHECK_EQ(output[index], input[index]);
  }

  // At a matching sample rate the resampler is bypassed, so the model node is
  // bit-identical to the raw NAM core on the same model. (This proves the
  // wrapper does not alter the model; it is not a product-render oracle.)
  {
    const std::string path = ModelPath("wavenet.nam");
    std::unique_ptr<nam::DSP> reference =
      nam::get_dsp(std::filesystem::u8path(path), nam::DspLoadOptions{false});
    CHECK(reference != nullptr);

    if (!reference)
      return;

    reference->Reset(48000.0, 512);

    galah::NamModelProcessor processor;
    processor.Prepare(setup);

    std::string error;
    CHECK(processor.LoadModel(path, error));

    if (!error.empty())
      std::fprintf(stderr, "  model error: %s\n", error.c_str());

    CHECK(processor.HasModel());
    CHECK(!processor.IsSlimmable());
    CHECK(processor.LatencySamples() >= 0);

    const std::vector<double> input = TestSignal(256);
    std::vector<double> output;
    ProcessMono(processor, input, output);

    std::vector<double> raw(input.size(), 0.0);
    std::vector<double> inputCopy = input;
    NAM_SAMPLE* inPtrs[1] = {inputCopy.data()};
    NAM_SAMPLE* outPtrs[1] = {raw.data()};
    reference->process(inPtrs, outPtrs, static_cast<int>(input.size()));

    for (std::size_t index = 0; index < output.size(); ++index)
      CHECK_EQ(output[index], raw[index]);
  }

  // A WAV impulse response loads and runs as its own node. At a matching rate
  // it must not alter the DSP that defines the convolution - same justification
  // as the model check, not a product-render oracle.
  {
    const std::filesystem::path wavPath =
      std::filesystem::temp_directory_path() / "galah_nam_test_ir.wav";
    CHECK(WriteTestWav(wavPath));

    galah::IrProcessor processor;
    processor.Prepare(setup);

    std::string error;
    CHECK(processor.LoadIR(wavPath.string(), error));

    if (!error.empty())
      std::fprintf(stderr, "  IR error: %s\n", error.c_str());

    CHECK(processor.HasIR());

    const std::vector<double> input = TestSignal(128);
    std::vector<double> output;
    ProcessMono(processor, input, output);

    CHECK(AllFinite(output));
    CHECK(AnyNonZero(output));

    std::unique_ptr<nam::DSP> reference =
      nam::get_dsp(std::filesystem::u8path(wavPath.string()), nam::DspLoadOptions{false});
    CHECK(reference != nullptr);

    if (reference)
    {
      reference->Reset(48000.0, 512);

      std::vector<double> raw(input.size(), 0.0);
      std::vector<double> inputCopy = input;
      NAM_SAMPLE* inPtrs[1] = {inputCopy.data()};
      NAM_SAMPLE* outPtrs[1] = {raw.data()};
      reference->process(inPtrs, outPtrs, static_cast<int>(input.size()));

      for (std::size_t index = 0; index < output.size(); ++index)
        CHECK_EQ(output[index], raw[index]);
    }

    std::filesystem::remove(wavPath);
  }

  // Slimmable models expose NAM's lite/full control; the size change is audible.
  {
    galah::NamModelProcessor processor;
    processor.Prepare(setup);

    std::string error;
    CHECK(processor.LoadModel(ModelPath("slimmable_wavenet.nam"), error));

    if (!error.empty())
      std::fprintf(stderr, "  model error: %s\n", error.c_str());

    CHECK(processor.HasModel());
    CHECK(processor.IsSlimmable());

    processor.Reset();
    std::vector<double> full;
    ProcessMono(processor, TestSignal(128), full);

    processor.SetSlimmableSize(0.0);
    processor.Reset();
    std::vector<double> lite;
    ProcessMono(processor, TestSignal(128), lite);

    CHECK(AllFinite(lite));

    bool differs = false;

    for (std::size_t index = 0; index < full.size(); ++index)
    {
      if (full[index] != lite[index])
        differs = true;
    }

    CHECK(differs);
  }

  // Loading a missing file reports an error and keeps the node empty.
  {
    galah::NamModelProcessor processor;
    processor.Prepare(setup);

    std::string error;
    CHECK(!processor.LoadModel("this/does/not/exist.nam", error));
    CHECK(!error.empty());
    CHECK(!processor.HasModel());
  }
}
