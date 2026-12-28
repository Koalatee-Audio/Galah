#pragma once

#include <algorithm>

namespace galah
{
/**
 * Sample-by-sample linear ramp towards a target: a new target starts a ramp of
 * the prepared length, and the target is reached exactly. Processors use it to
 * smooth parameter jumps that would otherwise click.
 */
class LinearSmoother
{
public:
  /** rampSamples 0 disables smoothing (values jump immediately). */
  void Prepare(int rampSamples) { mRampSamples = std::max(rampSamples, 0); }

  /** Snaps to a value without ramping; use from Prepare() and Reset(). */
  void Reset(double value)
  {
    mCurrent = value;
    mTarget = value;
    mRemaining = 0;
    mStep = 0.0;
  }

  void SetTarget(double target)
  {
    if (target == mTarget)
      return;

    mTarget = target;

    if (mRampSamples <= 0)
    {
      mCurrent = target;
      mRemaining = 0;
      return;
    }

    mRemaining = mRampSamples;
    mStep = (target - mCurrent) / static_cast<double>(mRampSamples);
  }

  /** One sample of the ramp; returns the value to apply now. */
  double Next()
  {
    if (mRemaining > 0)
    {
      --mRemaining;
      mCurrent = mRemaining == 0 ? mTarget : mCurrent + mStep;
    }

    return mCurrent;
  }

  double Current() const { return mCurrent; }
  double Target() const { return mTarget; }
  bool IsSmoothing() const { return mRemaining > 0; }

private:
  int mRampSamples = 0;
  int mRemaining = 0;
  double mCurrent = 0.0;
  double mTarget = 0.0;
  double mStep = 0.0;
};
} // namespace galah
