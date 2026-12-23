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

  GetParam(kPreviewBypass)->InitBool("Bypass", false);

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
    if (pGraphics->NControls() == 0)
      pGraphics->AttachCornerResizer(EUIResizerMode::Size, true);
    else
      // Keep nothing: the first control is the panel background, and keeping
      // it would leave the old theme color painting over the new one.
      pGraphics->RemoveControls(0);

    mModalStack.Clear();
    mConfirm = nullptr;
    mInfo = nullptr;
    mCanvas = nullptr;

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

    // In-app pop-up menus, styled to the theme instead of iPlug's white default.
    pGraphics->AttachPopupMenuControl();
    // Drawn text entry, so editing uses the theme's field colors instead of the
    // platform's white edit box.
    pGraphics->AttachTextEntryControl();

    if (IPopupMenuControl* popup = pGraphics->GetPopupMenuControl())
      galah::iplug::ThemePopupMenu(*popup, theme);

    const IRECT bounds = pGraphics->GetBounds();
    const IRECT header = bounds.GetFromTop(44.f);
    const IRECT body = bounds.GetReducedFromTop(44.f).GetPadded(-8.f);
    const IRECT sidebar = body.GetFromLeft(190.f);
    const IRECT canvas = body.GetReducedFromLeft(198.f);

    pGraphics->AttachControl(new galah::iplug::HeaderBackgroundControl(header, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(sidebar, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(canvas, theme));

    pGraphics->AttachControl(new ITextControl(header.GetPadded(-12.f, 0.f, -12.f, 0.f), "GalahLab",
                                             IText(theme.textTitle, EAlign::Near, theme.text)
                                               .WithFont(theme.fontDisplay)));

    // Project actions live in the header; the status line sits before them.
    const IRECT iconArea(header.R - 186.f, header.T + 10.f, header.R - 12.f, header.B - 10.f);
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
        mProductDirty = true;
      },
      mProductMode ? galah::iplug::kIconRiFlowChart : galah::iplug::kIconRiEqualizerLine,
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

    if (mProductMode)
    {
      AttachProductEditor(pGraphics, sidebar, canvas, theme);
      attachConfirm();
      attachInfo();
      return;
    }

    auto* canvasControl = new galah::iplug::GraphCanvasControl(canvas.GetPadded(-1.f), mDocument,
                                                               *mCatalog, theme);
    canvasControl->OnStructureChanged = [this]()
    {
      mGraphDirty = true;
      mDirty = true;
    };
    canvasControl->OnParameterChanged =
      [this](std::uint64_t nodeId, const std::string& parameterId, double value)
    {
      ApplyParameterToGraph(nodeId, parameterId, value);
      mDirty = true;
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

    attachConfirm();
    attachInfo();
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
  const int numOut = NOutChansConnected();
  const bool hasInput = NInChansConnected() > 0;
  const double masterGain = mOutputGain.load(std::memory_order_relaxed);

  if (static_cast<int>(mInputScratch.size()) < kMaxBlockSize)
  {
    mInputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    mOutputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    mFadeScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
  }

  galah::RuntimeGraph* graph = mHandoff.BeginBlock();
  // The fading graph is retired but not collected until the fade ends, so it
  // stays valid here.
  galah::RuntimeGraph* fading = mFadingGraph.load(std::memory_order_acquire);
  const int fadeRemaining = mFadeRemaining.load(std::memory_order_acquire);
  int fadePosition = mFadeLength - fadeRemaining;
  int offset = 0;

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockSize);

    for (int frame = 0; frame < chunk; ++frame)
      mInputScratch[static_cast<std::size_t>(frame)] =
        hasInput ? static_cast<double>(inputs[0][offset + frame]) : 0.0;

    double* inputChannels[1] = {mInputScratch.data()};
    galah::AudioBlock inputBlock{inputChannels, 1, chunk};
    galah::AudioBlock* inputBlocks[1] = {&inputBlock};

    if (graph != nullptr)
    {
      double* outputChannels[1] = {mOutputScratch.data()};
      galah::AudioBlock outputBlock{outputChannels, 1, chunk};
      galah::AudioBlock* outputBlocks[1] = {&outputBlock};
      graph->Process(galah::ProcessContext{chunk}, inputBlocks, outputBlocks);
    }
    else
    {
      std::copy(mInputScratch.begin(), mInputScratch.begin() + chunk, mOutputScratch.begin());
    }

    // Equal-power crossfade from the graph this one replaced. Latency
    // differences between the two graphs are not compensated during the fade.
    if (fading != nullptr && mFadeLength > 0 && fadePosition < mFadeLength)
    {
      double* fadeChannels[1] = {mFadeScratch.data()};
      galah::AudioBlock fadeBlock{fadeChannels, 1, chunk};
      galah::AudioBlock* fadeBlocks[1] = {&fadeBlock};
      fading->Process(galah::ProcessContext{chunk}, inputBlocks, fadeBlocks);

      constexpr double kHalfPi = 1.5707963267948966;

      for (int frame = 0; frame < chunk; ++frame)
      {
        const double t = std::min(1.0, static_cast<double>(fadePosition) / mFadeLength);
        const double oldGain = std::cos(t * kHalfPi);
        const double newGain = std::sin(t * kHalfPi);
        mOutputScratch[static_cast<std::size_t>(frame)] =
          mOutputScratch[static_cast<std::size_t>(frame)] * newGain +
          mFadeScratch[static_cast<std::size_t>(frame)] * oldGain;
        ++fadePosition;
      }
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
        outputs[channel][offset + frame] = static_cast<sample>(
          mOutputScratch[static_cast<std::size_t>(frame)] * masterGain);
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
    RebuildGraph(true);
#else
    // Split Wasm build: the audio graph lives in the DSP module.
    SendGraphToDSP();
#endif
  }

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

  // Preview controls write through the exposed parameter (or macro) into the
  // graph.
  if (paramIdx >= kPreviewParameter && paramIdx < kPreviewParameterEnd)
  {
    if (mActiveGraph == nullptr)
      return;

    const int index = paramIdx - kPreviewParameter;
    const std::vector<galah::ExposedParameter>& parameters =
      mDocument.Product().parameters;
    const std::vector<galah::Macro>& macros = mDocument.Product().macros;

    if (index < static_cast<int>(parameters.size()))
    {
      const galah::ExposedParameter& parameter = parameters[static_cast<std::size_t>(index)];
      const int store = galah::FindParameterIndex(*mActiveGraph, parameter.path);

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
    }
    else if (index < static_cast<int>(parameters.size() + macros.size()))
    {
      if (galah::ApplyMacro(macros[static_cast<std::size_t>(index) - parameters.size()],
                            GetParam(paramIdx)->Value(), *mActiveGraph))
      {
        SyncRequiresPrepareToDocument();
        mGraphDirty = true;
      }
    }
  }
}

