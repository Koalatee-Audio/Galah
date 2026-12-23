#include "BinChicken.h"

#include <algorithm>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/GraphJson.h"

#include "galahiplug/IconButtonControl.h"
#include "galahiplug/Icons.h"
#include "galahost/ProductEditor.h"
#include "galahost/StandardRegistry.h"

#include "config.h"
#include "resources/resource.h"

#ifdef OS_WIN
#include <windows.h>
#endif

// Embedded by galah_add_product() from BinChicken.galahlab.json.
extern const char* const kProductDocumentJson;

namespace
{
constexpr int kMaxBlockSize = 1024;
// Bump with a migration when the state layout changes.
constexpr int kStateVersion = 1;

/** The product document: it defines the parameters, graph and UI. */
const std::string& ProductJson()
{
  static const std::string json = kProductDocumentJson;
  return json;
}

const galah::iplug::GraphDocument& ProductDocument()
{
  static const galah::iplug::GraphDocument document = []
  {
    galah::iplug::GraphDocument value;
    std::string error;

    if (!value.LoadDocumentJson(ProductJson(), error))
      DBGMSG("Bin Chicken document: %s\n", error.c_str());

    return value;
  }();

  return document;
}

/** Host parameter index of an exposed parameter or macro id (document order:
 *  parameters first, then macros). */
int HostIndex(const std::string& exposedId)
{
  const std::vector<galah::ExposedParameter>& parameters =
    ProductDocument().Product().parameters;

  for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
  {
    if (parameters[static_cast<std::size_t>(index)].id == exposedId)
      return index;
  }

  const std::vector<galah::Macro>& macros = ProductDocument().Product().macros;

  for (int index = 0; index < static_cast<int>(macros.size()); ++index)
  {
    if (macros[static_cast<std::size_t>(index)].id == exposedId)
      return static_cast<int>(parameters.size()) + index;
  }

  return -1;
}
} // namespace

BinChicken::BinChicken(const InstanceInfo& info)
: Plugin(info,
         MakeConfig(static_cast<int>(ProductDocument().Product().parameters.size()) +
                      static_cast<int>(ProductDocument().Product().macros.size()) + 1,
                    kNumPresets))
{
  const int exposed = static_cast<int>(ProductDocument().Product().parameters.size());
  const int macros = static_cast<int>(ProductDocument().Product().macros.size());

  for (int index = 0; index < exposed; ++index)
  {
    const galah::ExposedParameter& parameter =
      ProductDocument().Product().parameters[static_cast<std::size_t>(index)];
    GetParam(index)->InitDouble(parameter.name.c_str(), parameter.defaultValue,
                                parameter.minValue, parameter.maxValue, 0.01,
                                parameter.unit.c_str());
  }

  // Macros follow the exposed parameters, then the footswitch's bypass.
  for (int index = 0; index < macros; ++index)
  {
    const galah::Macro& macro = ProductDocument().Product().macros[static_cast<std::size_t>(index)];
    const double step = std::max((macro.maxValue - macro.minValue) / 1000.0, 1e-6);
    GetParam(exposed + index)->InitDouble(macro.name.c_str(), macro.defaultValue, macro.minValue,
                                         macro.maxValue, step, "");
  }

  GetParam(exposed + macros)->InitBool("Bypass", false);

  std::string error;

  if (!mRuntime.Load(ProductJson(), error))
    DBGMSG("Bin Chicken document: %s\n", error.c_str());

  mTheme = galah::iplug::DefaultDarkTheme();
  mTheme.fontBody = "Roboto-Regular";
  mTheme.fontDisplay = "SpaceGrotesk-Medium";

#if IPLUG_EDITOR
  mMakeGraphicsFunc = [&]()
  {
    return MakeGraphics(*this, PLUG_WIDTH, PLUG_HEIGHT, PLUG_FPS,
                        GetScaleForScreen(PLUG_WIDTH, PLUG_HEIGHT));
  };

  mLayoutFunc = [this](IGraphics* pGraphics)
  {
    pGraphics->AttachPanelBackground(mTheme.background);
    pGraphics->LoadFont("Roboto-Regular", ROBOTO_FN);
    pGraphics->LoadFont("SpaceGrotesk-Medium", SPACEGROTESK_FN);
    pGraphics->LoadFont(galah::iplug::kRemixIconFont, REMIXICON_FN);

    galah::host::AttachProductUi(*pGraphics, mRuntime.Document(), mTheme,
                                 [](const std::string& id) { return HostIndex(id); },
                                 NParams() - 1);

    // Audio device settings belong to the app, not the product document.
    const IRECT bounds = pGraphics->GetBounds();
    const IRECT settingsRect(bounds.R - 40.f, bounds.T + 10.f, bounds.R - 10.f,
                             bounds.T + 40.f);
    const IText iconText =
      IText(mTheme.textNormal, EAlign::Center, mTheme.dimText)
        .WithFont(galah::iplug::kRemixIconFont);
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      settingsRect,
      [](IControl* pControl)
      {
#ifdef OS_WIN
        if (HWND window = GetAncestor(static_cast<HWND>(pControl->GetUI()->GetWindow()), GA_ROOT))
          SendMessage(window, WM_COMMAND, MAKEWPARAM(ID_PREFERENCES, 0), 0);
#endif
      },
      galah::iplug::kIconRiSettings3Line, iconText, mTheme.text));
  };
#endif
}

