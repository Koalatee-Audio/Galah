#include "GalahLab.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphState.h"

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/ProcessorRegistry.h"
#include "galahhost/ArchiveResources.h"
#include "galahiplug/ChoiceControls.h"
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/Controls.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/GraphCanvasControl.h"
#include "galahiplug/InfoModal.h"
#include "galahiplug/MenuFieldControl.h"
#include "galahiplug/ProductChrome.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/WindowChrome.h"

#include "LabRegistry.h"
#include "resources/resource.h"

#ifdef OS_WIN
#include <windows.h>
#endif

namespace
{
constexpr int kMaxBlockSize = 1024;

constexpr int kCanvasTag = 9000;
constexpr int kStatusTag = 9001;
constexpr int kFileLabelTag = 9002;

// Messages from the Wasm UI module to the DSP module.
constexpr int kGraphMessage = 1001;
constexpr int kParameterMessage = 1002;

struct ParameterMessage
{
  double value = 0.0;
  char path[96] = {};
};

/** ASCII-lowercased copy, for case-insensitive extension checks. */
std::string Lowercase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

  return text;
}

/** Full path of a resource file (by file name) next to the document, or an
 *  empty path when it does not exist. */
std::filesystem::path FindResourceFile(const std::filesystem::path& documentPath,
                                        const std::string& name)
{
  if (documentPath.empty() || name.empty())
    return {};

  std::error_code error;
  const std::filesystem::path resources = documentPath.parent_path() / "resources";
  const std::string wanted = Lowercase(name);

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::recursive_directory_iterator(resources, error))
  {
    if (!entry.is_regular_file())
      continue;

    if (Lowercase(entry.path().filename().string()) == wanted)
      return entry.path();
  }

  return {};
}

bool AutoRecalibrateEnabled(const galah::NodeDesc& node)
{
  if (node.typeId != "level_normalize")
    return false;

  for (const galah::ParameterValue& parameter : node.parameters)
  {
    if (parameter.id == "auto_recalibrate")
      return parameter.value >= 0.5;
  }

  return false;
}

/** Display label of one exposed node row in the sidebar order list. */
std::string ExposedNodeLabel(const galah::NodeDesc& node)
{
  if (galah::IsExposedNodeType(node.typeId))
    return galah::ExposedNodeDisplayName(node);

  if (galah::IsFileExposedNodeType(node.typeId))
    return galah::ExposedFileDisplayName(node);

  return galah::ExposedActionDisplayName(node);
}

/** Icon matching the exposed node's role (parameter, output, file, action). */
const char* ExposedNodeIcon(const galah::NodeDesc& node)
{
  if (galah::IsExposedNodeType(node.typeId))
    return node.typeId == "exposed_output" ? galah::iplug::kIconRiEyeLine
                                           : galah::iplug::kIconRiEqualizerLine;

  if (galah::IsFileExposedNodeType(node.typeId))
    return galah::iplug::kIconRiFolderOpenLine;

  return galah::iplug::kIconRiFlashlightLine;
}

std::vector<galah::iplug::ListItem> BuildExposedItems(
  const galah::iplug::GraphDocument& document)
{
  std::vector<galah::iplug::ListItem> items;

  for (const std::uint64_t id : document.ExposedNodeIds())
  {
    const galah::NodeDesc* node = document.Node(id);

    if (node == nullptr)
      continue;

    galah::iplug::ListItem item;
    item.id = std::to_string(id);
    item.label = ExposedNodeLabel(*node);
    item.icon = ExposedNodeIcon(*node);
    items.push_back(std::move(item));
  }

  return items;
}

// Left sidebar geometry shared by the graph palette and the main canvas. The
// divider sits in the gap between the two rounded panels.
constexpr float kHeaderHeight = 44.f;
// iPlug's corner resizer wins hit testing over ordinary controls in its
// bottom-right square; the lab reserves that much footer width for the
// settings cog so the handle never blocks it.
constexpr float kCornerResizerSize = 20.f;
constexpr float kDefaultSidebarWidth = 190.f;
constexpr float kMinSidebarWidth = 150.f;
constexpr float kSidebarGap = 8.f;

/** Editor body between the app header and the product-style footer. */
IRECT LabBodyBounds(const IRECT& bounds, const galah::iplug::Theme& theme)
{
  const IRECT footer = galah::iplug::ProductFooterBounds(bounds, theme);
  return bounds.GetReducedFromTop(kHeaderHeight).GetReducedFromBottom(footer.H()).GetPadded(-8.f);
}

/**
 * Persistent mouse handle for the divider between the left block and main
 * content. It owns the drag gesture and stays attached across layout rebuilds,
 * so live resizing never deletes the captured control mid-drag. Its bounds
 * cover the body so the visual overlay can draw the divider line unclipped;
 * only the narrow divider strip is hit-testable.
 */
class SidebarResizeInputControl final : public IControl
{
public:
  using DragFunc = std::function<void(float)>;

  SidebarResizeInputControl(const IRECT& bounds, DragFunc onDrag)
  : IControl(bounds)
  , mOnDrag(std::move(onDrag))
  {
  }

  void SetDivider(float centerX, float minCenterX, float maxCenterX)
  {
    mDividerX = centerX;
    mMinCenterX = minCenterX;
    mMaxCenterX = maxCenterX;
  }

  float DividerX() const { return mDragging ? mDragX : mDividerX; }
  bool IsDragging() const { return mDragging; }
  bool IsHovered() const { return mMouseIsOver; }

  bool IsHit(float x, float y) const override
  {
    return mRECT.Contains(x, y) && std::abs(x - DividerX()) <= 6.f;
  }

  void Draw(IGraphics& /*g*/) override {}

  void OnMouseDown(float /*x*/, float /*y*/, const IMouseMod& mod) override
  {
    if (!mod.L)
      return;

    mDragging = true;
    mDragX = mDividerX;

    if (IGraphics* ui = GetUI())
    {
      ui->SetMouseCursor(::iplug::igraphics::ECursor::SIZEWE);
      ui->SetAllControlsDirty();
    }

    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float /*dX*/, float /*dY*/,
                   const IMouseMod& /*mod*/) override
  {
    (void)y;

    if (!mDragging)
      return;

    const float next = std::clamp(x, mMinCenterX, mMaxCenterX);

    if (std::abs(next - mDragX) < 0.5f)
      return;

    mDragX = next;

    if (mOnDrag)
      mOnDrag(next);
  }

  void OnMouseUp(float x, float y, const IMouseMod& /*mod*/) override
  {
    (void)y;

    if (!mDragging)
      return;

    mDragging = false;
    mDragX = std::clamp(x, mMinCenterX, mMaxCenterX);

    if (IGraphics* ui = GetUI())
    {
      ui->SetMouseCursor(::iplug::igraphics::ECursor::ARROW);
      ui->SetAllControlsDirty();
    }

    SetDirty(false);

    // The last drag event normally already applied this width; this covers a
    // release coordinate that moved without a preceding drag.
    if (mOnDrag)
      mOnDrag(mDragX);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    IControl::OnMouseOver(x, y, mod);

    if (!mDragging)
      if (IGraphics* ui = GetUI())
      {
        ui->SetMouseCursor(::iplug::igraphics::ECursor::SIZEWE);
        ui->SetAllControlsDirty();
      }

    SetDirty(false);
  }

  void OnMouseOut() override
  {
    IControl::OnMouseOut();

    if (!mDragging)
      if (IGraphics* ui = GetUI())
      {
        ui->SetMouseCursor(::iplug::igraphics::ECursor::ARROW);
        ui->SetAllControlsDirty();
      }

    SetDirty(false);
  }

private:
  DragFunc mOnDrag;
  float mDividerX = 0.f;
  float mDragX = 0.f;
  float mMinCenterX = 0.f;
  float mMaxCenterX = 0.f;
  bool mDragging = false;
};

/**
 * Topmost visual for the divider: a subtle grip at rest and an accent line
 * across the full body while dragging. It ignores the mouse and is recreated
 * above every content control after each live layout pass, so the line never
 * hides behind the panels or product chrome. Modals attached later stay above
 * it.
 */
class SidebarDividerOverlayControl final : public IControl
{
public:
  SidebarDividerOverlayControl(const IRECT& bounds, const galah::iplug::Theme& theme,
                               const SidebarResizeInputControl& input)
  : IControl(bounds)
  , mTheme(theme)
  , mInput(input)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    const float centerX = mInput.DividerX();
    const bool active = mInput.IsDragging() || mInput.IsHovered();

    if (active)
    {
      g.DrawLine(mTheme.accent, centerX, mRECT.T + 2.f, centerX, mRECT.B - 2.f, &mBlend,
                 1.f);
    }

    const IRECT grip(centerX - 2.f, mRECT.MH() - 18.f, centerX + 2.f, mRECT.MH() + 18.f);
    g.FillRoundRect(active ? mTheme.accent : mTheme.panelBorder, grip, 2.f, &mBlend);
  }

private:
  const galah::iplug::Theme& mTheme;
  const SidebarResizeInputControl& mInput;
};

/**
 * Footer status readout: a category-colored Remix icon followed by the
 * message text, fitted to the available footer width.
 */
class StatusReadoutControl final : public IControl
{
public:
  StatusReadoutControl(const IRECT& bounds, const galah::iplug::Theme& theme,
                       GalahLab::StatusCategory category, const std::string& text)
  : IControl(bounds)
  , mTheme(theme)
  , mCategory(category)
  , mText(text)
  {
    mIgnoreMouse = true;
    SetTooltip(mText.c_str());
  }

  void SetStatus(GalahLab::StatusCategory category, const std::string& text)
  {
    mCategory = category;
    mText = text;
    SetTooltip(mText.c_str());
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    if (mText.empty())
      return;

    const char* icon = galah::iplug::kIconRiInformationLine;
    IColor iconColor = mTheme.accent;

    switch (mCategory)
    {
      case GalahLab::StatusCategory::Info:
        icon = galah::iplug::kIconRiInformationLine;
        iconColor = mTheme.accent;
        break;
      case GalahLab::StatusCategory::Success:
        icon = galah::iplug::kIconRiCheckboxCircleLine;
        iconColor = mTheme.success;
        break;
      case GalahLab::StatusCategory::Warning:
        icon = galah::iplug::kIconRiErrorWarningLine;
        iconColor = mTheme.warning;
        break;
      case GalahLab::StatusCategory::Error:
        icon = galah::iplug::kIconRiCloseCircleLine;
        iconColor = mTheme.danger;
        break;
      case GalahLab::StatusCategory::Busy:
        icon = galah::iplug::kIconRiLoader4Line;
        iconColor = mTheme.accent;
        break;
    }

    const float iconWidth = mTheme.textSmall + 8.f;
    // Remix line glyphs sit about 1 px above the middle alignment line
    // compared with Roboto's text body; nudge the icon down to share the
    // text's optical centre.
    const IRECT iconBounds =
      IRECT(mRECT.L, mRECT.T, std::min(mRECT.R, mRECT.L + iconWidth), mRECT.B)
        .GetTranslated(0.f, 1.f);
    g.DrawText(IText(mTheme.textSmall, EAlign::Center, iconColor)
                 .WithFont(galah::iplug::kRemixIconFont),
               icon, iconBounds);
    const IRECT textBounds(mRECT.L + iconWidth, mRECT.T, mRECT.R, mRECT.B);
    const IText textStyle =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    g.DrawText(textStyle,
               galah::iplug::FitText(g, mText.c_str(), textStyle, textBounds.W()).Get(),
               textBounds);
  }

private:
  const galah::iplug::Theme& mTheme;
  GalahLab::StatusCategory mCategory = GalahLab::StatusCategory::Info;
  std::string mText;
};
} // namespace

