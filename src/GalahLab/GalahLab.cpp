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
#include "galahiplug/ChoiceControls.h"
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/Controls.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/GraphCanvasControl.h"
#include "galahiplug/InfoModal.h"
#include "galahiplug/MenuFieldControl.h"
#include "galahiplug/ProductChrome.h"
#include "galahiplug/ThemeModal.h"
#include "galahiplug/UiElementFactory.h"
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

/** A graph parameter the processor writes (a meter level) is display-only:
 *  the host must not automate it, so it occupies no host/preview slot. */
bool IsOutputOnly(const galah::ExposedParameter& parameter)
{
  return galah::HasFlag(parameter.flags, galah::ParameterFlags::Output);
}

/** The exposed parameter occupying a host/preview slot (document order with
 *  output-only entries skipped), or null past the registered entries. */
const galah::ExposedParameter* HostExposedAt(
  const std::vector<galah::ExposedParameter>& parameters, int hostIndex)
{
  if (hostIndex < 0)
    return nullptr;

  int registered = 0;

  for (const galah::ExposedParameter& parameter : parameters)
  {
    if (IsOutputOnly(parameter))
      continue;

    if (registered == hostIndex)
      return &parameter;

    ++registered;
  }

  return nullptr;
}

// Left sidebar geometry shared by the graph palette and the product editor's
// tabs. The divider sits in the gap between the two rounded panels.
constexpr float kDefaultSidebarWidth = 190.f;
constexpr float kMinSidebarWidth = 150.f;
constexpr float kSidebarGap = 8.f;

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
} // namespace

GalahLab::GalahLab(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
, mTheme(galah::iplug::DefaultDarkTheme())
{
  GetParam(kOutputGain)->InitDouble("Output", 0.0, -60.0, 12.0, 0.1, "dB");

  // Preview slots: re-initialized from the exposed parameters when the
  // preview tab is laid out, so the real kit controls can bind to them.
  for (int index = kPreviewParameter; index < kPreviewParameterEnd; ++index)
    GetParam(index)->InitDouble("Preview", 0.0, 0.0, 1.0, 0.001, "");



  mCatalog = std::make_unique<galah::iplug::NodeCatalog>(galah::lab::MakeLabRegistry(),
                                                        galah::lab::LabTypes());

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

    if (!mDocument.LoadDocumentJson(json, error))
      DBGMSG("startup document: %s\n", error.c_str());
    else
      mDocumentPath = path;
  }

  // Startup hooks for captures and scripts: GALAH_LAB_DOCUMENT opens a file,
  // GALAH_LAB_PRODUCT starts in the product editor, GALAH_LAB_TAB picks
  // parameters/logic/ui/layout, GALAH_LAB_LAYOUT starts in box-drag mode and
  // GALAH_LAB_THEME opens the theme editor.
  if (std::getenv("GALAH_LAB_PRODUCT") != nullptr)
    mProductMode = true;

  if (const char* tab = std::getenv("GALAH_LAB_TAB"))
  {
    const std::string value = tab;

    if (value == "ui")
      mProductTab = 1;
    else if (value == "layout")
      mProductTab = 2;
    else
      mProductTab = 0;
  }

  if (std::getenv("GALAH_LAB_LAYOUT") != nullptr)
    mPreviewLayout = true;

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
      pGraphics->AttachCornerResizer(EUIResizerMode::Size, true);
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
    mThemeModal = nullptr;
    mCanvas = nullptr;
    mUiElementList = nullptr;
    mPreviewMeters.clear();
    mPreviewAttached.clear();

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
    const IBitmap badge = pGraphics->LoadBitmap(GALAH_BADGE_FN);

    // In-app pop-up menus, styled to the theme instead of iPlug's white default.
    pGraphics->AttachPopupMenuControl();
    // Drawn text entry, so editing uses the theme's field colors instead of the
    // platform's white edit box.
    pGraphics->AttachTextEntryControl();

    // Global undo/redo shortcuts; an open text entry keeps its own undo.
    pGraphics->SetKeyHandlerFunc(
      [this, pGraphics](const IKeyPress& key, bool isUp)
      {
        if (isUp || !key.C || pGraphics->GetControlInTextEntry() != nullptr)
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

        return false;
      });

    if (IPopupMenuControl* popup = pGraphics->GetPopupMenuControl())
      galah::iplug::ThemePopupMenu(*popup, theme);

    const IRECT bounds = pGraphics->GetBounds();
    const IRECT header = bounds.GetFromTop(44.f);
    const IRECT body = bounds.GetReducedFromTop(44.f).GetPadded(-8.f);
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

          const IRECT currentBody =
            ui->GetBounds().GetReducedFromTop(44.f).GetPadded(-8.f);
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
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(sidebar, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(canvas, theme));

    const auto attachSidebarDivider = [&]()
    {
      pGraphics->AttachControl(
        new SidebarDividerOverlayControl(body, theme, *sidebarInput));
    };

    const IRECT titleArea = header.GetPadded(-12.f, 0.f, -12.f, 0.f);
    pGraphics->AttachControl(new IBitmapControl(titleArea.GetFromLeft(24.f), badge));
    pGraphics->AttachControl(new ITextControl(titleArea.GetReducedFromLeft(32.f), "GalahLab",
                                             IText(theme.textTitle, EAlign::Near, theme.text)
                                               .WithFont(theme.fontDisplay)));

    // Project actions live in the header; the status line sits before them.
    const IRECT iconArea(header.R - 246.f, header.T + 10.f, header.R - 12.f, header.B - 10.f);
    IRECT iconColumn = iconArea;
    const auto nextIcon = [&iconColumn]()
    {
      const IRECT iconRect = iconColumn.GetFromLeft(24.f);
      iconColumn = iconColumn.GetReducedFromLeft(30.f);
      return iconRect;
    };
    const IText iconText = IText(theme.textNormal, EAlign::Center, theme.dimText)
                             .WithFont(galah::iplug::kRemixIconFont);
    // Switches between the graph canvas and the product editor.
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(),
      [this](IControl*)
      {
        mProductMode = !mProductMode;
        RequestProductLayout();
      },
      mProductMode ? galah::iplug::kIconRiFlowChart : galah::iplug::kIconRiEqualizerLine,
      iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(), [this](IControl*) { Undo(); }, galah::iplug::kIconRiArrowGoBackLine, iconText,
      theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(), [this](IControl*) { Redo(); }, galah::iplug::kIconRiArrowGoForwardLine,
      iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(),
      [this](IControl*)
      {
        if (mDirty)
        {
          mConfirm->Show("Start a new project?", "The current graph has unsaved changes.",
                         "DISCARD", [this]() { NewDocument(); });
          mModalStack.Open(mConfirm);
        }
        else
        {
          NewDocument();
        }
      },
      galah::iplug::kIconRiFileAddLine, iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(), [this](IControl*) { SaveDocument(); }, galah::iplug::kIconRiSave3Line, iconText,
      theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(),
      [this](IControl*)
      {
        if (mDirty)
        {
          mConfirm->Show("Open a project?", "The current graph has unsaved changes.",
                         "DISCARD", [this]() { LoadDocument(); });
          mModalStack.Open(mConfirm);
        }
        else
        {
          LoadDocument();
        }
      },
      galah::iplug::kIconRiFolderOpenLine, iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(), [this](IControl*) { mThemeDirty = true; },
      theme.mode == galah::iplug::Theme::Mode::Dark ? galah::iplug::kIconRiSunLine
                                                   : galah::iplug::kIconRiMoonLine,
      iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(),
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
      galah::iplug::kIconRiSettings3Line, iconText, theme.text));

    pGraphics->AttachControl(
      new ITextControl(IRECT(header.L + 220.f, header.T, iconArea.L - 10.f, header.B), "",
                       IText(theme.textSmall, EAlign::Far, theme.dimText)
                         .WithFont(theme.fontBody)),
      kStatusTag);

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

    const auto attachTheme = [&]()
    {
      // Placed left of center so the product preview stays visible while the
      // colors change.
      const IRECT panelBounds(bounds.MW() - 460.f, bounds.MH() - 200.f, bounds.MW() + 100.f,
                              bounds.MH() + 200.f);
      std::vector<std::string> families;

      for (const auto& [family, path] : AvailableFonts())
        families.push_back(family);

      // Keep the document's current choices selectable even when the font file
      // is not next to it.
      for (const std::string& name : {mDocument.Ui().theme.fontBody,
                                      mDocument.Ui().theme.fontDisplay})
      {
        if (!name.empty() && std::find(families.begin(), families.end(), name) == families.end())
          families.push_back(name);
      }

      mThemeModal = new galah::iplug::ThemeModal(bounds, panelBounds, theme,
                                                mDocument.Ui().theme, families,
                                                [this](const std::string& key)
                                                { OnThemeChanged(key); });
      pGraphics->AttachControl(mThemeModal);
      mThemeModal->SetModalStack(&mModalStack);
      mThemeModal->Hide(true);
    };

    if (mProductMode)
    {
      AttachProductEditor(pGraphics, sidebar, canvas, theme);
      attachSidebarDivider();
      attachConfirm();
      attachInfo();
      attachTheme();

      // Capture hook: open the theme editor without a click.
      if (std::getenv("GALAH_LAB_THEME") != nullptr)
        mReopenThemeModal = true;

      if (mReopenThemeModal && mProductTab == 2)
      {
        mReopenThemeModal = false;
        OpenThemeEditor();
      }

      return;
    }

    auto* canvasControl = new galah::iplug::GraphCanvasControl(canvas.GetPadded(-1.f), mDocument,
                                                               *mCatalog, theme);
    canvasControl->OnStructureChanged = [this]()
    {
      mGraphDirty = true;
      mDirty = true;
    };
    canvasControl->OnBeforeEdit = [this](const std::string& key) { PushUndo(key); };
    canvasControl->OnParameterChanged =
      [this](std::uint64_t nodeId, const std::string& parameterId, double value)
    {
      ApplyParameterToGraph(nodeId, parameterId, value);
      ApplyPreviewCalculations();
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
    canvasControl->OnRequestInfo = [this](std::uint64_t nodeId)
    {
      const int index = mDocument.IndexOf(nodeId);

      if (index >= 0)
        ShowNodeInfo(mDocument.Description().nodes[static_cast<std::size_t>(index)].typeId);
    };
    canvasControl->OnRequestRemoveNode = [this](std::uint64_t nodeId)
    {
      mConfirm->Show("Remove node?", "The node and its connections are removed.", "DELETE",
                     [this, nodeId]() { RemoveNode(nodeId); });
      mModalStack.Open(mConfirm);
    };
    pGraphics->AttachControl(canvasControl, kCanvasTag);
    mCanvas = canvasControl;

    // Sidebar: search field, grouped processor list and the output gain.
    const std::vector<galah::iplug::NodeTypeSource>& types = galah::lab::LabTypes();
    IRECT column = sidebar.GetPadded(-10.f);
    const IRECT outputArea = column.GetFromBottom(30.f);
    column = column.GetReducedFromBottom(38.f);
    const IRECT searchArea = column.GetFromTop(26.f);
    const IRECT listArea = column.GetReducedFromTop(32.f);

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

    pGraphics->AttachControl(
      new galah::iplug::SliderControl(outputArea, kOutputGain, "Output", theme));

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
        mGraphDirty.store(true, std::memory_order_release);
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

  if (mProductDirty)
  {
    mProductDirty = false;

    if (IGraphics* pGraphics = GetUI())
      LayoutUI(pGraphics);

    return;
  }

  if (mGraphDirty.exchange(false))
  {
#if IPLUG_DSP
    // Standalone: the editor and the audio graph share one instance.
    SyncRequiresPrepareToDocument();
    RebuildGraph(true);
    RefreshCanvas();
    UpdatePreviewUiState();

    // The parameters tab lists the compiled graph parameters, so a graph
    // structure change (including exposing one) refreshes that list too.
    if (mProductMode && mProductTab == 0)
      RequestProductLayout();
#else
    // Split Wasm build: the audio graph lives in the DSP module.
    SendGraphToDSP();
#endif
  }

  UpdatePreviewMeters();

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
  {
    ApplyOutputGain();
    return;
  }

  // Preview controls write through the exposed parameter into the graph.
  if (paramIdx >= kPreviewParameter && paramIdx < kPreviewParameterEnd)
  {
    if (mActiveGraph == nullptr)
      return;

    const galah::ExposedParameter* parameter = HostExposedAt(
      mDocument.Product().parameters, paramIdx - kPreviewParameter);

    if (parameter == nullptr)
      return;

    const int store = galah::FindParameterIndex(*mActiveGraph, parameter->path);

    if (store < 0)
      return;

    // A parameter the processor reads in Prepare() cannot take effect
    // through the store: keep it in the document and rebuild instead.
    const galah::ParameterInfo& info = mParameters[static_cast<std::size_t>(store)];

    if (galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
    {
      mDocument.SetParameter(mDocument.NodeIdAt(info.node), info.desc.id,
                             GetParam(paramIdx)->Value());
      mGraphDirty = true;
      return;
    }

    mActiveGraph->SetParameter(store, GetParam(paramIdx)->Value());
    ApplyPreviewCalculations();
  }
}

void GalahLab::ApplyOutputGain()
{
  mOutputGain.store(std::pow(10.0, GetParam(kOutputGain)->Value() / 20.0),
                    std::memory_order_relaxed);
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
  ClearHistories();
  mDocumentPath.clear();
  mLoadedFonts.clear();
  mBitmaps.clear();
  mSelectedExposed.clear();
  mSelectedParameter.clear();
  mSelectedUiElement.clear();
  mUiElementListScroll = 0.f;
  // Start a fresh product document so the canvas and UI spec take their
  // defaults instead of carrying over the previous product's design.
  mDocument = galah::iplug::GraphDocument{};

  const std::uint64_t node = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(node, "gain", 1.0);
  mDocument.SetGraphInput(node, 0);
  mDocument.SetGraphOutput(node, 0);
  mDocument.Select(node);

  mDirty = false;
  RequestProductLayout();
  RebuildGraph(false);
  RefreshCanvas();
  mStatus = "new project";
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

void GalahLab::SaveDocument()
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
    fileName.Set(mDocumentPath.filename().string().c_str());
    path.Set(mDocumentPath.parent_path().string().c_str());
  }

  pGraphics->PromptForFile(
    fileName, path, EFileAction::Save, "json",
    [this](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);
      std::ofstream output(file, std::ios::binary);

      if (output)
      {
        output << mDocument.SaveDocumentJson();
        mStatus = "saved " + file.filename().string();
        mDocumentPath = file;
        mDirty = false;
      }
      else
      {
        mStatus = "cannot write " + file.string();
      }

      RefreshStatus();
    });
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
        mStatus = "cannot read " + file.string();
        RefreshStatus();
        return;
      }

      const std::string json{std::istreambuf_iterator<char>(input),
                             std::istreambuf_iterator<char>()};
      std::string error;

      if (mDocument.LoadDocumentJson(json, error))
      {
        ClearHistories();
        mDocumentPath = file;
        mLoadedFonts.clear();
        mBitmaps.clear();
        mSelectedExposed.clear();
        mSelectedParameter.clear();
        mUiElementListScroll = 0.f;
        mGraphDirty = true;
        RequestProductLayout();
        mDirty = false;
        mStatus = "loaded " + file.filename().string();
        RefreshCanvas();
      }
      else
      {
        mStatus = "load failed: " + error;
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

      if (mDocument.SetState(nodeId, stateKey, file.string()))
      {
        mGraphDirty = true;
        mDirty = true;
        mStatus = "file: " + file.filename().string();
        RefreshCanvas();
        RefreshStatus();
      }
    });
