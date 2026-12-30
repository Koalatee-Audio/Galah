#include "ControlGallery.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/Delay.h"
#include "galah/Gain.h"
#include "galah/ProcessorRegistry.h"
#include "galah/SvfProcessor.h"

#include "galahiplug/ChoiceControls.h"
#include "galahiplug/ColorSwatchControl.h"
#include "galahiplug/FileSelectorControl.h"
#include "galahiplug/GraphCanvasControl.h"
#include "galahiplug/InfoModal.h"
#include "galahiplug/MenuFieldControl.h"
#include "galahiplug/PedalControls.h"
#include "galahiplug/PresetControls.h"
#include "galahiplug/ProductChrome.h"
#include "galahiplug/ThemeModal.h"
#include "galahiplug/WindowChrome.h"
#include "PrototypeControls.h"

namespace
{
constexpr float kScrollbarWidth = 12.f;
constexpr float kRowPadding = 14.f;

/** A few real Galah processors so the graph canvas has something to show. */
galah::ProcessorRegistry MakeDemoRegistry()
{
  galah::ProcessorRegistry registry;

  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::LinearGainProcessor>(galah::ChannelLayout::Mono); });
  registry.Register("gain_db", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DecibelGainProcessor>(galah::ChannelLayout::Mono); });
  registry.Register("svf", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SvfProcessor>(); });
  registry.Register("delay", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SampleDelayProcessor>(48000); });
  registry.Register("delay_ms", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::MillisecondDelayProcessor>(4000); });

  return registry;
}

const std::vector<galah::iplug::NodeTypeSource>& DemoTypes()
{
  static const std::vector<galah::iplug::NodeTypeSource> types = {
    {"gain"}, {"gain_db"}, {"svf"}, {"delay"}, {"delay_ms"}};
  return types;
}

/** The shared dark theme with the font roles this gallery demonstrates. */
galah::iplug::Theme MakeGalleryTheme()
{
  galah::iplug::Theme theme = galah::iplug::DefaultDarkTheme();
  theme.fontBody = "IBMPlexSans";
  theme.fontDisplay = "SpaceGrotesk";
  return theme;
}

/** Draws as many word-wrapped lines of a single text style as fit. */
void DrawWrappedText(::iplug::igraphics::IGraphics& g,
                     const ::iplug::igraphics::IText& text, const char* str,
                     const ::iplug::igraphics::IRECT& bounds, float lineHeight)
{
  if (str == nullptr)
    return;

  const auto measure = [&](const std::string& value)
  {
    ::iplug::igraphics::IRECT measured;
    g.MeasureText(text, value.c_str(), measured);
    return measured.W();
  };

  std::string line;
  std::string word;
  std::istringstream stream(str);
  float y = bounds.T;

  const auto flush = [&]()
  {
    if (!line.empty() && y + lineHeight <= bounds.B + 0.5f)
      g.DrawText(text, line.c_str(),
                 ::iplug::igraphics::IRECT(bounds.L, y, bounds.R, y + lineHeight));

    y += lineHeight;
    line.clear();
  };

  while (stream >> word)
  {
    const std::string trial = line.empty() ? word : line + " " + word;

    if (line.empty() || measure(trial) <= bounds.W())
      line = trial;
    else
    {
      flush();
      line = word;
    }
  }

  flush();
}

/**
 * Scrollable list of component rows. The row text is drawn by the viewport
 * itself; the example controls are children added at document coordinates and
 * translated by the scroll offset. A partially scrolled row still draws
 * (clipped by the container), but its mouse target is intersected with the
 * viewport: hit testing does not honor the drawing clip on its own.
 */
class GalleryViewport final : public ::iplug::igraphics::IContainerBase
{
public:
  GalleryViewport(const ::iplug::igraphics::IRECT& bounds, const galah::iplug::Theme& theme)
  : ::iplug::igraphics::IContainerBase(bounds)
  , mTheme(theme)
  {
  }

  void SetContentHeight(float height) { mContentHeight = height; }

  void ScrollTo(float offset)
  {
    mScrollY = std::clamp(offset, 0.f, MaxScroll());
    ApplyScroll();
  }

  void AddText(std::string name, std::string description,
               const ::iplug::igraphics::IRECT& documentBounds)
  {
    mTexts.push_back({std::move(name), std::move(description), documentBounds});
  }

  void AddChild(::iplug::igraphics::IControl* pControl,
                const ::iplug::igraphics::IRECT& documentBounds)
  {
    AddChildControl(pControl);
    mChildRows.push_back({pControl, documentBounds});
    ApplyScroll();
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    g.FillRect(mTheme.background, mRECT);

    for (const TextRow& row : mTexts)
    {
      const ::iplug::igraphics::IRECT bounds =
        row.bounds.GetTranslated(mRECT.L, mRECT.T - mScrollY);

      if (bounds.B < mRECT.T || bounds.T > mRECT.B)
        continue;

      const ::iplug::igraphics::IText nameText =
        ::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Near, mTheme.text)
          .WithFont(mTheme.fontDisplay);
      const ::iplug::igraphics::IRECT nameBounds(bounds.L, bounds.T + 6.f, bounds.R,
                                                 bounds.T + 32.f);
      g.DrawText(nameText,
                 galah::iplug::FitText(g, row.name.c_str(), nameText, nameBounds.W()).Get(),
                 nameBounds);
      DrawWrappedText(g,
                      ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near,
                                                mTheme.dimText)
                        .WithFont(mTheme.fontBody),
                      row.description.c_str(),
                      ::iplug::igraphics::IRECT(bounds.L, bounds.T + 36.f, bounds.R,
                                                bounds.B - 8.f),
                      18.f);
      g.DrawLine(mTheme.panelBorder, bounds.L, bounds.B, bounds.R, bounds.B, nullptr, 1.f);
    }

    DrawScrollbar(g);
  }

  void OnMouseWheel(float, float, const ::iplug::igraphics::IMouseMod&, float d) override
  {
    // Do not scroll while another control is being dragged: the grabbed
    // control would move under the mouse.
    if (GetUI() != nullptr && GetUI()->ControlIsCaptured())
      return;

    ScrollBy(-d * 60.f);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const ::iplug::igraphics::IRECT thumb = ThumbRect();

    if (!mod.L || !track.Contains(x, y))
      return;

    if (thumb.Contains(x, y))
      mDragOffset = y - thumb.T;
    else
      mDragOffset = thumb.H() * 0.5f;

    mDragging = true;
    ScrollToThumb(y - mDragOffset);
  }

  void OnMouseDrag(float, float y, float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    if (mDragging)
      ScrollToThumb(y - mDragOffset);
  }

  void OnMouseUp(float, float, const ::iplug::igraphics::IMouseMod&) override
  {
    mDragging = false;
  }

private:
  struct TextRow
  {
    std::string name;
    std::string description;
    ::iplug::igraphics::IRECT bounds;
  };

  struct ChildRow
  {
    ::iplug::igraphics::IControl* pControl;
    ::iplug::igraphics::IRECT documentBounds;
  };

  float MaxScroll() const { return std::max(0.f, mContentHeight - mRECT.H()); }

  void ScrollBy(float delta)
  {
    mScrollY = std::clamp(mScrollY + delta, 0.f, MaxScroll());
    ApplyScroll();
  }

  void ApplyScroll()
  {
    mScrollY = std::clamp(mScrollY, 0.f, MaxScroll());

    for (ChildRow& row : mChildRows)
    {
      const ::iplug::igraphics::IRECT visible =
        row.documentBounds.GetTranslated(mRECT.L, mRECT.T - mScrollY);

      if (visible.B <= mRECT.T || visible.T >= mRECT.B)
      {
        row.pControl->Hide(true);
        continue;
      }

      // Draw at the true position (the container clips the drawing), but let
      // only the visible part receive the mouse: hit testing does not honor
      // the drawing clip.
      row.pControl->Hide(false);
      row.pControl->SetRECT(visible);
      row.pControl->SetTargetRECT(visible.Intersect(mRECT));
      row.pControl->SetDirty(false);
    }

    SetDirty(false);
  }

  ::iplug::igraphics::IRECT TrackRect() const
  {
    return mRECT.GetFromRight(kScrollbarWidth).GetPadded(-2.f, 4.f, -2.f, 4.f);
  }

  ::iplug::igraphics::IRECT ThumbRect() const
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float maxScroll = MaxScroll();

    if (maxScroll <= 0.f || mContentHeight <= 0.f)
      return ::iplug::igraphics::IRECT();

    const float thumbHeight = std::max(30.f, track.H() * mRECT.H() / mContentHeight);
    const float position = (track.H() - thumbHeight) * (mScrollY / maxScroll);
    return ::iplug::igraphics::IRECT(track.L, track.T + position, track.R,
                                     track.T + position + thumbHeight);
  }

  void ScrollToThumb(float thumbTop)
  {
    const ::iplug::igraphics::IRECT track = TrackRect();
    const float thumbHeight = ThumbRect().H();
    const float span = std::max(1.f, track.H() - thumbHeight);
    mScrollY = std::clamp((thumbTop - track.T) / span, 0.f, 1.f) * MaxScroll();
    ApplyScroll();
  }

  void DrawScrollbar(::iplug::igraphics::IGraphics& g)
  {
    if (MaxScroll() <= 0.f)
      return;

    const ::iplug::igraphics::IRECT track = TrackRect();
    g.FillRoundRect(mTheme.panel, track, 3.f);
    g.FillRoundRect(mTheme.dimText, ThumbRect(), 3.f);
  }

  const galah::iplug::Theme& mTheme;
  std::vector<TextRow> mTexts;
  std::vector<ChildRow> mChildRows;
  float mContentHeight = 0.f;
  float mScrollY = 0.f;
  float mDragOffset = 0.f;
  bool mDragging = false;
};

