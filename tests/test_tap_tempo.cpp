#include <cmath>
#include <limits>

#include "galahhost/TapTempo.h"
#include "test_harness.h"

void RunTapTempoChecks()
{
  // Default tempo until two taps define an interval.
  {
    galah::host::TapTempo tap;
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-12);
    tap.Tap(10.0);
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-12);
    tap.Tap(10.5);
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-12);
    tap.Tap(10.9);
    CHECK_NEAR(tap.TempoBpm(), 120.0 * 0.5 / 0.45, 1e-9);
  }

  // Recent intervals are averaged (last four) and the newest replaces the
  // oldest once the history is full.
  {
    galah::host::TapTempo tap;
    tap.Tap(0.0);
    tap.Tap(0.5);
    tap.Tap(0.9);
    tap.Tap(1.3);
    tap.Tap(1.7);
    CHECK_NEAR(tap.TempoBpm(), 60.0 / 0.425, 1e-9);
    tap.Tap(2.0);
    CHECK_NEAR(tap.TempoBpm(), 60.0 / 0.375, 1e-9);
  }

  // A gap longer than the timeout starts a new session without changing the
  // tempo; the next tap defines the first interval of that session.
  {
    galah::host::TapTempo tap;
    tap.Tap(0.0);
    tap.Tap(0.25);
    CHECK_NEAR(tap.TempoBpm(), 240.0, 1e-9);
    tap.Tap(3.0); // gap 2.75 s > 2 s timeout
    CHECK_NEAR(tap.TempoBpm(), 240.0, 1e-9);
    tap.Tap(3.5);
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-9);
  }

  // Tempo clamps to the supported range, and exactly the timeout interval is
  // still a tap.
  {
    galah::host::TapTempo fast;
    fast.Tap(0.0);
    fast.Tap(0.05);
    CHECK_NEAR(fast.TempoBpm(), 300.0, 1e-9);

    galah::host::TapTempo slow;
    slow.Tap(0.0);
    slow.Tap(2.0);
    CHECK_NEAR(slow.TempoBpm(), 30.0, 1e-9);
  }

  // Reset restores the default and clears the history.
  {
    galah::host::TapTempo tap;
    tap.Tap(0.0);
    tap.Tap(0.25);
    CHECK_NEAR(tap.TempoBpm(), 240.0, 1e-9);
    tap.Reset();
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-12);
    tap.Tap(5.0);
    CHECK_NEAR(tap.TempoBpm(), 120.0, 1e-12);
    tap.Tap(5.4);
    CHECK_NEAR(tap.TempoBpm(), 150.0, 1e-9);
    tap.Tap(std::numeric_limits<double>::quiet_NaN());
    CHECK_NEAR(tap.TempoBpm(), 150.0, 1e-9);
  }

  // Effective tempo follows a valid host tempo, otherwise the standalone or
  // tapped tempo fills in.
  {
    CHECK_NEAR(galah::host::EffectiveTempo(90.0, 140.0, true), 90.0, 1e-12);
    CHECK_NEAR(galah::host::EffectiveTempo(0.0, 140.0, true), 140.0, 1e-12);
    CHECK_NEAR(galah::host::EffectiveTempo(-10.0, 140.0, true), 140.0, 1e-12);
    CHECK_NEAR(galah::host::EffectiveTempo(std::numeric_limits<double>::quiet_NaN(), 140.0,
                                           true),
               140.0, 1e-12);
    CHECK_NEAR(galah::host::EffectiveTempo(90.0, 140.0, false), 140.0, 1e-12);
    CHECK_NEAR(galah::host::EffectiveTempo(0.0, 0.0, false),
               galah::host::TapTempo::kDefaultBpm, 1e-12);
  }
}