void GalahLab::ApplyOutputGain()
{
  mOutputGain.store(std::pow(10.0, GetParam(kOutputGain)->Value() / 20.0),
                    std::memory_order_relaxed);
}

void GalahLab::AddNode(const std::string& typeId)
{
  const int count = static_cast<int>(mDocument.Description().nodes.size());
  const float offset = 18.f * static_cast<float>(count % 8);
  galah::iplug::GraphDocument::Position position{24.f + offset, 24.f + offset};

  // Spawn where the user is looking, not at the document origin.
  if (mCanvas != nullptr)
  {
    position = mCanvas->CenterPosition(galah::iplug::GraphCanvasControl::kNodeWidth, 110.f);
    position.x += offset;
    position.y += offset;
  }

  mDocument.Select(mDocument.AddNode(typeId, position));
  mGraphDirty = true;
  mDirty = true;
  RefreshCanvas();
  RefreshStatus();
}

void GalahLab::NewDocument()
{
  while (!mDocument.Description().nodes.empty())
    mDocument.RemoveNode(mDocument.NodeIdAt(0));

  const std::uint64_t node = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(node, "gain", 1.0);
  mDocument.SetGraphInput(node, 0);
  mDocument.SetGraphOutput(node, 0);
  mDocument.Select(node);

  mDirty = false;
  mProductDirty = true;
  RebuildGraph(false);
  RefreshCanvas();
  mStatus = "new project";
  RefreshStatus();
}

