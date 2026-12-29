#pragma once

#include <algorithm>
#include <cassert>
#include <cmath>

#include "galah/AudioBlock.h"

namespace galah
{
/**
 * State-variable filter: Andy Simper's linear trapezoidal SVF with the
 * topology-preserving transform. This is a headless port of the iPlug2 SVF the
 * product used, keeping the same coefficient math and update timing so renders
 * stay identical.
 *
 * One instance processes one mono signal. Settings are applied lazily at the
 * start of the next ProcessBlock, like the original.
 */
class Svf
{
public:
  enum class Mode
  {
    LowPass = 0,
    HighPass,
    BandPass,
    Notch,
    Peak,
    Bell,
    LowPassShelf,
    HighPassShelf,
    AllPass,
  };

  Svf() = default;
  Svf(Mode mode, double freqCps)
  {
    mNew.mode = mState.mode = mode;
    mNew.freq = mState.freq = freqCps;
  }

  void SetMode(Mode mode) { mNew.mode = mode; }
  void SetFreqCps(double freqCps) { mNew.freq = freqCps; }
  void SetQ(double q) { mNew.q = q; }
  void SetGain(double gainDb) { mNew.gain = gainDb; }
  void SetSampleRate(double sampleRate) { mNew.sampleRate = sampleRate; }

  void Reset()
  {
    mV1 = 0.0;
    mV2 = 0.0;
    mV3 = 0.0;
    mIc1Eq = 0.0;
    mIc2Eq = 0.0;
  }

  /** Applies pending settings, then filters numFrames mono samples. */
  void ProcessBlock(const Sample* input, Sample* output, int numFrames)
  {
    // The project supplies the setup; assert instead of silently clamping to
    // some built-in range.
    assert(mNew.sampleRate > 0.0 && "Svf needs the project's sample rate");
    assert(mNew.freq > 0.0 && mNew.freq < mNew.sampleRate * 0.5 &&
           "Svf frequency must be positive and inside Nyquist");
    assert(mNew.q > 0.0 && "Svf Q must be positive");

    if (mState != mNew)
      UpdateCoefficients();

    for (int frame = 0; frame < numFrames; ++frame)
    {
      const double v0 = input[frame];

      mV3 = v0 - mIc2Eq;
      mV1 = mA1 * mIc1Eq + mA2 * mV3;
      mV2 = mIc2Eq + mA2 * mIc1Eq + mA3 * mV3;
      mIc1Eq = 2.0 * mV1 - mIc1Eq;
      mIc2Eq = 2.0 * mV2 - mIc2Eq;

      output[frame] = mM0 * v0 + mM1 * mV1 + mM2 * mV2;
    }
  }

  /** In-place overload. */
  void ProcessBlock(Sample* buffer, int numFrames) { ProcessBlock(buffer, buffer, numFrames); }

