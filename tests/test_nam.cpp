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

void ProcessStereo(galah::Processor& processor, const std::vector<double>& inputLeft,
                   const std::vector<double>& inputRight, std::vector<double>& outputLeft,
                   std::vector<double>& outputRight)
{
  outputLeft.assign(inputLeft.size(), 0.0);
  outputRight.assign(inputRight.size(), 0.0);
  std::vector<double> leftCopy = inputLeft;
  std::vector<double> rightCopy = inputRight;
  double* inputChannels[2] = {leftCopy.data(), rightCopy.data()};
  double* outputChannels[2] = {outputLeft.data(), outputRight.data()};
  galah::AudioBlock inputBlock{inputChannels, 2, static_cast<int>(inputLeft.size())};
  galah::AudioBlock outputBlock{outputChannels, 2, static_cast<int>(inputLeft.size())};
  galah::AudioBlock* inputs[1] = {&inputBlock};
  galah::AudioBlock* outputs[1] = {&outputBlock};
  processor.Process(galah::ProcessContext{static_cast<int>(inputLeft.size())}, inputs, outputs);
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

bool WriteTestWav(const std::filesystem::path& path, int channels = 1)
{
  constexpr int kFrames = 32;
  constexpr int kSampleRate = 48000;
  std::vector<short> samples(static_cast<std::size_t>(kFrames * channels), 0);

  if (channels == 1)
  {
    samples[0] = 30000;
    samples[1] = 15000;
  }
  else
  {
    // Different impulse positions per channel so L and R cannot match.
    samples[0 * 2 + 0] = 30000;
    samples[0 * 2 + 1] = 12000;
    samples[2 * 2 + 0] = 8000;
    samples[5 * 2 + 1] = -4000;
  }

  std::ofstream stream(path, std::ios::binary);

  if (!stream)
    return false;

  const int blockAlign = channels * 2;
  const int dataBytes = kFrames * blockAlign;
  const auto write32 = [&stream](int value) { stream.write(reinterpret_cast<const char*>(&value), 4); };
  const auto write16 = [&stream](short value) { stream.write(reinterpret_cast<const char*>(&value), 2); };

  stream.write("RIFF", 4);
  write32(36 + dataBytes);
  stream.write("WAVE", 4);
  stream.write("fmt ", 4);
  write32(16);
  write16(1); // PCM
  write16(static_cast<short>(channels));
  write32(kSampleRate);
  write32(kSampleRate * blockAlign);
  write16(static_cast<short>(blockAlign));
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

  // The model node declares its lite/full parameter.
  {
    galah::NamModelProcessor processor;
    const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
    CHECK_EQ(descs.size(), std::size_t{1});
    CHECK_EQ(descs[0].id, std::string("lite"));
    CHECK(galah::HasFlag(descs[0].flags, galah::ParameterFlags::RequiresPrepare));
  }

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

  // Loader variants expose the selectable "file" slot and share the fixed
  // processors' model/IR handling.
  {
    galah::NamLoaderProcessor loader;
    CHECK_EQ(loader.TypeId(), std::string_view("nam_loader"));
    CHECK(loader.HasFileSlot("file"));
    CHECK(!loader.HasFileSlot("model"));
    loader.Prepare(setup);

    std::string error;
    CHECK(loader.LoadModel(ModelPath("wavenet.nam"), error));
    CHECK(loader.HasModel());

    const std::vector<double> input = {1.0, -0.5, 0.25, 0.0};
    std::vector<double> output;
    ProcessMono(loader, input, output);
    CHECK(AllFinite(output));

    galah::IrLoaderProcessor irLoader;
    CHECK_EQ(irLoader.TypeId(), std::string_view("ir_loader"));
    CHECK(irLoader.HasFileSlot("file"));
    irLoader.Prepare(setup);
    CHECK(!irLoader.HasIR());
  }

  // Loader nodes follow the incoming wire layout: stereo runs one model
  // instance per channel, matching separate mono runs bit-for-bit.
  {
    const std::vector<double> leftInput = TestSignal(128);
    std::vector<double> rightInput = TestSignal(128);

    for (double& sample : rightInput)
      sample = -sample;

    galah::NamLoaderProcessor mono;
    mono.Prepare(setup);
    std::string error;
    CHECK(mono.LoadModel(ModelPath("wavenet.nam"), error));
    std::vector<double> monoLeft;
    ProcessMono(mono, leftInput, monoLeft);

    galah::NamLoaderProcessor stereo;
    CHECK(stereo.IsLayoutFlexible());
    stereo.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(stereo.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(stereo.OutputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(stereo.LoadModel(ModelPath("wavenet.nam"), error));
    stereo.Prepare(setup);
    std::vector<double> stereoLeft;
    std::vector<double> stereoRight;
    ProcessStereo(stereo, leftInput, rightInput, stereoLeft, stereoRight);
    CHECK(AllFinite(stereoLeft));
    CHECK(AllFinite(stereoRight));
    CHECK_EQ(stereoLeft.size(), monoLeft.size());

    for (std::size_t index = 0; index < stereoLeft.size(); ++index)
      CHECK_EQ(stereoLeft[index], monoLeft[index]);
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

  // A mono-to-stereo IR runs as its own two-output node and stays
  // bit-identical to the NAM core; each node rejects the other's IR shape.
  {
    const std::filesystem::path wavPath =
      std::filesystem::temp_directory_path() / "galah_nam_test_stereo_ir.wav";

    CHECK(WriteTestWav(wavPath, 1));
    {
      galah::StereoIrProcessor processor;
      processor.Prepare(setup);
      std::string error;
      CHECK(!processor.LoadIR(wavPath.string(), error));
      CHECK(!error.empty());
      CHECK(!processor.HasIR());
    }

    CHECK(WriteTestWav(wavPath, 2));
    {
      galah::IrProcessor processor;
      processor.Prepare(setup);
      std::string error;
      CHECK(!processor.LoadIR(wavPath.string(), error));
    }

    galah::StereoIrProcessor processor;
    processor.Prepare(setup);
    CHECK_EQ(processor.NumInputPorts(), 1);
    CHECK_EQ(processor.NumOutputPorts(), 2);

    std::string error;
    CHECK(processor.LoadIR(wavPath.string(), error));

    if (!error.empty())
      std::fprintf(stderr, "  stereo IR error: %s\n", error.c_str());

    CHECK(processor.HasIR());

    const std::vector<double> input = TestSignal(128);
    std::vector<double> inputCopy = input;
    std::vector<double> left(input.size(), 0.0);
    std::vector<double> right(input.size(), 0.0);

    double* inputChannels[1] = {inputCopy.data()};
    double* leftChannels[1] = {left.data()};
    double* rightChannels[1] = {right.data()};
    galah::AudioBlock inputBlock{inputChannels, 1, static_cast<int>(input.size())};
    galah::AudioBlock leftBlock{leftChannels, 1, static_cast<int>(input.size())};
    galah::AudioBlock rightBlock{rightChannels, 1, static_cast<int>(input.size())};
    galah::AudioBlock* inputs[1] = {&inputBlock};
    galah::AudioBlock* outputs[2] = {&leftBlock, &rightBlock};
    processor.Process(galah::ProcessContext{static_cast<int>(input.size())}, inputs, outputs);

    CHECK(AllFinite(left));
    CHECK(AllFinite(right));

    bool differs = false;

    for (std::size_t index = 0; index < left.size(); ++index)
    {
      if (left[index] != right[index])
        differs = true;
    }

    CHECK(differs);

    std::unique_ptr<nam::DSP> reference =
      nam::get_dsp(std::filesystem::u8path(wavPath.string()), nam::DspLoadOptions{false});
    CHECK(reference != nullptr);

    if (reference)
    {
      reference->Reset(48000.0, 512);
      std::vector<double> rawLeft(input.size(), 0.0);
      std::vector<double> rawRight(input.size(), 0.0);
      std::vector<double> inputCopy2 = input;
      NAM_SAMPLE* inPtrs[1] = {inputCopy2.data()};
      NAM_SAMPLE* outPtrs[2] = {rawLeft.data(), rawRight.data()};
      reference->process(inPtrs, outPtrs, static_cast<int>(input.size()));

      for (std::size_t index = 0; index < left.size(); ++index)
      {
        CHECK_EQ(left[index], rawLeft[index]);
        CHECK_EQ(right[index], rawRight[index]);
      }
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
