#pragma once

#include "IControls.h"

#include "galahiplug/Theme.h"

namespace galah::host
{
/** Control tag of the standalone status readout in the footer. */
inline constexpr int kStatusReadoutTag = 900;

/**
 * Standalone footer readout: DSP load and round-trip latency, drawn with the
 * kit's icon font. The plugin formats do not attach it - the host reports
 * those numbers there - so it only ever exists in the standalone app.
 */
class ProductStatusControl final : public ::iplug::igraphics::IControl
{
public:
  ProductStatusControl(const ::iplug::igraphics::IRECT& bounds, const iplug::Theme& theme);

  void Draw(::iplug::igraphics::IGraphics& graphics) override;

  /** Updates the shown values; called from OnIdle, never the audio thread. */
  void SetStatus(double cpuPercent, double latencyMs);

private:
  ::iplug::igraphics::IText mIconText;
  ::iplug::igraphics::IText mValueText;
  WDL_String mCpuText;
  WDL_String mLatencyText;
  // Derived from the theme's small text size so the readout scales with it.
  float mIconWidth = 16.f;
  float mGap = 5.f;
  float mGroupGap = 10.f;
  float mCpuValueWidth = 40.f;
  float mLatencyValueWidth = 64.f;
};
} // namespace galah::host
