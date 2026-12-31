#include "galah/Reverb.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <vector>

#include "DspMath.h"

namespace galah
{
namespace
{
constexpr int kNumCombs = 4;
constexpr int kNumAllpasses = 2;

// Parameter order in the node's contiguous store range.
constexpr int kParamMode = 0;
constexpr int kParamReverb = 1;
constexpr int kParamDecay = 2;
constexpr int kParamDamping = 3;
constexpr int kParamPreDelay = 4;
constexpr int kParamLowCut = 5;

struct Comb
{
  std::vector<double> buf;
  int idx = 0;
  int size = 1;
  double filterstore = 0.0;
};

struct Allpass
{
  std::vector<double> buf;
  int idx = 0;
  int size = 1;
};
} // namespace

/** One channel's reverb state, ported from Dropbear Loader's BasicReverbEffect. */
struct ReverbProcessor::ChannelState
{
  void Prepare(double sampleRate)
  {
    mSampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    // Capacity for the longest mode (Hall), so switching modes never resizes.
    const int maxComb = std::max(8, static_cast<int>(mSampleRate * 0.0741) + 4);
    const int maxAp = std::max(8, static_cast<int>(mSampleRate * 0.0051) + 4);

    for (Comb& comb : mCombs)
      comb.buf.assign(static_cast<std::size_t>(maxComb), 0.0);

    for (Allpass& allpass : mAllpasses)
      allpass.buf.assign(static_cast<std::size_t>(maxAp), 0.0);

    mPreDelayCapacity = std::max(8, static_cast<int>(std::ceil(mSampleRate * 0.200)) + 2);
    mPreDelayRing.assign(static_cast<std::size_t>(mPreDelayCapacity), 0.0);
    mMode = -1;
    Reset();
  }

  void Reset()
  {
    for (Comb& comb : mCombs)
    {
      std::fill(comb.buf.begin(), comb.buf.end(), 0.0);
      comb.idx = 0;
      comb.filterstore = 0.0;
    }

    for (Allpass& allpass : mAllpasses)
    {
      std::fill(allpass.buf.begin(), allpass.buf.end(), 0.0);
      allpass.idx = 0;
    }

    std::fill(mPreDelayRing.begin(), mPreDelayRing.end(), 0.0);
    mPreDelayWrite = 0;
    mLowCutPrevInput = 0.0;
    mLowCutPrevOutput = 0.0;
  }

