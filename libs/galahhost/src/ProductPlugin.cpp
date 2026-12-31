#include "galahhost/ProductPlugin.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <string_view>
#include <utility>

#include "galah/GraphState.h"

#include "IGraphicsConstants.h"

#include "galahiplug/ChromeControls.h"
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/FileSelectorControl.h"
#include "galahiplug/IconButtonControl.h"
#include "galahiplug/Icons.h"
#include "galahiplug/PresetControls.h"
#include "galahiplug/ProductChrome.h"
#include "galahiplug/ToggleControls.h"
#include "galahiplug/WindowChrome.h"

#include "galahhost/ProductParameters.h"
#include "galahhost/ProductPresets.h"
#include "galahhost/ProductSettings.h"
#include "galahhost/ProductState.h"
#include "galahhost/ProductStatus.h"
#include "galahhost/StandardRegistry.h"

#ifdef OS_WIN
#include <windows.h>
#endif

namespace galah::host
{
namespace
{
std::string Lowercase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

  return text;
}

std::string Trimmed(const std::string& text)
{
  std::size_t start = 0;
  std::size_t end = text.size();

  while (start < end && std::isspace(static_cast<unsigned char>(text[start])) != 0)
    ++start;

  while (end > start && std::isspace(static_cast<unsigned char>(text[end - 1])) != 0)
    --end;

  return text.substr(start, end - start);
}

/** Theme metrics scaled for a fitted product layout; colors and fonts stay. */
galah::iplug::Theme ScaledTheme(const galah::iplug::Theme& base, float scale)
{
  galah::iplug::Theme scaled = base;
  scaled.textSmall = base.textSmall * scale;
  scaled.textNormal = base.textNormal * scale;
  scaled.textLarge = base.textLarge * scale;
  scaled.textTitle = base.textTitle * scale;
  scaled.padding = base.padding * scale;
  scaled.chrome.headerHeight = base.chrome.headerHeight * scale;
  scaled.chrome.footerHeight = base.chrome.footerHeight * scale;
  scaled.chrome.dropdownHeight = base.chrome.dropdownHeight * scale;
  scaled.chrome.dropdownMaxWidth = base.chrome.dropdownMaxWidth * scale;
  scaled.chrome.sideMargin = base.chrome.sideMargin * scale;
  scaled.chrome.settingsButtonSize = base.chrome.settingsButtonSize * scale;
  scaled.chrome.settingsButtonInset = base.chrome.settingsButtonInset * scale;
  scaled.chrome.menuMaxWidth = base.chrome.menuMaxWidth * scale;
  scaled.chrome.menuMaxHeight = base.chrome.menuMaxHeight * scale;
  return scaled;
}

struct ProductFit
{
  ::iplug::igraphics::IRECT frame;
  float scale = 1.f;
};

/** Fits the designed canvas into the editor bounds, centered (the GalahStudio
 *  preview's mapping: the part left over is the product background). */
ProductFit FitProduct(const ::iplug::igraphics::IRECT& bounds, float designWidth,
                      float designHeight)
{
  const float width = std::max(1.f, designWidth);
  const float height = std::max(1.f, designHeight);
  const float scale = std::max(0.01f, std::min(bounds.W() / width, bounds.H() / height));
  const float fittedWidth = width * scale;
  const float fittedHeight = height * scale;
  return {::iplug::igraphics::IRECT(bounds.MW() - fittedWidth * 0.5f,
                                    bounds.MH() - fittedHeight * 0.5f,
                                    bounds.MW() + fittedWidth * 0.5f,
                                    bounds.MH() + fittedHeight * 0.5f),
          scale};
}

} // namespace

ProductPlugin::ProductPlugin(const ::iplug::InstanceInfo& info, const ::iplug::Config& config,
                             const unsigned char* archiveData, int archiveSize)
: ::iplug::Plugin(info, config)
{
  std::string error;

  if (!mRuntime.LoadArchive(archiveData, archiveSize >= 0 ? static_cast<std::size_t>(archiveSize)
                                                           : 0,
                            error))
    DBGMSG("Product archive: %s\n", error.c_str());

  FinishConstruction();
}

