#pragma once

#include <cstddef>

namespace galah::host
{
/**
 * Standalone tap-tempo calculator.
 *
 * Taps are timestamped in seconds (monotonic). A gap longer than the timeout
 * starts a new tapping session without changing the current tempo; otherwise
 * the tempo is the averaged recent tap intervals, clamped to the supported BPM
 * range. Reset returns to the default standalone tempo.
 */
class TapTempo
{
public:
  static constexpr double kDefaultBpm = 120.0;
  static constexpr double kMinBpm = 30.0;
  static constexpr double kMaxBpm = 300.0;
  static constexpr double kTimeoutSeconds = 2.0;
  static constexpr int kMaxIntervals = 4;

  TapTempo() = default;

  /** Records one tap at a monotonic time in seconds. */
  void Tap(double nowSeconds);

  /** Clears the tap history and restores the default standalone tempo. */
  void Reset();

  double TempoBpm() const { return mTempoBpm; }

private:
  double mTempoBpm = kDefaultBpm;
  double mLastTapSeconds = 0.0;
  bool mHasLastTap = false;
  double mIntervals[static_cast<std::size_t>(kMaxIntervals)] = {};
  int mIntervalCount = 0;
  int mNextInterval = 0;
};

/**
 * Picks the tempo passed through ProcessContext: a valid host tempo wins,
 * otherwise the standalone/tapped tempo is used. Callers pass
 * hasHostTempo=false in standalone so tapped tempo always applies there.
 */
double EffectiveTempo(double hostTempo, double tappedTempo, bool hasHostTempo);
} // namespace galah::host