  void ApplyMode(int mode)
  {
    mMode = std::clamp(mode, 0, 4);
    const double sr = mSampleRate;
    int combSizes[kNumCombs];
    int apSizes[kNumAllpasses];
    std::array<double, kNumCombs> feedback{};
    double damping = 0.5;

    switch (static_cast<ReverbMode>(mMode))
    {
      case ReverbMode::Spring:
        combSizes[0] = static_cast<int>(sr * 0.0297);
        combSizes[1] = static_cast<int>(sr * 0.0371);
        combSizes[2] = static_cast<int>(sr * 0.0411);
        combSizes[3] = static_cast<int>(sr * 0.0437);
        apSizes[0] = static_cast<int>(sr * 0.0050);
        apSizes[1] = static_cast<int>(sr * 0.0017);
        feedback = {0.72, 0.74, 0.75, 0.76};
        damping = 0.75;
        break;
      case ReverbMode::Plate:
        combSizes[0] = static_cast<int>(sr * 0.0253);
        combSizes[1] = static_cast<int>(sr * 0.0319);
        combSizes[2] = static_cast<int>(sr * 0.0337);
        combSizes[3] = static_cast<int>(sr * 0.0389);
        apSizes[0] = static_cast<int>(sr * 0.0047);
        apSizes[1] = static_cast<int>(sr * 0.0015);
        feedback = {0.78, 0.80, 0.81, 0.82};
        damping = 0.55;
        break;
      case ReverbMode::Room:
        combSizes[0] = static_cast<int>(sr * 0.0173);
        combSizes[1] = static_cast<int>(sr * 0.0197);
        combSizes[2] = static_cast<int>(sr * 0.0231);
        combSizes[3] = static_cast<int>(sr * 0.0257);
        apSizes[0] = static_cast<int>(sr * 0.0031);
        apSizes[1] = static_cast<int>(sr * 0.0011);
        feedback = {0.66, 0.68, 0.70, 0.71};
        damping = 0.80;
        break;
      case ReverbMode::Chamber:
        combSizes[0] = static_cast<int>(sr * 0.0331);
        combSizes[1] = static_cast<int>(sr * 0.0401);
        combSizes[2] = static_cast<int>(sr * 0.0457);
        combSizes[3] = static_cast<int>(sr * 0.0503);
        apSizes[0] = static_cast<int>(sr * 0.0043);
        apSizes[1] = static_cast<int>(sr * 0.0017);
        feedback = {0.76, 0.78, 0.79, 0.80};
        damping = 0.55;
        break;
      case ReverbMode::Hall:
      default:
        combSizes[0] = static_cast<int>(sr * 0.0462);
        combSizes[1] = static_cast<int>(sr * 0.0580);
        combSizes[2] = static_cast<int>(sr * 0.0637);
        combSizes[3] = static_cast<int>(sr * 0.0741);
        apSizes[0] = static_cast<int>(sr * 0.0051);
        apSizes[1] = static_cast<int>(sr * 0.0019);
        feedback = {0.82, 0.84, 0.85, 0.86};
        damping = 0.35;
        break;
    }

    for (int c = 0; c < kNumCombs; ++c)
    {
      Comb& comb = mCombs[static_cast<std::size_t>(c)];

      if (comb.buf.empty())
        continue;

      comb.size = std::clamp(std::max(8, combSizes[c]), 8, static_cast<int>(comb.buf.size()));
      comb.idx = 0;
      comb.filterstore = 0.0;
      std::fill(comb.buf.begin(), comb.buf.begin() + comb.size, 0.0);
    }

    for (int a = 0; a < kNumAllpasses; ++a)
    {
      Allpass& allpass = mAllpasses[static_cast<std::size_t>(a)];

      if (allpass.buf.empty())
        continue;

      allpass.size = std::clamp(std::max(8, apSizes[a]), 8, static_cast<int>(allpass.buf.size()));
      allpass.idx = 0;
      std::fill(allpass.buf.begin(), allpass.buf.begin() + allpass.size, 0.0);
    }

    mBaseFeedback = feedback;
    mBaseDamping = damping;
  }

  void Process(Sample* buffer, int nFrames, int mode, double amount, double decayPercent,
               double dampingPercent, double preDelayMs, double lowCutHz)
  {
    if (mode != mMode)
      ApplyMode(mode);

    if (amount <= 0.0001)
      return;

    const double decayScale = std::clamp(decayPercent, 0.0, 100.0) / 50.0;
    std::array<double, kNumCombs> feedback{};

    for (int c = 0; c < kNumCombs; ++c)
      feedback[static_cast<std::size_t>(c)] =
        std::clamp(mBaseFeedback[static_cast<std::size_t>(c)] * decayScale, 0.0, 0.98);

    // 50% damping keeps the selected mode's built-in character.
    const double damping =
      std::clamp(mBaseDamping + (std::clamp(dampingPercent, 0.0, 100.0) - 50.0) * 0.01, 0.0,
                 0.98);

    const double preDelaySamples =
      std::clamp(preDelayMs, 0.0, 200.0) * 0.001 * mSampleRate;
    const bool usePreDelay = preDelaySamples > 0.0;
    const bool useLowCut = lowCutHz > 0.0;
    double lowCutCoeff = 0.0;

    if (useLowCut)
    {
      const double cutoff = std::clamp(lowCutHz, 1.0, 1000.0);
      lowCutCoeff = std::exp(-2.0 * 3.14159265358979323846 * cutoff / mSampleRate);
    }

    for (int i = 0; i < nFrames; ++i)
    {
      const double input = static_cast<double>(buffer[i]);
      double wetInput = input;

      if (usePreDelay)
      {
        mPreDelayRing[static_cast<std::size_t>(mPreDelayWrite)] = wetInput;
        double position = static_cast<double>(mPreDelayWrite) - preDelaySamples;

        while (position < 0.0)
          position += static_cast<double>(mPreDelayCapacity);

        while (position >= static_cast<double>(mPreDelayCapacity))
          position -= static_cast<double>(mPreDelayCapacity);

        const int base = static_cast<int>(position);
        const double fraction = position - static_cast<double>(base);
        const int next = (base + 1) % mPreDelayCapacity;
        wetInput = mPreDelayRing[static_cast<std::size_t>(base)] * (1.0 - fraction) +
                   mPreDelayRing[static_cast<std::size_t>(next)] * fraction;
        mPreDelayWrite = (mPreDelayWrite + 1) % mPreDelayCapacity;
      }

      if (useLowCut)
      {
        const double high = lowCutCoeff * (mLowCutPrevOutput + wetInput - mLowCutPrevInput);
        mLowCutPrevInput = wetInput;
        mLowCutPrevOutput = dspmath::SanitizeState(high);
        wetInput = mLowCutPrevOutput;
      }

      double out = 0.0;

      for (int c = 0; c < kNumCombs; ++c)
      {
        Comb& comb = mCombs[static_cast<std::size_t>(c)];
        const double y =
          dspmath::SanitizeState(comb.buf[static_cast<std::size_t>(comb.idx)]);
        comb.filterstore = dspmath::SanitizeState(y * (1.0 - damping) +
                                                   comb.filterstore * damping);
        comb.buf[static_cast<std::size_t>(comb.idx)] =
          dspmath::SanitizeState(wetInput + comb.filterstore *
                                             feedback[static_cast<std::size_t>(c)]);

        if (++comb.idx >= comb.size)
          comb.idx = 0;

        out += y;
      }

      out /= static_cast<double>(kNumCombs);

      for (Allpass& allpass : mAllpasses)
      {
        const double bufout =
          dspmath::SanitizeState(allpass.buf[static_cast<std::size_t>(allpass.idx)]);
        const double y = -out + bufout;
        allpass.buf[static_cast<std::size_t>(allpass.idx)] =
          dspmath::SanitizeState(out + bufout * 0.5);

        if (++allpass.idx >= allpass.size)
          allpass.idx = 0;

        out = y;
      }

      buffer[i] = static_cast<Sample>(input + out * amount);
    }
  }

