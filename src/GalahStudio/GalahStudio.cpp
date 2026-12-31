#include "GalahStudio.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "galah/GraphState.h"

#include "IPlug_include_in_plug_src.h"
#include "IControls.h"

#include "galah/ProcessorRegistry.h"
#include "galahhost/ArchiveResources.h"
#include "galahiplug/ChoiceControls.h"
#include "galahiplug/ConfirmModal.h"
#include "galahiplug/Controls.h"
#include "galahiplug/FileDialogPath.h"
#include "galahiplug/FileSelectorControl.h"
#include "galahiplug/IconCatalog.h"
#include "galahiplug/MenuFieldControl.h"
#include "galahiplug/ProductChrome.h"
#include "galahiplug/TextHelpers.h"
#include "galahiplug/ThemeModal.h"
#include "galahiplug/UiElementFactory.h"
#include "galahiplug/WindowChrome.h"

#include "LabRegistry.h"
#include "resources/resource.h"

#ifdef OS_WIN
#include <windows.h>
#endif

namespace
{
bool CollectSubgraphLabs(const std::filesystem::path& root, const std::string& currentPath,
                         const galah::GraphDesc& graph,
                         std::map<std::string, std::vector<unsigned char>>& labs,
                         std::vector<std::string>& stack, std::string& error)
{
  for (const galah::NodeDesc& node : graph.nodes)
  {
    if (!galah::IsSubgraphNodeType(node.typeId))
      continue;

    std::string resolved;

    if (!galah::ResolveSubgraphPath(currentPath, node.subgraphPath, resolved, error))
      return false;

    if (std::find(stack.begin(), stack.end(), resolved) != stack.end())
    {
      error = "subgraph cycle: " + resolved;
      return false;
    }

    if (labs.find(resolved) != labs.end())
      continue;

    std::ifstream input(root / resolved, std::ios::binary);

    if (!input)
    {
      error = "cannot read subgraph " + resolved;
      return false;
    }

    const std::string json{std::istreambuf_iterator<char>(input),
                           std::istreambuf_iterator<char>()};
    galah::GraphDesc child;

    if (!galah::iplug::ParseLabDocumentGraph(json, child, error))
    {
      error = resolved + ": " + error;
      return false;
    }

    labs[resolved] = std::vector<unsigned char>(json.begin(), json.end());
    stack.push_back(resolved);
    const bool ok = CollectSubgraphLabs(root, resolved, child, labs, stack, error);
    stack.pop_back();

    if (!ok)
      return false;
  }

  return true;
}

/**
 * Loads one main lab file into a fresh studio project: the graph, every
 * referenced lab file (relative to the lab), and the resources/ folder next
 * to the lab. Product metadata and the UI spec stay blank.
 */
bool ImportLabProject(const std::filesystem::path& file,
                      galah::iplug::StudioProject& project, std::string& error)
{
  project = {};
  std::ifstream input(file, std::ios::binary);

  if (!input)
  {
    error = "cannot read " + file.string();
    return false;
  }

  const std::string json{std::istreambuf_iterator<char>(input),
                         std::istreambuf_iterator<char>()};
  galah::iplug::GraphDocument graph;

  if (!graph.LoadGraphDocumentJson(json, error))
    return false;

  galah::iplug::StudioProject loaded;
  loaded.Graph() = std::move(graph);

  std::vector<std::string> stack;
  stack.push_back(file.filename().generic_string());

  if (!CollectSubgraphLabs(file.parent_path(), file.filename().generic_string(),
                           loaded.Graph().Description(), loaded.Labs(), stack, error))
    return false;

  // Bring the resources folder next to the lab file into the archive project.
  std::error_code filesystemError;
  const std::filesystem::path resources = file.parent_path() / "resources";

  if (std::filesystem::is_directory(resources, filesystemError))
  {
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(resources, filesystemError))
    {
      if (filesystemError)
        break;

      if (!entry.is_regular_file(filesystemError))
        continue;

      std::string extension = entry.path().extension().string();

      for (char& character : extension)
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

      if (extension != ".ttf" && extension != ".otf" && extension != ".png" &&
          extension != ".jpg" && extension != ".jpeg" && extension != ".nam" &&
          extension != ".wav")
        continue;

      std::ifstream asset(entry.path(), std::ios::binary);
      const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(asset),
                                             std::istreambuf_iterator<char>()};
      const std::filesystem::path relative =
        std::filesystem::relative(entry.path(), resources, filesystemError);

      if (!filesystemError)
        loaded.Resources()[relative.generic_string()] = bytes;
    }
  }

  project = std::move(loaded);
  return true;
}

constexpr int kMaxBlockSize = 1024;

constexpr int kStatusTag = 9001;

constexpr float kHeaderHeight = 44.f;
// iPlug's corner resizer wins hit testing over ordinary controls in its
// bottom-right square; the studio reserves that much footer width for the
// settings cog so the handle never blocks it.
constexpr float kCornerResizerSize = 20.f;

/** Editor body between the app header and the product-style footer. */
IRECT StudioBodyBounds(const IRECT& bounds, const galah::iplug::Theme& theme)
{
  const IRECT footer = galah::iplug::ProductFooterBounds(bounds, theme);
  return bounds.GetReducedFromTop(kHeaderHeight).GetReducedFromBottom(footer.H()).GetPadded(-8.f);
}

// Messages from the Wasm UI module to the DSP module.
constexpr int kGraphMessage = 1001;
constexpr int kParameterMessage = 1002;

struct ParameterMessage
{
  double value = 0.0;
  char path[96] = {};
};

/** ASCII-lowercased copy, for case-insensitive extension checks. */
std::string Lowercase(std::string text)
{
  for (char& character : text)
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));

  return text;
}

bool AutoRecalibrateEnabled(const galah::NodeDesc& node)
{
  if (node.typeId != "level_normalize")
    return false;

  for (const galah::ParameterValue& parameter : node.parameters)
  {
    if (parameter.id == "auto_recalibrate")
      return parameter.value >= 0.5;
  }

  return false;
}

/** Full path of a resource file (by file name) next to the document, or an
 *  empty path when it does not exist. */
std::filesystem::path FindResourceFile(const std::filesystem::path& documentPath,
                                        const std::string& name)
{
  if (documentPath.empty() || name.empty())
    return {};

  std::error_code error;
  const std::filesystem::path resources = documentPath.parent_path() / "resources";
  const std::string wanted = Lowercase(name);

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::recursive_directory_iterator(resources, error))
  {
    if (!entry.is_regular_file())
      continue;

    if (Lowercase(entry.path().filename().string()) == wanted)
      return entry.path();
  }

  return {};
}

/** A graph parameter the processor writes (a meter level) is display-only:
 *  the host must not automate it, so it occupies no host/preview slot. */
bool IsOutputOnly(const galah::ExposedParameter& parameter)
{
  return galah::HasFlag(parameter.flags, galah::ParameterFlags::Output);
}

/** The exposed parameter occupying a host/preview slot (document order with
 *  output-only entries skipped), or null past the registered entries. */
const galah::ExposedParameter* HostExposedAt(
  const std::vector<galah::ExposedParameter>& parameters, int hostIndex)
{
  if (hostIndex < 0)
    return nullptr;

  int registered = 0;

  for (const galah::ExposedParameter& parameter : parameters)
  {
    if (IsOutputOnly(parameter))
      continue;

    if (registered == hostIndex)
      return &parameter;

    ++registered;
  }

  return nullptr;
}

// Left sidebar geometry shared by the graph palette and the product editor's
// tabs. The divider sits in the gap between the two rounded panels.
constexpr float kDefaultSidebarWidth = 190.f;
constexpr float kMinSidebarWidth = 150.f;
constexpr float kSidebarGap = 8.f;

/**
 * Persistent mouse handle for the divider between the left block and main
 * content. It owns the drag gesture and stays attached across layout rebuilds,
 * so live resizing never deletes the captured control mid-drag. Its bounds
 * cover the body so the visual overlay can draw the divider line unclipped;
 * only the narrow divider strip is hit-testable.
 */
class SidebarResizeInputControl final : public IControl
{
public:
  using DragFunc = std::function<void(float)>;

  SidebarResizeInputControl(const IRECT& bounds, DragFunc onDrag)
  : IControl(bounds)
  , mOnDrag(std::move(onDrag))
  {
  }

  void SetDivider(float centerX, float minCenterX, float maxCenterX)
  {
    mDividerX = centerX;
    mMinCenterX = minCenterX;
    mMaxCenterX = maxCenterX;
  }

  float DividerX() const { return mDragging ? mDragX : mDividerX; }
  bool IsDragging() const { return mDragging; }
  bool IsHovered() const { return mMouseIsOver; }

  bool IsHit(float x, float y) const override
  {
    return mRECT.Contains(x, y) && std::abs(x - DividerX()) <= 6.f;
  }

  void Draw(IGraphics& /*g*/) override {}

  void OnMouseDown(float /*x*/, float /*y*/, const IMouseMod& mod) override
  {
    if (!mod.L)
      return;

    mDragging = true;
    mDragX = mDividerX;

    if (IGraphics* ui = GetUI())
    {
      ui->SetMouseCursor(::iplug::igraphics::ECursor::SIZEWE);
      ui->SetAllControlsDirty();
    }

    SetDirty(false);
  }

  void OnMouseDrag(float x, float y, float /*dX*/, float /*dY*/,
                   const IMouseMod& /*mod*/) override
  {
    (void)y;

    if (!mDragging)
      return;

    const float next = std::clamp(x, mMinCenterX, mMaxCenterX);

    if (std::abs(next - mDragX) < 0.5f)
      return;

    mDragX = next;

    if (mOnDrag)
      mOnDrag(next);
  }

  void OnMouseUp(float x, float y, const IMouseMod& /*mod*/) override
  {
    (void)y;

    if (!mDragging)
      return;

    mDragging = false;
    mDragX = std::clamp(x, mMinCenterX, mMaxCenterX);

    if (IGraphics* ui = GetUI())
    {
      ui->SetMouseCursor(::iplug::igraphics::ECursor::ARROW);
      ui->SetAllControlsDirty();
    }

    SetDirty(false);

    // The last drag event normally already applied this width; this covers a
    // release coordinate that moved without a preceding drag.
    if (mOnDrag)
      mOnDrag(mDragX);
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    IControl::OnMouseOver(x, y, mod);

    if (!mDragging)
      if (IGraphics* ui = GetUI())
      {
        ui->SetMouseCursor(::iplug::igraphics::ECursor::SIZEWE);
        ui->SetAllControlsDirty();
      }

    SetDirty(false);
  }

  void OnMouseOut() override
  {
    IControl::OnMouseOut();

    if (!mDragging)
      if (IGraphics* ui = GetUI())
      {
        ui->SetMouseCursor(::iplug::igraphics::ECursor::ARROW);
        ui->SetAllControlsDirty();
      }

    SetDirty(false);
  }

private:
  DragFunc mOnDrag;
  float mDividerX = 0.f;
  float mDragX = 0.f;
  float mMinCenterX = 0.f;
  float mMaxCenterX = 0.f;
  bool mDragging = false;
};

/**
 * Topmost visual for the divider: a subtle grip at rest and an accent line
 * across the full body while dragging. It ignores the mouse and is recreated
 * above every content control after each live layout pass, so the line never
 * hides behind the panels or product chrome. Modals attached later stay above
 * it.
 */
class SidebarDividerOverlayControl final : public IControl
{
public:
  SidebarDividerOverlayControl(const IRECT& bounds, const galah::iplug::Theme& theme,
                               const SidebarResizeInputControl& input)
  : IControl(bounds)
  , mTheme(theme)
  , mInput(input)
  {
    mIgnoreMouse = true;
  }

  void Draw(IGraphics& g) override
  {
    const float centerX = mInput.DividerX();
    const bool active = mInput.IsDragging() || mInput.IsHovered();

    if (active)
    {
      g.DrawLine(mTheme.accent, centerX, mRECT.T + 2.f, centerX, mRECT.B - 2.f, &mBlend,
                 1.f);
    }

    const IRECT grip(centerX - 2.f, mRECT.MH() - 18.f, centerX + 2.f, mRECT.MH() + 18.f);
    g.FillRoundRect(active ? mTheme.accent : mTheme.panelBorder, grip, 2.f, &mBlend);
  }

private:
  const galah::iplug::Theme& mTheme;
  const SidebarResizeInputControl& mInput;
};
} // namespace

namespace galah::iplug
{
namespace
{
std::vector<UiElementType> AllUiElementTypes()
{
  return {UiElementType::Knob,   UiElementType::Slider, UiElementType::Button,
          UiElementType::IconButton, UiElementType::Toggle, UiElementType::IconToggle,
          UiElementType::Meter, UiElementType::Label, UiElementType::Panel,
          UiElementType::Tab, UiElementType::Footswitch, UiElementType::Led,
          UiElementType::Image, UiElementType::FileSelector, UiElementType::Tuner};
}

const char* EditorTypeIcon(UiElementType type)
{
  switch (type)
  {
    case UiElementType::Knob: return galah::iplug::kIconRiEqualizerLine;
    case UiElementType::Slider: return galah::iplug::kIconRiDragMoveLine;
    case UiElementType::Button: return galah::iplug::kIconRiCheckboxBlankCircleLine;
    case UiElementType::IconButton: return galah::iplug::kIconRiFlashlightLine;
    case UiElementType::Toggle: return galah::iplug::kIconRiToggleLine;
    case UiElementType::IconToggle: return galah::iplug::kIconRiCheckboxLine;
    case UiElementType::Meter: return galah::iplug::kIconRiBarChartLine;
    case UiElementType::Label: return galah::iplug::kIconRiText;
    case UiElementType::Panel: return galah::iplug::kIconRiLayoutGridLine;
    case UiElementType::Tab: return galah::iplug::kIconRiTabletLine;
    case UiElementType::Footswitch: return galah::iplug::kIconRiFootprintLine;
    case UiElementType::Led: return galah::iplug::kIconRiLightbulbLine;
    case UiElementType::Image: return galah::iplug::kIconRiImageLine;
    case UiElementType::FileSelector: return galah::iplug::kIconRiFolderOpenLine;
    case UiElementType::Tuner: return galah::iplug::kIconRiMusicLine;
  }

  return galah::iplug::kIconRiListSettingsLine;
}
} // namespace

/**
 * Add/edit UI element dialog on the shared modal chrome. The left column is
 * the reusable ListControl over the element types (scrollable as types grow),
 * the right column edits the draft element's properties, and the footer uses
 * CREATE/CANCEL for a new element or UPDATE/CANCEL when editing. Clicking the
 * backdrop, pressing Escape or Cancel discards the draft.
 */
class ElementEditorModal final : public ModalPopupControl
{
public:
  struct Content
  {
    bool editing = false;
    UiElement element;
    std::vector<std::string> parameters;
    std::vector<std::string> images;
    float canvasWidth = 960.f;
    float canvasHeight = 640.f;
  };

  using ConfirmFunc = std::function<void(const UiElement&, bool editing)>;

  ElementEditorModal(const IRECT& bounds, const IRECT& panelBounds, const Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    SetEscapeAction([this]() { Hide(true); });
    SetAttachFunc([this](::iplug::igraphics::IContainerBase*, const IRECT&)
    {
      const IText labelText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
      const IText fieldText =
        IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);
      const IRECT listBounds = TypeListBounds();
      std::vector<ListItem> items;

      for (const UiElementType type : AllUiElementTypes())
      {
        const std::string name = UiElementTypeName(type);
        items.push_back({name, name, "", false, EditorTypeIcon(type)});
      }

      mTypeList = new ListControl(listBounds, mTheme, std::move(items), kRemixIconFont);
      mTypeList->OnSelect = [this](const std::string& id)
      {
        UiElementType type;

        if (UiElementTypeFromName(id.c_str(), type))
          SelectType(type);
      };
      AddChildControl(mTypeList);

      mIdEntry = new TextEntryControl(IRECT(), "", mTheme);
      mIdEntry->OnChange = [this](const char* text)
      { mContent.element.id = text != nullptr ? text : ""; };
      AddChildControl(mIdEntry);

      mParameterMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mParameterMenu->SetEmptyLabel("(none)");
      mParameterMenu->OnChange = [this](const std::string& value)
      { mContent.element.parameter = value; };
      AddChildControl(mParameterMenu);

      mRightMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mRightMenu->SetEmptyLabel("(none)");
      mRightMenu->OnChange = [this](const std::string& value)
      { mContent.element.parameterRight = value; };
      AddChildControl(mRightMenu);

      mActionEntry = new TextEntryControl(IRECT(), "", mTheme, "action or exposed:<id>");
      mActionEntry->OnChange = [this](const char* text)
      { mContent.element.action = text != nullptr ? text : ""; };
      AddChildControl(mActionEntry);

      mAssetMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mAssetMenu->SetEmptyLabel("(none)");
      mAssetMenu->OnChange = [this](const std::string& value)
      { mContent.element.asset = value; };
      AddChildControl(mAssetMenu);

      mTextEntry = new TextEntryControl(IRECT(), "", mTheme);
      mTextEntry->OnChange = [this](const char* text)
      { mContent.element.text = text != nullptr ? text : ""; };
      AddChildControl(mTextEntry);

      mStyleMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mStyleMenu->OnChange = [this](const std::string& value)
      {
        for (int style = 0; style < UiStyleCount(mContent.element.type); ++style)
        {
          const char* name = UiStyleName(mContent.element.type, style);

          if (name != nullptr && value == name)
          {
            mContent.element.style = style;
            break;
          }
        }

        LayoutControls();
        SetDirty(false);
      };
      AddChildControl(mStyleMenu);

      mDesignMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mDesignMenu->SetItems({FootswitchDesignName(0), FootswitchDesignName(1),
                             FootswitchDesignName(2)});
      mDesignMenu->OnChange = [this](const std::string& value)
      {
        for (int design = 0; design < 3; ++design)
        {
          const char* name = FootswitchDesignName(design);

          if (name != nullptr && value == name)
          {
            mContent.element.design = design;
            break;
          }
        }
      };
      AddChildControl(mDesignMenu);

      mCenterFillMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mCenterFillMenu->SetItems({"Transparent", "Filled Background"});
      mCenterFillMenu->OnChange = [this](const std::string& value)
      { mContent.element.centerFill = value == "Filled Background"; };
      AddChildControl(mCenterFillMenu);

      mLedMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mLedMenu->SetItems({"No LED", "LED"});
      mLedMenu->OnChange = [this](const std::string& value)
      { mContent.element.led = value == "LED"; };
      AddChildControl(mLedMenu);

      std::vector<std::string> iconIds;

      for (int index = 0; index < UiIconCount(); ++index)
        iconIds.push_back(UiIconIdAt(index));

      mOffIconMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mOffIconMenu->SetEmptyLabel("(default)");
      mOffIconMenu->SetItems(iconIds);
      mOffIconMenu->OnChange = [this](const std::string& value)
      { mContent.element.offIcon = value; };
      AddChildControl(mOffIconMenu);

      mOnIconMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mOnIconMenu->SetEmptyLabel("(default)");
      mOnIconMenu->SetItems(iconIds);
      mOnIconMenu->OnChange = [this](const std::string& value)
      { mContent.element.onIcon = value; };
      AddChildControl(mOnIconMenu);

      mIconMenu = new MenuFieldControl(IRECT(), fieldText, mTheme);
      mIconMenu->SetEmptyLabel("(default)");
      mIconMenu->SetItems(iconIds);
      mIconMenu->OnChange = [this](const std::string& value)
      { mContent.element.icon = value; };
      AddChildControl(mIconMenu);

      const auto addOptionalNumberEntry =
        [this](TextEntryControl*& entry, const char* placeholder,
               std::optional<double> UiMeterSettings::*member)
      {
        entry = new TextEntryControl(IRECT(), "", mTheme, placeholder);
        entry->OnChange = [this, member](const char* text)
        {
          if (text == nullptr || *text == '\0')
          {
            (mContent.element.meter.*member).reset();
            return;
          }

          char* end = nullptr;
          const double parsed = std::strtod(text, &end);

          if (end == text || end == nullptr || *end != '\0' || !std::isfinite(parsed))
            return;

          mContent.element.meter.*member = parsed;
        };
        AddChildControl(entry);
      };

      addOptionalNumberEntry(mMeterLowEntry, "low dB", &UiMeterSettings::lowDb);
      addOptionalNumberEntry(mMeterHighEntry, "high dB", &UiMeterSettings::highDb);
      addOptionalNumberEntry(mMeterIdealLowEntry, "ideal low", &UiMeterSettings::idealLowDb);
      addOptionalNumberEntry(mMeterIdealHighEntry, "ideal high", &UiMeterSettings::idealHighDb);

      const auto addNumberEntry = [this](TextEntryControl*& entry, const char* placeholder,
                                         float UiElement::*member)
      {
        entry = new TextEntryControl(IRECT(), "", mTheme, placeholder);
        entry->OnChange = [this, member, placeholder](const char* text)
        {
          if (text == nullptr || *text == '\0')
            return;

          char* end = nullptr;
          const double parsed = std::strtod(text, &end);

          if (end == text || end == nullptr || *end != '\0' || !std::isfinite(parsed))
            return;

          double value = parsed;

          if (std::string(placeholder) == "W" || std::string(placeholder) == "H")
            value = std::max(1.0, value);

          mContent.element.*member = static_cast<float>(value);
        };
        AddChildControl(entry);
      };

      addNumberEntry(mXEntry, "X", &UiElement::x);
      addNumberEntry(mYEntry, "Y", &UiElement::y);
      addNumberEntry(mWEntry, "W", &UiElement::width);
      addNumberEntry(mHEntry, "H", &UiElement::height);

      const IRECT buttonRow = ButtonRowBounds();
      constexpr float kButtonWidth = 112.f;
      const IRECT confirmBounds(buttonRow.R - 2.f * kButtonWidth - 8.f, buttonRow.T,
                                buttonRow.R - kButtonWidth - 8.f, buttonRow.B);
      const IRECT cancelBounds(buttonRow.R - kButtonWidth, buttonRow.T, buttonRow.R,
                               buttonRow.B);
      mConfirmButton = new ActionButtonControl(
        confirmBounds, [this](::iplug::igraphics::IControl*) { Confirm(); }, "CREATE", mTheme,
        mTheme.accent, fieldText);
      AddChildControl(mConfirmButton);
      AddChildControl(new ActionButtonControl(
        cancelBounds, [this](::iplug::igraphics::IControl*) { Hide(true); }, "CANCEL", mTheme,
        mTheme.panel, fieldText));

      (void)labelText;
    });
  }

