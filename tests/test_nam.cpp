#include "galahnam/NamProcessors.h"

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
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

std::vector<unsigned char> ReadBytes(const std::string& path)
{
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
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

  // Loader variants can load model and IR bytes directly (archive resources),
  // matching path loading bit for bit; malformed bytes fail cleanly.
  {
    const std::vector<unsigned char> modelBytes = ReadBytes(ModelPath("wavenet.nam"));
    CHECK(!modelBytes.empty());

    galah::NamLoaderProcessor modelPath;
    galah::NamLoaderProcessor modelMemory;
    modelPath.Prepare(setup);
    modelMemory.Prepare(setup);
    std::string error;
    CHECK(modelPath.LoadModel(ModelPath("wavenet.nam"), error));
    error.clear();
    CHECK(modelMemory.LoadModelFromMemory(modelBytes.data(), modelBytes.size(), error));
    CHECK(modelMemory.HasModel());

    const std::vector<double> input = TestSignal(128);
    std::vector<double> pathOutput;
    std::vector<double> memoryOutput;
    ProcessMono(modelPath, input, pathOutput);
    ProcessMono(modelMemory, input, memoryOutput);
    CHECK_EQ(pathOutput.size(), memoryOutput.size());

    for (std::size_t index = 0; index < pathOutput.size(); ++index)
      CHECK_EQ(pathOutput[index], memoryOutput[index]);

    // Stereo memory loading builds the second instance from the remembered
    // model configuration just like stereo path loading.
    std::vector<double> stereoInput = TestSignal(128);
    std::vector<double> leftOutput;
    std::vector<double> rightOutput;
    galah::NamLoaderProcessor stereoMemory;
    stereoMemory.SetChannelLayout(galah::ChannelLayout::Stereo);
    stereoMemory.Prepare(setup);
    CHECK(stereoMemory.LoadModelFromMemory(modelBytes.data(), modelBytes.size(), error));
    ProcessStereo(stereoMemory, input, input, leftOutput, rightOutput);

    for (std::size_t index = 0; index < leftOutput.size(); ++index)
    {
      CHECK_EQ(leftOutput[index], memoryOutput[index]);
      CHECK_EQ(rightOutput[index], memoryOutput[index]);
    }

    galah::NamLoaderProcessor badModel;
    badModel.Prepare(setup);
    const unsigned char garbage[] = {'n', 'o', 't', ' ', 'n', 'a', 'm'};
    CHECK(!badModel.LoadModelFromMemory(garbage, sizeof(garbage), error));
    CHECK(!error.empty());
    CHECK(!badModel.HasModel());

    const std::string incomplete = "{}";
    CHECK(!badModel.LoadModelFromMemory(
      reinterpret_cast<const unsigned char*>(incomplete.data()), incomplete.size(), error));
    CHECK(!error.empty());

    const std::filesystem::path wavPath =
      std::filesystem::temp_directory_path() / "galah_nam_test_memory_ir.wav";
    CHECK(WriteTestWav(wavPath));
    const std::vector<unsigned char> wavBytes = ReadBytes(wavPath.string());
    CHECK(!wavBytes.empty());

    galah::IrLoaderProcessor irPath;
    galah::IrLoaderProcessor irMemory;
    irPath.Prepare(setup);
    irMemory.Prepare(setup);
    error.clear();
    CHECK(irPath.LoadIR(wavPath.string(), error));
    error.clear();
    CHECK(irMemory.LoadIRFromMemory(wavBytes.data(), wavBytes.size(), error));
    CHECK(irMemory.HasIR());

    std::vector<double> irPathOutput;
    std::vector<double> irMemoryOutput;
    ProcessMono(irPath, input, irPathOutput);
    ProcessMono(irMemory, input, irMemoryOutput);

    for (std::size_t index = 0; index < irPathOutput.size(); ++index)
      CHECK_EQ(irPathOutput[index], irMemoryOutput[index]);

    // Mono memory IR on a stereo layout gets its second independent slot.
    galah::IrLoaderProcessor stereoIr;
    stereoIr.SetChannelLayout(galah::ChannelLayout::Stereo);
    stereoIr.Prepare(setup);
    CHECK(stereoIr.LoadIRFromMemory(wavBytes.data(), wavBytes.size(), error));
    std::vector<double> stereoLeftInput = TestSignal(128);
    std::vector<double> stereoRightInput = TestSignal(128);

    for (double& sample : stereoRightInput)
      sample = -sample;

    std::vector<double> stereoLeft;
    std::vector<double> stereoRight;
    ProcessStereo(stereoIr, stereoLeftInput, stereoRightInput, stereoLeft, stereoRight);
    std::vector<double> leftReference;
    std::vector<double> rightReference;
    irMemory.Reset();
    ProcessMono(irMemory, stereoLeftInput, leftReference);
    irMemory.Reset();
    ProcessMono(irMemory, stereoRightInput, rightReference);

    for (std::size_t index = 0; index < leftReference.size(); ++index)
    {
      CHECK_EQ(stereoLeft[index], leftReference[index]);
      CHECK_EQ(stereoRight[index], rightReference[index]);
    }

    // Stereo IR bytes widen mono input just like a stereo IR file.
    const std::filesystem::path stereoWavPath =
      std::filesystem::temp_directory_path() / "galah_nam_test_memory_stereo_ir.wav";
    CHECK(WriteTestWav(stereoWavPath, 2));
    const std::vector<unsigned char> stereoWavBytes = ReadBytes(stereoWavPath.string());
    galah::IrLoaderProcessor stereoPath;
    galah::IrLoaderProcessor stereoMemoryIr;
    stereoPath.Prepare(setup);
    stereoMemoryIr.Prepare(setup);
    error.clear();
    CHECK(stereoPath.LoadIR(stereoWavPath.string(), error));
    error.clear();
    CHECK(stereoMemoryIr.LoadIRFromMemory(stereoWavBytes.data(), stereoWavBytes.size(), error));
    CHECK(stereoPath.OutputLayoutForInput(0, galah::ChannelLayout::Mono) ==
          galah::ChannelLayout::Stereo);
    CHECK(stereoMemoryIr.OutputLayoutForInput(0, galah::ChannelLayout::Mono) ==
          galah::ChannelLayout::Stereo);
    std::vector<double> pathLeft;
    std::vector<double> pathRight;
    std::vector<double> memoryLeft;
    std::vector<double> memoryRight;
    ProcessStereo(stereoPath, stereoLeftInput, stereoRightInput, pathLeft, pathRight);
    ProcessStereo(stereoMemoryIr, stereoLeftInput, stereoRightInput, memoryLeft, memoryRight);

    for (std::size_t index = 0; index < pathLeft.size(); ++index)
    {
      CHECK_EQ(pathLeft[index], memoryLeft[index]);
      CHECK_EQ(pathRight[index], memoryRight[index]);
    }

    galah::IrLoaderProcessor badIr;
    badIr.Prepare(setup);
    CHECK(!badIr.LoadIRFromMemory(garbage, sizeof(garbage), error));
    CHECK(!error.empty());
    CHECK(!badIr.HasIR());

    std::filesystem::remove(wavPath);
    std::filesystem::remove(stereoWavPath);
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

  // NamModelProcessor is layout-flexible like the loader: one model instance
  // per channel, independently stateful, matching separate mono runs bit for
  // bit. Loading after Prepare() for a stereo layout activates both channels.
  {
    const std::vector<double> leftInput = TestSignal(128);
    std::vector<double> rightInput = TestSignal(128);

    for (double& sample : rightInput)
      sample = -1.5 * sample + 0.1;

    const auto runMonoModel = [&](const std::vector<double>& input) {
      galah::NamModelProcessor mono;
      mono.Prepare(setup);
      std::string error;
      CHECK(mono.LoadModel(ModelPath("wavenet.nam"), error));
      std::vector<double> output;
      ProcessMono(mono, input, output);
      return output;
    };

    const std::vector<double> monoLeft = runMonoModel(leftInput);
    const std::vector<double> monoRight = runMonoModel(rightInput);

    galah::NamModelProcessor stereo;
    CHECK(stereo.IsLayoutFlexible());
    stereo.SetChannelLayout(galah::ChannelLayout::Stereo);
    CHECK(stereo.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(stereo.OutputLayout(0) == galah::ChannelLayout::Stereo);
    stereo.Prepare(setup);

    std::string error;
    CHECK(stereo.LoadModel(ModelPath("wavenet.nam"), error));
    CHECK(stereo.HasModel());

    std::vector<double> stereoLeft;
    std::vector<double> stereoRight;
    ProcessStereo(stereo, leftInput, rightInput, stereoLeft, stereoRight);
    CHECK(AllFinite(stereoLeft));
    CHECK(AllFinite(stereoRight));

    for (std::size_t index = 0; index < monoLeft.size(); ++index)
      CHECK_EQ(stereoLeft[index], monoLeft[index]);

    for (std::size_t index = 0; index < monoRight.size(); ++index)
      CHECK_EQ(stereoRight[index], monoRight[index]);
  }

  // IR rules: mono IR + mono input stays mono; stereo input runs the mono IR
  // independently per channel; mono input + stereo IR widens to stereo (both
  // IR channels driven by the mono input); stereo input + stereo IR maps L/R
  // to IR channels 0/1. All four stay bit-identical to the NAM core.
  {
    const std::filesystem::path monoWav =
      std::filesystem::temp_directory_path() / "galah_nam_test_mono_ir.wav";
    const std::filesystem::path stereoWav =
      std::filesystem::temp_directory_path() / "galah_nam_test_stereo_ir.wav";
    CHECK(WriteTestWav(monoWav, 1));
    CHECK(WriteTestWav(stereoWav, 2));

    const auto runReference = [](const std::filesystem::path& path,
                                 const std::vector<double>& input) {
      std::vector<std::vector<double>> result;
      std::unique_ptr<nam::DSP> reference =
        nam::get_dsp(std::filesystem::u8path(path.string()), nam::DspLoadOptions{false});

      if (!reference)
        return result;

      reference->Reset(48000.0, 512);
      const int outputs = reference->NumOutputChannels();
      result.assign(static_cast<std::size_t>(outputs), std::vector<double>(input.size(), 0.0));
      std::vector<double> inputCopy = input;
      NAM_SAMPLE* inPtrs[1] = {inputCopy.data()};
      std::vector<NAM_SAMPLE*> outPtrs(static_cast<std::size_t>(outputs));

      for (int channel = 0; channel < outputs; ++channel)
        outPtrs[static_cast<std::size_t>(channel)] =
          result[static_cast<std::size_t>(channel)].data();

      reference->process(inPtrs, outPtrs.data(), static_cast<int>(input.size()));
      return result;
    };

    const std::vector<double> monoInput = TestSignal(128);
    std::vector<double> stereoLeftInput = TestSignal(128);
    std::vector<double> stereoRightInput = TestSignal(128);

    for (double& sample : stereoRightInput)
      sample = -1.5 * sample + 0.1;

    // Mono input + mono IR -> mono output.
    {
      const std::vector<std::vector<double>> reference = runReference(monoWav, monoInput);
      CHECK_EQ(reference.size(), std::size_t{1});

      galah::IrProcessor processor;
      CHECK(processor.OutputLayoutForInput(0, galah::ChannelLayout::Mono) ==
            galah::ChannelLayout::Mono);
      processor.Prepare(setup);
      std::string error;
      CHECK(processor.LoadIR(monoWav.string(), error));
      std::vector<double> output;
      ProcessMono(processor, monoInput, output);
      CHECK(AllFinite(output));
      CHECK(AnyNonZero(output));

      if (!reference.empty())
      {
        for (std::size_t index = 0; index < output.size(); ++index)
          CHECK_EQ(output[index], reference[0][index]);
      }
    }

    // Stereo input + mono IR -> stereo output, independent per channel; also
    // check loading after Prepare() for an already-stereo layout.
    {
      const std::vector<std::vector<double>> leftRef = runReference(monoWav, stereoLeftInput);
      const std::vector<std::vector<double>> rightRef = runReference(monoWav, stereoRightInput);
      CHECK_EQ(leftRef.size(), std::size_t{1});
      CHECK_EQ(rightRef.size(), std::size_t{1});

      galah::IrProcessor processor;
      CHECK(processor.OutputLayoutForInput(0, galah::ChannelLayout::Stereo) ==
            galah::ChannelLayout::Stereo);
      processor.SetChannelLayout(galah::ChannelLayout::Stereo);
      processor.Prepare(setup);
      std::string error;
      CHECK(processor.LoadIR(monoWav.string(), error));

      std::vector<double> outputLeft;
      std::vector<double> outputRight;
      ProcessStereo(processor, stereoLeftInput, stereoRightInput, outputLeft, outputRight);
      CHECK(AllFinite(outputLeft));
      CHECK(AllFinite(outputRight));

      if (!leftRef.empty() && !rightRef.empty())
      {
        for (std::size_t index = 0; index < outputLeft.size(); ++index)
        {
          CHECK_EQ(outputLeft[index], leftRef[0][index]);
          CHECK_EQ(outputRight[index], rightRef[0][index]);
        }
      }
    }

    // Mono input + stereo IR -> stereo output widened from the mono input,
    // matching the NAM core's one-input/two-output stereo IR.
    {
      const std::vector<std::vector<double>> reference = runReference(stereoWav, monoInput);
      CHECK_EQ(reference.size(), std::size_t{2});

      galah::IrProcessor processor;
      processor.Prepare(setup);
      std::string error;
      CHECK(processor.LoadIR(stereoWav.string(), error));
      CHECK(processor.HasIR());

      // Output widening is known once the stereo IR file is loaded.
      CHECK(processor.OutputLayoutForInput(0, galah::ChannelLayout::Mono) ==
            galah::ChannelLayout::Stereo);
      CHECK(processor.OutputLayoutForInput(0, galah::ChannelLayout::Stereo) ==
            galah::ChannelLayout::Stereo);

      std::vector<double> inputCopy = monoInput;
      std::vector<double> left(monoInput.size(), 0.0);
      std::vector<double> right(monoInput.size(), 0.0);
      double* inputChannels[1] = {inputCopy.data()};
      double* outputChannels[2] = {left.data(), right.data()};
      galah::AudioBlock inputBlock{inputChannels, 1, static_cast<int>(monoInput.size())};
      galah::AudioBlock outputBlock{outputChannels, 2, static_cast<int>(monoInput.size())};
      galah::AudioBlock* inputs[1] = {&inputBlock};
      galah::AudioBlock* outputs[1] = {&outputBlock};
      processor.Process(galah::ProcessContext{static_cast<int>(monoInput.size())}, inputs,
                        outputs);
      CHECK(AllFinite(left));
      CHECK(AllFinite(right));

      if (reference.size() == 2)
      {
        for (std::size_t index = 0; index < left.size(); ++index)
        {
          CHECK_EQ(left[index], reference[0][index]);
          CHECK_EQ(right[index], reference[1][index]);
        }
      }
    }

    // Stereo input + stereo IR -> stereo output with L/R mapped to IR
    // channels 0/1 (also exercises loading a stereo IR after Prepare()).
    {
      const std::vector<std::vector<double>> leftRef = runReference(stereoWav, stereoLeftInput);
      const std::vector<std::vector<double>> rightRef = runReference(stereoWav, stereoRightInput);
      CHECK_EQ(leftRef.size(), std::size_t{2});
      CHECK_EQ(rightRef.size(), std::size_t{2});

      galah::IrProcessor processor;
      processor.SetChannelLayout(galah::ChannelLayout::Stereo);
      processor.Prepare(setup);
      std::string error;
      CHECK(processor.LoadIR(stereoWav.string(), error));

      std::vector<double> outputLeft;
      std::vector<double> outputRight;
      ProcessStereo(processor, stereoLeftInput, stereoRightInput, outputLeft, outputRight);
      CHECK(AllFinite(outputLeft));
      CHECK(AllFinite(outputRight));

      if (leftRef.size() == 2 && rightRef.size() == 2)
      {
        for (std::size_t index = 0; index < outputLeft.size(); ++index)
        {
          CHECK_EQ(outputLeft[index], leftRef[0][index]);
          CHECK_EQ(outputRight[index], rightRef[1][index]);
        }
      }
    }

    std::filesystem::remove(monoWav);
    std::filesystem::remove(stereoWav);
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
