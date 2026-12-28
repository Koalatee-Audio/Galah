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

/** Resampling wrapper around a NAM model or a WAV impulse response. */
class ResamplingNam final : public nam::DSP
{
public:
  ResamplingNam(std::unique_ptr<nam::DSP> encapsulated, double expectedSampleRate)
  : nam::DSP(encapsulated->NumInputChannels(), encapsulated->NumOutputChannels(), expectedSampleRate)
  , mEncapsulated(std::move(encapsulated))
  , mStereoOutput(mEncapsulated->NumOutputChannels() > 1)
  , mSupportsArbitrarySampleRate(mEncapsulated->SupportsArbitrarySampleRate())
  , mMonoResampler(GetNamSampleRate(mEncapsulated, expectedSampleRate))
  , mStereoResampler(GetNamSampleRate(mEncapsulated, expectedSampleRate))
  {
    mMonoBlockProcessFunc = [this](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames)
    { mEncapsulated->process(input, output, numFrames); };

    // A stereo WAV IR is a mono-to-stereo DSP: one input feeds two filters.
    // The resampling container needs matching input/output counts, so feed
    // its spare input a duplicate and give the DSP only the real mono pointer.
    mStereoBlockProcessFunc = [this](NAM_SAMPLE** input, NAM_SAMPLE** output, int numFrames)
    {
      NAM_SAMPLE* monoInput[1] = {input[0]};
      mEncapsulated->process(monoInput, output, numFrames);
    };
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
    {
      if (mStereoOutput)
      {
        NAM_SAMPLE* monoInput[1] = {input[0]};
        mEncapsulated->process(monoInput, output, numFrames);
      }
      else
      {
        mEncapsulated->process(input, output, numFrames);
      }
    }
    else if (mStereoOutput)
    {
      mStereoResampler.ProcessBlock(input, output, numFrames, mStereoBlockProcessFunc);
    }
    else
    {
      mMonoResampler.ProcessBlock(input, output, numFrames, mMonoBlockProcessFunc);
    }
  }

  int GetLatency() const
  {
    if (!NeedToResample())
      return 0;

    return mStereoOutput ? mStereoResampler.GetLatency() : mMonoResampler.GetLatency();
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
      if (mStereoOutput)
        mStereoResampler.Reset(sampleRate, maxBlockSize);
      else
        mMonoResampler.Reset(sampleRate, maxBlockSize);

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
  bool mStereoOutput = false;
  const bool mSupportsArbitrarySampleRate;
  dsp::ResamplingContainer<NAM_SAMPLE, 1, 12> mMonoResampler;
  dsp::ResamplingContainer<NAM_SAMPLE, 2, 12> mStereoResampler;
  int mMaxExternalBlockSize = 0;
  std::function<void(NAM_SAMPLE**, NAM_SAMPLE**, int)> mMonoBlockProcessFunc;
  std::function<void(NAM_SAMPLE**, NAM_SAMPLE**, int)> mStereoBlockProcessFunc;
};

/**
 * Shared NAM DSP handling for the model and IR nodes: explicit project setup,
 * chunked processing into a preallocated scratch buffer and output sanitation.
 */
class NamDspHolder
{
public:
  /** What the loaded DSP is expected to be. */
  enum class DspKind
  {
    MonoModel,
    MonoIr,
    StereoIr,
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

      if (dsp == nullptr)
        throw std::runtime_error("DSP could not be created");

      const int expectedOutputs = kind == DspKind::StereoIr ? 2 : 1;

      if (dsp->NumInputChannels() != 1 || dsp->NumOutputChannels() != expectedOutputs)
      {
        throw std::runtime_error(kind == DspKind::MonoModel ? "Only mono models are supported"
                                 : kind == DspKind::MonoIr   ? "Only mono IRs are supported"
                                                             : "Only mono-to-stereo IRs are supported");
      }

      mPendingDsp = std::move(dsp);

      // With a setup already provided the DSP is usable right away; otherwise
      // Configure() activates it on the next Prepare().
      if (mSampleRate > 0.0 && mMaxBlockSize > 0)
        ActivatePending();

      return true;
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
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
    // Two channel halves: the second is only used by stereo IRs.
    mScratch.assign(static_cast<std::size_t>(2 * std::max(mMaxBlockSize, 0)), 0.0);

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

