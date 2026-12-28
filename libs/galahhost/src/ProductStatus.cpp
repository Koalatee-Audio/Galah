#include "galahhost/ProductStatus.h"

#include "galahiplug/Icons.h"

namespace galah::host
{
ProductStatusControl::ProductStatusControl(const ::iplug::igraphics::IRECT& bounds,
                                           const iplug::Theme& theme)
: ::iplug::igraphics::IControl(bounds)
, mIconText(theme.textSmall, theme.dimText, iplug::kRemixIconFont,
            ::iplug::igraphics::EAlign::Near, ::iplug::igraphics::EVAlign::Middle)
, mValueText(theme.textSmall, theme.text, theme.fontBody, ::iplug::igraphics::EAlign::Near,
             ::iplug::igraphics::EVAlign::Middle)
{
  mIgnoreMouse = true;
  mCpuText.Set("--");
  mLatencyText.Set("-- ms");
  // One small text line drives the readout's proportions.
  mIconWidth = theme.textSmall + 2.f;
  mGap = theme.textSmall / 3.f;
  mGroupGap = theme.textSmall * 0.7f;
  mCpuValueWidth = theme.textSmall * 3.f;
  mLatencyValueWidth = theme.textSmall * 4.5f;
}

void ProductStatusControl::Draw(::iplug::igraphics::IGraphics& graphics)
{
  const ::iplug::igraphics::IRECT cpuIcon(mRECT.L, mRECT.T, mRECT.L + mIconWidth, mRECT.B);
  const ::iplug::igraphics::IRECT cpuValue(cpuIcon.R + mGap, mRECT.T,
                                           cpuIcon.R + mGap + mCpuValueWidth, mRECT.B);
  const ::iplug::igraphics::IRECT timerIcon(cpuValue.R + mGroupGap, mRECT.T,
                                            cpuValue.R + mGroupGap + mIconWidth, mRECT.B);
  const ::iplug::igraphics::IRECT timerValue(timerIcon.R + mGap, mRECT.T,
                                             timerIcon.R + mGap + mLatencyValueWidth, mRECT.B);

  graphics.DrawText(mIconText, iplug::kIconRiCpuLine, cpuIcon, &mBlend);
  graphics.DrawText(mValueText, mCpuText.Get(), cpuValue, &mBlend);
  graphics.DrawText(mIconText, iplug::kIconRiTimer2Line, timerIcon, &mBlend);
  graphics.DrawText(mValueText, mLatencyText.Get(), timerValue, &mBlend);
}

void ProductStatusControl::SetStatus(double cpuPercent, double latencyMs)
{
  mCpuText.SetFormatted(16, "%.0f%%", cpuPercent);
  mLatencyText.SetFormatted(24, "%.1f ms", latencyMs);
  SetDirty(false);
}
} // namespace galah::host