#endif
}

void GalahLab::RebuildGraph(bool fade)
{
#if IPLUG_DSP
  galah::CompileResult compiled = galah::Compile(mDocument.Description(), galah::lab::MakeLabRegistry());

  if (!compiled.graph)
  {
    mStatus = "compile failed";

    for (const galah::GraphError& error : compiled.errors)
      mStatus += " | " + error.message;

    RefreshStatus();
    return;
  }

  const double sampleRate = mSampleRate.load(std::memory_order_relaxed);
  compiled.graph->Prepare({sampleRate > 0.0 ? sampleRate : 48000.0, kMaxBlockSize});
  mParameters = compiled.graph->GetParameters();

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
  mStatus = "ok";
#else
  mStatus = "graph edits preview here; audio runs in the DSP module";
#endif
  RefreshStatus();
}

void GalahLab::ApplyParameterToGraph(std::uint64_t nodeId, const std::string& parameterId,
                                    double value)
{
  const int index = mDocument.IndexOf(nodeId);

  if (index < 0)
    return;

  const std::string path = "n" + std::to_string(index) + "/" + parameterId;

#if IPLUG_DSP
  if (mActiveGraph == nullptr)
    return;

  for (const galah::ParameterInfo& info : mParameters)
  {
    if (info.path == path)
    {
      // A parameter the processor reads in Prepare() (latency, allocation)
      // cannot take effect through the store: keep it in the document and
      // rebuild the graph instead.
      if (galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
      {
        mDocument.SetParameter(nodeId, parameterId, value);
        mGraphDirty.store(true);
        return;
      }

      mActiveGraph->SetParameter(info.index, value);
      return;
    }
  }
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

    if (mActiveGraph != nullptr)
    {
      std::vector<std::uint64_t> activeNodes;
      const galah::GraphDesc& graph = mActiveGraph->GetDescription();

      for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
      {
        if (mActiveGraph->IsNodeEnabled(index))
          activeNodes.push_back(graph.nodes[static_cast<std::size_t>(index)].id);
      }

      mCanvas->SetActiveNodes(std::move(activeNodes));
    }
  }

  if (IControl* canvas = pGraphics->GetControlWithTag(kCanvasTag))
    canvas->SetDirty(false);
#endif
}

void GalahLab::RefreshStatus()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  if (IControl* control = pGraphics->GetControlWithTag(kStatusTag))
  {
    static_cast<ITextControl*>(control)->SetStr(mStatus.c_str());
    control->SetDirty(false);
  }
#endif
}

galah::ExposedParameter* GalahLab::FindExposed(const std::string& id)
{
  for (galah::ExposedParameter& parameter : mDocument.Product().parameters)
  {
    if (parameter.id == id)
      return &parameter;
  }

  return nullptr;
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

void GalahLab::ReportProductStatus()
{
  std::vector<galah::ProductError> errors;
  galah::ValidateProduct(mDocument.Product(), mActiveGraph, errors);

  std::vector<std::string> uiErrors;
  galah::iplug::ValidateUi(mDocument.Ui(), mDocument.Product(), uiErrors);

  const std::size_t count = errors.size() + uiErrors.size();

  if (count == 0)
  {
    mStatus = "product ok";
  }
  else
  {
    mStatus = "product: " + (errors.empty() ? uiErrors.front() : errors.front().message);

    if (count > 1)
      mStatus += " (+" + std::to_string(count - 1) + ")";
  }

  RefreshStatus();
}

void GalahLab::RefreshPreviewTheme()
{
  mPreviewTheme = galah::iplug::DefaultDarkTheme();
  galah::iplug::ApplyUiTheme(mPreviewTheme, mDocument.Ui().theme);
  mPreviewBodyFont = mDocument.Ui().theme.fontBody;
  mPreviewDisplayFont = mDocument.Ui().theme.fontDisplay;

  if (!mPreviewBodyFont.empty())
    mPreviewTheme.fontBody = mPreviewBodyFont.c_str();

  if (!mPreviewDisplayFont.empty())
    mPreviewTheme.fontDisplay = mPreviewDisplayFont.c_str();
}

std::vector<std::pair<std::string, std::string>> GalahLab::AvailableFonts() const
{
  std::vector<std::pair<std::string, std::string>> fonts;

  if (mDocumentPath.empty())
    return fonts;

  std::error_code error;
  const std::filesystem::path directory = mDocumentPath.parent_path() / "resources" / "fonts";

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::directory_iterator(directory, error))
  {
    if (!entry.is_regular_file())
      continue;

    const std::string extension = Lowercase(entry.path().extension().string());

    if (extension != ".ttf" && extension != ".otf")
      continue;

    const std::string family = entry.path().stem().string();

    // The icon fonts are loaded by the kit, not chosen as text fonts.
    if (family == "remixicon" || family == "fontaudio")
      continue;

    fonts.emplace_back(family, entry.path().string());
  }

  std::sort(fonts.begin(), fonts.end());
  return fonts;
}

std::vector<std::string> GalahLab::AvailableImages() const
{
  std::vector<std::string> images;

  if (mDocumentPath.empty())
    return images;

  std::error_code error;
  const std::filesystem::path resources = mDocumentPath.parent_path() / "resources";

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::recursive_directory_iterator(resources, error))
  {
    if (!entry.is_regular_file())
      continue;

    // Extensions are matched case-insensitively. These are the bitmap formats
    // iPlug's NanoVG LoadBitmap supports (BitmapExtSupported in iPlug2).
    const std::string extension = Lowercase(entry.path().extension().string());

    if (extension != ".png" && extension != ".jpg" && extension != ".jpeg")
      continue;

    images.push_back(entry.path().filename().string());
  }

  std::sort(images.begin(), images.end());
  images.erase(std::unique(images.begin(), images.end()), images.end());
  return images;
}

void GalahLab::RequestProductLayout()
{
  if (mUiElementList != nullptr)
    mUiElementListScroll = mUiElementList->ScrollOffset();

  mProductDirty = true;
}

void GalahLab::OnThemeChanged(const std::string& key)
{
  PushUndo("ui.theme:" + key);
  mDirty = true;

  // A rebuild recreates every preview control from the updated theme, which
  // covers fonts, palette and type scale consistently. It is deferred to
  // OnIdle so the modal's own callback can finish, and the modal reopens after.
  galah::iplug::ApplyUiTheme(mPreviewTheme, mDocument.Ui().theme);
  mReopenThemeModal = true;
  RequestProductLayout();
}

#if IPLUG_EDITOR
namespace
{
/** Strict number parse for the editor fields: whole string, finite value. */
bool ParseNumber(const char* text, double& value)
{
  if (text == nullptr || *text == '\0')
    return false;

  char* end = nullptr;
  const double parsed = std::strtod(text, &end);

  if (end == text || *end != '\0' || !std::isfinite(parsed))
    return false;

  value = parsed;
  return true;
}

/** Trims leading/trailing whitespace from a field text. */
std::string TrimText(const std::string& text)
{
  std::size_t begin = 0;
  std::size_t end = text.size();

  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
    ++begin;

  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
    --end;

  return text.substr(begin, end - begin);
}

/** Comma-separated labels for an exposed parameter's editable field. */
std::string JoinLabels(const std::vector<std::string>& labels)
{
  std::string joined;

  for (const std::string& label : labels)
  {
    if (!joined.empty())
      joined += ", ";

    joined += label;
  }

  return joined;
}

std::vector<std::string> SplitLabels(const char* text)
{
  std::vector<std::string> labels;

  if (text == nullptr)
    return labels;

  std::string item;
  const std::string all = text;

  for (std::size_t index = 0; index <= all.size(); ++index)
  {
    if (index < all.size() && all[index] != ',')
    {
      item.push_back(all[index]);
      continue;
    }

    item = TrimText(item);

    if (!item.empty())
      labels.push_back(std::move(item));

    item.clear();
  }

  return labels;
}

const char* ExposedKindName(const galah::ExposedParameter& parameter)
{
  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean))
    return "Toggle";

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped) &&
      parameter.valueLabels.size() >= 2)
    return "Choice";

  return "Number";
}

/** Human summary such as "Toggle: Off, On" or "Choice: A, B". */
std::string ExposedKindSummary(const galah::ExposedParameter& parameter)
{
  const char* kind = ExposedKindName(parameter);

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean))
  {
    const std::vector<std::string>& labels = parameter.valueLabels;
    return std::string(kind) + ": " +
           (labels.size() >= 2 ? JoinLabels(labels) : std::string("Off, On"));
  }

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped) &&
      parameter.valueLabels.size() >= 2)
    return std::string(kind) + ": " + JoinLabels(parameter.valueLabels);

  return kind;
}

