#include "GalahLab.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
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
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/Controls.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/GraphCanvasControl.h"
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

  mCatalog = std::make_unique<galah::iplug::NodeCatalog>(galah::lab::MakeLabRegistry(),
                                                        galah::lab::LabTypes());

  // Start with a playable in -> gain -> out chain.
  const std::uint64_t initial = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(initial, "gain", 1.0);
  mDocument.SetGraphInput(initial, 0);
  mDocument.SetGraphOutput(initial, 0);
  mDocument.Select(initial);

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
    const IRECT iconArea(header.R - 156.f, header.T + 10.f, header.R - 12.f, header.B - 10.f);
    IRECT iconColumn = iconArea;
    const auto nextIcon = [&iconColumn]()
    {
      const IRECT iconRect = iconColumn.GetFromLeft(24.f);
      iconColumn = iconColumn.GetReducedFromLeft(30.f);
      return iconRect;
    };
    const IText iconText = IText(theme.textNormal, EAlign::Center, theme.dimText)
                             .WithFont(galah::iplug::kRemixIconFont);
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
      items.push_back({type.typeId, type.typeId, type.category});

    auto* pList = new galah::iplug::ListControl(listArea, theme, std::move(items));
    pList->OnSelect = [this](const std::string& typeId) { AddNode(typeId); };
    pGraphics->AttachControl(pList);

    auto* pSearch = new galah::iplug::TextEntryControl(searchArea, "", theme, "search...");
    pSearch->OnChange = [pList](const char* query) { pList->SetFilter(query); };
    pGraphics->AttachControl(pSearch);

    pGraphics->AttachControl(
      new galah::iplug::SliderControl(outputArea, kOutputGain, "Output", theme));

    // Attached last so it draws above everything else.
    const IRECT panelBounds(bounds.MW() - 220.f, bounds.MH() - 90.f, bounds.MW() + 220.f,
                            bounds.MH() + 90.f);
    mConfirm = new galah::iplug::ConfirmModal(bounds, panelBounds, theme);
    pGraphics->AttachControl(mConfirm);
    mConfirm->SetModalStack(&mModalStack);
    mConfirm->Hide(true);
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
    ApplyOutputGain();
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