  void Show(Content content, ConfirmFunc onConfirm)
  {
    mContent = std::move(content);
    mOnConfirm = std::move(onConfirm);
    mEditing = mContent.editing;

    if (mConfirmButton != nullptr)
      mConfirmButton->SetLabel(mEditing ? "UPDATE" : "CREATE");

    mParameterMenu->SetItems(mContent.parameters);
    mRightMenu->SetItems(mContent.parameters);
    std::vector<std::string> assets = mContent.images;
    assets.insert(assets.begin(), "");
    mAssetMenu->SetItems(std::move(assets));

    if (mTypeList != nullptr)
      mTypeList->SetSelected(UiElementTypeName(mContent.element.type));

    SyncControls();
    LayoutControls();
    SetDirty(false);
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    DrawChrome(g);
    const IText titleText =
      IText(mTheme.textLarge, EAlign::Center, mTheme.text).WithFont(mTheme.fontDisplay);
    const IText bodyText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText labelText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    g.DrawText(titleText, mEditing ? "EDIT UI ELEMENT" : "ADD UI ELEMENT",
               IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 18.f, mPanelBounds.R - 20.f,
                     mPanelBounds.T + 44.f));
    g.DrawText(bodyText, mEditing ? "Change the element and choose UPDATE to apply."
                                  : "Choose a type and edit its properties, then choose CREATE.",
               IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 44.f, mPanelBounds.R - 20.f,
                     mPanelBounds.T + 60.f));

    const IRECT list = TypeListBounds();
    const IRECT right = PropertyBounds();
    g.DrawLine(mTheme.panelBorder, right.L - 10.f, list.T, right.L - 10.f,
               mPanelBounds.B - 58.f, nullptr, 1.f);
    g.DrawText(labelText, "TYPE", IRECT(list.L + 4.f, list.T - 18.f, list.R, list.T - 2.f));
    g.DrawText(labelText, "PROPERTIES",
               IRECT(right.L, right.T - 18.f, right.R, right.T - 2.f));

    for (const auto& [label, bounds] : mLabels)
      g.DrawText(labelText, label.c_str(), bounds);
  }

private:
  IRECT TypeListBounds() const
  {
    return IRECT(mPanelBounds.L + 16.f, mPanelBounds.T + 76.f, mPanelBounds.L + 196.f,
                 mPanelBounds.B - 58.f);
  }

  IRECT PropertyBounds() const
  {
    return IRECT(mPanelBounds.L + 212.f, mPanelBounds.T + 76.f, mPanelBounds.R - 16.f,
                 mPanelBounds.B - 58.f);
  }

  IRECT ButtonRowBounds() const
  {
    return IRECT(mPanelBounds.L + 16.f, mPanelBounds.B - 42.f, mPanelBounds.R - 16.f,
                 mPanelBounds.B - 12.f);
  }

  void Confirm()
  {
    if (mContent.element.id.empty())
      return;

    const UiElement result = mContent.element;
    const bool editing = mEditing;

    if (mOnConfirm)
      mOnConfirm(result, editing);

    Hide(true);
  }

  void SelectType(UiElementType type)
  {
    if (mContent.element.type == type)
      return;

    const UiElementSize size = DefaultUiElementSize(type);
    const float centerX = mContent.element.x + mContent.element.width * 0.5f;
    const float centerY = mContent.element.y + mContent.element.height * 0.5f;
    mContent.element.type = type;
    mContent.element.width = size.width;
    mContent.element.height = size.height;
    mContent.element.x = centerX - size.width * 0.5f;
    mContent.element.y = centerY - size.height * 0.5f;

    if (mContent.canvasWidth > 0.f)
      mContent.element.x = std::clamp(mContent.element.x, 0.f,
                                      std::max(0.f, mContent.canvasWidth - size.width));
    if (mContent.canvasHeight > 0.f)
      mContent.element.y = std::clamp(mContent.element.y, 0.f,
                                      std::max(0.f, mContent.canvasHeight - size.height));

    if (mContent.element.style >= UiStyleCount(type))
      mContent.element.style = 0;

    if (type != UiElementType::Footswitch)
    {
      mContent.element.design = 0;
      mContent.element.led = false;
    }

    if (type != UiElementType::Knob)
      mContent.element.centerFill = false;

    if (type != UiElementType::Toggle && type != UiElementType::IconToggle)
    {
      mContent.element.onIcon.clear();
      mContent.element.offIcon.clear();
    }

    if (type != UiElementType::IconButton)
      mContent.element.icon.clear();

    if (type != UiElementType::Meter)
      mContent.element.meter = {};

    if (type == UiElementType::Label || type == UiElementType::Panel ||
        type == UiElementType::Image || type == UiElementType::Button ||
        type == UiElementType::IconButton)
    {
      mContent.element.parameter.clear();
      mContent.element.parameterRight.clear();
    }

    SyncControls();
    LayoutControls();
    SetDirty(false);
  }

  void SyncControls()
  {
    const UiElement& element = mContent.element;
    mIdEntry->SetText(element.id.c_str());
    mParameterMenu->SetValue(element.parameter);
    mRightMenu->SetValue(element.parameterRight);
    mActionEntry->SetText(element.action.c_str());
    mAssetMenu->SetValue(element.asset);
    mTextEntry->SetText(element.text.c_str());

    std::vector<std::string> styles;

    for (int style = 0; style < UiStyleCount(element.type); ++style)
    {
      const char* name = UiStyleName(element.type, style);
      styles.push_back(name != nullptr ? name : "Default");
    }

    mStyleMenu->SetItems(std::move(styles));
    const char* currentStyle = UiStyleName(element.type, element.style);
    mStyleMenu->SetValue(currentStyle != nullptr ? currentStyle : "Default");

    const char* designName = FootswitchDesignName(element.design);
    mDesignMenu->SetValue(designName != nullptr ? designName : FootswitchDesignName(0));
    mCenterFillMenu->SetValue(element.centerFill ? "Filled Background" : "Transparent");
    mLedMenu->SetValue(element.led ? "LED" : "No LED");
    mOffIconMenu->SetValue(element.offIcon);
    mOnIconMenu->SetValue(element.onIcon);
    mIconMenu->SetValue(element.icon);

    const auto format = [](double value)
    {
      char text[32] = {};
      std::snprintf(text, sizeof(text), "%.6g", value);
      return std::string(text);
    };

    mMeterLowEntry->SetText(element.meter.lowDb ? format(*element.meter.lowDb).c_str() : "");
    mMeterHighEntry->SetText(element.meter.highDb ? format(*element.meter.highDb).c_str() : "");
    mMeterIdealLowEntry->SetText(element.meter.idealLowDb
                                   ? format(*element.meter.idealLowDb).c_str()
                                   : "");
    mMeterIdealHighEntry->SetText(element.meter.idealHighDb
                                    ? format(*element.meter.idealHighDb).c_str()
                                    : "");

    mXEntry->SetText(format(element.x).c_str());
    mYEntry->SetText(format(element.y).c_str());
    mWEntry->SetText(format(element.width).c_str());
    mHEntry->SetText(format(element.height).c_str());
  }

  void LayoutControls()
  {
    const UiElementType type = mContent.element.type;
    const IRECT right = PropertyBounds();
    mLabels.clear();

    const auto place = [this](::iplug::igraphics::IControl* control, const char* label,
                              IRECT& row)
    {
      const IRECT labelBounds(row.L, row.T, row.L + 74.f, row.T + 22.f);
      const IRECT controlBounds(row.L + 78.f, row.T, row.R, row.T + 24.f);
      mLabels.push_back({label, labelBounds});
      control->SetTargetAndDrawRECTs(controlBounds);
      control->Hide(false);
      row = row.GetReducedFromTop(28.f);
    };

    const auto hide = [](::iplug::igraphics::IControl* control) { control->Hide(true); };

    hide(mParameterMenu);
    hide(mRightMenu);
    hide(mActionEntry);
    hide(mAssetMenu);
    hide(mTextEntry);
    hide(mStyleMenu);
    hide(mDesignMenu);
    hide(mCenterFillMenu);
    hide(mLedMenu);
    hide(mOffIconMenu);
    hide(mOnIconMenu);
    hide(mIconMenu);
    hide(mMeterLowEntry);
    hide(mMeterHighEntry);
    hide(mMeterIdealLowEntry);
    hide(mMeterIdealHighEntry);
    hide(mXEntry);
    hide(mYEntry);
    hide(mWEntry);
    hide(mHEntry);

    IRECT row = right;
    place(mIdEntry, "Id", row);

    const bool actionFootswitch =
      type == UiElementType::Footswitch && mContent.element.style == 1;

    if (type != UiElementType::Label && type != UiElementType::Panel &&
        type != UiElementType::Image && type != UiElementType::Button &&
        type != UiElementType::IconButton && !actionFootswitch)
      place(mParameterMenu, "Parameter", row);

    if (type == UiElementType::Meter || type == UiElementType::Tuner)
      place(mRightMenu, "Right", row);
    else if (type == UiElementType::Button || type == UiElementType::IconButton ||
             actionFootswitch)
      place(mActionEntry, "Action", row);
    else if (type == UiElementType::Image)
      place(mAssetMenu, "Asset", row);

    if (type != UiElementType::Image && type != UiElementType::IconButton)
      place(mTextEntry, "Text", row);

    if (type != UiElementType::IconButton)
      place(mStyleMenu, "Style", row);

    if (type == UiElementType::Footswitch)
    {
      place(mDesignMenu, "Design", row);
      place(mLedMenu, "LED", row);
    }
    else if (type == UiElementType::Knob)
    {
      place(mCenterFillMenu, "Centre", row);
    }
    else if (type == UiElementType::IconButton)
    {
      place(mIconMenu, "Icon", row);
    }
    else if (type == UiElementType::IconToggle ||
             (type == UiElementType::Toggle && mContent.element.style == 2))
    {
      place(mOffIconMenu, "Off icon", row);
      place(mOnIconMenu, "On icon", row);
    }
    else if (type == UiElementType::Meter)
    {
      place(mMeterLowEntry, "Low dB", row);
      place(mMeterHighEntry, "High dB", row);
      place(mMeterIdealLowEntry, "Ideal low", row);
      place(mMeterIdealHighEntry, "Ideal high", row);
    }

    // Position row: X and Y side by side.
    {
      const IRECT labelBounds(row.L, row.T, row.L + 74.f, row.T + 22.f);
      mLabels.push_back({"Position", labelBounds});
      const float controlLeft = row.L + 78.f;
      const float width = (row.R - controlLeft - 6.f) * 0.5f;
      mXEntry->SetTargetAndDrawRECTs(
        IRECT(controlLeft, row.T, controlLeft + width, row.T + 24.f));
      mYEntry->SetTargetAndDrawRECTs(
        IRECT(controlLeft + width + 6.f, row.T, row.R, row.T + 24.f));
      mXEntry->Hide(false);
      mYEntry->Hide(false);
      row = row.GetReducedFromTop(28.f);
    }

    // Size row: W and H side by side.
    {
      const IRECT labelBounds(row.L, row.T, row.L + 74.f, row.T + 22.f);
      mLabels.push_back({"Size", labelBounds});
      const float controlLeft = row.L + 78.f;
      const float width = (row.R - controlLeft - 6.f) * 0.5f;
      mWEntry->SetTargetAndDrawRECTs(
        IRECT(controlLeft, row.T, controlLeft + width, row.T + 24.f));
      mHEntry->SetTargetAndDrawRECTs(
        IRECT(controlLeft + width + 6.f, row.T, row.R, row.T + 24.f));
      mWEntry->Hide(false);
      mHEntry->Hide(false);
    }
  }

  const Theme& mTheme;
  Content mContent;
  ConfirmFunc mOnConfirm;
  bool mEditing = false;
  std::vector<std::pair<std::string, IRECT>> mLabels;
  ListControl* mTypeList = nullptr;
  TextEntryControl* mIdEntry = nullptr;
  MenuFieldControl* mParameterMenu = nullptr;
  MenuFieldControl* mRightMenu = nullptr;
  TextEntryControl* mActionEntry = nullptr;
  MenuFieldControl* mAssetMenu = nullptr;
  TextEntryControl* mTextEntry = nullptr;
  MenuFieldControl* mStyleMenu = nullptr;
  MenuFieldControl* mDesignMenu = nullptr;
  MenuFieldControl* mCenterFillMenu = nullptr;
  MenuFieldControl* mLedMenu = nullptr;
  MenuFieldControl* mOffIconMenu = nullptr;
  MenuFieldControl* mOnIconMenu = nullptr;
  MenuFieldControl* mIconMenu = nullptr;
  TextEntryControl* mMeterLowEntry = nullptr;
  TextEntryControl* mMeterHighEntry = nullptr;
  TextEntryControl* mMeterIdealLowEntry = nullptr;
  TextEntryControl* mMeterIdealHighEntry = nullptr;
  TextEntryControl* mXEntry = nullptr;
  TextEntryControl* mYEntry = nullptr;
  TextEntryControl* mWEntry = nullptr;
  TextEntryControl* mHEntry = nullptr;
  ActionButtonControl* mConfirmButton = nullptr;
};

/** File card used by the New Project dialog: shows the chosen lab file and
 *  asks the host to open the picker when clicked. */
class LabFilePickerControl final : public IControl
{
public:
  LabFilePickerControl(const IRECT& bounds, const Theme& theme)
  : IControl(bounds)
  , mTheme(theme)
  {
  }

  void SetFile(const std::filesystem::path& file)
  {
    mFile = file;
    SetDirty(false);
  }

  std::function<void()> OnClick;

  void Draw(IGraphics& g) override
  {
    const bool hasFile = !mFile.empty();
    g.FillRoundRect(mTheme.background, mRECT, 4.f);
    g.DrawRoundRect(mMouseIsOver ? mTheme.accent : mTheme.panelBorder, mRECT, 4.f, nullptr,
                    mMouseIsOver ? 2.f : 1.f);

    const IRECT icon(mRECT.L + 8.f, mRECT.T, mRECT.L + 44.f, mRECT.B);
    g.DrawText(IText(mTheme.textLarge, EAlign::Center,
                     hasFile ? mTheme.accent : mTheme.dimText)
                 .WithFont(kRemixIconFont),
               kIconRiFolderOpenLine, icon);

    const IRECT text(mRECT.L + 50.f, mRECT.T + 8.f, mRECT.R - 12.f, mRECT.B - 8.f);

    if (!hasFile)
    {
      g.DrawText(IText(mTheme.textNormal, EAlign::Near, mTheme.dimText)
                   .WithFont(mTheme.fontBody),
                 "Choose a .galahlab.json graph file...", text);
      return;
    }

    const IText nameStyle =
      IText(mTheme.textNormal, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
    const IText pathStyle =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IRECT nameRect(text.L, text.T, text.R, text.T + 20.f);
    const IRECT pathRect(text.L, text.T + 22.f, text.R, text.B);
    const std::string name = mFile.filename().string();
    const std::string folder = mFile.parent_path().string();
    g.DrawText(nameStyle, FitText(g, name.c_str(), nameStyle, nameRect.W()).Get(), nameRect);
    g.DrawText(pathStyle, FitText(g, folder.c_str(), pathStyle, pathRect.W()).Get(), pathRect);
  }

  void OnMouseDown(float x, float y, const IMouseMod& mod) override
  {
    if (!mod.L || !mRECT.Contains(x, y))
      return;

    if (OnClick)
      OnClick();
  }

  void OnMouseOver(float x, float y, const IMouseMod& mod) override
  {
    IControl::OnMouseOver(x, y, mod);
    SetDirty(false);
  }

  void OnMouseOut() override
  {
    IControl::OnMouseOut();
    SetDirty(false);
  }

private:
  const Theme& mTheme;
  std::filesystem::path mFile;
};

/**
 * Initializes a studio project from a GalahLab graph: the user picks the main
 * `.galahlab.json` file, its referenced lab files and adjacent resources/
 * folder are imported, and the product metadata is seeded before CREATE.
 */
class NewProjectModal final : public ModalPopupControl
{
public:
  using CreateFunc =
    std::function<void(galah::iplug::StudioProject, const std::filesystem::path&)>;