double SnapExposedParameter(const galah::ExposedParameter& parameter, double value)
{
  galah::ParameterDesc desc;
  desc.minValue = parameter.minValue;
  desc.maxValue = parameter.maxValue;
  desc.defaultValue = parameter.defaultValue;
  desc.flags = parameter.flags;
  return galah::SnapToDomain(desc, value);
}

/** Shared continuous-parameter readout: the stored value first, then the
 *  scaled value and unit when a scale applies ("0.5 (50%)"), or the value and
 *  its unit ("18 dB", "0.2"). The unit is part of the text, so the caller
 *  leaves the host parameter label empty to avoid duplicating it. */
IParam::DisplayFunc ExposedDisplayFunc(const galah::ExposedParameter& parameter)
{
  const double scale =
    std::isfinite(parameter.displayScale) && parameter.displayScale > 0.0
      ? parameter.displayScale
      : 1.0;
  const std::string unit = parameter.unit;
  return [scale, unit](double value, WDL_String& display)
  {
    const std::string formatted = galah::FormatParameterValue(value, unit, scale);
    display.Set(formatted.c_str());
  };
}

/** Glyph shown next to a UI element in the element lists. */
const char* UiElementIcon(galah::iplug::UiElementType type)
{
  switch (type)
  {
    case galah::iplug::UiElementType::Knob: return galah::iplug::kIconRiEqualizerLine;
    case galah::iplug::UiElementType::Slider: return galah::iplug::kIconRiDragMoveLine;
    case galah::iplug::UiElementType::Button:
      return galah::iplug::kIconRiCheckboxBlankCircleLine;
    case galah::iplug::UiElementType::Toggle: return galah::iplug::kIconRiToggleLine;
    case galah::iplug::UiElementType::Meter: return galah::iplug::kIconRiBarChartLine;
    case galah::iplug::UiElementType::Label: return galah::iplug::kIconRiText;
    case galah::iplug::UiElementType::Panel: return galah::iplug::kIconRiLayoutGridLine;
    case galah::iplug::UiElementType::Tab: return galah::iplug::kIconRiTabletLine;
    case galah::iplug::UiElementType::Footswitch: return galah::iplug::kIconRiFootprintLine;
    case galah::iplug::UiElementType::Led: return galah::iplug::kIconRiLightbulbLine;
    case galah::iplug::UiElementType::Image: return galah::iplug::kIconRiImageLine;
  }

  return galah::iplug::kIconRiListSettingsLine;
}

/** One-line summary of a UI element for the element lists: id, type, and the
 *  bound parameter (or the image asset when nothing is bound). */
std::string UiElementListLabel(const galah::iplug::UiElement& element)
{
  std::string label = element.id + "  " + galah::iplug::UiElementTypeName(element.type);

  if (!element.parameter.empty())
    label += "  [" + element.parameter + "]";
  else if (!element.asset.empty())
    label += "  [" + element.asset + "]";

  return label;
}

/** The current theme's palette as document data, to seed custom editing. */
galah::iplug::UiPalette PaletteFromTheme(const galah::iplug::Theme& theme)
{
  const auto toUi = [](const ::iplug::igraphics::IColor& color)
  { return galah::iplug::UiColor{color.R, color.G, color.B, color.A}; };

  return {toUi(theme.background), toUi(theme.panel),    toUi(theme.panelBorder),
          toUi(theme.header),     toUi(theme.text),     toUi(theme.dimText),
          toUi(theme.accent),     toUi(theme.danger)};
}

galah::iplug::UiTypeScale ScaleFromTheme(const galah::iplug::Theme& theme)
{
  return {theme.textSmall, theme.textNormal, theme.textLarge, theme.textTitle};
}

/**
 * The lab's own editor controls live in galahiplug when they are reusable
 * (MenuFieldControl, ListControl, the product controls); this namespace holds
 * only what is specific to the lab.
 */
} // namespace

void GalahLab::AttachProductEditor(IGraphics* pGraphics, const IRECT& sidebar,
                                   const IRECT& canvas, const galah::iplug::Theme& theme)
{
  const IText smallText =
    IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody);
  const IText iconText =
    IText(theme.textNormal, EAlign::Center, theme.dimText).WithFont(galah::iplug::kRemixIconFont);

  ReportProductStatus();

  // Tabs: parameters, logic, UI spec or the preview.
  IRECT content = canvas.GetPadded(-10.f);
  const IRECT tabArea = content.GetFromTop(24.f).GetFromLeft(540.f);
  content = content.GetReducedFromTop(32.f);

  const IText tabText =
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
  IRECT tab = tabArea.GetFromLeft(124.f);
  const auto attachTab = [&](const char* label, int index)
  {
    pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
      tab,
      [this, index](IControl*)
      {
        mProductTab = index;
        RequestProductLayout();
      },
      label, theme, mProductTab == index ? theme.accent : theme.header, tabText));
    tab = tab.GetTranslated(tab.W() + 6.f, 0.f);
  };
  attachTab("PARAMETERS", 0);
  attachTab("UI ELEMENTS", 1);
  attachTab("LAYOUT EDITOR", 2);

  if (mProductTab == 0)
    AttachParameterEditor(pGraphics, sidebar, content, theme, smallText, iconText);
  else if (mProductTab == 1)
    AttachUiEditor(pGraphics, sidebar, content, theme, smallText, iconText);
  else
    AttachPreview(pGraphics, sidebar, content, theme, smallText);
}

