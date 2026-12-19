#include "ControlGallery.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/Delay.h"
#include "galah/GainProcessor.h"
#include "galah/ProcessorRegistry.h"
#include "galah/SvfProcessor.h"

#include "galahiplug/GraphCanvasControl.h"
#include "galahiplug/WindowChrome.h"

namespace
{
constexpr float kPanelGap = 8.f;
constexpr float kSectionTitleHeight = 26.f;

/** A few real Galah processors so the graph canvas has something to show. */
galah::ProcessorRegistry MakeDemoRegistry()
{
  galah::ProcessorRegistry registry;

  registry.Register("gain", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::GainProcessor>(galah::ChannelLayout::Mono); });
  registry.Register("svf", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::SvfProcessor>(); });
  registry.Register("delay", [](const galah::NodeDesc&)
                    { return std::make_unique<galah::DelayProcessor>(48000); });

  return registry;
}

const std::vector<galah::iplug::NodeTypeSource>& DemoTypes()
{
  static const std::vector<galah::iplug::NodeTypeSource> types = {{"gain"}, {"svf"}, {"delay"}};
  return types;
}

::iplug::igraphics::IVStyle MakeButtonStyle(const galah::iplug::Theme& theme)
{
  return ::iplug::igraphics::DEFAULT_STYLE.WithShowValue(false)
    .WithShowLabel(true)
    .WithLabelText(::iplug::igraphics::IText(theme.textNormal, ::iplug::igraphics::EAlign::Center,
                                            theme.text)
                     .WithFont(theme.fontBody))
    .WithColor(::iplug::igraphics::kFG, theme.nodeFill)
    .WithColor(::iplug::igraphics::kX1, theme.nodeBorder)
    .WithColor(::iplug::igraphics::kPR, theme.nodeBorder)
    .WithColor(::iplug::igraphics::kFR, theme.panelBorder)
    .WithDrawFrame(true);
}

/** The shared dark theme with the font roles this gallery demonstrates. */
galah::iplug::Theme MakeGalleryTheme()
{
  galah::iplug::Theme theme = galah::iplug::DefaultDarkTheme();
  theme.fontBody = "IBMPlexSans";
  theme.fontDisplay = "SpaceGrotesk";
  return theme;
}

/** Attaches a panel with a title and returns the rect left for its content. */
::iplug::igraphics::IRECT AttachSection(::iplug::igraphics::IGraphics* pGraphics,
                                       const ::iplug::igraphics::IRECT& area, const char* title,
                                       const galah::iplug::Theme& theme)
{
  pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(area, theme));
  pGraphics->AttachControl(new ::iplug::igraphics::ITextControl(
    area.GetFromTop(kSectionTitleHeight).GetPadded(-12.f, 0.f, -12.f, 0.f), title,
    ::iplug::igraphics::IText(theme.textNormal, ::iplug::igraphics::EAlign::Near, theme.text)
      .WithFont(theme.fontBody)));
  return area.GetReducedFromTop(kSectionTitleHeight).GetPadded(-12.f);
}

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
   *  panel from the current theme values instead of a hard-coded number. */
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
      {"background", mTheme.background}, {"backdrop", mTheme.backdrop},
      {"panel", mTheme.panel},           {"panelBorder", mTheme.panelBorder},
      {"header", mTheme.header},         {"text", mTheme.text},
      {"dimText", mTheme.dimText},       {"accent", mTheme.accent},
      {"danger", mTheme.danger},         {"inputFill", mTheme.inputFill},
      {"inputText", mTheme.inputText},   {"nodeFill", mTheme.nodeFill},
      {"nodeHeader", mTheme.nodeHeader}, {"nodeBorder", mTheme.nodeBorder},
      {"wire", mTheme.wire},             {"selection", mTheme.selection},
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
      const ::iplug::igraphics::IRECT swatch = cell.GetFromLeft(18.f).GetPadded(0.f, 4.f, 0.f, 4.f);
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
  static constexpr int kSwatchCount = 16;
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
    g.FillRoundRect(mTheme.nodeFill, button, 4.f);
    g.DrawRoundRect(mTheme.nodeBorder, galah::iplug::FramedButtonRect(button), 4.f, nullptr, 1.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textSmall, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontBody),
               "FramedButtonRect", button);

    const ::iplug::igraphics::IRECT field(button.R + 10.f, y + 4.f, mRECT.R, y + 30.f);
    g.FillRoundRect(mTheme.inputFill, field, 3.f);
    const ::iplug::igraphics::IRECT entry = galah::iplug::InsetTextEntryRect(field);
    g.DrawRect(mTheme.wire, entry, nullptr, 1.f);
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
  : SegmentStripControl(bounds, {kNoParameter}, textStyle, theme, theme.accent, theme.nodeFill)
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
        AddChildControl(new ::iplug::igraphics::IVButtonControl(
          CloseButtonRect(), [this](::iplug::igraphics::IControl*) { Hide(true); },
          galah::iplug::kIconRiCloseFill,
          MakeButtonStyle(mTheme).WithLabelText(
            ::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                     mTheme.text)
              .WithFont(galah::iplug::kRemixIconFont))));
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
void ControlGallery::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int numIn = NInChansConnected();
  const int numOut = NOutChansConnected();

  for (int channel = 0; channel < numOut; ++channel)
  {
    const int source = std::min(channel, numIn - 1);

    for (int frame = 0; frame < nFrames; ++frame)
      outputs[channel][frame] = source >= 0 ? inputs[source][frame] : 0;
  }
}
#endif