void GalahLab::RemoveNode(std::uint64_t nodeId)
{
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

  WDL_String fileName("graph.galahlab.json");
  WDL_String path;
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
        mGraphDirty = true;
        mProductDirty = true;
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

  if (!crossfade)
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

  galah::CalculationRuntime calculations;
  std::string error;

  if (!calculations.Prepare(mDocument.Product(), *mActiveGraph, GetSampleRate(), error))
  {
    mStatus = "calculation: " + error;
    RefreshStatus();
    return;
  }

  // A derived value that lands on a RequiresPrepare parameter needs a rebuild,
  // not just a store write.
  if (calculations.Process(*mActiveGraph, mPreviewTempo))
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

/**
 * A field that picks one of a fixed list through iPlug's popup menu instead of
 * free text, so a document cannot be given an id that does not exist.
 */
class MenuFieldControl final : public IControl
{
public:
  MenuFieldControl(const IRECT& bounds, const IText& text, const galah::iplug::Theme& theme)
  : IControl(bounds)
  , mText(text)
  , mTheme(theme)
  {
  }

  void SetItems(std::vector<std::string> items) { mItems = std::move(items); }

  void SetValue(const std::string& value) { mValue = value; }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mTheme.background, mRECT, 3.f);
    g.DrawText(mText, mValue.empty() ? "(none)" : mValue.c_str(), mRECT);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || !mRECT.Contains(x, y))
      return;

    mMenu = std::make_unique<IPopupMenu>();

    for (int index = 0; index < static_cast<int>(mItems.size()); ++index)
      mMenu->AddItem(new IPopupMenu::Item(mItems[static_cast<std::size_t>(index)].c_str(),
                                         IPopupMenu::Item::kNoFlags, index));

    GetUI()->CreatePopupMenu(*this, *mMenu, mRECT, 0);
  }

  void OnPopupMenuSelection(IPopupMenu* pSelectedMenu, int /*valIdx*/) override
  {
    if (pSelectedMenu == nullptr)
      return;

    IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

    if (item == nullptr)
      return;

    const int index = item->GetTag();

    if (index >= 0 && index < static_cast<int>(mItems.size()))
      mValue = mItems[static_cast<std::size_t>(index)];

    if (OnChange)
      OnChange(mValue);

    SetDirty(false);
  }

  std::function<void(const std::string&)> OnChange;

private:
  IText mText;
  const galah::iplug::Theme& mTheme;
  std::vector<std::string> mItems;
  std::string mValue;
  // iPlug's popup control keeps a pointer to the menu, so it must outlive it.
  std::unique_ptr<IPopupMenu> mMenu;
};
} // namespace

