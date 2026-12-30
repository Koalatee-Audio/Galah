#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>

#include "galahiplug/MeterMath.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
enum class MeterScaleSide
{
  Left,
  Right
};

/**
 * Stereo gain meter with a dB scale, a desired/optimal level band, a target
 * line and a timed clip indicator. Colors come from the Theme; the dB range
 * and desired band default to the shared meter math and can be overridden per
 * instance. The Default style is the rich stereo vertical meter; Mono,
 * Horizontal and Compact are adaptations of the same visual language.
 */
class GainMeterControl final : public ::iplug::igraphics::IVPeakAvgMeterControl<2>
{
public:
  using Base = ::iplug::igraphics::IVPeakAvgMeterControl<2>;

  static constexpr int kDefaultStyle = 0;
  static constexpr int kMonoStyle = 1;
  static constexpr int kHorizontalStyle = 2;
  static constexpr int kCompactStyle = 3;

  GainMeterControl(const ::iplug::igraphics::IRECT& bounds, const char* label,
                   const ::iplug::igraphics::IVStyle& style, const Theme& theme,
                   MeterScaleSide scaleSide = MeterScaleSide::Left,
                   float lowRangeDb = static_cast<float>(meter::kLowRangeDb),
                   float highRangeDb = static_cast<float>(meter::kHighRangeDb),
                   float idealLowDb = static_cast<float>(meter::kIdealLowDb),
                   float idealHighDb = static_cast<float>(meter::kIdealHighDb),
                   int meterStyle = kDefaultStyle)
  : Base(bounds, label, style.WithShowValue(false),
         meterStyle == kHorizontalStyle || meterStyle == kCompactStyle
           ? ::iplug::igraphics::EDirection::Horizontal
           : ::iplug::igraphics::EDirection::Vertical,
         {}, 0, lowRangeDb, highRangeDb, {})
  , mTheme(theme)
  , mIdealLowDb(std::min(idealLowDb, idealHighDb))
  , mIdealHighDb(std::max(idealLowDb, idealHighDb))
  , mScaleSide(scaleSide)
  , mLastMessageMs(NowMs())
  , mMeterStyle(meterStyle)
  {
    mPeakSize = 3.f;
    mPeakValues.fill(0.f);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    if (mMeterStyle != kDefaultStyle)
    {
      DrawStyled(g);
      return;
    }

    ClearStaleMeter();

    DrawBackground(g, mRECT);
    DrawClipZone(g, mWidgetBounds, false, nullptr);
    DrawIdealBand(g, mWidgetBounds, false, nullptr);
    DrawWidget(g);
    DrawScale(g);
    DrawPeakOverlay(g);
    DrawClipLabel(g);
    DrawLabel(g);

    if (mStyle.drawFrame)
      g.DrawRect(GetColor(::iplug::igraphics::kFR), mWidgetBounds, &mBlend,
                 mStyle.frameThickness);
  }

  // The control bounds include the scale gutter, so move the meter body to
  // the opposite side and keep the label centered over the body rather than
  // the whole control.
  void OnResize() override
  {
    Base::OnResize();

    if (mMeterStyle != kDefaultStyle)
    {
      mWidgetBounds = mRECT;
      mLabelBounds = ::iplug::igraphics::IRECT();
      return;
    }

    if (mScaleSide == MeterScaleSide::Left)
    {
      // The gutter is carved out of this control, so only the left edge moves.
      mWidgetBounds.L += kScaleWidth;
      mLabelBounds = mLabelBounds.GetTranslated(0.5f * kScaleWidth, 0.f);
    }
    else
    {
      mWidgetBounds.R -= kScaleWidth;
      mLabelBounds = mLabelBounds.GetTranslated(-0.5f * kScaleWidth, 0.f);
    }

    MakeTrackRects(mWidgetBounds);
    MakeStepRects(mWidgetBounds, mNSteps);
    SetDirty(false);
  }

  void OnMsgFromDelegate(int msgTag, int dataSize, const void* pData) override
  {
    Base::OnMsgFromDelegate(msgTag, dataSize, pData);

    const double now = NowMs();
    mLastMessageMs = now;
    mStaleCleared = false;

    for (int channel = 0; channel < 2; channel++)
    {
      mClipLatches[static_cast<std::size_t>(channel)]
        .Update(meter::DbForPosition(static_cast<double>(mPeakValues[channel])), now);
    }

    SetDirty(false);
  }

protected:
  // A calmer fill for the 5 ms RMS body; the base class uses the neutral kFG
  // color, which is hard to separate from the background.
  void DrawTrackHandle(::iplug::igraphics::IGraphics& g,
                       const ::iplug::igraphics::IRECT& r, int, bool) override
  {
    g.FillRect(mTheme.dimText, r, &mBlend);
  }

