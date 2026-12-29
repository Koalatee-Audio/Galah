#include "galah/PitchShift.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <limits>

namespace galah
{
namespace
{
constexpr double kPi = 3.1415926535897932384626433832795;
constexpr int kPhaseVocoderOverlap = 8;
constexpr int64_t kPhaseVocoderOriginFactor = 4;
// Hann windows with synthesis hop N/8 sum to a constant 3 in squared overlap.
constexpr double kPhaseVocoderNormalization = 1.0 / 3.0;

double FiniteOr(double value, double fallback)
{
  return std::isfinite(value) ? value : fallback;
}
} // namespace

PitchShiftProcessor::PitchShiftProcessor(ChannelLayout layout) : mLayout(layout) {}

std::vector<ParameterDesc> PitchShiftProcessor::GetParameterDescs() const
{
  ParameterDesc semitones;
  semitones.id = "semitones";
  semitones.name = "Semitones";
  semitones.description =
    "Pitch shift in semitones: 12 is one octave up, -12 one octave down. Fractional values "
    "give fine detuning or bends.";
  semitones.minValue = -24.0;
  semitones.maxValue = 24.0;
  semitones.defaultValue = 0.0;
  semitones.unit = "st";

  ParameterDesc mix;
  mix.id = "mix";
  mix.name = "Mix";
  mix.description =
    "Dry/wet balance: 0 is the delayed dry signal, 1 is the pitch-shifted signal only. The "
    "dry path is delayed to match the shifter's latency.";
  mix.minValue = 0.0;
  mix.maxValue = 1.0;
  mix.defaultValue = 1.0;
  mix.unit = "%";
  mix.displayScale = 100.0;

  ParameterDesc method;
  method.id = "method";
  method.name = "Method";
  method.description =
    "Time Domain uses two crossfading read pointers with phase-aligned jump points for "
    "low-latency live playing; Phase Vocoder uses an STFT time-stretch plus resampling for "
    "smoother sustained notes at higher latency.";
  method.minValue = 0.0;
  method.maxValue = 1.0;
  method.defaultValue = 0.0;
  method.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  method.valueLabels = {"Time Domain", "Phase Vocoder"};

  ParameterDesc quality;
  quality.id = "quality";
  quality.name = "Quality";
  quality.description =
    "Window or frame size. Fast uses the shortest latency and lowest CPU; Balanced is the "
    "default; High uses the longest window/frame for smoother results.";
  quality.minValue = 0.0;
  quality.maxValue = 2.0;
  quality.defaultValue = 1.0;
  quality.flags = ParameterFlags::Stepped | ParameterFlags::RequiresPrepare;
  quality.valueLabels = {"Fast", "Balanced", "High"};

  return {semitones, mix, method, quality};
}

void PitchShiftProcessor::Prepare(const ProcessSetup& setup)
{
  assert(setup.sampleRate > 0.0 && "PitchShiftProcessor needs a sample rate from the project");
  assert(setup.maxBlockSize > 0 && "PitchShiftProcessor needs a block size from the project");

  const int methodIndex =
    mParameters != nullptr
      ? std::clamp(static_cast<int>(std::lround(FiniteOr(
                     mParameters[2].load(std::memory_order_relaxed), 0.0))),
                   0, 1)
      : 0;
  const int qualityIndex =
    mParameters != nullptr
      ? std::clamp(static_cast<int>(std::lround(FiniteOr(
                     mParameters[3].load(std::memory_order_relaxed), 1.0))),
                   0, 2)
      : 1;
  mMethod = static_cast<Method>(methodIndex);
  mQuality = static_cast<Quality>(qualityIndex);

  const int timeDomainWindows[3] = {256, 512, 1024};
  const int phaseVocoderFrames[3] = {1024, 2048, 4096};
  mFrameSize = mMethod == Method::TimeDomain ? timeDomainWindows[qualityIndex]
                                             : phaseVocoderFrames[qualityIndex];
  mSynthesisHop = mMethod == Method::PhaseVocoder ? mFrameSize / kPhaseVocoderOverlap : 0;
  mLatency = mFrameSize;
  mMaxBlockSize = std::max(1, setup.maxBlockSize);

  mWindow.clear();
  mFftCos.clear();
  mFftSin.clear();
  mFftReal.clear();
  mFftImag.clear();

  if (mMethod == Method::PhaseVocoder)
  {
    mWindow.resize(static_cast<std::size_t>(mFrameSize));

    for (int index = 0; index < mFrameSize; ++index)
      mWindow[static_cast<std::size_t>(index)] =
        0.5 - 0.5 * std::cos(2.0 * kPi * static_cast<double>(index) /
                             static_cast<double>(mFrameSize));

    mFftCos.resize(static_cast<std::size_t>(mFrameSize / 2));
    mFftSin.resize(static_cast<std::size_t>(mFrameSize / 2));

    for (int index = 0; index < mFrameSize / 2; ++index)
    {
      const double angle = 2.0 * kPi * static_cast<double>(index) /
                           static_cast<double>(mFrameSize);
      mFftCos[static_cast<std::size_t>(index)] = std::cos(angle);
      mFftSin[static_cast<std::size_t>(index)] = std::sin(angle);
    }

    mFftReal.assign(static_cast<std::size_t>(mFrameSize), 0.0);
    mFftImag.assign(static_cast<std::size_t>(mFrameSize), 0.0);
  }

  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    Channel& state = mChannels[channel];
    state.dryRing.assign(static_cast<std::size_t>(mLatency + 1), 0.0);

    if (mMethod == Method::TimeDomain)
    {
      state.timeRing.assign(static_cast<std::size_t>(4 * mFrameSize + 64), 0.0);
      state.inputRing.clear();
      state.zRing.clear();
      state.prevPhase.clear();
      state.synthPhase.clear();
    }
    else
    {
      state.timeRing.clear();
      state.inputRing.assign(
        static_cast<std::size_t>(mFrameSize + mMaxBlockSize + 16), 0.0);
      state.zRing.assign(static_cast<std::size_t>(16 * mFrameSize), 0.0);
      state.prevPhase.assign(static_cast<std::size_t>(mFrameSize / 2 + 1), 0.0);
      state.synthPhase.assign(static_cast<std::size_t>(mFrameSize / 2 + 1), 0.0);
    }

    state.timeWritten = 0;
    state.timeRead = -static_cast<double>(mFrameSize);
    state.timeOther = 0.0;
    state.fadeRemaining = 0;
    state.fadeLength = 0;
    state.inputTotal = 0;
    state.writtenEnd = 0;
    state.frameIndex = 0;
    state.prevCenter = 0;
    state.hasPrevFrame = false;
    state.originInput = 0;
    state.originOutput = 0;
    state.outputTotal = 0;
  }