GalahLab::GalahLab(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
, mTheme(galah::iplug::DefaultDarkTheme())
{
  GetParam(kOutputGain)->InitDouble("Output", 0.0, -24.0, 24.0, 0.1, "dB");

  mCatalog = std::make_unique<galah::iplug::NodeCatalog>(galah::lab::MakeLabRegistry(),
                                                        galah::lab::LabTypes());
  mCatalog->SetSubgraphPortsResolver(
    [this](const galah::NodeDesc& node) { return SubgraphPorts(node); });
  mCatalog->SetSubgraphParametersResolver(
    [this](const galah::NodeDesc& node) { return SubgraphParameters(node); });
  mCatalog->SetSubgraphFileSlotsResolver(
    [this](const galah::NodeDesc& node) { return SubgraphFileSlots(node); });
  mCatalog->SetSubgraphActionSlotsResolver(
    [this](const galah::NodeDesc& node) { return SubgraphActionSlots(node); });

  // Start with a playable in -> gain -> out chain.
  const std::uint64_t initial = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(initial, "gain", 1.0);
  mDocument.SetGraphInput(initial, 0);
  mDocument.SetGraphOutput(initial, 0);
  mDocument.Select(initial);

  // A document in GALAH_LAB_DOCUMENT opens at startup: scripts and captures
  // cannot click the file dialog.
  if (const char* path = std::getenv("GALAH_LAB_DOCUMENT"))
  {
    std::ifstream input(path, std::ios::binary);
    const std::string json{std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>()};
    std::string error;

    if (!mDocument.LoadGraphDocumentJson(json, error))
      DBGMSG("startup document: %s\n", error.c_str());
    else
      mDocumentPath = path;
  }

  CreateTimer();

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  { return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS, GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT)); };

  mLayoutFunc = [&](IGraphics* pGraphics)
  {
    // Size (not Scale) with layoutOnResize re-runs this layout when the window
    // changes size, so the canvas/sidebar ratio follows the window. Layout runs
    // again on every resize, so only the first call attaches the resizer and
    // later calls rebuild everything above it (keeping the captured resizer).
    // The sidebar divider input control is also retained so dragging it can
    // drive live layout rebuilds without losing mouse capture.
    if (pGraphics->NControls() == 0)
    {
      pGraphics->AttachCornerResizer(EUIResizerMode::Size, true, COLOR_TRANSLUCENT, COLOR_BLACK,
                                     COLOR_BLACK, kCornerResizerSize);
      mSidebarDividerInput = nullptr;
    }
    else
    {
      for (int index = pGraphics->NControls() - 1; index >= 0; --index)
      {
        IControl* control = pGraphics->GetControl(index);

        if (control != mSidebarDividerInput)
          pGraphics->RemoveControl(index);
      }
    }

    mModalStack.Clear();
    mConfirm = nullptr;
    mInfo = nullptr;
    mCanvas = nullptr;
    mInputButton = nullptr;
    mMuteButton = nullptr;
    mExposedList = nullptr;
    mExposedUp = nullptr;
    mExposedDown = nullptr;

    const galah::iplug::Theme& theme = mTheme;

#ifdef OS_WIN
    // The system theme is light by default; match the title bar to the UI.
    galah::iplug::ApplyDarkTitleBar(pGraphics->GetWindow(),
                                   theme.mode == galah::iplug::Theme::Mode::Dark);
#endif

    pGraphics->AttachPanelBackground(theme.background);
    // Hover highlights (icon buttons, canvas affordances) need mouse-over events.
    pGraphics->EnableMouseOver(true);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    pGraphics->LoadFont(galah::iplug::kRemixIconFont, REMIXICON_FN);
    pGraphics->LoadFont(galah::iplug::kFontaudioFont, FONTAUDIO_FN);
    const IBitmap badge = pGraphics->LoadBitmap(GALAH_BADGE_FN);

    // In-app pop-up menus, styled to the theme instead of iPlug's white default.
    pGraphics->AttachPopupMenuControl();
    // Drawn text entry, so editing uses the theme's field colors instead of the
    // platform's white edit box.
    pGraphics->AttachTextEntryControl();

    // Global editor shortcuts; an open text entry keeps its own undo and an
    // open modal modal owns the keyboard.
    pGraphics->SetKeyHandlerFunc(
      [this, pGraphics](const IKeyPress& key, bool isUp)
      {
        if (isUp || !key.C || pGraphics->GetControlInTextEntry() != nullptr ||
            mModalStack.Top() != nullptr)
          return false;

        if (key.VK == ::iplug::kVK_Z)
        {
          key.S ? Redo() : Undo();
          return true;
        }

        if (key.VK == ::iplug::kVK_Y)
        {
          Redo();
          return true;
        }

        if (key.VK == ::iplug::kVK_S)
        {
          key.S ? SaveDocumentAs() : SaveDocument();
          return true;
        }

        if (key.VK == ::iplug::kVK_C)
        {
          CopySelectedNode();
          return true;
        }

        if (key.VK == ::iplug::kVK_V)
        {
          PasteNodes();
          return true;
        }

        if (key.VK == ::iplug::kVK_N)
        {
          RequestNewDocument();
          return true;
        }

        if (key.VK == ::iplug::kVK_O)
        {
          RequestLoadDocument();
          return true;
        }

        return false;
      });

    if (IPopupMenuControl* popup = pGraphics->GetPopupMenuControl())
      galah::iplug::ThemePopupMenu(*popup, theme);

    const IRECT bounds = pGraphics->GetBounds();
    const IRECT header = bounds.GetFromTop(kHeaderHeight);
    const IRECT footer = galah::iplug::ProductFooterBounds(bounds, theme);
    const IRECT footerControls(bounds.L, bounds.T, bounds.R - kCornerResizerSize, bounds.B);
    const IRECT body = LabBodyBounds(bounds, theme);
    const float maxSidebarWidth = std::max(kMinSidebarWidth, body.W() * 0.5f);
    mSidebarWidth = std::clamp(mSidebarWidth, kMinSidebarWidth, maxSidebarWidth);
    const IRECT sidebar = body.GetFromLeft(mSidebarWidth);
    const IRECT canvas = body.GetReducedFromLeft(mSidebarWidth + kSidebarGap);
    const float dividerCenterX = body.L + mSidebarWidth + kSidebarGap * 0.5f;
    const float minCenterX = body.L + kMinSidebarWidth + kSidebarGap * 0.5f;
    const float maxCenterX = body.L + maxSidebarWidth + kSidebarGap * 0.5f;

    // The divider's mouse handle lives for the whole editor session; the
    // rest of the layout is rebuilt around it during a drag.
    SidebarResizeInputControl* sidebarInput = nullptr;

    if (mSidebarDividerInput == nullptr)
    {
      auto* input = new SidebarResizeInputControl(
        body,
        [this](float centerX)
        {
          IGraphics* ui = GetUI();

          if (ui == nullptr)
            return;

          const IRECT currentBody = LabBodyBounds(ui->GetBounds(), mTheme);
          const float maxWidth = std::max(kMinSidebarWidth, currentBody.W() * 0.5f);
          const float width = std::clamp(centerX - currentBody.L - kSidebarGap * 0.5f,
                                         kMinSidebarWidth, maxWidth);

          if (std::abs(width - mSidebarWidth) < 0.5f)
            return;

          mSidebarWidth = width;
          LayoutUI(ui);
        });
      mSidebarDividerInput = input;
      pGraphics->AttachControl(input);
      sidebarInput = input;
    }
    else
    {
      sidebarInput = static_cast<SidebarResizeInputControl*>(mSidebarDividerInput);
      const IRECT oldBounds = sidebarInput->GetRECT();

      if (oldBounds.L != body.L || oldBounds.T != body.T || oldBounds.R != body.R ||
          oldBounds.B != body.B)
        sidebarInput->SetRECT(body);
    }

    sidebarInput->SetDivider(dividerCenterX, minCenterX, maxCenterX);

    pGraphics->AttachControl(new galah::iplug::HeaderBackgroundControl(header, theme));
    pGraphics->AttachControl(new galah::iplug::FooterBackgroundControl(footer, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(sidebar, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(canvas, theme));

    const auto attachSidebarDivider = [&]()
    {
      pGraphics->AttachControl(
        new SidebarDividerOverlayControl(body, theme, *sidebarInput));
    };

    // Project actions live in the header; the footer carries the product-style
    // status readout, input test toggle and standalone preferences button.
    constexpr int kHeaderIcons = 7;
    const float headerIconsWidth = kHeaderIcons * 24.f + (kHeaderIcons - 1) * 6.f;
    const IRECT iconArea(header.R - 12.f - headerIconsWidth, header.T + 10.f, header.R - 12.f,
                         header.B - 10.f);

    const IRECT titleArea = header.GetPadded(-12.f, 0.f, -12.f, 0.f);
    pGraphics->AttachControl(new IBitmapControl(titleArea.GetFromLeft(24.f), badge));

    const IRECT titleBounds = titleArea.GetReducedFromLeft(32.f);
    const float titleWidth = std::min(120.f, std::max(0.f, titleBounds.W()));
    pGraphics->AttachControl(new ITextControl(titleBounds.GetFromLeft(titleWidth), "GalahLab",
                                             IText(theme.textTitle, EAlign::Near, theme.text)
                                               .WithFont(theme.fontDisplay)));

    const IRECT fileBounds(titleBounds.L + titleWidth + 10.f, header.T + 10.f,
                           std::max(titleBounds.L + titleWidth + 10.f, iconArea.L - 12.f),
                           header.B - 10.f);
    auto* fileLabel = new ITextControl(
      fileBounds, CurrentFileDisplayText().c_str(),
      IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody));
    fileLabel->SetTooltip(mDocumentPath.empty() ? "Unsaved document"
                                                : galah::iplug::Utf8FromPath(mDocumentPath).c_str());
    pGraphics->AttachControl(fileLabel, kFileLabelTag);

    IRECT iconColumn = iconArea;
    const auto nextIcon = [&iconColumn]()
    {
      const IRECT iconRect = iconColumn.GetFromLeft(24.f);
      iconColumn = iconColumn.GetReducedFromLeft(30.f);
      return iconRect;
    };
    const IText iconText = IText(theme.textNormal, EAlign::Center, theme.dimText)
                             .WithFont(galah::iplug::kRemixIconFont);
    const auto attachHeaderIcon = [&](const char* icon, const char* tooltip,
                                      std::function<void(IControl*)> action)
    {
      auto* button = new galah::iplug::IconButtonControl(nextIcon(), std::move(action), icon,
                                                         iconText, theme.text);
      button->SetTooltip(tooltip);
      pGraphics->AttachControl(button);
    };
    attachHeaderIcon(galah::iplug::kIconRiArrowGoBackLine, "Undo (Ctrl+Z)",
                     [this](IControl*) { Undo(); });
    attachHeaderIcon(galah::iplug::kIconRiArrowGoForwardLine, "Redo (Ctrl+Shift+Z)",
                     [this](IControl*) { Redo(); });
    attachHeaderIcon(galah::iplug::kIconRiFileAddLine, "New document (Ctrl+N)",
                     [this](IControl*) { RequestNewDocument(); });
    attachHeaderIcon(galah::iplug::kIconRiSave3Line, "Save (Ctrl+S)",
                     [this](IControl*) { SaveDocument(); });
    attachHeaderIcon(galah::iplug::kIconRiFileCopy2Line, "Save As... (Ctrl+Shift+S)",
                     [this](IControl*) { SaveDocumentAs(); });
    attachHeaderIcon(galah::iplug::kIconRiFolderOpenLine, "Open document (Ctrl+O)",
                     [this](IControl*) { RequestLoadDocument(); });
    attachHeaderIcon(
      theme.mode == galah::iplug::Theme::Mode::Dark ? galah::iplug::kIconRiSunLine
                                                   : galah::iplug::kIconRiMoonLine,
      theme.mode == galah::iplug::Theme::Mode::Dark ? "Light theme" : "Dark theme",
      [this](IControl*) { mThemeDirty = true; });

    pGraphics->AttachControl(
      new StatusReadoutControl(galah::iplug::ProductStatusBounds(footerControls, theme), theme,
                               mStatusCategory, mStatus),
      kStatusTag);

    const bool inputStereo = mInputStereo.load(std::memory_order_relaxed);
    auto* inputButton = new galah::iplug::IconToggleControl(
      galah::iplug::ProductInputButtonBounds(footerControls, theme), inputStereo,
      [this](bool) { ToggleInputStereo(); }, theme, galah::iplug::kIconFauMono,
      galah::iplug::kIconFauStereo);
    inputButton->SetTooltip(
      inputStereo ? "Test input: stereo feeds both input channels to the graph (click for mono)."
                  : "Test input: mono feeds channel 1 only (click for stereo).");
    pGraphics->AttachControl(inputButton);
    mInputButton = inputButton;

    auto* settingsButton = new galah::iplug::IconButtonControl(
      galah::iplug::ProductSettingsButtonBounds(footerControls, theme),
      [](IControl* pControl)
      {
#ifdef OS_WIN
        // The standalone app owns the preferences dialog: its menu command is
        // the only entry point, so send it directly.
        if (HWND window = GetAncestor(static_cast<HWND>(pControl->GetUI()->GetWindow()),
                                     GA_ROOT))
          SendMessage(window, WM_COMMAND, MAKEWPARAM(ID_PREFERENCES, 0), 0);
#endif
      },
      galah::iplug::kIconRiSettings3Line, iconText, theme.text);
    settingsButton->SetTooltip("Standalone audio and MIDI preferences.");
    pGraphics->AttachControl(settingsButton);

    // Attached last in both modes so it draws above everything else.
    const auto attachConfirm = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 220.f, bounds.MH() - 90.f, bounds.MW() + 220.f,
                              bounds.MH() + 90.f);
      mConfirm = new galah::iplug::ConfirmModal(bounds, panelBounds, theme);
      pGraphics->AttachControl(mConfirm);
      mConfirm->SetModalStack(&mModalStack);
      mConfirm->Hide(true);
    };

    const auto attachInfo = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 280.f, bounds.MH() - 180.f, bounds.MW() + 280.f,
                              bounds.MH() + 180.f);
      mInfo = new galah::iplug::InfoModal(bounds, panelBounds, theme);
      pGraphics->AttachControl(mInfo);
      mInfo->SetModalStack(&mModalStack);
      mInfo->Hide(true);
    };

    auto* canvasControl = new galah::iplug::GraphCanvasControl(canvas.GetPadded(-1.f), mDocument,
                                                               *mCatalog, theme);
    canvasControl->OnStructureChanged = [this]()
    {
      mActiveMaskStale = true;
      mGraphDirty = true;
      mDirty = true;
    };
    canvasControl->OnBeforeEdit = [this](const std::string& key) { PushUndo(key); };
    canvasControl->OnSelectionChanged = [this](std::uint64_t)
    { RefreshExposedSelection(); };
    canvasControl->OnExposureChanged = [this](std::uint64_t)
    {
      mDirty = true;
      RefreshExposedPanel();
      RefreshStatus();
    };
    canvasControl->OnNameChanged = [this](std::uint64_t)
    {
      mDirty = true;
      RefreshExposedPanel();
      RefreshStatus();
    };
    canvasControl->OnNodeMoved = [this](std::uint64_t)
    {
      mDirty = true;
      RefreshStatus();
    };
    canvasControl->OnExposeParameter =
      [this](std::uint64_t nodeId, const std::string& parameterId)
    { ExposeParameter(nodeId, parameterId); };
    canvasControl->OnSyncExposedNode = [this](std::uint64_t exposedId)
    { SyncExposedNode(exposedId); };
    canvasControl->OnExplodeSubgraph = [this](std::uint64_t nodeId)
    { ExplodeSubgraphNode(nodeId); };
    canvasControl->OnParameterChanged =
      [this](std::uint64_t nodeId, const std::string& parameterId, double value)
    {
      ApplyParameterToGraph(nodeId, parameterId, value);
      ApplyPreviewCalculations();
      mAutoCalibrationCheck = true;
      mDirty = true;
    };
    canvasControl->ReadLiveParameter =
      [this](std::uint64_t nodeId, const std::string& parameterId, double& value)
    {
      if (mActiveGraph == nullptr)
        return false;

      const int position = mDocument.IndexOf(nodeId);

      if (position < 0)
        return false;

      const int store = galah::FindParameterIndex(
        *mActiveGraph, "n" + std::to_string(position) + "/" + parameterId);

      if (store < 0)
        return false;

      value = mActiveGraph->GetParameter(store);
      return true;
    };
    canvasControl->OnRequestFile =
      [this](std::uint64_t nodeId, const std::string& stateKey, const std::string& extension)
    { RequestFileForNode(nodeId, stateKey, extension); };
    canvasControl->ListDefaultFiles =
      [this](std::uint64_t, const std::string& extension)
    { return ResourceFiles(extension); };
    canvasControl->OnDefaultFileChosen =
      [this](std::uint64_t nodeId, const std::string& path)
    {
      PushUndo();
      const bool changed =
        path.empty() ? mDocument.RemoveState(nodeId, "default")
                     : mDocument.SetState(nodeId, "default", path);

      if (changed)
      {
        mGraphDirty.store(true, std::memory_order_release);
        mDirty = true;
        SetStatus(StatusCategory::Success,
                  path.empty() ? std::string("default file cleared") : "default: " + path);
        RefreshCanvas();
        RefreshStatus();
      }
    };
    canvasControl->OnRequestInfo = [this](std::uint64_t nodeId)
    {
      const int index = mDocument.IndexOf(nodeId);

      if (index >= 0)
        ShowNodeInfo(mDocument.Description().nodes[static_cast<std::size_t>(index)].typeId);
    };
    canvasControl->OnCalibrateNode = [this](std::uint64_t nodeId) { CalibrateNode(nodeId); };
    canvasControl->OnRequestRemoveNode = [this](std::uint64_t nodeId)
    {
      mConfirm->Show("Remove node?", "The node and its connections are removed.", "DELETE",
                     [this, nodeId]() { RemoveNode(nodeId); });
      mModalStack.Open(mConfirm);
    };
    pGraphics->AttachControl(canvasControl, kCanvasTag);
    mCanvas = canvasControl;

    // Sidebar: exposed-node order list, processor palette and the output gain.
    const std::vector<galah::iplug::NodeTypeSource>& types = galah::lab::LabTypes();
    IRECT column = sidebar.GetPadded(-10.f);
    const IRECT outputArea = column.GetFromBottom(30.f);
    column = column.GetReducedFromBottom(38.f);

    const float exposedSectionHeight = std::clamp(column.H() * 0.32f, 96.f, 200.f);
    const IRECT exposedHeaderArea = column.GetFromTop(20.f);
    column = column.GetReducedFromTop(24.f);
    const IRECT exposedListArea = column.GetFromTop(exposedSectionHeight - 24.f);
    column = column.GetReducedFromTop(exposedSectionHeight - 24.f + 10.f);

    const IRECT searchArea = column.GetFromTop(26.f);
    const IRECT listArea = column.GetReducedFromTop(32.f);

    const IRECT downArea(exposedHeaderArea.R - 20.f, exposedHeaderArea.T, exposedHeaderArea.R,
                         exposedHeaderArea.B);
    const IRECT upArea(downArea.L - 22.f, downArea.T, downArea.L - 2.f, downArea.B);
    const IRECT exposedLabelArea(exposedHeaderArea.L, exposedHeaderArea.T, upArea.L - 4.f,
                                 exposedHeaderArea.B);
    pGraphics->AttachControl(new ITextControl(
      exposedLabelArea, "EXPOSED",
      IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody)));

    auto* upButton = new galah::iplug::IconButtonControl(
      upArea, [this](IControl*) { MoveSelectedExposed(-1); },
      galah::iplug::kIconRiArrowUpLine, iconText, theme.text);
    upButton->SetTooltip("Move the selected exposed node up in the product and host order.");
    pGraphics->AttachControl(upButton);
    mExposedUp = upButton;

    auto* downButton = new galah::iplug::IconButtonControl(
      downArea, [this](IControl*) { MoveSelectedExposed(1); },
      galah::iplug::kIconRiArrowDownLine, iconText, theme.text);
    downButton->SetTooltip("Move the selected exposed node down in the product and host order.");
    pGraphics->AttachControl(downButton);
    mExposedDown = downButton;

    auto* exposedList = new galah::iplug::ListControl(
      exposedListArea, theme, BuildExposedItems(mDocument), galah::iplug::kRemixIconFont);
    exposedList->SetTooltip(
      "Exposed parameters, files and actions in product and host parameter order.");
    exposedList->OnSelect = [this](const std::string& idText)
    {
      const std::uint64_t nodeId = std::strtoull(idText.c_str(), nullptr, 10);

      if (mDocument.IndexOf(nodeId) < 0)
        return;

      mDocument.Select(nodeId);

      if (mCanvas != nullptr)
        mCanvas->SetDirty(false);

      RefreshExposedSelection();
    };
    pGraphics->AttachControl(exposedList);
    mExposedList = exposedList;

    std::vector<galah::iplug::ListItem> items;

    for (const galah::iplug::NodeTypeSource& type : types)
      items.push_back({type.typeId, type.typeId, type.category, /*info*/ true});

    auto* pList = new galah::iplug::ListControl(listArea, theme, std::move(items));
    pList->OnSelect = [this](const std::string& typeId) { AddNode(typeId); };
    pList->OnInfo = [this](const std::string& typeId) { ShowNodeInfo(typeId); };
    pGraphics->AttachControl(pList);

    auto* pSearch = new galah::iplug::TextEntryControl(searchArea, "", theme, "search...");
    pSearch->OnChange = [pList](const char* query) { pList->SetFilter(query); };
    pGraphics->AttachControl(pSearch);

    const IRECT muteArea = outputArea.GetFromRight(24.f);
    const IRECT outputSliderArea(outputArea.L, outputArea.T, muteArea.L - 4.f,
                                 outputArea.B);
    pGraphics->AttachControl(new galah::iplug::SliderControl(
      outputSliderArea, kOutputGain, "Output", theme,
      galah::iplug::SliderControl::kBipolarStyle));

    const bool muted = mOutputMuted.load(std::memory_order_relaxed);
    auto* muteButton = new galah::iplug::IconToggleControl(
      IRECT(muteArea.L, outputArea.T + 3.f, muteArea.R, outputArea.B - 3.f), muted,
      [this](bool next) { SetOutputMuted(next); }, theme,
      galah::iplug::kIconRiVolumeUpLine, galah::iplug::kIconRiVolumeMuteLine, "",
      galah::iplug::kRemixIconFont);
    muteButton->SetTooltip(muted ? "Unmute output" : "Mute output");
    pGraphics->AttachControl(muteButton);
    mMuteButton = muteButton;

    attachSidebarDivider();
    attachConfirm();
    attachInfo();
    // Apply the current structural active mask to the freshly created canvas.
    RefreshCanvas();
    // A layout rebuild creates new parameter-bound controls: give them the
    // current parameter values instead of the controls' default zero.
    SendCurrentParamValuesFromDelegate();
  };