  NewProjectModal(const IRECT& bounds, const IRECT& panelBounds, const Theme& theme)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  {
    SetIgnoreMouse(false);
    SetEscapeAction([this]() { Hide(true); });
    SetDefaultAction([this]()
    {
      if (mValid)
        Confirm();
    });
    SetAttachFunc([this](IContainerBase*, const IRECT&)
    {
      mPicker = new LabFilePickerControl(PickerBounds(), mTheme);
      mPicker->OnClick = [this]() { Browse(); };
      AddChildControl(mPicker);

      mNameEntry = new TextEntryControl(FieldBounds(0), "", mTheme);
      mNameEntry->OnChange = [this](const char* text)
      {
        mDraft.Product().name = text != nullptr ? text : "";
        SyncValidity();
      };
      AddChildControl(mNameEntry);

      mMfrEntry = new TextEntryControl(FieldBounds(1), "", mTheme);
      mMfrEntry->OnChange = [this](const char* text)
      {
        mDraft.Product().manufacturer = text != nullptr ? text : "";
        SyncValidity();
      };
      AddChildControl(mMfrEntry);

      mIdEntry = new TextEntryControl(FieldBounds(2), "", mTheme);
      mIdEntry->OnChange = [this](const char* text)
      {
        mDraft.Product().uniqueId =
          std::string(text != nullptr ? text : "").substr(0, 4);
        SyncValidity();
      };
      AddChildControl(mIdEntry);

      mVersionEntry = new TextEntryControl(FieldBounds(3), "", mTheme);
      mVersionEntry->OnChange = [this](const char* text)
      {
        mDraft.Product().version = text != nullptr ? text : "";
        SyncValidity();
      };
      AddChildControl(mVersionEntry);

      const IRECT buttonRow = ButtonRowBounds();
      constexpr float kButtonWidth = 112.f;
      const IRECT confirmBounds(buttonRow.R - 2.f * kButtonWidth - 8.f, buttonRow.T,
                                buttonRow.R - kButtonWidth - 8.f, buttonRow.B);
      const IRECT cancelBounds(buttonRow.R - kButtonWidth, buttonRow.T, buttonRow.R,
                               buttonRow.B);
      mConfirmButton = new ActionButtonControl(
        confirmBounds, [this](IControl*) { Confirm(); }, "CREATE", mTheme, mTheme.accent,
        IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody));
      AddChildControl(mConfirmButton);
      AddChildControl(new ActionButtonControl(
        cancelBounds, [this](IControl*) { Hide(true); }, "CANCEL", mTheme, mTheme.panel,
        IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody)));
    });
  }

  void Show(CreateFunc onConfirm, const std::string& initialLab = {})
  {
    mOnConfirm = onConfirm;
    mFile.clear();
    mImportOk = false;
    mValid = false;
    mError.clear();
    mDraft = {};
    mDraft.Product().name = "Product";
    mDraft.Product().manufacturer = "Koalatee Audio";
    mDraft.Product().uniqueId = "Prdt";
    mDraft.Product().version = "0.1.0";

    if (mPicker != nullptr)
      mPicker->SetFile({});

    SyncFields();
    SetFieldsEnabled(false);

    if (!initialLab.empty())
      LoadLab(std::filesystem::path(initialLab));

    SyncValidity();
    SetDirty(false);
  }

  void Draw(IGraphics& g) override
  {
    DrawChrome(g);
    const IText titleText =
      IText(mTheme.textLarge, EAlign::Center, mTheme.text).WithFont(mTheme.fontDisplay);
    const IText bodyText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText sectionText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText labelText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    g.DrawText(titleText, "NEW PROJECT",
               IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 16.f, mPanelBounds.R - 20.f,
                     mPanelBounds.T + 44.f));
    g.DrawText(bodyText,
               "Start a product from a GalahLab graph; its referenced labs and resources are included.",
               IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 44.f, mPanelBounds.R - 20.f,
                     mPanelBounds.T + 60.f));

    const IRECT inner = InnerBounds();
    g.DrawText(sectionText, "LAB FILE",
               IRECT(inner.L + 4.f, mPanelBounds.T + 78.f, inner.R, mPanelBounds.T + 94.f));
    g.DrawText(sectionText, "PRODUCT",
               IRECT(inner.L + 4.f, mPanelBounds.T + 262.f, inner.R, mPanelBounds.T + 278.f));

    static const char* const kFieldLabels[] = {"Name", "Manufacturer", "ID", "Version"};

    for (int row = 0; row < 4; ++row)
    {
      const IRECT bounds = FieldBounds(row);
      g.DrawText(labelText, kFieldLabels[row],
                 IRECT(inner.L, bounds.T, bounds.L - 10.f, bounds.B));
    }

    const IText summaryStyle =
      IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
    const IText detailStyle =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const float summaryTop = mPanelBounds.T + 168.f;

    if (mFile.empty())
    {
      g.DrawText(summaryStyle, "No lab file selected.",
                 IRECT(inner.L, summaryTop, inner.R, summaryTop + 20.f));
      g.DrawText(detailStyle,
                 "Pick a .galahlab.json graph; referenced lab files and the adjacent resources/ folder are imported automatically.",
                 IRECT(inner.L, summaryTop + 22.f, inner.R, summaryTop + 42.f));
    }
    else if (!mImportOk)
    {
      const std::string failed = "Could not import " + mFile.filename().string() + ".";
      g.DrawText(summaryStyle, failed.c_str(),
                 IRECT(inner.L, summaryTop, inner.R, summaryTop + 20.f));
    }
    else
    {
      const galah::GraphDesc& graph = mDraft.Graph().Description();
      const std::size_t exposed = mDraft.Graph().ExposedParameters().size();
      const std::string summary = std::to_string(graph.nodes.size()) + " nodes, " +
                                  std::to_string(exposed) + " exposed parameters";
      g.DrawText(summaryStyle, FitText(g, summary.c_str(), summaryStyle, inner.W()).Get(),
                 IRECT(inner.L, summaryTop, inner.R, summaryTop + 20.f));

      std::string labsText = "Referenced labs: none";

      if (!mDraft.Labs().empty())
      {
        labsText = "Referenced labs (" + std::to_string(mDraft.Labs().size()) + "): ";

        for (const auto& [path, bytes] : mDraft.Labs())
        {
          (void)bytes;

          if (labsText.back() != ':' && labsText.back() != ' ')
            labsText += ", ";

          labsText += path;
        }
      }

      g.DrawText(detailStyle, FitText(g, labsText.c_str(), detailStyle, inner.W()).Get(),
                 IRECT(inner.L, summaryTop + 22.f, inner.R, summaryTop + 42.f));

      const std::string resourcesText =
        mDraft.Resources().empty()
          ? std::string("Resources: none")
          : "Resources (" + std::to_string(mDraft.Resources().size()) +
              " files): imported from resources/";
      g.DrawText(detailStyle, FitText(g, resourcesText.c_str(), detailStyle, inner.W()).Get(),
                 IRECT(inner.L, summaryTop + 44.f, inner.R, summaryTop + 64.f));
    }

    if (!mError.empty())
    {
      const IText errorStyle =
        IText(mTheme.textSmall, EAlign::Near, mTheme.danger).WithFont(mTheme.fontBody);
      g.DrawText(errorStyle, FitText(g, mError.c_str(), errorStyle, inner.W()).Get(),
                 IRECT(inner.L, summaryTop + 68.f, inner.R, summaryTop + 88.f));
    }
  }

private:
  IRECT InnerBounds() const
  {
    return IRECT(mPanelBounds.L + 28.f, mPanelBounds.T, mPanelBounds.R - 28.f,
                 mPanelBounds.B);
  }

  IRECT PickerBounds() const
  {
    const IRECT inner = InnerBounds();
    return IRECT(inner.L, mPanelBounds.T + 98.f, inner.R, mPanelBounds.T + 158.f);
  }

  IRECT FieldBounds(int row) const
  {
    const IRECT inner = InnerBounds();
    const float top = mPanelBounds.T + 284.f + 30.f * static_cast<float>(row);
    return IRECT(inner.L + 108.f, top, inner.R, top + 26.f);
  }

  IRECT ButtonRowBounds() const
  {
    return IRECT(mPanelBounds.L + 28.f, mPanelBounds.B - 42.f, mPanelBounds.R - 28.f,
                 mPanelBounds.B - 12.f);
  }

  void SetFieldsEnabled(bool enabled)
  {
    for (TextEntryControl* entry : {mNameEntry, mMfrEntry, mIdEntry, mVersionEntry})
    {
      if (entry != nullptr)
        entry->SetDisabled(!enabled);
    }
  }

  void SyncFields()
  {
    if (mNameEntry != nullptr)
      mNameEntry->SetText(mDraft.Product().name.c_str());

    if (mMfrEntry != nullptr)
      mMfrEntry->SetText(mDraft.Product().manufacturer.c_str());

    if (mIdEntry != nullptr)
      mIdEntry->SetText(mDraft.Product().uniqueId.c_str());

    if (mVersionEntry != nullptr)
      mVersionEntry->SetText(mDraft.Product().version.c_str());
  }

  void Browse()
  {
    IGraphics* ui = GetUI();

    if (ui == nullptr)
      return;

    WDL_String fileName("graph.galahlab.json");
    WDL_String path;

    if (!mFile.empty())
    {
      fileName.Set(mFile.filename().string().c_str());
      path.Set(mFile.parent_path().string().c_str());
    }

    ui->PromptForFile(
      fileName, path, EFileAction::Open, "json",
      [this](const WDL_String& chosenName, const WDL_String& chosenPath)
      {
        if (chosenName.GetLength() == 0)
          return;

        LoadLab(galah::iplug::ResolveDialogPath(chosenName, chosenPath));
      });
  }

  void LoadLab(const std::filesystem::path& file)
  {
    mFile = file;
    mImportOk = false;
    mError.clear();

    galah::iplug::StudioProject loaded;
    std::string error;

    if (!ImportLabProject(file, loaded, error))
    {
      mDraft = {};
      mDraft.Product().name = "Product";
      mDraft.Product().manufacturer = "Koalatee Audio";
      mDraft.Product().uniqueId = "Prdt";
      mDraft.Product().version = "0.1.0";
      mError = error;
      if (mPicker != nullptr)
        mPicker->SetFile(file);
      SetFieldsEnabled(false);
      SyncFields();
      SyncValidity();
      return;
    }

    loaded.Product().name = file.stem().stem().string();
    loaded.Product().manufacturer = "Koalatee Audio";
    loaded.Product().uniqueId = "Prdt";
    loaded.Product().version = "0.1.0";
    mDraft = std::move(loaded);
    mImportOk = true;

    if (mPicker != nullptr)
      mPicker->SetFile(file);

    SetFieldsEnabled(true);
    SyncFields();
    SyncValidity();
  }

  void SyncValidity()
  {
    std::vector<galah::ProductError> errors;

    if (!mImportOk)
    {
      // LoadLab records an import error; the untouched blank state stays calm.
    }
    else if (!galah::ValidateProductMetadata(mDraft.Product(), errors))
    {
      mError = errors.empty() ? "invalid product metadata" : errors.front().message;
    }
    else
    {
      mError.clear();
    }

    mValid = mImportOk && mError.empty();

    if (mConfirmButton != nullptr)
    {
      mConfirmButton->SetDisabled(!mValid);
      mConfirmButton->SetColor(mValid ? mTheme.accent : mTheme.header);
    }

    SetDirty(false);
  }

  void Confirm()
  {
    if (!mValid)
      return;

    galah::iplug::StudioProject result = std::move(mDraft);
    const std::filesystem::path file = mFile;
    mValid = false;

    if (mOnConfirm)
      mOnConfirm(std::move(result), file);

    Hide(true);
  }

  const Theme& mTheme;
  CreateFunc mOnConfirm;
  galah::iplug::StudioProject mDraft;
  std::filesystem::path mFile;
  std::string mError;
  bool mImportOk = false;
  bool mValid = false;
  LabFilePickerControl* mPicker = nullptr;
  TextEntryControl* mNameEntry = nullptr;
  TextEntryControl* mMfrEntry = nullptr;
  TextEntryControl* mIdEntry = nullptr;
  TextEntryControl* mVersionEntry = nullptr;
  ActionButtonControl* mConfirmButton = nullptr;
};

/**
 * Manages the product archive's bundled NAM/IR resources and assigns a
 * default to each main-graph loader node. Resource bytes live in the studio
 * archive's resources/ map; loader defaults stay in the graph document's
 * opaque state (`state["default"] = "resources/<key>"`).
 */
class ResourcesModal final : public ModalPopupControl
{
public:
  struct LoaderEntry
  {
    std::uint64_t nodeId = 0;
    std::string typeId;
    std::string extension;
    std::string defaultPath;
  };

  struct Content
  {
    std::vector<std::string> resources;
    std::vector<LoaderEntry> loaders;
  };

  struct Actions
  {
    std::function<Content()> refresh;
    std::function<std::string(const std::filesystem::path&)> addResource;
    std::function<void(const std::string&)> removeResource;
    std::function<void(std::uint64_t, const std::string&)> assignDefault;
  };

  ResourcesModal(const IRECT& bounds, const IRECT& panelBounds, const Theme& theme,
                 Actions actions)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  , mActions(std::move(actions))
  {
    SetIgnoreMouse(false);
    SetEscapeAction([this]() { Hide(true); });
    SetAttachFunc([this](IContainerBase*, const IRECT&) { AttachControls(); });
  }

  void Show()
  {
    mContent = mActions.refresh ? mActions.refresh() : Content{};
    mSelected.clear();
    mError.clear();
    SyncContent();
  }

  void Draw(IGraphics& g) override
  {
    DrawChrome(g);
    const IText titleText =
      IText(mTheme.textLarge, EAlign::Center, mTheme.text).WithFont(mTheme.fontDisplay);
    const IText sectionText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText bodyText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);
    g.DrawText(titleText, "RESOURCES",
               IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 14.f, mPanelBounds.R - 20.f,
                     mPanelBounds.T + 44.f));
    g.DrawText(sectionText, "ARCHIVE FILES (NAM / WAV)",
               IRECT(Inner().L, mPanelBounds.T + 58.f, Inner().R, mPanelBounds.T + 74.f));

    if (mContent.resources.empty())
      g.DrawText(bodyText, "No bundled model or IR files yet. Use ADD to copy one into the archive.",
                 ListBounds());

    g.DrawText(sectionText, "LOADER DEFAULTS",
               IRECT(Inner().L, mPanelBounds.T + 254.f, Inner().R, mPanelBounds.T + 270.f));

    if (mContent.loaders.empty())
    {
      g.DrawText(bodyText, "No nam_loader or ir_loader nodes in the main graph.",
                 IRECT(Inner().L, mPanelBounds.T + 280.f, Inner().R, mPanelBounds.T + 298.f));
    }
    else
    {
      for (std::size_t index = 0; index < mContent.loaders.size(); ++index)
      {
        const IRECT row = LoaderRowBounds(static_cast<int>(index));
        const LoaderEntry& loader = mContent.loaders[index];
        const std::string label =
          loader.typeId + " #" + std::to_string(loader.nodeId);
        g.DrawText(bodyText, FitText(g, label.c_str(), bodyText, row.W() * 0.45f).Get(),
                   IRECT(row.L, row.T, row.MW(), row.B));
      }
    }

    if (!mError.empty())
    {
      const IText errorText =
        IText(mTheme.textSmall, EAlign::Near, mTheme.danger).WithFont(mTheme.fontBody);
      g.DrawText(errorText, FitText(g, mError.c_str(), errorText, Inner().W()).Get(),
                 IRECT(Inner().L, mPanelBounds.B - 30.f, Inner().R, mPanelBounds.B - 10.f));
    }
  }

private:
  IRECT Inner() const
  {
    return IRECT(mPanelBounds.L + 24.f, mPanelBounds.T, mPanelBounds.R - 24.f, mPanelBounds.B);
  }

  IRECT ListBounds() const
  {
    return IRECT(Inner().L, mPanelBounds.T + 80.f, Inner().R, mPanelBounds.T + 212.f);
  }

  IRECT AddButtonBounds() const
  {
    const IRECT inner = Inner();
    const float top = mPanelBounds.T + 220.f;
    return IRECT(inner.L, top, inner.L + 120.f, top + 24.f);
  }

  IRECT RemoveButtonBounds() const
  {
    const IRECT add = AddButtonBounds();
    return IRECT(add.R + 8.f, add.T, add.R + 116.f, add.B);
  }

  IRECT LoaderRowBounds(int index) const
  {
    const float top = mPanelBounds.T + 280.f + 28.f * static_cast<float>(index);
    return IRECT(Inner().L, top, Inner().R, top + 24.f);
  }

  void AttachControls()
  {
    const IText buttonText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);
    AddChildControl(new ActionButtonControl(
      AddButtonBounds(), [this](IControl*) { BrowseAdd(); }, "ADD", mTheme, mTheme.accent,
      buttonText));
    mRemoveButton = new ActionButtonControl(
      RemoveButtonBounds(), [this](IControl*) { RemoveSelected(); }, "REMOVE", mTheme,
      mTheme.panel, buttonText);
    AddChildControl(mRemoveButton);

    mList = new ListControl(ListBounds(), mTheme, {}, kRemixIconFont);
    mList->OnSelect = [this](const std::string& id)
    {
      mSelected = id;

      if (mRemoveButton != nullptr)
        mRemoveButton->SetDisabled(id.empty());
    };
    AddChildControl(mList);
  }

  void SyncContent()
  {
    if (mList != nullptr)
    {
      std::vector<ListItem> items;
      items.reserve(mContent.resources.size());

      for (const std::string& path : mContent.resources)
        items.push_back({path, path, "", false, ""});

      mList->SetItems(std::move(items));
      mList->SetSelected(mSelected);
    }

    if (mRemoveButton != nullptr)
      mRemoveButton->SetDisabled(mSelected.empty());

    RebuildLoaderMenus();
  }

  void RebuildLoaderMenus()
  {
    if (mList == nullptr || GetUI() == nullptr)
      return;

    for (MenuFieldControl* menu : mLoaderMenus)
    {
      if (menu != nullptr)
        RemoveChildControl(menu);
    }

    mLoaderMenus.clear();
    const IText fieldText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);

    for (std::size_t index = 0; index < mContent.loaders.size(); ++index)
    {
      const LoaderEntry& loader = mContent.loaders[index];
      const IRECT row = LoaderRowBounds(static_cast<int>(index));
      const IRECT menuBounds(row.MW(), row.T, row.R, row.B);
      auto* menu = new MenuFieldControl(menuBounds, fieldText, mTheme);
      std::vector<std::string> items{"(none)"};
      const std::string suffix = "." + loader.extension;

      for (const std::string& resource : mContent.resources)
      {
        if (Lowercase(std::filesystem::path(resource).extension().string()) == suffix)
          items.push_back("resources/" + resource);
      }

      const std::string value =
        loader.defaultPath.empty() ? std::string("(none)") : loader.defaultPath;

      if (value != "(none)" &&
          std::find(items.begin(), items.end(), value) == items.end())
        items.push_back(value);

      menu->SetItems(std::move(items));
      menu->SetValue(value);
      menu->OnChange = [this, nodeId = loader.nodeId](const std::string& chosen)
      {
        if (mActions.assignDefault)
          mActions.assignDefault(nodeId, chosen == "(none)" ? std::string() : chosen);
      };
      AddChildControl(menu);
      mLoaderMenus.push_back(menu);
    }
  }

  void BrowseAdd()
  {
    IGraphics* ui = GetUI();

    if (ui == nullptr)
      return;

    WDL_String fileName;
    WDL_String path;
    ui->PromptForFile(
      fileName, path, EFileAction::Open, "nam wav",
      [this](const WDL_String& chosenName, const WDL_String& chosenPath)
      {
        if (chosenName.GetLength() == 0)
          return;

        const std::filesystem::path file =
          galah::iplug::ResolveDialogPath(chosenName, chosenPath);
        mError = mActions.addResource ? mActions.addResource(file) : std::string();

        if (mError.empty())
        {
          mContent = mActions.refresh ? mActions.refresh() : Content{};
          SyncContent();
        }

        SetDirty(false);
      });
  }

  void RemoveSelected()
  {
    if (mSelected.empty())
      return;

    const std::string key = mSelected;
    mSelected.clear();

    if (mActions.removeResource)
      mActions.removeResource(key);

    mContent = mActions.refresh ? mActions.refresh() : Content{};
    SyncContent();
    SetDirty(false);
  }

  const Theme& mTheme;
  Actions mActions;
  Content mContent;
  std::string mSelected;
  std::string mError;
  ListControl* mList = nullptr;
  ActionButtonControl* mRemoveButton = nullptr;
  std::vector<MenuFieldControl*> mLoaderMenus;
};