void ProductPlugin::FinishConstruction()
{
  ApplyDocumentTheme();
  RegisterProductParameters(*this, mRuntime.ExposedParameters());

  const galah::ProductMetadata& metadata = mRuntime.Project().Product();
  mPresetDirectory = UserPresetDirectory(metadata.manufacturer, metadata.name);
#if defined(APP_API)
  mInputStereo.store(LoadUserSettings(metadata.manufacturer, metadata.name).inputStereo,
                      std::memory_order_relaxed);
#endif
  // The document's defaults are the Default preset.
  mDefaultState = CaptureState();

#if IPLUG_EDITOR
  mLayoutFunc = [this](::iplug::igraphics::IGraphics* graphics)
  {
    // Rebuild on every resize: product UI is designed on a fixed canvas and
    // fitted/scaled into the window like GalahStudio's preview.
    if (graphics->NControls() == 0)
      graphics->SetLayoutOnResize(true);
    else
      graphics->RemoveControls(0);

    const galah::iplug::UiSpec& spec = mRuntime.Project().Ui();
    const ProductFit fit = FitProduct(graphics->GetBounds(), static_cast<float>(spec.width),
                                      static_cast<float>(spec.height));
    mProductFrame = fit.frame;
    mProductScale = fit.scale;
    mScaledTheme = ScaledTheme(mTheme, mProductScale);
    AttachEditor(*graphics);
    AttachChrome(*graphics);
  };
#endif
}

ProcessorRegistry ProductPlugin::MakeRegistry() const
{
  return MakeStandardRegistry();
}

void ProductPlugin::ApplyDocumentTheme()
{
  const iplug::UiTheme& theme = mRuntime.Project().Ui().theme;

  // Theme keeps font pointers, so the names are owned here and outlive it.
  mBodyFont = theme.fontBody;
  mDisplayFont = theme.fontDisplay;
  mTheme = iplug::DefaultDarkTheme();
  iplug::ApplyUiTheme(mTheme, theme);

  if (!mBodyFont.empty())
    mTheme.fontBody = mBodyFont.c_str();

  if (!mDisplayFont.empty())
    mTheme.fontDisplay = mDisplayFont.c_str();

  mScaledTheme = mTheme;
}

#if IPLUG_EDITOR
void ProductPlugin::AttachDocumentUi(::iplug::igraphics::IGraphics& graphics)
{
#if defined(APP_API) && defined(OS_WIN)
  // The standalone window title bar follows the product's theme; hosted
  // formats leave the host's window chrome alone. On Windows the standalone
  // dialog also gets a resizable frame so the fitted product UI can scale.
  if (mAssetsGraphics != &graphics)
  {
    galah::iplug::ApplyDarkTitleBar(graphics.GetWindow(),
                                    galah::iplug::ThemeIsDark(mTheme));

    if (HWND window = GetAncestor(static_cast<HWND>(graphics.GetWindow()), GA_ROOT))
    {
      const LONG_PTR style = GetWindowLongPtr(window, GWL_STYLE);
      const LONG_PTR resizable = style | WS_THICKFRAME | WS_MAXIMIZEBOX;

      if (resizable != style)
      {
        SetWindowLongPtr(window, GWL_STYLE, resizable);
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                       SWP_NOACTIVATE);
      }
    }
  }