#endif
}

#if IPLUG_DSP
void GalahLab::OnReset()
{
  mSampleRate.store(GetSampleRate(), std::memory_order_relaxed);
  mFadeLength = static_cast<int>(GetSampleRate() * 0.02); // 20 ms
  RebuildGraph(false);
}

void GalahLab::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int numIn = NInChansConnected();
  const int numOut = NOutChansConnected();
  const double masterGain = mOutputGain.load(std::memory_order_relaxed);

  if (static_cast<int>(mInputScratch[0].size()) < kMaxBlockSize)
  {
    for (int channel = 0; channel < 2; ++channel)
    {
      mInputScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
      mOutputScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
      mFadeScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    }
  }

  galah::RuntimeGraph* graph = mHandoff.BeginBlock();
  // The fading graph is retired but not collected until the fade ends, so it
  // stays valid here.
  galah::RuntimeGraph* fading = mFadingGraph.load(std::memory_order_acquire);
  const int fadeRemaining = mFadeRemaining.load(std::memory_order_acquire);
  int fadePosition = mFadeLength - fadeRemaining;
  int offset = 0;

  constexpr int kMaxGraphPorts = 16;
  const double tempo = mPreviewTempo.load(std::memory_order_relaxed);

  // Builds per-port AudioBlock views over the host scratch buffers for a
  // graph. Returns the total number of graph channels mapped.
  const auto buildBlocks = [](galah::RuntimeGraph* active,
                               std::vector<double>* inputScratch,
                               std::vector<double>* outputScratch,
                               galah::AudioBlock* inputBlocks, galah::AudioBlock** inputPointers,
                               galah::AudioBlock* outputBlocks,
                               galah::AudioBlock** outputPointers,
                               galah::Sample* inputChannels[][2],
                               galah::Sample* outputChannels[][2], int frames, int& outputChannelsTotal)
  {
    outputChannelsTotal = 0;
    const int inputPorts = active != nullptr ? active->NumInputPorts() : 0;
    const int outputPorts = active != nullptr ? active->NumOutputPorts() : 0;
    int flat = 0;

    for (int port = 0; port < inputPorts && port < kMaxGraphPorts; ++port)
    {
      const int channels = galah::ChannelCount(active->InputLayout(port));
      inputBlocks[port].numChannels = channels;
      inputBlocks[port].numFrames = frames;

      for (int channel = 0; channel < channels; ++channel)
      {
        const int target = std::min(flat, 1);
        inputChannels[port][channel] = inputScratch[target].data();
        ++flat;
      }

      inputBlocks[port].channels = inputChannels[port];
      inputPointers[port] = &inputBlocks[port];
    }

    flat = 0;

    for (int port = 0; port < outputPorts && port < kMaxGraphPorts; ++port)
    {
      const int channels = galah::ChannelCount(active->OutputLayout(port));
      outputBlocks[port].numChannels = channels;
      outputBlocks[port].numFrames = frames;

      for (int channel = 0; channel < channels; ++channel)
      {
        const int target = std::min(flat, 1);
        outputChannels[port][channel] = outputScratch[target].data();
        ++flat;
      }

      outputBlocks[port].channels = outputChannels[port];
      outputPointers[port] = &outputBlocks[port];
      outputChannelsTotal += channels;
    }
  };

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockSize);

    for (int frame = 0; frame < chunk; ++frame)
    {
      const double left = numIn > 0 ? static_cast<double>(inputs[0][offset + frame]) : 0.0;
      const double right =
        numIn > 1 ? static_cast<double>(inputs[1][offset + frame]) : left;
      mInputScratch[0][static_cast<std::size_t>(frame)] = left;
      mInputScratch[1][static_cast<std::size_t>(frame)] = right;
    }

    int newOutputChannelsTotal = 0;
    galah::AudioBlock newInputBlocks[kMaxGraphPorts];
    galah::AudioBlock newOutputBlocks[kMaxGraphPorts];
    galah::AudioBlock* newInputPointers[kMaxGraphPorts] = {};
    galah::AudioBlock* newOutputPointers[kMaxGraphPorts] = {};
    galah::Sample* newInputChannels[kMaxGraphPorts][2] = {};
    galah::Sample* newOutputChannels[kMaxGraphPorts][2] = {};

    if (graph != nullptr)
    {
      buildBlocks(graph, mInputScratch, mOutputScratch, newInputBlocks, newInputPointers,
                   newOutputBlocks, newOutputPointers, newInputChannels, newOutputChannels, chunk,
                   newOutputChannelsTotal);
      graph->Process(galah::ProcessContext{chunk, tempo}, newInputPointers, newOutputPointers);

      if (graph->RequiresPrepareChanged())
      {
        mRequiresPrepareSync.store(true, std::memory_order_release);
        mGraphDirty.store(true, std::memory_order_release);
      }
    }
    else
    {
      std::copy(mInputScratch[0].begin(), mInputScratch[0].begin() + chunk,
                mOutputScratch[0].begin());
      std::copy(mInputScratch[1].begin(), mInputScratch[1].begin() + chunk,
                mOutputScratch[1].begin());
    }

    // Equal-power crossfade from the graph this one replaced. Latency
    // differences between the two graphs are not compensated during the fade.
    if (fading != nullptr && mFadeLength > 0 && fadePosition < mFadeLength)
    {
      int fadeChannels = 0;
      galah::AudioBlock fadeInputBlocks[kMaxGraphPorts];
      galah::AudioBlock fadeOutputBlocks[kMaxGraphPorts];
      galah::AudioBlock* fadeInputPointers[kMaxGraphPorts] = {};
      galah::AudioBlock* fadeOutputPointers[kMaxGraphPorts] = {};
      galah::Sample* fadeInputChannels[kMaxGraphPorts][2] = {};
      galah::Sample* fadeOutputChannels[kMaxGraphPorts][2] = {};
      buildBlocks(fading, mInputScratch, mFadeScratch, fadeInputBlocks, fadeInputPointers,
                   fadeOutputBlocks, fadeOutputPointers, fadeInputChannels, fadeOutputChannels,
                   chunk, fadeChannels);
      fading->Process(galah::ProcessContext{chunk, tempo}, fadeInputPointers, fadeOutputPointers);

      constexpr double kHalfPi = 1.5707963267948966;

      for (int channel = 0; channel < 2; ++channel)
      {
        const int fadeChannel = std::min(channel, std::max(0, fadeChannels - 1));

        for (int frame = 0; frame < chunk; ++frame)
        {
          const double t = std::min(1.0, static_cast<double>(fadePosition) / mFadeLength);
          const double oldGain = std::cos(t * kHalfPi);
          const double newGain = std::sin(t * kHalfPi);
          mOutputScratch[channel][static_cast<std::size_t>(frame)] =
            mOutputScratch[channel][static_cast<std::size_t>(frame)] * newGain +
            mFadeScratch[fadeChannel][static_cast<std::size_t>(frame)] * oldGain;
        }

        if (channel == 1)
          ++fadePosition; // advance once per frame across both channels
      }
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
      {
        double value = mOutputScratch[0][static_cast<std::size_t>(frame)];

        if (graph != nullptr && newOutputChannelsTotal >= 2)
        {
          if (numOut <= 1)
            value = 0.5 *
                    (mOutputScratch[0][static_cast<std::size_t>(frame)] +
                     mOutputScratch[1][static_cast<std::size_t>(frame)]);
          else
            value = mOutputScratch[channel == 0 ? 0 : 1][static_cast<std::size_t>(frame)];
        }
        else if (graph == nullptr && channel > 0)
        {
          value = mOutputScratch[1][static_cast<std::size_t>(frame)];
        }

        outputs[channel][offset + frame] = static_cast<sample>(value * masterGain);
      }
    }

    offset += chunk;
  }

  // Store after processing: seeing zero means the last faded block is done.
  if (fadeRemaining > 0)
    mFadeRemaining.store(std::max(0, mFadeLength - fadePosition), std::memory_order_release);
}
#endif