void GalahLab::AttachParameterEditor(IGraphics* pGraphics, const IRECT& sidebar,
                                     const IRECT& content, const galah::iplug::Theme& theme,
                                     const IText& smallText, const IText& iconText)
{
  // Sidebar: the parameters currently exposed to the host, in host order,
  // with their actions.
  IRECT column = sidebar.GetPadded(-10.f);
  const IRECT actionsArea = column.GetFromBottom(24.f);
  column = column.GetReducedFromBottom(32.f);
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "EXPOSED", smallText));
  const IRECT exposedArea = column.GetReducedFromTop(22.f);

  const auto findParameter =
    [this](const std::string& path) -> const galah::ParameterInfo*
  {
    for (const galah::ParameterInfo& info : mParameters)
    {
      if (info.path == path)
        return &info;
    }

    return nullptr;
  };

  // A value node's control targets, for showing what an exposed entry drives.
  const auto targetText = [this](const galah::ExposedParameter& parameter)
  {
    const int nodeIndex = galah::iplug::GraphDocument::NodeIndexFromPath(parameter.path);

    if (nodeIndex < 0 ||
        nodeIndex >= static_cast<int>(mDocument.Description().nodes.size()))
      return parameter.path;

    const galah::NodeDesc& node =
      mDocument.Description().nodes[static_cast<std::size_t>(nodeIndex)];

    if (node.typeId != "value")
      return parameter.path;

    std::string targets;

    for (const galah::ControlWire& wire : mDocument.Description().controlWires)
    {
      if (wire.fromNode != nodeIndex || wire.fromParameter != "value" ||
          wire.toNode < 0 ||
          wire.toNode >= static_cast<int>(mDocument.Description().nodes.size()))
        continue;

      if (!targets.empty())
        targets += ", ";

      targets += mDocument.Description().nodes[static_cast<std::size_t>(wire.toNode)].typeId +
                 "." + wire.toParameter;
    }

    return targets.empty() ? std::string("(unconnected)") : targets;
  };

  // Ignore selections that an edit or undo removed.
  if (!mSelectedExposed.empty() && FindExposed(mSelectedExposed) == nullptr)
    mSelectedExposed.clear();

  if (!mSelectedParameter.empty())
  {
    const int nodeIndex = galah::iplug::GraphDocument::NodeIndexFromPath(mSelectedParameter);

    if (nodeIndex < 0 ||
        nodeIndex >= static_cast<int>(mDocument.Description().nodes.size()))
      mSelectedParameter.clear();
  }

  std::vector<galah::iplug::ListItem> exposedItems;

  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
  {
    exposedItems.push_back({parameter.id,
                            parameter.name.empty() ? parameter.id : parameter.name, ""});
  }

  // Start on the first entry so the panel shows something.
  if (mSelectedExposed.empty() && mSelectedParameter.empty() && !exposedItems.empty())
  {
    mSelectedExposed = exposedItems.front().id;

    if (const galah::ExposedParameter* parameter = FindExposed(mSelectedExposed))
      mSelectedParameter = parameter->path;
  }
  else if (mSelectedExposed.empty() && mSelectedParameter.empty() &&
           !mParameters.empty())
  {
    // With nothing exposed yet, select the first graph parameter so the panel
    // explains its state and offers to expose it.
    mSelectedParameter = mParameters.front().path;
  }

  auto* exposedList = new galah::iplug::ListControl(exposedArea, theme, std::move(exposedItems));
  exposedList->SetSelected(mSelectedExposed);
  exposedList->OnSelect = [this](const std::string& id)
  {
    mSelectedExposed = id;

    if (const galah::ExposedParameter* parameter = FindExposed(id))
      mSelectedParameter = parameter->path;
    else
      mSelectedParameter.clear();

    RequestProductLayout();
  };
  pGraphics->AttachControl(exposedList);

  const float actionWidth = actionsArea.W() / 3.f;
  const IRECT removeArea(actionsArea.L, actionsArea.T, actionsArea.L + actionWidth,
                         actionsArea.B);
  const IRECT upArea(removeArea.R, actionsArea.T, removeArea.R + actionWidth, actionsArea.B);
  const IRECT downArea(upArea.R, actionsArea.T, actionsArea.R, actionsArea.B);
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    removeArea, [this](IControl*) { RemoveSelectedExposed(); },
    galah::iplug::kIconRiDeleteBinLine, iconText, theme.text));
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    upArea, [this](IControl*) { MoveSelectedExposed(-1); }, galah::iplug::kIconRiArrowUpLine,
    iconText, theme.text));
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    downArea, [this](IControl*) { MoveSelectedExposed(1); }, galah::iplug::kIconRiArrowDownLine,
    iconText, theme.text));

  // Canvas: graph parameters on the left, the selected one on the right.
  const float leftWidth = content.W() * 0.46f;
  const IRECT availableColumn = content.GetFromLeft(leftWidth);
  const IRECT fieldsColumn = content.GetReducedFromLeft(leftWidth + 12.f);

  pGraphics->AttachControl(new ITextControl(availableColumn.GetFromTop(16.f),
                                            "GRAPH PARAMETERS", smallText));
  IRECT availableRows = availableColumn.GetReducedFromTop(20.f);
  const IRECT searchArea = availableRows.GetFromTop(24.f);
  const IRECT availableArea = availableRows.GetReducedFromTop(30.f);

  std::vector<galah::iplug::ListItem> availableItems;

  for (const galah::ParameterInfo& info : mParameters)
  {
    const auto exposure = mDocument.ExposureOf(info.node, info.desc.id);
    const bool exposed =
      exposure.kind == galah::iplug::GraphDocument::ParameterExposure::Kind::Direct ||
      exposure.kind ==
        galah::iplug::GraphDocument::ParameterExposure::Kind::FromExposedSource;
    std::string label = info.path + "  " + info.desc.name;

    if (exposed)
      label += "  EXPOSED";

    availableItems.push_back(
      {info.path, label, "", false,
       exposed ? galah::iplug::kIconRiPushpinLine : galah::iplug::kIconRiEqualizerLine});
  }

  auto* availableList =
    new galah::iplug::ListControl(availableArea, theme, std::move(availableItems),
                                 galah::iplug::kRemixIconFont);
  availableList->SetSelected(mSelectedParameter);
  availableList->OnSelect = [this, findParameter](const std::string& path)
  {
    mSelectedParameter = path;
    mSelectedExposed.clear();

    const galah::ParameterInfo* info = findParameter(path);

    if (info != nullptr)
    {
      const auto exposure = mDocument.ExposureOf(info->node, info->desc.id);

      if (const galah::ExposedParameter* exposed = FindExposed(exposure.exposedId))
        mSelectedExposed = exposed->id;
    }

    RequestProductLayout();
  };
  pGraphics->AttachControl(availableList);

  auto* search =
    new galah::iplug::TextEntryControl(searchArea, "", theme, "search graph parameters...");
  search->OnChange = [availableList](const char* query) { availableList->SetFilter(query); };
  pGraphics->AttachControl(search);

  galah::ExposedParameter* selected = FindExposed(mSelectedExposed);
  const galah::ParameterInfo* selectedInfo = findParameter(mSelectedParameter);
  galah::iplug::GraphDocument::ParameterExposure exposure;

  if (!mSelectedParameter.empty())
    exposure = mDocument.ExposureOfPath(mSelectedParameter);

  IRECT rows = fieldsColumn;

  if (!mSelectedParameter.empty())
  {
    const std::string title =
      selectedInfo != nullptr ? mSelectedParameter + "  " + selectedInfo->desc.name
                              : mSelectedParameter;
    pGraphics->AttachControl(new ITextControl(
      rows.GetFromTop(18.f), title.c_str(),
      IText(theme.textSmall, EAlign::Near, theme.text).WithFont(theme.fontBody)));
    rows = rows.GetReducedFromTop(22.f);

    const bool exposed =
      exposure.kind == galah::iplug::GraphDocument::ParameterExposure::Kind::Direct ||
      exposure.kind ==
        galah::iplug::GraphDocument::ParameterExposure::Kind::FromExposedSource;
    std::string status;

    switch (exposure.kind)
    {
      case galah::iplug::GraphDocument::ParameterExposure::Kind::Direct:
        status = "EXPOSED AS  " + exposure.exposedId;
        break;
      case galah::iplug::GraphDocument::ParameterExposure::Kind::FromExposedSource:
        status = "DRIVEN BY EXPOSED VALUE  " + exposure.exposedId;
        break;
      case galah::iplug::GraphDocument::ParameterExposure::Kind::FromLogic:
        status = "DRIVEN BY LOGIC  " + exposure.sourcePath;
        break;
      case galah::iplug::GraphDocument::ParameterExposure::Kind::None:
        status = "NOT EXPOSED";
        break;
    }

    pGraphics->AttachControl(new ITextControl(
      rows.GetFromTop(18.f), status.c_str(),
      exposed
        ? IText(theme.textSmall, EAlign::Near, theme.text).WithFont(theme.fontBody)
        : smallText));
    rows = rows.GetReducedFromTop(24.f);
  }

  if (selected == nullptr)
  {
    if (mSelectedParameter.empty())
    {
      pGraphics->AttachControl(new ITextControl(
        rows.GetFromTop(18.f), "Select a graph parameter to inspect or expose it.",
        smallText));
    }
    else if (exposure.kind == galah::iplug::GraphDocument::ParameterExposure::Kind::None)
    {
      pGraphics->AttachControl(new ITextControl(
        rows.GetFromTop(18.f),
        "Internal to the graph. Expose it to add a host parameter.", smallText));
      rows = rows.GetReducedFromTop(24.f);
      const IRECT buttonArea = rows.GetFromTop(26.f).GetFromLeft(std::min(230.f, rows.W()));
      pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
        buttonArea, [this](IControl*) { ExposeParameter(mSelectedParameter); },
        "EXPOSE TO HOST", theme, theme.accent,
        IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)));
    }
    else if (exposure.kind ==
             galah::iplug::GraphDocument::ParameterExposure::Kind::FromLogic)
    {
      const std::string driven =
        "A control wire from " + exposure.sourcePath + " drives this value.";
      pGraphics->AttachControl(new ITextControl(rows.GetFromTop(18.f), driven.c_str(), smallText));
      rows = rows.GetReducedFromTop(22.f);
      pGraphics->AttachControl(new ITextControl(
        rows.GetFromTop(18.f),
        "Select that source and expose it to add a host parameter.", smallText));
    }
    else
    {
      pGraphics->AttachControl(new ITextControl(
        rows.GetFromTop(18.f), "Driven by the exposed value above.", smallText));
    }

    return;
  }

  enum class Field
  {
    Id,
    Name,
    Group,
    Unit,
    Kind,
    Labels,
    Min,
    Max,
    Default,
    Skew,
    Scale
  };

  // Looks the entry up again: an id edit retargets the following edits.
  const auto update = [this](Field field, const char* text)
  {
    galah::ExposedParameter* parameter = FindExposed(mSelectedExposed);

    if (parameter == nullptr)
      return;

    PushUndo("product.param:" + mSelectedExposed + ":" +
             std::to_string(static_cast<int>(field)));

    const std::string value = text != nullptr ? text : "";
    const double previousDefault = parameter->defaultValue;
    bool changed = false;
    double number = 0.0;

    switch (field)
    {
      case Field::Id:
        if (!value.empty())
        {
          parameter->id = value;
          mSelectedExposed = value;
          changed = true;
        }
        break;
      case Field::Name: parameter->name = value; changed = true; break;
      case Field::Group: parameter->group = value; changed = true; break;
      case Field::Unit: parameter->unit = value; changed = true; break;
      case Field::Kind:
      {
        const std::string kind = Lowercase(TrimText(value));
        bool recognized = true;

        if (kind == "toggle" || kind == "boolean" || kind == "bool")
        {
          parameter->flags = parameter->flags | galah::ParameterFlags::Stepped |
                             galah::ParameterFlags::Boolean;

          if (parameter->valueLabels.size() != 2)
            parameter->valueLabels = {"Off", "On"};

          parameter->minValue = 0.0;
          parameter->maxValue = 1.0;
        }
        else if (kind == "choice" || kind == "stepped" || kind == "enum")
        {
          parameter->flags =
            (parameter->flags & ~galah::ParameterFlags::Boolean) |
            galah::ParameterFlags::Stepped;

          if (parameter->valueLabels.size() < 2)
          {
            parameter->valueLabels = {"A", "B"};
            parameter->minValue = 0.0;
            parameter->maxValue = 1.0;
          }
          else
          {
            parameter->minValue =
              std::isfinite(parameter->minValue) ? std::round(parameter->minValue) : 0.0;
            parameter->maxValue =
              parameter->minValue +
              static_cast<double>(parameter->valueLabels.size() - 1);
          }
        }
        else if (kind == "number" || kind == "numeric" || kind == "continuous" ||
                 kind == "double" || kind == "float")
        {
          parameter->flags =
            parameter->flags &
            ~(galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean);
          parameter->valueLabels.clear();
        }
        else
        {
          recognized = false;
        }

        if (recognized)
        {
          parameter->defaultValue = SnapExposedParameter(*parameter, parameter->defaultValue);
          changed = true;
        }
        break;
      }
      case Field::Labels:
      {
        const std::vector<std::string> labels = SplitLabels(value.c_str());

        if (galah::HasFlag(parameter->flags, galah::ParameterFlags::Boolean))
        {
          parameter->valueLabels =
            labels.size() == 2 ? labels : std::vector<std::string>{"Off", "On"};
          parameter->minValue = 0.0;
          parameter->maxValue = 1.0;
        }
        else if (labels.size() > 1)
        {
          parameter->valueLabels = labels;
          parameter->flags = parameter->flags | galah::ParameterFlags::Stepped;
          parameter->minValue =
            std::isfinite(parameter->minValue) ? std::round(parameter->minValue) : 0.0;
          parameter->maxValue =
            parameter->minValue + static_cast<double>(labels.size() - 1);
        }
        else
        {
          // Labels only mean something for a choice; one stray label would
          // otherwise be shown in place of a number.
          parameter->valueLabels.clear();
          parameter->flags = parameter->flags & ~galah::ParameterFlags::Stepped;
        }

        parameter->defaultValue = SnapExposedParameter(*parameter, parameter->defaultValue);
        changed = true;
        break;
      }
      case Field::Min:
        if (ParseNumber(value.c_str(), number) &&
            !galah::HasFlag(parameter->flags, galah::ParameterFlags::Boolean))
        {
          const bool choice =
            galah::HasFlag(parameter->flags, galah::ParameterFlags::Stepped) &&
            parameter->valueLabels.size() > 1;

          parameter->minValue = choice ? std::round(number) : number;

          if (choice)
            parameter->maxValue =
              parameter->minValue +
              static_cast<double>(parameter->valueLabels.size() - 1);

          parameter->defaultValue =
            SnapExposedParameter(*parameter, parameter->defaultValue);
          changed = true;
        }
        break;
      case Field::Max:
      {
        const bool choice =
          galah::HasFlag(parameter->flags, galah::ParameterFlags::Stepped) &&
          parameter->valueLabels.size() > 1;

        if (!galah::HasFlag(parameter->flags, galah::ParameterFlags::Boolean) &&
            !choice && ParseNumber(value.c_str(), number))
        {
          parameter->maxValue = number;
          parameter->defaultValue =
            SnapExposedParameter(*parameter, parameter->defaultValue);
          changed = true;
        }
        break;
      }
      case Field::Default:
        if (ParseNumber(value.c_str(), number))
        {
          parameter->defaultValue = SnapExposedParameter(*parameter, number);
          changed = true;
        }
        break;
      case Field::Skew:
        if (ParseNumber(value.c_str(), number) && number > 0.0)
        {
          parameter->skew = number;
          changed = true;
        }
        break;
      case Field::Scale:
        if (ParseNumber(value.c_str(), number) && number > 0.0)
        {
          parameter->displayScale = number;
          changed = true;
        }
        break;
    }

    const bool domainField =
      field == Field::Kind || field == Field::Labels || field == Field::Min ||
      field == Field::Max || field == Field::Default || field == Field::Scale;

    // A directly exposed entry stores its value in a value node: keep the
    // node's document value in step when the snapped default moves.
    if (changed && domainField &&
        (field == Field::Default || parameter->defaultValue != previousDefault))
    {
      const int nodeIndex =
        galah::iplug::GraphDocument::NodeIndexFromPath(parameter->path);

      if (nodeIndex >= 0 &&
          nodeIndex < static_cast<int>(mDocument.Description().nodes.size()))
      {
        const galah::NodeDesc& node =
          mDocument.Description().nodes[static_cast<std::size_t>(nodeIndex)];

        if (node.typeId == "value")
        {
          mDocument.SetParameter(node.id, "value", parameter->defaultValue);
          mGraphDirty = true;
        }
      }
    }

    mDirty = true;
    ReportProductStatus();

    if (domainField)
    {
      if (mCanvas != nullptr)
        mCanvas->RefreshFields();

      RequestProductLayout();
    }
  };

  const IRECT pathRow = rows.GetFromTop(20.f);
  rows = rows.GetReducedFromTop(26.f);
  const std::string targetLabel = "target: " + targetText(*selected);
  pGraphics->AttachControl(new ITextControl(pathRow, targetLabel.c_str(), smallText));

  const IRECT kindRow = rows.GetFromTop(18.f);
  rows = rows.GetReducedFromTop(24.f);
  const std::string kindLabel = "kind: " + ExposedKindSummary(*selected);
  pGraphics->AttachControl(new ITextControl(kindRow, kindLabel.c_str(), smallText));

  const auto addRow = [&rows, pGraphics, &theme, &smallText](
                        const char* label, const std::string& value,
                        std::function<void(const char*)> onChange,
                        const char* placeholder = "", bool editable = true)
  {
    const IRECT row = rows.GetFromTop(22.f);
    rows = rows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(60.f), label, smallText));
    auto* entry = new galah::iplug::TextEntryControl(row.GetReducedFromLeft(64.f), value.c_str(),
                                                     theme, placeholder);

    if (editable)
      entry->OnChange = std::move(onChange);

    pGraphics->AttachControl(entry);

    if (!editable)
      entry->SetDisabled(true);
  };

  const auto addMenuRow = [&rows, pGraphics, &theme, &smallText](
                            const char* label, std::vector<std::string> items,
                            const std::string& value,
                            std::function<void(const char*)> onChange)
  {
    const IRECT row = rows.GetFromTop(22.f);
    rows = rows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(60.f), label, smallText));
    auto* menu = new galah::iplug::MenuFieldControl(
      row.GetReducedFromLeft(64.f),
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme);
    menu->SetItems(std::move(items));
    menu->SetValue(value);
    menu->OnChange = [onChange = std::move(onChange)](const std::string& selected)
    { onChange(selected.c_str()); };
    pGraphics->AttachControl(menu);
  };

  char formatted[64];
  const auto format = [&formatted](double value)
  {
    std::snprintf(formatted, sizeof(formatted), "%.6g", value);
    return std::string(formatted);
  };

  const bool toggle =
    galah::HasFlag(selected->flags, galah::ParameterFlags::Boolean);
  const bool choice =
    !toggle &&
    galah::HasFlag(selected->flags, galah::ParameterFlags::Stepped) &&
    selected->valueLabels.size() > 1;
  const char* labelsPlaceholder =
    toggle ? "off label, on label"
           : (choice ? "comma-separated: Dry, Warm, Lead"
                     : "two or more comma-separated labels make a choice");

  addRow("Id", selected->id, [update](const char* text) { update(Field::Id, text); });
  addRow("Name", selected->name, [update](const char* text) { update(Field::Name, text); });
  addRow("Group", selected->group, [update](const char* text) { update(Field::Group, text); });
  addRow("Unit", selected->unit, [update](const char* text) { update(Field::Unit, text); });
  addRow("Scale", format(selected->displayScale),
         [update](const char* text) { update(Field::Scale, text); },
         "display multiplier: 100 for %");
  addMenuRow("Kind", {"Number", "Choice", "Toggle"}, ExposedKindName(*selected),
             [update](const char* text) { update(Field::Kind, text); });
  addRow("Labels", JoinLabels(selected->valueLabels),
         [update](const char* text) { update(Field::Labels, text); }, labelsPlaceholder);
  addRow("Min", format(selected->minValue),
         [update](const char* text) { update(Field::Min, text); }, "", !toggle);
  addRow("Max", format(selected->maxValue),
         [update](const char* text) { update(Field::Max, text); }, "", !toggle && !choice);
  addRow("Default", format(selected->defaultValue),
         [update](const char* text) { update(Field::Default, text); });
  addRow("Skew", format(selected->skew),
         [update](const char* text) { update(Field::Skew, text); });
}