  /**
   * Runs the loaded DSP on one mono input, writing one or two output channels.
   * With no DSP loaded the input is copied to every requested output.
   */
  void Process(const Sample* input, Sample* outputLeft, Sample* outputRight, int numFrames)
  {
    if (mMaxBlockSize <= 0)
      return;

    int offset = 0;

    while (offset < numFrames)
    {
      const int chunk = std::min(numFrames - offset, mMaxBlockSize);

      if (!mDsp)
      {
        std::copy(input + offset, input + offset + chunk, outputLeft + offset);

        if (outputRight != nullptr)
          std::copy(input + offset, input + offset + chunk, outputRight + offset);

        offset += chunk;
        continue;
      }

      NAM_SAMPLE* inPtrs[2] = {const_cast<Sample*>(input) + offset, const_cast<Sample*>(input) + offset};
      NAM_SAMPLE* outPtrs[2] = {mScratch.data(), mScratch.data() + mMaxBlockSize};
      mDsp->process(inPtrs, outPtrs, chunk);

      Sample* left = mScratch.data();
      Sample* right = mScratch.data() + mMaxBlockSize;

      // A non-finite sample would poison every downstream recursive state.
      for (int index = 0; index < chunk; ++index)
      {
        if (!std::isfinite(left[index]))
          left[index] = 0.0;

        if (outputRight != nullptr && !std::isfinite(right[index]))
          right[index] = 0.0;
      }

      std::copy(left, left + chunk, outputLeft + offset);

      if (outputRight != nullptr)
        std::copy(right, right + chunk, outputRight + offset);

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

/** Runs one mono NAM-backed node: the holder writes the output channel. */
template <typename Holder>
void ProcessNode(Holder& holder, const ProcessContext& context, AudioBlock* const* inputs,
                 AudioBlock* const* outputs)
{
  holder.Process(inputs[0]->Channel(0), outputs[0]->Channel(0), nullptr, context.numFrames);
}
} // namespace

// ---- NamModelProcessor ----

class NamModelProcessor::Impl
{
public:
  NamDspHolder dsp;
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
  return ChannelLayout::Mono;
}

ChannelLayout NamModelProcessor::OutputLayout(int /*port*/) const
{
  return ChannelLayout::Mono;
}

std::vector<ParameterDesc> NamModelProcessor::GetParameterDescs() const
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

void NamModelProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->dsp.Configure(setup);

  const bool lite =
    mParameters != nullptr && mParameters[0].load(std::memory_order_relaxed) >= 0.5;
  mImpl->dsp.SetSlimmableSize(lite ? 0.0 : 1.0);
}

void NamModelProcessor::Reset()
{
  mImpl->dsp.Reset();
}

int NamModelProcessor::LatencySamples() const
{
  return mImpl->dsp.Latency();
}

void NamModelProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  ProcessNode(mImpl->dsp, context, inputs, outputs);
}

bool NamModelProcessor::LoadModel(const std::string& path, std::string& error)
{
  return mImpl->dsp.Load(path, NamDspHolder::DspKind::MonoModel, error);
}

void NamModelProcessor::ClearModel()
{
  mImpl->dsp.Clear();
}

bool NamModelProcessor::HasModel() const
{
  return mImpl->dsp.HasDsp();
}

bool NamModelProcessor::IsSlimmable() const
{
  return mImpl->dsp.IsSlimmable();
}

void NamModelProcessor::SetSlimmableSize(double size)
{
  mImpl->dsp.SetSlimmableSize(size);
}

// ---- NamLoaderProcessor ----

namespace
{
template <typename Node>
void ProcessLoaderChannels(Node& first, Node& second, ChannelLayout layout,
                           const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  if (inputs[0] == nullptr || outputs[0] == nullptr)
    return;

  const int channels = std::min(ChannelCount(layout),
                                std::min(inputs[0]->numChannels, outputs[0]->numChannels));

  for (int channel = 0; channel < channels; ++channel)
  {
    Sample* inputChannel[1] = {inputs[0]->Channel(channel)};
    Sample* outputChannel[1] = {outputs[0]->Channel(channel)};
    AudioBlock inputBlock{inputChannel, 1, context.numFrames};
    AudioBlock outputBlock{outputChannel, 1, context.numFrames};
    AudioBlock* nodeInputs[1] = {&inputBlock};
    AudioBlock* nodeOutputs[1] = {&outputBlock};
    (channel == 0 ? first : second).Process(context, nodeInputs, nodeOutputs);
  }
}
} // namespace

class NamLoaderProcessor::Impl
{
public:
  NamModelProcessor first;
  NamModelProcessor second;
  std::string path;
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
  return mImpl->first.GetParameterDescs();
}

void NamLoaderProcessor::SetParameterValues(const std::atomic<double>* values)
{
  mImpl->first.SetParameterValues(values);
  mImpl->second.SetParameterValues(values);
}

void NamLoaderProcessor::Prepare(const ProcessSetup& setup)
{
  // Stereo runs one model instance per channel; load the second instance
  // lazily here so a mono node never pays for two copies of the model.
  if (ChannelCount(mLayout) > 1 && !mImpl->path.empty() && !mImpl->second.HasModel())
  {
    std::string error;
    mImpl->second.LoadModel(mImpl->path, error);
  }

  mImpl->first.Prepare(setup);
  mImpl->second.Prepare(setup);
}

void NamLoaderProcessor::Reset()
{
  mImpl->first.Reset();
  mImpl->second.Reset();
}

int NamLoaderProcessor::LatencySamples() const
{
  return mImpl->first.LatencySamples();
}

void NamLoaderProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                 AudioBlock* const* outputs)
{
  ProcessLoaderChannels(mImpl->first, mImpl->second, mLayout, context, inputs, outputs);
}

bool NamLoaderProcessor::LoadModel(const std::string& path, std::string& error)
{
  mImpl->path = path;
  mImpl->second.ClearModel();
  const bool loaded = mImpl->first.LoadModel(path, error);

  if (!loaded)
    mImpl->path.clear();

  return loaded;
}

void NamLoaderProcessor::ClearModel()
{
  mImpl->path.clear();
  mImpl->first.ClearModel();
  mImpl->second.ClearModel();
}

bool NamLoaderProcessor::HasModel() const
{
  return mImpl->first.HasModel();
}

bool NamLoaderProcessor::IsSlimmable() const
{
  return mImpl->first.IsSlimmable();
}

void NamLoaderProcessor::SetSlimmableSize(double size)
{
  mImpl->first.SetSlimmableSize(size);
  mImpl->second.SetSlimmableSize(size);
}

// ---- IrProcessor ----

class IrProcessor::Impl
{
public:
  NamDspHolder dsp;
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
  return ChannelLayout::Mono;
}

ChannelLayout IrProcessor::OutputLayout(int /*port*/) const
{
  return ChannelLayout::Mono;
}

void IrProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->dsp.Configure(setup);
}

