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
#include "galahiplug/Controls.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/GraphCanvasControl.h"
#include "galahiplug/WindowChrome.h"

#include "LabRegistry.h"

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

/** Lowercased copy for case-insensitive matching. */
std::string Lower(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

  return text;
}

/** Search box for the processor list: a text field with a placeholder. */
class SearchFieldControl final : public IEditableTextControl
{
public:
  SearchFieldControl(const IRECT& bounds, const galah::iplug::Theme& theme)
  : IEditableTextControl(bounds, "",
                         IText(theme.textSmall, EAlign::Near, theme.text)
                           .WithFont(theme.fontBody),
                         theme.background)
  , mTheme(theme)
  {
  }

  std::function<void(const char*)> OnQuery;

  void OnTextEntryCompletion(const char* str, int valIdx) override
  {
    IEditableTextControl::OnTextEntryCompletion(str, valIdx);

    if (OnQuery)
      OnQuery(mStr.Get());
  }

  void Draw(IGraphics& g) override
  {
    IEditableTextControl::Draw(g);

    if (mStr.GetLength() == 0)
      g.DrawText(mText.WithFGColor(mTheme.dimText), "search...",
                 mRECT.GetPadded(-4.f, 0.f, -4.f, 0.f));
  }

private:
  const galah::iplug::Theme& mTheme;
};

/**
 * Filterable, grouped list of the processor types the lab can add. One control
 * draws and hit-tests every row, so filtering never has to add or remove child
 * controls.
 */
class ProcessorListControl final : public IControl
{
public:
  ProcessorListControl(const IRECT& bounds, const galah::iplug::Theme& theme,
                       const std::vector<galah::iplug::NodeTypeSource>& types)
  : IControl(bounds)
  , mTheme(theme)
  , mTypes(types)
  {
    Rebuild();
  }

  std::function<void(const std::string&)> OnAddNode;

  void SetFilter(const char* query)
  {
    mFilter = query != nullptr ? query : "";
    mScrollY = 0.f;
    Rebuild();
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    g.FillRoundRect(mTheme.background, mRECT, 4.f);
    g.DrawRoundRect(mTheme.panelBorder, mRECT, 4.f, nullptr, 1.f);

    for (const Row& row : mRows)
    {
      const IRECT bounds = RowBounds(row);

      if (bounds.B <= mRECT.T || bounds.T >= mRECT.B)
        continue;

      if (row.header)
      {
        g.DrawText(IText(mTheme.textSmall, EAlign::Near, mTheme.dimText)
                     .WithFont(mTheme.fontBody),
                   row.typeId.c_str(),
                   IRECT(bounds.L + 8.f, bounds.T, bounds.R - 8.f, bounds.B));
      }
      else
      {
        g.FillRoundRect(mTheme.panel, bounds, 4.f);
        g.DrawRoundRect(mTheme.panelBorder, bounds, 4.f, nullptr, 1.f);
        g.DrawText(IText(mTheme.textSmall, EAlign::Center, mTheme.text)
                     .WithFont(mTheme.fontBody),
                   row.typeId.c_str(), bounds);
      }
    }
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L)
      return;

    for (const Row& row : mRows)
    {
      if (!row.header && RowBounds(row).Contains(x, y))
      {
        if (OnAddNode)
          OnAddNode(row.typeId);

        return;
      }
    }
  }

  void OnMouseWheel(float, float, const IMouseMod&, float d) override
  {
    const float maxScroll = std::max(0.f, mContentHeight - mRECT.H());
    mScrollY = std::clamp(mScrollY - d * 40.f, 0.f, maxScroll);
    SetDirty(false);
  }