  Reset();
}

void PitchShiftProcessor::Reset()
{
  mActiveRatio = 0.0;

  for (int channel = 0; channel < kMaxChannels; ++channel)
  {
    Channel& state = mChannels[channel];
    std::fill(state.dryRing.begin(), state.dryRing.end(), 0.0);
    state.dryWrite = 0;
    std::fill(state.timeRing.begin(), state.timeRing.end(), 0.0);
    state.timeWritten = 0;
    state.timeRead = -static_cast<double>(mFrameSize);
    state.timeOther = 0.0;
    state.fadeRemaining = 0;
    state.fadeLength = 0;
    std::fill(state.inputRing.begin(), state.inputRing.end(), 0.0);
    state.inputTotal = 0;
    std::fill(state.zRing.begin(), state.zRing.end(), 0.0);
    state.writtenEnd = 0;
    std::fill(state.prevPhase.begin(), state.prevPhase.end(), 0.0);
    std::fill(state.synthPhase.begin(), state.synthPhase.end(), 0.0);
    state.frameIndex = 0;
    state.prevCenter = 0;
    state.hasPrevFrame = false;
    state.originInput = 0;
    state.originOutput = 0;
    state.outputTotal = 0;
  }
}

void PitchShiftProcessor::Fft(std::vector<double>& real, std::vector<double>& imag,
                              bool inverse) const
{
  const int size = static_cast<int>(real.size());

  for (int i = 1, j = 0; i < size; ++i)
  {
    int bit = size >> 1;

    for (; (j & bit) != 0; bit >>= 1)
      j ^= bit;

    j ^= bit;

    if (i < j)
    {
      std::swap(real[static_cast<std::size_t>(i)], real[static_cast<std::size_t>(j)]);
      std::swap(imag[static_cast<std::size_t>(i)], imag[static_cast<std::size_t>(j)]);
    }
  }

  for (int length = 2; length <= size; length <<= 1)
  {
    const int step = size / length;

    for (int block = 0; block < size; block += length)
    {
      for (int half = 0; half < length / 2; ++half)
      {
        const int tableIndex = half * step;
        const double wReal = mFftCos[static_cast<std::size_t>(tableIndex)];
        const double wImag = mFftSin[static_cast<std::size_t>(tableIndex)] *
                             (inverse ? 1.0 : -1.0);
        const int even = block + half;
        const int odd = even + length / 2;
        const double vReal = real[static_cast<std::size_t>(odd)];
        const double vImag = imag[static_cast<std::size_t>(odd)];
        const double tReal = vReal * wReal - vImag * wImag;
        const double tImag = vReal * wImag + vImag * wReal;
        real[static_cast<std::size_t>(odd)] =
          real[static_cast<std::size_t>(even)] - tReal;
        imag[static_cast<std::size_t>(odd)] =
          imag[static_cast<std::size_t>(even)] - tImag;
        real[static_cast<std::size_t>(even)] += tReal;
        imag[static_cast<std::size_t>(even)] += tImag;
      }
    }
  }

  if (inverse)
  {
    const double scale = 1.0 / static_cast<double>(size);

    for (int index = 0; index < size; ++index)
    {
      real[static_cast<std::size_t>(index)] *= scale;
      imag[static_cast<std::size_t>(index)] *= scale;
    }
  }
}