void IrProcessor::Reset()
{
  mImpl->dsp.Reset();
}

int IrProcessor::LatencySamples() const
{
  return mImpl->dsp.Latency();
}

void IrProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                          AudioBlock* const* outputs)
{
  ProcessNode(mImpl->dsp, context, inputs, outputs);
}

bool IrProcessor::LoadIR(const std::string& path, std::string& error)
{
  return mImpl->dsp.Load(path, NamDspHolder::DspKind::MonoIr, error);
}

void IrProcessor::ClearIR()
{
  mImpl->dsp.Clear();
}

bool IrProcessor::HasIR() const
{
  return mImpl->dsp.HasDsp();
}

// ---- IrLoaderProcessor ----

class IrLoaderProcessor::Impl
{
public:
  IrProcessor first;
  IrProcessor second;
  std::string path;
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

ChannelLayout IrLoaderProcessor::OutputLayout(int /*port*/) const
{
  return mLayout;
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
  if (ChannelCount(mLayout) > 1 && !mImpl->path.empty() && !mImpl->second.HasIR())
  {
    std::string error;
    mImpl->second.LoadIR(mImpl->path, error);
  }

  mImpl->first.Prepare(setup);
  mImpl->second.Prepare(setup);
}

void IrLoaderProcessor::Reset()
{
  mImpl->first.Reset();
  mImpl->second.Reset();
}

int IrLoaderProcessor::LatencySamples() const
{
  return mImpl->first.LatencySamples();
}

void IrLoaderProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  ProcessLoaderChannels(mImpl->first, mImpl->second, mLayout, context, inputs, outputs);
}

bool IrLoaderProcessor::LoadIR(const std::string& path, std::string& error)
{
  mImpl->path = path;
  mImpl->second.ClearIR();
  const bool loaded = mImpl->first.LoadIR(path, error);

  if (!loaded)
    mImpl->path.clear();

  return loaded;
}

void IrLoaderProcessor::ClearIR()
{
  mImpl->path.clear();
  mImpl->first.ClearIR();
  mImpl->second.ClearIR();
}

bool IrLoaderProcessor::HasIR() const
{
  return mImpl->first.HasIR();
}

// ---- StereoIrProcessor ----

class StereoIrProcessor::Impl
{
public:
  NamDspHolder dsp;
};

StereoIrProcessor::StereoIrProcessor() : mImpl(std::make_unique<Impl>()) {}

StereoIrProcessor::~StereoIrProcessor() = default;

std::string_view StereoIrProcessor::TypeId() const
{
  return "ir_stereo";
}

int StereoIrProcessor::NumInputPorts() const
{
  return 1;
}

int StereoIrProcessor::NumOutputPorts() const
{
  return 2;
}

ChannelLayout StereoIrProcessor::InputLayout(int /*port*/) const
{
  return ChannelLayout::Mono;
}

ChannelLayout StereoIrProcessor::OutputLayout(int /*port*/) const
{
  return ChannelLayout::Mono;
}

void StereoIrProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->dsp.Configure(setup);
}

void StereoIrProcessor::Reset()
{
  mImpl->dsp.Reset();
}

int StereoIrProcessor::LatencySamples() const
{
  return mImpl->dsp.Latency();
}

void StereoIrProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                AudioBlock* const* outputs)
{
  mImpl->dsp.Process(inputs[0]->Channel(0), outputs[0]->Channel(0), outputs[1]->Channel(0),
                     context.numFrames);
}

bool StereoIrProcessor::LoadIR(const std::string& path, std::string& error)
{
  return mImpl->dsp.Load(path, NamDspHolder::DspKind::StereoIr, error);
}

void StereoIrProcessor::ClearIR()
{
  mImpl->dsp.Clear();
}

bool StereoIrProcessor::HasIR() const
{
  return mImpl->dsp.HasDsp();
}
} // namespace galah