void GalahLab::AttachUiEditor(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                              const galah::iplug::Theme& theme, const IText& smallText,
                              const IText& iconText)
{
  // Sidebar: the UI elements with their actions.
  IRECT column = sidebar.GetPadded(-10.f);
  const IRECT actionsArea = column.GetFromBottom(24.f);
  column = column.GetReducedFromBottom(32.f);
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "UI ELEMENTS", smallText));
  const IRECT elementsArea = column.GetReducedFromTop(22.f);

  std::vector<galah::iplug::ListItem> items;

  for (const galah::iplug::UiElement& element : mDocument.Ui().elements)
  {
    items.push_back({element.id, UiElementListLabel(element), "", false,
                     UiElementIcon(element.type)});
  }

  if (mSelectedUiElement.empty() && !items.empty())
    mSelectedUiElement = items.front().id;

  auto* list =
    new galah::iplug::ListControl(elementsArea, theme, std::move(items),
                                 galah::iplug::kRemixIconFont);
  list->SetScrollOffset(mUiElementListScroll);
  mUiElementList = list;
  list->SetSelected(mSelectedUiElement);
  list->OnSelect = [this](const std::string& id)
  {
    mSelectedUiElement = id;
    RequestProductLayout();
  };
  pGraphics->AttachControl(list);

  const float actionWidth = actionsArea.W() / 5.f;
  const IRECT addArea(actionsArea.L, actionsArea.T, actionsArea.L + actionWidth, actionsArea.B);
  const IRECT duplicateArea(addArea.R, actionsArea.T, addArea.R + actionWidth, actionsArea.B);
  const IRECT removeArea(duplicateArea.R, actionsArea.T, duplicateArea.R + actionWidth,
                         actionsArea.B);
  const IRECT upArea(removeArea.R, actionsArea.T, removeArea.R + actionWidth, actionsArea.B);
  const IRECT downArea(upArea.R, actionsArea.T, actionsArea.R, actionsArea.B);

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    addArea,
    [this](IControl*)
    {
      galah::iplug::UiElement element;
      element.type = galah::iplug::UiElementType::Knob;
      const galah::iplug::UiElementSize size =
        galah::iplug::DefaultUiElementSize(element.type);
      element.width = size.width;
      element.height = size.height;
      const float canvasWidth = std::max(0.f, static_cast<float>(mDocument.Ui().width));
      const float canvasHeight = std::max(0.f, static_cast<float>(mDocument.Ui().height));
      const float centerX = std::max(0.f, (canvasWidth - element.width) * 0.5f);
      const float centerY = std::max(0.f, (canvasHeight - element.height) * 0.5f);
      const float stagger =
        12.f * static_cast<float>(static_cast<int>(mDocument.Ui().elements.size()) % 6);
      element.x = std::clamp(centerX + stagger, 0.f, std::max(0.f, canvasWidth - element.width));
      element.y =
        std::clamp(centerY + stagger, 0.f, std::max(0.f, canvasHeight - element.height));

      if (!mDocument.Product().parameters.empty())
        element.parameter = mDocument.Product().parameters.front().id;

      int suffix = 1;

      while (FindUiElement("element" + std::to_string(suffix)) != nullptr)
        ++suffix;

      element.id = "element" + std::to_string(suffix);
      PushUndo();
      mDocument.Ui().elements.push_back(element);
      mSelectedUiElement = element.id;
      mDirty = true;
      RequestProductLayout();
    },
    galah::iplug::kIconRiAddLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    duplicateArea,
    [this](IControl*)
    {
      galah::iplug::UiElement* selected = FindUiElement(mSelectedUiElement);

      if (selected == nullptr)
        return;

      galah::iplug::UiElement copy = *selected;
      int suffix = 2;

      while (FindUiElement(copy.id + std::to_string(suffix)) != nullptr)
        ++suffix;

      copy.id += std::to_string(suffix);
      auto& elements = mDocument.Ui().elements;
      const auto entry = std::find_if(
        elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
        { return element.id == mSelectedUiElement; });
      PushUndo();
      elements.insert(entry == elements.end() ? elements.end() : entry + 1, copy);
      mSelectedUiElement = copy.id;
      mDirty = true;
      RequestProductLayout();
    },
    galah::iplug::kIconRiFileCopyLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    removeArea,
    [this](IControl*)
    {
      auto& elements = mDocument.Ui().elements;
      const auto entry = std::find_if(
        elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
        { return element.id == mSelectedUiElement; });

      if (entry == elements.end())
        return;

      PushUndo();
      elements.erase(entry);
      mSelectedUiElement.clear();
      mDirty = true;
      RequestProductLayout();
    },
    galah::iplug::kIconRiDeleteBinLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    upArea, [this](IControl*) { MoveSelectedUiElement(-1); }, galah::iplug::kIconRiArrowUpLine,
    iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    downArea, [this](IControl*) { MoveSelectedUiElement(1); }, galah::iplug::kIconRiArrowDownLine,
    iconText, theme.text));

  // Fields: the selected element's data binding (position and size live in
  // the layout editor).
  IRECT rows = content;

  const auto addRow = [&rows, pGraphics, &theme, &smallText](
                        const char* label, const std::string& value,
                        std::function<void(const char*)> onChange)
  {
    const IRECT row = rows.GetFromTop(22.f);
    rows = rows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(60.f), label, smallText));
    auto* entry =
      new galah::iplug::TextEntryControl(row.GetReducedFromLeft(64.f), value.c_str(), theme);
    entry->OnChange = std::move(onChange);
    pGraphics->AttachControl(entry);
  };

  galah::iplug::UiElement* selected = FindUiElement(mSelectedUiElement);

  if (selected == nullptr)
  {
    pGraphics->AttachControl(new ITextControl(
      rows.GetFromTop(24.f), "Select or add a UI element",
      IText(theme.textNormal, EAlign::Near, theme.dimText).WithFont(theme.fontBody)));
    return;
  }

  enum class UiField
  {
    Id,
    Type,
    Parameter,
    ParameterRight,
    Asset,
    Text,
    Style
  };

  const auto update = [this](UiField field, const char* text)
  {
    galah::iplug::UiElement* element = FindUiElement(mSelectedUiElement);

    if (element == nullptr)
      return;

    PushUndo("ui.param:" + mSelectedUiElement + ":" +
             std::to_string(static_cast<int>(field)));

    const std::string value = text != nullptr ? text : "";

    switch (field)
    {
      case UiField::Id:
        if (!value.empty())
        {
          element->id = value;
          mSelectedUiElement = value;
        }
        break;
      case UiField::Type:
      {
        galah::iplug::UiElementType type;

        if (galah::iplug::UiElementTypeFromName(value.c_str(), type))
        {
          if (type != element->type)
          {
            const galah::iplug::UiElementSize size =
              galah::iplug::DefaultUiElementSize(type);
            const float oldWidth = element->width;
            const float oldHeight = element->height;
            const float centerX = element->x + oldWidth * 0.5f;
            const float centerY = element->y + oldHeight * 0.5f;

            element->type = type;
            element->width = size.width;
            element->height = size.height;

            // Keep the control's centre when switching to a differently sized
            // type, and keep it inside a valid canvas.
            if (oldWidth > 0.f && oldHeight > 0.f)
            {
              element->x = centerX - size.width * 0.5f;
              element->y = centerY - size.height * 0.5f;
            }

            const float canvasWidth = static_cast<float>(mDocument.Ui().width);
            const float canvasHeight = static_cast<float>(mDocument.Ui().height);

            if (canvasWidth > 0.f)
              element->x =
                std::clamp(element->x, 0.f, std::max(0.f, canvasWidth - size.width));

            if (canvasHeight > 0.f)
              element->y =
                std::clamp(element->y, 0.f, std::max(0.f, canvasHeight - size.height));
          }

          // A style index from the old type may not exist on the new one.
          if (element->style >= galah::iplug::UiStyleCount(type))
            element->style = 0;
        }
        break;
      }
      case UiField::Parameter: element->parameter = value; break;
      case UiField::ParameterRight: element->parameterRight = value; break;
      case UiField::Asset:
      {
        element->asset = value;

        // Default to the image's actual pixel size, scaled down
        // proportionally if it would not fit inside the design canvas.
        IGraphics* ui = GetUI();
        const std::filesystem::path file = FindResourceFile(mDocumentPath, value);

        if (ui != nullptr && !file.empty())
        {
          const IBitmap bitmap = ui->LoadBitmap(file.string().c_str());

          if (bitmap.IsValid() && bitmap.W() > 0 && bitmap.H() > 0)
          {
            double width = bitmap.W();
            double height = bitmap.H();
            const double canvasWidth = mDocument.Ui().width;
            const double canvasHeight = mDocument.Ui().height;

            if (canvasWidth > 0.0 && canvasHeight > 0.0 &&
                (width > canvasWidth || height > canvasHeight))
            {
              const double scale =
                std::min(canvasWidth / width, canvasHeight / height);
              width *= scale;
              height *= scale;
            }

            element->width = static_cast<float>(std::max(1.0, std::round(width)));
            element->height = static_cast<float>(std::max(1.0, std::round(height)));
          }
        }
        break;
      }
      case UiField::Text: element->text = value; break;
      case UiField::Style:
        for (int style = 0; style < galah::iplug::UiStyleCount(element->type); ++style)
        {
          const char* name = galah::iplug::UiStyleName(element->type, style);

          if (name != nullptr && value == name)
          {
            element->style = style;
            break;
          }
        }
        break;
    }

    mDirty = true;
    ReportProductStatus();

    // Changing the type changes the form: a meter gains Right, an image gains
    // Asset, and the style list follows the new type.
    if (field == UiField::Type)
      RequestProductLayout();
  };

  addRow("Id", selected->id, [update](const char* text) { update(UiField::Id, text); });

  // Type and parameter are pickers, not free text: an id that does not exist
  // would otherwise silently drop the control from the built UI.
  const auto addMenuRow = [&rows, pGraphics, &theme, &smallText](
                            const char* label, const std::string& value,
                            std::vector<std::string> items,
                            std::function<void(const std::string&)> onChange)
  {
    const IRECT row = rows.GetFromTop(22.f);
    rows = rows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(60.f), label, smallText));
    auto* menu = new galah::iplug::MenuFieldControl(
      row.GetReducedFromLeft(64.f),
      IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme);
    menu->SetItems(std::move(items));
    menu->SetValue(value);
    menu->OnChange = std::move(onChange);
    pGraphics->AttachControl(menu);
  };

  const galah::iplug::UiElementType kUiTypes[] = {
    galah::iplug::UiElementType::Knob,   galah::iplug::UiElementType::Slider,
    galah::iplug::UiElementType::Button, galah::iplug::UiElementType::Toggle,
    galah::iplug::UiElementType::Meter,  galah::iplug::UiElementType::Label,
    galah::iplug::UiElementType::Panel,  galah::iplug::UiElementType::Tab,
    galah::iplug::UiElementType::Footswitch, galah::iplug::UiElementType::Led,
    galah::iplug::UiElementType::Image};
  std::vector<std::string> typeNames;

  for (const galah::iplug::UiElementType type : kUiTypes)
    typeNames.push_back(galah::iplug::UiElementTypeName(type));

  addMenuRow("Type", galah::iplug::UiElementTypeName(selected->type), std::move(typeNames),
             [update](const std::string& value) { update(UiField::Type, value.c_str()); });

  std::vector<std::string> parameterIds;
  parameterIds.push_back("");
  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
    parameterIds.push_back(parameter.id);

  addMenuRow("Parameter", selected->parameter, parameterIds,
             [update](const std::string& value) { update(UiField::Parameter, value.c_str()); });

  // A meter shows two channels; the right one is optional (mono mirrors left).
  if (selected->type == galah::iplug::UiElementType::Meter)
  {
    addMenuRow("Right", selected->parameterRight, parameterIds,
               [update](const std::string& value)
               { update(UiField::ParameterRight, value.c_str()); });
  }

  if (selected->type == galah::iplug::UiElementType::Image)
  {
    // The asset is a picker over the image files the document's resources
    // folder holds (several images can be embedded and referenced by name).
    std::vector<std::string> images = AvailableImages();

    if (!selected->asset.empty() &&
        std::find(images.begin(), images.end(), selected->asset) == images.end())
      images.push_back(selected->asset);

    if (images.empty())
    {
      addRow("Asset", selected->asset,
             [update](const char* text) { update(UiField::Asset, text); });
    }
    else
    {
      addMenuRow("Asset", selected->asset, std::move(images),
                 [update](const std::string& value) { update(UiField::Asset, value.c_str()); });
    }
  }

  addRow("Text", selected->text, [update](const char* text) { update(UiField::Text, text); });

  std::vector<std::string> styleNames;

  for (int style = 0; style < galah::iplug::UiStyleCount(selected->type); ++style)
  {
    const char* name = galah::iplug::UiStyleName(selected->type, style);
    styleNames.push_back(name != nullptr ? name : "Default");
  }

  const char* currentStyle = galah::iplug::UiStyleName(selected->type, selected->style);
  addMenuRow("Style", currentStyle != nullptr ? currentStyle : "Default", std::move(styleNames),
             [update](const std::string& value) { update(UiField::Style, value.c_str()); });
}

