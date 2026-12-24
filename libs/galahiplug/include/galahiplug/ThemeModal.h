#pragma once

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "galahiplug/Buttons.h"
#include "galahiplug/ColorSwatchControl.h"
#include "galahiplug/MenuFieldControl.h"
#include "galahiplug/Modal.h"
#include "galahiplug/TextEntryControl.h"
#include "galahiplug/Theme.h"
#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/**
 * Theme editor for the product document: mode, font families, type scale and
 * the eight palette colors. It edits the UiTheme in place and reports each
 * change by key ("mode", "fontBody", "size:small", "color:accent"...), so the
 * lab can refresh its preview live. It never touches the document itself.
 *
 * Editing a color or a text size switches the mode to Custom: preset modes
 * ignore those overrides.
 */
class ThemeModal final : public ModalPopupControl
{
public:
  using ChangeFunc = std::function<void(const std::string& key)>;

  ThemeModal(const ::iplug::igraphics::IRECT& bounds,
             const ::iplug::igraphics::IRECT& panelBounds, const Theme& theme,
             UiTheme& target, std::vector<std::string> fontFamilies, ChangeFunc onChange)
  : ModalPopupControl(bounds, panelBounds, theme)
  , mTheme(theme)
  , mTarget(target)
  , mFontFamilies(std::move(fontFamilies))
  , mOnChange(std::move(onChange))
  {
    SetIgnoreMouse(false);
    SetAttachFunc([this](::iplug::igraphics::IContainerBase*, const ::iplug::igraphics::IRECT&)
                  { AttachRows(); });
    SetEscapeAction([this]() { Hide(true); });
  }

  void Draw(::iplug::igraphics::IGraphics& g) override
  {
    // No backdrop: the point of editing here is watching the preview change.
    g.FillRoundRect(mTheme.panel, mPanelBounds, 8.f);
    g.DrawRoundRect(mTheme.panelBorder, mPanelBounds, 8.f, nullptr, 1.f);
    g.DrawText(::iplug::igraphics::IText(mTheme.textLarge, ::iplug::igraphics::EAlign::Center,
                                        mTheme.text)
                 .WithFont(mTheme.fontDisplay),
               "THEME",
               ::iplug::igraphics::IRECT(mPanelBounds.L + 20.f, mPanelBounds.T + 14.f,
                                         mPanelBounds.R - 20.f, mPanelBounds.T + 44.f));
  }

  /** Re-reads every field from the theme being edited (after external seeding
   *  or a change). */
  void SyncFromTarget()
  {
    if (mMode != nullptr)
      mMode->SetValue(ModeName(mTarget.mode));

    if (mTarget.palette)
    {
      for (int index = 0; index < kColorCount; ++index)
      {
        if (mSwatches[index] != nullptr)
          mSwatches[index]->SetColor(ToIColor(Role(*mTarget.palette, index)));
      }
    }

    if (mTarget.sizes)
    {
      for (int index = 0; index < 4; ++index)
      {
        if (mSizeEntries[index] == nullptr)
          continue;

        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", Size(*mTarget.sizes, index));
        mSizeEntries[index]->SetText(text);
      }
    }
  }

private:
  static constexpr int kColorCount = 8;
  static constexpr float kRowHeight = 22.f;
  static constexpr float kRowStep = 27.f;

  ::iplug::igraphics::IRECT RowRect(int row, bool right) const
  {
    const float left = right ? mPanelBounds.MW() + 10.f : mPanelBounds.L + 20.f;
    const float rightEdge = right ? mPanelBounds.R - 20.f : mPanelBounds.MW() - 10.f;
    const float top = mPanelBounds.T + 60.f + static_cast<float>(row) * kRowStep;
    return {left, top, rightEdge, top + kRowHeight};
  }

  static const char* ModeName(UiTheme::Mode mode)
  {
    switch (mode)
    {
      case UiTheme::Mode::Dark: return "dark";
      case UiTheme::Mode::Light: return "light";
      case UiTheme::Mode::Custom: return "custom";
    }

    return "dark";
  }

  static UiTheme::Mode ModeFromName(const std::string& name)
  {
    if (name == "light")
      return UiTheme::Mode::Light;

    if (name == "custom")
      return UiTheme::Mode::Custom;

    return UiTheme::Mode::Dark;
  }

  static ::iplug::igraphics::IColor ToIColor(const UiColor& color)
  {
    return ::iplug::igraphics::IColor(color.a, color.r, color.g, color.b);
  }

  static const char* RoleName(int index)
  {
    static const char* const kNames[kColorCount] = {"Background", "Panel", "Border",  "Header",
                                                    "Text",       "Dim text", "Accent", "Danger"};
    return index >= 0 && index < kColorCount ? kNames[index] : "Color";
  }

  static UiColor& Role(UiPalette& palette, int index)
  {
    switch (index)
    {
      case 0: return palette.background;
      case 1: return palette.panel;
      case 2: return palette.panelBorder;
      case 3: return palette.header;
      case 4: return palette.text;
      case 5: return palette.dimText;
      case 6: return palette.accent;
      default: return palette.danger;
    }
  }

  static float& Size(UiTypeScale& sizes, int index)
  {
    switch (index)
    {
      case 0: return sizes.textSmall;
      case 1: return sizes.textNormal;
      case 2: return sizes.textLarge;
      default: return sizes.textTitle;
    }
  }

