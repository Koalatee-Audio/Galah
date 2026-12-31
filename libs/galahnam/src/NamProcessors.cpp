#include "galahnam/NamProcessors.h"

// NAM headers pull in Windows headers without NOMINMAX, and the product uses
// UTF-8 paths through u8path (deprecated in C++20 but still the right call).
#ifdef _MSC_VER
#define NOMINMAX
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// These third-party headers were extracted from iPlug2 and still refer to its
// namespace; IplugCompat.h provides the two names without pulling in iPlug2.
#include "IplugCompat.h"

#include "dsp/ResamplingContainer/ResamplingContainer.h"

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4305) // NAM headers truncate some double literals to float
#endif
#include "dsp.h"
#include "get_dsp.h"
#include "slimmable.h"
#include "wav.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace galah
{
namespace
{
/** The model's own rate; an unknown rate is assumed to match the project. */
double GetNamSampleRate(const std::unique_ptr<nam::DSP>& model, double projectSampleRate)
{
  const double reported = model->GetExpectedSampleRate();
  return reported <= 0.0 ? projectSampleRate : reported;
}

/** Parses and validates .nam bytes with the same minimum checks as the file
 *  loader, without touching the filesystem. */
nlohmann::json ParseNamModelJson(const unsigned char* data, std::size_t size,
                                 std::string& error)
{
  if (data == nullptr || size == 0)
  {
    error = "Invalid .nam model: the data is empty.";
    return {};
  }

  nlohmann::json config;

  try
  {
    config = nlohmann::json::parse(data, data + size);
  }
  catch (const std::exception& exception)
  {
    error = std::string("Could not parse .nam model: ") + exception.what();
    return {};
  }

  if (!config.is_object())
  {
    error = "Invalid .nam model: root JSON value must be an object.";
    return {};
  }

  constexpr const char* kRequiredKeys[] = {"version", "architecture", "config", "weights"};

  for (const char* key : kRequiredKeys)
  {
    if (config.find(key) == config.end())
    {
      error = std::string("Invalid .nam model: missing required key \"") + key + "\".";
      return {};
    }
  }

  return config;
}

/** Resampling wrapper around one mono NAM model or one mono IR kernel. */
class ResamplingNam final : public nam::DSP
{
public:
  ResamplingNam(std::unique_ptr<nam::DSP> encapsulated, double expectedSampleRate)
  : nam::DSP(1, 1, expectedSampleRate)
  , mEncapsulated(std::move(encapsulated))
  , mSupportsArbitrarySampleRate(mEncapsulated->SupportsArbitrarySampleRate())
  , mResampler(GetNamSampleRate(mEncapsulated, expectedSampleRate))
  {
    mBlockProcessFunc = [this](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames)
    { mEncapsulated->process(input, output, numFrames); };
  }

  void prewarm() override { mEncapsulated->prewarm(); }

  void process(NAM_SAMPLE** input, NAM_SAMPLE** output, const int numFrames) override
  {
    // Never throw from the audio callback: an oversized block is a caller bug.
    if (numFrames > mMaxExternalBlockSize)
    {
      assert(false && "NAM block size exceeded");
      return;
    }

    if (!NeedToResample())
      mEncapsulated->process(input, output, numFrames);
    else
      mResampler.ProcessBlock(input, output, numFrames, mBlockProcessFunc);
  }

  int GetLatency() const
  {
    return NeedToResample() ? mResampler.GetLatency() : 0;
  }

  void Reset(const double sampleRate, const int maxBlockSize) override
  {
    assert(sampleRate > 0.0 && "NAM DSP needs the project's sample rate");
    assert(maxBlockSize > 0 && "NAM DSP needs the project's block size");

    mExpectedSampleRate = sampleRate;
    mMaxExternalBlockSize = maxBlockSize;

    const double modelSampleRate =
      mSupportsArbitrarySampleRate ? sampleRate : GetEncapsulatedSampleRate();
    int maxEncapsulatedBlockSize = maxBlockSize;

    if (NeedToResample())
    {
      mResampler.Reset(sampleRate, maxBlockSize);
      maxEncapsulatedBlockSize = static_cast<int>(
        std::ceil(static_cast<double>(maxBlockSize) * modelSampleRate / sampleRate));
    }

    mEncapsulated->Reset(modelSampleRate, maxEncapsulatedBlockSize);
  }

  double GetEncapsulatedSampleRate() const
  {
    return GetNamSampleRate(mEncapsulated, GetExpectedSampleRate());
  }

  /** True if the wrapped model supports NAM's lite/full size control. */
  bool IsSlimmable() const
  {
    return dynamic_cast<nam::SlimmableModel*>(mEncapsulated.get()) != nullptr;
  }

  /** Selects the lite (0.0) or full (1.0) variant of a slimmable model. */
  void SetSlimmableSize(double size)
  {
    if (auto* slimmable = dynamic_cast<nam::SlimmableModel*>(mEncapsulated.get()))
      slimmable->SetSlimmableSize(size);
  }

private:
  bool NeedToResample() const
  {
    return !mSupportsArbitrarySampleRate &&
           GetExpectedSampleRate() != GetEncapsulatedSampleRate();
  }

  std::unique_ptr<nam::DSP> mEncapsulated;
  const bool mSupportsArbitrarySampleRate;
  dsp::ResamplingContainer<NAM_SAMPLE, 1, 12> mResampler;
  int mMaxExternalBlockSize = 0;
  std::function<void(NAM_SAMPLE**, NAM_SAMPLE**, int)> mBlockProcessFunc;
};

/**
 * One mono NAM-backed DSP slot: explicit project setup, chunked processing
 * into a preallocated scratch buffer and output sanitation.
 */
class NamDspHolder
{
public:
  /** What the loaded DSP is expected to be. */
  enum class DspKind
  {
    MonoModel,
    MonoIr,
  };

  bool Load(const std::string& path, DspKind kind, std::string& error)
  {
    if (path.empty())
    {
      error = "No file selected";
      return false;
    }

    try
    {
      auto dsp = nam::get_dsp(std::filesystem::u8path(path), nam::DspLoadOptions{false});
      return AdoptDsp(std::move(dsp), kind, error);
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  bool LoadJson(const nlohmann::json& config, DspKind kind, std::string& error)
  {
    try
    {
      auto dsp = nam::get_dsp(config, nam::DspLoadOptions{false});
      return AdoptDsp(std::move(dsp), kind, error);
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  /** Takes ownership of an already-created DSP after validating its shape. */
  bool AdoptDsp(std::unique_ptr<nam::DSP> dsp, DspKind kind, std::string& error)
  {
    if (dsp == nullptr)
    {
      error = "DSP could not be created";
      return false;
    }

    if (dsp->NumInputChannels() != 1 || dsp->NumOutputChannels() != 1)
    {
      error = kind == DspKind::MonoModel ? "Only mono models are supported"
                                         : "Only mono IR channels are supported";
      return false;
    }

    mPendingDsp = std::move(dsp);

    // With a setup already provided the DSP is usable right away; otherwise
    // Configure() activates it on the next Prepare().
    if (mSampleRate > 0.0 && mMaxBlockSize > 0)
      ActivatePending();

    return true;
  }

  void Clear()
  {
    mDsp.reset();
    mPendingDsp.reset();
  }

  bool HasDsp() const { return mDsp != nullptr || mPendingDsp != nullptr; }

  void Configure(const ProcessSetup& setup)
  {
    mSampleRate = setup.sampleRate;
    mMaxBlockSize = setup.maxBlockSize;
    mScratch.assign(static_cast<std::size_t>(std::max(mMaxBlockSize, 0)), 0.0);

    ActivatePending();

    if (mDsp)
      mDsp->Reset(mSampleRate, mMaxBlockSize);
  }

  void Reset()
  {
    if (mDsp)
      mDsp->Reset(mSampleRate, mMaxBlockSize);
  }

  int Latency() const { return mDsp ? mDsp->GetLatency() : 0; }

  bool IsSlimmable() const { return mDsp && mDsp->IsSlimmable(); }

  void SetSlimmableSize(double size)
  {
    mSlimSize = size;

    if (mDsp)
      mDsp->SetSlimmableSize(size);
  }

  /** Runs the loaded DSP on one mono input. With no DSP loaded the input is
   *  copied to the output. */
  void Process(const Sample* input, Sample* output, int numFrames)
  {
    if (mMaxBlockSize <= 0)
      return;

    int offset = 0;

    while (offset < numFrames)
    {
      const int chunk = std::min(numFrames - offset, mMaxBlockSize);

      if (!mDsp)
      {
        std::copy(input + offset, input + offset + chunk, output + offset);
        offset += chunk;
        continue;
      }

      NAM_SAMPLE* inPtrs[1] = {const_cast<Sample*>(input) + offset};
      NAM_SAMPLE* outPtrs[1] = {mScratch.data()};
      mDsp->process(inPtrs, outPtrs, chunk);

      Sample* processed = mScratch.data();

      // A non-finite sample would poison every downstream recursive state.
      for (int index = 0; index < chunk; ++index)
      {
        if (!std::isfinite(processed[index]))
          processed[index] = 0.0;
      }

      std::copy(processed, processed + chunk, output + offset);
      offset += chunk;
    }
  }

private:
  /** Wraps a pending DSP once the project setup is known. */
  void ActivatePending()
  {
    if (!mPendingDsp)
      return;

    mDsp = std::make_unique<ResamplingNam>(std::move(mPendingDsp), mSampleRate);
    mDsp->Reset(mSampleRate, mMaxBlockSize);

    if (mDsp->IsSlimmable())
      mDsp->SetSlimmableSize(mSlimSize);
  }

  std::unique_ptr<ResamplingNam> mDsp;
  // Parsed but not yet wrapped in a ResamplingNam (no project setup seen).
  std::unique_ptr<nam::DSP> mPendingDsp;
  double mSampleRate = 0.0;
  int mMaxBlockSize = 0;
  // Remembered so a model loaded later starts at the selected size.
  double mSlimSize = 1.0;
  std::vector<Sample> mScratch;
};

/** The `lite` parameter shared by `nam_model` and `nam_loader`. */
std::vector<ParameterDesc> NamModelParameterDescs()
{
  ParameterDesc lite;
  lite.id = "lite";
  lite.name = "Lite";
  lite.description =
    "Uses the model's smaller LITE variant when it has one: less CPU, slightly lower accuracy.";
  lite.minValue = 0.0;
  lite.maxValue = 1.0;
  lite.defaultValue = 0.0;
  lite.flags = ParameterFlags::Stepped | ParameterFlags::Boolean | ParameterFlags::RequiresPrepare;
  lite.valueLabels = {"Off", "On"};
  return {lite};
}

/**
 * Shared NAM model handling for `nam_model` and `nam_loader`: one instance for
 * mono, two independent instances (one per channel) for stereo.
 */
class NamModelBank
{
public:
  bool LoadModel(const std::string& path, std::string& error)
  {
    std::string loadError;

    if (!first.Load(path, NamDspHolder::DspKind::MonoModel, loadError))
    {
      error = loadError;
      mPath.clear();
      mMemoryConfig = nullptr;
      mFromMemory = false;
      return false;
    }

    // Stereo loads the second instance lazily in Prepare() (or immediately if
    // a setup is already known) so a mono node never pays for two copies of
    // the model.
    second.Clear();
    mPath = path;
    mMemoryConfig = nullptr;
    mFromMemory = false;

    if (mPrepared && ChannelCount(mLayout) > 1)
    {
      std::string secondError;
      second.Load(mPath, NamDspHolder::DspKind::MonoModel, secondError);
    }

    return true;
  }

  bool LoadModelFromMemory(const unsigned char* data, std::size_t size, std::string& error)
  {
    const nlohmann::json config = ParseNamModelJson(data, size, error);

    if (!config.is_object())
      return false;

    std::string loadError;

    if (!first.LoadJson(config, NamDspHolder::DspKind::MonoModel, loadError))
    {
      error = loadError;
      mPath.clear();
      mMemoryConfig = nullptr;
      mFromMemory = false;
      return false;
    }

    second.Clear();
    mPath.clear();
    mMemoryConfig = config;
    mFromMemory = true;

    if (mPrepared && ChannelCount(mLayout) > 1)
    {
      std::string secondError;
      second.LoadJson(mMemoryConfig, NamDspHolder::DspKind::MonoModel, secondError);
    }

    return true;
  }

  void ClearModel()
  {
    mPath.clear();
    mMemoryConfig = nullptr;
    mFromMemory = false;
    first.Clear();
    second.Clear();
  }

  bool HasModel() const { return first.HasDsp(); }

  void Prepare(const ProcessSetup& setup, ChannelLayout layout)
  {
    mPrepared = true;
    mLayout = layout;

    if (ChannelCount(layout) > 1 && !second.HasDsp())
    {
      std::string error;

      if (!mPath.empty())
        second.Load(mPath, NamDspHolder::DspKind::MonoModel, error);
      else if (mFromMemory && mMemoryConfig.is_object())
        second.LoadJson(mMemoryConfig, NamDspHolder::DspKind::MonoModel, error);
    }

    first.Configure(setup);
    second.Configure(setup);
  }

  void Reset()
  {
    first.Reset();
    second.Reset();
  }

  int Latency() const { return first.Latency(); }

  bool IsSlimmable() const { return first.IsSlimmable(); }

  void SetSlimmableSize(double size)
  {
    first.SetSlimmableSize(size);
    second.SetSlimmableSize(size);
  }

  void Process(ChannelLayout layout, const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs)
  {
    if (inputs[0] == nullptr || outputs[0] == nullptr)
      return;

    const int channels = std::min(ChannelCount(layout),
                                  std::min(inputs[0]->numChannels, outputs[0]->numChannels));

    for (int channel = 0; channel < channels; ++channel)
    {
      NamDspHolder& holder = channel == 0 ? first : second;
      holder.Process(inputs[0]->Channel(channel), outputs[0]->Channel(channel),
                     context.numFrames);
    }
  }

private:
  NamDspHolder first;
  NamDspHolder second;
  std::string mPath;
  nlohmann::json mMemoryConfig;
  ChannelLayout mLayout = ChannelLayout::Mono;
  bool mPrepared = false;
  bool mFromMemory = false;
};

/** Builds one mono Linear IR DSP configuration from a channel kernel. */
nam::dspData MakeMonoIrData(const std::vector<float>& weights, std::size_t offset,
                            std::size_t frames, double sampleRate)
{
  nam::dspData data;
  data.version = nam::LATEST_FULLY_SUPPORTED_NAM_FILE_VERSION;
  data.architecture = "Linear";
  data.config = {{"receptive_field", frames}, {"bias", false}, {"in_channels", 1},
                 {"out_channels", 1}};
  data.metadata = nullptr;
  data.expected_sample_rate = sampleRate;
  data.weights.assign(weights.begin() + static_cast<std::ptrdiff_t>(offset),
                      weights.begin() + static_cast<std::ptrdiff_t>(offset + frames));
  return data;
}

/** Decodes WAV impulse-response bytes (the same formats the file loader
 *  accepts) without touching the filesystem. */
bool DecodeWavBytes(const unsigned char* bytes, std::size_t size, double& sampleRate,
                    int& outChannels, std::vector<float>& samples, std::string& error)
{
  const auto fail = [&error](const char* reason)
  {
    error = std::string("Could not load WAV impulse response: ") + reason;
    return false;
  };

  if (bytes == nullptr || size < 12)
    return fail("missing RIFF/WAVE header");

  const auto uint_le = [](const unsigned char* data, int count)
  {
    std::uint32_t value = 0;

    for (int i = 0; i < count; ++i)
      value |= std::uint32_t(data[i]) << (8 * i);

    return value;
  };

  if (std::memcmp(bytes, "RIFF", 4) != 0 || std::memcmp(bytes + 8, "WAVE", 4) != 0)
    return fail("expected RIFF/WAVE");

  const std::uint64_t end = std::uint64_t(uint_le(bytes + 4, 4)) + 8;

  if (end < 12 || end > static_cast<std::uint64_t>(size))
    return fail("invalid RIFF size");

  bool haveFormat = false;
  bool haveData = false;
  std::uint32_t format = 0;
  std::uint32_t bits = 0;
  std::uint32_t rate = 0;
  std::uint32_t alignment = 0;
  std::uint32_t dataSize = 0;
  std::uint32_t channels = 0;
  std::uint64_t dataPosition = 0;

  for (std::uint64_t position = 12; position < end;)
  {
    if (end - position < 8)
      return fail("incomplete chunk header");

    const unsigned char* chunk = bytes + position;
    const std::uint32_t chunkSize = uint_le(chunk + 4, 4);
    const std::uint64_t paddedSize = std::uint64_t(chunkSize) + (chunkSize % 2);
    position += 8;

    if (paddedSize > end - position)
      return fail("chunk exceeds RIFF bounds");

    if (std::memcmp(chunk, "fmt ", 4) == 0)
    {
      if (haveFormat || chunkSize < 16)
        return fail("invalid or duplicate format chunk");

      const unsigned char* fmt = bytes + position;
      format = uint_le(fmt, 2);
      channels = uint_le(fmt + 2, 2);

      if (channels != 1 && channels != 2)
        return fail("only mono or stereo impulse responses are supported");

      rate = uint_le(fmt + 4, 4);
      const std::uint32_t byteRate = uint_le(fmt + 8, 4);
      alignment = uint_le(fmt + 12, 2);
      bits = uint_le(fmt + 14, 2);

      if (format == 65534)
      {
        if (chunkSize < 40 || uint_le(fmt + 16, 2) < 22 ||
            std::uint64_t(uint_le(fmt + 16, 2)) + 18 > chunkSize)
          return fail("invalid extensible format");

        const std::uint32_t validBits = uint_le(fmt + 18, 2);

        if (validBits == 0 || validBits > bits)
          return fail("invalid valid-bits field");

        // KSDATAFORMAT_SUBTYPE_PCM / IEEE_FLOAT GUID tail.
        const unsigned char guidTail[]{0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71};

        if (std::memcmp(fmt + 28, guidTail, sizeof(guidTail)) != 0)
          return fail("unsupported extensible subtype");

        format = uint_le(fmt + 24, 4);

        if (format == 3 && validBits != bits)
          return fail("invalid floating-point valid-bits field");
      }

      if (!((format == 1 && (bits == 16 || bits == 24 || bits == 32)) ||
            (format == 3 && bits == 32)))
        return fail("supported formats are PCM 16/24/32-bit and IEEE float 32-bit");

      if (rate == 0 || alignment != channels * (bits / 8) ||
          std::uint64_t(rate) * alignment != byteRate)
        return fail("invalid sample rate or block alignment");

      haveFormat = true;
    }
    else if (std::memcmp(chunk, "data", 4) == 0)
    {
      if (!haveFormat || haveData)
        return fail("missing format or duplicate data chunk");

      dataPosition = position;
      dataSize = chunkSize;
      haveData = true;
    }

    position += paddedSize;
  }

  if (!haveData || dataSize == 0 || dataSize % alignment != 0)
    return fail("missing, empty, or incomplete sample data");

  const std::size_t count = dataSize / alignment;

  if (count > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    return fail("impulse response is too long");

  samples.assign(count * channels, 0.0f);

  if (dataPosition + dataSize > size)
    return fail("truncated file");

  const std::uint32_t bytesPerSample = bits / 8;

  for (std::size_t i = 0; i < samples.size(); ++i)
  {
    // WAV frames interleave channels; Linear stores each output's entire
    // kernel contiguously.
    auto& sample = samples[(i % channels) * count + i / channels];
    const unsigned char* rawBytes = bytes + dataPosition + i * bytesPerSample;
    const std::uint32_t raw = uint_le(rawBytes, static_cast<int>(bytesPerSample));

    if (format == 3)
    {
      static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
                    "WAV requires IEEE float32");
      std::memcpy(&sample, &raw, sizeof(sample));

      if (!std::isfinite(sample))
        return fail("non-finite sample");
    }
    else
    {
      // PCM is signed, with valid bits left-aligned in extensible containers.
      const std::int64_t signedSample =
        (raw & (std::uint32_t(1) << (bits - 1)))
          ? std::int64_t(raw) - (std::int64_t(1) << bits)
          : std::int64_t(raw);
      sample = static_cast<float>(signedSample /
                                  double(std::uint64_t(1) << (bits - 1)));
    }
  }

  sampleRate = rate;
  outChannels = static_cast<int>(channels);
  return true;
}

/**
 * Shared IR handling for `ir` and `ir_loader`. A mono IR file runs one DSP
 * slot per input channel; a stereo IR file is split into two mono Linear DSPs
 * (left and right cross-mixed: mono input drives both, stereo input maps L/R
 * to IR channels 0/1).
 */
class IrBank
{
public:
  bool LoadIR(const std::string& path, std::string& error)
  {
    if (path.empty())
    {
      error = "No file selected";
      return false;
    }

    try
    {
      double sampleRate = 0.0;
      int channels = 0;
      const std::vector<float> weights =
        nam::detail::load_wav_ir(std::filesystem::u8path(path), sampleRate, channels);

      if (!AdoptIr(weights, sampleRate, channels, error))
        return false;

      mPath = path;
      mMemoryWeights.clear();
      mMemorySampleRate = 0.0;
      mMemoryChannels = 0;
      mFromMemory = false;
      mTailSeconds = 0.0;

      if (sampleRate > 0.0 && !weights.empty() && channels > 0)
      {
        mTailSeconds = static_cast<double>(weights.size() / static_cast<std::size_t>(channels)) /
                       sampleRate;
      }

      // A mono IR loaded after Prepare() for a stereo input still needs its
      // second independent slot right away. A stereo IR already has its two
      // channel kernels (the right kernel is the second slot).
      if (mPrepared && !mStereoFile && ChannelCount(mLayout) > 1 && !second.HasDsp())
      {
        std::string secondError;
        second.Load(mPath, NamDspHolder::DspKind::MonoIr, secondError);
      }

      return true;
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  bool LoadIRFromMemory(const unsigned char* data, std::size_t size, std::string& error)
  {
    double sampleRate = 0.0;
    int channels = 0;
    std::vector<float> weights;

    if (!DecodeWavBytes(data, size, sampleRate, channels, weights, error))
      return false;

    if (!AdoptIr(weights, sampleRate, channels, error))
      return false;

    mPath.clear();
    mMemoryWeights = weights;
    mMemorySampleRate = sampleRate;
    mMemoryChannels = channels;
    mFromMemory = true;
    mTailSeconds = 0.0;

    if (sampleRate > 0.0 && !weights.empty() && channels > 0)
    {
      mTailSeconds = static_cast<double>(weights.size() / static_cast<std::size_t>(channels)) /
                     sampleRate;
    }

    if (mPrepared && !mStereoFile && ChannelCount(mLayout) > 1 && !second.HasDsp())
    {
      std::string secondError;
      AdoptSecondMonoSlot(weights, sampleRate, secondError);
    }

    return true;
  }

  void ClearIR()
  {
    mPath.clear();
    mMemoryWeights.clear();
    mMemorySampleRate = 0.0;
    mMemoryChannels = 0;
    mFromMemory = false;
    mStereoFile = false;
    mTailSeconds = 0.0;
    first.Clear();
    second.Clear();
  }

  bool HasIR() const { return first.HasDsp(); }

  double TailSeconds() const { return mTailSeconds; }

  bool IsStereoFile() const { return mStereoFile; }

  void Prepare(const ProcessSetup& setup, ChannelLayout layout)
  {
    mPrepared = true;
    mLayout = layout;

    // A mono IR file loaded for stereo input needs a second independent DSP.
    if (ChannelCount(layout) > 1 && !mStereoFile && !second.HasDsp())
    {
      std::string error;

      if (!mPath.empty())
        second.Load(mPath, NamDspHolder::DspKind::MonoIr, error);
      else if (mFromMemory && mMemoryChannels == 1 && !mMemoryWeights.empty())
        AdoptSecondMonoSlot(mMemoryWeights, mMemorySampleRate, error);
    }

    first.Configure(setup);
    second.Configure(setup);
  }

  void Reset()
  {
    first.Reset();
    second.Reset();
  }

  int Latency() const { return first.Latency(); }

  void Process(ChannelLayout /*layout*/, const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs)
  {
    if (inputs[0] == nullptr || outputs[0] == nullptr)
      return;

    const int inChannels = inputs[0]->numChannels;
    const int outChannels = outputs[0]->numChannels;

    if (outChannels < 2 || inChannels < 2)
    {
      // Mono output: one mono convolution. Stereo widened output from mono
      // input (mono input + stereo IR): send the mono signal through both
      // channel kernels.
      first.Process(inputs[0]->Channel(0), outputs[0]->Channel(0), context.numFrames);

      if (outChannels >= 2)
        second.Process(inputs[0]->Channel(0), outputs[0]->Channel(1), context.numFrames);

      return;
    }

    // Stereo input: left channel through IR channel 0, right through channel 1
    // (or the same mono IR independently on both channels).
    first.Process(inputs[0]->Channel(0), outputs[0]->Channel(0), context.numFrames);
    second.Process(inputs[0]->Channel(1), outputs[0]->Channel(1), context.numFrames);
  }

private:
  bool AdoptIr(const std::vector<float>& weights, double sampleRate, int channels,
               std::string& error)
  {
    try
    {
      if (channels < 1 || channels > 2)
        throw std::runtime_error("Only mono and stereo IRs are supported");

      if (weights.empty() || weights.size() % static_cast<std::size_t>(channels) != 0)
        throw std::runtime_error("IR file has no samples");

      const std::size_t frames = weights.size() / static_cast<std::size_t>(channels);

      nam::dspData leftData = MakeMonoIrData(weights, 0, frames, sampleRate);
      std::unique_ptr<nam::DSP> left = nam::get_dsp(leftData, nam::DspLoadOptions{false});

      if (left == nullptr)
        throw std::runtime_error("DSP could not be created");

      std::unique_ptr<nam::DSP> right;

      if (channels == 2)
      {
        nam::dspData rightData = MakeMonoIrData(weights, frames, frames, sampleRate);
        right = nam::get_dsp(rightData, nam::DspLoadOptions{false});

        if (right == nullptr)
          throw std::runtime_error("DSP could not be created");
      }

      std::string adoptError;

      if (!first.AdoptDsp(std::move(left), NamDspHolder::DspKind::MonoIr, adoptError))
        throw std::runtime_error(adoptError);

      if (right)
      {
        if (!second.AdoptDsp(std::move(right), NamDspHolder::DspKind::MonoIr, adoptError))
        {
          ClearIR();
          throw std::runtime_error(adoptError);
        }
      }
      else
      {
        second.Clear();
      }

      mStereoFile = channels == 2;
      return true;
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  bool AdoptSecondMonoSlot(const std::vector<float>& weights, double sampleRate,
                           std::string& error)
  {
    try
    {
      nam::dspData data = MakeMonoIrData(weights, 0, weights.size(), sampleRate);
      std::unique_ptr<nam::DSP> dsp = nam::get_dsp(data, nam::DspLoadOptions{false});
      std::string adoptError;

      if (!second.AdoptDsp(std::move(dsp), NamDspHolder::DspKind::MonoIr, adoptError))
      {
        error = adoptError;
        return false;
      }

      return true;
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  NamDspHolder first;
  NamDspHolder second;
  std::string mPath;
  std::vector<float> mMemoryWeights;
  double mMemorySampleRate = 0.0;
  int mMemoryChannels = 0;
  ChannelLayout mLayout = ChannelLayout::Mono;
  bool mPrepared = false;
  bool mStereoFile = false;
  bool mFromMemory = false;
  double mTailSeconds = 0.0;
};
} // namespace

// ---- NamModelProcessor ----

class NamModelProcessor::Impl
{
public:
  NamModelBank bank;
};

NamModelProcessor::NamModelProcessor() : mImpl(std::make_unique<Impl>()) {}

NamModelProcessor::~NamModelProcessor() = default;

std::string_view NamModelProcessor::TypeId() const
{
  return "nam_model";
}

int NamModelProcessor::NumInputPorts() const
{
  return 1;
}

int NamModelProcessor::NumOutputPorts() const
{
  return 1;
}

ChannelLayout NamModelProcessor::InputLayout(int /*port*/) const
{
  return mLayout;
}

ChannelLayout NamModelProcessor::OutputLayout(int /*port*/) const
{
  return mLayout;
}

void NamModelProcessor::SetChannelLayout(ChannelLayout layout)
{
  mLayout = layout;
}

std::vector<ParameterDesc> NamModelProcessor::GetParameterDescs() const
{
  return NamModelParameterDescs();
}

void NamModelProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->bank.Prepare(setup, mLayout);

  const bool lite =
    mParameters != nullptr && mParameters[0].load(std::memory_order_relaxed) >= 0.5;
  mImpl->bank.SetSlimmableSize(lite ? 0.0 : 1.0);
}

void NamModelProcessor::Reset()
{
  mImpl->bank.Reset();
}

int NamModelProcessor::LatencySamples() const
{
  return mImpl->bank.Latency();
}

void NamModelProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  mImpl->bank.Process(mLayout, context, inputs, outputs);
}

bool NamModelProcessor::LoadModel(const std::string& path, std::string& error)
{
  return mImpl->bank.LoadModel(path, error);
}

void NamModelProcessor::ClearModel()
{
  mImpl->bank.ClearModel();
}

bool NamModelProcessor::HasModel() const
{
  return mImpl->bank.HasModel();
}

bool NamModelProcessor::IsSlimmable() const
{
  return mImpl->bank.IsSlimmable();
}

void NamModelProcessor::SetSlimmableSize(double size)
{
  mImpl->bank.SetSlimmableSize(size);
}

// ---- NamLoaderProcessor ----

class NamLoaderProcessor::Impl
{
public:
  NamModelBank bank;
};

NamLoaderProcessor::NamLoaderProcessor() : mImpl(std::make_unique<Impl>()) {}

NamLoaderProcessor::~NamLoaderProcessor() = default;

std::string_view NamLoaderProcessor::TypeId() const
{
  return "nam_loader";
}

int NamLoaderProcessor::NumInputPorts() const
{
  return 1;
}

int NamLoaderProcessor::NumOutputPorts() const
{
  return 1;
}

ChannelLayout NamLoaderProcessor::InputLayout(int /*port*/) const
{
  return mLayout;
}

ChannelLayout NamLoaderProcessor::OutputLayout(int /*port*/) const
{
  return mLayout;
}

void NamLoaderProcessor::SetChannelLayout(ChannelLayout layout)
{
  mLayout = layout;
}

bool NamLoaderProcessor::HasFileSlot(std::string_view slot) const
{
  return slot == "file";
}

std::vector<ParameterDesc> NamLoaderProcessor::GetParameterDescs() const
{
  return NamModelParameterDescs();
}

void NamLoaderProcessor::SetParameterValues(const std::atomic<double>* values)
{
  mParameters = values;
}

void NamLoaderProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->bank.Prepare(setup, mLayout);

  const bool lite =
    mParameters != nullptr && mParameters[0].load(std::memory_order_relaxed) >= 0.5;
  mImpl->bank.SetSlimmableSize(lite ? 0.0 : 1.0);
}

void NamLoaderProcessor::Reset()
{
  mImpl->bank.Reset();
}

int NamLoaderProcessor::LatencySamples() const
{
  return mImpl->bank.Latency();
}

void NamLoaderProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                 AudioBlock* const* outputs)
{
  mImpl->bank.Process(mLayout, context, inputs, outputs);
}

bool NamLoaderProcessor::LoadModel(const std::string& path, std::string& error)
{
  return mImpl->bank.LoadModel(path, error);
}

bool NamLoaderProcessor::LoadModelFromMemory(const unsigned char* data, std::size_t size,
                                             std::string& error)
{
  return mImpl->bank.LoadModelFromMemory(data, size, error);
}

void NamLoaderProcessor::ClearModel()
{
  mImpl->bank.ClearModel();
}

bool NamLoaderProcessor::HasModel() const
{
  return mImpl->bank.HasModel();
}

bool NamLoaderProcessor::IsSlimmable() const
{
  return mImpl->bank.IsSlimmable();
}

void NamLoaderProcessor::SetSlimmableSize(double size)
{
  mImpl->bank.SetSlimmableSize(size);
}

// ---- IrProcessor ----

class IrProcessor::Impl
{
public:
  IrBank bank;
};

IrProcessor::IrProcessor() : mImpl(std::make_unique<Impl>()) {}

IrProcessor::~IrProcessor() = default;

std::string_view IrProcessor::TypeId() const
{
  return "ir";
}

int IrProcessor::NumInputPorts() const
{
  return 1;
}

int IrProcessor::NumOutputPorts() const
{
  return 1;
}

ChannelLayout IrProcessor::InputLayout(int /*port*/) const
{
  return mLayout;
}

ChannelLayout IrProcessor::OutputLayoutForInput(int /*port*/, ChannelLayout inputLayout) const
{
  return ChannelCount(inputLayout) > 1 || mImpl->bank.IsStereoFile() ? ChannelLayout::Stereo
                                                                    : ChannelLayout::Mono;
}

ChannelLayout IrProcessor::OutputLayout(int port) const
{
  return OutputLayoutForInput(port, mLayout);
}

void IrProcessor::SetChannelLayout(ChannelLayout layout)
{
  mLayout = layout;
}

void IrProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->bank.Prepare(setup, mLayout);
}

void IrProcessor::Reset()
{
  mImpl->bank.Reset();
}

int IrProcessor::LatencySamples() const
{
  return mImpl->bank.Latency();
}

double IrProcessor::TailSeconds() const
{
  return mImpl->bank.TailSeconds();
}

void IrProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                          AudioBlock* const* outputs)
{
  mImpl->bank.Process(mLayout, context, inputs, outputs);
}

bool IrProcessor::LoadIR(const std::string& path, std::string& error)
{
  return mImpl->bank.LoadIR(path, error);
}

void IrProcessor::ClearIR()
{
  mImpl->bank.ClearIR();
}

bool IrProcessor::HasIR() const
{
  return mImpl->bank.HasIR();
}

// ---- IrLoaderProcessor ----

class IrLoaderProcessor::Impl
{
public:
  IrBank bank;
};

IrLoaderProcessor::IrLoaderProcessor() : mImpl(std::make_unique<Impl>()) {}

IrLoaderProcessor::~IrLoaderProcessor() = default;

std::string_view IrLoaderProcessor::TypeId() const
{
  return "ir_loader";
}

int IrLoaderProcessor::NumInputPorts() const
{
  return 1;
}

int IrLoaderProcessor::NumOutputPorts() const
{
  return 1;
}

ChannelLayout IrLoaderProcessor::InputLayout(int /*port*/) const
{
  return mLayout;
}

ChannelLayout IrLoaderProcessor::OutputLayoutForInput(int /*port*/, ChannelLayout inputLayout) const
{
  return ChannelCount(inputLayout) > 1 || mImpl->bank.IsStereoFile() ? ChannelLayout::Stereo
                                                                    : ChannelLayout::Mono;
}

ChannelLayout IrLoaderProcessor::OutputLayout(int port) const
{
  return OutputLayoutForInput(port, mLayout);
}

void IrLoaderProcessor::SetChannelLayout(ChannelLayout layout)
{
  mLayout = layout;
}

bool IrLoaderProcessor::HasFileSlot(std::string_view slot) const
{
  return slot == "file";
}

void IrLoaderProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->bank.Prepare(setup, mLayout);
}

void IrLoaderProcessor::Reset()
{
  mImpl->bank.Reset();
}

int IrLoaderProcessor::LatencySamples() const
{
  return mImpl->bank.Latency();
}

double IrLoaderProcessor::TailSeconds() const
{
  return mImpl->bank.TailSeconds();
}

void IrLoaderProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  mImpl->bank.Process(mLayout, context, inputs, outputs);
}

bool IrLoaderProcessor::LoadIR(const std::string& path, std::string& error)
{
  return mImpl->bank.LoadIR(path, error);
}

bool IrLoaderProcessor::LoadIRFromMemory(const unsigned char* data, std::size_t size,
                                         std::string& error)
{
  return mImpl->bank.LoadIRFromMemory(data, size, error);
}

void IrLoaderProcessor::ClearIR()
{
  mImpl->bank.ClearIR();
}

bool IrLoaderProcessor::HasIR() const
{
  return mImpl->bank.HasIR();
}
} // namespace galah
