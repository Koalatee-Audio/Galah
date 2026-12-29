#pragma once

#include <atomic>
#include <cstdint>
#include <string_view>
#include <vector>

#include "galah/Channels.h"
#include "galah/Processor.h"

namespace galah
{
/**
 * Pitch shifter with two selectable methods and three quality levels.
 *
 * `method` selects the Time Domain phase-aligned dual read-pointer crossfade
 * (polyphonic, low latency, default) or the Phase Vocoder STFT time-stretch
 * plus resampling (higher latency and CPU, suited to mixing/rendering).
 * `quality` chooses the window/frame size. Both selectors are read in
 * Prepare() and carry RequiresPrepare; `semitones` and `mix` stay live.
 *
 * Latency is reported after Prepare() and the dry path is always delayed by
 * exactly that latency so `mix` blends time-aligned signals:
 * - Time Domain windows 256 / 512 / 1024 samples (latency equals the window)
 * - Phase Vocoder frames 1024 / 2048 / 4096 samples (latency equals the frame)
 *
 * All buffers, windows and FFT scratch are allocated in Prepare(); Process()
 * never allocates.
 */
class PitchShiftProcessor final : public Processor
{
public:
  enum class Method : int
  {
    TimeDomain = 0,
    PhaseVocoder = 1
  };

  enum class Quality : int
  {
    Fast = 0,
    Balanced = 1,
    High = 2
  };

  explicit PitchShiftProcessor(ChannelLayout layout = ChannelLayout::Mono);

  std::string_view TypeId() const override { return "pitch_shift"; }
  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override { return mLatency; }
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

private:
  struct Channel
  {
    int dryWrite = 0;
    std::vector<Sample> dryRing;

    std::vector<Sample> timeRing;
    std::int64_t timeWritten = 0;
    double timeRead = 0.0;
    double timeOther = 0.0;
    int fadeRemaining = 0;
    int fadeLength = 0;

    std::vector<Sample> inputRing;
    std::int64_t inputTotal = 0;
    std::vector<Sample> zRing;
    std::int64_t writtenEnd = 0;
    std::vector<double> prevPhase;
    std::vector<double> synthPhase;
    std::int64_t frameIndex = 0;
    std::int64_t prevCenter = 0;
    bool hasPrevFrame = false;
    std::int64_t originInput = 0;
    std::int64_t originOutput = 0;
    std::int64_t outputTotal = 0;
  };

  void ProcessChunk(AudioBlock* const* inputs, AudioBlock* const* outputs, int offset,
                    int frames, double ratio, double mix);
  double ReadTimeRing(const Channel& channel, std::int64_t index) const;
  double ReadTimeInterpolated(const Channel& channel, double position) const;
  int ChooseTimeJump(const Channel& channel, double oldRead, bool jumpBack) const;
  void TriggerTimeJump(Channel& channel, double ratio);
  void Fft(std::vector<double>& real, std::vector<double>& imag, bool inverse) const;
  void SynthesizePhaseVocoder(Channel& channel, double ratio);
  void ResetPhaseVocoderState(Channel& channel, std::int64_t originInput,
                              std::int64_t originOutput);

  ChannelLayout mLayout = ChannelLayout::Mono;
  Method mMethod = Method::TimeDomain;
  Quality mQuality = Quality::Balanced;
  int mFrameSize = 0;
  int mSynthesisHop = 0;
  int mLatency = 0;
  int mMaxBlockSize = 0;
  double mActiveRatio = 0.0;
  Channel mChannels[kMaxChannels];
  std::vector<double> mWindow;
  std::vector<double> mFftCos;
  std::vector<double> mFftSin;
  std::vector<double> mFftReal;
  std::vector<double> mFftImag;
  const std::atomic<double>* mParameters = nullptr;
};
} // namespace galah