  // The peak line is drawn after the scale so it stays legible; the base class
  // peak draw is suppressed for that reason.
  void DrawPeak(::iplug::igraphics::IGraphics&, const ::iplug::igraphics::IRECT&, int,
                bool) override
  {
  }

private:
  static constexpr float kScaleWidth = 34.f;

  static double NowMs()
  {
    return std::chrono::duration<double, std::milli>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
  }

  float PosForDb(float db) const
  {
    const float low = mLowRangeDB;
    const float range = std::max(1.f, mHighRangeDB - low);
    return std::clamp((db - low) / range, 0.f, 1.f);
  }

  ::iplug::igraphics::IRECT RangeRect(const ::iplug::igraphics::IRECT& rect, float lowDb,
                                      float highDb, bool horizontal) const
  {
    const float low = PosForDb(std::min(lowDb, highDb));
    const float high = PosForDb(std::max(lowDb, highDb));

    if (horizontal)
    {
      const float left = rect.L + rect.W() * low;
      const float right = rect.L + rect.W() * high;
      return ::iplug::igraphics::IRECT(left, rect.T, right, rect.B);
    }

    const float bottom = rect.B - rect.H() * low;
    const float top = rect.B - rect.H() * high;
    return ::iplug::igraphics::IRECT(rect.L, top, rect.R, bottom);
  }

  void DrawClipZone(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& rect,
                    bool horizontal, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const float low = std::max(static_cast<float>(meter::kClipDb), mLowRangeDB);

    if (low >= mHighRangeDB)
      return;

    const ::iplug::igraphics::IRECT zone = RangeRect(rect, low, mHighRangeDB, horizontal);

    if (zone.W() > 0.f && zone.H() > 0.f)
      g.FillRect(mTheme.danger.WithOpacity(60.f / 255.f), zone, pBlend);
  }

  void DrawIdealBand(::iplug::igraphics::IGraphics& g, const ::iplug::igraphics::IRECT& rect,
                     bool horizontal, const ::iplug::igraphics::IBlend* pBlend) const
  {
    const ::iplug::igraphics::IRECT band = RangeRect(rect, mIdealLowDb, mIdealHighDb, horizontal);

    if (band.W() <= 0.f || band.H() <= 0.f)
      return;

    g.FillRect(mTheme.accent.WithOpacity(0.35f), band, pBlend);

    const ::iplug::igraphics::IRECT lowEdge =
      RangeRect(rect, mIdealLowDb, mIdealLowDb, horizontal);
    const ::iplug::igraphics::IRECT highEdge =
      RangeRect(rect, mIdealHighDb, mIdealHighDb, horizontal);
    g.DrawRect(mTheme.dimText.WithOpacity(0.7f), lowEdge, pBlend, 1.f);
    g.DrawRect(mTheme.dimText.WithOpacity(0.7f), highEdge, pBlend, 1.f);

    // Brighter line at the centre of the band: the reference level to aim for.
    const float targetDb = 0.5f * (mIdealLowDb + mIdealHighDb);
    const ::iplug::igraphics::IRECT target =
      RangeRect(rect, targetDb, targetDb, horizontal);

    if (horizontal)
      g.DrawLine(mTheme.accent.WithOpacity(0.75f), target.MW(), rect.T + 1.f, target.MW(),
                 rect.B - 1.f, pBlend, 2.f);
    else
      g.DrawLine(mTheme.accent.WithOpacity(0.75f), rect.L + 1.f, target.MH(), rect.R - 1.f,
                 target.MH(), pBlend, 2.f);
  }