void PitchShiftProcessor::ResetPhaseVocoderState(Channel& channel, std::int64_t originInput,
                                                 std::int64_t originOutput)
{
  std::fill(channel.zRing.begin(), channel.zRing.end(), 0.0);
  std::fill(channel.prevPhase.begin(), channel.prevPhase.end(), 0.0);
  std::fill(channel.synthPhase.begin(), channel.synthPhase.end(), 0.0);
  channel.writtenEnd = 0;
  channel.frameIndex = 0;
  channel.prevCenter = 0;
  channel.hasPrevFrame = false;
  channel.originInput = originInput;
  channel.originOutput = originOutput;
}

void PitchShiftProcessor::SynthesizePhaseVocoder(Channel& channel, double ratio)
{
  const int frameSize = mFrameSize;
  const int half = frameSize / 2;
  const int hop = mSynthesisHop;
  const int inputCapacity = static_cast<int>(channel.inputRing.size());
  const int zCapacity = static_cast<int>(channel.zRing.size());
  const std::int64_t localTotal = channel.inputTotal - channel.originInput;
  const std::int64_t originZ = kPhaseVocoderOriginFactor * static_cast<std::int64_t>(frameSize);

  while (true)
  {
    const double centerExact =
      static_cast<double>(channel.frameIndex) * static_cast<double>(hop) / ratio;
    const std::int64_t centerRelative = std::llround(centerExact);

    if (centerRelative + half > localTotal)
      break;

    const std::int64_t startAbsolute = channel.originInput + centerRelative - half;

    for (int index = 0; index < frameSize; ++index)
    {
      const std::int64_t absolute = startAbsolute + index;
      double sample = 0.0;

      if (absolute >= 0 && absolute < channel.inputTotal)
      {
        const std::int64_t age = channel.inputTotal - absolute;

        if (age <= inputCapacity)
        {
          std::int64_t slot = absolute % inputCapacity;

          if (slot < 0)
            slot += inputCapacity;

          sample = channel.inputRing[static_cast<std::size_t>(slot)];
        }
      }

      mFftReal[static_cast<std::size_t>(index)] =
        sample * mWindow[static_cast<std::size_t>(index)];
      mFftImag[static_cast<std::size_t>(index)] = 0.0;
    }

    Fft(mFftReal, mFftImag, false);

    const bool firstFrame = !channel.hasPrevFrame;
    std::int64_t analysisStep = 1;

    if (!firstFrame)
    {
      analysisStep = centerRelative - channel.prevCenter;

      if (analysisStep <= 0)
        analysisStep = 1;
    }

    for (int bin = 1; bin < half; ++bin)
    {
      const double real = mFftReal[static_cast<std::size_t>(bin)];
      const double imag = mFftImag[static_cast<std::size_t>(bin)];
      const double magnitude = std::hypot(real, imag);
      const double phase = std::atan2(imag, real);
      double synthesisPhase = 0.0;

      if (firstFrame)
      {
        synthesisPhase = phase;
        channel.synthPhase[static_cast<std::size_t>(bin)] = phase;
      }
      else
      {
        const double expected = 2.0 * kPi * static_cast<double>(bin) *
                                static_cast<double>(analysisStep) /
                                static_cast<double>(frameSize);
        double delta = phase - channel.prevPhase[static_cast<std::size_t>(bin)] - expected;
        delta -= 2.0 * kPi * std::round(delta / (2.0 * kPi));
        const double omega = 2.0 * kPi * static_cast<double>(bin) /
                               static_cast<double>(frameSize) +
                             delta / static_cast<double>(analysisStep);
        synthesisPhase = channel.synthPhase[static_cast<std::size_t>(bin)] +
                         omega * static_cast<double>(hop);
        synthesisPhase = std::remainder(synthesisPhase, 2.0 * kPi);
        channel.synthPhase[static_cast<std::size_t>(bin)] = synthesisPhase;
      }

      channel.prevPhase[static_cast<std::size_t>(bin)] = phase;
      mFftReal[static_cast<std::size_t>(bin)] = magnitude * std::cos(synthesisPhase);
      mFftImag[static_cast<std::size_t>(bin)] = magnitude * std::sin(synthesisPhase);
    }

    // DC and Nyquist stay real; mirror the lower half into the upper bins so the
    // inverse transform produces a real signal.
    mFftImag[0] = 0.0;
    mFftImag[static_cast<std::size_t>(half)] = 0.0;

    for (int bin = 1; bin < half; ++bin)
    {
      mFftReal[static_cast<std::size_t>(frameSize - bin)] =
        mFftReal[static_cast<std::size_t>(bin)];
      mFftImag[static_cast<std::size_t>(frameSize - bin)] =
        -mFftImag[static_cast<std::size_t>(bin)];
    }

    Fft(mFftReal, mFftImag, true);

    const std::int64_t zStart = originZ + channel.frameIndex * hop;

    for (int index = 0; index < frameSize; ++index)
    {
      const double value = mFftReal[static_cast<std::size_t>(index)] *
                           mWindow[static_cast<std::size_t>(index)] *
                           kPhaseVocoderNormalization;
      const std::int64_t absoluteZ = zStart + index;
      std::int64_t slot = absoluteZ % zCapacity;

      if (slot < 0)
        slot += zCapacity;

      channel.zRing[static_cast<std::size_t>(slot)] += static_cast<Sample>(value);
    }

    channel.writtenEnd = std::max(channel.writtenEnd, zStart + frameSize);
    channel.prevCenter = centerRelative;
    channel.hasPrevFrame = true;
    ++channel.frameIndex;
  }
}

