#include "galah/Compressor.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <vector>

#include "DspMath.h"

namespace galah
{
namespace
{
constexpr double kDefaultAttackMs = 3.0;
constexpr double kDefaultReleaseMs = 600.0;
constexpr double kDefaultRatio = 4.0;
constexpr double kDefaultAmountPercent = 60.0;
constexpr double kDefaultMixPercent = 100.0;

// Detection and coupled-control constants (shared with Dropbear Loader's
// BandCompressor so the two implementations agree).
constexpr double kRmsWindowMs = 10.0;
constexpr double kParamSmoothMs = 20.0;
constexpr double kKneeDb = 6.0;
constexpr double kThresholdMaxDb = -6.0;
constexpr double kThresholdMinDb = -36.0;
constexpr double kReferenceDb = -18.0;
constexpr double kMaxMakeupDb = 18.0;
constexpr double kMaxWetGainDb = 36.0;
constexpr double kMinDb = -120.0;
constexpr double kEpsilon = 1e-9;

// Parameter order in the node's contiguous store range.
constexpr int kParamAmount = 0;
constexpr int kParamAttack = 1;
constexpr int kParamRelease = 2;
constexpr int kParamRatio = 3;
constexpr int kParamMix = 4;

ParameterDesc MakeDesc(const char* id, const char* name, const char* description, double minValue,
                       double maxValue, double defaultValue, const char* unit)
{
  ParameterDesc desc;
  desc.id = id;
  desc.name = name;
  desc.description = description;
  desc.minValue = minValue;
  desc.maxValue = maxValue;
  desc.defaultValue = defaultValue;
  desc.unit = unit;
  return desc;
}

double GainReductionDb(double levelDb, double thresholdDb, double ratio)
{
  const double over = levelDb - thresholdDb;
  const double slope = 1.0 - 1.0 / ratio;
  const double halfKnee = 0.5 * kKneeDb;

  if (2.0 * over <= -kKneeDb)
    return 0.0;

  if (2.0 * over >= kKneeDb)
    return slope * over;

  const double x = over + halfKnee;
  return slope * x * x / (2.0 * kKneeDb);
}
} // namespace

/** One channel's compressor state, ported from Dropbear Loader's BandCompressor. */
struct CompressorProcessor::ChannelState
{
  void Reset(double sampleRate)
  {
    mSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    mRmsCoeff = dspmath::ExpCoeff(kRmsWindowMs, mSampleRate);
    mParamCoeff = dspmath::ExpCoeff(kParamSmoothMs, mSampleRate);
    mAttackCoeff = dspmath::ExpCoeff(kDefaultAttackMs, mSampleRate);
    mReleaseCoeff = dspmath::ExpCoeff(kDefaultReleaseMs, mSampleRate);

    mTargetAttackMs = kDefaultAttackMs;
    mTargetReleaseMs = kDefaultReleaseMs;
    mTargetRatio = 1.0;
    mTargetAmount = 0.0;
    mTargetMix = 1.0;

    mSquared = 0.0;
    mDetectedDb = kReferenceDb;
    mAmount = 0.0;
    mRatio = 1.0;
    mMix = 1.0;
    mLastGainReductionDb = 0.0;
  }

  void SetParams(double attackMs, double releaseMs, double ratio, double amount, double mix)
  {
    mTargetAttackMs = std::clamp(attackMs, 0.1, 200.0);
    mTargetReleaseMs = std::clamp(releaseMs, 5.0, 4000.0);
    mTargetRatio = std::clamp(ratio, 1.0, 20.0);
    mTargetAmount = std::clamp(amount, 0.0, 1.0);
    mTargetMix = std::clamp(mix, 0.0, 1.0);

    mAttackCoeff = dspmath::ExpCoeff(mTargetAttackMs, mSampleRate);
    mReleaseCoeff = dspmath::ExpCoeff(mTargetReleaseMs, mSampleRate);
  }

  void Process(Sample* buffer, int nFrames)
  {
    if (buffer == nullptr || nFrames <= 0)
      return;

    const double targetAmount = mTargetAmount;
    const double targetRatio = mTargetRatio;
    const double targetMix = mTargetMix;

    // Fully released: keep the detector cleared and do no work at all.
    if (targetAmount <= 0.0 && mAmount <= 1e-6)
    {
      mSquared = 0.0;
      mDetectedDb = kReferenceDb;
      mRatio = 1.0;
      mMix = 1.0;
      mLastGainReductionDb = 0.0;
      return;
    }

    for (int i = 0; i < nFrames; ++i)
    {
      mAmount += (targetAmount - mAmount) * mParamCoeff;
      mRatio += (targetRatio - mRatio) * mParamCoeff;
      mMix += (targetMix - mMix) * mParamCoeff;

      if (std::abs(targetAmount - mAmount) < 1e-6)
        mAmount = targetAmount;

      if (std::abs(targetRatio - mRatio) < 1e-6)
        mRatio = targetRatio;

      if (std::abs(targetMix - mMix) < 1e-6)
        mMix = targetMix;

      const double x = static_cast<double>(buffer[i]);
      mSquared += (x * x - mSquared) * mRmsCoeff;

      const double rms = std::sqrt(std::max(0.0, mSquared));
      const double levelDb = std::max(kMinDb, 20.0 * std::log10(rms + kEpsilon));
      const double coeff = levelDb > mDetectedDb ? mAttackCoeff : mReleaseCoeff;
      mDetectedDb += (levelDb - mDetectedDb) * coeff;

      const double thresholdDb = kThresholdMaxDb + (kThresholdMinDb - kThresholdMaxDb) * mAmount;
      const double ratio = std::max(1.0, mRatio);
      const double grDb = GainReductionDb(mDetectedDb, thresholdDb, ratio);
      const double makeupDb =
        std::clamp(GainReductionDb(kReferenceDb, thresholdDb, ratio), 0.0, kMaxMakeupDb);

      const double wetGain = dspmath::DbToAmpClamped(makeupDb - grDb, kMinDb, kMaxWetGainDb);
      const double wet = x * wetGain;
      buffer[i] = static_cast<Sample>((1.0 - mMix) * x + mMix * wet);
      mLastGainReductionDb = grDb * mMix;
    }
  }