  double mSampleRate = 48000.0;
  int mMode = -1;
  double mBaseDamping = 0.5;
  std::array<double, kNumCombs> mBaseFeedback = {0.8, 0.8, 0.8, 0.8};
  std::array<Comb, kNumCombs> mCombs;
  std::array<Allpass, kNumAllpasses> mAllpasses;
  std::vector<double> mPreDelayRing;
  int mPreDelayCapacity = 0;
  int mPreDelayWrite = 0;
  double mLowCutPrevInput = 0.0;
  double mLowCutPrevOutput = 0.0;
};

ReverbProcessor::ReverbProcessor(ChannelLayout layout) : mLayout(layout) {}

ReverbProcessor::~ReverbProcessor() = default;

std::vector<ParameterDesc> ReverbProcessor::GetParameterDescs() const
{
  ParameterDesc mode;
  mode.id = "mode";
  mode.name = "Mode";
  mode.description = "The reverb character: Spring, Hall, Plate, Room or Chamber.";
  mode.minValue = 0.0;
  mode.maxValue = static_cast<double>(ReverbMode::Chamber);
  mode.defaultValue = static_cast<double>(ReverbMode::Hall);
  mode.flags = ParameterFlags::Stepped;
  mode.valueLabels = {"Spring", "Hall", "Plate", "Room", "Chamber"};

  ParameterDesc reverb;
  reverb.id = "reverb";
  reverb.name = "Reverb";
  reverb.description = "How much of the reverb is added on top of the dry signal.";
  reverb.minValue = 0.0;
  reverb.maxValue = 100.0;
  reverb.defaultValue = 35.0;
  reverb.unit = "%";

  ParameterDesc decay;
  decay.id = "decay";
  decay.name = "Decay";
  decay.description =
    "How long the reverb tail rings compared with the mode's built-in character. 50% keeps "
    "the mode default; lower shortens the tail, higher lengthens it.";
  decay.minValue = 0.0;
  decay.maxValue = 100.0;
  decay.defaultValue = 50.0;
  decay.unit = "%";

  ParameterDesc damping;
  damping.id = "damping";
  damping.name = "Damping";
  damping.description =
    "How quickly high frequencies fade in the tail. 50% keeps the mode default; lower is "
    "brighter, higher is darker.";
  damping.minValue = 0.0;
  damping.maxValue = 100.0;
  damping.defaultValue = 50.0;
  damping.unit = "%";

  ParameterDesc preDelay;
  preDelay.id = "pre_delay";
  preDelay.name = "Pre-Delay";
  preDelay.description =
    "A short gap in milliseconds before the reverb starts, separating the dry signal from "
    "the tail.";
  preDelay.minValue = 0.0;
  preDelay.maxValue = 200.0;
  preDelay.defaultValue = 0.0;
  preDelay.unit = "ms";

  ParameterDesc lowCut;
  lowCut.id = "low_cut";
  lowCut.name = "Low Cut";
  lowCut.description =
    "Removes low frequencies from the reverb input before the tail is built. 0 leaves the "
    "low end untouched.";
  lowCut.minValue = 0.0;
  lowCut.maxValue = 1000.0;
  lowCut.defaultValue = 0.0;
  lowCut.unit = "Hz";

  return {mode, reverb, decay, damping, preDelay, lowCut};
}

void ReverbProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "ReverbProcessor needs a sample rate from the project");
  mSampleRate = setup.sampleRate;
  mChannels.assign(static_cast<std::size_t>(ChannelCount(mLayout)), ChannelState{});

  for (ChannelState& channel : mChannels)
    channel.Prepare(mSampleRate);
}