galah::iplug::UiElement* GalahLab::FindUiElement(const std::string& id)
{
  for (galah::iplug::UiElement& element : mDocument.Ui().elements)
  {
    if (element.id == id)
      return &element;
  }

  return nullptr;
}

void GalahLab::ApplyUiBounds(const std::string& id, const IRECT& bounds)
{
  galah::iplug::UiElement* element = FindUiElement(id);

  if (element == nullptr)
    return;

  PushUndo("ui.bounds:" + id);
  element->x = bounds.L;
  element->y = bounds.T;
  element->width = bounds.W();
  element->height = bounds.H();
  mDirty = true;
  RequestProductLayout();
}

void GalahLab::MoveSelectedUiElement(int delta)
{
  auto& elements = mDocument.Ui().elements;
  const auto entry = std::find_if(
    elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
    { return element.id == mSelectedUiElement; });

  if (entry == elements.end())
    return;

  const int index = static_cast<int>(std::distance(elements.begin(), entry));
  const int target = index + delta;

  if (target < 0 || target >= static_cast<int>(elements.size()))
    return;

  PushUndo();
  std::swap(elements[static_cast<std::size_t>(index)],
            elements[static_cast<std::size_t>(target)]);
  mDirty = true;
  RequestProductLayout();
}

GalahLab::DocumentSnapshot GalahLab::Capture() const
{
  return {mDocument, mSelectedExposed, mSelectedParameter, mSelectedUiElement};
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
  // Keep the theme editor open across an undo/redo of a theme change.
  if (mThemeModal != nullptr && mModalStack.IsOpen(mThemeModal))
    mReopenThemeModal = true;

  mDocument = snapshot.document;
  mSelectedExposed = snapshot.selectedExposed;
  mSelectedParameter = snapshot.selectedParameter;
  mSelectedUiElement = snapshot.selectedUiElement;
  mDirty = true;
  RequestProductLayout();
  // The graph may be an older one: recompile and hand it over.
  RebuildGraph(false);
  RefreshCanvas();
  ReportProductStatus();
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
  mProductHistory = {};
}

void GalahLab::ConfigurePreviewParameters()
{
  const std::vector<galah::ExposedParameter>& exposed = mDocument.Product().parameters;

  // A preview slot mirrors how the product's host parameter is exposed: a
  // toggle, a labelled choice, or a continuous number. IParam::Init replaces
  // the whole definition (including stale display texts from earlier labels).
  const auto resetSlot = [](IParam& param, const IParam& definition, double value)
  {
    param.Init(definition);
    param.Set(value);
  };

  for (int index = 0; index < kPreviewParameterCount; ++index)
  {
    IParam* param = GetParam(kPreviewParameter + index);
    const galah::ExposedParameter* parameter =
      HostExposedAt(exposed, index);

    if (parameter == nullptr)
    {
      IParam definition;
      definition.InitDouble("Preview", 0.0, 0.0, 1.0, 0.001, "");
      resetSlot(*param, definition, 0.0);
      continue;
    }

    const galah::HostParameterDomain domain =
      galah::HostParameterDomainOf(*parameter);
    IParam definition;

    if (domain.kind == galah::HostParameterDomain::Kind::Toggle)
    {
      definition.InitBool(parameter->name.c_str(), domain.defaultValue >= 0.5,
                          parameter->unit.c_str(), 0, parameter->group.c_str(),
                          domain.valueLabels[0].c_str(), domain.valueLabels[1].c_str());
    }
    else if (domain.kind == galah::HostParameterDomain::Kind::Choice)
    {
      const int minValue = static_cast<int>(std::lround(domain.minValue));
      const int maxValue = static_cast<int>(std::lround(domain.maxValue));
      const int defaultValue = static_cast<int>(std::lround(domain.defaultValue));
      const int count = static_cast<int>(domain.valueLabels.size());

      if (minValue == 0)
        definition.InitEnum(parameter->name.c_str(), defaultValue, count,
                            parameter->unit.c_str(), 0, parameter->group.c_str());
      else
        definition.InitInt(parameter->name.c_str(), defaultValue, minValue, maxValue,
                           parameter->unit.c_str(), 0, parameter->group.c_str());

      for (int item = 0; item < count; ++item)
        definition.SetDisplayText(
          minValue + item, domain.valueLabels[static_cast<std::size_t>(item)].c_str());
    }
    else
    {
      const double skew =
        std::isfinite(parameter->skew) && parameter->skew > 0.0 ? parameter->skew : 1.0;
      const IParam::DisplayFunc display = ExposedDisplayFunc(*parameter);
      const double step =
        std::max((domain.maxValue - domain.minValue) / 1000.0, 1e-6);
      definition.InitDouble(parameter->name.c_str(), domain.defaultValue, domain.minValue,
                            domain.maxValue, step, "", 0, parameter->group.c_str(),
                            IParam::ShapePowCurve(skew), IParam::kUnitCustom, display);
    }

    // Start from the live graph value, not the document default.
    double value = domain.defaultValue;

    if (mActiveGraph != nullptr)
    {
      const int store = galah::FindParameterIndex(*mActiveGraph, parameter->path);

      if (store >= 0)
        value = mActiveGraph->GetParameter(store);
    }

    resetSlot(*param, definition, value);
  }
}