double PitchShiftProcessor::ReadTimeRing(const Channel& channel, std::int64_t index) const
{
  if (index < 0 || index >= channel.timeWritten)
    return 0.0;

  const int capacity = static_cast<int>(channel.timeRing.size());
  std::int64_t slot = index % capacity;

  if (slot < 0)
    slot += capacity;

  return static_cast<double>(channel.timeRing[static_cast<std::size_t>(slot)]);
}

double PitchShiftProcessor::ReadTimeInterpolated(const Channel& channel, double position) const
{
  if (position < 0.0)
    return 0.0;

  const double baseFloor = std::floor(position);
  const std::int64_t base = static_cast<std::int64_t>(baseFloor);

  if (base >= channel.timeWritten)
    return 0.0;

  const double fraction = position - baseFloor;
  const double first = ReadTimeRing(channel, base);
  const double second =
    fraction > 0.0 ? ReadTimeRing(channel, base + 1) : first;
  return first * (1.0 - fraction) + second * fraction;
}

int PitchShiftProcessor::ChooseTimeJump(const Channel& channel, double oldRead,
                                        bool jumpBack) const
{
  const int maxJump = 2 * mFrameSize;
  const int minJump = std::max(8, mFrameSize / 2);
  const int window = std::clamp(mFrameSize / 8, 16, 128);
  const int fallback = std::clamp(mFrameSize, minJump, maxJump);
  const std::int64_t anchor = static_cast<std::int64_t>(std::llround(oldRead));
  std::array<double, 128> reference{};
  double referenceEnergy = 0.0;

  for (int index = 0; index < window; ++index)
  {
    const double value = ReadTimeRing(channel, anchor - index);
    reference[static_cast<std::size_t>(index)] = value;
    referenceEnergy += value * value;
  }

  if (referenceEnergy <= 1e-12)
    return fallback;

  double bestCorrelation = -2.0;
  int bestJump = fallback;

  for (int jump = minJump; jump <= maxJump; ++jump)
  {
    const std::int64_t shift = jumpBack ? -jump : jump;
    double dot = 0.0;
    double candidateEnergy = 0.0;

    for (int index = 0; index < window; ++index)
    {
      const double candidate = ReadTimeRing(channel, anchor + shift - index);
      dot += reference[static_cast<std::size_t>(index)] * candidate;
      candidateEnergy += candidate * candidate;
    }

    if (candidateEnergy <= 1e-12)
      continue;

    const double correlation = dot / std::sqrt(referenceEnergy * candidateEnergy);

    if (correlation > bestCorrelation)
    {
      bestCorrelation = correlation;
      bestJump = jump;
    }
  }

  return bestJump;
}