#endif

  // Fonts and images come from the studio archive resources: load them by
  // name once per editor. A new IGraphics reloads them.
  if (mAssetsGraphics != &graphics)
  {
    mBitmaps.clear();

    for (const auto& [path, bytes] : mRuntime.Project().Resources())
    {
      const std::filesystem::path file(path);
      const std::string extension = Lowercase(file.extension().string());
      const std::string stem = file.stem().string();
      const std::string filename = file.filename().string();

      if (extension == ".ttf" || extension == ".otf")
      {
        graphics.LoadFont(stem.c_str(), const_cast<unsigned char*>(bytes.data()),
                          static_cast<int>(bytes.size()));
      }
      else if (extension == ".png" || extension == ".jpg" || extension == ".jpeg")
      {
        mBitmaps[filename] = graphics.LoadBitmap(filename.c_str(), bytes.data(),
                                                 static_cast<int>(bytes.size()));
      }
    }

    mAssetsGraphics = &graphics;
  }

  ProductUiBinding binding;
  binding.parameterIndex = [this](const std::string& id) { return HostIndex(id); };
  binding.parameterBound = [this](const std::string& id)
  {
    for (const ExposedParameter& parameter : mRuntime.ExposedParameters())
    {
      if (parameter.id == id)
        return true;
    }

    return false;
  };
  binding.storeIndex = [this](const std::string& id) { return mRuntime.StoreIndex(id); };
  binding.parameterActive = [this](const std::string& id) { return mRuntime.IsActive(id); };
  binding.action = [this](const std::string& action)
  {
    if (!HandleBuiltInUiAction(action))
      OnUiAction(action);
  };
  binding.bitmap = [this](const std::string& name)
  {
    const auto it = mBitmaps.find(name);
    return it != mBitmaps.end() ? it->second : ::iplug::igraphics::IBitmap();
  };
  binding.fileBound = [this](const std::string& id)
  {
    for (const ExposedFile& file : mRuntime.ExposedFiles())
    {
      if (file.id == id)
        return true;
    }

    return false;
  };
  binding.fileActive = [this](const std::string& id)
  {
    for (const ExposedFile& file : mRuntime.ExposedFiles())
    {
      if (file.id == id)
        return file.targetNode >= 0;
    }

    return false;
  };
  binding.filePath = [this](const std::string& id) { return mRuntime.ExposedFilePath(id); };
  binding.chooseFile = [this](const std::string& id) { ChooseExposedFile(id); };
  ProductUi ui = AttachProductUi(graphics, mRuntime.Project(), mScaledTheme, binding,
                                 mProductFrame, mProductScale);
  mMeters = std::move(ui.meters);
  mTuners = std::move(ui.tuners);
  mAttachedUi = std::move(ui.elements);
  mRefreshUiActive = true;
  RefreshFileSelectors();
  ApplyUiActiveStates();
}

void ProductPlugin::ApplyUiActiveStates()
{
  iplug::UiBinding binding;
  binding.parameterActive = [this](const std::string& id) { return mRuntime.IsActive(id); };
  binding.fileActive = [this](const std::string& id)
  {
    for (const ExposedFile& file : mRuntime.ExposedFiles())
    {
      if (file.id == id)
        return file.targetNode >= 0;
    }

    return false;
  };
  iplug::UpdateUiElementDisabled(mAttachedUi, binding);
  mRefreshUiActive = false;
}

void ProductPlugin::RefreshFileSelectors()
{
  for (const iplug::AttachedUiElement& entry : mAttachedUi)
  {
    if (entry.control == nullptr || entry.element == nullptr ||
        entry.element->type != iplug::UiElementType::FileSelector)
      continue;

    auto* selector = static_cast<iplug::FileSelectorControl*>(entry.control);
    selector->SetPath(mRuntime.ExposedFilePath(entry.element->parameter));
  }
}

void ProductPlugin::ChooseExposedFile(const std::string& exposedId)
{
  ::iplug::igraphics::IGraphics* ui = GetUI();

  if (ui == nullptr)
    return;

  std::string extension;

  for (const ExposedFile& file : mRuntime.ExposedFiles())
  {
    if (file.id == exposedId)
    {
      extension = file.extension;
      break;
    }
  }

  WDL_String fileName;
  WDL_String path;
  ui->PromptForFile(
    fileName, path, ::iplug::igraphics::EFileAction::Open, extension.c_str(),
    [this, exposedId](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = iplug::ResolveDialogPath(chosenName, chosenPath);

      if (mRuntime.SetExposedFile(exposedId, iplug::Utf8FromPath(file)))
      {
        ApplyPendingRebuild();
        RefreshFileSelectors();
      }
      else
      {
        DBGMSG("Product file selection: exposed file \"%s\" is not wired\n",
               exposedId.c_str());
      }
    });
}

