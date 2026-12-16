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
    if (!NeedToResample())
      return 0;

    return mResampler.GetLatency();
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
 * Shared NAM DSP handling for the model and IR nodes: explicit project setup,
 * chunked processing into a preallocated scratch buffer and output sanitation.
 */
class NamDspHolder
{
public:
  bool Load(const std::string& path, bool isModel, std::string& error)
  {
    // The DSP can only be configured with the project's setup, and there are
    // no defaults to fall back on.
    if (mSampleRate <= 0.0 || mMaxBlockSize <= 0)
    {
      assert(false && "Prepare() must run before loading a NAM DSP");
      error = "No audio setup";
      return false;
    }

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

      if (dsp->NumInputChannels() != 1 || dsp->NumOutputChannels() != 1)
        throw std::runtime_error(isModel ? "Only mono models are supported"
                                         : "Only mono IRs are supported");

      auto resampling = std::make_unique<ResamplingNam>(std::move(dsp), mSampleRate);
      resampling->Reset(mSampleRate, mMaxBlockSize);

      if (resampling->IsSlimmable())
        resampling->SetSlimmableSize(mSlimSize);

      mDsp = std::move(resampling);
      return true;
    }
    catch (const std::exception& exception)
    {
      error = exception.what();
      return false;
    }
  }

  void Clear() { mDsp.reset(); }

  bool HasDsp() const { return mDsp != nullptr; }

  void Configure(const ProcessSetup& setup)
  {
    mSampleRate = setup.sampleRate;
    mMaxBlockSize = setup.maxBlockSize;
    mScratch.assign(static_cast<std::size_t>(std::max(mMaxBlockSize, 0)), 0.0);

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

  void Process(Sample* buffer, int numFrames)
  {
    if (!mDsp || mMaxBlockSize <= 0)
      return;

    int offset = 0;

    while (offset < numFrames)
    {
      const int chunk = std::min(numFrames - offset, mMaxBlockSize);

      NAM_SAMPLE* inPtrs[1] = {buffer + offset};
      NAM_SAMPLE* outPtrs[1] = {mScratch.data()};
      mDsp->process(inPtrs, outPtrs, chunk);

      // A non-finite sample would poison every downstream recursive state.
      for (int index = 0; index < chunk; ++index)
      {
        if (!std::isfinite(mScratch[static_cast<std::size_t>(index)]))
          mScratch[static_cast<std::size_t>(index)] = 0.0;
      }

      std::copy(mScratch.begin(), mScratch.begin() + chunk, buffer + offset);
      offset += chunk;
    }
  }

private:
  std::unique_ptr<ResamplingNam> mDsp;
  double mSampleRate = 0.0;
  int mMaxBlockSize = 0;
  // Remembered so a model loaded later starts at the selected size.
  double mSlimSize = 1.0;
  std::vector<Sample> mScratch;
};

/** Runs one NAM-backed node: copy the input to the output, then process. */
template <typename Holder>
void ProcessNode(Holder& holder, const ProcessContext& context, AudioBlock* const* inputs,
                 AudioBlock* const* outputs)
{
  Sample* output = outputs[0]->Channel(0);
  std::copy(inputs[0]->Channel(0), inputs[0]->Channel(0) + context.numFrames, output);
  holder.Process(output, context.numFrames);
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

void NamModelProcessor::Prepare(const ProcessSetup& setup)
{
  mImpl->dsp.Configure(setup);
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
  return mImpl->dsp.Load(path, true, error);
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
  return "ir_convolution";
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
  return mImpl->dsp.Load(path, false, error);
}

void IrProcessor::ClearIR()
{
  mImpl->dsp.Clear();
}

bool IrProcessor::HasIR() const
{
  return mImpl->dsp.HasDsp();
}
} // namespace galah
