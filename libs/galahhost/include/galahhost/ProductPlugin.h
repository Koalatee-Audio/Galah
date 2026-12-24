#pragma once

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/Product.h"
#include "galah/ProcessorRegistry.h"
#include "galah/Smoothing.h"

#include "galahiplug/Modal.h"
#include "galahiplug/Theme.h"

#include "galahhost/ProductEditor.h"
#include "galahhost/ProductRuntime.h"
#include "galahhost/ProductState.h"

namespace galah::iplug
{
class PresetDropdownControl;
class PresetMenuModal;
} // namespace galah::iplug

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

#if defined(APP_API)
  /** Opens the standalone app's audio/MIDI preferences; a product implements
   *  this with its own ID_PREFERENCES resource id. */
  virtual void OpenSettings() {}
#endif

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

  /** Attaches the fixed product chrome over the document UI: the header with
   *  the preset dropdown and, in the standalone app, the footer with the
   *  status readout and the settings button. */
  void AttachChrome(::iplug::igraphics::IGraphics& graphics);

  /** Captures the document graph plus every host parameter value: the shape
   *  both the host state and a saved preset use. */
  ProductState CaptureState() const;

  /** Restores a product state into the runtime and host parameters. The
   *  caller re-prepares the graph afterwards (OnRestoreState()). */
  bool ApplyProductState(const ProductState& state);

  /** Rebuilds the browser's list from the user preset folder. */
  void RefreshPresetMenu();

  /** Opens the searchable preset browser under the header dropdown. */
  void OpenPresetMenu();

  /** Loads Default or a user preset and refreshes the dropdown. */
  void LoadPreset(const std::string& name);

  /** Saves the current state as a user preset; false on an invalid name or an
   *  I/O failure. */
  bool SavePreset(const std::string& name);

  /** Deletes a user preset; the loaded preset falls back to Default. */
  void DeletePreset(const std::string& name);

  /** Updates the header dropdown's text from mCurrentPresetName. */
  void RefreshPresetDisplay();

#if defined(APP_API)
  /** Accumulates the block's processing time into the published DSP load. */
  void RecordCpuBlock(std::chrono::steady_clock::time_point blockStart);

  /** Forgets block timings after an audio reset so stale gaps do not skew the
   *  reading. */
  void ResetCpuBlockTiming();

#if IPLUG_EDITOR
  /** Refreshes the footer readout from OnIdle, throttled to a readable rate. */
  void UpdateStatusReadout();
#endif
#endif

  ProductRuntime mRuntime;
  // The preset browser: the Default preset is the document's defaults; user
  // presets are files in mPresetDirectory. The graph state and preset share
  // the ProductState shape.
  std::filesystem::path mPresetDirectory;
  std::string mCurrentPresetName = "Default";
  ProductState mDefaultState;
  galah::iplug::PresetDropdownControl* mPresetDropdown = nullptr;
  galah::iplug::PresetMenuModal* mPresetModal = nullptr;
  galah::iplug::ModalStack mPresetModalStack;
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