void PitchShiftProcessor::TriggerTimeJump(Channel& channel, double ratio)
{
  const bool jumpBack = ratio > 1.0;
  const int jump = ChooseTimeJump(channel, channel.timeRead, jumpBack);
  channel.timeOther = channel.timeRead;
  channel.timeRead += jumpBack ? -static_cast<double>(jump) : static_cast<double>(jump);
  channel.fadeLength = std::clamp(mFrameSize / 8, 16, 128);
  channel.fadeRemaining = channel.fadeLength;
}

void PitchShiftProcessor::ProcessChunk(AudioBlock* const* inputs, AudioBlock* const* outputs,
                                       int offset, int frames, double ratio, double mix)
{
  const int channels = std::min(ChannelCount(mLayout), outputs[0]->numChannels);
  const int inputChannels = inputs[0]->numChannels;
  const int dryCapacity = mLatency + 1;
  const int timeCapacity = std::max(1, static_cast<int>(mChannels[0].timeRing.size()));
  const double lowDelay = 0.5 * static_cast<double>(mFrameSize);
  const double highDelay = lowDelay + 2.0 * static_cast<double>(mFrameSize);

  for (int channel = 0; channel < channels; ++channel)
  {
    const int inputChannel = std::min(channel, inputChannels - 1);
    const Sample* input = inputs[0]->Channel(inputChannel) + offset;
    Sample* output = outputs[0]->Channel(channel) + offset;
    Channel& state = mChannels[channel];

    if (mMethod == Method::PhaseVocoder)
    {
      const int inputCapacity = static_cast<int>(state.inputRing.size());

      for (int frame = 0; frame < frames; ++frame)
      {
        const std::int64_t absolute = state.inputTotal + frame;
        std::int64_t slot = absolute % inputCapacity;

        if (slot < 0)
          slot += inputCapacity;

        state.inputRing[static_cast<std::size_t>(slot)] = input[frame];
      }

      state.inputTotal += frames;
      SynthesizePhaseVocoder(state, ratio);
    }

    const std::int64_t originZ = kPhaseVocoderOriginFactor * static_cast<std::int64_t>(mFrameSize);

    for (int frame = 0; frame < frames; ++frame)
    {
      const double sample = static_cast<double>(input[frame]);
      double wet = 0.0;

      if (mMethod == Method::TimeDomain)
      {
        const double delay = static_cast<double>(state.timeWritten) - state.timeRead;

        if (state.fadeRemaining == 0)
        {
          if ((ratio > 1.0 && delay <= lowDelay) ||
              (ratio < 1.0 && delay >= highDelay))
            TriggerTimeJump(state, ratio);
        }

        const std::int64_t writeIndex = state.timeWritten;
        std::int64_t writeSlot = writeIndex % timeCapacity;

        if (writeSlot < 0)
          writeSlot += timeCapacity;

        state.timeRing[static_cast<std::size_t>(writeSlot)] = static_cast<Sample>(sample);
        ++state.timeWritten;

        const double current = ReadTimeInterpolated(state, state.timeRead);

        if (state.fadeRemaining > 0)
        {
          const double previous = ReadTimeInterpolated(state, state.timeOther);
          const double blend =
            state.fadeLength > 0
              ? 1.0 - static_cast<double>(state.fadeRemaining) /
                        static_cast<double>(state.fadeLength)
              : 1.0;
          wet = previous * (1.0 - blend) + current * blend;
          state.timeOther += ratio;
          --state.fadeRemaining;
        }
        else
        {
          wet = current;
        }

        state.timeRead += ratio;
      }
      else
      {
        const double localTime =
          static_cast<double>(state.outputTotal - state.originOutput);
        const double zPosition = ratio * (localTime - static_cast<double>(mLatency)) +
                                 static_cast<double>(originZ) + 0.5 * mFrameSize;

        if (zPosition >= static_cast<double>(originZ) &&
            zPosition < static_cast<double>(state.writtenEnd))
        {
          const double wrapped = std::fmod(zPosition, static_cast<double>(state.zRing.size()));
          const int base = static_cast<int>(wrapped);
          const double fraction = wrapped - static_cast<double>(base);
          const int zCapacity = static_cast<int>(state.zRing.size());
          const int next = base + 1 == zCapacity ? 0 : base + 1;
          const double first = static_cast<double>(state.zRing[static_cast<std::size_t>(base)]);
          const double second =
            zPosition + 1.0 < static_cast<double>(state.writtenEnd)
              ? static_cast<double>(state.zRing[static_cast<std::size_t>(next)])
              : 0.0;
          wet = first * (1.0 - fraction) + second * fraction;
        }

        ++state.outputTotal;
      }

      int readIndex = state.dryWrite - (mLatency % dryCapacity);

      if (readIndex < 0)
        readIndex += dryCapacity;

      const double dry = static_cast<double>(state.dryRing[static_cast<std::size_t>(readIndex)]);
      state.dryRing[static_cast<std::size_t>(state.dryWrite)] = static_cast<Sample>(sample);
      state.dryWrite = (state.dryWrite + 1) % dryCapacity;
      output[frame] = static_cast<Sample>(dry * (1.0 - mix) + wet * mix);
    }
  }
}