void GalahLab::OnIdle()
{
#if IPLUG_EDITOR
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

  if (mLayoutDirty)
  {
    mLayoutDirty = false;

    if (IGraphics* pGraphics = GetUI())
      LayoutUI(pGraphics);

    return;
  }

  if (mGraphDirty.exchange(false))
  {
#if IPLUG_DSP
    // Standalone: the editor and the audio graph share one instance. Only
    // persist live RequiresPrepare values when the control layer changed
    // them; direct edits are already in the document.
    if (mRequiresPrepareSync.exchange(false))
      SyncRequiresPrepareToDocument();

    RebuildGraph(true);
    RefreshCanvas();
#else
    // Split Wasm build: the audio graph lives in the DSP module.
    SendGraphToDSP();
#endif
  }

  mCalibrationRunner.Poll();

  if (mAutoCalibrationCheck)
  {
    mAutoCalibrationCheck = false;
    ScheduleAutoCalibrations();
  }

  PumpAutoCalibrations();
  RefreshFileLabel();

#if IPLUG_DSP
  // A retired graph may still be fading out; collect only once it is done.
  if (mFadeRemaining.load(std::memory_order_acquire) == 0)
    mHandoff.Collect();
#endif
#endif
}

void GalahLab::SendGraphToDSP()
{
#if IPLUG_EDITOR && !IPLUG_DSP
  const std::vector<unsigned char> chunk = galah::SaveGraphState(mDocument.Description());
  SendArbitraryMsgFromUI(kGraphMessage, kNoTag, static_cast<int>(chunk.size()), chunk.data());
#endif
}