  static const char* SizeName(int index)
  {
    static const char* const kNames[4] = {"Small", "Normal", "Large", "Title"};
    return index >= 0 && index < 4 ? kNames[index] : "Size";
  }

  void Changed(const std::string& key)
  {
    if (mOnChange)
      mOnChange(key);

    SyncFromTarget();
  }

  void AttachRows()
  {
    using namespace ::iplug::igraphics;
    const IText labelText =
      IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody);
    const IText fieldText =
      IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody);

    const auto addLabel = [this, &labelText](const IRECT& row, const char* text)
    { AddChildControl(new ITextControl(row.GetFromLeft(74.f), text, labelText)); };

    // Mode.
    {
      const IRECT row = RowRect(0, false);
      addLabel(row, "Mode");
      mMode = new MenuFieldControl(row.GetReducedFromLeft(78.f), fieldText, mTheme);
      mMode->SetItems({"dark", "light", "custom"});
      mMode->SetValue(ModeName(mTarget.mode));
      mMode->OnChange = [this](const std::string& value)
      {
        mTarget.mode = ModeFromName(value);
        Changed("mode");
      };
      AddChildControl(mMode);
    }

    // Font families: empty means the theme's default.
    const auto addFontRow = [&](int rowIndex, const char* label, std::string& font)
    {
      const IRECT row = RowRect(rowIndex, false);
      addLabel(row, label);
      std::vector<std::string> families = mFontFamilies;
      families.insert(families.begin(), "");
      auto* menu = new MenuFieldControl(row.GetReducedFromLeft(78.f), fieldText, mTheme);
      menu->SetEmptyLabel("(default)");
      menu->SetItems(families);
      menu->SetValue(font);
      menu->OnChange = [this, &font](const std::string& value)
      {
        font = value;
        Changed("font");
      };
      AddChildControl(menu);
    };

    addFontRow(1, "Body font", mTarget.fontBody);
    addFontRow(2, "Display font", mTarget.fontDisplay);

    // Type scale.
    for (int index = 0; index < 4; ++index)
    {
      const IRECT row = RowRect(3 + index, false);
      addLabel(row, SizeName(index));
      char text[32] = {};

      if (mTarget.sizes)
        std::snprintf(text, sizeof(text), "%.6g", Size(*mTarget.sizes, index));

      auto* entry =
        new TextEntryControl(row.GetReducedFromLeft(78.f), text, mTheme);
      entry->OnChange = [this, index](const char* value)
      {
        char* end = nullptr;
        const double parsed = std::strtod(value, &end);

        if (end == value || !(parsed > 0.0))
          return;

        if (!mTarget.sizes)
          mTarget.sizes = UiTypeScale{};

        Size(*mTarget.sizes, index) = static_cast<float>(parsed);
        mTarget.mode = UiTheme::Mode::Custom;
        Changed(std::string("size:") + SizeName(index));
      };
      mSizeEntries[index] = entry;
      AddChildControl(entry);
    }

    // Palette.
    for (int index = 0; index < kColorCount; ++index)
    {
      const IRECT row = RowRect(index, true);
      addLabel(row, RoleName(index));
      auto* swatch = new ColorSwatchControl(
        row.GetReducedFromLeft(82.f),
        mTarget.palette ? ToIColor(Role(*mTarget.palette, index)) : IColor());
      swatch->OnClick = [this, index, swatch]() { OpenPicker(index, *swatch); };
      mSwatches[index] = swatch;
      AddChildControl(swatch);
    }

    const IRECT closeRow(mPanelBounds.MW() - 50.f, mPanelBounds.B - 40.f,
                         mPanelBounds.MW() + 50.f, mPanelBounds.B - 12.f);
    AddChildControl(new ActionButtonControl(
      closeRow, [this](IControl*) { Hide(true); }, "CLOSE", mTheme, mTheme.panel,
      IText(mTheme.textSmall, EAlign::Center, mTheme.text).WithFont(mTheme.fontBody)));
  }

  void OpenPicker(int index, ColorSwatchControl& swatch)
  {
    ::iplug::igraphics::IGraphics* pUI = GetUI();

    if (pUI == nullptr)
      return;

    if (!mTarget.palette)
      mTarget.palette = UiPalette{};

    const ::iplug::igraphics::IColor color = ToIColor(Role(*mTarget.palette, index));
    ::iplug::igraphics::IColor editable = color;
    pUI->PromptForColor(
      editable, RoleName(index),
      [this, index](const ::iplug::igraphics::IColor& chosen)
      {
        if (!mTarget.palette)
          mTarget.palette = UiPalette{};

        Role(*mTarget.palette, index) = UiColor{chosen.R, chosen.G, chosen.B, chosen.A};
        mTarget.mode = UiTheme::Mode::Custom;
        Changed(std::string("color:") + RoleName(index));
      },
      swatch.GetRECT());
  }

  const Theme& mTheme;
  UiTheme& mTarget;
  std::vector<std::string> mFontFamilies;
  ChangeFunc mOnChange;
  MenuFieldControl* mMode = nullptr;
  TextEntryControl* mSizeEntries[4] = {};
  ColorSwatchControl* mSwatches[kColorCount] = {};
};
} // namespace galah::iplug