  /**
   * Filters numFrames mono samples with an audio-rate modulation signal:
   * frequency = baseFrequency * 2^(mod * modDepthOctaves), with modulation
   * null or non-finite read as zero. The effective frequency is clamped to
   * [0.001 Hz, 0.499 * sampleRate] so a modulation peak cannot cross Nyquist.
   * Coefficients are recomputed per sample when the modulated frequency
   * changes; a zero modulation leaves the result identical to ProcessBlock.
   */
  void ProcessBlockModulated(const Sample* input, const Sample* modulation,
                             double modDepthOctaves, Sample* output, int numFrames)
  {
    assert(mNew.sampleRate > 0.0 && "Svf needs the project's sample rate");
    assert(mNew.freq > 0.0 && mNew.freq < mNew.sampleRate * 0.5 &&
           "Svf frequency must be positive and inside Nyquist");
    assert(mNew.q > 0.0 && "Svf Q must be positive");

    const double baseFreq = mNew.freq;
    const double minFreq = 0.001;
    const double maxFreq = mNew.sampleRate * 0.499;

    for (int frame = 0; frame < numFrames; ++frame)
    {
      double modValue = modulation != nullptr ? modulation[frame] : 0.0;

      if (!std::isfinite(modValue))
        modValue = 0.0;

      const double exponent = std::clamp(modValue * modDepthOctaves, -30.0, 30.0);
      mNew.freq = std::clamp(baseFreq * std::exp2(exponent), minFreq, maxFreq);

      if (mState != mNew)
        UpdateCoefficients();

      const double v0 = input[frame];

      mV3 = v0 - mIc2Eq;
      mV1 = mA1 * mIc1Eq + mA2 * mV3;
      mV2 = mIc2Eq + mA2 * mIc1Eq + mA3 * mV3;
      mIc1Eq = 2.0 * mV1 - mIc1Eq;
      mIc2Eq = 2.0 * mV2 - mIc2Eq;

      output[frame] = mM0 * v0 + mM1 * mV1 + mM2 * mV2;
    }

    // Keep the base frequency as the public setting; mState still holds the
    // last modulated frequency, so a following unmodulated block refreshes it.
    mNew.freq = baseFreq;
  }

private:
  struct Settings
  {
    Mode mode = Mode::LowPass;
    double freq = 0.0;
    double q = 0.0;
    double gain = 0.0;
    // No default: the project always supplies the sample rate before use.
    double sampleRate = 0.0;

    bool operator!=(const Settings& other) const
    {
      return mode != other.mode || freq != other.freq || q != other.q || gain != other.gain ||
             sampleRate != other.sampleRate;
    }
  };

  void UpdateCoefficients()
  {
    mState = mNew;

    // Same literal as iPlug2's PI so coefficients match bit for bit.
    constexpr double kPi = 3.1415926535897932384626433832795;
    const double w = std::tan(kPi * mState.freq / mState.sampleRate);

    switch (mState.mode)
    {
      case Mode::LowPass:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 0.0;
        mM1 = 0.0;
        mM2 = 1.0;
        break;
      }
      case Mode::HighPass:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = -k;
        mM2 = -1.0;
        break;
      }
      case Mode::BandPass:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 0.0;
        mM1 = 1.0;
        mM2 = 0.0;
        break;
      }
      case Mode::Notch:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = -k;
        mM2 = 0.0;
        break;
      }
      case Mode::Peak:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = -k;
        mM2 = -2.0;
        break;
      }
      case Mode::Bell:
      {
        const double a = std::pow(10.0, mState.gain / 40.0);
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = k * (a * a - 1.0);
        mM2 = 0.0;
        break;
      }
      case Mode::LowPassShelf:
      {
        const double a = std::pow(10.0, mState.gain / 40.0);
        const double g = w / std::sqrt(a);
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = k * (a - 1.0);
        mM2 = (a * a - 1.0);
        break;
      }
      case Mode::HighPassShelf:
      {
        const double a = std::pow(10.0, mState.gain / 40.0);
        const double g = w / std::sqrt(a);
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = a * a;
        mM1 = k * (1.0 - a) * a;
        mM2 = (1.0 - a * a);
        break;
      }
      case Mode::AllPass:
      {
        const double g = w;
        const double k = 1.0 / mState.q;
        mA1 = 1.0 / (1.0 + g * (g + k));
        mA2 = g * mA1;
        mA3 = g * mA2;
        mM0 = 1.0;
        mM1 = -2.0 * k;
        mM2 = 0.0;
        break;
      }
    }
  }

  double mV1 = 0.0;
  double mV2 = 0.0;
  double mV3 = 0.0;
  double mIc1Eq = 0.0;
  double mIc2Eq = 0.0;
  double mA1 = 0.0;
  double mA2 = 0.0;
  double mA3 = 0.0;
  double mM0 = 0.0;
  double mM1 = 0.0;
  double mM2 = 0.0;

  Settings mState;
  Settings mNew;
};
} // namespace galah