  /** Panel background, ideal/clip zones, level bodies, peaks and labels shared
   *  by the Mono, Horizontal and Compact adaptations. */
  void DrawStyled(::iplug::igraphics::IGraphics& g)
  {
    using namespace ::iplug::igraphics;
    const IBlend* pBlend = IsDisabled() ? &mBlend : nullptr;

    if (mRECT.W() <= 0.f || mRECT.H() <= 0.f)
      return;

    ClearStaleMeter();

    const float left = static_cast<float>(std::clamp(GetValue(0), 0.0, 1.0));
    const float right = static_cast<float>(std::clamp(GetValue(1), 0.0, 1.0));
    const bool clipping = IsClipActive();
    const float labelHeight = LabelHeight();

    // Shared frame: a recessed panel with the clip border signal.
    g.FillRoundRect(mTheme.panel, mRECT, 3.f, pBlend);
    g.DrawRoundRect(clipping ? mTheme.danger : mTheme.panelBorder, mRECT, 3.f, pBlend, 1.f);

    if (mMeterStyle == kCompactStyle)
    {
      const IRECT inner = mRECT.GetPadded(-2.f, -2.f, -2.f, -2.f);
      const float top = inner.T + labelHeight;
      const IRECT field(inner.L, top, inner.R, inner.B);

      if (field.W() <= 0.f || field.H() <= 0.f)
        return;

      DrawClipZone(g, field, true, pBlend);
      DrawIdealBand(g, field, true, pBlend);

      const float level = std::max(left, right);

      if (level > 0.001f)
      {
        const IRECT fill(field.L, field.T + 1.f, field.L + field.W() * level, field.B - 1.f);
        g.FillRect(level >= 0.999f ? mTheme.danger : mTheme.dimText, fill, pBlend);
      }

      const float peak = std::max(mPeakValues[0], mPeakValues[1]);

      if (peak > 0.0001f)
      {
        const float x = field.L + field.W() * std::clamp(peak, 0.f, 1.f);
        g.DrawLine(mTheme.text, x, field.T, x, field.B, pBlend, 2.f);
      }

      DrawStyledLabel(g, labelHeight, clipping, pBlend);
      if (clipping)
        SetDirty(false);
      return;
    }

    if (mMeterStyle == kHorizontalStyle)
    {
      const IRECT inner = mRECT.GetPadded(-3.f, -3.f, -3.f, -3.f);
      const float top = inner.T + labelHeight;
      const IRECT field(inner.L, top, inner.R, inner.B);

      if (field.W() <= 0.f || field.H() <= 0.f)
        return;

      DrawClipZone(g, field, true, pBlend);
      DrawIdealBand(g, field, true, pBlend);

      const float gap = std::max(2.f, field.H() * 0.14f);
      const float barHeight = std::max(2.f, (field.H() - gap) * 0.5f);

      for (int channel = 0; channel < 2; ++channel)
      {
        const float topEdge =
          channel == 0 ? field.T : field.T + barHeight + gap;
        const IRECT bar(field.L, topEdge, field.R, topEdge + barHeight);
        const float value = channel == 0 ? left : right;
        const float peak = mPeakValues[static_cast<std::size_t>(channel)];

        if (value > 0.001f)
        {
          const IRECT fill(bar.L, bar.T + 1.f, bar.L + bar.W() * value, bar.B - 1.f);
          g.FillRect(value >= 0.999f ? mTheme.danger : mTheme.dimText, fill, pBlend);
        }

        if (peak > 0.0001f)
        {
          const float x = bar.L + bar.W() * std::clamp(peak, 0.f, 1.f);
          g.DrawLine(mTheme.text, x, bar.T, x, bar.B, pBlend, 2.5f);
        }
      }

      DrawStyledLabel(g, labelHeight, clipping, pBlend);
      if (clipping)
        SetDirty(false);
      return;
    }

    // Mono: one vertical bar centred in the same visual language.
    const IRECT inner = mRECT.GetPadded(-3.f, -3.f, -3.f, -3.f);
    const float top = inner.T + labelHeight;
    const IRECT field(inner.L, top, inner.R, inner.B);

    if (field.W() <= 0.f || field.H() <= 0.f)
      return;

    DrawClipZone(g, field, false, pBlend);
    DrawIdealBand(g, field, false, pBlend);

    const float barWidth = std::clamp(field.W() * 0.45f, 6.f, 24.f);
    const IRECT bar(field.MW() - barWidth * 0.5f, field.T + 1.f, field.MW() + barWidth * 0.5f,
                    field.B - 1.f);
    const float height = bar.H() * left;

    if (height > 0.5f)
    {
      g.FillRect(left >= 0.999f ? mTheme.danger : mTheme.dimText,
                 IRECT(bar.L, bar.B - height, bar.R, bar.B), pBlend);
    }

    if (mPeakValues[0] > 0.0001f)
    {
      const float y = bar.B - bar.H() * std::clamp(mPeakValues[0], 0.f, 1.f);
      g.DrawLine(mTheme.text, bar.L - 3.f, y, bar.R + 3.f, y, pBlend, 2.5f);
    }

    DrawStyledLabel(g, labelHeight, clipping, pBlend);
    if (clipping)
      SetDirty(false);
  }

  bool HasStyledLabel() const
  {
    const char* label = GetLabelStr();
    return label != nullptr && *label != '\0';
  }

  float LabelHeight() const
  {
    if (!HasStyledLabel() || mMeterStyle == kCompactStyle)
      return 0.f;

    return mTheme.textSmall + 2.f;
  }