void GalahLab::AttachProductEditor(IGraphics* pGraphics, const IRECT& sidebar,
                                   const IRECT& canvas, const galah::iplug::Theme& theme)
{
  const IText smallText =
    IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody);
  const IText iconText =
    IText(theme.textNormal, EAlign::Center, theme.dimText).WithFont(galah::iplug::kRemixIconFont);

  ReportProductStatus();

  // Tabs: parameters, UI spec or the preview.
  IRECT content = canvas.GetPadded(-10.f);
  const IRECT tabArea = content.GetFromTop(24.f).GetFromLeft(360.f);
  content = content.GetReducedFromTop(32.f);

  const IText tabText =
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);
  IRECT tab = tabArea.GetFromLeft(116.f);
  const auto attachTab = [&](const char* label, int index)
  {
    pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
      tab,
      [this, index](IControl*)
      {
        mProductTab = index;
        mProductDirty = true;
      },
      label, theme, mProductTab == index ? theme.accent : theme.header, tabText));
    tab = tab.GetTranslated(tab.W() + 6.f, 0.f);
  };
  attachTab("PARAMETERS", 0);
  attachTab("UI", 1);
  attachTab("PREVIEW", 2);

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
  // Sidebar: the exposed parameters in host order, with their actions.
  IRECT column = sidebar.GetPadded(-10.f);
  const IRECT actionsArea = column.GetFromBottom(24.f);
  column = column.GetReducedFromBottom(32.f);
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "EXPOSED", smallText));
  const IRECT exposedArea = column.GetReducedFromTop(22.f);

  std::vector<galah::iplug::ListItem> exposedItems;

  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
    exposedItems.push_back({parameter.id, parameter.id + "  " + parameter.path, ""});

  // Start on the first entry so the panel shows something and the list
  // highlights what the fields edit.
  if (mSelectedExposed.empty() && !exposedItems.empty())
    mSelectedExposed = exposedItems.front().id;

  auto* exposedList = new galah::iplug::ListControl(exposedArea, theme, std::move(exposedItems));
  exposedList->SetSelected(mSelectedExposed);
  exposedList->OnSelect = [this](const std::string& id)
  {
    mSelectedExposed = id;
    mProductDirty = true;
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

  // Canvas: graph parameters on the left, the selected exposed one on the right.
  const float leftWidth = content.W() * 0.46f;
  const IRECT availableColumn = content.GetFromLeft(leftWidth);
  const IRECT fieldsColumn = content.GetReducedFromLeft(leftWidth + 12.f);

  std::vector<galah::iplug::ListItem> availableItems;

  for (const galah::ParameterInfo& info : mParameters)
  {
    std::string label = info.path + "  " + info.desc.name;
    const auto exposed = std::find_if(
      mDocument.Product().parameters.begin(), mDocument.Product().parameters.end(),
      [&info](const galah::ExposedParameter& parameter) { return parameter.path == info.path; });

    if (exposed != mDocument.Product().parameters.end())
      label += "  [" + exposed->id + "]";

    availableItems.push_back({info.path, label, ""});
  }

  const IRECT searchArea = availableColumn.GetFromTop(24.f);
  const IRECT availableArea = availableColumn.GetReducedFromTop(30.f);
  auto* availableList =
    new galah::iplug::ListControl(availableArea, theme, std::move(availableItems));
  availableList->OnSelect = [this](const std::string& path) { ExposeParameter(path); };
  pGraphics->AttachControl(availableList);

  auto* search =
    new galah::iplug::TextEntryControl(searchArea, "", theme, "search graph parameters...");
  search->OnChange = [availableList](const char* query) { availableList->SetFilter(query); };
  pGraphics->AttachControl(search);

  galah::ExposedParameter* selected = FindExposed(mSelectedExposed);

  if (selected == nullptr)
  {
    pGraphics->AttachControl(new ITextControl(
      fieldsColumn.GetFromTop(24.f), "Select or expose a parameter",
      IText(theme.textNormal, EAlign::Near, theme.dimText).WithFont(theme.fontBody)));
    return;
  }

  enum class Field
  {
    Id,
    Name,
    Group,
    Unit,
    Min,
    Max,
    Default,
    Skew
  };

  // Looks the entry up again: an id edit retargets the following edits.
  const auto update = [this](Field field, const char* text)
  {
    galah::ExposedParameter* parameter = FindExposed(mSelectedExposed);

    if (parameter == nullptr)
      return;

    const std::string value = text != nullptr ? text : "";
    double number = 0.0;

    switch (field)
    {
      case Field::Id:
        if (!value.empty())
        {
          parameter->id = value;
          mSelectedExposed = value;
        }
        break;
      case Field::Name: parameter->name = value; break;
      case Field::Group: parameter->group = value; break;
      case Field::Unit: parameter->unit = value; break;
      case Field::Min:
        if (ParseNumber(value.c_str(), number))
          parameter->minValue = number;
        break;
      case Field::Max:
        if (ParseNumber(value.c_str(), number))
          parameter->maxValue = number;
        break;
      case Field::Default:
        if (ParseNumber(value.c_str(), number))
          parameter->defaultValue = number;
        break;
      case Field::Skew:
        if (ParseNumber(value.c_str(), number))
          parameter->skew = number;
        break;
    }

    mDirty = true;
    ReportProductStatus();
  };

  IRECT rows = fieldsColumn;
  const IRECT pathRow = rows.GetFromTop(20.f);
  rows = rows.GetReducedFromTop(26.f);
  pGraphics->AttachControl(new ITextControl(pathRow, selected->path.c_str(), smallText));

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

  char formatted[64];
  const auto format = [&formatted](double value)
  {
    std::snprintf(formatted, sizeof(formatted), "%.6g", value);
    return std::string(formatted);
  };

  addRow("Id", selected->id, [update](const char* text) { update(Field::Id, text); });
  addRow("Name", selected->name, [update](const char* text) { update(Field::Name, text); });
  addRow("Group", selected->group, [update](const char* text) { update(Field::Group, text); });
  addRow("Unit", selected->unit, [update](const char* text) { update(Field::Unit, text); });
  addRow("Min", format(selected->minValue),
         [update](const char* text) { update(Field::Min, text); });
  addRow("Max", format(selected->maxValue),
         [update](const char* text) { update(Field::Max, text); });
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
    items.push_back(
      {element.id, element.id + "  " + galah::iplug::UiElementTypeName(element.type), ""});
  }

  if (mSelectedUiElement.empty() && !items.empty())
    mSelectedUiElement = items.front().id;

  auto* list = new galah::iplug::ListControl(elementsArea, theme, std::move(items));
  list->SetSelected(mSelectedUiElement);
  list->OnSelect = [this](const std::string& id)
  {
    mSelectedUiElement = id;
    mProductDirty = true;
  };
  pGraphics->AttachControl(list);

  const float actionWidth = actionsArea.W() / 4.f;
  const IRECT addArea(actionsArea.L, actionsArea.T, actionsArea.L + actionWidth, actionsArea.B);
  const IRECT removeArea(addArea.R, actionsArea.T, addArea.R + actionWidth, actionsArea.B);
  const IRECT upArea(removeArea.R, actionsArea.T, removeArea.R + actionWidth, actionsArea.B);
  const IRECT downArea(upArea.R, actionsArea.T, actionsArea.R, actionsArea.B);

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    addArea,
    [this](IControl*)
    {
      galah::iplug::UiElement element;
      element.type = galah::iplug::UiElementType::Knob;

      if (!mDocument.Product().parameters.empty())
        element.parameter = mDocument.Product().parameters.front().id;

      int suffix = 1;

      while (FindUiElement("element" + std::to_string(suffix)) != nullptr)
        ++suffix;

      element.id = "element" + std::to_string(suffix);
      mDocument.Ui().elements.push_back(element);
      mSelectedUiElement = element.id;
      mDirty = true;
      mProductDirty = true;
    },
    galah::iplug::kIconRiAddLine, iconText, theme.text));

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

      elements.erase(entry);
      mSelectedUiElement.clear();
      mDirty = true;
      mProductDirty = true;
    },
    galah::iplug::kIconRiDeleteBinLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    upArea,
    [this](IControl*)
    {
      auto& elements = mDocument.Ui().elements;
      const auto entry = std::find_if(
        elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
        { return element.id == mSelectedUiElement; });

      if (entry == elements.end())
        return;

      const int index = static_cast<int>(std::distance(elements.begin(), entry));

      if (index > 0)
        std::swap(elements[static_cast<std::size_t>(index)],
                  elements[static_cast<std::size_t>(index - 1)]);

      mDirty = true;
      mProductDirty = true;
    },
    galah::iplug::kIconRiArrowUpLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    downArea,
    [this](IControl*)
    {
      auto& elements = mDocument.Ui().elements;
      const auto entry = std::find_if(
        elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
        { return element.id == mSelectedUiElement; });

      if (entry == elements.end())
        return;

      const int index = static_cast<int>(std::distance(elements.begin(), entry));

      if (index + 1 < static_cast<int>(elements.size()))
        std::swap(elements[static_cast<std::size_t>(index)],
                  elements[static_cast<std::size_t>(index + 1)]);

      mDirty = true;
      mProductDirty = true;
    },
    galah::iplug::kIconRiArrowDownLine, iconText, theme.text));

  // Fields: the spec size, then the selected element.
  IRECT rows = content;
  char formatted[64];
  const auto format = [&formatted](double value)
  {
    std::snprintf(formatted, sizeof(formatted), "%.6g", value);
    return std::string(formatted);
  };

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

  addRow("Width", std::to_string(mDocument.Ui().width),
         [this](const char* text)
         {
           double value = 0.0;

           if (ParseNumber(text, value))
             mDocument.Ui().width = static_cast<int>(value);

           mDirty = true;
         });
  addRow("Height", std::to_string(mDocument.Ui().height),
         [this](const char* text)
         {
           double value = 0.0;

           if (ParseNumber(text, value))
             mDocument.Ui().height = static_cast<int>(value);

           mDirty = true;
         });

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
    X,
    Y,
    Width,
    Height,
    Parameter,
    Text,
    Style
  };

  const auto update = [this](UiField field, const char* text)
  {
    galah::iplug::UiElement* element = FindUiElement(mSelectedUiElement);

    if (element == nullptr)
      return;

    const std::string value = text != nullptr ? text : "";
    double number = 0.0;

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
          element->type = type;
        break;
      }
      case UiField::X:
        if (ParseNumber(value.c_str(), number))
          element->x = static_cast<float>(number);
        break;
      case UiField::Y:
        if (ParseNumber(value.c_str(), number))
          element->y = static_cast<float>(number);
        break;
      case UiField::Width:
        if (ParseNumber(value.c_str(), number))
          element->width = static_cast<float>(number);
        break;
      case UiField::Height:
        if (ParseNumber(value.c_str(), number))
          element->height = static_cast<float>(number);
        break;
      case UiField::Parameter: element->parameter = value; break;
      case UiField::Text: element->text = value; break;
      case UiField::Style:
        if (ParseNumber(value.c_str(), number))
          element->style = static_cast<int>(number);
        break;
    }

    mDirty = true;
    ReportProductStatus();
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
    auto* menu = new MenuFieldControl(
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
    galah::iplug::UiElementType::Footswitch, galah::iplug::UiElementType::Led};
  std::vector<std::string> typeNames;

  for (const galah::iplug::UiElementType type : kUiTypes)
    typeNames.push_back(galah::iplug::UiElementTypeName(type));

  addMenuRow("Type", galah::iplug::UiElementTypeName(selected->type), std::move(typeNames),
             [update](const std::string& value) { update(UiField::Type, value.c_str()); });

  addRow("X", format(selected->x), [update](const char* text) { update(UiField::X, text); });
  addRow("Y", format(selected->y), [update](const char* text) { update(UiField::Y, text); });
  addRow("W", format(selected->width),
         [update](const char* text) { update(UiField::Width, text); });
  addRow("H", format(selected->height),
         [update](const char* text) { update(UiField::Height, text); });

  std::vector<std::string> parameterIds;
  parameterIds.push_back("");
  for (const galah::ExposedParameter& parameter : mDocument.Product().parameters)
    parameterIds.push_back(parameter.id);
  for (const galah::Macro& macro : mDocument.Product().macros)
    parameterIds.push_back(macro.id);

  addMenuRow("Parameter", selected->parameter, std::move(parameterIds),
             [update](const std::string& value) { update(UiField::Parameter, value.c_str()); });

  addRow("Text", selected->text, [update](const char* text) { update(UiField::Text, text); });
  addRow("Style", std::to_string(selected->style),
         [update](const char* text) { update(UiField::Style, text); });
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