private:
  struct Row
  {
    std::string typeId;
    IRECT bounds; // document space, relative to the list's top-left corner
    bool header = false;
  };

  IRECT RowBounds(const Row& row) const
  {
    return row.bounds.GetTranslated(mRECT.L, mRECT.T - mScrollY);
  }

  void Rebuild()
  {
    mRows.clear();
    const std::string needle = Lower(mFilter);
    std::string category;
    float y = 4.f;

    for (const galah::iplug::NodeTypeSource& type : mTypes)
    {
      if (!needle.empty() && Lower(type.typeId).find(needle) == std::string::npos &&
          Lower(type.category).find(needle) == std::string::npos)
        continue;

      const std::string group = type.category.empty() ? "Other" : type.category;

      if (group != category)
      {
        category = group;
        mRows.push_back({category, IRECT(0.f, y, mRECT.W(), y + kHeaderHeight), true});
        y += kHeaderHeight;
      }

      mRows.push_back({type.typeId, IRECT(4.f, y, mRECT.W() - 4.f, y + kRowHeight), false});
      y += kRowHeight + kRowGap;
    }

    mContentHeight = y + 4.f;
  }

  static constexpr float kHeaderHeight = 22.f;
  static constexpr float kRowHeight = 26.f;
  static constexpr float kRowGap = 3.f;

  const galah::iplug::Theme& mTheme;
  const std::vector<galah::iplug::NodeTypeSource>& mTypes;
  std::vector<Row> mRows;
  std::string mFilter;
  float mScrollY = 0.f;
  float mContentHeight = 0.f;
};
} // namespace

GalahLab::GalahLab(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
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
      pGraphics->RemoveControls(1);

    const galah::iplug::Theme& theme = galah::iplug::DefaultDarkTheme();

#ifdef OS_WIN
    // The system theme is light; at least match the title bar to the UI.
    galah::iplug::ApplyDarkTitleBar(pGraphics->GetWindow());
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

    // Save/load live in the header; the status line sits before them.
    const IRECT iconArea(header.R - 68.f, header.T + 10.f, header.R - 12.f, header.B - 10.f);
    const IRECT saveRect(iconArea.L, iconArea.T, iconArea.L + 24.f, iconArea.B);
    const IRECT loadRect(iconArea.R - 24.f, iconArea.T, iconArea.R, iconArea.B);
    const IText iconText = IText(theme.textNormal, EAlign::Center, theme.dimText)
                             .WithFont(galah::iplug::kRemixIconFont);
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      saveRect, [this](IControl*) { SaveDocument(); }, galah::iplug::kIconRiSave3Line, iconText,
      theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      loadRect, [this](IControl*) { LoadDocument(); }, galah::iplug::kIconRiFolderOpenLine,
      iconText, theme.text));

    pGraphics->AttachControl(
      new ITextControl(IRECT(header.L + 220.f, header.T, saveRect.L - 10.f, header.B), "",
                       IText(theme.textSmall, EAlign::Far, theme.dimText)
                         .WithFont(theme.fontBody)),
      kStatusTag);

    auto* canvasControl = new galah::iplug::GraphCanvasControl(canvas.GetPadded(-1.f), mDocument,
                                                               *mCatalog, theme);
    canvasControl->OnStructureChanged = [this]() { mGraphDirty = true; };
    canvasControl->OnParameterChanged =
      [this](std::uint64_t nodeId, const std::string& parameterId, double value)
    { ApplyParameterToGraph(nodeId, parameterId, value); };
    canvasControl->OnRequestFile =
      [this](std::uint64_t nodeId, const std::string& stateKey, const std::string& extension)
    { RequestFileForNode(nodeId, stateKey, extension); };
    pGraphics->AttachControl(canvasControl, kCanvasTag);

    // Sidebar: search field, grouped processor list and the output gain.
    const std::vector<galah::iplug::NodeTypeSource>& types = galah::lab::LabTypes();
    IRECT column = sidebar.GetPadded(-10.f);
    const IRECT outputArea = column.GetFromBottom(30.f);
    column = column.GetReducedFromBottom(38.f);
    const IRECT searchArea = column.GetFromTop(26.f);
    const IRECT listArea = column.GetReducedFromTop(32.f);

    auto* pList = new ProcessorListControl(listArea, theme, types);
    pList->OnAddNode = [this](const std::string& typeId) { AddNode(typeId); };
    pGraphics->AttachControl(pList);

    auto* pSearch = new SearchFieldControl(searchArea, theme);
    pSearch->OnQuery = [pList](const char* query) { pList->SetFilter(query); };
    pGraphics->AttachControl(pSearch);

    pGraphics->AttachControl(new IVSliderControl(
      outputArea, kOutputGain, "Output",
      DEFAULT_STYLE.WithLabelText(IText(theme.textSmall, EAlign::Near, theme.dimText)
                                    .WithFont(theme.fontBody))
        .WithValueText(IText(theme.textSmall, EAlign::Far, theme.dimText)
                         .WithFont(theme.fontBody)),
      false, EDirection::Horizontal));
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
  mDocument.Select(mDocument.AddNode(typeId, {24.f + offset, 24.f + offset}));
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