  void DrawStyledLabel(::iplug::igraphics::IGraphics& g, float labelHeight, bool clipping,
                       const ::iplug::igraphics::IBlend* pBlend) const
  {
    using namespace ::iplug::igraphics;

    if (!HasStyledLabel() || labelHeight <= 0.f)
      return;

    const IRECT labelRow(mRECT.L + 3.f, mRECT.T + 2.f, mRECT.R - 3.f,
                         mRECT.T + 2.f + labelHeight);

    if (clipping)
      g.FillRect(mTheme.danger, labelRow, pBlend);

    const IText labelText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
    g.DrawText(labelText, FitText(g, GetLabelStr(), labelText, labelRow.W()).Get(), labelRow,
               pBlend);
  }

  void ClearStaleMeter()
  {
    if (mStaleCleared || NowMs() - mLastMessageMs <= meter::kStaleClearMs)
      return;

    for (int channel = 0; channel < 2; channel++)
    {
      mPeakValues[static_cast<std::size_t>(channel)] = 0.f;
      SetValue(0.0, channel);
    }

    mStaleCleared = true;
    SetDirty(false);
  }

  void DrawScale(::iplug::igraphics::IGraphics& g) const
  {
    static const int kMarkers[] = {0, -6, -12, -18, -24, -36, -48};

    for (int db : kMarkers)
    {
      if (db > mHighRangeDB || db < mLowRangeDB)
        continue;

      const float y = mWidgetBounds.B - mWidgetBounds.H() * PosForDb(static_cast<float>(db));
      const float x1 = mWidgetBounds.L + 1.f;
      const float x2 = mWidgetBounds.R - 1.f;
      const ::iplug::igraphics::IColor color =
        db == 0 ? mTheme.text.WithOpacity(0.8f) : mTheme.dimText.WithOpacity(0.6f);

      g.DrawLine(color, x1, y, x2, y, nullptr, db == 0 ? 2.f : 1.f);
    }

    // Numbers sit in the gutter beside the meter so the bars stay uncluttered.
    // Selected markers are labeled so the text does not crowd itself.
    static const int kLabels[] = {0, -12, -24, -36};
    const ::iplug::igraphics::IText scaleText(
      mTheme.textSmall,
      mScaleSide == MeterScaleSide::Left ? ::iplug::igraphics::EAlign::Far
                                        : ::iplug::igraphics::EAlign::Near,
      mTheme.dimText.WithOpacity(0.85f));

    for (int db : kLabels)
    {
      if (db > mHighRangeDB || db < mLowRangeDB)
        continue;

      const float y = mWidgetBounds.B - mWidgetBounds.H() * PosForDb(static_cast<float>(db));
      WDL_String str;
      str.SetFormatted(16, "%d", db);

      const ::iplug::igraphics::IRECT r =
        mScaleSide == MeterScaleSide::Left
          ? ::iplug::igraphics::IRECT(mRECT.L, y - 7.f, mWidgetBounds.L - 3.f, y + 7.f)
          : ::iplug::igraphics::IRECT(mWidgetBounds.R + 3.f, y - 7.f, mRECT.R, y + 7.f);

      g.DrawText(db == 0 ? scaleText.WithFGColor(mTheme.text) : scaleText, str.Get(), r);
    }
  }

  void DrawPeakOverlay(::iplug::igraphics::IGraphics& g) const
  {
    for (int channel = 0; channel < 2; channel++)
    {
      const float position = mPeakValues[static_cast<std::size_t>(channel)];

      if (position <= 0.0001f)
        continue;

      ::iplug::igraphics::IRECT peakRect = mWidgetBounds.FracRect(
        ::iplug::igraphics::EDirection::Vertical, std::clamp(position, 0.f, 1.f));
      peakRect = peakRect.GetFromTop(mPeakSize);
      peakRect.L = mWidgetBounds.L;
      peakRect.R = mWidgetBounds.R;

      ::iplug::igraphics::IBlend blend = Base::GetBlend();
      g.FillRect(mTheme.text, peakRect, &blend);
    }
  }

  bool IsClipActive() const
  {
    const double now = NowMs();
    return mClipLatches[0].IsActive(now) || mClipLatches[1].IsActive(now);
  }

  void DrawClipLabel(::iplug::igraphics::IGraphics& g)
  {
    // Either channel clipping turns the whole IN/OUT label background solid
    // red. The latch times out on its own, so there is no click-to-clear.
    if (!IsClipActive() || mLabelBounds.Empty())
      return;

    g.FillRect(mTheme.danger, mLabelBounds, &mBlend);

    // Keep repainting while latched so the background clears even if the meter
    // senders go quiet in silence after the clip.
    SetDirty(false);
  }

  const Theme& mTheme;
  float mIdealLowDb;
  float mIdealHighDb;
  MeterScaleSide mScaleSide;
  std::array<meter::ClipLatch, 2> mClipLatches;
  double mLastMessageMs;
  bool mStaleCleared = false;
  int mMeterStyle = kDefaultStyle;
};
} // namespace galah::iplug