void GalahLab::ConfigurePreviewParameters()
{
  const std::vector<galah::ExposedParameter>& exposed = mDocument.Product().parameters;
  const std::vector<galah::Macro>& macros = mDocument.Product().macros;
  const int macroBase = static_cast<int>(exposed.size());

  for (int index = 0; index < kPreviewParameterCount; ++index)
  {
    IParam* param = GetParam(kPreviewParameter + index);

    if (index < macroBase)
    {
      const galah::ExposedParameter& parameter = exposed[static_cast<std::size_t>(index)];
      const double step = std::max((parameter.maxValue - parameter.minValue) / 1000.0, 1e-6);
      param->InitDouble(parameter.name.c_str(), parameter.defaultValue, parameter.minValue,
                        parameter.maxValue, step, parameter.unit.c_str());

      // Start from the live graph value, not the document default.
      double value = parameter.defaultValue;

      if (mActiveGraph != nullptr)
      {
        const int store = galah::FindParameterIndex(*mActiveGraph, parameter.path);

        if (store >= 0)
          value = mActiveGraph->GetParameter(store);
      }

      param->Set(value);
    }
    else if (index < macroBase + static_cast<int>(macros.size()))
    {
      const galah::Macro& macro = macros[static_cast<std::size_t>(index) - macroBase];
      const double step = std::max((macro.maxValue - macro.minValue) / 1000.0, 1e-6);
      param->InitDouble(macro.name.c_str(), macro.defaultValue, macro.minValue, macro.maxValue,
                        step, "");

      // Invert the first target to start from the live graph.
      double value = macro.defaultValue;

      if (mActiveGraph != nullptr && !macro.targets.empty() && macro.targets[0].scale != 0.0)
      {
        const int store = galah::FindParameterIndex(*mActiveGraph, macro.targets[0].path);

        if (store >= 0)
          value = (mActiveGraph->GetParameter(store) - macro.targets[0].offset) /
                  macro.targets[0].scale;
      }

      param->Set(value);
    }
    else
    {
      param->InitDouble("Preview", 0.0, 0.0, 1.0, 0.001, "");
      param->Set(0.0);
    }
  }
}