  double mSampleRate = 48000.0;
  double mRmsCoeff = 0.0;
  double mParamCoeff = 0.0;
  double mAttackCoeff = 0.0;
  double mReleaseCoeff = 0.0;
  double mTargetAttackMs = kDefaultAttackMs;
  double mTargetReleaseMs = kDefaultReleaseMs;
  double mTargetRatio = 1.0;
  double mTargetAmount = 0.0;
  double mTargetMix = 1.0;
  double mSquared = 0.0;
  double mDetectedDb = kReferenceDb;
  double mAmount = 0.0;
  double mRatio = 1.0;
  double mMix = 1.0;
  double mLastGainReductionDb = 0.0;
};

CompressorProcessor::CompressorProcessor(ChannelLayout layout) : mLayout(layout) {}

CompressorProcessor::~CompressorProcessor() = default;

std::vector<ParameterDesc> CompressorProcessor::GetParameterDescs() const
{
  return {
    MakeDesc("amount", "Amount",
              "How hard the compressor works: more lowers the threshold and raises makeup together.",
              0.0, 100.0, kDefaultAmountPercent, "%"),
    MakeDesc("attack", "Attack", "How fast the gain reduction starts when the signal gets louder.",
              0.1, 100.0, kDefaultAttackMs, "ms"),
    MakeDesc("release", "Release", "How fast the gain returns after the signal gets quieter.",
              10.0, 2000.0, kDefaultReleaseMs, "ms"),
    MakeDesc("ratio", "Ratio",
              "How strongly peaks above the threshold are reduced; higher is more squash.",
              1.0, 20.0, kDefaultRatio, ":1"),
    MakeDesc("mix", "Mix",
              "Blends between the untouched signal (0%) and the compressed signal (100%).", 0.0,
              100.0, kDefaultMixPercent, "%"),
    ParameterDesc{
      .id = "gain_reduction",
      .name = "Gain Reduction",
      .minValue = 0.0,
      .maxValue = 120.0,
      .defaultValue = 0.0,
      .unit = "dB",
      .flags = ParameterFlags::Output,
      .description =
        "Block-rate gain reduction on the loudest channel after Mix, in dB, for meters and "
        "control wires. Makeup gain is not included."},
  };
}

void CompressorProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "CompressorProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mChannels.assign(static_cast<std::size_t>(ChannelCount(mLayout)), ChannelState{});

  for (ChannelState& channel : mChannels)
    channel.Reset(setup.sampleRate);
}

void CompressorProcessor::Reset()
{
  for (ChannelState& channel : mChannels)
  {
    channel.mSquared = 0.0;
    channel.mDetectedDb = kReferenceDb;
    channel.mAmount = 0.0;
    channel.mRatio = 1.0;
    channel.mMix = 1.0;
    channel.mLastGainReductionDb = 0.0;
  }

  if (mOutputs != nullptr)
    mOutputs[5].store(0.0, std::memory_order_relaxed);
}

void CompressorProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "CompressorProcessor needs its parameter values");

  const double amount = mParameters[kParamAmount].load(std::memory_order_relaxed) * 0.01;
  const double attack = mParameters[kParamAttack].load(std::memory_order_relaxed);
  const double release = mParameters[kParamRelease].load(std::memory_order_relaxed);
  const double ratio = mParameters[kParamRatio].load(std::memory_order_relaxed);
  const double mix = mParameters[kParamMix].load(std::memory_order_relaxed) * 0.01;

  const int channels = ChannelCount(mLayout);
  const int frames = context.numFrames;

  double gainReductionDb = 0.0;

  for (int channel = 0; channel < channels; ++channel)
  {
    ChannelState& state = mChannels[static_cast<std::size_t>(channel)];
    state.SetParams(attack, release, ratio, amount, mix);
    Sample* output = outputs[0]->Channel(channel);
    const Sample* input = inputs[0]->Channel(channel);
    std::copy(input, input + frames, output);
    state.Process(output, frames);
    gainReductionDb = std::max(gainReductionDb, state.mLastGainReductionDb);
  }

  if (mOutputs != nullptr)
    mOutputs[5].store(std::isfinite(gainReductionDb) ? std::clamp(gainReductionDb, 0.0, 120.0)
                                                     : 0.0,
                      std::memory_order_relaxed);
}
} // namespace galah