void ProductPlugin::AttachChrome(::iplug::igraphics::IGraphics& graphics)
{
  using namespace ::iplug::igraphics;

  const IRECT bounds = graphics.GetBounds();
  const IRECT frame = mProductFrame;
  const galah::iplug::Theme& theme = mScaledTheme;
  // A new IGraphics rebuilds the chrome: forget the previous editor's controls.
  mPresetModalStack.Clear();
  mPresetDropdown = nullptr;
  mPresetModal = nullptr;
  mConfirm = nullptr;
  mInputButton = nullptr;

  // Header: full-width strip with the centred preset dropdown.
  graphics.AttachControl(
    new iplug::HeaderBackgroundControl(ProductHeaderBounds(frame, theme), theme));

  auto* dropdown =
    new iplug::PresetDropdownControl(ProductPresetDropdownBounds(frame, theme), theme);
  dropdown->SetName(mCurrentPresetName);
  dropdown->OnOpen = [this]() { OpenPresetMenu(); };
  graphics.AttachControl(dropdown);
  mPresetDropdown = dropdown;

#if defined(APP_API)
  // Footer (standalone only): status readout on the left, settings on the right.
  graphics.AttachControl(
    new iplug::FooterBackgroundControl(ProductFooterBounds(frame, theme), theme));

  auto* status = new ProductStatusControl(ProductStatusBounds(frame, theme), theme);
  status->SetTooltip("The processor icon is this product's share of audio-callback time; the "
                      "timer is graph latency plus the device buffer round trip.");
  graphics.AttachControl(status, kStatusReadoutTag);

  const IText iconText =
    IText(theme.textNormal, EAlign::Center, theme.dimText).WithFont(iplug::kRemixIconFont);
  const bool inputStereo = mInputStereo.load(std::memory_order_relaxed);
  auto* inputButton = new iplug::IconToggleControl(
    ProductInputButtonBounds(frame, theme), inputStereo,
    [this](bool) { ToggleInputStereo(); }, theme, iplug::kIconFauMono, iplug::kIconFauStereo);
  inputButton->SetTooltip(inputStereo
                             ? "Stereo input: using both input channels (click for mono)."
                             : "Mono input: using input channel 1 only (click for stereo).");
  graphics.AttachControl(inputButton);
  mInputButton = inputButton;

  graphics.AttachControl(new iplug::IconButtonControl(
    ProductSettingsButtonBounds(frame, theme), [this](IControl*) { OpenSettings(); },
    iplug::kIconRiSettings3Line, iconText, theme.text));
#endif

  // The searchable preset browser sits above the whole editor and stays hidden
  // until the header dropdown asks for it.
  mPresetModal =
    new iplug::PresetMenuModal(bounds, ProductPresetMenuBounds(frame, theme), theme);
  mPresetModal->OnLoad = [this](const std::string& name) { LoadPreset(name); };
  mPresetModal->OnSave = [this](const std::string& name) { return SavePreset(name); };
  mPresetModal->OnDelete = [this](const std::string& name) { DeletePreset(name); };
  mPresetModal->SetModalStack(&mPresetModalStack);
  graphics.AttachControl(mPresetModal);
  mPresetModal->Hide(true);

  const IRECT confirmPanel(bounds.MW() - 220.f, bounds.MH() - 90.f, bounds.MW() + 220.f,
                           bounds.MH() + 90.f);
  mConfirm = new iplug::ConfirmModal(bounds, confirmPanel, theme);
  mConfirm->SetModalStack(&mPresetModalStack);
  graphics.AttachControl(mConfirm);
  mConfirm->Hide(true);
  mPresetModal->SetConfirmModal(mConfirm);
}

void ProductPlugin::UpdateMeters()
{
  galah::RuntimeGraph* graph = mRuntime.Graph();

  if (graph == nullptr || (mMeters.empty() && mTuners.empty()))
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

  for (ProductTuner& tuner : mTuners)
  {
    if (tuner.control == nullptr)
      continue;

    const double frequency =
      tuner.frequency >= 0 ? graph->GetParameter(tuner.frequency) : 0.0;
    const double level = tuner.level >= 0 ? graph->GetParameter(tuner.level) : 1.0;

    if (std::abs(frequency - tuner.lastFrequency) < 1e-3 &&
        std::abs(level - tuner.lastLevel) < 1e-4)
      continue;

    tuner.lastFrequency = frequency;
    tuner.lastLevel = level;
    tuner.control->SetPitch(frequency, level);
  }
}
#endif // IPLUG_EDITOR

#if defined(APP_API)
void ProductPlugin::OpenSettings()
{
#if defined(OS_WIN) && IPLUG_EDITOR
  // Post the standard iPlug standalone preferences command (the product's
  // main.rc menu uses this ID); products can override this for custom IDs.
  if (::iplug::igraphics::IGraphics* ui = GetUI())
  {
    if (HWND window = GetAncestor(static_cast<HWND>(ui->GetWindow()), GA_ROOT))
      SendMessage(window, WM_COMMAND, MAKEWPARAM(40006, 0), 0);
  }
#endif
}