ResourcesModal::Content MakeResourcesContent(const galah::iplug::StudioProject& project)
{
  using Content = ResourcesModal::Content;
  Content content;

  for (const auto& [path, bytes] : project.Resources())
  {
    (void)bytes;
    const std::string extension = Lowercase(std::filesystem::path(path).extension().string());

    if (extension != ".nam" && extension != ".wav")
      continue;

    content.resources.push_back(path);
  }

  std::sort(content.resources.begin(), content.resources.end());

  for (const galah::NodeDesc& node : project.Graph().Description().nodes)
  {
    if (node.typeId != "nam_loader" && node.typeId != "ir_loader")
      continue;

    ResourcesModal::LoaderEntry entry;
    entry.nodeId = node.id;
    entry.typeId = node.typeId;
    entry.extension = node.typeId == "nam_loader" ? "nam" : "wav";
    const auto it = node.state.find("default");

    if (it != node.state.end())
      entry.defaultPath = it->second;

    content.loaders.push_back(std::move(entry));
  }

  return content;
}
} // namespace galah::iplug

GalahStudio::GalahStudio(const InstanceInfo& info)
: iplug::Plugin(info, MakeConfig(kNumParams, kNumPresets))
, mTheme(galah::iplug::DefaultLightTheme())
{
  GetParam(kOutputGain)->InitDouble("Output", 0.0, -60.0, 12.0, 0.1, "dB");

  // Preview slots: re-initialized from the exposed parameters when the
  // preview tab is laid out, so the real kit controls can bind to them.
  for (int index = kPreviewParameter; index < kPreviewParameterEnd; ++index)
    GetParam(index)->InitDouble("Preview", 0.0, 0.0, 1.0, 0.001, "");



  mProject.Product().name = "Product";
  mProject.Product().manufacturer = "Koalatee Audio";
  mProject.Product().uniqueId = "Prdt";

  // Start with a playable in -> gain -> out chain.
  const std::uint64_t initial = mDocument.AddNode("gain", {180.f, 120.f});
  mDocument.SetParameter(initial, "gain", 1.0);
  mDocument.SetGraphInput(initial, 0);
  mDocument.SetGraphOutput(initial, 0);
  mDocument.Select(initial);

  // Startup hooks for scripts/captures.
  if (const char* path = std::getenv("GALAH_STUDIO_ARCHIVE"))
  {
    std::string error;

    if (!mProject.LoadArchiveFile(path, error))
      DBGMSG("startup archive: %s\n", error.c_str());
    else
      mDocumentPath = path;
  }
  else if (const char* path = std::getenv("GALAH_STUDIO_LAB"))
  {
    std::string error;

    if (!LoadLabFile(path, error))
      DBGMSG("startup lab: %s\n", error.c_str());
    else
      mDocumentPath = path;
  }

  if (const char* tab = std::getenv("GALAH_STUDIO_TAB"))
  {
    if (std::string(tab) == "layout")
      mPreviewLayout = true;
  }

  if (std::getenv("GALAH_STUDIO_LAYOUT") != nullptr)
    mPreviewLayout = true;

  if (std::getenv("GALAH_STUDIO_LIVE") != nullptr)
    mPreviewLayout = false;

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
    // The sidebar divider input control is also retained so dragging it can
    // drive live layout rebuilds without losing mouse capture.
    if (pGraphics->NControls() == 0)
    {
      pGraphics->AttachCornerResizer(EUIResizerMode::Size, true, COLOR_TRANSLUCENT, COLOR_BLACK,
                                     COLOR_BLACK, kCornerResizerSize);
      mSidebarDividerInput = nullptr;
    }
    else
    {
      for (int index = pGraphics->NControls() - 1; index >= 0; --index)
      {
        IControl* control = pGraphics->GetControl(index);

        if (control != mSidebarDividerInput)
          pGraphics->RemoveControl(index);
      }
    }

    mModalStack.Clear();
    mConfirm = nullptr;
    mThemeModal = nullptr;
    mNewProjectModal = nullptr;
    mElementEditor = nullptr;
    mResourcesModal = nullptr;
    mUiElementList = nullptr;
    mInputButton = nullptr;
    mPreviewMeters.clear();
    mPreviewTuners.clear();
    mPreviewAttached.clear();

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
    pGraphics->LoadFont(galah::iplug::kFontaudioFont, FONTAUDIO_FN);
    const IBitmap badge = pGraphics->LoadBitmap(GALAH_BADGE_FN);

    // In-app pop-up menus, styled to the theme instead of iPlug's white default.
    pGraphics->AttachPopupMenuControl();
    // Drawn text entry, so editing uses the theme's field colors instead of the
    // platform's white edit box.
    pGraphics->AttachTextEntryControl();

    // Global undo/redo shortcuts; an open text entry keeps its own undo.
    pGraphics->SetKeyHandlerFunc(
      [this, pGraphics](const IKeyPress& key, bool isUp)
      {
        if (isUp || !key.C || pGraphics->GetControlInTextEntry() != nullptr)
          return false;

        if (key.VK == ::iplug::kVK_Z)
        {
          key.S ? Redo() : Undo();
          return true;
        }

        if (key.VK == ::iplug::kVK_Y)
        {
          Redo();
          return true;
        }

        return false;
      });

    if (IPopupMenuControl* popup = pGraphics->GetPopupMenuControl())
      galah::iplug::ThemePopupMenu(*popup, theme);

    const IRECT bounds = pGraphics->GetBounds();
    const IRECT header = bounds.GetFromTop(kHeaderHeight);
    const IRECT footer = galah::iplug::ProductFooterBounds(bounds, theme);
    const IRECT footerControls(bounds.L, bounds.T, bounds.R - kCornerResizerSize, bounds.B);
    const IRECT body = StudioBodyBounds(bounds, theme);
    const float maxSidebarWidth = std::max(kMinSidebarWidth, body.W() * 0.5f);
    mSidebarWidth = std::clamp(mSidebarWidth, kMinSidebarWidth, maxSidebarWidth);
    const IRECT sidebar = body.GetFromLeft(mSidebarWidth);
    const IRECT canvas = body.GetReducedFromLeft(mSidebarWidth + kSidebarGap);
    const float dividerCenterX = body.L + mSidebarWidth + kSidebarGap * 0.5f;
    const float minCenterX = body.L + kMinSidebarWidth + kSidebarGap * 0.5f;
    const float maxCenterX = body.L + maxSidebarWidth + kSidebarGap * 0.5f;

    // The divider's mouse handle lives for the whole editor session; the
    // rest of the layout is rebuilt around it during a drag.
    SidebarResizeInputControl* sidebarInput = nullptr;

    if (mSidebarDividerInput == nullptr)
    {
      auto* input = new SidebarResizeInputControl(
        body,
        [this](float centerX)
        {
          IGraphics* ui = GetUI();

          if (ui == nullptr)
            return;

          const IRECT currentBody = StudioBodyBounds(ui->GetBounds(), mTheme);
          const float maxWidth = std::max(kMinSidebarWidth, currentBody.W() * 0.5f);
          const float width = std::clamp(centerX - currentBody.L - kSidebarGap * 0.5f,
                                         kMinSidebarWidth, maxWidth);

          if (std::abs(width - mSidebarWidth) < 0.5f)
            return;

          mSidebarWidth = width;
          LayoutUI(ui);
        });
      mSidebarDividerInput = input;
      pGraphics->AttachControl(input);
      sidebarInput = input;
    }
    else
    {
      sidebarInput = static_cast<SidebarResizeInputControl*>(mSidebarDividerInput);
      const IRECT oldBounds = sidebarInput->GetRECT();

      if (oldBounds.L != body.L || oldBounds.T != body.T || oldBounds.R != body.R ||
          oldBounds.B != body.B)
        sidebarInput->SetRECT(body);
    }

    sidebarInput->SetDivider(dividerCenterX, minCenterX, maxCenterX);

    pGraphics->AttachControl(new galah::iplug::HeaderBackgroundControl(header, theme));
    pGraphics->AttachControl(new galah::iplug::FooterBackgroundControl(footer, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(sidebar, theme));
    pGraphics->AttachControl(new galah::iplug::RoundedPanelControl(canvas, theme));

    const auto attachSidebarDivider = [&]()
    {
      pGraphics->AttachControl(
        new SidebarDividerOverlayControl(body, theme, *sidebarInput));
    };

    const IRECT titleArea = header.GetPadded(-12.f, 0.f, -12.f, 0.f);
    pGraphics->AttachControl(new IBitmapControl(titleArea.GetFromLeft(24.f), badge));
    pGraphics->AttachControl(new ITextControl(titleArea.GetReducedFromLeft(32.f), "GalahStudio",
                                             IText(theme.textTitle, EAlign::Near, theme.text)
                                               .WithFont(theme.fontDisplay)));

    // Project actions live in the header; the footer carries the product-style
    // status readout, input test toggle and standalone preferences button.
    constexpr int kHeaderIcons = 6;
    const float headerIconsWidth = kHeaderIcons * 24.f + (kHeaderIcons - 1) * 6.f;
    const IRECT iconArea(header.R - 12.f - headerIconsWidth, header.T + 10.f, header.R - 12.f,
                         header.B - 10.f);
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
      nextIcon(), [this](IControl*) { Undo(); }, galah::iplug::kIconRiArrowGoBackLine, iconText,
      theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(), [this](IControl*) { Redo(); }, galah::iplug::kIconRiArrowGoForwardLine,
      iconText, theme.text));
    pGraphics->AttachControl(new galah::iplug::IconButtonControl(
      nextIcon(),
      [this](IControl*)
      {
        if (mDirty)
        {
          mConfirm->Show("Start a new project?", "The current project has unsaved changes.",
                         "DISCARD", [this]() { OpenNewProjectModal(); });
          mModalStack.Open(mConfirm);
        }
        else
        {
          OpenNewProjectModal();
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
    pGraphics->AttachControl(
      new ITextControl(galah::iplug::ProductStatusBounds(footerControls, theme),
                       mStatus.c_str(),
                       IText(theme.textSmall, EAlign::Near, theme.dimText)
                         .WithFont(theme.fontBody)),
      kStatusTag);

    const bool inputStereo = mInputStereo.load(std::memory_order_relaxed);
    auto* inputButton = new galah::iplug::IconToggleControl(
      galah::iplug::ProductInputButtonBounds(footerControls, theme), inputStereo,
      [this](bool) { ToggleInputStereo(); }, theme, galah::iplug::kIconFauMono,
      galah::iplug::kIconFauStereo);
    inputButton->SetTooltip(
      inputStereo ? "Test input: stereo feeds both input channels to the preview (click for mono)."
                  : "Test input: mono feeds channel 1 only (click for stereo).");
    pGraphics->AttachControl(inputButton);
    mInputButton = inputButton;

    auto* settingsButton = new galah::iplug::IconButtonControl(
      galah::iplug::ProductSettingsButtonBounds(footerControls, theme),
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
      galah::iplug::kIconRiSettings3Line, iconText, theme.text);
    settingsButton->SetTooltip("Standalone audio and MIDI preferences.");
    pGraphics->AttachControl(settingsButton);

    // Attached last in both modes so it draws above everything else.
    const auto attachConfirm = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 220.f, bounds.MH() - 90.f, bounds.MW() + 220.f,
                              bounds.MH() + 90.f);
      mConfirm = new galah::iplug::ConfirmModal(bounds, panelBounds, theme);
      pGraphics->AttachControl(mConfirm);
      mConfirm->SetModalStack(&mModalStack);
      mConfirm->Hide(true);
    };

    const auto attachTheme = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 280.f, bounds.MH() - 200.f, bounds.MW() + 280.f,
                              bounds.MH() + 200.f);
      std::vector<std::string> families;

      for (const auto& [family, path] : AvailableFonts())
        families.push_back(family);

      // Keep the document's current choices selectable even when the font file
      // is not next to it.
      for (const std::string& name : {mProject.Ui().theme.fontBody,
                                      mProject.Ui().theme.fontDisplay})
      {
        if (!name.empty() && std::find(families.begin(), families.end(), name) == families.end())
          families.push_back(name);
      }

      mThemeModal = new galah::iplug::ThemeModal(bounds, panelBounds, theme,
                                                mProject.Ui().theme, families,
                                                [this](const std::string& key)
                                                { OnThemeChanged(key); });
      pGraphics->AttachControl(mThemeModal);
      mThemeModal->SetModalStack(&mModalStack);
      mThemeModal->Hide(true);
    };

    const auto attachElementPicker = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 330.f, bounds.MH() - 240.f,
                              bounds.MW() + 330.f, bounds.MH() + 240.f);
      mElementEditor = new galah::iplug::ElementEditorModal(bounds, panelBounds, theme);
      pGraphics->AttachControl(mElementEditor);
      mElementEditor->SetModalStack(&mModalStack);
      mElementEditor->Hide(true);
    };

    const auto attachNewProject = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 350.f, bounds.MH() - 240.f,
                              bounds.MW() + 350.f, bounds.MH() + 240.f);
      mNewProjectModal = new galah::iplug::NewProjectModal(bounds, panelBounds, theme);
      pGraphics->AttachControl(mNewProjectModal);
      mNewProjectModal->SetModalStack(&mModalStack);
      mNewProjectModal->Hide(true);
    };

    const auto attachResources = [&]()
    {
      const IRECT panelBounds(bounds.MW() - 350.f, bounds.MH() - 280.f,
                              bounds.MW() + 350.f, bounds.MH() + 280.f);
      galah::iplug::ResourcesModal::Actions actions;
      actions.refresh = [this]()
      { return galah::iplug::MakeResourcesContent(mProject); };
      actions.addResource = [this](const std::filesystem::path& file)
      { return AddResourceFile(file); };
      actions.removeResource = [this](const std::string& key)
      { RemoveResourceFile(key); };
      actions.assignDefault = [this](std::uint64_t nodeId, const std::string& path)
      { AssignLoaderDefault(nodeId, path); };
      mResourcesModal =
        new galah::iplug::ResourcesModal(bounds, panelBounds, theme, std::move(actions));
      pGraphics->AttachControl(mResourcesModal);
      mResourcesModal->SetModalStack(&mModalStack);
      mResourcesModal->Hide(true);
    };

    AttachDesigner(pGraphics, sidebar, canvas, theme);
    attachSidebarDivider();
    attachConfirm();
    attachElementPicker();
    attachNewProject();
    attachResources();
    attachTheme();

    // Capture hook: open the add-element modal without a click.
    if (std::getenv("GALAH_STUDIO_ADD_ELEMENT") != nullptr && mElementEditor != nullptr)
      OpenAddElementModal();

    // Capture hook: open the new-project modal once, optionally preloaded with a lab.
    if (!mStartupNewProjectHandled && std::getenv("GALAH_STUDIO_NEW_PROJECT") != nullptr &&
        mNewProjectModal != nullptr)
    {
      mStartupNewProjectHandled = true;
      const char* lab = std::getenv("GALAH_STUDIO_NEW_PROJECT_LAB");
      OpenNewProjectModal(lab != nullptr ? lab : "");
    }

    // Capture hook: open the archive resources modal without a click.
    if (std::getenv("GALAH_STUDIO_RESOURCES") != nullptr && mResourcesModal != nullptr)
      OpenResourcesModal();

    // Capture hook: open the theme editor without a click.
    if (std::getenv("GALAH_STUDIO_THEME") != nullptr)
      mReopenThemeModal = true;

    if (mReopenThemeModal)
    {
      mReopenThemeModal = false;
      OpenThemeEditor();
    }

    };
#endif
}

#if IPLUG_DSP
void GalahStudio::OnReset()
{
  mSampleRate.store(GetSampleRate(), std::memory_order_relaxed);
  mFadeLength = static_cast<int>(GetSampleRate() * 0.02); // 20 ms
  RebuildGraph(false);
}

