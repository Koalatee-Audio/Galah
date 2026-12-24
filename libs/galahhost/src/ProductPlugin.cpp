#include "galahhost/ProductPlugin.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

#include "galah/GraphState.h"

#include "galahhost/ProductAssets.h"
#include "galahhost/ProductParameters.h"
#include "galahhost/ProductState.h"
#include "galahhost/ProductStatus.h"
#include "galahhost/StandardRegistry.h"

namespace galah::host
{
namespace
{
constexpr int kMaxBlockSize = 1024;
} // namespace

ProductPlugin::ProductPlugin(const ::iplug::InstanceInfo& info, const ::iplug::Config& config,
                             const char* documentJson)
: ::iplug::Plugin(info, config)
{
  std::string error;

  if (!mRuntime.Load(documentJson, error))
    DBGMSG("Product document: %s\n", error.c_str());

  ApplyDocumentTheme();
  RegisterProductParameters(*this, mRuntime.Document());

#if IPLUG_EDITOR
  mLayoutFunc = [this](::iplug::igraphics::IGraphics* graphics)
  {
    AttachEditor(*graphics);
#if defined(APP_API)
    AttachStatusReadout(*graphics);
#endif
  };
#endif
}

ProcessorRegistry ProductPlugin::MakeRegistry() const
{
  return MakeStandardRegistry();
}

void ProductPlugin::ApplyDocumentTheme()
{
  const iplug::UiTheme& theme = mRuntime.Document().Ui().theme;

  // Theme keeps font pointers, so the names are owned here and outlive it.
  mBodyFont = theme.fontBody;
  mDisplayFont = theme.fontDisplay;
  mTheme = iplug::DefaultDarkTheme();
  iplug::ApplyUiTheme(mTheme, theme);

  if (!mBodyFont.empty())
    mTheme.fontBody = mBodyFont.c_str();

  if (!mDisplayFont.empty())
    mTheme.fontDisplay = mDisplayFont.c_str();
}

#if IPLUG_EDITOR
void ProductPlugin::AttachDocumentUi(::iplug::igraphics::IGraphics& graphics)
{
  // Fonts and images are embedded with the document: load them by name once
  // per editor. A new IGraphics (the window was recreated) reloads them.
  if (mAssetsGraphics != &graphics)
  {
    mBitmaps.clear();

    for (int index = 0; index < assets::kAssetCount; ++index)
    {
      const assets::Asset& asset = assets::kAssets[index];

      if (asset.font)
        graphics.LoadFont(asset.name, const_cast<unsigned char*>(asset.data), asset.size);
      else
        mBitmaps[asset.name] = graphics.LoadBitmap(asset.name, asset.data, asset.size);
    }

    mAssetsGraphics = &graphics;
  }

  ProductUiBinding binding;
  binding.parameterIndex = [this](const std::string& id) { return HostIndex(id); };
  binding.storeIndex = [this](const std::string& id) { return mRuntime.StoreIndex(id); };
  binding.bitmap = [this](const std::string& name)
  {
    const auto it = mBitmaps.find(name);
    return it != mBitmaps.end() ? it->second : ::iplug::igraphics::IBitmap();
  };
  binding.bypassParameter = FootswitchParameter();
  mMeters = AttachProductUi(graphics, Document(), mTheme, binding);
}

void ProductPlugin::UpdateMeters()
{
  galah::RuntimeGraph* graph = mRuntime.Graph();

  if (graph == nullptr || mMeters.empty())
    return;

  for (ProductMeter& meter : mMeters)
  {
    if (meter.control == nullptr)
      continue;

    const double left = meter.left >= 0 ? graph->GetParameter(meter.left) : 0.0;
    const double right = meter.right >= 0 ? graph->GetParameter(meter.right) : left;

    if (std::abs(left - meter.lastLeft) < 1e-4 && std::abs(right - meter.lastRight) < 1e-4)
      continue;

    meter.lastLeft = left;
    meter.lastRight = right;
    meter.control->SetValue(left, 0);
    meter.control->SetValue(right, 1);
    meter.control->SetDirty(false);
  }
}
#endif // IPLUG_EDITOR

int ProductPlugin::HostIndex(const std::string& exposedId) const
{
  const std::vector<ExposedParameter>& exposedParameters = Document().Product().parameters;
  int hostIndex = 0;

  for (const ExposedParameter& parameter : exposedParameters)
  {
    // Output-only parameters (meter levels) are not host parameters.
    if (HasFlag(parameter.flags, ParameterFlags::Output))
      continue;

    if (parameter.id == exposedId)
      return hostIndex;

    ++hostIndex;
  }

  const std::vector<Macro>& macros = Document().Product().macros;

  for (int index = 0; index < static_cast<int>(macros.size()); ++index)
  {
    if (macros[static_cast<std::size_t>(index)].id == exposedId)
      return hostIndex + index;
  }

  return -1;
}

#if IPLUG_DSP
void ProductPlugin::OnReset()
{
  const double sampleRate = GetSampleRate();

  // OnRestoreState can ask for a rebuild before the host configured the
  // sample rate; a later OnReset does it properly then.
  if (sampleRate <= 0.0)
    return;

  std::string error;
  const ProcessorRegistry registry = MakeRegistry();

  if (!mRuntime.Prepare(registry, {sampleRate, kMaxBlockSize}, error))
    DBGMSG("Product runtime: %s\n", error.c_str());

  if (mRuntime.Graph() != nullptr)
  {
    std::string calculationError;

    if (!mCalculations.Prepare(mRuntime.Document().Product(), *mRuntime.Graph(), sampleRate,
                               calculationError))
      DBGMSG("Product calculations: %s\n", calculationError.c_str());
  }

  const int latency = mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0;
  SetLatency(latency);
  // One second of headroom: a rebuild that raises the latency then only moves
  // the dry ring's read offset instead of reallocating under the audio thread.
  const int capacity = std::max({latency, static_cast<int>(sampleRate), 1});
  mDryRing.assign(static_cast<std::size_t>(capacity), 0.0);
  mDryWrite = 0;
  mBypassSmoother.Prepare(static_cast<int>(0.02 * sampleRate));
  mBypassSmoother.Reset(GetParam(FootswitchParameter())->Value());

#if defined(APP_API)
  ResetCpuBlockTiming();
#endif

  // The host may restore parameter values before the graph exists.
  for (int index = 0; index < FootswitchParameter(); ++index)
    mRuntime.SetParameter(index, GetParam(index)->Value());
}

void ProductPlugin::ProcessBlock(::iplug::sample** inputs, ::iplug::sample** outputs, int nFrames)
{
#if defined(APP_API)
  const std::chrono::steady_clock::time_point blockStart = std::chrono::steady_clock::now();
#endif

  const int numOut = NOutChansConnected();
  const bool hasInput = NInChansConnected() > 0;

  if (static_cast<int>(mInputScratch.size()) < kMaxBlockSize)
  {
    mInputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    mOutputScratch.assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
  }

  galah::RuntimeGraph* graph = mRuntime.BeginBlock();
  mBypassSmoother.SetTarget(GetParam(FootswitchParameter())->Value());

  // Derived values (a tempo-synced delay time) follow the host tempo; the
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

    // Bypass: mix the dry signal in, delayed by the graph's latency so it
    // stays aligned with the wet path. The ring always advances, bypassed or
    // not.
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
          static_cast<::iplug::sample>(mOutputScratch[static_cast<std::size_t>(frame)]);
    }