void ControlGallery::OnIdle()
{
  if (mMeter == nullptr)
    return;

  // A slow breathing level so the meter demo moves without any audio.
  mPhase += 0.08;
  const double level = 0.5 + 0.5 * std::sin(mPhase);
  mMeter->SetValue(level, 0);
  mMeter->SetValue(level * 0.75, 1);
  mMeter->SetDirty(false);
}

void ControlGallery::Layout(IGraphics* pGraphics)
{
  // Layout re-runs on every resize: keep the resizer from the first call and
  // rebuild everything above it.
  if (pGraphics->NControls() == 0)
    pGraphics->AttachCornerResizer(EUIResizerMode::Size, true);
  else
    pGraphics->RemoveControls(1);

  mModalStack.Clear();
  mModal = nullptr;
  mMeter = nullptr;

  const galah::iplug::Theme& theme = mTheme;

#ifdef OS_WIN
  galah::iplug::ApplyDarkTitleBar(pGraphics->GetWindow());
#endif

  pGraphics->AttachPanelBackground(theme.background);
  pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
  pGraphics->LoadFont("IBMPlexSans", IBMPLEXSANS_FN);
  pGraphics->LoadFont("SpaceGrotesk", SPACEGROTESK_FN);
  pGraphics->LoadFont(galah::iplug::kRemixIconFont, REMIXICON_FN);
  pGraphics->LoadFont(galah::iplug::kFontaudioFont, FONTAUDIO_FN);
  pGraphics->AttachPopupMenuControl();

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
  pGraphics->AttachControl(new ITextControl(header.GetPadded(-12.f, 0.f, -12.f, 0.f),
                                           "galahiplug component preview",
                                           IText(theme.textSmall, EAlign::Far, theme.dimText)
                                             .WithFont(theme.fontBody)));

  const float columnWidth = body.W() * 0.5f - kPanelGap * 0.5f;
  IRECT left = body.GetFromLeft(columnWidth);
  IRECT right = body.GetReducedFromLeft(columnWidth + kPanelGap);

  const float paletteHeight =
    PaletteControl::PreferredHeight(theme) + kSectionTitleHeight + 24.f + 8.f;
  const IRECT paletteArea = left.GetFromTop(paletteHeight);
  left = left.GetReducedFromTop(paletteHeight + kPanelGap);
  const IRECT textArea = left.GetFromTop(190.f);
  left = left.GetReducedFromTop(190.f + kPanelGap);
  const IRECT fieldsArea = left.GetFromTop(198.f);
  left = left.GetReducedFromTop(198.f + kPanelGap);
  const IRECT buttonsArea = left;

  const IRECT knobsArea = right.GetFromTop(146.f);
  right = right.GetReducedFromTop(146.f + kPanelGap);
  const IRECT tabsArea = right.GetFromTop(190.f);
  right = right.GetReducedFromTop(190.f + kPanelGap);
  const IRECT modalArea = right.GetFromTop(96.f);
  right = right.GetReducedFromTop(96.f + kPanelGap);
  const IRECT canvasArea = right;

  // Theme palette and typography.
  {
    const IRECT content = AttachSection(pGraphics, paletteArea, "Theme", theme);
    pGraphics->AttachControl(new PaletteControl(content, theme));
  }

  // Draw and text helpers.
  {
    const IRECT content = AttachSection(pGraphics, textArea, "Draw & text helpers", theme);
    pGraphics->AttachControl(new TextHelpersControl(content, theme));
  }

  // Parameter fields: continuous, stepped enum, unit, display scale, unbounded.
  {
    const IRECT content = AttachSection(pGraphics, fieldsArea, "Parameter fields", theme);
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

    pGraphics->AttachControl(new FieldInspectorControl(content, theme, std::move(descs)));
  }

  // Button family: action, flag toggle and mode toggle, side by side.
  {
    const IRECT content = AttachSection(pGraphics, buttonsArea, "Buttons", theme);
    const IText buttonText =
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
    const IText iconText =
      IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody);

    const float height = std::min(34.f, content.H());
    const float width = (content.W() - 2.f * 6.f) / 3.f;
    const IRECT actionRect(content.L, content.T, content.L + width, content.T + height);
    const IRECT flagRect(actionRect.R + 6.f, content.T, actionRect.R + 6.f + width,
                         content.T + height);
    const IRECT modeRect(flagRect.R + 6.f, content.T, flagRect.R + 6.f + width,
                         content.T + height);

    pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
      actionRect, [this](IControl*) { mModalStack.Open(mModal); }, "action", theme,
      theme.accent, buttonText));
    pGraphics->AttachControl(new galah::iplug::FlagButtonControl(
      flagRect, kNoParameter, "flag", theme, theme.accent, theme.nodeFill, buttonText));
    pGraphics->AttachControl(new galah::iplug::ModeToggleControl(
      modeRect, kNoParameter, "M", "S", "MONO", "STEREO", theme, theme.accent, theme.nodeFill,
      buttonText, iconText));

    // Icon-font rows: the same glyphs the kit exposes as constants.
    IRECT iconRow(content.L, content.T + 40.f, content.R, content.T + 58.f);
    const auto attachIcons = [&](const std::vector<const char*>& icons, const char* font,
                                 const IColor& color)
    {
      constexpr float kIconWidth = 24.f;

      for (const char* icon : icons)
      {
        pGraphics->AttachControl(new ITextControl(
          iconRow.GetFromLeft(kIconWidth), icon,
          IText(theme.textNormal, EAlign::Center, color).WithFont(font)));
        iconRow = iconRow.GetReducedFromLeft(kIconWidth + 2.f);
      }

      iconRow = iconRow.GetReducedFromLeft(10.f);
    };

    attachIcons({galah::iplug::kIconRiSettings3Line, galah::iplug::kIconRiPencilLine,
                 galah::iplug::kIconRiDeleteBinLine, galah::iplug::kIconRiFolderAddLine,
                 galah::iplug::kIconRiMagicLine},
                galah::iplug::kRemixIconFont, theme.text);
    attachIcons({galah::iplug::kIconFauCaretLeft, galah::iplug::kIconFauCaretRight,
                 galah::iplug::kIconFauPlay, galah::iplug::kIconFauPowerswitch,
                 galah::iplug::kIconFauWaveform},
                galah::iplug::kFontaudioFont, theme.dimText);
  }

  // Dial knobs bound to real parameters, with a live gain meter beside them.
  {
    const IRECT content = AttachSection(pGraphics, knobsArea, "Knobs and meter", theme);
    const IVStyle knobStyle = DEFAULT_STYLE.WithShowLabel(true)
                                .WithShowValue(true)
                                .WithLabelText(IText(theme.textSmall, EAlign::Center,
                                                     theme.dimText)
                                                 .WithFont(theme.fontBody))
                                .WithValueText(IText(theme.textSmall, EAlign::Center,
                                                     theme.text)
                                                 .WithFont(theme.fontBody))
                                .WithColor(kX1, theme.wire);
    const IVStyle meterStyle = DEFAULT_STYLE.WithShowValue(false).WithLabelText(
      IText(theme.textSmall, EAlign::Center, theme.dimText).WithFont(theme.fontBody));

    mMeter = new galah::iplug::GainMeterControl(content.GetFromRight(78.f), "OUT", meterStyle,
                                               theme);
    pGraphics->AttachControl(mMeter);

    const IRECT knobArea = content.GetReducedFromRight(88.f);
    const float width = knobArea.W() / 3.f;
    const IRECT knobGain(knobArea.L, knobArea.T, knobArea.L + width, knobArea.B);
    const IRECT knobMix(knobArea.L + width, knobArea.T, knobArea.L + 2.f * width, knobArea.B);
    const IRECT knobTone(knobArea.L + 2.f * width, knobArea.T, knobArea.R, knobArea.B);
    pGraphics->AttachControl(
      new galah::iplug::DialKnobControl(knobGain, kKnobGain, theme, "Gain", knobStyle));
    pGraphics->AttachControl(
      new galah::iplug::DialKnobControl(knobMix, kKnobMix, theme, "Mix", knobStyle));
    pGraphics->AttachControl(
      new galah::iplug::DialKnobControl(knobTone, kKnobTone, theme, "Tone", knobStyle));
  }

  // Switch controls: tab switch, segment strip and split button.
  {
    const IRECT content = AttachSection(pGraphics, tabsArea, "Switches", theme);
    const IVStyle tabStyle = DEFAULT_STYLE.WithShowLabel(false)
                               .WithShowValue(false)
                               .WithValueText(IText(theme.textNormal, EAlign::Center,
                                                    theme.text)
                                                .WithFont(theme.fontBody))
                               .WithColor(kFG, theme.nodeFill)
                               .WithColor(kPR, theme.selection)
                               .WithColor(kFR, theme.panelBorder)
                               .WithDrawFrame(true)
                               .WithRoundness(0.4f);

    IRECT column = content;
    const IRECT tabRow = column.GetFromTop(36.f);
    column = column.GetReducedFromTop(40.f);
    const IRECT captionRow = column.GetFromTop(18.f);
    column = column.GetReducedFromTop(22.f);
    const IRECT stripRow = column.GetFromTop(30.f);
    column = column.GetReducedFromTop(36.f);
    const IRECT splitRow = column.GetFromTop(30.f);

    auto* pCaption = new ITextControl(captionRow, "selected: AMP",
                                     IText(theme.textSmall, EAlign::Center, theme.dimText)
                                       .WithFont(theme.fontBody));
    pGraphics->AttachControl(pCaption);
    pGraphics->AttachControl(new galah::iplug::OuterRoundedTabSwitchControl(
      tabRow,
      [pCaption](IControl* pControl)
      {
        static const char* kNames[] = {"AMP", "SPLIT", "BYPASS"};
        const int index = static_cast<galah::iplug::OuterRoundedTabSwitchControl*>(pControl)
                            ->GetSelectedIdx();
        pCaption->SetStr(kNames[std::clamp(index, 0, 2)]);
        pCaption->SetDirty(false);
      },
      {"AMP", "SPLIT", "BYPASS"}, "", tabStyle));

    pGraphics->AttachControl(new DemoSegmentStrip(
      stripRow, theme, IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)));

    pGraphics->AttachControl(new galah::iplug::SplitButtonControl(
      splitRow, kNoParameter, "split", theme, theme.accent, theme.nodeFill,
      IText(theme.textSmall, EAlign::Near, theme.text).WithFont(theme.fontBody),
      IText(theme.textNormal, EAlign::Center, theme.text).WithFont(theme.fontBody), "E",
      [this](IControl*) { mModalStack.Open(mModal); }));
  }

  // Modal stack.
  {
    const IRECT content = AttachSection(pGraphics, modalArea, "Modal stack", theme);
    pGraphics->AttachControl(new IVButtonControl(
      content.GetFromTop(30.f).GetFromLeft(std::min(160.f, content.W())),
      [this](IControl*) { mModalStack.Open(mModal); }, "open modal", MakeButtonStyle(theme)));
    pGraphics->AttachControl(new ITextControl(
      content.GetReducedFromTop(34.f),
      "Theme-colored backdrop, panel, border and focus ring.", 
      IText(theme.textSmall, EAlign::Near, theme.dimText)));
  }

  // Graph canvas over the demo document.
  {
    const IRECT content = AttachSection(pGraphics, canvasArea, "Graph canvas", theme);
    pGraphics->AttachControl(
      new galah::iplug::GraphCanvasControl(content, mDemoDocument, *mDemoCatalog, theme));
  }

  // The modal is attached last so it draws above everything else.
  const IRECT panelBounds(bounds.MW() - 230.f, bounds.MH() - 100.f, bounds.MW() + 230.f,
                          bounds.MH() + 100.f);
  mModal = new GalleryModalControl(bounds, panelBounds, theme);
  pGraphics->AttachControl(mModal);
  mModal->SetModalStack(&mModalStack);
  mModal->Hide(true);
}