void GalahStudio::ProcessBlock(sample** inputs, sample** outputs, int nFrames)
{
  const int numIn = NInChansConnected();
  const int numOut = NOutChansConnected();
  const double masterGain = mOutputGain.load(std::memory_order_relaxed);

  if (static_cast<int>(mInputScratch[0].size()) < kMaxBlockSize)
  {
    for (int channel = 0; channel < 2; ++channel)
    {
      mInputScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
      mOutputScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
      mFadeScratch[channel].assign(static_cast<std::size_t>(kMaxBlockSize), 0.0);
    }
  }

  galah::RuntimeGraph* graph = mHandoff.BeginBlock();
  // The fading graph is retired but not collected until the fade ends, so it
  // stays valid here.
  galah::RuntimeGraph* fading = mFadingGraph.load(std::memory_order_acquire);
  const int fadeRemaining = mFadeRemaining.load(std::memory_order_acquire);
  int fadePosition = mFadeLength - fadeRemaining;
  int offset = 0;

  constexpr int kMaxGraphPorts = 16;
  const double tempo = mPreviewTempo.load(std::memory_order_relaxed);

  // Builds per-port AudioBlock views over the host scratch buffers for a
  // graph. Returns the total number of graph channels mapped.
  const auto buildBlocks = [](galah::RuntimeGraph* active,
                               std::vector<double>* inputScratch,
                               std::vector<double>* outputScratch,
                               galah::AudioBlock* inputBlocks, galah::AudioBlock** inputPointers,
                               galah::AudioBlock* outputBlocks,
                               galah::AudioBlock** outputPointers,
                               galah::Sample* inputChannels[][2],
                               galah::Sample* outputChannels[][2], int frames, int& outputChannelsTotal)
  {
    outputChannelsTotal = 0;
    const int inputPorts = active != nullptr ? active->NumInputPorts() : 0;
    const int outputPorts = active != nullptr ? active->NumOutputPorts() : 0;
    int flat = 0;

    for (int port = 0; port < inputPorts && port < kMaxGraphPorts; ++port)
    {
      const int channels = galah::ChannelCount(active->InputLayout(port));
      inputBlocks[port].numChannels = channels;
      inputBlocks[port].numFrames = frames;

      for (int channel = 0; channel < channels; ++channel)
      {
        const int target = std::min(flat, 1);
        inputChannels[port][channel] = inputScratch[target].data();
        ++flat;
      }

      inputBlocks[port].channels = inputChannels[port];
      inputPointers[port] = &inputBlocks[port];
    }

    flat = 0;

    for (int port = 0; port < outputPorts && port < kMaxGraphPorts; ++port)
    {
      const int channels = galah::ChannelCount(active->OutputLayout(port));
      outputBlocks[port].numChannels = channels;
      outputBlocks[port].numFrames = frames;

      for (int channel = 0; channel < channels; ++channel)
      {
        const int target = std::min(flat, 1);
        outputChannels[port][channel] = outputScratch[target].data();
        ++flat;
      }

      outputBlocks[port].channels = outputChannels[port];
      outputPointers[port] = &outputBlocks[port];
      outputChannelsTotal += channels;
    }
  };

  while (offset < nFrames)
  {
    const int chunk = std::min(nFrames - offset, kMaxBlockSize);

    for (int frame = 0; frame < chunk; ++frame)
    {
      const double left = numIn > 0 ? static_cast<double>(inputs[0][offset + frame]) : 0.0;
      const double right =
        numIn > 1 ? static_cast<double>(inputs[1][offset + frame]) : left;
      mInputScratch[0][static_cast<std::size_t>(frame)] = left;
      mInputScratch[1][static_cast<std::size_t>(frame)] = right;
    }

    int newOutputChannelsTotal = 0;
    galah::AudioBlock newInputBlocks[kMaxGraphPorts];
    galah::AudioBlock newOutputBlocks[kMaxGraphPorts];
    galah::AudioBlock* newInputPointers[kMaxGraphPorts] = {};
    galah::AudioBlock* newOutputPointers[kMaxGraphPorts] = {};
    galah::Sample* newInputChannels[kMaxGraphPorts][2] = {};
    galah::Sample* newOutputChannels[kMaxGraphPorts][2] = {};

    if (graph != nullptr)
    {
      buildBlocks(graph, mInputScratch, mOutputScratch, newInputBlocks, newInputPointers,
                   newOutputBlocks, newOutputPointers, newInputChannels, newOutputChannels, chunk,
                   newOutputChannelsTotal);
      graph->Process(galah::ProcessContext{chunk, tempo}, newInputPointers, newOutputPointers);

      if (graph->RequiresPrepareChanged())
      {
        mRequiresPrepareSync.store(true, std::memory_order_release);
        mGraphDirty.store(true, std::memory_order_release);
      }
    }
    else
    {
      std::copy(mInputScratch[0].begin(), mInputScratch[0].begin() + chunk,
                mOutputScratch[0].begin());
      std::copy(mInputScratch[1].begin(), mInputScratch[1].begin() + chunk,
                mOutputScratch[1].begin());
    }

    // Equal-power crossfade from the graph this one replaced. Latency
    // differences between the two graphs are not compensated during the fade.
    if (fading != nullptr && mFadeLength > 0 && fadePosition < mFadeLength)
    {
      int fadeChannels = 0;
      galah::AudioBlock fadeInputBlocks[kMaxGraphPorts];
      galah::AudioBlock fadeOutputBlocks[kMaxGraphPorts];
      galah::AudioBlock* fadeInputPointers[kMaxGraphPorts] = {};
      galah::AudioBlock* fadeOutputPointers[kMaxGraphPorts] = {};
      galah::Sample* fadeInputChannels[kMaxGraphPorts][2] = {};
      galah::Sample* fadeOutputChannels[kMaxGraphPorts][2] = {};
      buildBlocks(fading, mInputScratch, mFadeScratch, fadeInputBlocks, fadeInputPointers,
                   fadeOutputBlocks, fadeOutputPointers, fadeInputChannels, fadeOutputChannels,
                   chunk, fadeChannels);
      fading->Process(galah::ProcessContext{chunk, tempo}, fadeInputPointers, fadeOutputPointers);

      constexpr double kHalfPi = 1.5707963267948966;

      for (int channel = 0; channel < 2; ++channel)
      {
        const int fadeChannel = std::min(channel, std::max(0, fadeChannels - 1));

        for (int frame = 0; frame < chunk; ++frame)
        {
          const double t = std::min(1.0, static_cast<double>(fadePosition) / mFadeLength);
          const double oldGain = std::cos(t * kHalfPi);
          const double newGain = std::sin(t * kHalfPi);
          mOutputScratch[channel][static_cast<std::size_t>(frame)] =
            mOutputScratch[channel][static_cast<std::size_t>(frame)] * newGain +
            mFadeScratch[fadeChannel][static_cast<std::size_t>(frame)] * oldGain;
        }

        if (channel == 1)
          ++fadePosition; // advance once per frame across both channels
      }
    }

    for (int channel = 0; channel < numOut; ++channel)
    {
      for (int frame = 0; frame < chunk; ++frame)
      {
        double value = mOutputScratch[0][static_cast<std::size_t>(frame)];

        if (graph != nullptr && newOutputChannelsTotal >= 2)
        {
          if (numOut <= 1)
            value = 0.5 *
                    (mOutputScratch[0][static_cast<std::size_t>(frame)] +
                     mOutputScratch[1][static_cast<std::size_t>(frame)]);
          else
            value = mOutputScratch[channel == 0 ? 0 : 1][static_cast<std::size_t>(frame)];
        }
        else if (graph == nullptr && channel > 0)
        {
          value = mOutputScratch[1][static_cast<std::size_t>(frame)];
        }

        outputs[channel][offset + frame] = static_cast<sample>(value * masterGain);
      }
    }

    offset += chunk;
  }

  // Store after processing: seeing zero means the last faded block is done.
  if (fadeRemaining > 0)
    mFadeRemaining.store(std::max(0, mFadeLength - fadePosition), std::memory_order_release);
}
#endif

void GalahStudio::OnIdle()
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

  if (mProductDirty)
  {
    mProductDirty = false;

    if (IGraphics* pGraphics = GetUI())
      LayoutUI(pGraphics);

    return;
  }

  if (mGraphDirty.exchange(false))
  {
#if IPLUG_DSP
    // Standalone: the editor and the audio graph share one instance. Only
    // persist live RequiresPrepare values when the control layer changed
    // them; direct edits are already in the document.
    if (mRequiresPrepareSync.exchange(false))
      SyncRequiresPrepareToDocument();

    RebuildGraph(true);
    UpdatePreviewUiState();
#else
    // Split Wasm build: the audio graph lives in the DSP module.
    SendGraphToDSP();
#endif
  }

  mCalibrationRunner.Poll();

  if (mAutoCalibrationCheck)
  {
    mAutoCalibrationCheck = false;
    ScheduleAutoCalibrations();
  }

  PumpAutoCalibrations();
  UpdatePreviewMeters();

#if IPLUG_DSP
  // A retired graph may still be fading out; collect only once it is done.
  if (mFadeRemaining.load(std::memory_order_acquire) == 0)
    mHandoff.Collect();
#endif
#endif
}

void GalahStudio::SendGraphToDSP()
{
#if IPLUG_EDITOR && !IPLUG_DSP
  const std::vector<unsigned char> chunk = galah::SaveGraphState(mDocument.Description());
  SendArbitraryMsgFromUI(kGraphMessage, kNoTag, static_cast<int>(chunk.size()), chunk.data());
#endif
}

bool GalahStudio::OnMessage(int msgTag, int /*ctrlTag*/, int dataSize, const void* pData)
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

    mRequiresPrepareSync.store(false, std::memory_order_release);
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

void GalahStudio::OnParamChange(int paramIdx)
{
  if (paramIdx == kOutputGain)
  {
    ApplyOutputGain();
    return;
  }

  // Preview controls write through the exposed parameter into the graph.
  if (paramIdx >= kPreviewParameter && paramIdx < kPreviewParameterEnd)
  {
    if (mActiveGraph == nullptr)
      return;

    const galah::ExposedParameter* parameter = HostExposedAt(
      mProject.Graph().ExposedParameters(), paramIdx - kPreviewParameter);

    if (parameter == nullptr)
      return;

    const int store = galah::FindParameterIndex(*mActiveGraph, parameter->path);

    if (store < 0)
      return;

    // A parameter the processor reads in Prepare() cannot take effect
    // through the store: keep it in the document and rebuild instead.
    const galah::ParameterInfo& info = mParameters[static_cast<std::size_t>(store)];

    if (galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
    {
      mDocument.SetParameter(mDocument.NodeIdAt(info.node), info.desc.id,
                             GetParam(paramIdx)->Value());
      mGraphDirty = true;
      return;
    }

    mActiveGraph->SetParameter(store, GetParam(paramIdx)->Value());
    ApplyPreviewCalculations();
  }
}

void GalahStudio::ApplyOutputGain()
{
  mOutputGain.store(std::pow(10.0, GetParam(kOutputGain)->Value() / 20.0),
                    std::memory_order_relaxed);
}

void GalahStudio::OpenNewProjectModal(const std::string& initialLab)
{
  if (mNewProjectModal == nullptr)
    return;

  mModalStack.Open(mNewProjectModal);
  mNewProjectModal->Show(
    [this](galah::iplug::StudioProject project, const std::filesystem::path& labFile)
    {
      CancelCalibration();
      mCalibrationFingerprints.clear();
      ClearHistories();
      mRequiresPrepareSync.store(false, std::memory_order_release);
      mProject = std::move(project);
      mDocumentPath = labFile;
      mLoadedFonts.clear();
      mBitmaps.clear();
      mSelectedUiElement.clear();
      mUiElementListScroll = 0.f;
      mGraphDirty = true;
      RequestProductLayout();
      mDirty = false;
      mStatus = "new project: " + labFile.filename().string();
      RefreshStatus();
    },
    initialLab);
}

void GalahStudio::SaveDocument()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  // Reopening the save dialog defaults to the project being edited, not to a
  // generic file name.
  WDL_String fileName("product.galahstudio.zip");
  WDL_String path;

  if (!mDocumentPath.empty())
  {
    fileName.Set(mDocumentPath.filename().string().c_str());
    path.Set(mDocumentPath.parent_path().string().c_str());
  }

  pGraphics->PromptForFile(
    fileName, path, EFileAction::Save, "zip",
    [this](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);
      std::string error;

      if (mProject.SaveArchiveFile(file, error))
      {
        mStatus = "saved " + file.filename().string();
        mDocumentPath = file;
        mDirty = false;
      }
      else
      {
        mStatus = "cannot write " + file.filename().string() + ": " + error;
      }

      RefreshStatus();
    });
#endif
}

void GalahStudio::LoadDocument()
{
#if IPLUG_EDITOR
  IGraphics* pGraphics = GetUI();

  if (pGraphics == nullptr)
    return;

  WDL_String fileName;
  WDL_String path;

  if (!mDocumentPath.empty())
    path.Set(mDocumentPath.parent_path().string().c_str());

  pGraphics->PromptForFile(
    fileName, path, EFileAction::Open, "zip",
    [this](const WDL_String& chosenName, const WDL_String& chosenPath)
    {
      if (chosenName.GetLength() == 0)
        return;

      const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);
      galah::iplug::StudioProject loaded;
      std::string error;

      if (loaded.LoadArchiveFile(file, error))
      {
        CancelCalibration();
        mCalibrationFingerprints.clear();
        ClearHistories();
        mRequiresPrepareSync.store(false, std::memory_order_release);
        mProject = std::move(loaded);
        mDocumentPath = file;
        mLoadedFonts.clear();
        mBitmaps.clear();
        mSelectedUiElement.clear();
        mUiElementListScroll = 0.f;
        mGraphDirty = true;
        RequestProductLayout();
        mDirty = false;
        mStatus = "loaded " + file.filename().string();
      }
      else
      {
        mStatus = "load failed: " + error;
      }

      RefreshStatus();
    });
#endif
}

bool GalahStudio::LoadLabFile(const std::filesystem::path& file, std::string& error)
{
  galah::iplug::StudioProject loaded;

  if (!ImportLabProject(file, loaded, error))
    return false;

  loaded.Product().name = "Product";
  loaded.Product().manufacturer = "Koalatee Audio";
  loaded.Product().uniqueId = "Prdt";
  mProject = std::move(loaded);
  return true;
}

galah::SubgraphLoader GalahStudio::MakeSubgraphLoader(std::vector<std::string>& resourceErrors)
{
  galah::SubgraphLoader loader;
  loader.load = [this](const std::string& relativePath, std::string& json, std::string& error)
  {
    const auto& labs = mProject.Labs();
    auto entry = labs.find(relativePath);

    if (entry == labs.end() && relativePath.rfind("labs/", 0) == 0)
      entry = labs.find(relativePath.substr(5));

    if (entry == labs.end())
    {
      error = "missing packaged subgraph " + relativePath;
      return false;
    }

    json.assign(entry->second.begin(), entry->second.end());
    return true;
  };
  loader.parse = [](const std::string& json, galah::GraphDesc& graph, std::string& error)
  { return galah::iplug::ParseLabDocumentGraph(json, graph, error); };
  loader.makeBaseRegistry = [this, &resourceErrors]()
  {
    galah::ProcessorRegistry base = galah::lab::MakeLabRegistry();
    galah::host::RegisterArchiveResourceLoaders(
      base, mProject.Resources(),
      [&resourceErrors](const std::string& message)
      { resourceErrors.push_back(message); });
    return base;
  };
  loader.currentPath.clear();
  return loader;
}

void GalahStudio::ToggleInputStereo()
{
  const bool next = !mInputStereo.load(std::memory_order_relaxed);
  mInputStereo.store(next, std::memory_order_relaxed);

  if (mInputButton != nullptr)
  {
    mInputButton->SetOn(next);
    mInputButton->SetTooltip(
      next ? "Test input: stereo feeds both input channels to the preview (click for mono)."
           : "Test input: mono feeds channel 1 only (click for stereo).");
    mInputButton->SetDirty(false);
  }

  mGraphDirty.store(true, std::memory_order_release);
}

void GalahStudio::RebuildGraph(bool fade)
{
#if IPLUG_DSP
  galah::ProcessorRegistry registry = galah::lab::MakeLabRegistry();
  std::vector<std::string> resourceErrors;
  galah::host::RegisterArchiveResourceLoaders(
    registry, mProject.Resources(),
    [&resourceErrors](const std::string& message)
    { resourceErrors.push_back(message); });
  galah::SubgraphLoader subgraphLoader = MakeSubgraphLoader(resourceErrors);
  std::vector<std::string> subgraphErrors;

  if (!galah::ValidateSubgraphs(mDocument.Description(), subgraphLoader, subgraphErrors))
  {
    mStatus = "subgraph: " + subgraphErrors.front();

    if (subgraphErrors.size() > 1)
      mStatus += " (+" + std::to_string(subgraphErrors.size() - 1) + ")";

    RefreshStatus();
    return;
  }

  galah::RegisterSubgraph(registry, std::move(subgraphLoader));
  // The graph document stores no input layout; the footer test toggle stands
  // in for the real host's mono/stereo signal.
  galah::GraphDesc graph = mDocument.Description();
  const galah::ChannelLayout layout =
    mInputStereo.load(std::memory_order_relaxed) ? galah::ChannelLayout::Stereo
                                                 : galah::ChannelLayout::Mono;

  for (galah::GraphEndpoint& input : graph.inputs)
    input.layout = layout;

  galah::CompileResult compiled = galah::Compile(graph, registry);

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
  mAutoCalibrationCheck = true;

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

  // The previous graph may still be referenced as the fading side of an
  // in-progress crossfade; leave collection to OnIdle until that fade ends.
  if (!crossfade && mFadeRemaining.load(std::memory_order_acquire) == 0)
    mHandoff.Collect();

  SetLatency(mActiveGraph->LatencySamples());
  ApplyPreviewCalculations();
  mStatus = resourceErrors.empty() ? "ok" : "loader: " + resourceErrors.front();
#else
  mStatus = "graph edits preview here; audio runs in the DSP module";
#endif
  RefreshStatus();
}

galah::ProcessSetup GalahStudio::CurrentProcessSetup() const
{
  const double sampleRate = mSampleRate.load(std::memory_order_relaxed);
  return {sampleRate > 0.0 ? sampleRate : 48000.0, kMaxBlockSize};
}

bool GalahStudio::CompileCalibrationGraph(
  const galah::GraphDesc& snapshot, const galah::ProcessSetup& setup,
  galah::ProcessorRegistry& registry, std::shared_ptr<const galah::RuntimeGraph>& live,
  std::string& error)
{
#if IPLUG_DSP
  registry = galah::lab::MakeLabRegistry();
  std::vector<std::string> resourceErrors;
  galah::host::RegisterArchiveResourceLoaders(
    registry, mProject.Resources(),
    [&resourceErrors](const std::string& message) { resourceErrors.push_back(message); });
  galah::SubgraphLoader subgraphLoader = MakeSubgraphLoader(resourceErrors);
  std::vector<std::string> subgraphErrors;

  if (!galah::ValidateSubgraphs(snapshot, subgraphLoader, subgraphErrors))
  {
    error = subgraphErrors.empty() ? "subgraph error" : subgraphErrors.front();
    return false;
  }

  galah::RegisterSubgraph(registry, std::move(subgraphLoader));
  galah::CompileResult compiled = galah::Compile(snapshot, registry);

  if (!compiled.graph)
  {
    error = "compile failed";

    for (const galah::GraphError& compileError : compiled.errors)
      error += " | " + compileError.message;

    return false;
  }

  compiled.graph->Prepare(setup);
  compiled.graph->Reset();
  live = std::shared_ptr<const galah::RuntimeGraph>(std::move(compiled.graph));
  return true;
#else
  (void)snapshot;
  (void)setup;
  (void)registry;
  (void)live;
  error = "calibration needs the standalone editor";
  return false;
#endif
}

void GalahStudio::CancelCalibration()
{
  mCalibrationRunner.Cancel();
  mAutoCalibrationQueue.clear();
}

