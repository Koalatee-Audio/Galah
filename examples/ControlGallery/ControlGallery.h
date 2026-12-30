#pragma once

#include <memory>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galahiplug/Controls.h"
#include "galahiplug/GraphDocument.h"
#include "galahiplug/NodeCatalog.h"

const int kNumPresets = 1;

namespace galah::iplug
{
class InfoModal;
class PresetDropdownControl;
class PresetMenuModal;
class ThemeModal;
}

enum EParams
{
  kKnobGain = 0,
  kKnobMix,
  kKnobTone,
  kKnobFill,
  kSliderGain,
  kSliderBipolar,
  kSliderVertical,
  kSliderBipolarVertical,
  kSliderDisabled,
  kFootswitch,
  kChoice,
  kKnobStepped,
  kNumParams
};

using namespace iplug;
using namespace igraphics;

/**
 * Control gallery: a component showcase for galahiplug in the spirit of a UI
 * framework's storybook. Every reusable control is attached once with a
 * caption, so the kit can be inspected visually and grows together with its
 * demo.
 */
class ControlGallery final : public Plugin
{
public:
  ControlGallery(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
#endif

  void OnIdle() override;

private:
  void Layout(IGraphics* pGraphics);

  galah::iplug::Theme mTheme;
  galah::iplug::GraphDocument mDemoDocument;
  std::unique_ptr<galah::iplug::NodeCatalog> mDemoCatalog;
  galah::iplug::ModalStack mModalStack;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::ModalPopupControl* mModal = nullptr;
  galah::iplug::ConfirmModal* mConfirm = nullptr;
  // Owned by IGraphics; recreated on every layout.
  galah::iplug::InfoModal* mInfo = nullptr;
  galah::iplug::ThemeModal* mThemeModal = nullptr;
  galah::iplug::UiTheme mThemeTarget;
  std::vector<galah::iplug::GainMeterControl*> mMeters;
  galah::iplug::TunerControl* mTuner = nullptr;
  galah::iplug::PresetDropdownControl* mPresetDropdown = nullptr;
  galah::iplug::PresetMenuModal* mPresetModal = nullptr;
  // Drives the meter and tuner demos; there is no audio in the gallery.
  double mPhase = 0.0;
  // The header toggle rebuilds the layout from OnIdle, not mid-callback.
  bool mThemeDirty = false;
};