/** Every theme color as a labeled swatch, plus the typography scale. */
class PaletteControl final : public ::iplug::igraphics::IControl
{
public:
  PaletteControl(const ::iplug::igraphics::IRECT& bounds, const galah::iplug::Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  {
    mIgnoreMouse = true;
  }

  /** Height the swatch grid and type samples need, so the owner can size the
   *  row from the current theme values instead of a hard-coded number. */
  static float PreferredHeight(const galah::iplug::Theme& theme)
  {
    return static_cast<float>(kSwatchCount / kColumns) * kCellHeight + 8.f +
           (theme.textSmall + 8.f) + (theme.textNormal + 8.f) + (theme.textLarge + 8.f) +
           (theme.textTitle + 8.f);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    struct Swatch
    {
      const char* name;
      ::iplug::igraphics::IColor color;
    };

    const Swatch swatches[] = {
      {"background", mTheme.background}, {"panel", mTheme.panel},
      {"panelBorder", mTheme.panelBorder}, {"header", mTheme.header},
      {"text", mTheme.text},             {"dimText", mTheme.dimText},
      {"accent", mTheme.accent},         {"danger", mTheme.danger},
    };

    static_assert(std::size(swatches) == kSwatchCount, "update PreferredHeight() too");
    const int count = static_cast<int>(std::size(swatches));
    const float cellWidth = mRECT.W() / kColumns;

    for (int index = 0; index < count; ++index)
    {
      const int column = index % kColumns;
      const int row = index / kColumns;
      const ::iplug::igraphics::IRECT cell(
        mRECT.L + column * cellWidth, mRECT.T + row * kCellHeight,
        mRECT.L + (column + 1) * cellWidth, mRECT.T + (row + 1) * kCellHeight);
      const ::iplug::igraphics::IRECT swatch = cell.GetFromLeft(18.f).GetPadded(0.f, -4.f, 0.f, -4.f);
      g.FillRect(swatches[index].color, swatch);
      g.DrawRect(mTheme.panelBorder, swatch, nullptr, 1.f);
      g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near,
                                          mTheme.dimText)
                   .WithFont(mTheme.fontBody),
                 swatches[index].name, cell.GetReducedFromLeft(22.f));
    }

    const int rows = (count + kColumns - 1) / kColumns;
    const float sizes[] = {mTheme.textSmall, mTheme.textNormal, mTheme.textLarge,
                           mTheme.textTitle};
    const char* labels[] = {"small", "normal", "large", "title"};
    float top = mRECT.T + rows * kCellHeight + 8.f;

    for (int index = 0; index < 4; ++index)
    {
      const float height = sizes[index] + 8.f;
      // The largest sample shows the display font; the rest the body font.
      const char* font = index == 3 ? mTheme.fontDisplay : mTheme.fontBody;
      g.DrawText(::iplug::igraphics::IText(sizes[index], ::iplug::igraphics::EAlign::Near,
                                          mTheme.text)
                   .WithFont(font),
                 labels[index], ::iplug::igraphics::IRECT(mRECT.L, top, mRECT.R, top + height));
      top += height;
    }
  }

private:
  static constexpr int kColumns = 4;
  static constexpr int kSwatchCount = 8;
  static constexpr float kCellHeight = 26.f;

  const galah::iplug::Theme& mTheme;
};

/** FitText at shrinking widths, plus the rect helpers. */
class TextHelpersControl final : public ::iplug::igraphics::IControl
{
public:
  TextHelpersControl(const ::iplug::igraphics::IRECT& bounds, const galah::iplug::Theme& theme)
  : ::iplug::igraphics::IControl(bounds)
  , mTheme(theme)
  {
    mIgnoreMouse = true;
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    constexpr const char* kLong = "Band 2 / Fender Twin Reverb / SM57 close mic";
    const ::iplug::igraphics::IText text =
      ::iplug::igraphics::IText(mTheme.textNormal, ::iplug::igraphics::EAlign::Near, mTheme.text)
        .WithFont(mTheme.fontBody);
    const ::iplug::igraphics::IText dim =
      ::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Near, mTheme.dimText)
        .WithFont(mTheme.fontBody);

    g.DrawText(dim, "FitText at full / 50% / 30% width",
               ::iplug::igraphics::IRECT(mRECT.L, mRECT.T, mRECT.R, mRECT.T + 16.f));

    float y = mRECT.T + 20.f;
    const float widths[] = {mRECT.W(), mRECT.W() * 0.50f, mRECT.W() * 0.30f};

    for (const float width : widths)
    {
      const ::iplug::igraphics::IRECT row(mRECT.L, y, mRECT.L + width, y + 20.f);
      g.DrawRect(mTheme.panelBorder, row, nullptr, 1.f);
      g.DrawText(text, galah::iplug::FitText(g, kLong, text, width).Get(), row);
      y += 24.f;
    }

    const ::iplug::igraphics::IRECT button(mRECT.L, y + 4.f, mRECT.L + 150.f, y + 30.f);
    g.FillRoundRect(mTheme.panel, button, 4.f);
    g.DrawRoundRect(mTheme.panelBorder, galah::iplug::FramedButtonRect(button), 4.f, nullptr, 1.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontBody),
               "FramedButtonRect", button);

    const ::iplug::igraphics::IRECT field(button.R + 10.f, y + 4.f, mRECT.R, y + 30.f);
    g.FillRoundRect(mTheme.background, field, 3.f);
    const ::iplug::igraphics::IRECT entry = galah::iplug::InsetTextEntryRect(field);
    g.DrawRect(mTheme.dimText, entry, nullptr, 1.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                        mTheme.dimText)
                 .WithFont(mTheme.fontBody),
               "InsetTextEntryRect", entry);
  }

private:
  const galah::iplug::Theme& mTheme;
};

/** Editable ParameterField rows for a spread of parameter shapes. */
class FieldInspectorControl final : public ::iplug::igraphics::IControl
{
public:
  FieldInspectorControl(const ::iplug::igraphics::IRECT& bounds,
                        const galah::iplug::Theme& theme,
                        std::vector<galah::ParameterDesc> descs)
  : ::iplug::igraphics::IControl(bounds)
  {
    for (galah::ParameterDesc& desc : descs)
    {
      auto field = std::make_unique<galah::iplug::ParameterField>(std::move(desc), theme);
      field->OnChange = [this](double) { SetDirty(false); };
      mFields.push_back(std::move(field));
    }
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    for (int row = 0; row < static_cast<int>(mFields.size()); ++row)
      mFields[static_cast<std::size_t>(row)]->Draw(g, RowBounds(row));
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod&) override
  {
    for (int row = 0; row < static_cast<int>(mFields.size()); ++row)
    {
      galah::iplug::ParameterField* field = mFields[static_cast<std::size_t>(row)].get();

      if (!field->ValueBounds(RowBounds(row)).Contains(x, y))
        continue;

      mActive = field;
      field->OpenEditor(*this, RowBounds(row));
      break;
    }

    SetDirty(false);
  }

  void OnTextEntryCompletion(const char* str, int) override
  {
    if (mActive != nullptr)
    {
      mActive->CompleteText(str);
      mActive = nullptr;
    }

    SetDirty(false);
  }

  void OnPopupMenuSelection(::iplug::igraphics::IPopupMenu* pSelectedMenu, int) override
  {
    if (mActive != nullptr)
    {
      mActive->CompleteMenu(pSelectedMenu);
      mActive = nullptr;
    }

    SetDirty(false);
  }

private:
  ::iplug::igraphics::IRECT RowBounds(int row) const
  {
    constexpr float kRowHeight = 28.f;
    const float top = mRECT.T + kRowHeight * static_cast<float>(row);
    return ::iplug::igraphics::IRECT(mRECT.L, top, mRECT.R, top + kRowHeight);
  }

  std::vector<std::unique_ptr<galah::iplug::ParameterField>> mFields;
  galah::iplug::ParameterField* mActive = nullptr;
};

/** A three-segment strip with an internal selection, no host parameter. */
class DemoSegmentStrip final : public galah::iplug::SegmentStripControl
{
public:
  DemoSegmentStrip(const ::iplug::igraphics::IRECT& bounds, const galah::iplug::Theme& theme,
                   const ::iplug::igraphics::IText& textStyle)
  : SegmentStripControl(bounds, {kNoParameter}, textStyle, theme, theme.accent, theme.panel)
  {
  }

protected:
  int NumSegments() const override { return 3; }
  const char* StripLabel() const override { return "band"; }

  const char* SegmentLabel(int segment) const override
  {
    static const char* kLabels[] = {"LP", "BP", "HP"};
    return kLabels[std::clamp(segment, 0, 2)];
  }

  bool IsSegmentActive(int segment) const override { return segment == mSelected; }

  void ActivateSegment(int segment) override
  {
    mSelected = segment;
    SetDirty(false);
  }

private:
  int mSelected = 0;
};

/** A modal with a title, a body line and a close button on the shared stack. */
class GalleryModalControl final : public galah::iplug::ModalPopupControl
{
public:
  GalleryModalControl(const ::iplug::igraphics::IRECT& bounds,
                      const ::iplug::igraphics::IRECT& panelBounds,
                      const galah::iplug::Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    // Children can only be added once the container is attached (AddChildControl
    // goes through IGraphics), so build them from the attach callback.
    SetAttachFunc(
      [this](::iplug::igraphics::IContainerBase*, const ::iplug::igraphics::IRECT&)
      {
        AddChildControl(new galah::iplug::IconButtonControl(
          CloseButtonRect(), [this](::iplug::igraphics::IControl*) { Hide(true); },
          galah::iplug::kIconRiCloseFill,
          ::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                   mTheme.dimText)
            .WithFont(galah::iplug::kRemixIconFont),
          mTheme.text));
      });
    SetEscapeAction([this]() { Hide(true); });
    SetDefaultAction([this]() { Hide(true); });
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawChrome(g);
    const ::iplug::igraphics::IRECT title(mPanelBounds.L + 24.f, mPanelBounds.T + 20.f,
                                         mPanelBounds.R - 24.f, mPanelBounds.T + 46.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontDisplay),
               "Modal on the shared stack", title);
    const ::iplug::igraphics::IRECT body(mPanelBounds.L + 24.f, mPanelBounds.T + 48.f,
                                        mPanelBounds.R - 24.f, mPanelBounds.T + 72.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                        mTheme.dimText)
                 .WithFont(mTheme.fontBody),
               "Escape, Return, the button or the backdrop closes it.", body);
  }

  void OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod) override
  {
    mPressOutside = mod.L && !mPanelBounds.Contains(x, y) && mRECT.Contains(x, y);
  }

  void OnMouseUp(float x, float y, const ::iplug::igraphics::IMouseMod&) override
  {
    if (!mPressOutside)
      return;

    mPressOutside = false;

    if (mRECT.Contains(x, y) && !mPanelBounds.Contains(x, y))
      Hide(true);
  }

  void OnMouseOut() override
  {
    ::iplug::igraphics::IControl::OnMouseOut();
    mPressOutside = false;
  }

