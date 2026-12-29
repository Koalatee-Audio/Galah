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
#include <filesystem>
#include <functional>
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
      return false;
    }

    // Stereo loads the second instance lazily in Prepare() (or immediately if
    // a setup is already known) so a mono node never pays for two copies of
    // the model.
    second.Clear();
    mPath = path;

    if (mPrepared && ChannelCount(mLayout) > 1)
    {
      std::string secondError;
      second.Load(mPath, NamDspHolder::DspKind::MonoModel, secondError);
    }

    return true;
  }

  void ClearModel()
  {
    mPath.clear();
    first.Clear();
    second.Clear();
  }

  bool HasModel() const { return first.HasDsp(); }

  void Prepare(const ProcessSetup& setup, ChannelLayout layout)
  {
    mPrepared = true;
    mLayout = layout;

    if (ChannelCount(layout) > 1 && !mPath.empty() && !second.HasDsp())
    {
      std::string error;
      second.Load(mPath, NamDspHolder::DspKind::MonoModel, error);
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
  ChannelLayout mLayout = ChannelLayout::Mono;
  bool mPrepared = false;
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

      mPath = path;
      mStereoFile = channels == 2;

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

  void ClearIR()
  {
    mPath.clear();
    mStereoFile = false;
    first.Clear();
    second.Clear();
  }

  bool HasIR() const { return first.HasDsp(); }

  bool IsStereoFile() const { return mStereoFile; }

  void Prepare(const ProcessSetup& setup, ChannelLayout layout)
  {
    mPrepared = true;
    mLayout = layout;

    // A mono IR file loaded for stereo input needs a second independent DSP.
    if (ChannelCount(layout) > 1 && !mStereoFile && !mPath.empty() && !second.HasDsp())
    {
      std::string error;
      second.Load(mPath, NamDspHolder::DspKind::MonoIr, error);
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
  NamDspHolder first;
  NamDspHolder second;
  std::string mPath;
  ChannelLayout mLayout = ChannelLayout::Mono;
  bool mPrepared = false;
  bool mStereoFile = false;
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

void IrLoaderProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  mImpl->bank.Process(mLayout, context, inputs, outputs);
}

bool IrLoaderProcessor::LoadIR(const std::string& path, std::string& error)
{
  return mImpl->bank.LoadIR(path, error);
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