    offset += chunk;
  }

#if defined(APP_API)
  RecordCpuBlock(blockStart);
#endif
}
#endif // IPLUG_DSP

void ProductPlugin::OnIdle()
{
  // A RequiresPrepare parameter changed (host automation, macro or a
  // tempo-synced calculation): rebuild off the audio thread and hand the new
  // graph over. The timer that drives this runs without an editor too.
  if (mRuntime.RebuildRequested() && GetSampleRate() > 0.0)
  {
    std::string error;

    if (!mRuntime.Rebuild(MakeRegistry(), {GetSampleRate(), kMaxBlockSize}, error))
      DBGMSG("Product rebuild: %s\n", error.c_str());

    SetLatency(mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0);
  }

#if IPLUG_EDITOR
  UpdateMeters();
#endif

#if defined(APP_API) && IPLUG_EDITOR
  UpdateStatusReadout();
#endif

  mRuntime.Collect();
}

void ProductPlugin::OnParamChange(int paramIdx)
{
  // The footswitch is read per block for the smoothed mix, not written to the
  // graph.
  if (paramIdx == FootswitchParameter())
    return;

  mRuntime.SetParameter(paramIdx, GetParam(paramIdx)->Value());
}

bool ProductPlugin::SerializeState(::iplug::IByteChunk& chunk) const
{
  // The edited graph chunk, then every host parameter value; the blob carries
  // its own version so an old chunk is rejected as a whole.
  ProductState state;
  state.graph = galah::SaveGraphState(mRuntime.Document().Description());
  state.parameters.reserve(static_cast<std::size_t>(NParams()));

  for (int index = 0; index < NParams(); ++index)
    state.parameters.push_back(GetParam(index)->Value());

  const std::vector<unsigned char> blob = SaveProductState(state);
  const int size = static_cast<int>(blob.size());
  return chunk.Put(&size) > 0 && chunk.PutBytes(blob.data(), size) > 0;
}