void ProductPlugin::RefreshInputButton()
{
#if IPLUG_EDITOR
  if (mInputButton == nullptr)
    return;

  const bool stereo = mInputStereo.load(std::memory_order_relaxed);
  mInputButton->SetOn(stereo);
  mInputButton->SetTooltip(stereo
                              ? "Stereo input: using both input channels (click for mono)."
                              : "Mono input: using input channel 1 only (click for stereo).");
  mInputButton->SetDirty(false);
#endif
}

void ProductPlugin::ToggleInputStereo()
{
  const bool next = !mInputStereo.load(std::memory_order_relaxed);
  mInputStereo.store(next, std::memory_order_relaxed);
  const galah::ProductMetadata& metadata = mRuntime.Project().Product();
  ProductAppSettings settings;
  settings.inputStereo = next;
  std::string error;

  if (!SaveUserSettings(metadata.manufacturer, metadata.name, settings, error))
    DBGMSG("Product settings: %s\n", error.c_str());

  RefreshInputButton();
  // The graph input layout follows the standalone input mode.
  mRuntime.RequestRebuild();
}
#endif // APP_API

bool ProductPlugin::HandleBuiltInUiAction(const std::string& action)
{
  if (action == "tap-tempo")
  {
    const double nowSeconds = std::chrono::duration<double>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count();
    mTapTempo.Tap(nowSeconds);
    return true;
  }

  constexpr std::string_view kExposedPrefix = "exposed:";

  if (action.rfind(kExposedPrefix, 0) == 0)
  {
    ApplyPendingRebuild();
    const double sampleRate = GetSampleRate();
    const galah::ProcessSetup setup{sampleRate > 0.0 ? sampleRate : 48000.0, 1024};
    std::string error;

    if (!mRuntime.StartExposedAction(action.substr(kExposedPrefix.size()), MakeRegistry(),
                                     setup, HostInputLayout(), error))
      DBGMSG("Product action: %s\n", error.c_str());

    return true;
  }

  constexpr std::string_view kNormalizePrefix = "normalize:";

  if (action.rfind(kNormalizePrefix, 0) == 0)
  {
    const std::string text = action.substr(kNormalizePrefix.size());
    char* end = nullptr;
    errno = 0;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);

    if (errno != 0 || end == text.c_str() || *end != '\0' || parsed == 0)
    {
      DBGMSG("Product calibration: invalid node id in action \"%s\"\n", action.c_str());
      return true;
    }

    ApplyPendingRebuild();
    const double sampleRate = GetSampleRate();
    const galah::ProcessSetup setup{sampleRate > 0.0 ? sampleRate : 48000.0, 1024};
    std::string error;

    if (!mRuntime.StartCalibration(static_cast<std::uint64_t>(parsed), MakeRegistry(), setup,
                                   HostInputLayout(), error))
      DBGMSG("Product calibration: %s\n", error.c_str());

    return true;
  }

  return false;
}

double ProductPlugin::CurrentTempo() const
{
#if defined(APP_API)
  return EffectiveTempo(0.0, mTapTempo.TempoBpm(), false);
#else
  return EffectiveTempo(GetTempo(), mTapTempo.TempoBpm(), true);
#endif
}

galah::ChannelLayout ProductPlugin::HostInputLayout() const
{
#if defined(APP_API)
  return mInputStereo.load(std::memory_order_relaxed) ? galah::ChannelLayout::Stereo
                                                      : galah::ChannelLayout::Mono;
#else
  // Hosted formats: the DAW drives the input channel count.
  return NInChansConnected() > 1 ? galah::ChannelLayout::Stereo
                                 : galah::ChannelLayout::Mono;
#endif
}

int ProductPlugin::HostIndex(const std::string& exposedId) const
{
  const std::vector<ExposedParameter>& exposedParameters = mRuntime.ExposedParameters();
  int hostIndex = 0;

  for (const ExposedParameter& parameter : exposedParameters)
  {
    // Output-only parameters (meter/logic levels) are not host parameters.
    if (HasFlag(parameter.flags, ParameterFlags::Output))
      continue;

    if (parameter.id == exposedId)
      return hostIndex;

    ++hostIndex;
  }

  return -1;
}

ProductState ProductPlugin::CaptureState() const
{
  ProductState state;
  state.graph = galah::SaveGraphState(mRuntime.CaptureGraph());
  state.parameters.reserve(static_cast<std::size_t>(NParams()));

  for (int index = 0; index < NParams(); ++index)
    state.parameters.push_back(GetParam(index)->Value());

  return state;
}