void ReverbProcessor::Reset()
{
  for (ChannelState& channel : mChannels)
    channel.Reset();
}

double ReverbProcessor::TailSeconds() const
{
  // Conservative -60 dB decay of the longest, highest-feedback comb, plus the
  // wet pre-delay. Mirrors ApplyMode()'s per-mode table.
  static constexpr double kMaxCombSeconds[5] = {0.0437, 0.0741, 0.0389, 0.0257, 0.0503};
  static constexpr double kMaxFeedback[5] = {0.76, 0.86, 0.82, 0.71, 0.80};
  const int mode = mParameters != nullptr
                     ? std::clamp(static_cast<int>(std::lround(
                                    mParameters[kParamMode].load(std::memory_order_relaxed))),
                                  0, 4)
                     : static_cast<int>(ReverbMode::Hall);
  const double amount = mParameters != nullptr
                          ? mParameters[kParamReverb].load(std::memory_order_relaxed)
                          : 35.0;

  if (amount <= 0.0001)
    return 0.0;

  const double decay =
    mParameters != nullptr ? mParameters[kParamDecay].load(std::memory_order_relaxed) : 50.0;
  const double preDelay =
    mParameters != nullptr ? mParameters[kParamPreDelay].load(std::memory_order_relaxed) : 0.0;
  const double decayScale = std::clamp(decay, 0.0, 100.0) / 50.0;
  const double feedback =
    std::clamp(kMaxFeedback[mode] * decayScale, 0.0, 0.98);

  if (feedback <= 0.0)
    return 0.0;

  const double decaySeconds =
    kMaxCombSeconds[mode] * std::log(0.001) / std::log(feedback);

  if (!(decaySeconds > 0.0) || !std::isfinite(decaySeconds))
    return 0.0;

  return std::clamp(preDelay, 0.0, 200.0) * 0.001 + decaySeconds;
}

void ReverbProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                              AudioBlock* const* outputs)
{
  assert(mParameters != nullptr && "ReverbProcessor needs its parameter values");

  const int mode =
    std::clamp(static_cast<int>(std::lround(mParameters[kParamMode].load(std::memory_order_relaxed))),
                0, static_cast<int>(ReverbMode::Chamber));
  const double amount =
    std::clamp(mParameters[kParamReverb].load(std::memory_order_relaxed) * 0.01, 0.0, 1.0);
  const double decay = mParameters[kParamDecay].load(std::memory_order_relaxed);
  const double damping = mParameters[kParamDamping].load(std::memory_order_relaxed);
  const double preDelay = mParameters[kParamPreDelay].load(std::memory_order_relaxed);
  const double lowCut = mParameters[kParamLowCut].load(std::memory_order_relaxed);

  const int channels = ChannelCount(mLayout);
  const int frames = context.numFrames;

  for (int channel = 0; channel < channels; ++channel)
  {
    Sample* output = outputs[0]->Channel(channel);
    const Sample* input = inputs[0]->Channel(channel);
    std::copy(input, input + frames, output);
    mChannels[static_cast<std::size_t>(channel)].Process(output, frames, mode, amount, decay,
                                                         damping, preDelay, lowCut);
  }
}
} // namespace galah
