#include "GalahLab.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/ProcessorRegistry.h"
#include "galahiplug/ChromeControls.h"

#include "GraphCanvasControl.h"
#include "LabRegistry.h"

#ifdef OS_WIN
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")

namespace
{
/** Asks DWM for a dark title bar; the native menu bar stays light. */
void ApplyDarkTitleBar(void* view)
{
  if (view == nullptr)
    return;

  HWND topLevel = GetAncestor(static_cast<HWND>(view), GA_ROOT);

  if (topLevel == nullptr)
    return;

  const BOOL dark = TRUE;
  // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 on current Windows, 19 on Windows 10.
  DwmSetWindowAttribute(topLevel, 20, &dark, sizeof(dark));
  DwmSetWindowAttribute(topLevel, 19, &dark, sizeof(dark));
}
} // namespace
#endif

namespace
{
constexpr int kMaxBlockSize = 1024;

constexpr int kCanvasTag = 9000;
constexpr int kStatusTag = 9001;

/** iPlug returns the full path in fileName on Windows; elsewhere join them. */
std::filesystem::path ResolvePath(const WDL_String& fileName, const WDL_String& path)
{
  const std::filesystem::path file(fileName.Get());

  if (file.is_absolute())
    return file;

  return std::filesystem::path(path.Get()) / file;
}
} // namespace

