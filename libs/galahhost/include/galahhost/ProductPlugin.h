#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/AudioBlock.h"
#include "galah/Product.h"
#include "galah/ProcessorRegistry.h"

#include "galahiplug/Modal.h"
#include "galahiplug/Theme.h"
#include "galahiplug/UiElementFactory.h"

#include "galahhost/ProductEditor.h"
#include "galahhost/ProductRuntime.h"
#include "galahhost/ProductState.h"
#include "galahhost/TapTempo.h"

namespace galah::iplug
{
class ConfirmModal;
class IconButtonControl;
class IconToggleControl;
class PresetDropdownControl;
class PresetMenuModal;
} // namespace galah::iplug

namespace galah::host
{
/**
 * The generic product plugin: its host parameters, graph, state and rebuild
 * loop all come from the product's studio archive. A product derives from it,
 * passes the embedded archive and its iPlug config, and supplies its editor
 * skin - nothing else.
 *
 * The product graph is the whole audio path, including any on/off (bypass)
 * branch: there is no implicit footswitch or bypass parameter. A UI footswitch
 * element binds to an exposed parameter like every other element.
 */
class ProductPlugin : public ::iplug::Plugin
{
public:
  /** Loads the embedded `.galahstudio.zip` archive. */
  ProductPlugin(const ::iplug::InstanceInfo& info, const ::iplug::Config& config,
                const unsigned char* archiveData, int archiveSize);

#if IPLUG_DSP
  void ProcessBlock(::iplug::sample** inputs, ::iplug::sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnIdle() override;
  void OnParamChange(int paramIdx) override;

  bool SerializeState(::iplug::IByteChunk& chunk) const override;
  int UnserializeState(const ::iplug::IByteChunk& chunk, int startPos) override;
  void OnRestoreState() override;

  /** Host parameter index of an exposed parameter id (document order), or -1. */
  int HostIndex(const std::string& exposedId) const;

  /** Highest channel count the host wrapper feeds and writes. */
  static constexpr int kMaxHostChannels = 2;

protected:
  /** The processors the product's graph can use; a product that links
   *  galahnam registers its NAM/IR nodes on top. */
  virtual ProcessorRegistry MakeRegistry() const;

  /** Runs a named UI action (a `button` element's action); a product
   *  overrides this to handle its own actions. Built-in actions (for example
   *  `tap-tempo`) are handled before the product override sees them. */
  virtual void OnUiAction(const std::string& /*action*/) {}

#if defined(APP_API)
  /** Opens the standalone app's audio/MIDI preferences. The default posts the
   *  standard iPlug ID_PREFERENCES command; a product with custom resources can
   *  override it. */
  virtual void OpenSettings();

  /** Flips the standalone input between both host channels and channel 1 only,
   *  saves the preference and updates the footer button. */
  void ToggleInputStereo();
#endif

  /** Owned theme value: controls keep a reference to it for their lifetime.
   *  A product customizes it in its constructor and uses it in AttachEditor. */
  galah::iplug::Theme mTheme = iplug::DefaultDarkTheme();

#if IPLUG_EDITOR
  /** Adds the product's editor: theme, fonts and the controls the document
   *  does not describe. */
  virtual void AttachEditor(::iplug::igraphics::IGraphics& graphics) = 0;

  /** Loads the embedded fonts and images and attaches the document's UI,
   *  keeping the meters and bound controls for OnIdle. A product calls it from
   *  AttachEditor. */
  void AttachDocumentUi(::iplug::igraphics::IGraphics& graphics);
#endif

private:
  /** Input channel layout the host (or the standalone input mode) supplies to
   *  the graph. */
  galah::ChannelLayout HostInputLayout() const;

  /** Handles a built-in product UI action; returns true when consumed. */
  bool HandleBuiltInUiAction(const std::string& action);

  /** Effective tempo for ProcessContext: host tempo when the host supplies one,
   *  otherwise the standalone/tapped tempo. */
  double CurrentTempo() const;

  /** Registers host parameters and finishes shared plugin setup after the
   *  project has been loaded. */
  void FinishConstruction();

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

#if IPLUG_DSP
  /** (Re)builds the per-port AudioBlock views over the host scratch buffers
   *  for the current graph. Off the audio thread. */
  void PrepareHostBuffers(const galah::RuntimeGraph* graph);

  /** Runs one graph chunk through the host scratch buffers (mono or stereo). */
  void ProcessGraphChunk(galah::RuntimeGraph* graph, int frames);

  static constexpr int kMaxBlockFrames = 1024;
  double mInputScratch[kMaxHostChannels][kMaxBlockFrames] = {};
  double mOutputScratch[kMaxHostChannels][kMaxBlockFrames] = {};
  std::vector<std::array<galah::Sample*, kMaxHostChannels>> mInputBlockChannels;
  std::vector<std::array<galah::Sample*, kMaxHostChannels>> mOutputBlockChannels;
  std::vector<galah::AudioBlock> mInputBlocks;
  std::vector<galah::AudioBlock> mOutputBlocks;
#endif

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

#if IPLUG_EDITOR
  /** Refreshes the disabled state of controls bound to now-inactive
   *  parameters. */
  void ApplyUiActiveStates();

  /** Opens the file dialog for an exposed file and applies the selection. */
  void ChooseExposedFile(const std::string& exposedId);

  /** Refreshes the displayed filenames of attached file selectors. */
  void RefreshFileSelectors();
#endif

  /** Rebuilds and publishes the graph when a RequiresPrepare or file change
   *  has requested it. Main thread only. */
  void ApplyPendingRebuild();

  /** Syncs exposed host parameters and controls after a calibration run. */
  void ApplyCalibrationOutcome(const ProductRuntime::CalibrationOutcome& outcome);

  ProductRuntime mRuntime;
  // The preset browser: the Default preset is the document's defaults; user
  // presets are files in mPresetDirectory. The graph state and preset share
  // the ProductState shape.
  std::filesystem::path mPresetDirectory;
  std::string mCurrentPresetName = "Default";
  ProductState mDefaultState;
  galah::iplug::PresetDropdownControl* mPresetDropdown = nullptr;
  galah::iplug::PresetMenuModal* mPresetModal = nullptr;
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  galah::iplug::ModalStack mPresetModalStack;
  // Embedded UI assets: bitmaps by asset name, and the meters fed from the
  // graph store in OnIdle. mAssetsGraphics remembers which editor loaded them.
  std::map<std::string, ::iplug::igraphics::IBitmap> mBitmaps;
  ::iplug::igraphics::IGraphics* mAssetsGraphics = nullptr;
  std::vector<ProductMeter> mMeters;
  std::vector<ProductTuner> mTuners;
  void UpdateMeters();
#if IPLUG_EDITOR
  // Every control the document UI attached, so bound controls can be
  // disabled while their parameter is inactive.
  std::vector<galah::iplug::AttachedUiElement> mAttachedUi;
  bool mRefreshUiActive = true;
  void RefreshInputButton();
  galah::iplug::IconToggleControl* mInputButton = nullptr;
  // Fit/scale layout for the current editor bounds: the designed product
  // canvas maps into mProductFrame, with theme metrics scaled by
  // mProductScale. Controls keep references to mScaledTheme for their
  // lifetime; it is rebuilt with the layout.
  galah::iplug::Theme mScaledTheme;
  ::iplug::igraphics::IRECT mProductFrame;
  float mProductScale = 1.f;
#endif
  // Standalone input mode: true feeds both host input channels, false feeds
  // channel 1 only (duplicated for a stereo graph). Persisted per product.
  std::atomic<bool> mInputStereo{true};
  // Standalone/tapped tempo used when the host supplies no valid tempo.
  TapTempo mTapTempo;
  // Owned font names: Theme keeps pointers and the document supplies strings.
  std::string mBodyFont;
  std::string mDisplayFont;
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
