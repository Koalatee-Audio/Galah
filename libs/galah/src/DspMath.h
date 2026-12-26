#pragma once

// Small internal DSP helpers shared by the core processors.

#include <algorithm>
#include <cmath>

namespace galah::dspmath
{
/** One-pole coefficient for a time constant in milliseconds. */
inline double ExpCoeff(double timeMs, double sampleRate)
{
  const double samples = std::max(1.0, timeMs * 0.001 * sampleRate);
  return 1.0 - std::exp(-1.0 / samples);
}

/** One-pole coefficient for a time constant in seconds. */
inline double ExpCoeffSeconds(double timeSeconds, double sampleRate)
{
  const double samples = std::max(1.0, timeSeconds * sampleRate);
  return 1.0 - std::exp(-1.0 / samples);
}

inline double DbToAmp(double db)
{
  return std::pow(10.0, db / 20.0);
}

inline double DbToAmpClamped(double db, double minDb, double maxDb)
{
  return DbToAmp(std::clamp(db, minDb, maxDb));
}

/** Flushes denormals and recovers from NaN/Inf in recursive state. */
inline double SanitizeState(double value)
{
  if (!std::isfinite(value) || std::abs(value) < 1e-30)
    return 0.0;

  return value;
}
} // namespace galah::dspmath