bool GalahStudio::StartCalibrationJob(const std::vector<std::uint64_t>& targetScope,
                                      std::uint64_t requestedStableId)
{
#if IPLUG_DSP
  if (mActiveGraph == nullptr || mGraphDirty.load())
    return false;

  if (requestedStableId != 0)
  {
    bool found = false;

    if (targetScope.empty())
    {
      for (const galah::NodeDesc& node : mDocument.Description().nodes)
      {
        if (node.id == requestedStableId && node.typeId == "level_normalize")
        {
          found = true;
          break;
        }
      }
    }
    else
    {
      const galah::RuntimeGraph* scoped = mActiveGraph->ScopedGraph(targetScope);

      if (scoped != nullptr)
      {
        for (const galah::NodeDesc& node : scoped->GetDescription().nodes)
        {
          if (node.id == requestedStableId && node.typeId == "level_normalize")
          {
            found = true;
            break;
          }
        }
      }
    }

    if (!found)
      return false;
  }

  const galah::ProcessSetup setup = CurrentProcessSetup();
  const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
  galah::ProcessorRegistry registry;
  std::shared_ptr<const galah::RuntimeGraph> live;
  std::string error;

  if (!CompileCalibrationGraph(snapshot, setup, registry, live, error))
  {
    mStatus = "calibrate: " + error;
    RefreshStatus();
    return false;
  }

  mStatus = "calibrating...";
  RefreshStatus();

  mCalibrationRunner.StartAt(
    targetScope, requestedStableId, snapshot, std::move(live), std::move(registry), setup,
    [this, targetScope, requestedStableId, setup](const galah::GraphCalibrationResult& result)
    {
      if (mActiveGraph == nullptr)
        return false;

      const galah::GraphDesc current = mActiveGraph->CaptureState();
      const std::vector<int> accepted = galah::iplug::ConsistentCalibrationResultsForScope(
        current, *mActiveGraph, targetScope, setup, result, requestedStableId);
      return !accepted.empty();
    },
    [this](galah::iplug::CalibrationCompletion completion)
    { ApplyCalibrationCompletion(completion); });
  return true;
#else
  (void)targetScope;
  (void)requestedStableId;
  return false;
#endif
}

void GalahStudio::ScheduleAutoCalibrations()
{
#if IPLUG_DSP
  if (mActiveGraph == nullptr || mGraphDirty.load())
    return;

  const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
  const galah::ProcessSetup setup = CurrentProcessSetup();

  for (int index = 0; index < static_cast<int>(snapshot.nodes.size()); ++index)
  {
    const galah::NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

    if (!AutoRecalibrateEnabled(node) || node.id == 0)
      continue;

    const std::uint64_t fingerprint =
      galah::ComputeCalibrationFingerprint(snapshot, *mActiveGraph, index, setup);

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(node.id);

    if (tracked != mCalibrationFingerprints.end() && tracked->second == fingerprint)
      continue;

    if (std::find(mAutoCalibrationQueue.begin(), mAutoCalibrationQueue.end(), node.id) ==
        mAutoCalibrationQueue.end())
      mAutoCalibrationQueue.push_back(node.id);
  }
#endif
}

void GalahStudio::PumpAutoCalibrations()
{
#if IPLUG_DSP
  if (mCalibrationRunner.Busy())
    return;

  while (!mAutoCalibrationQueue.empty())
  {
    const std::uint64_t nodeId = mAutoCalibrationQueue.front();
    mAutoCalibrationQueue.erase(mAutoCalibrationQueue.begin());

    if (mActiveGraph == nullptr || mGraphDirty.load())
      return;

    const galah::GraphDesc snapshot = mActiveGraph->CaptureState();
    int nodeIndex = -1;

    for (int index = 0; index < static_cast<int>(snapshot.nodes.size()); ++index)
    {
      const galah::NodeDesc& node = snapshot.nodes[static_cast<std::size_t>(index)];

      if (node.id == nodeId && node.typeId == "level_normalize")
      {
        nodeIndex = index;
        break;
      }
    }

    if (nodeIndex < 0 ||
        !AutoRecalibrateEnabled(snapshot.nodes[static_cast<std::size_t>(nodeIndex)]))
      continue;

    const std::uint64_t fingerprint = galah::ComputeCalibrationFingerprint(
      snapshot, *mActiveGraph, nodeIndex, CurrentProcessSetup());

    if (fingerprint == 0)
      continue;

    const auto tracked = mCalibrationFingerprints.find(nodeId);

    if (tracked != mCalibrationFingerprints.end() && tracked->second == fingerprint)
      continue;

    if (StartCalibrationJob({}, nodeId))
      return;
  }
#endif
}

void GalahStudio::ApplyCalibrationCompletion(
  const galah::iplug::CalibrationCompletion& completion)
{
#if IPLUG_DSP
  const std::uint64_t requested = completion.nodeStableId;

  if (requested != 0)
  {
    const galah::NodeCalibrationResult* target =
      completion.result.FindByStableId(requested);

    if (target != nullptr && !target->Succeeded())
    {
      mStatus = "calibrate failed: " + target->error;
      RefreshStatus();
      return;
    }
  }

  bool anySuccess = false;
  std::string firstError;

  for (const galah::NodeCalibrationResult& node : completion.result.nodes)
  {
    if (node.Succeeded())
      anySuccess = true;
    else if (firstError.empty())
      firstError = node.error;
  }

  if (!anySuccess)
  {
    mStatus = firstError.empty() ? "calibrate failed: no results"
                                 : "calibrate failed: " + firstError;
    RefreshStatus();
    return;
  }

  if (completion.stale || mActiveGraph == nullptr)
  {
    mStatus = "calibration stale: the graph changed";
    RefreshStatus();
    return;
  }

  const galah::GraphDesc current = mActiveGraph->CaptureState();
  const std::vector<int> accepted = galah::iplug::ConsistentCalibrationResultsForScope(
    current, *mActiveGraph, completion.targetScope, CurrentProcessSetup(), completion.result,
    requested);

  if (accepted.empty())
  {
    mStatus = "calibration stale: the graph changed";
    RefreshStatus();
    return;
  }

  PushUndo();
  const galah::iplug::CalibrationApplyReport report =
    galah::iplug::ApplyCalibrationResultsForScope(
      mDocument, mActiveGraph, completion.targetScope, completion.result, accepted,
      requested);

  if (report.applied)
  {
    for (const int resultIndex : accepted)
    {
      if (resultIndex < 0 ||
          resultIndex >= static_cast<int>(completion.result.nodes.size()))
        continue;

      const galah::NodeCalibrationResult& node =
        completion.result.nodes[static_cast<std::size_t>(resultIndex)];

      if (node.stableId != 0)
        mCalibrationFingerprints[node.stableId] = node.fingerprint;
    }

    mDirty = true;
    char text[160] = {};

    if (report.appliedNodes.size() == 1)
    {
      std::snprintf(text, sizeof(text),
                    "calibrated %zu node: gain %+.1f dB, measured %.1f dB%s",
                    report.appliedNodes.size(), report.gainDb, report.measuredDb,
                    report.clamped ? " (limited)" : "");
    }
    else
    {
      const std::size_t failed = completion.result.nodes.size() - accepted.size();
      std::snprintf(text, sizeof(text), "calibrated %zu nodes%s%s", report.appliedNodes.size(),
                    failed > 0 ? ", " : "", failed > 0 ? "some failed" : "");
    }

    mStatus = text;
  }
  else
  {
    mStatus = report.error.empty() ? "calibration stale: the graph changed"
                                   : "calibrate failed: " + report.error;
  }

  RefreshStatus();
#else
  (void)completion;
#endif
}

void GalahStudio::RefreshStatus()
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

void GalahStudio::ApplyPreviewCalculations()
{
#if IPLUG_DSP
  if (mActiveGraph == nullptr)
    return;

  // Run the graph's control layer once on the UI thread so a tempo or
  // parameter change is reflected immediately, even before the audio callback.
  if (mActiveGraph->ProcessControl(
        galah::ProcessContext{0, mPreviewTempo.load(std::memory_order_relaxed)}))
  {
    SyncRequiresPrepareToDocument();
    mGraphDirty = true;
  }
#endif
}

void GalahStudio::SyncRequiresPrepareToDocument()
{
  if (mActiveGraph == nullptr)
    return;

  for (const galah::ParameterInfo& info : mActiveGraph->GetParameters())
  {
    if (!info.active ||
        !galah::HasFlag(info.desc.flags, galah::ParameterFlags::RequiresPrepare))
      continue;

    const std::uint64_t nodeId = mDocument.NodeIdAt(info.node);

    if (nodeId != 0)
      mDocument.SetParameter(nodeId, info.desc.id, mActiveGraph->GetParameter(info.index));
  }
}

void GalahStudio::ReportProductStatus()
{
  std::vector<galah::ProductError> errors;
  galah::ValidateExposedParameters(mProject.Graph().Description(), mActiveGraph, errors);
  galah::ValidateExposedFiles(mProject.Graph().Description(), errors);
  galah::ValidateExposedActions(mProject.Graph().Description(), errors);
  galah::ValidateProductMetadata(mProject.Product(), errors);

  const std::vector<galah::ExposedFile> exposedFiles = mProject.Graph().ExposedFiles();
  const std::vector<galah::ExposedAction> exposedActions = mProject.Graph().ExposedActions();
  std::vector<std::string> uiErrors;
  galah::iplug::ValidateUi(mProject.Ui(), mProject.Graph().ExposedParameters(), exposedFiles,
                           exposedActions, uiErrors);

  const std::size_t count = errors.size() + uiErrors.size();

  if (count == 0)
  {
    mStatus = "product ok";
  }
  else
  {
    mStatus = "product: " + (errors.empty() ? uiErrors.front() : errors.front().message);

    if (count > 1)
      mStatus += " (+" + std::to_string(count - 1) + ")";
  }

  RefreshStatus();
}

void GalahStudio::RefreshPreviewTheme()
{
  mPreviewTheme = galah::iplug::DefaultDarkTheme();
  galah::iplug::ApplyUiTheme(mPreviewTheme, mProject.Ui().theme);
  mPreviewBodyFont = mProject.Ui().theme.fontBody;
  mPreviewDisplayFont = mProject.Ui().theme.fontDisplay;

  if (!mPreviewBodyFont.empty())
    mPreviewTheme.fontBody = mPreviewBodyFont.c_str();

  if (!mPreviewDisplayFont.empty())
    mPreviewTheme.fontDisplay = mPreviewDisplayFont.c_str();
}

std::vector<std::pair<std::string, std::string>> GalahStudio::AvailableFonts() const
{
  std::vector<std::pair<std::string, std::string>> fonts;

  if (!mProject.Resources().empty())
  {
    for (const auto& [path, bytes] : mProject.Resources())
    {
      (void)bytes;
      const std::filesystem::path file(path);
      const std::string extension = Lowercase(file.extension().string());

      if (extension != ".ttf" && extension != ".otf")
        continue;

      const std::string family = file.stem().string();

      if (family == "remixicon" || family == "fontaudio")
        continue;

      fonts.emplace_back(family, std::string());
    }

    std::sort(fonts.begin(), fonts.end());
    fonts.erase(std::unique(fonts.begin(), fonts.end(),
                            [](const auto& left, const auto& right)
                            { return left.first == right.first; }),
                fonts.end());
    return fonts;
  }

  if (mDocumentPath.empty())
    return fonts;

  std::error_code error;
  const std::filesystem::path directory = mDocumentPath.parent_path() / "resources" / "fonts";

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::directory_iterator(directory, error))
  {
    if (!entry.is_regular_file())
      continue;

    const std::string extension = Lowercase(entry.path().extension().string());

    if (extension != ".ttf" && extension != ".otf")
      continue;

    const std::string family = entry.path().stem().string();

    // The icon fonts are loaded by the kit, not chosen as text fonts.
    if (family == "remixicon" || family == "fontaudio")
      continue;

    fonts.emplace_back(family, entry.path().string());
  }

  std::sort(fonts.begin(), fonts.end());
  return fonts;
}

std::vector<std::string> GalahStudio::AvailableImages() const
{
  std::vector<std::string> images;

  if (!mProject.Resources().empty())
  {
    for (const auto& [path, bytes] : mProject.Resources())
    {
      (void)bytes;
      const std::filesystem::path file(path);
      const std::string extension = Lowercase(file.extension().string());

      if (extension != ".png" && extension != ".jpg" && extension != ".jpeg")
        continue;

      images.push_back(file.filename().string());
    }

    std::sort(images.begin(), images.end());
    images.erase(std::unique(images.begin(), images.end()), images.end());
    return images;
  }

  if (mDocumentPath.empty())
    return images;

  std::error_code error;
  const std::filesystem::path resources = mDocumentPath.parent_path() / "resources";

  for (const std::filesystem::directory_entry& entry :
       std::filesystem::recursive_directory_iterator(resources, error))
  {
    if (!entry.is_regular_file())
      continue;

    // Extensions are matched case-insensitively. These are the bitmap formats
    // iPlug's NanoVG LoadBitmap supports (BitmapExtSupported in iPlug2).
    const std::string extension = Lowercase(entry.path().extension().string());

    if (extension != ".png" && extension != ".jpg" && extension != ".jpeg")
      continue;

    images.push_back(entry.path().filename().string());
  }

  std::sort(images.begin(), images.end());
  images.erase(std::unique(images.begin(), images.end()), images.end());
  return images;
}

void GalahStudio::RequestProductLayout()
{
  if (mUiElementList != nullptr)
    mUiElementListScroll = mUiElementList->ScrollOffset();

  mProductDirty = true;
}

void GalahStudio::OnThemeChanged(const std::string& key)
{
  PushUndo("ui.theme:" + key);
  mDirty = true;

  // A rebuild recreates every preview control from the updated theme, which
  // covers fonts, palette and type scale consistently. It is deferred to
  // OnIdle so the modal's own callback can finish, and the modal reopens after.
  galah::iplug::ApplyUiTheme(mPreviewTheme, mProject.Ui().theme);
  mReopenThemeModal = true;
  RequestProductLayout();
}

#if IPLUG_EDITOR
namespace
{
/** Strict number parse for the editor fields: whole string, finite value. */
bool ParseNumber(const char* text, double& value)
{
  if (text == nullptr || *text == '\0')
    return false;

  char* end = nullptr;
  const double parsed = std::strtod(text, &end);

  if (end == text || *end != '\0' || !std::isfinite(parsed))
    return false;

  value = parsed;
  return true;
}

/** Trims leading/trailing whitespace from a field text. */
std::string TrimText(const std::string& text)
{
  std::size_t begin = 0;
  std::size_t end = text.size();

  while (begin < end && std::isspace(static_cast<unsigned char>(text[begin])))
    ++begin;

  while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1])))
    --end;

  return text.substr(begin, end - begin);
}

/** Comma-separated labels for an exposed parameter's editable field. */
std::string JoinLabels(const std::vector<std::string>& labels)
{
  std::string joined;

  for (const std::string& label : labels)
  {
    if (!joined.empty())
      joined += ", ";

    joined += label;
  }

  return joined;
}

std::vector<std::string> SplitLabels(const char* text)
{
  std::vector<std::string> labels;

  if (text == nullptr)
    return labels;

  std::string item;
  const std::string all = text;

  for (std::size_t index = 0; index <= all.size(); ++index)
  {
    if (index < all.size() && all[index] != ',')
    {
      item.push_back(all[index]);
      continue;
    }

    item = TrimText(item);

    if (!item.empty())
      labels.push_back(std::move(item));

    item.clear();
  }

  return labels;
}

const char* ExposedKindName(const galah::ExposedParameter& parameter)
{
  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean))
    return "Toggle";

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped) &&
      parameter.valueLabels.size() >= 2)
    return "Choice";

  return "Number";
}

/** Human summary such as "Toggle: Off, On" or "Choice: A, B". */
std::string ExposedKindSummary(const galah::ExposedParameter& parameter)
{
  const char* kind = ExposedKindName(parameter);

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Boolean))
  {
    const std::vector<std::string>& labels = parameter.valueLabels;
    return std::string(kind) + ": " +
           (labels.size() >= 2 ? JoinLabels(labels) : std::string("Off, On"));
  }

  if (galah::HasFlag(parameter.flags, galah::ParameterFlags::Stepped) &&
      parameter.valueLabels.size() >= 2)
    return std::string(kind) + ": " + JoinLabels(parameter.valueLabels);

  return kind;
}

double SnapExposedParameter(const galah::ExposedParameter& parameter, double value)
{
  galah::ParameterDesc desc;
  desc.minValue = parameter.minValue;
  desc.maxValue = parameter.maxValue;
  desc.defaultValue = parameter.defaultValue;
  desc.flags = parameter.flags;
  return galah::SnapToDomain(desc, value);
}

/** Shared continuous-parameter readout: the stored value first, then the
 *  scaled value and unit when a scale applies ("0.5 (50%)"), or the value and
 *  its unit ("18 dB", "0.2"). The unit is part of the text, so the caller
 *  leaves the host parameter label empty to avoid duplicating it. */
IParam::DisplayFunc ExposedDisplayFunc(const galah::ExposedParameter& parameter)
{
  const double scale =
    std::isfinite(parameter.displayScale) && parameter.displayScale > 0.0
      ? parameter.displayScale
      : 1.0;
  const std::string unit = parameter.unit;
  return [scale, unit](double value, WDL_String& display)
  {
    const std::string formatted = galah::FormatParameterValue(value, unit, scale);
    display.Set(formatted.c_str());
  };
}

/** Glyph shown next to a UI element in the element lists. */
const char* UiElementIcon(galah::iplug::UiElementType type)
{
  switch (type)
  {
    case galah::iplug::UiElementType::Knob: return galah::iplug::kIconRiEqualizerLine;
    case galah::iplug::UiElementType::Slider: return galah::iplug::kIconRiDragMoveLine;
    case galah::iplug::UiElementType::Button:
      return galah::iplug::kIconRiCheckboxBlankCircleLine;
    case galah::iplug::UiElementType::IconButton:
      return galah::iplug::kIconRiFlashlightLine;
    case galah::iplug::UiElementType::Toggle: return galah::iplug::kIconRiToggleLine;
    case galah::iplug::UiElementType::IconToggle: return galah::iplug::kIconRiCheckboxLine;
    case galah::iplug::UiElementType::Meter: return galah::iplug::kIconRiBarChartLine;
    case galah::iplug::UiElementType::Label: return galah::iplug::kIconRiText;
    case galah::iplug::UiElementType::Panel: return galah::iplug::kIconRiLayoutGridLine;
    case galah::iplug::UiElementType::Tab: return galah::iplug::kIconRiTabletLine;
    case galah::iplug::UiElementType::Footswitch: return galah::iplug::kIconRiFootprintLine;
    case galah::iplug::UiElementType::Led: return galah::iplug::kIconRiLightbulbLine;
    case galah::iplug::UiElementType::Image: return galah::iplug::kIconRiImageLine;
    case galah::iplug::UiElementType::FileSelector: return galah::iplug::kIconRiFolderOpenLine;
    case galah::iplug::UiElementType::Tuner: return galah::iplug::kIconRiMusicLine;
  }

  return galah::iplug::kIconRiListSettingsLine;
}

/** One-line summary of a UI element for the element lists: id, type, and the
 *  bound parameter (or the image asset when nothing is bound). */
std::string UiElementListLabel(const galah::iplug::UiElement& element)
{
  std::string label = element.id + "  " + galah::iplug::UiElementTypeName(element.type);

  if (!element.parameter.empty())
    label += "  [" + element.parameter + "]";
  else if (!element.asset.empty())
    label += "  [" + element.asset + "]";

  return label;
}

/** The current theme's palette as document data, to seed custom editing. */
galah::iplug::UiPalette PaletteFromTheme(const galah::iplug::Theme& theme)
{
  const auto toUi = [](const ::iplug::igraphics::IColor& color)
  { return galah::iplug::UiColor{color.R, color.G, color.B, color.A}; };

  return {toUi(theme.background), toUi(theme.panel),    toUi(theme.panelBorder),
          toUi(theme.header),     toUi(theme.text),     toUi(theme.dimText),
          toUi(theme.accent),     toUi(theme.danger)};
}