bool ProductPlugin::ApplyProductState(const ProductState& state)
{
  galah::GraphDesc graph;
  galah::GraphStateError graphError;

  if (!galah::LoadGraphState(state.graph, graph, graphError))
  {
    DBGMSG("Product state: %s\n", graphError.message.c_str());
    return false;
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

  return true;
}

void ProductPlugin::RefreshPresetDisplay()
{
  if (mPresetDropdown != nullptr)
    mPresetDropdown->SetName(mCurrentPresetName);
}

void ProductPlugin::RefreshPresetMenu()
{
  if (mPresetModal == nullptr)
    return;

  std::vector<iplug::PresetMenuEntry> entries;
  entries.push_back({kDefaultPresetName, false});

  for (const PresetEntry& entry : ListUserPresets(mPresetDirectory))
    entries.push_back({entry.name, true});

  mPresetModal->SetPresets(entries, mCurrentPresetName);
}

void ProductPlugin::OpenPresetMenu()
{
  if (mPresetModal == nullptr)
    return;

  RefreshPresetMenu();
  mPresetModalStack.Open(mPresetModal);
}

void ProductPlugin::LoadPreset(const std::string& name)
{
  ProductState state;
  std::string presetName = name;

  if (name == kDefaultPresetName)
  {
    state = mDefaultState;
  }
  else
  {
    std::string error;

    if (!LoadPresetFile(mPresetDirectory / PresetFileName(name), presetName, state, error))
    {
      DBGMSG("Product preset: %s\n", error.c_str());
      return;
    }
  }

  if (!ApplyProductState(state))
    return;

  // The preset was loaded from the editor, not by the host: tell the host
  // about the new parameter values. In VST3 this is the group edit that
  // updates the DAW's parameter view (and the same hook iPlug documents for a
  // custom preset mechanism); APP and the other formats ignore it.
  DirtyParametersFromUI();

  mCurrentPresetName = presetName;
  RefreshPresetDisplay();
  OnRestoreState();
}

bool ProductPlugin::SavePreset(const std::string& name)
{
  const std::string trimmed = Trimmed(name);

  if (trimmed.empty() || Lowercase(trimmed) == Lowercase(kDefaultPresetName))
    return false;

  std::string error;

  if (!SaveUserPreset(mPresetDirectory, trimmed, CaptureState(), error))
  {
    DBGMSG("Product preset save: %s\n", error.c_str());
    return false;
  }

  mCurrentPresetName = trimmed;
  RefreshPresetDisplay();
  RefreshPresetMenu();
  return true;
}

void ProductPlugin::DeletePreset(const std::string& name)
{
  if (name == kDefaultPresetName)
    return;

  std::string error;

  if (!DeleteUserPreset(mPresetDirectory, name, error))
    DBGMSG("Product preset delete: %s\n", error.c_str());

  if (mCurrentPresetName == name)
    LoadPreset(kDefaultPresetName);

  RefreshPresetMenu();
}

#if IPLUG_DSP
void ProductPlugin::PrepareHostBuffers(const galah::RuntimeGraph* graph)
{
  const int inputPorts = graph != nullptr ? graph->NumInputPorts() : 0;
  const int outputPorts = graph != nullptr ? graph->NumOutputPorts() : 0;

  mInputBlockChannels.assign(static_cast<std::size_t>(inputPorts),
                               {nullptr, nullptr});
  mOutputBlockChannels.assign(static_cast<std::size_t>(outputPorts),
                                {nullptr, nullptr});
  mInputBlocks.assign(static_cast<std::size_t>(inputPorts), {});
  mOutputBlocks.assign(static_cast<std::size_t>(outputPorts), {});

  int flat = 0;

  for (int port = 0; port < inputPorts; ++port)
  {
    const int channels = galah::ChannelCount(graph->InputLayout(port));
    mInputBlocks[static_cast<std::size_t>(port)].numChannels = channels;
    mInputBlocks[static_cast<std::size_t>(port)].numFrames = 0;

    for (int channel = 0; channel < channels; ++channel)
    {
      const int target = std::min(flat, kMaxHostChannels - 1);
      mInputBlockChannels[static_cast<std::size_t>(port)]
                           [static_cast<std::size_t>(channel)] =
        mInputScratch[target];
      ++flat;
    }

    mInputBlocks[static_cast<std::size_t>(port)].channels =
      mInputBlockChannels[static_cast<std::size_t>(port)].data();
  }

  flat = 0;

  for (int port = 0; port < outputPorts; ++port)
  {
    const int channels = galah::ChannelCount(graph->OutputLayout(port));
    mOutputBlocks[static_cast<std::size_t>(port)].numChannels = channels;
    mOutputBlocks[static_cast<std::size_t>(port)].numFrames = 0;

    for (int channel = 0; channel < channels; ++channel)
    {
      const int target = std::min(flat, kMaxHostChannels - 1);
      mOutputBlockChannels[static_cast<std::size_t>(port)]
                            [static_cast<std::size_t>(channel)] =
        mOutputScratch[target];
      ++flat;
    }

    mOutputBlocks[static_cast<std::size_t>(port)].channels =
      mOutputBlockChannels[static_cast<std::size_t>(port)].data();
  }
}

void ProductPlugin::OnReset()
{
  const double sampleRate = GetSampleRate();

  // OnRestoreState can ask for a rebuild before the host configured the
  // sample rate; a later OnReset does it properly then.
  if (sampleRate <= 0.0)
    return;

  std::string error;
  const ProcessorRegistry registry = MakeRegistry();

  if (!mRuntime.Prepare(registry, {sampleRate, kMaxBlockFrames}, error, HostInputLayout()))
    DBGMSG("Product runtime: %s\n", error.c_str());

  PrepareHostBuffers(mRuntime.Graph());
  SetLatency(mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0);
  for (int channel = 0; channel < kMaxHostChannels; ++channel)
  {
    std::fill(mInputScratch[channel], mInputScratch[channel] + kMaxBlockFrames, 0.0);
    std::fill(mOutputScratch[channel], mOutputScratch[channel] + kMaxBlockFrames, 0.0);
  }

#if defined(APP_API)
  ResetCpuBlockTiming();
#endif

  // The host may restore parameter values before the graph exists.
  for (int index = 0; index < NParams(); ++index)
    mRuntime.SetParameter(index, GetParam(index)->Value());

#if IPLUG_EDITOR
  mRefreshUiActive = true;
#endif
}

void ProductPlugin::ProcessBlock(::iplug::sample** inputs, ::iplug::sample** outputs, int nFrames)
{
#if defined(APP_API)
  const std::chrono::steady_clock::time_point blockStart = std::chrono::steady_clock::now();
#endif

  const int numOut = NOutChansConnected();
  const int numIn = NInChansConnected();
  galah::RuntimeGraph* graph = mRuntime.BeginBlock();

  if (graph != nullptr &&
      (mInputBlocks.size() != static_cast<std::size_t>(graph->NumInputPorts()) ||
       mOutputBlocks.size() != static_cast<std::size_t>(graph->NumOutputPorts())))
    PrepareHostBuffers(graph);

  bool graphHasSecondOutput = false;

  if (graph != nullptr)
  {
    int flat = 0;

    for (int port = 0; port < graph->NumOutputPorts(); ++port)
      flat += galah::ChannelCount(graph->OutputLayout(port));

    graphHasSecondOutput = flat >= 2;
  }

  int offset = 0;

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockFrames);

#if defined(APP_API)
    const bool stereoInput =
      mInputStereo.load(std::memory_order_relaxed) && numIn > 1;
#else
    // Hosted formats: use exactly the channels the host connected.
    const bool stereoInput = numIn > 1;
#endif

    for (int frame = 0; frame < chunk; ++frame)
    {
      const double left = numIn > 0 ? static_cast<double>(inputs[0][offset + frame]) : 0.0;
      const double right =
        stereoInput ? static_cast<double>(inputs[1][offset + frame]) : left;
      mInputScratch[0][frame] = left;
      mInputScratch[1][frame] = right;
    }

    if (graph != nullptr)
    {
      for (galah::AudioBlock& block : mInputBlocks)
        block.numFrames = chunk;

      for (galah::AudioBlock& block : mOutputBlocks)
        block.numFrames = chunk;

      galah::AudioBlock* inputPointers = mInputBlocks.data();
      galah::AudioBlock* outputPointers = mOutputBlocks.data();
      graph->Process(galah::ProcessContext{chunk, CurrentTempo()}, &inputPointers,
                     &outputPointers);

      // A control node or control wire changed a RequiresPrepare parameter:
      // the main thread rebuilds the graph on its next idle.
      if (graph->RequiresPrepareChanged())
        mRuntime.RequestRebuild();
    }
    else
    {
      std::copy(mInputScratch[0], mInputScratch[0] + chunk, mOutputScratch[0]);
      std::copy(mInputScratch[1], mInputScratch[1] + chunk, mOutputScratch[1]);
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
      {
        double value = mOutputScratch[0][frame];

        if (graph != nullptr && graphHasSecondOutput)
        {
          if (numOut <= 1)
            value = 0.5 * (mOutputScratch[0][frame] + mOutputScratch[1][frame]);
          else
            value = mOutputScratch[channel == 0 ? 0 : 1][frame];
        }
        else if (graph == nullptr && channel > 0)
        {
          value = mOutputScratch[1][frame];
        }

        outputs[channel][offset + frame] = static_cast<::iplug::sample>(value);
      }
    }

    offset += chunk;
  }