#if IPLUG_DSP
void BinChicken::OnReset()
{
  const double sampleRate = GetSampleRate();

  // OnRestoreState can ask for a rebuild before the host configured the
  // sample rate; a later OnReset does it properly then.
  if (sampleRate <= 0.0)
    return;

  std::string error;

  if (!mRuntime.Prepare(galah::host::MakeStandardRegistry(), {sampleRate, kMaxBlockSize},
                        error))
    DBGMSG("Bin Chicken runtime: %s\n", error.c_str());

  if (mRuntime.Graph() != nullptr)
  {
    std::string calculationError;

    if (!mCalculations.Prepare(mRuntime.Document().Product(), *mRuntime.Graph(), sampleRate,
                               calculationError))
      DBGMSG("Bin Chicken calculations: %s\n", calculationError.c_str());
  }

  const int latency = mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0;
  SetLatency(latency);
  // One second of headroom: a rebuild that raises the latency then only moves
  // the dry ring's read offset instead of reallocating under the audio thread.
  const int capacity = std::max({latency, static_cast<int>(sampleRate), 1});
  mDryRing.assign(static_cast<std::size_t>(capacity), 0.0);
  mDryWrite = 0;
  mBypassSmoother.Prepare(static_cast<int>(0.02 * sampleRate));
  mBypassSmoother.Reset(GetParam(NParams() - 1)->Value());

  // The host may restore parameter values before the graph exists.
  for (int index = 0; index < NParams() - 1; ++index)
    mRuntime.SetParameter(index, GetParam(index)->Value());
}

void BinChicken::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int numOut = NOutChansConnected();
  const bool hasInput = NInChansConnected() > 0;

  if (static_cast<int>(mInputScratch.size()) < kMaxBlockSize)
  {
    mInputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    mOutputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
  }

  galah::RuntimeGraph* graph = mRuntime.BeginBlock();
  mBypassSmoother.SetTarget(GetParam(NParams() - 1)->Value());

  // Derived values (the fat slapback's time) follow the host tempo; the
  // evaluator was prepared off the audio thread and only does arithmetic. A
  // changed RequiresPrepare target asks the main thread for a rebuild.
  if (graph != nullptr && mCalculations.Process(*graph, GetTempo()))
    mRuntime.RequestRebuild();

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

    // Bypass: mix the dry signal in, delayed by the graph's latency so it stays
    // aligned with the wet path. The ring always advances, bypassed or not.
    const int capacity = static_cast<int>(mDryRing.size());
    const int latency = graph != nullptr ? graph->LatencySamples() : 0;
    // A rebuild can raise the latency past the ring's headroom; the dry path
    // is then short (no crash, no reallocation on the audio thread).
    const int dryOffset = capacity > 0 ? std::min(latency, capacity - 1) : 0;

    for (int frame = 0; frame < chunk; ++frame)
    {
      const std::size_t index = static_cast<std::size_t>(frame);
      const double input = mInputScratch[index];
      double dry = input;

      if (capacity > 0)
      {
        mDryRing[static_cast<std::size_t>(mDryWrite)] = input;
        mDryWrite = (mDryWrite + 1) % capacity;
        const int read = (mDryWrite - 1 - dryOffset + capacity) % capacity;
        dry = mDryRing[static_cast<std::size_t>(read)];
      }

      const double bypass = mBypassSmoother.Next();
      mOutputScratch[index] = mOutputScratch[index] * (1.0 - bypass) + dry * bypass;
    }

    // A guitar pedal is mono: the first input drives every output channel.
    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
        outputs[channel][offset + frame] =
          static_cast<sample>(mOutputScratch[static_cast<std::size_t>(frame)]);
    }

    offset += chunk;
  }
}
#endif

void BinChicken::OnIdle()
{
  // A RequiresPrepare parameter changed (host automation, macro or a
  // tempo-synced calculation): rebuild off the audio thread and hand the new
  // graph over. The timer that drives this runs without an editor too.
  if (mRuntime.RebuildRequested() && GetSampleRate() > 0.0)
  {
    std::string error;

    if (!mRuntime.Rebuild(galah::host::MakeStandardRegistry(), {GetSampleRate(), kMaxBlockSize},
                          error))
      DBGMSG("Bin Chicken rebuild: %s\n", error.c_str());

    SetLatency(mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0);
  }

  mRuntime.Collect();
}

void BinChicken::OnParamChange(int paramIdx)
{
  // The bypass is read per block for the smoothed mix, not written to the graph.
  if (paramIdx == NParams() - 1)
    return;

  mRuntime.SetParameter(paramIdx, GetParam(paramIdx)->Value());
}

bool BinChicken::SerializeState(IByteChunk& chunk) const
{
  chunk.Put(&kStateVersion);

  // The edited graph, then every host parameter value.
  const std::string graph = galah::SaveGraphJson(mRuntime.Document().Description());
  chunk.PutStr(graph.c_str());
  return SerializeParams(chunk);
}

int BinChicken::UnserializeState(const IByteChunk& chunk, int startPos)
{
  int version = 0;
  int position = chunk.Get(&version, startPos);

  // An unknown version is rejected as a whole: its layout is not known.
  if (position < 0 || version != kStateVersion)
    return -1;

  WDL_String graph;
  position = chunk.GetStr(graph, position);

  if (position < 0)
    return -1;

  std::string error;

  if (!mRuntime.RestoreGraph(graph.Get(), error))
    DBGMSG("Bin Chicken state: %s\n", error.c_str());

  return UnserializeParams(chunk, position);
}

void BinChicken::OnRestoreState()
{
  Plugin::OnRestoreState();
#if IPLUG_DSP
  // The restored document may differ from the one running: rebuild it.
  OnReset();
#endif
}