bool GalahLab::OnMessage(int msgTag, int /*ctrlTag*/, int dataSize, const void* pData)
{
#if IPLUG_DSP
  // The DSP worklet delivers these between process calls. Rebuilding allocates
  // there; the lab accepts that, a shipping product would defer it.
  if (msgTag == kGraphMessage && dataSize > 0 && pData != nullptr)
  {
    const auto* bytes = static_cast<const unsigned char*>(pData);
    galah::GraphDesc description;
    galah::GraphStateError error;

    if (!galah::LoadGraphState(std::vector<unsigned char>(bytes, bytes + dataSize), description,
                               error))
      return false;

    mRequiresPrepareSync.store(false, std::memory_order_release);
    mDocument.ReplaceGraph(std::move(description));
    RebuildGraph(false);
    return true;
  }

  if (msgTag == kParameterMessage && dataSize == sizeof(ParameterMessage) && pData != nullptr)
  {
    ParameterMessage message;
    std::memcpy(&message, pData, sizeof(message));

    if (mActiveGraph != nullptr)
    {
      for (const galah::ParameterInfo& info : mParameters)
      {
        if (info.path == message.path)
        {
          if (galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
          {
            const auto& nodes = mDocument.Description().nodes;

            if (info.node >= 0 && info.node < static_cast<int>(nodes.size()))
            {
              mDocument.SetParameter(nodes[static_cast<std::size_t>(info.node)].id,
                                     info.desc.id, message.value);
              RebuildGraph(false);
              return true;
            }

            return false;
          }

          mActiveGraph->SetParameter(info.index, message.value);
          return true;
        }
      }
    }

    return false;
  }
#endif
  return false;
}

void GalahLab::OnParamChange(int paramIdx)
{
  if (paramIdx == kOutputGain)
    ApplyOutputGain();
}

void GalahLab::ApplyOutputGain()
{
  const bool muted = mOutputMuted.load(std::memory_order_relaxed);
  mOutputGain.store(muted ? 0.0
                          : std::pow(10.0, GetParam(kOutputGain)->Value() / 20.0),
                    std::memory_order_relaxed);
}

void GalahLab::SetOutputMuted(bool muted)
{
  mOutputMuted.store(muted, std::memory_order_relaxed);
  ApplyOutputGain();

  if (mMuteButton != nullptr)
  {
    mMuteButton->SetOn(muted);
    mMuteButton->SetTooltip(muted ? "Unmute output" : "Mute output");
  }
}

void GalahLab::AddNode(const std::string& typeId)
{
  PushUndo();
  galah::iplug::GraphDocument::Position position{24.f, 24.f};

  // Spawn where the user is looking, in the nearest free spot so a new node
  // never hides under an existing one.
  if (mCanvas != nullptr)
  {
    const galah::iplug::NodeTypeInfo* info =
      mCatalog != nullptr ? mCatalog->Find(typeId) : nullptr;
    position = info != nullptr
                 ? mCanvas->SpawnPosition(*info)
                 : mCanvas->CenterPosition(galah::iplug::GraphCanvasControl::kNodeWidth,
                                           110.f);
  }
  else
  {
    const int count = static_cast<int>(mDocument.Description().nodes.size());
    const float offset = 18.f * static_cast<float>(count % 8);
    position = {24.f + offset, 24.f + offset};
  }

  mDocument.Select(mDocument.AddNode(typeId, position));
  mGraphDirty = true;
  mDirty = true;
  RefreshCanvas();
  RefreshStatus();
}

void GalahLab::NewDocument()
{
  CancelCalibration();
  mCalibrationFingerprints.clear();
  ClearHistories();
  mRequiresPrepareSync.store(false, std::memory_order_release);
  mPasteSerial = 0;
  mDocumentPath.clear();
  mSubgraphCache.clear();
  if (mCatalog != nullptr)
    mCatalog->ClearPortCache();
  mDocument = galah::iplug::GraphDocument{};

  const std::uint64_t node = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(node, "gain", 1.0);
  mDocument.SetGraphInput(node, 0);
  mDocument.SetGraphOutput(node, 0);
  mDocument.Select(node);

  mDirty = false;
  mLayoutDirty = true;
  RebuildGraph(false);
  RefreshCanvas();
  SetStatus(StatusCategory::Info, "new project");
  RefreshStatus();
}

bool GalahLab::ResolveParameterDescriptor(const galah::NodeDesc& node,
                                          const std::string& parameterId,
                                          galah::ParameterDesc& descriptor)
{
  if (mCatalog == nullptr)
    return false;

  const std::vector<galah::ParameterDesc>& parameters = mCatalog->Parameters(node);

  for (const galah::ParameterDesc& candidate : parameters)
  {
    if (candidate.id != parameterId)
      continue;

    galah::ParameterDesc resolved = candidate;

    if (!resolved.countParameter.empty() && !resolved.valueLabels.empty())
    {
      int count = 1;

      for (const galah::ParameterDesc& sibling : parameters)
      {
        if (sibling.id == resolved.countParameter)
          count = static_cast<int>(std::lround(sibling.defaultValue));
      }

      for (const galah::ParameterValue& stored : node.parameters)
      {
        if (stored.id == resolved.countParameter)
          count = static_cast<int>(std::lround(stored.value));
      }

      resolved = galah::NarrowParameterDesc(resolved, count);
    }

    descriptor = std::move(resolved);
    return true;
  }

  return false;
}

void GalahLab::ExposeParameter(std::uint64_t nodeId, const std::string& parameterId)
{
  const galah::NodeDesc* target = mDocument.Node(nodeId);
  galah::ParameterDesc descriptor;

  if (target == nullptr || !ResolveParameterDescriptor(*target, parameterId, descriptor))
  {
    SetStatus(StatusCategory::Error, "expose: unknown parameter " + parameterId);
    RefreshStatus();
    return;
  }

  const bool outputParameter =
    galah::HasFlag(descriptor.flags, galah::ParameterFlags::Output);
  galah::iplug::GraphDocument::Position position{24.f, 24.f};
  const galah::iplug::NodeTypeInfo* info =
    mCatalog != nullptr
      ? mCatalog->Find(outputParameter ? "exposed_output" : "exposed_value")
      : nullptr;

  if (mCanvas != nullptr)
  {
    position = info != nullptr
                 ? mCanvas->SpawnPosition(*info)
                 : mCanvas->CenterPosition(galah::iplug::GraphCanvasControl::kNodeWidth, 110.f);
  }

  PushUndo();
  const std::uint64_t exposedId =
    mDocument.AddExposedNodeForParameter(nodeId, descriptor, position);

  if (exposedId == 0)
  {
    SetStatus(StatusCategory::Error, "expose failed: " + parameterId);
    RefreshStatus();
    return;
  }

  mDocument.Select(exposedId);
  mGraphDirty = true;
  mActiveMaskStale = true;
  mDirty = true;
  SetStatus(StatusCategory::Success,
            "exposed " + (descriptor.name.empty() ? descriptor.id : descriptor.name));
  RefreshCanvas();
  RefreshStatus();
}

void GalahLab::SyncExposedNode(std::uint64_t exposedId)
{
  const galah::NodeDesc* exposed = mDocument.Node(exposedId);

  if (exposed == nullptr ||
      (exposed->typeId != "exposed_value" && exposed->typeId != "exposed_output"))
    return;

  const int exposedIndex = mDocument.IndexOf(exposedId);
  const bool outputNode = exposed->typeId == "exposed_output";
  std::uint64_t targetId = 0;
  std::string targetParameter;

  for (const galah::ControlWire& wire : mDocument.Description().controlWires)
  {
    if (outputNode)
    {
      if (wire.toNode == exposedIndex && wire.toParameter == "value")
      {
        targetId = mDocument.NodeIdAt(wire.fromNode);
        targetParameter = wire.fromParameter;

        if (targetId != 0)
          break;
      }
    }
    else if (wire.fromNode == exposedIndex && wire.fromParameter == "value")
    {
      targetId = mDocument.NodeIdAt(wire.toNode);
      targetParameter = wire.toParameter;

      if (targetId != 0)
        break;
    }
  }

  if (targetId == 0)
  {
    SetStatus(StatusCategory::Warning, "sync: exposed node is not wired to a parameter");
    RefreshStatus();
    return;
  }

  const galah::NodeDesc* target = mDocument.Node(targetId);
  galah::ParameterDesc descriptor;

  if (target == nullptr ||
      !ResolveParameterDescriptor(*target, targetParameter, descriptor))
  {
    SetStatus(StatusCategory::Error, "sync: target parameter not found");
    RefreshStatus();
    return;
  }

  if (galah::HasFlag(descriptor.flags, galah::ParameterFlags::Output) != outputNode)
  {
    SetStatus(StatusCategory::Warning, "sync: target parameter type mismatch");
    RefreshStatus();
    return;
  }

  PushUndo();

  if (!mDocument.SyncExposedNodeFromParameter(exposedId, targetId, descriptor))
  {
    SetStatus(StatusCategory::Error, "sync failed");
    RefreshStatus();
    return;
  }

  mDirty = true;
  mGraphDirty = true;
  SetStatus(StatusCategory::Success,
            "synced from " + (descriptor.name.empty() ? descriptor.id : descriptor.name));
  RefreshCanvas();
  RefreshStatus();
}

void GalahLab::RemoveNode(std::uint64_t nodeId)
{
  if (mDocument.IndexOf(nodeId) < 0)
    return;

  PushUndo();

  if (!mDocument.RemoveNode(nodeId))
    return;

  mDirty = true;
  mGraphDirty = true;
  RefreshCanvas();
  RefreshStatus();
}

std::string GalahLab::CurrentFileDisplayText() const
{
  std::string name =
    mDocumentPath.empty() ? std::string("Untitled")
                          : galah::iplug::Utf8FromPath(mDocumentPath.filename());
  if (mDirty)
    name += " *";
  return name;
}

void GalahLab::RefreshFileLabel()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  IControl* control = pGraphics->GetControlWithTag(kFileLabelTag);

  if (control == nullptr)
    return;

  const std::string text = CurrentFileDisplayText();
  const IText style =
    IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
  const WDL_String fitted =
    galah::iplug::FitText(*pGraphics, text.c_str(), style, control->GetRECT().W());
  auto* label = static_cast<ITextControl*>(control);

  if (std::strcmp(label->GetStr(), fitted.Get()) != 0)
  {
    label->SetStr(fitted.Get());
    label->SetDirty(false);
  }

  const std::string tooltip =
    mDocumentPath.empty() ? std::string("Unsaved document")
                          : galah::iplug::Utf8FromPath(mDocumentPath);

  if (std::strcmp(label->GetTooltip(), tooltip.c_str()) != 0)
    label->SetTooltip(tooltip.c_str());
#else
  (void)this;
#endif
}

void GalahLab::CopySelectedNode()
{
  const std::uint64_t id = mDocument.Selected();

  if (id == 0 || mDocument.IndexOf(id) < 0)
  {
    SetStatus(StatusCategory::Warning, "select a node to copy");
    RefreshStatus();
    return;
  }

  mNodeClipboard = mDocument.CopyNodes({id});

  if (mNodeClipboard.Empty())
    return;

  mPasteSerial = 0;
  SetStatus(StatusCategory::Success, "copied node #" + std::to_string(id));
  RefreshStatus();
}

void GalahLab::PasteNodes()
{
  if (mNodeClipboard.Empty())
  {
    SetStatus(StatusCategory::Warning, "clipboard is empty");
    RefreshStatus();
    return;
  }

  PushUndo();
  ++mPasteSerial;
  const float offset = 24.f * static_cast<float>(mPasteSerial);
  const std::vector<std::uint64_t> pasted =
    mDocument.PasteNodes(mNodeClipboard, {offset, offset});

  if (pasted.empty())
    return;

  mDocument.Select(pasted.back());
  mGraphDirty = true;
  mDirty = true;
  SetStatus(StatusCategory::Success, "pasted node #" + std::to_string(pasted.back()));
  RefreshCanvas();
  RefreshStatus();
}

void GalahLab::SaveDocument()
{
#if IPLUG_EDITOR
  if (mDocumentPath.empty())
  {
    SaveDocumentAs();
    return;
  }

  WriteDocument(mDocumentPath);
#endif
}

void GalahLab::SaveDocumentAs()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  // Reopening the save dialog defaults to the document being edited, not to a
  // generic file name.
  WDL_String fileName("graph.galahlab.json");
  WDL_String path;

  if (!mDocumentPath.empty())
  {
    fileName.Set(galah::iplug::Utf8FromPath(mDocumentPath.filename()).c_str());
    path.Set(galah::iplug::Utf8FromPath(mDocumentPath.parent_path()).c_str());
  }

  pGraphics->PromptForFile(
    fileName, path, EFileAction::Save, "json",
    [this](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      WriteDocument(galah::iplug::ResolveDialogPath(chosenName, chosenPath));
    });
#endif
}

bool GalahLab::WriteDocument(const std::filesystem::path& file)
{
  std::ofstream output(file, std::ios::binary);

  if (output)
  {
    output << mDocument.SaveGraphDocumentJson();
    output.close();
  }

  if (!output)
  {
    SetStatus(StatusCategory::Error, "cannot write " + galah::iplug::Utf8FromPath(file));
    RefreshStatus();
    return false;
  }

  mDocumentPath = file;
  mDirty = false;
  SetStatus(StatusCategory::Success, "saved " + galah::iplug::Utf8FromPath(file.filename()));
  RefreshStatus();
  return true;
}

void GalahLab::RequestNewDocument()
{
#if IPLUG_EDITOR
  if (mDirty && mConfirm != nullptr)
  {
    mConfirm->Show("Start a new project?", "The current graph has unsaved changes.",
                   "DISCARD", [this]() { NewDocument(); });
    mModalStack.Open(mConfirm);
  }
  else
  {
    NewDocument();
  }
#endif
}