void PitchShiftProcessor::Process(const ProcessContext& context, AudioBlock* const* inputs,
                                  AudioBlock* const* outputs)
{
  assert(mFrameSize > 0 && "PitchShiftProcessor::Prepare must run before Process");
  assert(mParameters != nullptr && "PitchShiftProcessor needs its parameter values");

  if (context.numFrames <= 0 || inputs == nullptr || inputs[0] == nullptr || outputs == nullptr ||
      outputs[0] == nullptr)
    return;

  const double semitones =
    std::clamp(FiniteOr(mParameters[0].load(std::memory_order_relaxed), 0.0), -24.0, 24.0);
  const double mix =
    std::clamp(FiniteOr(mParameters[1].load(std::memory_order_relaxed), 1.0), 0.0, 1.0);
  const double ratio = std::exp2(semitones / 12.0);

  if (mMethod == Method::PhaseVocoder && std::abs(ratio - mActiveRatio) > 1e-12)
  {
    for (int channel = 0; channel < kMaxChannels; ++channel)
    {
      Channel& state = mChannels[channel];
      ResetPhaseVocoderState(state, state.inputTotal, state.outputTotal);
    }

    mActiveRatio = ratio;
  }

  if (mMethod == Method::TimeDomain)
    mActiveRatio = ratio;

  const int chunkSize = std::max(1, mMaxBlockSize);

  for (int offset = 0; offset < context.numFrames; offset += chunkSize)
  {
    const int frames = std::min(chunkSize, context.numFrames - offset);
    ProcessChunk(inputs, outputs, offset, frames, ratio, mix);
  }
}
} // namespace galah