galah::iplug::UiTypeScale ScaleFromTheme(const galah::iplug::Theme& theme)
{
  return {theme.textSmall, theme.textNormal, theme.textLarge, theme.textTitle};
}

/**
 * The lab's own editor controls live in galahiplug when they are reusable
 * (MenuFieldControl, ListControl, the product controls); this namespace holds
 * only what is specific to the lab.
 */
} // namespace


void GalahStudio::OpenAddElementModal()
{
  if (mElementEditor == nullptr)
    return;

  galah::iplug::UiElement element;
  element.type = galah::iplug::UiElementType::Knob;
  const galah::iplug::UiElementSize size =
    galah::iplug::DefaultUiElementSize(element.type);
  element.width = size.width;
  element.height = size.height;
  const float canvasWidth = std::max(0.f, static_cast<float>(mProject.Ui().width));
  const float canvasHeight = std::max(0.f, static_cast<float>(mProject.Ui().height));
  const float centerX = std::max(0.f, (canvasWidth - element.width) * 0.5f);
  const float centerY = std::max(0.f, (canvasHeight - element.height) * 0.5f);
  const float stagger =
    12.f * static_cast<float>(static_cast<int>(mProject.Ui().elements.size()) % 6);
  element.x = std::clamp(centerX + stagger, 0.f, std::max(0.f, canvasWidth - element.width));
  element.y =
    std::clamp(centerY + stagger, 0.f, std::max(0.f, canvasHeight - element.height));

  int suffix = 1;

  while (FindUiElement("element" + std::to_string(suffix)) != nullptr)
    ++suffix;

  element.id = "element" + std::to_string(suffix);

  galah::iplug::ElementEditorModal::Content content;
  content.editing = false;
  content.element = element;
  content.parameters.push_back("");
  for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    content.parameters.push_back(parameter.id);
  for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
  {
    if (std::find(content.parameters.begin(), content.parameters.end(), file.id) ==
        content.parameters.end())
      content.parameters.push_back(file.id);
  }
  content.images = AvailableImages();
  content.canvasWidth = canvasWidth;
  content.canvasHeight = canvasHeight;

  mModalStack.Open(mElementEditor);
  mElementEditor->Show(std::move(content), [this](const galah::iplug::UiElement& result,
                                                   bool editing)
  {
    if (editing)
      return;

    galah::iplug::UiElement element = result;
    int suffix = 2;
    const std::string base = element.id;

    while (FindUiElement(element.id) != nullptr)
      element.id = base + std::to_string(suffix++);

    PushUndo("ui.add");
    mProject.Ui().elements.push_back(element);
    mSelectedUiElement = element.id;
    mDirty = true;
    ReportProductStatus();
    RequestProductLayout();
  });
}

void GalahStudio::OpenEditElementModal()
{
  if (mElementEditor == nullptr)
    return;

  const galah::iplug::UiElement* selected = FindUiElement(mSelectedUiElement);

  if (selected == nullptr)
    return;

  const std::string originalId = selected->id;
  galah::iplug::ElementEditorModal::Content content;
  content.editing = true;
  content.element = *selected;
  content.parameters.push_back("");
  for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    content.parameters.push_back(parameter.id);
  for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
  {
    if (std::find(content.parameters.begin(), content.parameters.end(), file.id) ==
        content.parameters.end())
      content.parameters.push_back(file.id);
  }
  content.images = AvailableImages();
  content.canvasWidth = std::max(0.f, static_cast<float>(mProject.Ui().width));
  content.canvasHeight = std::max(0.f, static_cast<float>(mProject.Ui().height));

  mModalStack.Open(mElementEditor);
  mElementEditor->Show(std::move(content), [this, originalId](const galah::iplug::UiElement& result,
                                                              bool editing)
  {
    if (!editing)
      return;

    auto& elements = mProject.Ui().elements;
    const auto entry = std::find_if(
      elements.begin(), elements.end(),
      [&originalId](const galah::iplug::UiElement& element)
      { return element.id == originalId; });

    if (entry == elements.end())
      return;

    galah::iplug::UiElement element = result;

    if (element.id != originalId && FindUiElement(element.id) != nullptr)
    {
      int suffix = 2;
      const std::string base = element.id;

      while (FindUiElement(element.id) != nullptr)
        element.id = base + std::to_string(suffix++);
    }

    PushUndo("ui.update");
    *entry = element;
    mSelectedUiElement = element.id;
    mDirty = true;
    ReportProductStatus();
    RequestProductLayout();
  });
}

void GalahStudio::OpenResourcesModal()
{
  if (mResourcesModal == nullptr)
    return;

  mResourcesModal->Show();
  mModalStack.Open(mResourcesModal);
}

std::string GalahStudio::AddResourceFile(const std::filesystem::path& file)
{
  const std::string extension = Lowercase(file.extension().string());

  if (extension != ".nam" && extension != ".wav")
    return "Choose a .nam model or .wav impulse response.";

  std::ifstream input(file, std::ios::binary);

  if (!input)
    return "Could not read " + galah::iplug::Utf8FromPath(file.filename());

  std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input),
                                   std::istreambuf_iterator<char>()};
  const std::string key = galah::iplug::Utf8FromPath(file.filename());

  if (key.empty() || bytes.empty())
    return "The chosen file is empty.";

  mProject.Resources()[key] = std::move(bytes);
  mDirty = true;
  mStatus = "resource: " + key;
  RefreshStatus();
  return {};
}

void GalahStudio::RemoveResourceFile(const std::string& key)
{
  const auto resource = mProject.Resources().find(key);

  if (resource == mProject.Resources().end())
    return;

  mProject.Resources().erase(resource);
  const std::string stateValue = "resources/" + key;
  std::vector<std::uint64_t> cleared;

  for (const galah::NodeDesc& node : mProject.Graph().Description().nodes)
  {
    if (node.typeId != "nam_loader" && node.typeId != "ir_loader")
      continue;

    const auto it = node.state.find("default");

    if (it != node.state.end() && it->second == stateValue)
      cleared.push_back(node.id);
  }

  for (const std::uint64_t nodeId : cleared)
    mProject.Graph().RemoveState(nodeId, "default");

  mDirty = true;

  if (!cleared.empty())
    mGraphDirty.store(true, std::memory_order_release);

  mStatus = "removed resource: " + key;
  RefreshStatus();
}

void GalahStudio::AssignLoaderDefault(std::uint64_t nodeId, const std::string& path)
{
  const galah::NodeDesc* node = mProject.Graph().Node(nodeId);

  if (node == nullptr || (node->typeId != "nam_loader" && node->typeId != "ir_loader"))
    return;

  const auto current = node->state.find("default");
  const std::string existing = current != node->state.end() ? current->second : std::string();

  if (existing == path)
    return;

  PushUndo("loader.default." + std::to_string(nodeId));
  const bool changed =
    path.empty() ? mProject.Graph().RemoveState(nodeId, "default")
                 : mProject.Graph().SetState(nodeId, "default", path);

  if (!changed)
    return;

  mDirty = true;
  mGraphDirty.store(true, std::memory_order_release);
  mStatus = path.empty() ? "default cleared" : "default: " + path;
  RefreshStatus();
}

void GalahStudio::AttachDesigner(IGraphics* pGraphics, const IRECT& sidebar,
                                 const IRECT& canvas, const galah::iplug::Theme& theme)
{
  const IText smallText =
    IText(theme.textSmall, EAlign::Near, theme.dimText).WithFont(theme.fontBody);
  const IText iconText =
    IText(theme.textNormal, EAlign::Center, theme.dimText).WithFont(galah::iplug::kRemixIconFont);
  const IText fieldText =
    IText(theme.textSmall, EAlign::Center, theme.text).WithFont(theme.fontBody);

  ReportProductStatus();

  // ---- Left sidebar: metadata, element list, actions and canvas controls ----
  IRECT column = sidebar.GetPadded(-10.f);
  const IRECT actionsArea = column.GetFromBottom(24.f);
  column = column.GetReducedFromBottom(32.f);
  const IRECT canvasArea = column.GetFromBottom(164.f);
  column = column.GetReducedFromBottom(172.f);

  pGraphics->AttachControl(new ITextControl(column.GetFromTop(16.f), "UI ELEMENTS", smallText));
  IRECT metaRows = column.GetReducedFromTop(22.f);
  const auto addMetaRow = [&metaRows, pGraphics, &theme, &smallText](
                            const char* label, const std::string& value,
                            std::function<void(const char*)> onChange)
  {
    const IRECT row = metaRows.GetFromTop(22.f);
    metaRows = metaRows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(56.f), label, smallText));
    auto* entry =
      new galah::iplug::TextEntryControl(row.GetReducedFromLeft(60.f), value.c_str(), theme);
    entry->OnChange = std::move(onChange);
    pGraphics->AttachControl(entry);
  };

  addMetaRow("Name", mProject.Product().name, [this](const char* text)
  {
    PushUndo("product.name");
    mProject.Product().name = text != nullptr ? text : "";
    mDirty = true;
    ReportProductStatus();
  });
  addMetaRow("Mfr", mProject.Product().manufacturer, [this](const char* text)
  {
    PushUndo("product.manufacturer");
    mProject.Product().manufacturer = text != nullptr ? text : "";
    mDirty = true;
    ReportProductStatus();
  });
  addMetaRow("ID", mProject.Product().uniqueId, [this](const char* text)
  {
    PushUndo("product.uniqueId");
    mProject.Product().uniqueId = std::string(text != nullptr ? text : "").substr(0, 4);
    mDirty = true;
    ReportProductStatus();
  });
  addMetaRow("Version", mProject.Product().version, [this](const char* text)
  {
    PushUndo("product.version");
    mProject.Product().version = text != nullptr ? text : "";
    mDirty = true;
    ReportProductStatus();
  });
  const IRECT elementsArea = metaRows.GetReducedFromTop(4.f);

  std::vector<galah::iplug::ListItem> items;

  for (const galah::iplug::UiElement& element : mProject.Ui().elements)
  {
    items.push_back({element.id, UiElementListLabel(element), "", false,
                     UiElementIcon(element.type)});
  }

  if (mSelectedUiElement.empty() && !items.empty())
    mSelectedUiElement = items.front().id;

  auto* list = new galah::iplug::ListControl(elementsArea, theme, std::move(items),
                                             galah::iplug::kRemixIconFont);
  list->SetScrollOffset(mUiElementListScroll);
  mUiElementList = list;
  list->SetSelected(mSelectedUiElement);
  list->OnSelect = [this](const std::string& id)
  {
    mSelectedUiElement = id;
    RequestProductLayout();
  };
  pGraphics->AttachControl(list);

  // List actions: add, edit, duplicate, delete, reorder.
  const float actionWidth = actionsArea.W() / 6.f;
  const IRECT addArea(actionsArea.L, actionsArea.T, actionsArea.L + actionWidth, actionsArea.B);
  const IRECT editArea(addArea.R, actionsArea.T, addArea.R + actionWidth, actionsArea.B);
  const IRECT duplicateArea(editArea.R, actionsArea.T, editArea.R + actionWidth,
                            actionsArea.B);
  const IRECT removeArea(duplicateArea.R, actionsArea.T, duplicateArea.R + actionWidth,
                         actionsArea.B);
  const IRECT upArea(removeArea.R, actionsArea.T, removeArea.R + actionWidth, actionsArea.B);
  const IRECT downArea(upArea.R, actionsArea.T, actionsArea.R, actionsArea.B);

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    addArea, [this](IControl*) { OpenAddElementModal(); }, galah::iplug::kIconRiAddLine,
    iconText, theme.text));
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    editArea, [this](IControl*) { OpenEditElementModal(); }, galah::iplug::kIconRiEditLine,
    iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    duplicateArea,
    [this](IControl*)
    {
      galah::iplug::UiElement* selected = FindUiElement(mSelectedUiElement);

      if (selected == nullptr)
        return;

      galah::iplug::UiElement copy = *selected;
      int suffix = 2;

      while (FindUiElement(copy.id + std::to_string(suffix)) != nullptr)
        ++suffix;

      copy.id += std::to_string(suffix);
      auto& elements = mProject.Ui().elements;
      const auto entry = std::find_if(
        elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
        { return element.id == mSelectedUiElement; });
      PushUndo("ui.duplicate");
      elements.insert(entry == elements.end() ? elements.end() : entry + 1, copy);
      mSelectedUiElement = copy.id;
      mDirty = true;
      ReportProductStatus();
      RequestProductLayout();
    },
    galah::iplug::kIconRiFileCopyLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    removeArea,
    [this](IControl*)
    {
      const std::string id = mSelectedUiElement;

      if (FindUiElement(id) == nullptr)
        return;

      const auto removeElement = [this, id]()
      {
        auto& elements = mProject.Ui().elements;
        const auto entry = std::find_if(
          elements.begin(), elements.end(),
          [&id](const galah::iplug::UiElement& element) { return element.id == id; });

        if (entry == elements.end())
          return;

        PushUndo("ui.remove");
        elements.erase(entry);

        if (mSelectedUiElement == id)
        {
          mSelectedUiElement.clear();

          if (!elements.empty())
            mSelectedUiElement = elements.front().id;
        }

        mDirty = true;
        ReportProductStatus();
        RequestProductLayout();
      };

      if (mConfirm != nullptr)
      {
        mConfirm->Show("Remove UI element?", "The element is removed from the product UI.",
                       "DELETE", removeElement);
        mModalStack.Open(mConfirm);
      }
      else
      {
        removeElement();
      }
    },
    galah::iplug::kIconRiDeleteBinLine, iconText, theme.text));

  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    upArea, [this](IControl*) { MoveSelectedUiElement(-1); }, galah::iplug::kIconRiArrowUpLine,
    iconText, theme.text));
  pGraphics->AttachControl(new galah::iplug::IconButtonControl(
    downArea, [this](IControl*) { MoveSelectedUiElement(1); }, galah::iplug::kIconRiArrowDownLine,
    iconText, theme.text));

  // Canvas controls stay in the sidebar below the list.
  IRECT canvasRows = canvasArea;
  const auto addCanvasRow = [&canvasRows, pGraphics, &theme, &smallText](
                              const char* label, const std::string& value,
                              std::function<void(const char*)> onChange)
  {
    const IRECT row = canvasRows.GetFromTop(22.f);
    canvasRows = canvasRows.GetReducedFromTop(26.f);
    pGraphics->AttachControl(new ITextControl(row.GetFromLeft(64.f), label, smallText));
    auto* entry =
      new galah::iplug::TextEntryControl(row.GetReducedFromLeft(68.f), value.c_str(), theme);
    entry->OnChange = std::move(onChange);
    pGraphics->AttachControl(entry);
  };

  addCanvasRow("Canvas W", std::to_string(mProject.Ui().width),
               [this](const char* text)
               {
                 double value = 0.0;

                 if (ParseNumber(text, value) && value > 0.0)
                 {
                   PushUndo("ui.canvas");
                   mProject.Ui().width = static_cast<int>(value);
                 }

                 mDirty = true;
                 RequestProductLayout();
               });
  addCanvasRow("Canvas H", std::to_string(mProject.Ui().height),
               [this](const char* text)
               {
                 double value = 0.0;

                 if (ParseNumber(text, value) && value > 0.0)
                 {
                   PushUndo("ui.canvas");
                   mProject.Ui().height = static_cast<int>(value);
                 }

                 mDirty = true;
                 RequestProductLayout();
               });
  char tempoText[32];
  std::snprintf(tempoText, sizeof(tempoText), "%.1f",
                 mPreviewTempo.load(std::memory_order_relaxed));
  addCanvasRow("Tempo", tempoText, [this](const char* text)
  {
    double value = 0.0;

    if (ParseNumber(text, value) && value > 0.0)
    {
      mPreviewTempo.store(value, std::memory_order_relaxed);
      ApplyPreviewCalculations();
    }
  });

  const IRECT resourcesRow = canvasRows.GetFromTop(24.f);
  canvasRows = canvasRows.GetReducedFromTop(28.f);
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    resourcesRow, [this](IControl*) { OpenResourcesModal(); }, "RESOURCES", theme,
    theme.header, fieldText));

  const IRECT toggleRow = canvasRows.GetFromTop(24.f);
  const float halfWidth = (toggleRow.W() - 6.f) * 0.5f;
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    IRECT(toggleRow.L, toggleRow.T, toggleRow.L + halfWidth, toggleRow.B),
    [this](IControl*) { OpenThemeEditor(); }, "THEME", theme, theme.header, fieldText));
  pGraphics->AttachControl(new galah::iplug::ActionButtonControl(
    IRECT(toggleRow.R - halfWidth, toggleRow.T, toggleRow.R, toggleRow.B),
    [this](IControl*)
    {
      mPreviewLayout = !mPreviewLayout;
      RequestProductLayout();
    },
    mPreviewLayout ? "LAYOUT" : "LIVE", theme, mPreviewLayout ? theme.accent : theme.header,
    fieldText));

  // ---- Main area: the full-width preview canvas ----
  const IRECT preview = canvas.GetPadded(-10.f);
  RefreshPreviewTheme();

  if (!mProject.Resources().empty())
  {
    for (const auto& [path, bytes] : mProject.Resources())
    {
      const std::filesystem::path file(path);
      const std::string extension = Lowercase(file.extension().string());

      if (extension != ".ttf" && extension != ".otf")
        continue;

      const std::string family = file.stem().string();

      if (family == "remixicon" || family == "fontaudio" ||
          std::find(mLoadedFonts.begin(), mLoadedFonts.end(), family) != mLoadedFonts.end())
        continue;

      if (pGraphics->LoadFont(family.c_str(), const_cast<unsigned char*>(bytes.data()),
                              static_cast<int>(bytes.size())))
        mLoadedFonts.push_back(family);
    }
  }
  else
  {
    for (const auto& [family, path] : AvailableFonts())
    {
      if (std::find(mLoadedFonts.begin(), mLoadedFonts.end(), family) != mLoadedFonts.end())
        continue;

      if (pGraphics->LoadFont(family.c_str(), path.c_str()))
        mLoadedFonts.push_back(family);
    }
  }

  ConfigurePreviewParameters();

  const galah::iplug::UiSpec& spec = mProject.Ui();
  const float specWidth = std::max(1.f, static_cast<float>(spec.width));
  const float specHeight = std::max(1.f, static_cast<float>(spec.height));
  const float scale = std::min(preview.W() / specWidth, preview.H() / specHeight);
  const float width = specWidth * scale;
  const float height = specHeight * scale;
  const IRECT frame(preview.MW() - width * 0.5f, preview.MH() - height * 0.5f,
                    preview.MW() + width * 0.5f, preview.MH() + height * 0.5f);

  pGraphics->AttachControl(new ILambdaControl(
    frame,
    [this](IControl*, IGraphics& g, const IRECT& bounds)
    {
      g.FillRect(mPreviewTheme.background, bounds);
      g.DrawRect(mPreviewTheme.panelBorder, bounds, nullptr, 1.f);
    },
    DEFAULT_ANIMATION_DURATION, false, false, kNoParameter, true));

  const bool showFooter = [this]()
  {
    const std::vector<std::string>& formats = mProject.Product().formats;

    if (formats.empty())
      return true;

    for (const std::string& format : formats)
    {
      if (Lowercase(format) == "app")
        return true;
    }

    return false;
  }();

  if (mPreviewLayout)
  {
    auto* layout = new galah::iplug::UiLayoutControl(frame, spec, theme);
    layout->SetSelected(mSelectedUiElement);
    layout->OnChange = [this](const std::string& id, const IRECT& bounds)
    {
      mSelectedUiElement = id;
      ApplyUiBounds(id, bounds);
    };
    layout->OnSelect = [this](const std::string& id)
    {
      mSelectedUiElement = id;

      if (mUiElementList != nullptr)
        mUiElementList->SetSelected(id);
    };
    pGraphics->AttachControl(layout);
    pGraphics->AttachControl(
      new galah::iplug::ProductChromePlaceholderControl(frame, mPreviewTheme, scale, showFooter));
    return;
  }

  const auto mapBounds = [&frame, scale](const galah::iplug::UiElement& element)
  {
    return IRECT(frame.L + element.x * scale, frame.T + element.y * scale,
                 frame.L + (element.x + element.width) * scale,
                 frame.T + (element.y + element.height) * scale);
  };

  const auto previewIndex = [this](const std::string& id)
  {
    const std::vector<galah::ExposedParameter> parameters =
      mProject.Graph().ExposedParameters();
    int hostIndex = 0;

    for (const galah::ExposedParameter& parameter : parameters)
    {
      if (IsOutputOnly(parameter))
        continue;

      if (hostIndex >= kPreviewParameterCount)
        break;

      if (parameter.id == id)
        return kPreviewParameter + hostIndex;

      ++hostIndex;
    }

    return -1;
  };

  const auto elementLabels = [this](const std::string& id)
  {
    for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    {
      if (parameter.id != id)
        continue;

      if (!parameter.valueLabels.empty())
        return parameter.valueLabels;

      const int store =
        mActiveGraph != nullptr ? galah::FindParameterIndex(*mActiveGraph, parameter.path) : -1;

      if (store >= 0 && store < static_cast<int>(mParameters.size()))
        return mParameters[static_cast<std::size_t>(store)].desc.valueLabels;

      return std::vector<std::string>{};
    }

    return std::vector<std::string>{};
  };

  const auto storeIndex = [this](const std::string& id)
  {
    if (mActiveGraph == nullptr)
      return -1;

    for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    {
      if (parameter.id == id)
        return galah::FindParameterIndex(*mActiveGraph, parameter.path);
    }

    return -1;
  };

  galah::iplug::UiBinding binding;
  binding.parameterIndex = previewIndex;
  binding.parameterBound = [this](const std::string& id)
  {
    for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    {
      if (parameter.id == id)
        return true;
    }

    return false;
  };
  binding.parameterActive = [this](const std::string& id)
  { return PreviewParameterActive(id); };
  binding.action = [this](const std::string& action)
  {
    if (action == "tap-tempo")
    {
      const double now = std::chrono::duration<double>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
      mPreviewTapTempo.Tap(now);
      mPreviewTempo.store(mPreviewTapTempo.TempoBpm(), std::memory_order_relaxed);
      ApplyPreviewCalculations();
      char text[48];
      std::snprintf(text, sizeof(text), "tap tempo: %.1f BPM", mPreviewTapTempo.TempoBpm());
      mStatus = text;
    }
    else if (action.rfind("exposed:", 0) == 0)
    {
      const std::string actionId = action.substr(8);

      if (mActiveGraph == nullptr || mGraphDirty.load())
      {
        mStatus = "calibrate: graph needs a rebuild";
      }
      else
      {
        galah::ExposedActionTarget target;
        std::string error;

        if (!galah::ResolveExposedActionTarget(mProject.Graph().Description(), *mActiveGraph,
                                               actionId, target, error))
        {
          mStatus = "action: " + error;
        }
        else if (!StartCalibrationJob(target.scope, target.nodeId))
        {
          mStatus = "action: cannot start calibration";
        }
      }
    }
    else
    {
      mStatus = "action: " + action;
    }

    RefreshStatus();
  };
  binding.fileBound = [this](const std::string& id)
  {
    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
        return true;
    }

    return false;
  };
  binding.fileActive = [this](const std::string& id)
  {
    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
        return file.targetNode >= 0;
    }

    return false;
  };
  binding.filePath = [this](const std::string& id)
  {
    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
        return file.path;
    }

    return std::string();
  };
  binding.chooseFile = [this, pGraphics](const std::string& id)
  {
    std::string extension;

    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
      {
        extension = file.extension;
        break;
      }
    }

    WDL_String fileName;
    WDL_String dialogPath;
    pGraphics->PromptForFile(
      fileName, dialogPath, EFileAction::Open, extension.c_str(),
      [this, id](const WDL_String& chosenName, const WDL_String& chosenPath)
      {
        if (chosenName.GetLength() == 0)
          return;

        const std::filesystem::path file = galah::iplug::ResolveDialogPath(chosenName, chosenPath);
        const std::vector<galah::ExposedFile> files = mProject.Graph().ExposedFiles();

        for (const galah::ExposedFile& entry : files)
        {
          if (entry.id != id || entry.targetNode < 0 || entry.targetSlot.empty())
            continue;

          const std::uint64_t nodeId = mProject.Graph().NodeIdAt(entry.targetNode);

          if (nodeId == 0)
            continue;

          PushUndo("file:" + id);

          if (mProject.Graph().SetState(nodeId, entry.targetSlot,
                                        galah::iplug::Utf8FromPath(file)))
          {
            mDirty = true;
            mGraphDirty.store(true, std::memory_order_release);
            mStatus = "file: " + galah::iplug::Utf8FromPath(file.filename());
            RefreshStatus();
            const std::string newPath = galah::iplug::Utf8FromPath(file);

            for (const galah::iplug::AttachedUiElement& attached : mPreviewAttached)
            {
              if (attached.control != nullptr && attached.element != nullptr &&
                  attached.element->type == galah::iplug::UiElementType::FileSelector &&
                  attached.element->parameter == id)
              {
                static_cast<galah::iplug::FileSelectorControl*>(attached.control)
                  ->SetPath(newPath);
              }
            }
          }
          break;
        }
      });
  };
  binding.labels = [elementLabels](const galah::iplug::UiElement& element)
  { return elementLabels(element.parameter); };
  binding.clipBounds = frame;
  binding.bitmap = [this, pGraphics](const std::string& asset)
  {
    if (asset.empty())
      return IBitmap();

    const auto cached = mBitmaps.find(asset);

    if (cached != mBitmaps.end())
      return cached->second;

    for (const auto& [path, bytes] : mProject.Resources())
    {
      const std::filesystem::path file(path);

      if (file.filename().string() != asset && file.generic_string() != asset)
        continue;

      const IBitmap bitmap = pGraphics->LoadBitmap(asset.c_str(), bytes.data(),
                                                   static_cast<int>(bytes.size()));

      if (bitmap.IsValid())
        mBitmaps.emplace(asset, bitmap);

      return bitmap;
    }

    if (mDocumentPath.empty())
      return IBitmap();

    std::error_code error;
    std::filesystem::path file = mDocumentPath.parent_path() / "resources" / asset;

    if (!std::filesystem::exists(file, error))
      file = mDocumentPath.parent_path() / "resources" / "images" / asset;

    if (!std::filesystem::exists(file, error))
      return IBitmap();

    const IBitmap bitmap = pGraphics->LoadBitmap(file.string().c_str());

    if (bitmap.IsValid())
      mBitmaps.emplace(asset, bitmap);

    return bitmap;
  };

  mPreviewAttached =
    galah::iplug::AttachUiElements(*pGraphics, spec, mPreviewTheme, binding, mapBounds, scale);

  mPreviewMeters.clear();
  mPreviewTuners.clear();

  for (const galah::iplug::AttachedUiElement& entry : mPreviewAttached)
  {
    if (entry.element->type == galah::iplug::UiElementType::Meter)
    {
      PreviewMeter meter;
      meter.control = static_cast<galah::iplug::GainMeterControl*>(entry.control);
      meter.left = storeIndex(entry.element->parameter);
      meter.right = entry.element->parameterRight.empty()
                      ? meter.left
                      : storeIndex(entry.element->parameterRight);

      if (meter.control != nullptr && meter.left >= 0)
        mPreviewMeters.push_back(meter);
    }
    else if (entry.element->type == galah::iplug::UiElementType::Tuner)
    {
      PreviewTuner tuner;
      tuner.control = static_cast<galah::iplug::TunerControl*>(entry.control);
      tuner.frequency = storeIndex(entry.element->parameter);
      tuner.level = entry.element->parameterRight.empty()
                      ? -1
                      : storeIndex(entry.element->parameterRight);

      if (tuner.control != nullptr && tuner.frequency >= 0)
        mPreviewTuners.push_back(tuner);
    }
  }

  pGraphics->AttachControl(
    new galah::iplug::ProductChromePlaceholderControl(frame, mPreviewTheme, scale, showFooter));

  SendCurrentParamValuesFromDelegate();
}