void GalahLab::RequestLoadDocument()
{
#if IPLUG_EDITOR
  if (mDirty && mConfirm != nullptr)
  {
    mConfirm->Show("Open a project?", "The current graph has unsaved changes.",
                   "DISCARD", [this]() { LoadDocument(); });
    mModalStack.Open(mConfirm);
  }
  else
  {
    LoadDocument();
  }
#endif
}

void GalahLab::LoadDocument()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  WDL_String fileName;
  WDL_String path;

  if (!mDocumentPath.empty())
    path.Set(mDocumentPath.parent_path().string().c_str());

  pGraphics->PromptForFile(
    fileName, path, EFileAction::Open, "json",
    [this](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);
      std::ifstream input(file, std::ios::binary);

      if (!input)
      {
        SetStatus(StatusCategory::Error, "cannot read " + file.string());
        RefreshStatus();
        return;
      }

      const std::string json{std::istreambuf_iterator<char>(input),
                             std::istreambuf_iterator<char>()};
      std::string error;

      if (mDocument.LoadGraphDocumentJson(json, error))
      {
        CancelCalibration();
        mCalibrationFingerprints.clear();
        ClearHistories();
        mRequiresPrepareSync.store(false, std::memory_order_release);
        mPasteSerial = 0;
        mDocumentPath = file;
        mSubgraphCache.clear();
        if (mCatalog != nullptr)
          mCatalog->ClearPortCache();
        mGraphDirty = true;
        mLayoutDirty = true;
        mDirty = false;
        SetStatus(StatusCategory::Success, "loaded " + file.filename().string());
        RefreshCanvas();
      }
      else
      {
        SetStatus(StatusCategory::Error, "load failed: " + error);
      }

      RefreshStatus();
    });
#endif
}

void GalahLab::RequestFileForNode(std::uint64_t nodeId, const std::string& stateKey,
                                 const std::string& extension)
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  WDL_String fileName;
  WDL_String path;
  pGraphics->PromptForFile(
    fileName, path, EFileAction::Open, extension.c_str(),
    [this, nodeId, stateKey](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);

      PushUndo();

      if (stateKey == "subgraph")
      {
        std::error_code relativeError;
        const std::filesystem::path root =
          mDocumentPath.empty() ? std::filesystem::current_path(relativeError)
                                : mDocumentPath.parent_path();
        const std::filesystem::path relative =
          std::filesystem::relative(file, root, relativeError);
        const std::string relativeText = relative.generic_string();

        if (relativeError || relative.empty() || relativeText.rfind("..", 0) == 0)
        {
          SetStatus(StatusCategory::Warning, "subgraph must be inside the document folder");
          RefreshStatus();
          return;
        }

        if (mDocument.SetNodeSubgraph(nodeId, relativeText))
        {
          mSubgraphCache.clear();
          if (mCatalog != nullptr)
            mCatalog->ClearPortCache();
          mGraphDirty = true;
          mDirty = true;
          SetStatus(StatusCategory::Success, "subgraph: " + relativeText);
          RefreshCanvas();
          RefreshStatus();
        }
      }
      else if (mDocument.SetState(nodeId, stateKey, galah::iplug::Utf8FromPath(file)))
      {
        mGraphDirty = true;
        mDirty = true;
        SetStatus(StatusCategory::Success, "file: " + galah::iplug::Utf8FromPath(file.filename()));
        RefreshCanvas();
        RefreshStatus();
      }
    });
#endif
}

void GalahLab::ToggleInputStereo()
{
  const bool next = !mInputStereo.load(std::memory_order_relaxed);
  mInputStereo.store(next, std::memory_order_relaxed);

  if (mInputButton != nullptr)
  {
    mInputButton->SetOn(next);
    mInputButton->SetTooltip(
      next ? "Test input: stereo feeds both input channels to the graph (click for mono)."
           : "Test input: mono feeds channel 1 only (click for stereo).");
    mInputButton->SetDirty(false);
  }

  mGraphDirty.store(true, std::memory_order_release);
}

void GalahLab::RebuildGraph(bool fade)
{
#if IPLUG_DSP
  galah::ProcessorRegistry registry = galah::lab::MakeLabRegistry();
  std::map<std::string, std::vector<unsigned char>> resourceCache;
  std::vector<std::string> resourceErrors;
  galah::host::RegisterArchiveResourceLoaders(
    registry,
    [this, &resourceCache](const std::string& relative)
    { return LookupResourceBytes(relative, resourceCache); },
    [&resourceErrors](const std::string& message)
    { resourceErrors.push_back(message); });
  galah::SubgraphLoader subgraphLoader =
    MakeSubgraphLoader(resourceCache, resourceErrors);
  std::vector<std::string> subgraphErrors;

  if (!galah::ValidateSubgraphs(mDocument.Description(), subgraphLoader, subgraphErrors))
  {
    mActiveMaskStale = true;
    std::string message = "subgraph: " + subgraphErrors.front();

    if (subgraphErrors.size() > 1)
      message += " (+" + std::to_string(subgraphErrors.size() - 1) + ")";

    SetStatus(StatusCategory::Error, std::move(message));
    RefreshStatus();
    return;
  }

  galah::RegisterSubgraph(registry, std::move(subgraphLoader));
  // The graph document stores no input layout; the host drives the real
  // signal type. In the lab the footer toggle stands in for it so both mono
  // and stereo graphs can be tested.
  galah::GraphDesc graph = mDocument.Description();
  const galah::ChannelLayout layout =
    mInputStereo.load(std::memory_order_relaxed) ? galah::ChannelLayout::Stereo
                                                 : galah::ChannelLayout::Mono;

  for (galah::GraphEndpoint& input : graph.inputs)
    input.layout = layout;

  galah::CompileResult compiled = galah::Compile(graph, registry);

  if (!compiled.graph)
  {
    mActiveMaskStale = true;
    std::string message = "compile failed";

    for (const galah::GraphError& error : compiled.errors)
      message += " | " + error.message;

    SetStatus(StatusCategory::Error, std::move(message));
    RefreshStatus();
    return;
  }

  const double sampleRate = mSampleRate.load(std::memory_order_relaxed);
  compiled.graph->Prepare({sampleRate > 0.0 ? sampleRate : 48000.0, kMaxBlockSize});
  mParameters = compiled.graph->GetParameters();
  mActiveMaskStale = false;
  mAutoCalibrationCheck = true;

  // Keep the old graph running for a short crossfade. Its pointer stays valid
  // because Collect() is deferred until the fade is over.
  const bool crossfade = fade && mActiveGraph != nullptr && mFadeLength > 0;

  if (crossfade)
  {
    mFadingGraph.store(mActiveGraph, std::memory_order_release);
    mFadeRemaining.store(mFadeLength, std::memory_order_release);
  }

  mActiveGraph = compiled.graph.get();
  mHandoff.Publish(std::move(compiled.graph));

  // The previous graph may still be referenced as the fading side of an
  // in-progress crossfade; leave collection to OnIdle until that fade ends.
  if (!crossfade && mFadeRemaining.load(std::memory_order_acquire) == 0)
    mHandoff.Collect();

  SetLatency(mActiveGraph->LatencySamples());
  ApplyPreviewCalculations();
  if (resourceErrors.empty())
    SetStatus(StatusCategory::Success, "ok");
  else
    SetStatus(StatusCategory::Error, "loader: " + resourceErrors.front());
#else
  SetStatus(StatusCategory::Info, "graph edits preview here; audio runs in the DSP module");
#endif
  RefreshStatus();
}

galah::ProcessSetup GalahLab::CurrentProcessSetup() const
{
  const double sampleRate = mSampleRate.load(std::memory_order_relaxed);
  return {sampleRate > 0.0 ? sampleRate : 48000.0, kMaxBlockSize};
}

bool GalahLab::CompileCalibrationGraph(const galah::GraphDesc& snapshot,
                                       const galah::ProcessSetup& setup,
                                       galah::ProcessorRegistry& registry,
                                       std::shared_ptr<const galah::RuntimeGraph>& live,
                                       std::string& error)
{
#if IPLUG_DSP
  registry = galah::lab::MakeLabRegistry();
  std::map<std::string, std::vector<unsigned char>> resourceCache;
  std::vector<std::string> resourceErrors;
  galah::host::RegisterArchiveResourceLoaders(
    registry,
    [this, &resourceCache](const std::string& relative)
    { return LookupResourceBytes(relative, resourceCache); },
    [&resourceErrors](const std::string& message) { resourceErrors.push_back(message); });
  galah::SubgraphLoader subgraphLoader = MakeSubgraphLoader(resourceCache, resourceErrors);
  std::vector<std::string> subgraphErrors;

  if (!galah::ValidateSubgraphs(snapshot, subgraphLoader, subgraphErrors))
  {
    error = subgraphErrors.empty() ? "subgraph error" : subgraphErrors.front();
    return false;
  }

  galah::RegisterSubgraph(registry, std::move(subgraphLoader));
  galah::CompileResult compiled = galah::Compile(snapshot, registry);

  if (!compiled.graph)
  {
    error = "compile failed";

    for (const galah::GraphError& compileError : compiled.errors)
      error += " | " + compileError.message;

    return false;
  }

  compiled.graph->Prepare(setup);
  compiled.graph->Reset();
  live = std::shared_ptr<const galah::RuntimeGraph>(std::move(compiled.graph));
  return true;
#else
  (void)snapshot;
  (void)setup;
  (void)registry;
  (void)live;
  error = "calibration needs the standalone editor";
  return false;
#endif
}

void GalahLab::CancelCalibration()
{
  mCalibrationRunner.Cancel();
  mAutoCalibrationQueue.clear();

  if (mCanvas != nullptr)
    mCanvas->SetCalibratingNode(0);
}

bool GalahLab::StartCalibrationForNode(std::uint64_t nodeId)
{
#if IPLUG_DSP
  const int index = mDocument.IndexOf(nodeId);

  if (index < 0 ||
      mDocument.Description().nodes[static_cast<std::size_t>(index)].typeId !=
        "level_normalize")
    return false;

  if (mActiveGraph == nullptr)
  {
    SetStatus(StatusCategory::Error, "calibrate: graph is not compiled");
    RefreshStatus();
    return false;
  }

  if (mGraphDirty.load(std::memory_order_acquire) || mActiveMaskStale)
    return false;

  const galah::NodeDesc& node =
    mDocument.Description().nodes[static_cast<std::size_t>(index)];
  const std::uint64_t targetStableId = node.id;

  if (targetStableId == 0)
  {
    SetStatus(StatusCategory::Error, "calibrate: node has no stable id");
    RefreshStatus();
    return false;
  }

  const galah::ProcessSetup setup = CurrentProcessSetup();
  const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
  galah::ProcessorRegistry registry;
  std::shared_ptr<const galah::RuntimeGraph> live;
  std::string error;

  if (!CompileCalibrationGraph(snapshot, setup, registry, live, error))
  {
    SetStatus(StatusCategory::Error, "calibrate: " + error);
    RefreshStatus();
    return false;
  }

  if (mCanvas != nullptr)
    mCanvas->SetCalibratingNode(targetStableId);

  SetStatus(StatusCategory::Busy, "calibrating...");
  RefreshStatus();

  mCalibrationRunner.Start(
    targetStableId, snapshot, std::move(live), std::move(registry), setup,
    [this, targetStableId, setup](const galah::GraphCalibrationResult& result)
    {
      if (mActiveGraph == nullptr)
        return false;

      const galah::GraphDesc current = mActiveGraph->CaptureState();
      const std::vector<int> accepted = galah::iplug::ConsistentCalibrationResults(
        current, *mActiveGraph, setup, result, targetStableId);
      return !accepted.empty();
    },
    [this](galah::iplug::CalibrationCompletion completion)
    { ApplyCalibrationCompletion(completion); });
  RefreshCanvas();
  return true;
#else
  (void)nodeId;
  return false;
#endif
}

