#pragma once

#include <array>
#include <chrono>

#include "galahiplug/MeterMath.h"
#include "galahiplug/Theme.h"

namespace galah::iplug
{
enum class MeterScaleSide
{
  Left,
  Right
};

/**
 * Stereo gain meter with a dB scale, an ideal-level band, a target line and a
 * timed clip indicator. Colors come from the Theme; the dB range defaults to
 * the shared meter math and can be narrowed per instance.
 */
class GainMeterControl final : public ::iplug::igraphics::IVPeakAvgMeterControl<2>
{
public:
  using Base = ::iplug::igraphics::IVPeakAvgMeterControl<2>;

  GainMeterControl(const ::iplug::igraphics::IRECT& bounds, const char* label,
                   const ::iplug::igraphics::IVStyle& style, const Theme& theme,
                   MeterScaleSide scaleSide = MeterScaleSide::Left,
                   float lowRangeDb = static_cast<float>(meter::kLowRangeDb),
                   float highRangeDb = static_cast<float>(meter::kHighRangeDb),
                   float idealLowDb = static_cast<float>(meter::kIdealLowDb),
                   float idealHighDb = static_cast<float>(meter::kIdealHighDb))
  : Base(bounds, label, style.WithShowValue(false),
         ::iplug::igraphics::EDirection::Vertical, {}, 0, lowRangeDb, highRangeDb, {})
  , mTheme(theme)
  , mIdealLowDb(idealLowDb)
  , mIdealHighDb(idealHighDb)
  , mScaleSide(scaleSide)
  , mLastMessageMs(NowMs())
  {
    mPeakSize = 3.f;
    mPeakValues.fill(0.f);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    ClearStaleMeter();

    DrawBackground(g, mRECT);
    DrawClipZone(g);
    DrawIdealZone(g);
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

  ::iplug::igraphics::IRECT RectForDbRange(float lowDb, float highDb) const
  {
    const float bottom = mWidgetBounds.B - mWidgetBounds.H() * PosForDb(lowDb);
    const float top = mWidgetBounds.B - mWidgetBounds.H() * PosForDb(highDb);
    return ::iplug::igraphics::IRECT(mWidgetBounds.L, top, mWidgetBounds.R, bottom);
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

  void DrawClipZone(::iplug::igraphics::IGraphics& g) const
  {
    g.FillRect(mTheme.danger.WithOpacity(60.f / 255.f),
               RectForDbRange(static_cast<float>(meter::kClipDb),
                              static_cast<float>(meter::kHighRangeDb)));
  }

  void DrawIdealZone(::iplug::igraphics::IGraphics& g) const
  {
    g.FillRect(mTheme.accent.WithOpacity(0.35f), RectForDbRange(mIdealLowDb, mIdealHighDb));

    g.DrawRect(mTheme.dimText.WithOpacity(0.7f), RectForDbRange(mIdealLowDb, mIdealLowDb),
               nullptr, 1.f);
    g.DrawRect(mTheme.dimText.WithOpacity(0.7f), RectForDbRange(mIdealHighDb, mIdealHighDb),
               nullptr, 1.f);

    // Brighter line at the center of the zone: the reference level to aim for.
    const float targetDb = 0.5f * (mIdealLowDb + mIdealHighDb);
    const float y = mWidgetBounds.B - mWidgetBounds.H() * PosForDb(targetDb);
    g.DrawLine(mTheme.accent.WithOpacity(0.75f), mWidgetBounds.L + 1.f, y, mWidgetBounds.R - 1.f,
               y, nullptr, 2.f);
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
};
} // namespace galah::iplug