GalahLab::GalahLab(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
{
  GetParam(kOutputGain)->InitDouble("Output", 0.0, -60.0, 12.0, 0.1, "dB");

  mCatalog = std::make_unique<galah::lab::NodeCatalog>(galah::lab::MakeLabRegistry(),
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
    ApplyDarkTitleBar(pGraphics->GetWindow());
#endif

    pGraphics->AttachPanelBackground(theme.background);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);

    // In-app pop-up menus, styled to the theme instead of iPlug's white default.
    pGraphics->AttachPopupMenuControl();

    if (IPopupMenuControl* popup = pGraphics->GetPopupMenuControl())
    {
      popup->SetPanelColor(theme.nodeFill);
      popup->SetPanelBorderColor(theme.panelBorder);
      popup->SetCellBackgroundColor(theme.selection);
      popup->SetItemColor(theme.text);
      popup->SetItemMouseoverColor(theme.text);
      popup->SetDisabledItemColor(theme.dimText);
      popup->SetSeparatorColor(theme.dimText);
    }

    const IRECT bounds = pGraphics->GetBounds();
    const IRECT header = bounds.GetFromTop(44.f);
    const IRECT body = bounds.GetReducedFromTop(44.f).GetPadded(-8.f);
    const IRECT sidebar = body.GetFromLeft(190.f);
    const IRECT canvas = body.GetReducedFromLeft(198.f);

    pGraphics->AttachControl(new galah::iplug::HeaderBackgroundControl(header, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(sidebar, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(canvas, theme));

    pGraphics->AttachControl(new ITextControl(header.GetPadded(-12.f, 0.f, -12.f, 0.f), "GalahLab",
                                             IText(theme.textTitle, EAlign::Near, theme.text)));
    pGraphics->AttachControl(
      new ITextControl(header.GetPadded(-12.f, 0.f, -12.f, 0.f), "",
                       IText(theme.textSmall, EAlign::Far, theme.dimText)),
      kStatusTag);

    auto* canvasControl = new galah::lab::GraphCanvasControl(canvas.GetPadded(-1.f), mDocument,
                                                            *mCatalog, theme);
    canvasControl->OnStructureChanged = [this]() { mGraphDirty = true; };
    canvasControl->OnParameterChanged =
      [this](std::uint64_t nodeId, const std::string& parameterId, double value)
    { ApplyParameterToGraph(nodeId, parameterId, value); };
    canvasControl->OnRequestFile =
      [this](std::uint64_t nodeId, const std::string& stateKey, const std::string& extension)
    { RequestFileForNode(nodeId, stateKey, extension); };
    pGraphics->AttachControl(canvasControl, kCanvasTag);

    // Controls on the left, canvas fills the rest.
    const std::vector<galah::lab::LabTypeInfo>& types = galah::lab::LabTypes();
    const IVStyle paletteStyle = DEFAULT_STYLE.WithShowValue(false)
                                   .WithShowLabel(true)
                                   .WithLabelText(IText(theme.textNormal, EAlign::Center, theme.text))
                                   .WithValueText(IText(theme.textSmall, EAlign::Far, theme.dimText))
                                   .WithColor(kFG, theme.nodeFill)
                                   .WithColor(kX1, theme.nodeBorder)
                                   .WithColor(kPR, theme.nodeBorder)
                                   .WithColor(kFR, theme.panelBorder)
                                   .WithDrawFrame(true);

    IRECT column = sidebar.GetPadded(-10.f);
    const float buttonHeight = 30.f;

    for (const galah::lab::LabTypeInfo& type : types)
    {
      pGraphics->AttachControl(new IVButtonControl(
        column.GetFromTop(buttonHeight),
        [this, typeId = type.typeId](IControl*) { AddNode(typeId); }, type.typeId.c_str(),
        paletteStyle, true, false));
      column = column.GetReducedFromTop(buttonHeight + 4.f);
    }

    column = column.GetReducedFromTop(8.f);
    pGraphics->AttachControl(new IVButtonControl(
      column.GetFromTop(buttonHeight), [this](IControl*) { SaveDocument(); }, "save graph",
      paletteStyle, true, false));
    column = column.GetReducedFromTop(buttonHeight + 4.f);
    pGraphics->AttachControl(new IVButtonControl(
      column.GetFromTop(buttonHeight), [this](IControl*) { LoadDocument(); }, "load graph",
      paletteStyle, true, false));

    pGraphics->AttachControl(new IVSliderControl(
      sidebar.GetPadded(-10.f).GetFromBottom(30.f), kOutputGain, "Output",
      DEFAULT_STYLE.WithLabelText(IText(theme.textSmall, EAlign::Near, theme.dimText))
        .WithValueText(IText(theme.textSmall, EAlign::Far, theme.dimText)),
      false, EDirection::Horizontal));
  };
#endif
}

#if IPLUG_DSP
void GalahLab::OnReset()
{
  mSampleRate.store(GetSampleRate(), std::memory_order_relaxed);
  RebuildGraph();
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
  }

  galah::RuntimeGraph* graph = mHandoff.BeginBlock();
  int offset = 0;

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockSize);

    for (int frame = 0; frame < chunk; ++frame)
      mInputScratch[static_cast<std::size_t>(frame)] =
        hasInput ? static_cast<double>(inputs[0][offset + frame]) : 0.0;

    if (graph != nullptr)
    {
      double* inputChannels[1] = {mInputScratch.data()};
      double* outputChannels[1] = {mOutputScratch.data()};
      galah::AudioBlock inputBlock{inputChannels, 1, chunk};
      galah::AudioBlock outputBlock{outputChannels, 1, chunk};
      galah::AudioBlock* inputBlocks[1] = {&inputBlock};
      galah::AudioBlock* outputBlocks[1] = {&outputBlock};
      graph->Process(galah::ProcessContext{chunk}, inputBlocks, outputBlocks);
    }
    else
    {
      std::copy(mInputScratch.begin(), mInputScratch.begin() + chunk, mOutputScratch.begin());
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
        outputs[channel][offset + frame] = static_cast<sample>(
          mOutputScratch[static_cast<std::size_t>(frame)] * masterGain);
    }

    offset += chunk;
  }
}
#endif

void GalahLab::OnIdle()
{
#if IPLUG_EDITOR
  if (mGraphDirty.exchange(false))
    RebuildGraph();

  mHandoff.Collect();
#endif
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

      const std::filesystem::path file = ResolvePath(chosenName, chosenPath);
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

      const std::filesystem::path file = ResolvePath(chosenName, chosenPath);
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

      const std::filesystem::path file = ResolvePath(chosenName, chosenPath);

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

void GalahLab::RebuildGraph()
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
  mActiveGraph = compiled.graph.get();
  mHandoff.Publish(std::move(compiled.graph));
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

  if (index < 0 || mActiveGraph == nullptr)
    return;

  const std::string path = "n" + std::to_string(index) + "/" + parameterId;

  for (const galah::ParameterInfo& info : mParameters)
  {
    if (info.path == path)
    {
      mActiveGraph->SetParameter(info.index, value);
      return;
    }
  }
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

