#pragma once

#include <atomic>
#include <chrono>
#include <map>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/Product.h"
#include "galah/ProcessorRegistry.h"
#include "galah/Smoothing.h"

#include "galahiplug/Theme.h"

#include "galahhost/ProductEditor.h"
#include "galahhost/ProductRuntime.h"

namespace galah::host
{
/**
 * The generic product plugin: its host parameters, graph, calculations,
 * bypass, state and rebuild loop all come from the product document. A
 * product derives from it, passes the document and its iPlug config, and
 * supplies its editor skin - nothing else.
 */
class ProductPlugin : public ::iplug::Plugin
{
public:
  ProductPlugin(const ::iplug::InstanceInfo& info, const ::iplug::Config& config,
                const char* documentJson);

#if IPLUG_DSP
  void ProcessBlock(::iplug::sample** inputs, ::iplug::sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnIdle() override;
  void OnParamChange(int paramIdx) override;

  bool SerializeState(::iplug::IByteChunk& chunk) const override;
  int UnserializeState(const ::iplug::IByteChunk& chunk, int startPos) override;
  void OnRestoreState() override;

  /** Host parameter index of an exposed parameter or macro id (document
   *  order: parameters first, then macros), or -1. */
  int HostIndex(const std::string& exposedId) const;

  /** The product document the runtime runs. */
  const iplug::GraphDocument& Document() const { return mRuntime.Document(); }

  /** Host parameter index of the footswitch (always the last parameter). */
  int FootswitchParameter() const { return NParams() - 1; }

protected:
  /** The processors the product's graph can use; a product that links
   *  galahnam registers its NAM/IR nodes on top. */
  virtual ProcessorRegistry MakeRegistry() const;

  /** Owned theme value: controls keep a reference to it for their lifetime.
   *  A product customizes it in its constructor and uses it in AttachEditor. */
  galah::iplug::Theme mTheme = iplug::DefaultDarkTheme();

#if IPLUG_EDITOR
  /** Adds the product's editor: theme, fonts and the controls the document
   *  does not describe. */
  virtual void AttachEditor(::iplug::igraphics::IGraphics& graphics) = 0;

  /** Loads the embedded fonts and images and attaches the document's UI,
   *  keeping the meters for OnIdle. A product calls it from AttachEditor. */
  void AttachDocumentUi(::iplug::igraphics::IGraphics& graphics);
#endif

private:
  /** Builds mTheme from the document's skin choices (mode and fonts). */
  void ApplyDocumentTheme();

#if defined(APP_API)
  /** Accumulates the block's processing time into the published DSP load. */
  void RecordCpuBlock(std::chrono::steady_clock::time_point blockStart);

  /** Forgets block timings after an audio reset so stale gaps do not skew the
   *  reading. */
  void ResetCpuBlockTiming();

#if IPLUG_EDITOR
  /** Attaches the footer CPU/latency readout (standalone only: a plugin's host
   *  reports those). */
  void AttachStatusReadout(::iplug::igraphics::IGraphics& graphics);

  /** Refreshes the footer readout from OnIdle, throttled to a readable rate. */
  void UpdateStatusReadout();
#endif
#endif

  ProductRuntime mRuntime;
  // Embedded UI assets: bitmaps by asset name, and the meters fed from the
  // graph store in OnIdle. mAssetsGraphics remembers which editor loaded them.
  std::map<std::string, ::iplug::igraphics::IBitmap> mBitmaps;
  ::iplug::igraphics::IGraphics* mAssetsGraphics = nullptr;
  std::vector<ProductMeter> mMeters;
  void UpdateMeters();
  // Owned font names: Theme keeps pointers and the document supplies strings.
  std::string mBodyFont;
  std::string mDisplayFont;
  // Tempo-synced targets, resolved in OnReset and written per block.
  CalculationRuntime mCalculations;
  // iPlug's sample type depends on the format, while galah::Sample is double.
  std::vector<double> mInputScratch;
  std::vector<double> mOutputScratch;
  // Bypass: the dry path is delayed by the graph's latency so switching does
  // not comb against the wet path; the mix is smoothed. The ring is sized for
  // the latency at reset (plus headroom): a rebuild only moves the read offset.
  std::vector<double> mDryRing;
  int mDryWrite = 0;
  LinearSmoother mBypassSmoother;
#if defined(APP_API)
  // Standalone DSP load: processing seconds over callback seconds, published
  // about four times a second for the footer.
  std::chrono::steady_clock::time_point mCpuLastBlockStart{};
  std::chrono::steady_clock::time_point mLastStatusUpdate{};
  double mCpuProcessSeconds = 0.0;
  double mCpuElapsedSeconds = 0.0;
  bool mCpuTimingStarted = false;
  std::atomic<double> mCpuLoadPercent{0.0};
#endif
};
} // namespace galah::host