private:
  const galah::iplug::Theme& mTheme;
  bool mPressOutside = false;
};
} // namespace

ControlGallery::ControlGallery(const InstanceInfo& info)
: Plugin(info, MakeConfig(kNumParams, kNumPresets))
, mTheme(MakeGalleryTheme())
{
  GetParam(kKnobGain)->InitDouble("Gain", 0.0, -60.0, 12.0, 0.1, "dB");
  GetParam(kKnobMix)->InitDouble("Mix", 50.0, 0.0, 100.0, 1.0, "%");
  GetParam(kKnobTone)->InitDouble("Tone", 0.0, -12.0, 12.0, 0.1, "dB");
  GetParam(kFootswitch)->InitBool("Footswitch", false);
  GetParam(kChoice)->InitDouble("Choice", 0.0, 0.0, 2.0, 1.0, "");
  GetParam(kKnobStepped)->InitEnum("Mode", 1, 4);
  GetParam(kSelector)->InitEnum("Selector", 0, 4);

  for (int index = 0; index < 4; ++index)
  {
    const char* label = index == 0 ? "Clean" : index == 1 ? "Crunch" : index == 2 ? "Dirty" : "Fuzz";
    GetParam(kKnobStepped)->SetDisplayText(index, label);
    GetParam(kSelector)->SetDisplayText(index, label);
  }

  mDemoCatalog = std::make_unique<galah::iplug::NodeCatalog>(MakeDemoRegistry(), DemoTypes());

  // A small graph for the canvas: input -> gain -> filter -> delay -> output.
  const std::uint64_t gain = mDemoDocument.AddNode("gain", {120.f, 10.f});
  const std::uint64_t filter = mDemoDocument.AddNode("svf", {120.f, 104.f});
  const std::uint64_t delay = mDemoDocument.AddNode("delay", {330.f, 10.f});
  mDemoDocument.SetGraphInput(gain, 0);
  mDemoDocument.Connect(gain, 0, filter, 0);
  mDemoDocument.Connect(filter, 0, delay, 0);
  mDemoDocument.SetGraphOutput(delay, 0);
  mDemoDocument.Select(filter);

  CreateTimer();

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };

  mLayoutFunc = [&](IGraphics* pGraphics) { Layout(pGraphics); };
#endif
}

#if IPLUG_DSP
void ControlGallery::ProcessBlock(sample** /*inputs*/, sample** outputs, int nFrames)
{
  // The gallery makes no sound: it never monitors its input, it just fills the
  // output with silence.
  const int numOut = NOutChansConnected();

  for (int channel = 0; channel < numOut; ++channel)
    std::fill(outputs[channel], outputs[channel] + nFrames, static_cast<sample>(0));
}
#endif

void ControlGallery::OnIdle()
{
  if (mThemeDirty)
  {
    mThemeDirty = false;
    galah::iplug::SetThemeMode(
      mTheme, mTheme.mode == galah::iplug::Theme::Mode::Dark ? galah::iplug::Theme::Mode::Light
                                                            : galah::iplug::Theme::Mode::Dark);

    if (IGraphics* pGraphics = GetUI())
      LayoutUI(pGraphics);

    return;
  }

  if (mMeters.empty() && mTuner == nullptr)
    return;

  // A slow breathing level so the meter demo moves without any audio.
  mPhase += 0.08;
  const double level = 0.5 + 0.5 * std::sin(mPhase);

  for (galah::iplug::GainMeterControl* meter : mMeters)
  {
    if (meter == nullptr)
      continue;

    meter->SetValue(level, 0);
    meter->SetValue(level * 0.75, 1);
    meter->SetDirty(false);
  }

  if (mTuner != nullptr)
  {
    const double cents = 24.0 * std::sin(mPhase * 0.7);
    const double frequency = 440.0 * std::pow(2.0, cents / 1200.0);
    mTuner->SetPitch(frequency, 0.5);
  }
}