#if defined(APP_API)
  RecordCpuBlock(blockStart);
#endif
}
#endif // IPLUG_DSP

void ProductPlugin::ApplyPendingRebuild()
{
  // A RequiresPrepare parameter or file selection changed: rebuild off the
  // audio thread and hand the new graph over.
  if (!mRuntime.RebuildRequested() || GetSampleRate() <= 0.0)
    return;

  std::string error;

  if (!mRuntime.Rebuild(MakeRegistry(), {GetSampleRate(), kMaxBlockFrames}, error,
                        HostInputLayout()))
    DBGMSG("Product rebuild: %s\n", error.c_str());

  SetLatency(mRuntime.Graph() != nullptr ? mRuntime.Graph()->LatencySamples() : 0);

#if IPLUG_DSP
  PrepareHostBuffers(mRuntime.Graph());
#endif

#if IPLUG_EDITOR
  mRefreshUiActive = true;
#endif
}

void ProductPlugin::ApplyCalibrationOutcome(
  const ProductRuntime::CalibrationOutcome& outcome)
{
  if (!outcome.error.empty())
    DBGMSG("Product calibration: %s\n", outcome.error.c_str());

  if (!outcome.applied)
    return;

  for (const auto& [exposedId, value] : outcome.exposedUpdates)
  {
    const int hostIndex = HostIndex(exposedId);

    if (hostIndex < 0)
      continue;

    auto* param = GetParam(hostIndex);

    if (param == nullptr)
      continue;

    if (std::abs(param->Value() - value) <= 1e-12)
      continue;

    param->Set(value);
    InformHostOfParamChange(hostIndex, param->GetNormalized());
    SendParameterValueFromDelegate(hostIndex, param->Value(), false);
  }
}

