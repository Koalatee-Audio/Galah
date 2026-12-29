#include "galahhost/TapTempo.h"

#include <algorithm>
#include <cmath>

namespace galah::host
{
void TapTempo::Tap(double nowSeconds)
{
  if (!std::isfinite(nowSeconds))
    return;

  if (!mHasLastTap || nowSeconds - mLastTapSeconds > kTimeoutSeconds ||
      nowSeconds <= mLastTapSeconds)
  {
    mHasLastTap = true;
    mLastTapSeconds = nowSeconds;
    mIntervalCount = 0;
    mNextInterval = 0;
    return;
  }

  const double interval = nowSeconds - mLastTapSeconds;
  mIntervals[static_cast<std::size_t>(mNextInterval)] = interval;
  mNextInterval = (mNextInterval + 1) % kMaxIntervals;
  mIntervalCount = std::min(mIntervalCount + 1, kMaxIntervals);
  mLastTapSeconds = nowSeconds;

  double sum = 0.0;

  for (int index = 0; index < mIntervalCount; ++index)
    sum += mIntervals[static_cast<std::size_t>(index)];

  const double averageInterval = sum / static_cast<double>(mIntervalCount);
  mTempoBpm = std::clamp(60.0 / averageInterval, kMinBpm, kMaxBpm);
}

void TapTempo::Reset()
{
  mTempoBpm = kDefaultBpm;
  mLastTapSeconds = 0.0;
  mHasLastTap = false;
  mIntervalCount = 0;
  mNextInterval = 0;

  for (double& interval : mIntervals)
    interval = 0.0;
}

double EffectiveTempo(double hostTempo, double tappedTempo, bool hasHostTempo)
{
  if (hasHostTempo && std::isfinite(hostTempo) && hostTempo > 0.0)
    return hostTempo;

  if (std::isfinite(tappedTempo) && tappedTempo > 0.0)
    return tappedTempo;

  return TapTempo::kDefaultBpm;
}
} // namespace galah::host
