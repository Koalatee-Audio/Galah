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
}

void ProductStatusControl::Draw(::iplug::igraphics::IGraphics& graphics)
{
  constexpr float iconWidth = 16.f;
  constexpr float gap = 5.f;
  constexpr float groupGap = 10.f;
  constexpr float cpuValueWidth = 40.f;
  constexpr float latencyValueWidth = 64.f;

  const ::iplug::igraphics::IRECT cpuIcon(mRECT.L, mRECT.T, mRECT.L + iconWidth, mRECT.B);
  const ::iplug::igraphics::IRECT cpuValue(cpuIcon.R + gap, mRECT.T, cpuIcon.R + gap + cpuValueWidth,
                                           mRECT.B);
  const ::iplug::igraphics::IRECT timerIcon(cpuValue.R + groupGap, mRECT.T,
                                            cpuValue.R + groupGap + iconWidth, mRECT.B);
  const ::iplug::igraphics::IRECT timerValue(timerIcon.R + gap, mRECT.T,
                                             timerIcon.R + gap + latencyValueWidth, mRECT.B);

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