void GalahLab::AttachPreview(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                             const galah::iplug::Theme& theme, const IText& smallText)
{
  // The preview is the designed product: it follows the document's theme and
  // loads its fonts from the document's resources folder.
  RefreshPreviewTheme();

  for (const auto& [family, path] : AvailableFonts())
  {
    if (std::find(mLoadedFonts.begin(), mLoadedFonts.end(), family) != mLoadedFonts.end())
      continue;

    if (pGraphics->LoadFont(family.c_str(), path.c_str()))
      mLoadedFonts.push_back(family);
  }

  // Sidebar: element selection, bounds and the preview's own settings.
  IRECT column = sidebar.GetPadded(-10.f);
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "LAYOUT EDITOR", smallText));
  column = column.GetReducedFromTop(22.f);

  if (mSelectedUiElement.empty() && !mDocument.Ui().elements.empty())
    mSelectedUiElement = mDocument.Ui().elements.front().id;

  // The element list takes the space the fixed rows below it do not need, so it
  // grows with the window instead of staying at a fixed height.
  const bool hasSelected = FindUiElement(mSelectedUiElement) != nullptr;
  const float fixedBelow =
    (hasSelected ? 4.f * 26.f : 0.f) + 2.f * 26.f + 20.f + 24.f + 6.f + 30.f + 30.f + 30.f;
  const float listHeight = std::max(80.f, column.H() - fixedBelow);
  const IRECT listArea = column.GetFromTop(listHeight);
  column = column.GetReducedFromTop(listHeight + 8.f);

  std::vector<galah::iplug::ListItem> elementItems;

  for (const galah::iplug::UiElement& element : mDocument.Ui().elements)
  {
    elementItems.push_back({element.id, UiElementListLabel(element), "", false,
                           UiElementIcon(element.type)});
  }

  auto* elementList =
    new galah::iplug::ListControl(listArea, theme, std::move(elementItems),
                                 galah::iplug::kRemixIconFont);
  elementList->SetScrollOffset(mUiElementListScroll);
  mUiElementList = elementList;
  elementList->SetSelected(mSelectedUiElement);
  elementList->OnSelect = [this](const std::string& id)
  {
    mSelectedUiElement = id;
    RequestProductLayout();
  };
  pGraphics->AttachControl(elementList);

  // Reorder the selected element: the list order is the draw order, so a
  // background moves up and a foreground detail moves down.
  const IRECT orderArea = column.GetFromTop(24.f);
  column = column.GetReducedFromTop(30.f);
  const float orderHalf = (orderArea.W() - 4.f) * 0.5f;
  const IRECT orderUp(orderArea.L, orderArea.T, orderArea.L + orderHalf, orderArea.B);
  const IRECT orderDown(orderUp.R + 4.f, orderArea.T, orderArea.R, orderArea.B);
  const IText orderText =
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
  int selectedIndex = -1;

  for (int index = 0; index < static_cast<int>(mDocument.Ui().elements.size()); ++index)
  {
    if (mDocument.Ui().elements[static_cast<std::size_t>(index)].id == mSelectedUiElement)
      selectedIndex = index;
  }

  auto* orderUpButton = new galah::iplug::ActionButtonControl(
    orderUp, [this](IControl*) { MoveSelectedUiElement(-1); }, "UP", theme, theme.header,
    orderText);
  orderUpButton->SetDisabled(selectedIndex <= 0);
  pGraphics->AttachControl(orderUpButton);

  auto* orderDownButton = new galah::iplug::ActionButtonControl(
    orderDown, [this](IControl*) { MoveSelectedUiElement(1); }, "DOWN", theme, theme.header,
    orderText);
  orderDownButton->SetDisabled(
    selectedIndex < 0 || selectedIndex + 1 >= static_cast<int>(mDocument.Ui().elements.size()));
  pGraphics->AttachControl(orderDownButton);

  // Bounds of the selected element, edited here rather than in the creation tab.
  galah::iplug::UiElement* selected = FindUiElement(mSelectedUiElement);
  const auto addRow = [&column, pGraphics, &theme, &smallText](
                        const char* label, const std::string& value,
                        std::function<void(const char*)> onChange)
  {
    const IRECT row = column.GetFromTop(22.f);
    column = column.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(60.f), label, smallText));
    auto* entry =
      new galah::iplug::TextEntryControl(row.GetReducedFromLeft(64.f), value.c_str(), theme);
    entry->OnChange = std::move(onChange);
    pGraphics->AttachControl(entry);
  };

  char formatted[64];
  const auto format = [&formatted](double value)
  {
    std::snprintf(formatted, sizeof(formatted), "%.6g", value);
    return std::string(formatted);
  };

  if (selected != nullptr)
  {
    const std::string id = selected->id;
    enum class BoundField
    {
      X,
      Y,
      Width,
      Height
    };
    const auto update = [this, id](BoundField field, const char* text)
    {
      galah::iplug::UiElement* element = FindUiElement(id);
      double value = 0.0;

      if (element == nullptr || !ParseNumber(text, value))
        return;

      IRECT bounds(element->x, element->y, element->x + element->width,
                   element->y + element->height);

      switch (field)
      {
        case BoundField::X: bounds = IRECT(static_cast<float>(value), bounds.T,
                                          static_cast<float>(value) + bounds.W(), bounds.B); break;
        case BoundField::Y: bounds = IRECT(bounds.L, static_cast<float>(value), bounds.R,
                                          static_cast<float>(value) + bounds.H()); break;
        case BoundField::Width:
          bounds = IRECT(bounds.L, bounds.T, bounds.L + static_cast<float>(value), bounds.B);
          break;
        case BoundField::Height:
          bounds = IRECT(bounds.L, bounds.T, bounds.R, bounds.T + static_cast<float>(value));
          break;
      }

      ApplyUiBounds(id, bounds);
    };

    addRow("X", format(selected->x), [update](const char* text) { update(BoundField::X, text); });
    addRow("Y", format(selected->y), [update](const char* text) { update(BoundField::Y, text); });
    addRow("W", format(selected->width),
           [update](const char* text) { update(BoundField::Width, text); });
    addRow("H", format(selected->height),
           [update](const char* text) { update(BoundField::Height, text); });
  }

  addRow("Canvas W", std::to_string(mDocument.Ui().width),
         [this](const char* text)
         {
           double value = 0.0;

           if (ParseNumber(text, value) && value > 0.0)
           {
             PushUndo("ui.canvas");
             mDocument.Ui().width = static_cast<int>(value);
           }

           mDirty = true;
           RequestProductLayout();
         });
  addRow("Canvas H", std::to_string(mDocument.Ui().height),
         [this](const char* text)
         {
           double value = 0.0;

           if (ParseNumber(text, value) && value > 0.0)
           {
             PushUndo("ui.canvas");
             mDocument.Ui().height = static_cast<int>(value);
           }

           mDirty = true;
           RequestProductLayout();
         });

  // Stand-in host tempo: the lab has no host clock.
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "Tempo (BPM)", smallText));
  column = column.GetReducedFromTop(20.f);

  char tempoText[32];
  std::snprintf(tempoText, sizeof(tempoText), "%.1f",
                 mPreviewTempo.load(std::memory_order_relaxed));
  auto* tempoEntry =
    new galah::iplug::TextEntryControl(column.GetFromTop(24.f), tempoText, theme);
  tempoEntry->OnChange = [this](const char* text)
  {
    double value = 0.0;

    if (ParseNumber(text, value) && value > 0.0)
    {
      mPreviewTempo.store(value, std::memory_order_relaxed);
      ApplyPreviewCalculations();
    }
  };
  pGraphics->AttachControl(tempoEntry);
  column = column.GetReducedFromTop(30.f);

  // Theme editor: mode, fonts, type scale and the palette.
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    column.GetFromTop(24.f),
    [this](IControl*)
    {
      OpenThemeEditor();
    },
    "THEME", theme, theme.header,
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)));
  column = column.GetReducedFromTop(30.f);

  // Layout mode: boxes to drag and resize instead of the live controls.
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    column.GetFromTop(24.f),
    [this](IControl*)
    {
      mPreviewLayout = !mPreviewLayout;
      RequestProductLayout();
    },
    "LAYOUT", theme, mPreviewLayout ? theme.accent : theme.header,
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody)));

  ConfigurePreviewParameters();

  // Fit the designed canvas into the content area.
  const galah::iplug::UiSpec& spec = mDocument.Ui();
  const float specWidth = std::max(1.f, static_cast<float>(spec.width));
  const float specHeight = std::max(1.f, static_cast<float>(spec.height));
  const float scale = std::min(content.W() / specWidth, content.H() / specHeight);
  const float width = specWidth * scale;
  const float height = specHeight * scale;
  const IRECT frame(content.MW() - width * 0.5f, content.MH() - height * 0.5f,
                    content.MW() + width * 0.5f, content.MH() + height * 0.5f);

  // The designed product's background comes from the document theme; the
  // border marks the editor's canvas.
  pGraphics->AttachControl(new ILambdaControl(
    frame,
    [this](IControl*, IGraphics& g, const IRECT& bounds)
    {
      g.FillRect(mPreviewTheme.background, bounds);
      g.DrawRect(mPreviewTheme.panelBorder, bounds, nullptr, 1.f);
    },
    DEFAULT_ANIMATION_DURATION, false, false, kNoParameter, true));

  // The product wrapper draws fixed chrome over the document UI: a header with
  // the preset dropdown and, for a standalone app product, a footer with the
  // status readout and settings button. The placeholders use the same geometry
  // so the designer reserves the right space; they ignore the mouse.
  const bool showFooter = [this]()
  {
    const std::vector<std::string>& formats = mDocument.Product().product.formats;

    if (formats.empty())
      return true;

    for (const std::string& format : formats)
    {
      if (Lowercase(format) == "app")
        return true;
    }

    return false;
  }();

  if (mPreviewLayout)
  {
    auto* layout = new galah::iplug::UiLayoutControl(frame, spec, theme);
    layout->SetSelected(mSelectedUiElement);
    layout->OnChange = [this](const std::string& id, const IRECT& bounds)
    {
      mSelectedUiElement = id;
      ApplyUiBounds(id, bounds);
    };
    layout->OnSelect = [this](const std::string& id)
    {
      mSelectedUiElement = id;

      if (mUiElementList != nullptr)
        mUiElementList->SetSelected(id);
    };
    pGraphics->AttachControl(layout);
    pGraphics->AttachControl(
      new galah::iplug::ProductChromePlaceholderControl(frame, mPreviewTheme, scale, showFooter));
    return;
  }

  const auto mapBounds = [&frame, scale](const galah::iplug::UiElement& element)
  {
    return IRECT(frame.L + element.x * scale, frame.T + element.y * scale,
                 frame.L + (element.x + element.width) * scale,
                 frame.T + (element.y + element.height) * scale);
  };

  const auto previewIndex = [this](const std::string& id)
  {
    const std::vector<galah::ExposedParameter>& parameters =
      mDocument.Product().parameters;
    int hostIndex = 0;

    for (const galah::ExposedParameter& parameter : parameters)
    {
      if (IsOutputOnly(parameter))
        continue;

      if (hostIndex >= kPreviewParameterCount)
        break;

      if (parameter.id == id)
        return kPreviewParameter + hostIndex;

      ++hostIndex;
    }

    return -1;
  };

  // Labels for a multi-position element: the exposed entry's own labels first,
  // then the graph parameter's, so the preview shows what the product will.
  const auto elementLabels = [this](const std::string& id)
  {
    for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
    {
      if (parameter.id != id)
        continue;

      if (!parameter.valueLabels.empty())
        return parameter.valueLabels;

      const int store =
        mActiveGraph != nullptr ? galah::FindParameterIndex(*mActiveGraph, parameter.path) : -1;

      if (store >= 0 && store < static_cast<int>(mParameters.size()))
        return mParameters[static_cast<std::size_t>(store)].desc.valueLabels;

      return std::vector<std::string>{};
    }

    return std::vector<std::string>{};
  };

  const auto storeIndex = [this](const std::string& id)
  {
    if (mActiveGraph == nullptr)
      return -1;

    for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
    {
      if (parameter.id == id)
        return galah::FindParameterIndex(*mActiveGraph, parameter.path);
    }

    return -1;
  };

  galah::iplug::UiBinding binding;
  binding.parameterIndex = previewIndex;
  binding.parameterActive = [this](const std::string& id)
  { return PreviewParameterActive(id); };
  binding.action = [this](const std::string& action)
  {
    mStatus = "action: " + action;
    RefreshStatus();
  };
  binding.labels = [elementLabels](const galah::iplug::UiElement& element)
  { return elementLabels(element.parameter); };
  // The preview's canvas frame is the clip: an image may hang outside it in
  // the design, but its outside part must not draw over the lab chrome.
  binding.clipBounds = frame;
  binding.bitmap = [this, pGraphics](const std::string& asset)
  {
    if (asset.empty() || mDocumentPath.empty())
      return IBitmap();

    const auto cached = mBitmaps.find(asset);

    if (cached != mBitmaps.end())
      return cached->second;

    std::error_code error;
    std::filesystem::path file = mDocumentPath.parent_path() / "resources" / asset;

    if (!std::filesystem::exists(file, error))
      file = mDocumentPath.parent_path() / "resources" / "images" / asset;

    if (!std::filesystem::exists(file, error))
      return IBitmap();

    const IBitmap bitmap = pGraphics->LoadBitmap(file.string().c_str());

    if (bitmap.IsValid())
      mBitmaps.emplace(asset, bitmap);

    return bitmap;
  };

  mPreviewAttached =
    galah::iplug::AttachUiElements(*pGraphics, spec, mPreviewTheme, binding, mapBounds, scale);

  mPreviewMeters.clear();

  for (const galah::iplug::AttachedUiElement& entry : mPreviewAttached)
  {
    if (entry.element->type != galah::iplug::UiElementType::Meter)
      continue;

    PreviewMeter meter;
    meter.control = static_cast<galah::iplug::GainMeterControl*>(entry.control);
    meter.left = storeIndex(entry.element->parameter);
    meter.right = entry.element->parameterRight.empty()
                    ? meter.left
                    : storeIndex(entry.element->parameterRight);

    if (meter.control != nullptr && meter.left >= 0)
      mPreviewMeters.push_back(meter);
  }

  pGraphics->AttachControl(
    new galah::iplug::ProductChromePlaceholderControl(frame, mPreviewTheme, scale, showFooter));

  // Bind the freshly attached controls to the live preview values.
  SendCurrentParamValuesFromDelegate();
}

bool GalahLab::PreviewParameterActive(const std::string& id) const
{
  if (mActiveGraph == nullptr)
    return true;

  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
  {
    if (parameter.id == id)
      return galah::IsParameterActive(*mActiveGraph, parameter.path);
  }

  return true;
}

void GalahLab::UpdatePreviewUiState()
{
  if (mPreviewAttached.empty())
    return;

  galah::iplug::UiBinding binding;
  binding.parameterActive = [this](const std::string& id)
  { return PreviewParameterActive(id); };
  galah::iplug::UpdateUiElementDisabled(mPreviewAttached, binding);
}

void GalahLab::UpdatePreviewMeters()
{
  if (mPreviewMeters.empty() || mActiveGraph == nullptr)
    return;

  for (PreviewMeter& meter : mPreviewMeters)
  {
    if (meter.control == nullptr)
      continue;

    const double left = meter.left >= 0 ? mActiveGraph->GetParameter(meter.left) : 0.0;
    const double right = meter.right >= 0 ? mActiveGraph->GetParameter(meter.right) : left;

    if (std::abs(left - meter.lastLeft) < 1e-4 && std::abs(right - meter.lastRight) < 1e-4)
      continue;

    meter.lastLeft = left;
    meter.lastRight = right;
    meter.control->SetValue(left, 0);
    meter.control->SetValue(right, 1);
    meter.control->SetDirty(false);
  }
}

void GalahLab::OpenThemeEditor()
{
  galah::iplug::UiTheme& uiTheme = mDocument.Ui().theme;

  // Seed the editable overrides from what the preview currently shows.
  if (!uiTheme.palette)
    uiTheme.palette = PaletteFromTheme(mPreviewTheme);

  if (!uiTheme.sizes)
    uiTheme.sizes = ScaleFromTheme(mPreviewTheme);

  // The modal's fields are built when it is attached; show the seeded values.
  if (mThemeModal != nullptr)
    mThemeModal->SyncFromTarget();

  mModalStack.Open(mThemeModal);
}
#endif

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