galah::iplug::UiElement* GalahStudio::FindUiElement(const std::string& id)
{
  for (galah::iplug::UiElement& element : mProject.Ui().elements)
  {
    if (element.id == id)
      return &element;
  }

  return nullptr;
}

void GalahStudio::ApplyUiBounds(const std::string& id, const IRECT& bounds)
{
  galah::iplug::UiElement* element = FindUiElement(id);

  if (element == nullptr)
    return;

  PushUndo("ui.bounds:" + id);
  element->x = bounds.L;
  element->y = bounds.T;
  element->width = bounds.W();
  element->height = bounds.H();
  mDirty = true;
  RequestProductLayout();
}

void GalahStudio::MoveSelectedUiElement(int delta)
{
  auto& elements = mProject.Ui().elements;
  const auto entry = std::find_if(
    elements.begin(), elements.end(), [this](const galah::iplug::UiElement& element)
    { return element.id == mSelectedUiElement; });

  if (entry == elements.end())
    return;

  const int index = static_cast<int>(std::distance(elements.begin(), entry));
  const int target = index + delta;

  if (target < 0 || target >= static_cast<int>(elements.size()))
    return;

  PushUndo();
  std::swap(elements[static_cast<std::size_t>(index)],
            elements[static_cast<std::size_t>(target)]);
  mDirty = true;
  RequestProductLayout();
}

GalahStudio::DocumentSnapshot GalahStudio::Capture() const
{
  return {mDocument, mSelectedUiElement};
}

void GalahStudio::PushUndo(const std::string& key)
{
  DocumentHistory& history = mHistory;
  const auto now = std::chrono::steady_clock::now();

  // A drag or a held arrow key arrives as many changes: keep one entry per
  // gesture by coalescing pushes with the same key inside a short window.
  if (!key.empty() && key == history.lastKey &&
      now - history.lastTime < std::chrono::milliseconds(800))
  {
    history.lastTime = now;
    return;
  }

  history.lastKey = key;
  history.lastTime = now;
  history.undo.push_back(Capture());
  constexpr std::size_t kMaxUndo = 100;

  if (history.undo.size() > kMaxUndo)
    history.undo.erase(history.undo.begin());

  history.redo.clear();
}

void GalahStudio::Restore(const DocumentSnapshot& snapshot)
{
  // Keep the theme editor open across an undo/redo of a theme change.
  if (mThemeModal != nullptr && mModalStack.IsOpen(mThemeModal))
    mReopenThemeModal = true;

  CancelCalibration();
  mRequiresPrepareSync.store(false, std::memory_order_release);
  mDocument = snapshot.document;
  mSelectedUiElement = snapshot.selectedUiElement;
  mDirty = true;
  RequestProductLayout();
  // The graph may be an older one: recompile and hand it over.
  RebuildGraph(false);
  ReportProductStatus();
}

void GalahStudio::Undo()
{
  DocumentHistory& history = mHistory;

  if (history.undo.empty())
    return;

  history.redo.push_back(Capture());
  const DocumentSnapshot snapshot = history.undo.back();
  history.undo.pop_back();
  history.lastKey.clear();
  Restore(snapshot);
}

void GalahStudio::Redo()
{
  DocumentHistory& history = mHistory;

  if (history.redo.empty())
    return;

  history.undo.push_back(Capture());
  const DocumentSnapshot snapshot = history.redo.back();
  history.redo.pop_back();
  history.lastKey.clear();
  Restore(snapshot);
}

void GalahStudio::ClearHistories()
{
  mHistory = {};
}

void GalahStudio::ConfigurePreviewParameters()
{
  const std::vector<galah::ExposedParameter> exposed = mProject.Graph().ExposedParameters();

  // A preview slot mirrors how the product's host parameter is exposed: a
  // toggle, a labelled choice, or a continuous number. IParam::Init replaces
  // the whole definition (including stale display texts from earlier labels).
  const auto resetSlot = [](IParam& param, const IParam& definition, double value)
  {
    param.Init(definition);
    param.Set(value);
  };

  for (int index = 0; index < kPreviewParameterCount; ++index)
  {
    IParam* param = GetParam(kPreviewParameter + index);
    const galah::ExposedParameter* parameter =
      HostExposedAt(exposed, index);

    if (parameter == nullptr)
    {
      IParam definition;
      definition.InitDouble("Preview", 0.0, 0.0, 1.0, 0.001, "");
      resetSlot(*param, definition, 0.0);
      continue;
    }

    const galah::HostParameterDomain domain =
      galah::HostParameterDomainOf(*parameter);
    IParam definition;

    if (domain.kind == galah::HostParameterDomain::Kind::Toggle)
    {
      definition.InitBool(parameter->name.c_str(), domain.defaultValue >= 0.5,
                          parameter->unit.c_str(), 0, parameter->group.c_str(),
                          domain.valueLabels[0].c_str(), domain.valueLabels[1].c_str());
    }
    else if (domain.kind == galah::HostParameterDomain::Kind::Choice)
    {
      const int minValue = static_cast<int>(std::lround(domain.minValue));
      const int maxValue = static_cast<int>(std::lround(domain.maxValue));
      const int defaultValue = static_cast<int>(std::lround(domain.defaultValue));
      const int count = static_cast<int>(domain.valueLabels.size());

      if (minValue == 0)
        definition.InitEnum(parameter->name.c_str(), defaultValue, count,
                            parameter->unit.c_str(), 0, parameter->group.c_str());
      else
        definition.InitInt(parameter->name.c_str(), defaultValue, minValue, maxValue,
                           parameter->unit.c_str(), 0, parameter->group.c_str());

      for (int item = 0; item < count; ++item)
        definition.SetDisplayText(
          minValue + item, domain.valueLabels[static_cast<std::size_t>(item)].c_str());
    }
    else
    {
      const double skew =
        std::isfinite(parameter->skew) && parameter->skew > 0.0 ? parameter->skew : 1.0;
      const IParam::DisplayFunc display = ExposedDisplayFunc(*parameter);
      const double step =
        std::max((domain.maxValue - domain.minValue) / 1000.0, 1e-6);
      definition.InitDouble(parameter->name.c_str(), domain.defaultValue, domain.minValue,
                            domain.maxValue, step, "", 0, parameter->group.c_str(),
                            IParam::ShapePowCurve(skew), IParam::kUnitCustom, display);
    }

    // Start from the live graph value, not the document default.
    double value = domain.defaultValue;

    if (mActiveGraph != nullptr)
    {
      const int store = galah::FindParameterIndex(*mActiveGraph, parameter->path);

      if (store >= 0)
        value = mActiveGraph->GetParameter(store);
    }

    resetSlot(*param, definition, value);
  }
}

bool GalahStudio::PreviewParameterActive(const std::string& id) const
{
  if (mActiveGraph == nullptr)
    return true;

  for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
  {
    if (parameter.id == id)
      return galah::IsParameterActive(*mActiveGraph, parameter.path);
  }

  return true;
}

void GalahStudio::UpdatePreviewUiState()
{
  if (mPreviewAttached.empty())
    return;

  galah::iplug::UiBinding binding;
  binding.parameterBound = [this](const std::string& id)
  {
    for (const galah::ExposedParameter& parameter : mProject.Graph().ExposedParameters())
    {
      if (parameter.id == id)
        return true;
    }

    return false;
  };
  binding.parameterActive = [this](const std::string& id)
  { return PreviewParameterActive(id); };
  binding.fileBound = [this](const std::string& id)
  {
    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
        return true;
    }

    return false;
  };
  binding.fileActive = [this](const std::string& id)
  {
    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == id)
        return file.targetNode >= 0;
    }

    return false;
  };
  galah::iplug::UpdateUiElementDisabled(mPreviewAttached, binding);

  for (const galah::iplug::AttachedUiElement& entry : mPreviewAttached)
  {
    if (entry.control == nullptr || entry.element == nullptr ||
        entry.element->type != galah::iplug::UiElementType::FileSelector)
      continue;

    for (const galah::ExposedFile& file : mProject.Graph().ExposedFiles())
    {
      if (file.id == entry.element->parameter)
      {
        static_cast<galah::iplug::FileSelectorControl*>(entry.control)->SetPath(file.path);
        break;
      }
    }
  }
}

void GalahStudio::UpdatePreviewMeters()
{
  if (mActiveGraph == nullptr || (mPreviewMeters.empty() && mPreviewTuners.empty()))
    return;

  for (PreviewMeter& meter : mPreviewMeters)
  {
    if (meter.control == nullptr)
      continue;

    const double left = meter.left >= 0 ? mActiveGraph->GetParameter(meter.left) : 0.0;
    const double right = meter.right >= 0 ? mActiveGraph->GetParameter(meter.right) : left;

    if (std::abs(left - meter.lastLeft) < 1e-4 && std::abs(right - meter.lastRight) < 1e-4)
      continue;

    meter.lastLeft = left;
    meter.lastRight = right;
    meter.control->SetValue(left, 0);
    meter.control->SetValue(right, 1);
    meter.control->SetDirty(false);
  }

  for (PreviewTuner& tuner : mPreviewTuners)
  {
    if (tuner.control == nullptr)
      continue;

    const double frequency =
      tuner.frequency >= 0 ? mActiveGraph->GetParameter(tuner.frequency) : 0.0;
    const double level = tuner.level >= 0 ? mActiveGraph->GetParameter(tuner.level) : 1.0;

    if (std::abs(frequency - tuner.lastFrequency) < 1e-3 &&
        std::abs(level - tuner.lastLevel) < 1e-4)
      continue;

    tuner.lastFrequency = frequency;
    tuner.lastLevel = level;
    tuner.control->SetPitch(frequency, level);
  }
}

void GalahStudio::OpenThemeEditor()
{
  galah::iplug::UiTheme& uiTheme = mProject.Ui().theme;

  // Seed the editable overrides from what the preview currently shows.
  if (!uiTheme.palette)
    uiTheme.palette = PaletteFromTheme(mPreviewTheme);

  if (!uiTheme.sizes)
    uiTheme.sizes = ScaleFromTheme(mPreviewTheme);

  // The modal's fields are built when it is attached; show the seeded values.
  if (mThemeModal != nullptr)
    mThemeModal->SyncFromTarget();

  mModalStack.Open(mThemeModal);
}
#endif