void ControlGallery::Layout(IGraphics* pGraphics)
{
  // Layout re-runs on every resize: keep the resizer from the first call and
  // rebuild everything else. The resizer is not in the control list, so remove
  // all controls - control 0 is the panel background, which must be recreated
  // with the current theme.
  if (pGraphics->NControls() == 0)
    pGraphics->AttachCornerResizer(EUIResizerMode::Size, true);
  else
    pGraphics->RemoveControls(0);

  mModalStack.Clear();
  mModal = nullptr;
  mConfirm = nullptr;
  mInfo = nullptr;
  mThemeModal = nullptr;
  mMeters.clear();
  mTuner = nullptr;
  mPresetDropdown = nullptr;
  mPresetModal = nullptr;

  const galah::iplug::Theme& theme = mTheme;

#ifdef OS_WIN
  galah::iplug::ApplyDarkTitleBar(pGraphics->GetWindow(),
                                 theme.mode == galah::iplug::Theme::Mode::Dark);
#endif

  pGraphics->AttachPanelBackground(theme.background);
  // Hover highlights (icon buttons, meters) need mouse-over events.
  pGraphics->EnableMouseOver(true);
  pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
  pGraphics->LoadFont("IBMPlexSans", IBMPLEXSANS_FN);
  pGraphics->LoadFont("SpaceGrotesk", SPACEGROTESK_FN);
  pGraphics->LoadFont(galah::iplug::kRemixIconFont, REMIXICON_FN);
  pGraphics->LoadFont(galah::iplug::kFontaudioFont, FONTAUDIO_FN);
  pGraphics->AttachPopupMenuControl();
  // iPlug's drawn text entry: without it the platform (white) edit box is used.
  pGraphics->AttachTextEntryControl();

  if (IPopupMenuControl* pPopup = pGraphics->GetPopupMenuControl())
    galah::iplug::ThemePopupMenu(*pPopup, theme);

  const IRECT bounds = pGraphics->GetBounds();
  const IRECT header = bounds.GetFromTop(44.f);
  const IRECT body = bounds.GetReducedFromTop(44.f).GetPadded(-8.f);

  pGraphics->AttachControl(new galah::iplug::HeaderBackgroundControl(header, theme));
  pGraphics->AttachControl(new ITextControl(header.GetPadded(-12.f, 0.f, -12.f, 0.f),
                                           "Galah control gallery",
                                           IText(theme.textTitle, EAlign::Near, theme.text)
                                             .WithFont(theme.fontDisplay)));

  const IRECT themeToggleRect(header.R - 36.f, header.T + 10.f, header.R - 12.f, header.B - 10.f);
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    themeToggleRect, [this](IControl*) { mThemeDirty = true; },
    theme.mode == galah::iplug::Theme::Mode::Dark ? galah::iplug::kIconRiSunLine
                                                 : galah::iplug::kIconRiMoonLine,
    IText(theme.textNormal, EAlign::Center, theme.dimText).WithFont(galah::iplug::kRemixIconFont),
    theme.text));
  pGraphics->AttachControl(new ITextControl(
    IRECT(header.L + 220.f, header.T, themeToggleRect.L - 8.f, header.B),
    "galahiplug component preview",
    IText(theme.textSmall, EAlign::Far, theme.dimText).WithFont(theme.fontBody)));

  const float textWidth = std::clamp(body.W() * 0.42f, 280.f, 680.f);
  // Document coordinates are relative to the viewport's top-left corner.
  const float exampleLeft = textWidth + kRowPadding;
  const float exampleRight = body.W() - kScrollbarWidth - kRowPadding;

  auto* pViewport = new GalleryViewport(body, theme);
  pGraphics->AttachControl(pViewport);

  // Row heights are explicit per component; the text column wraps to fit.
  const float themeRowHeight = PaletteControl::PreferredHeight(theme) + 24.f;
  float y = 0.f;

  const auto nextRow = [&](float height, const char* name, const char* description) -> IRECT
  {
    const IRECT document(0.f, y, body.W(), y + height);
    pViewport->AddText(
      name, description,
      IRECT(document.L + kRowPadding, document.T, document.L + textWidth, document.B));
    y += height;
    return IRECT(exampleLeft, document.T + 10.f, exampleRight, document.B - 10.f);
  };

  // Theme palette and typography.
  {
    const IRECT area = nextRow(
      themeRowHeight, "galah::iplug::Theme",
      "The shared style for every Galah control. Colors: background, panel, "
      "panelBorder, header, text, dimText, accent, danger - the modal backdrop "
      "derives from background. Type scale: textSmall, textNormal, textLarge, "
      "textTitle. Font roles: fontBody, fontDisplay - load them with "
      "IGraphics::LoadFont before use. Inner padding: padding.");
    pViewport->AddChild(new PaletteControl(area, theme), area);
  }

  // Phase A prototypes: footswitch designs and Boolean toggle candidates.
  {
    const IRECT area = nextRow(
      206.f, "Prototype: footswitch designs",
      "Phase A candidates for docs/plans/ui-kit-followup.md, left off / right on. A: round "
      "stomp cap with a metal collar and travel; B: rounded rectangular stomp pad; C: hex "
      "threaded-nut silhouette. Each carries an optional label and optional LED whose on-state "
      "hotspot stays white in both modes.");
    struct DesignSpec
    {
      const char* caption;
      galah::gallery::FootswitchPrototype::Design design;
    };
    const DesignSpec designs[] = {
      {"A - stomp cap + collar", galah::gallery::FootswitchPrototype::Design::CapCollar},
      {"B - rounded stomp pad", galah::gallery::FootswitchPrototype::Design::StompPad},
      {"C - threaded nut", galah::gallery::FootswitchPrototype::Design::ThreadedNut},
    };
    const float groupWidth = std::min(240.f, area.W() / 3.f);
    const float switchWidth = 96.f;
    const float switchHeight = 126.f;

    for (int index = 0; index < 3; ++index)
    {
      const float groupLeft = area.L + static_cast<float>(index) * groupWidth;
      const IRECT captionRect(groupLeft, area.T, groupLeft + groupWidth - 8.f, area.T + 18.f);
      pViewport->AddChild(new ITextControl(captionRect, designs[index].caption,
                                           IText(theme.textSmall, EAlign::Near, theme.dimText)
                                             .WithFont(theme.fontBody)),
                          captionRect);

      const float top = area.T + 22.f;
      const IRECT offRect(groupLeft, top, groupLeft + switchWidth, top + switchHeight);
      const IRECT onRect(offRect.R + 10.f, top, offRect.R + 10.f + switchWidth,
                         top + switchHeight);
      const IRECT offCaption(offRect.L, offRect.B + 4.f, offRect.R, offRect.B + 20.f);
      const IRECT onCaption(onRect.L, onRect.B + 4.f, onRect.R, onRect.B + 20.f);
      const IText stateText =
        IText(theme.textSmall, EAlign::Center, theme.dimText).WithFont(theme.fontBody);
      pViewport->AddChild(new ITextControl(offCaption, "off", stateText), offCaption);
      pViewport->AddChild(new ITextControl(onCaption, "on", stateText), onCaption);
      pViewport->AddChild(new galah::gallery::FootswitchPrototype(
                            offRect, designs[index].design, theme, "Bypass", true, false),
                          offRect);
      pViewport->AddChild(new galah::gallery::FootswitchPrototype(
                            onRect, designs[index].design, theme, "Bypass", true, true),
                          onRect);
    }
  }

  // Phase A prototypes: optional label/LED variants on the cap + collar design.
  {
    const IRECT area = nextRow(
      168.f, "Prototype: footswitch options",
      "Optional label and LED variants on the cap + collar design: bare, label only, LED only "
      "and label + LED. The switch itself shows engaged state with an accent ring; the LED is "
      "an optional extra indicator.");
    struct VariantSpec
    {
      const char* caption;
      bool label;
      bool led;
    };
    const VariantSpec variants[] = {
      {"bare", false, false},
      {"label only", true, false},
      {"LED only", false, true},
      {"label + LED", true, true},
    };
    const float cellWidth = std::min(180.f, area.W() / 4.f);
    const float switchWidth = 96.f;
    const float switchHeight = 118.f;

    for (int index = 0; index < 4; ++index)
    {
      const float cellLeft = area.L + static_cast<float>(index) * cellWidth;
      const IRECT captionRect(cellLeft, area.T, cellLeft + cellWidth - 8.f, area.T + 18.f);
      pViewport->AddChild(new ITextControl(captionRect, variants[index].caption,
                                           IText(theme.textSmall, EAlign::Near, theme.dimText)
                                             .WithFont(theme.fontBody)),
                          captionRect);
      const IRECT switchRect(cellLeft, area.T + 22.f, cellLeft + switchWidth,
                             area.T + 22.f + switchHeight);
      pViewport->AddChild(
        new galah::gallery::FootswitchPrototype(
          switchRect, galah::gallery::FootswitchPrototype::Design::CapCollar, theme,
          variants[index].label ? "Bypass" : "", variants[index].led, index == 3),
        switchRect);
    }
  }

  // Phase A prototypes: Boolean toggle candidates.
  {
    const IRECT area = nextRow(
      196.f, "Prototype: Boolean toggle candidates",
      "Phase A candidates for the default Boolean control, off / on. Pill switch: compact "
      "track with a sliding white knob (leading candidate for the toggle element). "
      "Checkbox/tick: rounded box with a check glyph. IconToggle: configurable on/off glyphs "
      "with optional label, also planned as icon_toggle and the footer Mono/Stereo control. "
      "Clicks hit the whole control bounds.");
    const float columnWidth = std::min(240.f, area.W() / 3.f);
    const float controlWidth = 208.f;
    const float rowHeight = 32.f;
    const IText stateText =
      IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody);

    const auto addColumnTitle = [&](float left, const char* title)
    {
      const IRECT rect(left, area.T, left + columnWidth - 8.f, area.T + 18.f);
      pViewport->AddChild(new ITextControl(rect, title,
                                           IText(theme.textSmall, EAlign::Near, theme.text)
                                             .WithFont(theme.fontBody)),
                          rect);
    };
    const auto addStateLabel = [&](float left, float top, const char* text)
    {
      const IRECT rect(left, top, left + 34.f, top + rowHeight);
      pViewport->AddChild(new ITextControl(rect, text, stateText), rect);
    };

    // Pill switch.
    {
      const float left = area.L;
      addColumnTitle(left, "Pill switch");
      const float top = area.T + 24.f;
      addStateLabel(left, top, "off");
      addStateLabel(left, top + rowHeight + 10.f, "on");
      const IRECT offRect(left + 36.f, top, left + 36.f + controlWidth, top + rowHeight);
      const IRECT onRect(left + 36.f, top + rowHeight + 10.f, left + 36.f + controlWidth,
                         top + 2.f * rowHeight + 10.f);
      pViewport->AddChild(
        new galah::gallery::PillTogglePrototype(offRect, theme, "Bypass", false), offRect);
      pViewport->AddChild(
        new galah::gallery::PillTogglePrototype(onRect, theme, "Bypass", true), onRect);
    }

    // Checkbox/tick.
    {
      const float left = area.L + columnWidth;
      addColumnTitle(left, "Checkbox / tick");
      const float top = area.T + 24.f;
      addStateLabel(left, top, "off");
      addStateLabel(left, top + rowHeight + 10.f, "on");
      const IRECT offRect(left + 36.f, top, left + 36.f + controlWidth, top + rowHeight);
      const IRECT onRect(left + 36.f, top + rowHeight + 10.f, left + 36.f + controlWidth,
                         top + 2.f * rowHeight + 10.f);
      pViewport->AddChild(
        new galah::gallery::CheckTogglePrototype(offRect, theme, "Bypass", false), offRect);
      pViewport->AddChild(
        new galah::gallery::CheckTogglePrototype(onRect, theme, "Bypass", true), onRect);
    }

    // IconToggle (with label and a compact footer-style pair).
    {
      const float left = area.L + 2.f * columnWidth;
      addColumnTitle(left, "IconToggle");
      const float top = area.T + 24.f;
      addStateLabel(left, top, "off");
      addStateLabel(left, top + rowHeight + 10.f, "on");
      const IRECT offRect(left + 36.f, top, left + 36.f + controlWidth, top + rowHeight);
      const IRECT onRect(left + 36.f, top + rowHeight + 10.f, left + 36.f + controlWidth,
                         top + 2.f * rowHeight + 10.f);
      pViewport->AddChild(new galah::gallery::IconTogglePrototype(
                            offRect, theme, galah::iplug::kIconFauPhase,
                            galah::iplug::kIconFauPhase, "Phase Invert", false),
                          offRect);
      pViewport->AddChild(new galah::gallery::IconTogglePrototype(
                            onRect, theme, galah::iplug::kIconFauPhase,
                            galah::iplug::kIconFauPhase, "Phase Invert", true),
                          onRect);

      const float compactTop = top + 2.f * rowHeight + 24.f;
      const IRECT compactCaption(left, compactTop, left + 120.f, compactTop + 26.f);
      pViewport->AddChild(new ITextControl(compactCaption, "footer (icon only)",
                                           IText(theme.textSmall, EAlign::Near, theme.dimText)
                                             .WithFont(theme.fontBody)),
                          compactCaption);
      const IRECT monoRect(left + 122.f, compactTop, left + 170.f, compactTop + 26.f);
      const IRECT stereoRect(left + 178.f, compactTop, left + 226.f, compactTop + 26.f);
      pViewport->AddChild(new galah::gallery::IconTogglePrototype(
                            monoRect, theme, galah::iplug::kIconFauMono,
                            galah::iplug::kIconFauStereo, "", false),
                          monoRect);
      pViewport->AddChild(new galah::gallery::IconTogglePrototype(
                            stereoRect, theme, galah::iplug::kIconFauMono,
                            galah::iplug::kIconFauStereo, "", true),
                          stereoRect);
    }
  }

  // Product chrome placeholder (header/footer geometry shared by the host).
  {
    const IRECT area = nextRow(
      210.f, "galah::iplug::ProductChromePlaceholderControl",
      "(bounds, theme, scale = 1, showFooter = true). Non-interactive product chrome "
      "placeholder: header strip with its centered preset field and, for the standalone app, "
      "the footer strip with status readout, input Mono/Stereo glyph and settings glyph; "
      "geometry comes from ProductHeaderBounds/ProductFooterBounds/Theme::chrome.");
    const IRECT chromeRect(area.L, area.T, std::min(area.L + 540.f, area.R),
                           std::min(area.B, area.T + 185.f));
    pViewport->AddChild(
      new galah::iplug::ProductChromePlaceholderControl(chromeRect, theme, 1.f, true), chromeRect);
  }

  // Preset dropdown and preset browser modal.
  {
    const IRECT area = nextRow(
      130.f, "galah::iplug::PresetDropdownControl / PresetMenuModal",
      "(bounds, theme); SetName(name); OnOpen. PresetMenuModal(bounds, panelBounds, theme): "
      "SetPresets(entries, current); OnLoad/OnSave/OnDelete. The header field opens the "
      "searchable preset browser with save, delete and close actions.");
    const IRECT dropdownRect(area.L, area.T, std::min(area.L + 260.f, area.R), area.T + 26.f);
    const IRECT captionRect(area.L, dropdownRect.B + 10.f, area.R, dropdownRect.B + 30.f);
    auto* caption = new ITextControl(captionRect, "click the preset field to browse",
                                     IText(theme.textSmall, EAlign::Near, theme.dimText)
                                       .WithFont(theme.fontBody));
    mPresetDropdown = new galah::iplug::PresetDropdownControl(dropdownRect, theme);
    mPresetDropdown->SetName("Default");
    mPresetDropdown->OnOpen = [this, caption]()
    {
      if (mPresetModal == nullptr)
        return;

      mPresetModal->ResetForOpen();
      mModalStack.Open(mPresetModal);
      caption->SetStr("preset browser opened");
      caption->SetDirty(false);
    };
    pViewport->AddChild(mPresetDropdown, dropdownRect);
    pViewport->AddChild(caption, captionRect);
  }

  // Draw and text helpers.
  {
    const IRECT area = nextRow(
      150.f, "Text and draw helpers",
      "FitText(g, value, text, maxWidth) ellipsizes text to fit; Utf8PrefixBytes(text, "
      "maxBytes) keeps the longest valid prefix; FramedButtonRect(bounds, thickness) insets a "
      "1 px frame so it lands on the nominal rect; InsetTextEntryRect(bounds, xInset, yInset) "
      "keeps an entry inside its field; WithTextEntryColors(text, theme) styles the entry.");
    pViewport->AddChild(new TextHelpersControl(area, theme), area);
  }

  // Parameter fields: continuous, stepped enum, unit, display scale, unbounded.
  {
    const IRECT area = nextRow(
      180.f, "galah::iplug::ParameterField",
      "(ParameterDesc desc, const Theme& theme). Draw(g, bounds); ValueBounds(bounds); "
      "OpenEditor(IControl& owner, bounds) opens a text entry or an enum menu; "
      "CompleteText(str) and CompleteMenu(menu) handle the result; OnChange callback.");
    std::vector<galah::ParameterDesc> descs;

    galah::ParameterDesc gain;
    gain.id = "gain";
    gain.name = "Gain";
    gain.minValue = -60.0;
    gain.maxValue = 12.0;
    gain.unit = "dB";
    descs.push_back(gain);

    galah::ParameterDesc mode;
    mode.id = "mode";
    mode.name = "Mode";
    mode.minValue = 0.0;
    mode.maxValue = 2.0;
    mode.flags = galah::ParameterFlags::Stepped;
    mode.valueLabels = {"Low", "Mid", "High"};
    descs.push_back(mode);

    galah::ParameterDesc frequency;
    frequency.id = "freq";
    frequency.name = "Frequency";
    frequency.minValue = 20.0;
    frequency.maxValue = 20000.0;
    frequency.defaultValue = 440.0;
    frequency.unit = "Hz";
    descs.push_back(frequency);

    galah::ParameterDesc mix;
    mix.id = "mix";
    mix.name = "Mix";
    mix.minValue = 0.0;
    mix.maxValue = 1.0;
    mix.defaultValue = 0.5;
    mix.displayScale = 100.0;
    mix.unit = "%";
    descs.push_back(mix);

    galah::ParameterDesc drive;
    drive.id = "drive";
    drive.name = "Drive";
    drive.defaultValue = 1.0;
    descs.push_back(drive);

    pViewport->AddChild(new FieldInspectorControl(area, theme, std::move(descs)), area);
  }

  // Text entry.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::TextEntryControl",
      "(bounds, text, theme, placeholder = \"\"); SetText(text); Text(); OnChange(text). "
      "One-line themed input with a dimmed placeholder; clicking opens iPlug's drawn text "
      "entry with the theme's field colors.");
    const IRECT entryRect(area.L, area.T, std::min(area.L + 320.f, area.R), area.T + 30.f);
    const IRECT captionRect(area.L, entryRect.B + 8.f, area.R, entryRect.B + 26.f);
    auto* pCaption = new ITextControl(
      captionRect, "type me...",
      IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody));
    pViewport->AddChild(pCaption, captionRect);
    auto* pEntry = new galah::iplug::TextEntryControl(entryRect, "", theme, "type here");
    pEntry->OnChange = [pCaption](const char* text)
    {
      pCaption->SetStr(text);
      pCaption->SetDirty(false);
    };
    pViewport->AddChild(pEntry, entryRect);
  }

  // Menu field.
  {
    const IRECT area = nextRow(
      110.f, "galah::iplug::MenuFieldControl",
      "(bounds, text, theme); SetItems(items); SetValue(value); SetEmptyLabel(text); "
      "OnChange(value). A themed field that picks one fixed option through iPlug's popup "
      "menu, so a document cannot be given an id that does not exist.");
    const IRECT fieldRect(area.L, area.T, std::min(area.L + 240.f, area.R), area.T + 26.f);
    auto* pMenu = new galah::iplug::MenuFieldControl(
      fieldRect,
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme);
    pMenu->SetItems({"option A", "option B", "option C"});
    pMenu->SetValue("option B");
    pViewport->AddChild(pMenu, fieldRect);
  }

  // Color swatches.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::ColorSwatchControl",
      "(bounds, color); SetColor(color); Color(); OnClick. A color chip that shows its hex "
      "code, used by color editors to open a picker.");
    const IColor colors[] = {theme.accent, theme.panel, theme.danger, theme.dimText};
    float x = area.L;

    for (const IColor& color : colors)
    {
      const IRECT swatchRect(x, area.T, x + 90.f, area.T + 26.f);
      pViewport->AddChild(new galah::iplug::ColorSwatchControl(swatchRect, color), swatchRect);
      x += 98.f;
    }
  }

  // Parameter slider styles.
  {
    const IRECT area = nextRow(
      160.f, "galah::iplug::SliderControl",
      "(bounds, paramIdx, label, theme, style = Default). Slider styles: Default (horizontal), "
      "Vertical, Bipolar (centred fill) and Bipolar Vertical; label and display value stay "
      "inside the control bounds and dragging anywhere on the track updates the parameter.");
    const float horizontalWidth = std::min(280.f, area.W() * 0.52f);
    const float verticalWidth = std::min(74.f, (area.W() - horizontalWidth - 24.f) * 0.5f);
    const float halfHeight = (area.H() - 8.f) * 0.5f;
    const IRECT defaultRect(area.L, area.T, area.L + horizontalWidth, area.T + 44.f);
    const IRECT bipolarRect(area.L, area.T + halfHeight + 8.f, area.L + horizontalWidth,
                            area.T + halfHeight + 8.f + 44.f);
    const IRECT verticalRect(area.L + horizontalWidth + 12.f, area.T,
                             area.L + horizontalWidth + 12.f + verticalWidth, area.B);
    const IRECT bipolarVerticalRect(verticalRect.R + 8.f, area.T,
                                    verticalRect.R + 8.f + verticalWidth, area.B);
    pViewport->AddChild(
      new galah::iplug::SliderControl(defaultRect, kKnobGain, "Gain", theme,
                                      galah::iplug::SliderControl::kDefaultStyle),
      defaultRect);
    pViewport->AddChild(
      new galah::iplug::SliderControl(bipolarRect, kKnobTone, "Tone", theme,
                                      galah::iplug::SliderControl::kBipolarStyle),
      bipolarRect);
    pViewport->AddChild(
      new galah::iplug::SliderControl(verticalRect, kKnobMix, "Mix", theme,
                                      galah::iplug::SliderControl::kVerticalStyle),
      verticalRect);
    pViewport->AddChild(
      new galah::iplug::SliderControl(bipolarVerticalRect, kKnobTone, "Tone", theme,
                                      galah::iplug::SliderControl::kBipolarVerticalStyle),
      bipolarVerticalRect);
  }

  // Action button.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::ActionButtonControl",
      "(bounds, action, label, theme, color, textStyle, ellipsize = true, corners = All). A "
      "flat action button; corners can square the inner sides when buttons are joined into a "
      "strip.");
    const IRECT buttonRect = area.GetFromTop(34.f).GetFromLeft(std::min(220.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        buttonRect, [this](IControl*) { mModalStack.Open(mModal); }, "action", theme,
        theme.accent,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // Flag button.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::FlagButtonControl",
      "(bounds, paramIdx, label, theme, onColor, offColor, textStyle). Parameter-bound toggle "
      "drawn as a filled rounded flag; kNoParameter makes it toggle itself.");
    const IRECT buttonRect = area.GetFromTop(34.f).GetFromLeft(std::min(220.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::FlagButtonControl(
        buttonRect, kNoParameter, "flag", theme, theme.accent, theme.panel,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // Mode toggle.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::ModeToggleControl",
      "(bounds, paramIdx, offIcon, onIcon, offLabel, onLabel, theme, onColor, offColor, "
      "textStyle, iconStyle). A toggle where the icon and the label both switch with the "
      "state.");
    const IRECT buttonRect = area.GetFromTop(34.f).GetFromLeft(std::min(220.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ModeToggleControl(
        buttonRect, kNoParameter, "M", "S", "MONO", "STEREO", theme, theme.accent,
        theme.panel,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody),
        IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // Icon button.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::IconButtonControl",
      "(bounds, action, icon, textStyle, hoverColor). Borderless glyph button: the text style "
      "supplies the size, font and normal color, hoverColor applies while the mouse is over "
      "it. DrawGlyph() is shared with controls that draw their own affordances.");
    constexpr float kSize = 28.f;
    const IText iconText =
      IText(theme.textLarge, EAlign::Center, theme.dimText).WithFont(galah::iplug::kRemixIconFont);
    const char* icons[] = {galah::iplug::kIconRiSettings3Line, galah::iplug::kIconRiPencilLine,
                           galah::iplug::kIconRiDeleteBinLine, galah::iplug::kIconRiCloseFill};
    IRECT column = area;

    for (const char* icon : icons)
    {
      const IRECT buttonRect(column.L, column.T, column.L + kSize, column.T + kSize);
      pViewport->AddChild(
        new galah::iplug::IconButtonControl(buttonRect, [](IControl*) {}, icon, iconText,
                                           theme.text),
        buttonRect);
      column = column.GetReducedFromLeft(kSize + 6.f);
    }
  }

  // Disabled state.
  {
    const IRECT area = nextRow(
      130.f, "Disabled state",
      "SetDisabled(true) on any clickable control blocks its input and dims its drawing through "
      "iPlug's disabled blend; the bounds stay the same so the layout does not move.");
    const IText buttonText =
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
    const IText iconText = IText(theme.textNormal, EAlign::Center, theme.dimText)
                             .WithFont(galah::iplug::kRemixIconFont);

    IRECT row = area.GetFromTop(32.f);
    const IRECT actionRect = row.GetFromLeft(130.f);
    row = row.GetReducedFromLeft(138.f);
    const IRECT actionOffRect = row.GetFromLeft(130.f);
    row = row.GetReducedFromLeft(138.f);
    const IRECT flagOffRect = row.GetFromLeft(130.f);
    row = row.GetReducedFromLeft(138.f);
    const IRECT iconOffRect = row.GetFromLeft(28.f);

    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(actionRect, [](IControl*) {}, "enabled", theme,
                                           theme.accent, buttonText),
      actionRect);
    auto* pActionOff = new galah::iplug::ActionButtonControl(
      actionOffRect, [](IControl*) {}, "disabled", theme, theme.accent, buttonText);
    pActionOff->SetDisabled(true);
    pViewport->AddChild(pActionOff, actionOffRect);
    auto* pFlagOff = new galah::iplug::FlagButtonControl(
      flagOffRect, kNoParameter, "flag", theme, theme.accent, theme.panel, buttonText);
    pFlagOff->SetDisabled(true);
    pViewport->AddChild(pFlagOff, flagOffRect);
    auto* pIconOff = new galah::iplug::IconButtonControl(
      iconOffRect, [](IControl*) {}, galah::iplug::kIconRiSettings3Line, iconText, theme.text);
    pIconOff->SetDisabled(true);
    pViewport->AddChild(pIconOff, iconOffRect);

    IRECT row2 = IRECT(area.L, area.T + 44.f, area.R, area.T + 74.f);
    const IRECT sliderOffRect = row2.GetFromLeft(240.f);
    row2 = row2.GetReducedFromLeft(248.f);
    const IRECT entryOffRect = row2.GetFromLeft(240.f);

    auto* pSliderOff = new galah::iplug::SliderControl(sliderOffRect, kKnobGain, "Gain", theme);
    pSliderOff->SetDisabled(true);
    pViewport->AddChild(pSliderOff, sliderOffRect);
    auto* pEntryOff = new galah::iplug::TextEntryControl(entryOffRect, "", theme, "disabled");
    pEntryOff->SetDisabled(true);
    pViewport->AddChild(pEntryOff, entryOffRect);
  }

  // Icon fonts.
  {
    const IRECT area = nextRow(
      70.f, "Icon fonts (kRemixIconFont, kFontaudioFont)",
      "Every glyph of both fonts is exposed as a constant (IconsRemix.h, "
      "IconsFontaudio.h); load the TTFs with IGraphics::LoadFont before drawing them.");

    IRECT iconRow = area.GetFromTop(24.f);
    const auto addIcons = [&](const std::vector<const char*>& icons, const char* font,
                             const IColor& color)
    {
      constexpr float kIconWidth = 24.f;

      for (const char* icon : icons)
      {
        const IRECT iconRect = iconRow.GetFromLeft(kIconWidth);
        pViewport->AddChild(
          new ITextControl(iconRect, icon,
                           IText(theme.textNormal, EAlign::Center, color).WithFont(font)),
          iconRect);
        iconRow = iconRow.GetReducedFromLeft(kIconWidth + 2.f);
      }

      iconRow = iconRow.GetReducedFromLeft(10.f);
    };

    addIcons({galah::iplug::kIconRiSettings3Line, galah::iplug::kIconRiPencilLine,
              galah::iplug::kIconRiDeleteBinLine, galah::iplug::kIconRiFolderAddLine,
              galah::iplug::kIconRiMagicLine},
             galah::iplug::kRemixIconFont, theme.text);
    addIcons({galah::iplug::kIconFauCaretLeft, galah::iplug::kIconFauCaretRight,
              galah::iplug::kIconFauPlay, galah::iplug::kIconFauPowerswitch,
              galah::iplug::kIconFauWaveform},
             galah::iplug::kFontaudioFont, theme.dimText);
  }

  // Label styles.
  {
    const IRECT area = nextRow(
      116.f, "Label styles",
      "Body, Display, Caption, Body Left, Body Right, Caption Left, Caption Right and Readout "
      "are Label element styles rendered through the same UiElementFactory mapping.");
    const float gap = 8.f;
    const float cellWidth = (area.W() - 3.f * gap) / 4.f;
    const float cellHeight = std::min(36.f, (area.H() - gap) * 0.5f);
    const float bottomTop = area.T + cellHeight + gap;

    for (int column = 0; column < 4; ++column)
    {
      const float left = area.L + static_cast<float>(column) * (cellWidth + gap);
      const IRECT top(left, area.T, left + cellWidth, area.T + cellHeight);
      const IRECT bottom(left, bottomTop, left + cellWidth, bottomTop + cellHeight);
      static const char* const kTopText[] = {"Body", "Display", "Caption", "Body Left"};
      static const char* const kBottomText[] = {"Body Right", "Caption Left", "Caption Right",
                                                "Readout"};
      const char* topText = kTopText[column];
      const char* bottomText = kBottomText[column];
      IText topStyle = IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody);
      IText bottomStyle = topStyle;

      if (column == 1)
        topStyle = IText(theme.textTitle, EAlign::Center, theme.text).WithFont(theme.fontDisplay);
      else if (column == 2)
        topStyle = IText(theme.textSmall, EAlign::Center, theme.dimText).WithFont(theme.fontBody);
      else if (column == 3)
        topStyle = IText(theme.textNormal, EAlign::Near, theme.text).WithFont(theme.fontBody);

      if (column == 0)
        bottomStyle = IText(theme.textNormal, EAlign::Far, theme.text).WithFont(theme.fontBody);
      else if (column == 1)
        bottomStyle =
          IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody);
      else if (column == 2)
        bottomStyle = IText(theme.textSmall, EAlign::Far, theme.dimText).WithFont(theme.fontBody);

      pViewport->AddChild(new ITextControl(top, topText, topStyle), top);

      if (column == 3)
        pViewport->AddChild(new galah::iplug::ReadoutLabelControl(bottom, "Readout", theme),
                            bottom);
      else
        pViewport->AddChild(new ITextControl(bottom, bottomText, bottomStyle), bottom);
    }
  }

  // Dial knob styles.
  {
    const IRECT area = nextRow(
      150.f, "galah::iplug::DialKnobControl",
      "(bounds, paramIdx, theme, label = \"\", style = DEFAULT_STYLE, valueIsEditable = "
      "false, valueInWidget = false, direction = Vertical, knobStyle = Default). Knob styles: "
      "Default, Ticks (radial marks), Stepped (value labels around the dial) and Bipolar "
      "(zero-centred arc); an action-based overload takes an IActionFunction.");
    const IVStyle knobStyle = DEFAULT_STYLE.WithShowLabel(true)
                                .WithShowValue(true)
                                .WithLabelText(IText(theme.textSmall, EAlign::Center,
                                                     theme.dimText)
                                                 .WithFont(theme.fontBody))
                                .WithValueText(IText(theme.textSmall, EAlign::Center,
                                                     theme.text)
                                                 .WithFont(theme.fontBody))
                                .WithColor(kX1, theme.dimText);

    const float width = area.W() / 4.f;
    const IRECT knobGain(area.L, area.T, area.L + width, area.B);
    const IRECT knobMix(area.L + width, area.T, area.L + 2.f * width, area.B);
    const IRECT knobMode(area.L + 2.f * width, area.T, area.L + 3.f * width, area.B);
    const IRECT knobTone(area.L + 3.f * width, area.T, area.R, area.B);
    pViewport->AddChild(
      new galah::iplug::DialKnobControl(knobGain, kKnobGain, theme, "Gain", knobStyle, false,
                                        false, EDirection::Vertical, 0),
      knobGain);
    pViewport->AddChild(
      new galah::iplug::DialKnobControl(knobMix, kKnobMix, theme, "Mix", knobStyle, false, false,
                                        EDirection::Vertical, 1),
      knobMix);
    pViewport->AddChild(
      new galah::iplug::DialKnobControl(knobMode, kKnobStepped, theme, "Mode", knobStyle, false,
                                        false, EDirection::Vertical, 2),
      knobMode);
    pViewport->AddChild(
      new galah::iplug::DialKnobControl(knobTone, kKnobTone, theme, "Tone", knobStyle, false,
                                        false, EDirection::Vertical, 3),
      knobTone);
  }

  // Rotary selector.
  {
    const IRECT area = nextRow(
      170.f, "galah::iplug::RotarySelectorControl",
      "(bounds, paramIdx, theme, labels). Discrete stepped rotary selector with detent marks "
      "and a label per position; clicking a label or dragging around the dial snaps to the "
      "nearest position. Element type selector.");
    const IRECT selectorRect(area.L, area.T, area.L + 170.f, area.B);
    pViewport->AddChild(
      new galah::iplug::RotarySelectorControl(
        selectorRect, kSelector, theme, {"Clean", "Crunch", "Dirty", "Fuzz"}),
      selectorRect);
  }

  // Pedal footswitch (latching and action-bound) and LED.
  {
    const IRECT area = nextRow(
      150.f, "galah::iplug::FootswitchControl / LedControl",
      "(bounds, paramIdx, theme) toggles its parameter on click; (bounds, action, theme) is the "
      "momentary Action style for host actions such as tap tempo. LedControl(bounds, paramIdx, "
      "theme, invert = false) lights while on; invert flips it for a bypass parameter.");
    const IRECT switchRect(area.L, area.T, area.L + 90.f, area.T + 90.f);
    const IRECT actionRect(area.L + 112.f, area.T, area.L + 202.f, area.T + 90.f);
    const IRECT ledRect(area.L + 224.f, area.T + 25.f, area.L + 264.f, area.T + 65.f);
    const IRECT captionRect(area.L, area.T + 98.f, area.R, area.B);
    auto* caption = new ITextControl(captionRect, "action footswitch: click to tap tempo",
                                     IText(theme.textSmall, EAlign::Near, theme.dimText)
                                       .WithFont(theme.fontBody));
    auto taps = std::make_shared<int>(0);
    pViewport->AddChild(new galah::iplug::FootswitchControl(switchRect, kFootswitch, theme),
                       switchRect);
    pViewport->AddChild(
      new galah::iplug::FootswitchControl(
        actionRect,
        [caption, taps]()
        {
          ++(*taps);
          const std::string text = "tap action fired " + std::to_string(*taps) + " time(s)";
          caption->SetStr(text.c_str());
          caption->SetDirty(false);
        },
        theme),
      actionRect);
    pViewport->AddChild(new galah::iplug::LedControl(ledRect, kFootswitch, theme), ledRect);
    pViewport->AddChild(caption, captionRect);
  }

  // Gain meter styles and tuner display.
  {
    const IRECT area = nextRow(
      160.f, "galah::iplug::GainMeterControl / TunerControl",
      "(bounds, label, style, theme, ..., meterStyle = Default): Default stereo vertical, Mono, "
      "Horizontal and Compact styles. TunerControl(bounds, theme, label): SetPitch(frequencyHz, "
      "level) draws the nearest note, a centre-zero cents needle and an in-tune indicator; a "
      "product feeds it from pitch_detector output parameters.");
    const IVStyle meterStyle = DEFAULT_STYLE.WithShowValue(false).WithLabelText(
      IText(theme.textSmall, EAlign::Center, theme.dimText).WithFont(theme.fontBody));
    const IRECT defaultRect(area.L, area.T, area.L + 72.f, area.T + 150.f);
    const IRECT monoRect(area.L + 84.f, area.T, area.L + 132.f, area.T + 150.f);
    const IRECT horizontalRect(area.L + 144.f, area.T, area.L + 300.f, area.T + 54.f);
    const IRECT compactRect(area.L + 144.f, area.T + 66.f, area.L + 300.f, area.T + 90.f);
    const IRECT tunerRect(area.L + 316.f, area.T, std::min(area.L + 516.f, area.R), area.B);

    auto* defaultMeter =
      new galah::iplug::GainMeterControl(defaultRect, "OUT", meterStyle, theme);
    auto* monoMeter = new galah::iplug::GainMeterControl(
      monoRect, "MONO", meterStyle, theme, galah::iplug::MeterScaleSide::Left,
      static_cast<float>(galah::iplug::meter::kLowRangeDb),
      static_cast<float>(galah::iplug::meter::kHighRangeDb),
      static_cast<float>(galah::iplug::meter::kIdealLowDb),
      static_cast<float>(galah::iplug::meter::kIdealHighDb),
      galah::iplug::GainMeterControl::kMonoStyle);
    auto* horizontalMeter = new galah::iplug::GainMeterControl(
      horizontalRect, "HORIZ", meterStyle, theme, galah::iplug::MeterScaleSide::Left,
      static_cast<float>(galah::iplug::meter::kLowRangeDb),
      static_cast<float>(galah::iplug::meter::kHighRangeDb),
      static_cast<float>(galah::iplug::meter::kIdealLowDb),
      static_cast<float>(galah::iplug::meter::kIdealHighDb),
      galah::iplug::GainMeterControl::kHorizontalStyle);
    auto* compactMeter = new galah::iplug::GainMeterControl(
      compactRect, "", meterStyle, theme, galah::iplug::MeterScaleSide::Left,
      static_cast<float>(galah::iplug::meter::kLowRangeDb),
      static_cast<float>(galah::iplug::meter::kHighRangeDb),
      static_cast<float>(galah::iplug::meter::kIdealLowDb),
      static_cast<float>(galah::iplug::meter::kIdealHighDb),
      galah::iplug::GainMeterControl::kCompactStyle);
    mMeters = {defaultMeter, monoMeter, horizontalMeter, compactMeter};
    pViewport->AddChild(defaultMeter, defaultRect);
    pViewport->AddChild(monoMeter, monoRect);
    pViewport->AddChild(horizontalMeter, horizontalRect);
    pViewport->AddChild(compactMeter, compactRect);
    mTuner = new galah::iplug::TunerControl(tunerRect, theme, "TUNER");
    pViewport->AddChild(mTuner, tunerRect);
  }

  // Rounded tab switch.
  {
    const IRECT area = nextRow(
      120.f, "galah::iplug::OuterRoundedTabSwitchControl",
      "(bounds, action or paramIdx, options, label, style, shape, direction). Rounds both "
      "corners of the outer segments so a tab group matches the other Galah controls.");
    const IVStyle tabStyle = DEFAULT_STYLE.WithShowLabel(false)
                               .WithShowValue(false)
                               .WithValueText(IText(theme.textNormal, EAlign::Center,
                                                    theme.text)
                                                .WithFont(theme.fontBody))
                               .WithColor(kFG, theme.panel)
                               .WithColor(kPR, theme.accent)
                               .WithColor(kFR, theme.panelBorder)
                               .WithDrawFrame(true)
                               .WithRoundness(0.4f);

    const IRECT tabRow = area.GetFromTop(36.f);
    const IRECT captionRow = area.GetFromTop(36.f).GetReducedFromTop(40.f).GetFromTop(18.f);
    auto* pCaption = new ITextControl(captionRow, "selected: AMP",
                                      IText(theme.textSmall, EAlign::Center, theme.dimText)
                                        .WithFont(theme.fontBody));
    pViewport->AddChild(pCaption, captionRow);
    pViewport->AddChild(
      new galah::iplug::OuterRoundedTabSwitchControl(
        tabRow,
        [pCaption](IControl* pControl)
        {
          static const char* kNames[] = {"AMP", "SPLIT", "BYPASS"};
          const int index = static_cast<galah::iplug::OuterRoundedTabSwitchControl*>(pControl)
                              ->GetSelectedIdx();
          pCaption->SetStr(kNames[std::clamp(index, 0, 2)]);
          pCaption->SetDirty(false);
        },
        {"AMP", "SPLIT", "BYPASS"}, "", tabStyle),
      tabRow);
  }

  // Segment strip.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::SegmentStripControl",
      "(bounds, paramIdx, textStyle, theme, onColor, offColor). Abstract base: a label plus "
      "joined segments. Subclass it and provide NumSegments, StripLabel, SegmentLabel, "
      "IsSegmentActive and ActivateSegment.");
    const IRECT stripRect = area.GetFromTop(30.f).GetFromLeft(std::min(260.f, area.W()));
    pViewport->AddChild(
      new DemoSegmentStrip(stripRect, theme,
                           IText(theme.textSmall, EAlign::Center, theme.text)
                             .WithFont(theme.fontBody)),
      stripRect);
  }

  // Choice strip: segments bound to a stepped parameter, custom labels.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::ChoiceStripControl",
      "(bounds, paramIdx, textStyle, theme, labels, stripLabel = {}). A concrete "
      "SegmentStripControl bound to one stepped parameter; the labels are the caller's, so "
      "\"A/B\" can read \"Clean/Dirty\".");
    const IRECT stripRect = area.GetFromTop(30.f).GetFromLeft(std::min(260.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ChoiceStripControl(
        stripRect, kChoice,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme,
        {"Clean", "Crunch", "Dirty"}, "mode"),
      stripRect);
  }

  // Toggle switch: the physical multi-position toggle.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::ToggleSwitchControl",
      "(bounds, paramIdx, theme, labels). A chrome bezel and bat lever bound to one stepped "
      "parameter: the lever rests at the active position, clicking a label selects it and "
      "clicking the bezel advances.");
    const IRECT switchRect = area.GetFromTop(56.f).GetFromLeft(std::min(220.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ToggleSwitchControl(switchRect, kChoice, theme, {"Low", "Mid", "High"}),
      switchRect);
  }

  // Split button.
  {
    const IRECT area = nextRow(
      80.f, "galah::iplug::SplitButtonControl",
      "(bounds, paramIdx, label, theme, onColor, offColor, textStyle, iconStyle, editIcon, "
      "settingsFunc, toggleFunc = nullptr). A label half plus a narrow edit half; the edit "
      "half opens the settings.");
    const IRECT splitRect = area.GetFromTop(30.f).GetFromLeft(std::min(320.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::SplitButtonControl(
        splitRect, kNoParameter, "split", theme, theme.accent, theme.panel,
        IText(theme.textSmall, EAlign::Near, theme.text).WithFont(theme.fontBody),
        IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody), "E",
        [this](IControl*) { mModalStack.Open(mModal); }),
      splitRect);
  }

  // List control.
  {
    const IRECT area = nextRow(
      160.f, "galah::iplug::ListControl",
      "(bounds, theme, items, iconFont = nullptr); SetFilter(query); SetItems(items); "
      "SetSelected(id); OnSelect(id). A grouped, vertically scrollable list: flat rows with "
      "hover and selection highlights, optional icon glyphs, group headers, and the panel as "
      "the only chrome. One control draws and hit-tests every row.");
    std::vector<galah::iplug::ListItem> items = {
      {"gain", "gain", "Utility", false, galah::iplug::kIconRiEqualizerLine},
      {"gain_db", "gain_db", "Utility", false, galah::iplug::kIconRiEqualizerLine},
      {"delay", "delay", "Utility", false, galah::iplug::kIconRiTimerLine},
      {"delay_ms", "delay_ms", "Utility", false, galah::iplug::kIconRiTimerLine},
      {"svf", "svf", "Filters", false, galah::iplug::kIconRiFilter3Line},
      {"mixer2", "mixer2", "Routing", false, galah::iplug::kIconRiMergeCellsHorizontal},
      {"mixer4", "mixer4", "Routing", false, galah::iplug::kIconRiMergeCellsHorizontal},
      {"downmix", "downmix", "Routing", false, galah::iplug::kIconRiContractLeftLine},
      {"upmix", "upmix", "Routing", false, galah::iplug::kIconRiExpandLeftLine},
      {"nam_model", "nam_model", "Models", false, galah::iplug::kIconRiCpuLine},
      {"ir", "ir", "Models", false, galah::iplug::kIconRiSoundModuleLine},
    };
    auto* pList = new galah::iplug::ListControl(area, theme, std::move(items),
                                               galah::iplug::kRemixIconFont);
    pList->SetSelected("gain");
    pViewport->AddChild(pList, area);
  }

  // Modal stack.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::ModalPopupControl",
      "(bounds, panelBounds, theme = DefaultDarkTheme()); SetEscapeAction(fn); "
      "SetDefaultAction(fn); SetModalStack(&stack). ModalStack owns the layer order: "
      "Open(modal), Close(modal), Toggle(modal), CloseAll(). Children are added from the "
      "attach callback, once the container is attached.");
    const IRECT buttonRect = area.GetFromTop(30.f).GetFromLeft(std::min(160.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        buttonRect, [this](IControl*) { mModalStack.Open(mModal); }, "open modal", theme,
        theme.panel,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // Confirm modal.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::ConfirmModal",
      "(bounds, panelBounds, theme); Show(title, body, confirmLabel, onConfirm). A reusable "
      "confirmation on the shared modal stack with a danger-styled confirm and a cancel; one "
      "instance is reused by swapping its text and callback.");
    const IRECT buttonRow = area.GetFromTop(30.f);
    const float width = std::min(150.f, 0.5f * (buttonRow.W() - 8.f));
    const IRECT dangerRect(buttonRow.L, buttonRow.T, buttonRow.L + width, buttonRow.B);
    const IRECT primaryRect(dangerRect.R + 8.f, buttonRow.T, dangerRect.R + 8.f + width,
                            buttonRow.B);
    const IRECT captionRect(area.L, buttonRow.B + 8.f, area.R, buttonRow.B + 26.f);
    auto* pCaption = new ITextControl(captionRect, "not confirmed yet",
                                      IText(theme.textSmall, EAlign::Near, theme.dimText)
                                        .WithFont(theme.fontBody));
    pViewport->AddChild(pCaption, captionRect);
    const IText buttonText =
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        dangerRect,
        [this, pCaption](IControl*)
        {
          mConfirm->Show("Delete something?", "This example has nothing to delete.",
                         "DELETE",
                         [pCaption]()
                         {
                           pCaption->SetStr("confirmed (danger)");
                           pCaption->SetDirty(false);
                         });
          mModalStack.Open(mConfirm);
        },
        "open danger", theme, theme.panel, buttonText),
      dangerRect);
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        primaryRect,
        [this, pCaption](IControl*)
        {
          mConfirm->Show("Apply changes?", "Nothing is actually changed here.", "APPLY",
                         [pCaption]()
                         {
                           pCaption->SetStr("confirmed (primary)");
                           pCaption->SetDirty(false);
                         },
                         galah::iplug::ConfirmModal::Kind::Primary);
          mModalStack.Open(mConfirm);
        },
        "open primary", theme, theme.panel, buttonText),
      primaryRect);
  }

  // Info modal.
  {
    const IRECT area = nextRow(
      90.f, "galah::iplug::InfoModal",
      "(bounds, panelBounds, theme); Show(title, body). A read-only dialog on the shared modal "
      "stack: a multi-line body and one close button. NodeCatalog::NodeTypeInfoText builds the "
      "text from a type's description and its parameters.");
    const IRECT buttonRect = area.GetFromTop(30.f).GetFromLeft(std::min(160.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        buttonRect,
        [this](IControl*)
        {
          mInfo->Show("switch",
                      "gates input into one of N outputs\n\n"
                      "select - Select [0..7] (stepped)\n"
                      "outputs - Outputs [2..8] (stepped) (rebuilds the graph)");
          mModalStack.Open(mInfo);
        },
        "open info", theme, theme.panel,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // Theme editor modal.
  {
    const IRECT area = nextRow(
      110.f, "galah::iplug::ThemeModal",
      "(bounds, panelBounds, theme, UiTheme& target, fontFamilies, onChange). Edits a product "
      "document's theme - mode, fonts, type scale and the eight palette colors through "
      "IGraphics::PromptForColor - and reports each change by key.");
    const IRECT buttonRect = area.GetFromTop(30.f).GetFromLeft(std::min(160.f, area.W()));
    pViewport->AddChild(
      new galah::iplug::ActionButtonControl(
        buttonRect,
        [this](IControl*)
        {
          if (!mThemeTarget.palette)
            mThemeTarget.palette = galah::iplug::UiPalette{};
          if (!mThemeTarget.sizes)
            mThemeTarget.sizes = galah::iplug::UiTypeScale{};
          mThemeModal->SyncFromTarget();
          mModalStack.Open(mThemeModal);
        },
        "open theme", theme, theme.panel,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)),
      buttonRect);
  }

  // File selector: filename label plus browse button.
  {
    const IRECT area = nextRow(
      70.f, "galah::iplug::FileSelectorControl",
      "(bounds, theme, textStyle, browseLabel, onBrowse, path = {}). A filename label plus a "
      "browse button; SetPath refreshes the displayed name and tooltip. The host supplies the "
      "browse callback (usually a native file dialog).");
    const IRECT selectorRect = area.GetFromTop(36.f).GetFromLeft(std::min(320.f, area.W()));
    auto* selector = new galah::iplug::FileSelectorControl(
      selectorRect, theme,
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), "Browse...",
      nullptr, "models/Plexi Clean.nam");
    selector->SetOnBrowse([selector]()
    {
      selector->SetPath(selector->Path().empty() ? "models/Plexi Clean.nam" : "");
    });
    pViewport->AddChild(selector, selectorRect);
  }

  // Graph canvas over the demo document.
  {
    const IRECT area = nextRow(
      300.f, "GraphCanvasControl",
      "(bounds, GraphDocument& document, const NodeCatalog& catalog, const Theme& theme). "
      "Callbacks: OnStructureChanged, OnParameterChanged(node, parameter, value), "
      "OnRequestFile(node, stateKey, extension). NodeCatalog(registry, types) resolves ports "
      "and parameters per type. Audio and control sockets sit on short stems outside the "
      "node; wires route around nodes and show their delete control on hover. Requires the "
      "Remix Icon font.");
    pViewport->AddChild(
      new galah::iplug::GraphCanvasControl(area, mDemoDocument, *mDemoCatalog, theme), area);
  }

  // The modal is attached last so it draws above everything else.
  const IRECT panelBounds(bounds.MW() - 230.f, bounds.MH() - 100.f, bounds.MW() + 230.f,
                          bounds.MH() + 100.f);
  mModal = new GalleryModalControl(bounds, panelBounds, theme);
  pGraphics->AttachControl(mModal);
  mModal->SetModalStack(&mModalStack);
  mModal->Hide(true);

  mConfirm = new galah::iplug::ConfirmModal(bounds, panelBounds, theme);
  pGraphics->AttachControl(mConfirm);
  mConfirm->SetModalStack(&mModalStack);
  mConfirm->Hide(true);

  mInfo = new galah::iplug::InfoModal(bounds, panelBounds, theme);
  pGraphics->AttachControl(mInfo);
  mInfo->SetModalStack(&mModalStack);
  mInfo->Hide(true);

  const IRECT themePanelBounds(bounds.MW() - 340.f, bounds.MH() - 200.f, bounds.MW() + 340.f,
                                bounds.MH() + 200.f);
  mThemeModal = new galah::iplug::ThemeModal(
    bounds, themePanelBounds, theme, mThemeTarget,
    {"IBMPlexSans", "SpaceGrotesk", "Roboto-Regular"}, [](const std::string&) {});
  pGraphics->AttachControl(mThemeModal);
  mThemeModal->SetModalStack(&mModalStack);
  mThemeModal->Hide(true);

  const IRECT presetPanelBounds(bounds.MW() - 230.f, bounds.MH() - 240.f,
                                bounds.MW() + 230.f, bounds.MH() + 240.f);
  mPresetModal =
    new galah::iplug::PresetMenuModal(bounds, presetPanelBounds, theme);
  mPresetModal->SetPresets(
    {{"Default", false}, {"Glass Clean", true}, {"Crunch", true}, {"Lead", true}},
    "Default");
  mPresetModal->OnLoad = [this](const std::string& name)
  {
    if (mPresetDropdown != nullptr)
      mPresetDropdown->SetName(name);
  };
  mPresetModal->OnSave = [](const std::string& name) { return !name.empty(); };
  mPresetModal->OnDelete = [](const std::string&) {};
  pGraphics->AttachControl(mPresetModal);
  mPresetModal->SetModalStack(&mModalStack);
  mPresetModal->Hide(true);

  // The row list knows its height only once every row is built.
  pViewport->SetContentHeight(y);
  pViewport->ScrollTo(0.f);
}