void GalahLab::ExposeParameter(const std::string& path)
{
  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
  {
    if (parameter.path == path)
    {
      mSelectedExposed = parameter.id;
      mSelectedParameter = path;
      RequestProductLayout();
      return;
    }
  }

  const auto findGraphParameter =
    [this](int node, const std::string& parameterId) -> const galah::ParameterInfo*
  {
    for (const galah::ParameterInfo& candidate : mParameters)
    {
      if (candidate.node == node && candidate.desc.id == parameterId)
        return &candidate;
    }

    return nullptr;
  };

  const auto nodeParameterValue = [this](int node, const std::string& parameterId,
                                         double fallback)
  {
    double value = fallback;

    if (node >= 0 && node < static_cast<int>(mDocument.Description().nodes.size()))
    {
      for (const galah::ParameterValue& stored :
           mDocument.Description().nodes[static_cast<std::size_t>(node)].parameters)
      {
        if (stored.id == parameterId)
        {
          value = stored.value;
          break;
        }
      }
    }

    if (mActiveGraph != nullptr)
    {
      const int store = galah::FindParameterIndex(
        *mActiveGraph, "n" + std::to_string(node) + "/" + parameterId);

      if (store >= 0)
        value = mActiveGraph->GetParameter(store);
    }

    return value;
  };

  // The graph's honest domain, narrowed by a sibling count parameter (a
  // switch's select follows its outputs).
  const auto resolveDomain = [this, &findGraphParameter, &nodeParameterValue](
                               const galah::ParameterInfo& target)
  {
    galah::ParameterDesc desc = target.desc;

    if (!desc.countParameter.empty() && !desc.valueLabels.empty())
    {
      double count = 1.0;

      if (const galah::ParameterInfo* sibling =
            findGraphParameter(target.node, desc.countParameter))
        count = sibling->desc.defaultValue;

      count = nodeParameterValue(target.node, desc.countParameter, count);
      desc = galah::NarrowParameterDesc(desc, static_cast<int>(std::lround(count)));
    }

    return desc;
  };

  for (const galah::ParameterInfo& info : mParameters)
  {
    if (info.path != path)
      continue;

    mSelectedParameter = path;

    // If a value node already drives this parameter, select its exposed entry
    // instead of stealing the wire.
    for (const galah::ControlWire& wire : mDocument.Description().controlWires)
    {
      if (wire.toNode != info.node || wire.toParameter != info.desc.id)
        continue;

      const std::string sourcePath =
        "n" + std::to_string(wire.fromNode) + "/" + wire.fromParameter;

      for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
      {
        if (parameter.path == sourcePath)
        {
          mSelectedExposed = parameter.id;
          RequestProductLayout();
          return;
        }
      }

      mStatus = "parameter is already driven by logic";
      RefreshStatus();
      return;
    }

    const int nodeIndex = info.node;
    const galah::NodeDesc* owner =
      nodeIndex >= 0 &&
          nodeIndex < static_cast<int>(mDocument.Description().nodes.size())
        ? &mDocument.Description().nodes[static_cast<std::size_t>(nodeIndex)]
        : nullptr;

    // Exposing a value node's own `value` binds that node directly: it is
    // already the named source a product parameter wants, and wrapping it in
    // another value node would only add a pointless anonymous chain.
    const bool isValueSource =
      owner != nullptr && owner->typeId == "value" && info.desc.id == "value";
    const bool isOutput = galah::HasFlag(info.desc.flags, galah::ParameterFlags::Output);
    const std::uint64_t ownerId = owner != nullptr ? owner->id : 0;

    // Start from the node's current value, so the exposed default and its
    // initial range match what the graph is actually doing.
    double current = info.desc.defaultValue;

    if (owner != nullptr)
    {
      for (const galah::ParameterValue& value : owner->parameters)
      {
        if (value.id == info.desc.id)
        {
          current = value.value;
          break;
        }
      }
    }

    if (mActiveGraph != nullptr)
    {
      const int store = galah::FindParameterIndex(*mActiveGraph, path);

      if (store >= 0)
        current = mActiveGraph->GetParameter(store);
    }

    // An output parameter carries the processor's instantaneous reading (a
    // fading meter peak); its default stays the declared neutral value.
    if (isOutput)
      current = info.desc.defaultValue;

    galah::ParameterDesc domain = resolveDomain(info);

    // A bare value node has no type of its own: infer it from the parameters
    // it drives when a single typed destination exists or every destination
    // agrees on type, range and labels. Conflicting destinations stay numeric.
    // Unit and display scale follow only when every destination agrees on
    // them too.
    std::string unit = info.desc.unit;
    double displayScale =
      std::isfinite(info.desc.displayScale) && info.desc.displayScale > 0.0
        ? info.desc.displayScale
        : 1.0;

    if (isValueSource)
    {
      bool haveDestination = false;
      bool agree = true;
      bool formatAgree = true;
      galah::ParameterDesc inferred;

      for (const galah::ControlWire& wire : mDocument.Description().controlWires)
      {
        if (wire.fromNode != info.node || wire.fromParameter != info.desc.id)
          continue;

        const galah::ParameterInfo* destination =
          findGraphParameter(wire.toNode, wire.toParameter);

        if (destination == nullptr)
          continue;

        galah::ParameterDesc candidate = resolveDomain(*destination);
        candidate.flags = candidate.flags &
                          (galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean);

        if (!haveDestination)
        {
          inferred = std::move(candidate);
          haveDestination = true;
        }
        else
        {
          if (inferred.flags != candidate.flags ||
              inferred.minValue != candidate.minValue ||
              inferred.maxValue != candidate.maxValue ||
              inferred.valueLabels != candidate.valueLabels)
            agree = false;

          if (inferred.unit != candidate.unit ||
              inferred.displayScale != candidate.displayScale)
            formatAgree = false;
        }
      }

      if (haveDestination && agree)
      {
        domain.flags =
          (domain.flags & ~(galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean)) |
          inferred.flags;
        domain.minValue = inferred.minValue;
        domain.maxValue = inferred.maxValue;
        domain.valueLabels = std::move(inferred.valueLabels);

        if (formatAgree)
        {
          unit = inferred.unit;
          displayScale =
            std::isfinite(inferred.displayScale) && inferred.displayScale > 0.0
              ? inferred.displayScale
              : 1.0;
        }
      }
    }

    galah::ExposedParameter parameter;
    parameter.id = info.desc.id;
    parameter.name = info.desc.name;
    parameter.unit = std::move(unit);
    parameter.displayScale = displayScale;
    parameter.flags =
      (domain.flags &
       (galah::ParameterFlags::Stepped | galah::ParameterFlags::Boolean)) |
      (isOutput ? galah::ParameterFlags::Output : galah::ParameterFlags::None);
    parameter.valueLabels =
      (galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped) ||
       galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean))
        ? domain.valueLabels
        : std::vector<std::string>{};

    if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean) &&
        parameter.valueLabels.size() < 2)
      parameter.valueLabels = {"Off", "On"};

    // The exposed range narrows the honest domain; an unbounded one starts as
    // a guess the designer edits.
    parameter.minValue =
      std::isfinite(domain.minValue) ? domain.minValue : current - 12.0;
    parameter.maxValue =
      std::isfinite(domain.maxValue) ? domain.maxValue : current + 12.0;

    if (parameter.maxValue <= parameter.minValue)
      parameter.maxValue = parameter.minValue + 1.0;

    galah::ParameterDesc exposedDesc = domain;
    exposedDesc.flags = parameter.flags;
    exposedDesc.minValue = parameter.minValue;
    exposedDesc.maxValue = parameter.maxValue;
    exposedDesc.defaultValue =
      std::isfinite(current) ? current : domain.defaultValue;
    parameter.defaultValue = galah::SnapToDomain(exposedDesc, current);

    // Product ids are unique among exposed parameters.
    std::string id = parameter.id;
    int suffix = 2;

    while (FindExposed(id) != nullptr)
      id = parameter.id + std::to_string(suffix++);

    parameter.id = id;
    PushUndo();

    if (isOutput)
    {
      // Meter/logic output parameters are read-only display values: bind
      // directly (a control wire cannot write an Output parameter).
      parameter.path = path;
    }
    else if (isValueSource)
    {
      // The value node already carries the exposed value and its wiring.
      parameter.path = info.path;

      if (parameter.defaultValue != current)
        mDocument.SetParameter(ownerId, "value", parameter.defaultValue);
    }
    else
    {
      // Every other exposed input is a named value node in the graph, wired
      // to the parameter it drives. That makes the parameter visible, named
      // and re-wireable without raw node indices.
      const std::uint64_t targetId = mDocument.NodeIdAt(info.node);
      galah::iplug::GraphDocument::Position position = mDocument.NodePosition(targetId);
      position.x = std::max(0.f, position.x - 260.f);
      position.y = std::max(0.f, position.y - 120.f);

      const auto occupied = [this](const galah::iplug::GraphDocument::Position& candidate)
      {
        for (const galah::NodeDesc& node : mDocument.Description().nodes)
        {
          const galah::iplug::GraphDocument::Position other =
            mDocument.NodePosition(node.id);

          if (std::abs(other.x - candidate.x) < 240.f &&
              std::abs(other.y - candidate.y) < 120.f)
            return true;
        }

        return false;
      };

      for (int attempt = 0; attempt < 12 && occupied(position); ++attempt)
        position.y += 100.f;

      const std::uint64_t newNode = mDocument.AddNode("value", position);
      mDocument.SetParameter(newNode, "value", parameter.defaultValue);
      mDocument.ConnectControl(newNode, "value", targetId, info.desc.id);
      parameter.path = "n" + std::to_string(mDocument.IndexOf(newNode)) + "/value";
    }

    mDocument.Product().parameters.push_back(parameter);
    mSelectedExposed = parameter.id;
    mDirty = true;
    mGraphDirty = true;
    RequestProductLayout();
    return;
  }
}

void GalahLab::RemoveSelectedExposed()
{
  auto& parameters = mDocument.Product().parameters;
  const auto entry = std::find_if(
    parameters.begin(), parameters.end(),
    [this](const galah::ExposedParameter& parameter) { return parameter.id == mSelectedExposed; });

  if (entry == parameters.end())
    return;

  PushUndo();
  const std::string path = entry->path;
  parameters.erase(entry);

  // A value node backing the exposed parameter is removed too when no other
  // exposed entry uses it; its outgoing control wires go with it.
  const int nodeIndex = galah::iplug::GraphDocument::NodeIndexFromPath(path);

  if (nodeIndex >= 0 &&
      nodeIndex < static_cast<int>(mDocument.Description().nodes.size()))
  {
    const galah::NodeDesc& node =
      mDocument.Description().nodes[static_cast<std::size_t>(nodeIndex)];

    if (node.typeId == "value")
    {
      const std::string prefix = "n" + std::to_string(nodeIndex) + "/";
      bool shared = false;

      for (const galah::ExposedParameter& other : parameters)
      {
        if (other.path.rfind(prefix, 0) == 0)
          shared = true;
      }

      if (!shared)
        mDocument.RemoveNode(node.id);
    }
  }

  mSelectedExposed.clear();
  mSelectedParameter.clear();
  mDirty = true;
  mGraphDirty = true;
  RequestProductLayout();
}

void GalahLab::MoveSelectedExposed(int delta)
{
  auto& parameters = mDocument.Product().parameters;
  const auto entry = std::find_if(
    parameters.begin(), parameters.end(),
    [this](const galah::ExposedParameter& parameter) { return parameter.id == mSelectedExposed; });

  if (entry == parameters.end())
    return;

  const int index = static_cast<int>(std::distance(parameters.begin(), entry));
  const int target = index + delta;

  if (target < 0 || target >= static_cast<int>(parameters.size()))
    return;

  PushUndo();
  std::swap(parameters[static_cast<std::size_t>(index)],
            parameters[static_cast<std::size_t>(target)]);
  mDirty = true;
  RequestProductLayout();
}