void GalahLab::AttachPreview(IGraphics* pGraphics, const IRECT& sidebar, const IRECT& content,
                             const galah::iplug::Theme& theme, const IText& smallText)
{
  // Sidebar: what the preview is.
  IRECT column = sidebar.GetPadded(-10.f);
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "PREVIEW", smallText));
  column = column.GetReducedFromTop(24.f);
  pGraphics->AttachControl(new ITextControl(
    column.GetFromTop(24.f), "Drag a knob to hear it.",
    IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody)));
  column = column.GetReducedFromTop(30.f);

  // Stand-in host tempo: the lab has no host clock.
  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "Tempo (BPM)", smallText));
  column = column.GetReducedFromTop(20.f);

  char tempoText[32];
  std::snprintf(tempoText, sizeof(tempoText), "%.1f", mPreviewTempo);
  auto* tempoEntry =
    new galah::iplug::TextEntryControl(column.GetFromTop(24.f), tempoText, theme);
  tempoEntry->OnChange = [this](const char* text)
  {
    double value = 0.0;

    if (ParseNumber(text, value) && value > 0.0)
    {
      mPreviewTempo = value;
      ApplyPreviewCalculations();
    }
  };
  pGraphics->AttachControl(tempoEntry);
  column = column.GetReducedFromTop(30.f);

  // Layout mode: boxes to drag and resize instead of the live controls.
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    column.GetFromTop(24.f),
    [this](IControl*)
    {
      mPreviewLayout = !mPreviewLayout;
      mProductDirty = true;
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

  pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(frame, theme));

  if (mPreviewLayout)
  {
    auto* layout = new galah::iplug::UiLayoutControl(frame, spec, theme);
    layout->SetSelected(mSelectedUiElement);
    layout->OnChange = [this](const std::string& id, const IRECT& bounds)
    {
      galah::iplug::UiElement* element = FindUiElement(id);

      if (element == nullptr)
        return;

      element->x = bounds.L;
      element->y = bounds.T;
      element->width = bounds.W();
      element->height = bounds.H();
      mSelectedUiElement = id;
      mDirty = true;
      mProductDirty = true;
    };
    pGraphics->AttachControl(layout);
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
    const std::vector<galah::Macro>& macros = mDocument.Product().macros;

    for (int index = 0;
         index < static_cast<int>(parameters.size()) && index < kPreviewParameterCount;
         ++index)
    {
      if (parameters[static_cast<std::size_t>(index)].id == id)
        return kPreviewParameter + index;
    }

    for (int index = 0;
         index < static_cast<int>(macros.size()) &&
         static_cast<int>(parameters.size()) + index < kPreviewParameterCount;
         ++index)
    {
      if (macros[static_cast<std::size_t>(index)].id == id)
        return kPreviewParameter + static_cast<int>(parameters.size()) + index;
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

  for (const galah::iplug::UiElement& element : spec.elements)
  {
    const IRECT bounds = mapBounds(element);

    switch (element.type)
    {
      case galah::iplug::UiElementType::Knob:
      {
        const int index = previewIndex(element.parameter);

        if (index >= 0)
          pGraphics->AttachControl(new galah::iplug::DialKnobControl(
            bounds, index, theme, element.text.c_str()));
        break;
      }
      case galah::iplug::UiElementType::Label:
      {
        float size = theme.textNormal;

        if (element.style == 1)
          size = theme.textTitle;
        else if (element.style == 2)
          size = theme.textSmall;

        const ::iplug::igraphics::IColor color = element.style == 2 ? theme.dimText : theme.text;
        pGraphics->AttachControl(new ITextControl(
          bounds, element.text.c_str(),
          IText(size * scale, EAlign::Center, color).WithFont(theme.fontBody)));
        break;
      }
      case galah::iplug::UiElementType::Panel:
        pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(bounds, theme));
        break;
      case galah::iplug::UiElementType::Footswitch:
        pGraphics->AttachControl(
          new galah::iplug::FootswitchControl(bounds, kPreviewBypass, theme));
        break;
      case galah::iplug::UiElementType::Led:
        pGraphics->AttachControl(
          new galah::iplug::LedControl(bounds, kPreviewBypass, theme, /*invert*/ true));
        break;
      case galah::iplug::UiElementType::Toggle:
      {
        const int index = previewIndex(element.parameter);

        if (index >= 0)
          pGraphics->AttachControl(new galah::iplug::ToggleSwitchControl(
            bounds, index, theme, elementLabels(element.parameter)));

        break;
      }
      case galah::iplug::UiElementType::Tab:
      {
        const int index = previewIndex(element.parameter);

        if (index >= 0)
          pGraphics->AttachControl(new galah::iplug::ChoiceStripControl(
            bounds, index,
            IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody), theme,
            elementLabels(element.parameter)));

        break;
      }
      default:
        break;
    }
  }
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
      mProductDirty = true;
      return;
    }
  }

  for (const galah::ParameterInfo& info : mParameters)
  {
    if (info.path != path)
      continue;

    galah::ExposedParameter parameter;
    parameter.path = path;
    parameter.id = info.desc.id;
    parameter.name = info.desc.name;
    parameter.unit = info.desc.unit;
    parameter.defaultValue = info.desc.defaultValue;
    // The exposed range narrows the honest domain; an unbounded one starts as
    // a guess the designer edits.
    parameter.minValue =
      std::isfinite(info.desc.minValue) ? info.desc.minValue : info.desc.defaultValue - 12.0;
    parameter.maxValue =
      std::isfinite(info.desc.maxValue) ? info.desc.maxValue : info.desc.defaultValue + 12.0;

    if (parameter.maxValue <= parameter.minValue)
      parameter.maxValue = parameter.minValue + 1.0;

    // Product ids are unique among parameters and macros.
    std::string id = parameter.id;
    int suffix = 2;

    while (FindExposed(id) != nullptr)
      id = parameter.id + std::to_string(suffix++);

    parameter.id = id;

    mDocument.Product().parameters.push_back(parameter);
    mSelectedExposed = parameter.id;
    mDirty = true;
    mProductDirty = true;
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

  parameters.erase(entry);
  mSelectedExposed.clear();
  mDirty = true;
  mProductDirty = true;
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

  std::swap(parameters[static_cast<std::size_t>(index)],
            parameters[static_cast<std::size_t>(target)]);
  mDirty = true;
  mProductDirty = true;
}