int ProductPlugin::UnserializeState(const ::iplug::IByteChunk& chunk, int startPos)
{
  int size = 0;
  int position = chunk.Get(&size, startPos);

  if (position < 0 || size <= 0)
    return -1;

  std::vector<unsigned char> blob(static_cast<std::size_t>(size));
  position = chunk.GetBytes(blob.data(), size, position);

  if (position < 0)
    return -1;

  ProductState state;
  ProductStateError stateError;

  if (!LoadProductState(blob, state, stateError))
  {
    DBGMSG("Product state: %s\n", stateError.message.c_str());
    return -1;
  }

  galah::GraphDesc graph;
  galah::GraphStateError graphError;

  if (!galah::LoadGraphState(state.graph, graph, graphError))
  {
    DBGMSG("Product state: %s\n", graphError.message.c_str());
    return -1;
  }

  mRuntime.RestoreGraph(std::move(graph));

  // Same sequence as iPlug's own UnserializeParams: set every value under the
  // params mutex, then one reset so the UI and the graph follow.
  ENTER_PARAMS_MUTEX

  for (int index = 0;
       index < NParams() && index < static_cast<int>(state.parameters.size()); ++index)
    GetParam(index)->Set(state.parameters[static_cast<std::size_t>(index)]);

  OnParamReset(::iplug::kPresetRecall);
  LEAVE_PARAMS_MUTEX

  return position;
}

void ProductPlugin::OnRestoreState()
{
  ::iplug::Plugin::OnRestoreState();
#if IPLUG_DSP
  // The restored document may differ from the one running: rebuild it.
  OnReset();
#endif
}

#if defined(APP_API)
void ProductPlugin::RecordCpuBlock(std::chrono::steady_clock::time_point blockStart){
  const std::chrono::steady_clock::time_point blockEnd = std::chrono::steady_clock::now();

  // The wall time between block starts is the audio callback period, so the
  // ratio is the share of callback time spent in this product's DSP. Host
  // pauses produce enormous gaps: ignore those instead of diluting the reading
  // with time in which the audio thread did no work.
  const double gapSeconds = std::chrono::duration<double>(blockStart - mCpuLastBlockStart).count();
  const double processSeconds = std::chrono::duration<double>(blockEnd - blockStart).count();

  if (mCpuTimingStarted && gapSeconds > 0.0 && gapSeconds < 1.0)
  {
    mCpuElapsedSeconds += gapSeconds;
    mCpuProcessSeconds += std::clamp(processSeconds, 0.0, gapSeconds);
  }
  else if (gapSeconds >= 1.0)
  {
    mCpuProcessSeconds = 0.0;
    mCpuElapsedSeconds = 0.0;
  }

  mCpuLastBlockStart = blockStart;
  mCpuTimingStarted = true;

  // Four updates a second keeps the display readable.
  if (mCpuElapsedSeconds >= 0.25)
  {
    mCpuLoadPercent.store(std::clamp(100.0 * mCpuProcessSeconds / mCpuElapsedSeconds, 0.0, 100.0),
                          std::memory_order_release);
    mCpuProcessSeconds = 0.0;
    mCpuElapsedSeconds = 0.0;
  }
}

void ProductPlugin::ResetCpuBlockTiming()
{
  mCpuProcessSeconds = 0.0;
  mCpuElapsedSeconds = 0.0;
  mCpuTimingStarted = false;
  mCpuLoadPercent.store(0.0, std::memory_order_release);
}

#if IPLUG_EDITOR
void ProductPlugin::AttachStatusReadout(::iplug::igraphics::IGraphics& graphics)
{
  const ::iplug::igraphics::IRECT bounds = graphics.GetBounds();
  const ::iplug::igraphics::IRECT statusRect(bounds.L + 10.f, bounds.B - 28.f, bounds.R - 10.f,
                                             bounds.B - 6.f);
  auto* status = new ProductStatusControl(statusRect, mTheme);
  status->SetTooltip("The processor icon is this product's share of audio-callback time; the "
                     "timer is graph latency plus the device buffer round trip.");
  graphics.AttachControl(status, kStatusReadoutTag);
}

void ProductPlugin::UpdateStatusReadout()
{
  ::iplug::igraphics::IGraphics* ui = GetUI();

  if (ui == nullptr)
    return;

  const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();

  if (now - mLastStatusUpdate < std::chrono::milliseconds(250))
    return;

  mLastStatusUpdate = now;

  const double sampleRate = GetSampleRate();
  const double graphMs =
    (sampleRate > 0.0 && mRuntime.Graph() != nullptr)
      ? 1000.0 * static_cast<double>(mRuntime.Graph()->LatencySamples()) / sampleRate
      : 0.0;
  // One buffer in, one out: the device round trip is about two buffers.
  const double deviceMs =
    sampleRate > 0.0 ? 2000.0 * static_cast<double>(GetBlockSize()) / sampleRate : 0.0;

  if (auto* status =
        dynamic_cast<ProductStatusControl*>(ui->GetControlWithTag(kStatusReadoutTag)))
    status->SetStatus(mCpuLoadPercent.load(std::memory_order_acquire), graphMs + deviceMs);
}
#endif // IPLUG_EDITOR
#endif // APP_API
} // namespace galah::host