void ProductPlugin::OnIdle()
{
  // The host's input layout can change (mono/stereo track, standalone input
  // mode); recompile so the graph's external input matches it.
  if (!mRuntime.RebuildRequested() && mRuntime.Graph() != nullptr &&
      mRuntime.Graph()->NumInputPorts() > 0 &&
      mRuntime.Graph()->InputLayout(0) != HostInputLayout())
    mRuntime.RequestRebuild();

  ApplyPendingRebuild();

  const ProductRuntime::CalibrationOutcome calibration = mRuntime.PollCalibration();

  if (calibration.completed)
    ApplyCalibrationOutcome(calibration);

#if IPLUG_EDITOR
  if (mRefreshUiActive && GetUI() != nullptr)
  {
    RefreshFileSelectors();
    ApplyUiActiveStates();
  }

  UpdateMeters();
#endif

#if defined(APP_API) && IPLUG_EDITOR
  UpdateStatusReadout();
#endif

  mRuntime.Collect();
}

void ProductPlugin::OnParamChange(int paramIdx)
{
  mRuntime.SetParameter(paramIdx, GetParam(paramIdx)->Value());
}

bool ProductPlugin::SerializeState(::iplug::IByteChunk& chunk) const
{
  // The edited graph chunk, then every host parameter value; the blob carries
  // its own version so an old chunk is rejected as a whole.
  const ProductState state = CaptureState();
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

  if (!ApplyProductState(state))
    return -1;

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
void ProductPlugin::RecordCpuBlock(std::chrono::steady_clock::time_point blockStart)
{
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