void GalahLab::CalibrateNode(std::uint64_t nodeId)
{
#if IPLUG_DSP
  const int index = mDocument.IndexOf(nodeId);

  if (index < 0 ||
      mDocument.Description().nodes[static_cast<std::size_t>(index)].typeId !=
        "level_normalize")
    return;

  if (mGraphDirty.exchange(false, std::memory_order_acq_rel))
  {
    if (mRequiresPrepareSync.exchange(false, std::memory_order_acq_rel))
      SyncRequiresPrepareToDocument();

    RebuildGraph(false);
    RefreshCanvas();
  }

  StartCalibrationForNode(nodeId);
#else
  (void)nodeId;
#endif
}

void GalahLab::ScheduleAutoCalibrations()
{
#if IPLUG_DSP
  if (mActiveGraph == nullptr || mActiveMaskStale || mGraphDirty.load())
    return;

  const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
  const galah::ProcessSetup setup = CurrentProcessSetup();

  for (int index = 0; index < static_cast<int>(snapshot.nodes.size()); ++index)
  {
    const galah::NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

    if (!AutoRecalibrateEnabled(node) || node.id == 0)
      continue;

    const std::uint64_t fingerprint =
      galah::ComputeCalibrationFingerprint(snapshot, *mActiveGraph, index, setup);

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(node.id);

    if (tracked != mCalibrationFingerprints.end() && tracked->second == fingerprint)
      continue;

    if (std::find(mAutoCalibrationQueue.begin(), mAutoCalibrationQueue.end(), node.id) ==
        mAutoCalibrationQueue.end())
      mAutoCalibrationQueue.push_back(node.id);
  }
#endif
}

void GalahLab::PumpAutoCalibrations()
{
#if IPLUG_DSP
  if (mCalibrationRunner.Busy())
    return;

  while (!mAutoCalibrationQueue.empty())
  {
    const std::uint64_t nodeId = mAutoCalibrationQueue.front();
    mAutoCalibrationQueue.erase(mAutoCalibrationQueue.begin());

    if (mActiveGraph == nullptr || mActiveMaskStale || mGraphDirty.load())
      return;

    const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
    int nodeIndex = -1;

    for (int index = 0; index < static_cast<int>(snapshot.nodes.size()); ++index)
    {
      const galah::NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

      if (node.id == nodeId && node.typeId == "level_normalize")
      {
        nodeIndex = index;
        break;
      }
    }

    if (nodeIndex < 0 || !AutoRecalibrateEnabled(snapshot.nodes[static_cast<std::size_t>(nodeIndex)]))
      continue;

    const std::uint64_t fingerprint = galah::ComputeCalibrationFingerprint(
      snapshot, *mActiveGraph, nodeIndex, CurrentProcessSetup());

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(nodeId);

    if (tracked != mCalibrationFingerprints.end() && tracked->second == fingerprint)
      continue;

    if (StartCalibrationForNode(nodeId))
      return;
  }
#endif
}

void GalahLab::ApplyCalibrationCompletion(
  const galah::iplug::CalibrationCompletion& completion)
{
#if IPLUG_DSP
  if (mCanvas != nullptr)
    mCanvas->SetCalibratingNode(0);

  const galah::NodeCalibrationResult* target =
    completion.result.FindByStableId(completion.nodeStableId);

  if (target != nullptr && !target->Succeeded())
  {
    SetStatus(StatusCategory::Error, "calibrate failed: " + target->error);
    RefreshCanvas();
    RefreshStatus();
    return;
  }

  if (completion.stale)
  {
    if (!mActiveMaskStale)
      SetStatus(StatusCategory::Warning, "calibration stale: the graph changed");

    RefreshCanvas();
    RefreshStatus();
    return;
  }

  if (mActiveGraph == nullptr)
  {
    SetStatus(StatusCategory::Warning, "calibration stale: the graph is not compiled");
    RefreshCanvas();
    RefreshStatus();
    return;
  }

  const galah::GraphDesc current = mActiveGraph->CaptureState();
  const std::vector<int> accepted = galah::iplug::ConsistentCalibrationResults(
    current, *mActiveGraph, CurrentProcessSetup(), completion.result,
    completion.nodeStableId);

  if (accepted.empty())
  {
    SetStatus(StatusCategory::Warning, "calibration stale: the graph changed");
    RefreshCanvas();
    RefreshStatus();
    return;
  }

  PushUndo();
  const galah::iplug::CalibrationApplyReport report = galah::iplug::ApplyCalibrationResults(
    mDocument, mActiveGraph, completion.result, accepted, completion.nodeStableId);

  if (report.applied)
  {
    for (const int resultIndex : accepted)
    {
      if (resultIndex < 0 ||
          resultIndex >= static_cast<int>(completion.result.nodes.size()))
        continue;

      const galah::NodeCalibrationResult& node =
        completion.result.nodes[static_cast<std::size_t>(resultIndex)];

      if (node.stableId != 0)
        mCalibrationFingerprints[node.stableId] = node.fingerprint;
    }

    mDirty = true;
    char text[160] = {};
    std::snprintf(text, sizeof(text), "calibrated: gain %+.1f dB, measured %.1f dB%s",
                  report.gainDb, report.measuredDb, report.clamped ? " (limited)" : "");
    SetStatus(StatusCategory::Success, text);
  }
  else if (report.error.empty())
  {
    SetStatus(StatusCategory::Warning, "calibration stale: the graph changed");
  }
  else
  {
    SetStatus(StatusCategory::Error, "calibrate failed: " + report.error);
  }

  RefreshCanvas();
  RefreshStatus();
#else
  (void)completion;
#endif
}

void GalahLab::ApplyParameterToGraph(std::uint64_t nodeId, const std::string& parameterId,
                                    double value)
{
  const int index = mDocument.IndexOf(nodeId);

  if (index < 0)
    return;

  const std::string path = "n" + std::to_string(index) + "/" + parameterId;

#if IPLUG_DSP
  // If the last compile failed or a structural rebuild is pending, the live
  // graph may not contain this node/parameter yet. Keep the document value
  // and schedule a rebuild so reference/validation fixes take effect.
  if (mActiveGraph == nullptr || mActiveMaskStale || mGraphDirty.load())
  {
    mActiveMaskStale = true;
    mGraphDirty.store(true, std::memory_order_release);
    return;
  }

  for (const galah::ParameterInfo& info : mParameters)
  {
    if (info.path == path)
    {
      // A parameter the processor reads in Prepare() (latency, allocation)
      // cannot take effect through the store: keep it in the document and
      // rebuild the graph instead. The probe picker is compile-time
      // referenced, so changing it also recompiles.
      if (galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare) ||
          parameterId == "probe")
      {
        mDocument.SetParameter(nodeId, parameterId, value);
        mActiveGraph->SetParameter(info.index, value);
        mActiveMaskStale = true;
        mGraphDirty.store(true, std::memory_order_release);
        return;
      }

      mActiveGraph->SetParameter(info.index, value);
      return;
    }
  }

  mActiveMaskStale = true;
  mGraphDirty.store(true, std::memory_order_release);
#else
  // Split Wasm build: the parameter store lives in the DSP module.
  ParameterMessage message;
  message.value = value;
  std::snprintf(message.path, sizeof(message.path), "%s", path.c_str());
  SendArbitraryMsgFromUI(kParameterMessage, kNoTag, sizeof(message), &message);
#endif
}

void GalahLab::RefreshCanvas()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  if (mCanvas != nullptr)
  {
    mCanvas->RefreshFields();
    mCanvas->SetCalibratingNode(mCalibrationRunner.ActiveNode());

    std::vector<std::uint64_t> activeNodes;

    if (mActiveGraph != nullptr && !mActiveMaskStale)
    {
      const galah::GraphDesc& graph = mActiveGraph->GetDescription();

      for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
      {
        if (mActiveGraph->IsNodeEnabled(index))
          activeNodes.push_back(graph.nodes[static_cast<std::size_t>(index)].id);
      }
    }

    mCanvas->SetActiveNodes(std::move(activeNodes));
  }

  if (IControl* canvas = pGraphics->GetControlWithTag(kCanvasTag))
    canvas->SetDirty(false);

  RefreshExposedPanel();
#endif
}

void GalahLab::RefreshExposedPanel()
{
#if IPLUG_EDITOR
  if (mExposedList != nullptr)
  {
    const float scroll = mExposedList->ScrollOffset();
    mExposedList->SetItems(BuildExposedItems(mDocument));
    mExposedList->SetScrollOffset(scroll);
  }

  RefreshExposedSelection();
#endif
}

void GalahLab::RefreshExposedSelection()
{
#if IPLUG_EDITOR
  const std::vector<std::uint64_t> ids = mDocument.ExposedNodeIds();
  const std::uint64_t selected = mDocument.Selected();
  const auto it = std::find(ids.begin(), ids.end(), selected);
  const bool exposed = selected != 0 && it != ids.end();
  const int position = exposed ? static_cast<int>(it - ids.begin()) : -1;

  if (mExposedList != nullptr)
    mExposedList->SetSelected(exposed ? std::to_string(selected) : std::string());

  if (mExposedUp != nullptr)
    mExposedUp->SetDisabled(position <= 0);

  if (mExposedDown != nullptr)
    mExposedDown->SetDisabled(position < 0 ||
                              position + 1 >= static_cast<int>(ids.size()));
#endif
}

void GalahLab::MoveSelectedExposed(int delta)
{
  const std::uint64_t id = mDocument.Selected();

  if (delta == 0 || id == 0)
    return;

  const std::vector<std::uint64_t> ids = mDocument.ExposedNodeIds();
  const auto it = std::find(ids.begin(), ids.end(), id);

  if (it == ids.end())
    return;

  const int target = static_cast<int>(it - ids.begin()) + delta;

  if (target < 0 || target >= static_cast<int>(ids.size()))
    return;

  PushUndo();

  if (!mDocument.MoveExposedNode(id, delta))
    return;

  const galah::NodeDesc* node = mDocument.Node(id);
  mDirty = true;
  RefreshExposedPanel();
  SetStatus(StatusCategory::Success,
            node != nullptr
              ? "moved " + ExposedNodeLabel(*node) + (delta < 0 ? " up" : " down")
              : std::string("moved exposed node"));
  RefreshStatus();
}

void GalahLab::SetStatus(StatusCategory category, std::string text)
{
  mStatusCategory = category;
  mStatus = std::move(text);
}

void GalahLab::RefreshStatus()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  if (IControl* control = pGraphics->GetControlWithTag(kStatusTag))
  {
    if (auto* readout = dynamic_cast<StatusReadoutControl*>(control))
      readout->SetStatus(mStatusCategory, mStatus);

    control->SetDirty(false);
  }

  RefreshFileLabel();
#endif
}


void GalahLab::ApplyPreviewCalculations()
{
#if IPLUG_DSP
  if (mActiveGraph == nullptr)
    return;

  // Run the graph's control layer once on the UI thread so a tempo or
  // parameter change is reflected immediately, even before the audio callback.
  if (mActiveGraph->ProcessControl(
        galah::ProcessContext{0, mPreviewTempo.load(std::memory_order_relaxed)}))
  {
    SyncRequiresPrepareToDocument();
    mGraphDirty = true;
  }
#endif
}

void GalahLab::SyncRequiresPrepareToDocument()
{
  if (mActiveGraph == nullptr)
    return;

  for (const galah::ParameterInfo& info : mActiveGraph->GetParameters())
  {
    if (!info.active ||
        !galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
      continue;

    const std::uint64_t nodeId = mDocument.NodeIdAt(info.node);

    if (nodeId != 0)
      mDocument.SetParameter(nodeId, info.desc.id, mActiveGraph->GetParameter(info.index));
  }
}

GalahLab::DocumentSnapshot GalahLab::Capture() const
{
  return {mDocument};
}

void GalahLab::PushUndo(const std::string& key)
{
  DocumentHistory& history = ActiveHistory();
  const auto now = std::chrono::steady_clock::now();

  // A drag or a held arrow key arrives as many changes: keep one entry per
  // gesture by coalescing pushes with the same key inside a short window.
  if (!key.empty() && key == history.lastKey &&
      now - history.lastTime < std::chrono::milliseconds(800))
  {
    history.lastTime = now;
    return;
  }

  history.lastKey = key;
  history.lastTime = now;
  history.undo.push_back(Capture());
  constexpr std::size_t kMaxUndo = 100;

  if (history.undo.size() > kMaxUndo)
    history.undo.erase(history.undo.begin());

  history.redo.clear();
}

void GalahLab::Restore(const DocumentSnapshot& snapshot)
{
  CancelCalibration();
  mRequiresPrepareSync.store(false, std::memory_order_release);
  mDocument = snapshot.document;
  mDirty = true;
  // The graph may be an older one: recompile and hand it over.
  RebuildGraph(false);
  RefreshCanvas();
}

void GalahLab::Undo()
{
  DocumentHistory& history = ActiveHistory();

  if (history.undo.empty())
    return;

  history.redo.push_back(Capture());
  const DocumentSnapshot snapshot = history.undo.back();
  history.undo.pop_back();
  history.lastKey.clear();
  Restore(snapshot);
}

void GalahLab::Redo()
{
  DocumentHistory& history = ActiveHistory();

  if (history.redo.empty())
    return;

  history.undo.push_back(Capture());
  const DocumentSnapshot snapshot = history.redo.back();
  history.redo.pop_back();
  history.lastKey.clear();
  Restore(snapshot);
}

void GalahLab::ClearHistories()
{
  mGraphHistory = {};
}

void GalahLab::ShowNodeInfo(const std::string& typeId)
{
#if IPLUG_EDITOR
  if (mInfo == nullptr)
    return;

  const galah::iplug::NodeTypeInfo* info = mCatalog->Find(typeId);

  if (info == nullptr)
    return;

  mInfo->Show(typeId.c_str(), galah::iplug::NodeTypeInfoText(*info));
  mModalStack.Open(mInfo);
#endif
}

const galah::GraphDesc* GalahLab::ResolveSubgraph(const std::string& relativePath)
{
  const auto cached = mSubgraphCache.find(relativePath);

  if (cached != mSubgraphCache.end())
    return &cached->second;

  std::error_code filesystemError;
  const std::filesystem::path root =
    mDocumentPath.empty() ? std::filesystem::current_path(filesystemError)
                          : mDocumentPath.parent_path();
  const std::filesystem::path file = root / relativePath;
  std::ifstream input(file, std::ios::binary);

  if (!input)
    return nullptr;

  const std::string json{std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>()};
  galah::GraphDesc graph;
  std::string error;

  if (!galah::iplug::ParseLabDocumentGraph(json, graph, error))
    return nullptr;

  return &mSubgraphCache.emplace(relativePath, std::move(graph)).first->second;
}

galah::SubgraphLoader GalahLab::MakeSubgraphLoader(
  std::map<std::string, std::vector<unsigned char>>& resourceCache,
  std::vector<std::string>& resourceErrors)
{
  galah::SubgraphLoader loader;
  loader.load = [this](const std::string& relativePath, std::string& json, std::string& error)
  {
    std::error_code filesystemError;
    const std::filesystem::path root =
      mDocumentPath.empty() ? std::filesystem::current_path(filesystemError)
                            : mDocumentPath.parent_path();
    std::ifstream input(root / relativePath, std::ios::binary);

    if (!input)
    {
      error = "cannot read subgraph " + relativePath;
      return false;
    }

    json.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
    return true;
  };
  loader.parse = [](const std::string& json, galah::GraphDesc& graph, std::string& error)
  { return galah::iplug::ParseLabDocumentGraph(json, graph, error); };
  loader.makeBaseRegistry = [this, &resourceCache, &resourceErrors]()
  {
    galah::ProcessorRegistry base = galah::lab::MakeLabRegistry();
    galah::host::RegisterArchiveResourceLoaders(
      base,
      [this, &resourceCache](const std::string& relative)
      { return LookupResourceBytes(relative, resourceCache); },
      [&resourceErrors](const std::string& message)
      { resourceErrors.push_back(message); });
    return base;
  };
  loader.currentPath = mDocumentPath.empty() ? std::string()
                                             : mDocumentPath.filename().generic_string();
  return loader;
}

std::vector<std::string> GalahLab::ResourceFiles(const std::string& extension) const
{
  std::vector<std::string> files;
  std::error_code error;
  const std::filesystem::path root =
    mDocumentPath.empty() ? std::filesystem::current_path(error)
                          : mDocumentPath.parent_path();
  const std::filesystem::path resources = root / "resources";
  const std::string wanted = Lowercase(extension);

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::recursive_directory_iterator(resources, error))
  {
    if (error || !entry.is_regular_file())
      continue;

    const std::string entryExtension = Lowercase(entry.path().extension().string());

    if (!wanted.empty() && entryExtension != "." + wanted &&
        entryExtension != wanted)
      continue;

    std::error_code relativeError;
    const std::filesystem::path relative =
      std::filesystem::relative(entry.path(), resources, relativeError);

    if (!relativeError && !relative.empty())
      files.push_back("resources/" + galah::iplug::Utf8FromPath(relative));
  }

  std::sort(files.begin(), files.end());
  return files;
}

const std::vector<unsigned char>* GalahLab::LookupResourceBytes(
  const std::string& relativePath,
  std::map<std::string, std::vector<unsigned char>>& cache) const
{
  const auto cached = cache.find(relativePath);

  if (cached != cache.end())
    return &cached->second;

  std::error_code error;
  const std::filesystem::path root =
    mDocumentPath.empty() ? std::filesystem::current_path(error)
                          : mDocumentPath.parent_path();
  std::ifstream input(
    root / "resources" / galah::iplug::PathFromUtf8(relativePath.c_str()),
    std::ios::binary);

  if (!input)
    return nullptr;

  std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input),
                                   std::istreambuf_iterator<char>()};
  return &cache.emplace(relativePath, std::move(bytes)).first->second;
}

galah::iplug::NodePorts GalahLab::SubgraphPorts(const galah::NodeDesc& node)
{
  galah::iplug::NodePorts ports;
  const galah::GraphDesc* graph = ResolveSubgraph(node.subgraphPath);

  if (graph == nullptr)
    return ports;

  ports.inputs = static_cast<int>(graph->inputs.size());
  ports.outputs = static_cast<int>(graph->outputs.size());

  for (int port = 0; port < ports.inputs; ++port)
    ports.inputNames.push_back(ports.inputs == 1 ? "In" : "In " + std::to_string(port + 1));

  for (int port = 0; port < ports.outputs; ++port)
    ports.outputNames.push_back(ports.outputs == 1 ? "Out" : "Out " + std::to_string(port + 1));

  return ports;
}

std::vector<galah::ParameterDesc> GalahLab::SubgraphParameters(const galah::NodeDesc& node)
{
  std::vector<galah::ParameterDesc> parameters;
  const galah::GraphDesc* graph = ResolveSubgraph(node.subgraphPath);

  if (graph == nullptr)
    return parameters;

  for (const std::size_t index : galah::SortedExposedNodeIndices(*graph))
  {
    const galah::NodeDesc& inner = graph->nodes[index];

    if (!galah::IsExposedNodeType(inner.typeId))
      continue;

    const galah::ExposureConfig& config = inner.exposure;
    galah::ParameterDesc desc;
    // The composite exposes the inner node's flattened path as its parameter
    // id, so a control wire on the parent targets the compiled inner value.
    desc.id = "n" + std::to_string(index) + "/value";
    desc.name = galah::ExposedNodeDisplayName(inner);
    desc.minValue = config.minValue;
    desc.maxValue = config.maxValue;
    desc.unit = config.unit;
    desc.displayScale =
      std::isfinite(config.displayScale) && config.displayScale > 0.0
        ? config.displayScale
        : 1.0;
    // Exposure kind flags describe the inner value field; Output is a product
    // classification and must not turn the binding row into a source-only row.
    desc.flags = config.flags & (galah::ParameterFlags::Stepped |
                                 galah::ParameterFlags::Boolean |
                                 galah::ParameterFlags::Hidden);
    desc.valueLabels = config.valueLabels;
    desc.description =
      "Exposed by the referenced lab file. Bind it from this graph or explode "
      "the subgraph to edit the inner graph.";

    for (const galah::ParameterValue& value : inner.parameters)
    {
      if (value.id == "value")
      {
        desc.defaultValue = value.value;
        break;
      }
    }

    parameters.push_back(std::move(desc));
  }

  return parameters;
}

std::vector<galah::iplug::NodeFileSlot> GalahLab::SubgraphFileSlots(
  const galah::NodeDesc& node)
{
  std::vector<galah::iplug::NodeFileSlot> slots;
  const galah::GraphDesc* graph = ResolveSubgraph(node.subgraphPath);

  if (graph == nullptr)
    return slots;

  for (const std::size_t index : galah::SortedExposedNodeIndices(*graph))
  {
    const galah::NodeDesc& inner = graph->nodes[index];

    if (!galah::IsFileExposedNodeType(inner.typeId))
      continue;

    galah::iplug::NodeFileSlot slot;
    slot.slot = "n" + std::to_string(index);
    slot.label = galah::ExposedFileDisplayName(inner);
    slot.extension = inner.fileExposure.extension;
    slots.push_back(std::move(slot));
  }

  return slots;
}

std::vector<galah::iplug::NodeActionSlot> GalahLab::SubgraphActionSlots(
  const galah::NodeDesc& node)
{
  std::vector<galah::iplug::NodeActionSlot> slots;
  const galah::GraphDesc* graph = ResolveSubgraph(node.subgraphPath);

  if (graph == nullptr)
    return slots;

  for (const std::size_t index : galah::SortedExposedNodeIndices(*graph))
  {
    const galah::NodeDesc& inner = graph->nodes[index];

    if (!galah::IsActionExposedNodeType(inner.typeId))
      continue;

    galah::iplug::NodeActionSlot slot;
    slot.slot = "n" + std::to_string(index);
    slot.label = galah::ExposedActionDisplayName(inner);
    slots.push_back(std::move(slot));
  }

  return slots;
}

void GalahLab::ExplodeSubgraphNode(std::uint64_t nodeId)
{
  const galah::NodeDesc* node = mDocument.Node(nodeId);

  if (node == nullptr || !galah::IsSubgraphNodeType(node->typeId))
    return;

  const std::string path = node->subgraphPath;
  const galah::GraphDesc* referenced = ResolveSubgraph(path);

  if (referenced == nullptr)
  {
    SetStatus(StatusCategory::Error, "subgraph not found: " + path);
    RefreshStatus();
    return;
  }

  PushUndo("explode");
  const galah::GraphDesc copy = *referenced;

  if (mDocument.ExplodeSubgraph(nodeId, copy))
  {
    mGraphDirty = true;
    mDirty = true;
    SetStatus(StatusCategory::Success, "exploded " + path);
    RefreshCanvas();
    RefreshStatus();
  }
}

