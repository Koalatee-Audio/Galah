#include "galahiplug/ParameterField.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "galahiplug/DrawHelpers.h"
#include "galahiplug/Icons.h"
#include "galahiplug/NumericEntry.h"
#include "galahiplug/TextHelpers.h"

namespace galah::iplug
{
namespace
{
using ::iplug::igraphics::EAlign;
using ::iplug::igraphics::IGraphics;
using ::iplug::igraphics::IPopupMenu;
using ::iplug::igraphics::IRECT;
using ::iplug::igraphics::IText;
} // namespace

ParameterField::ParameterField(galah::ParameterDesc desc, const Theme& theme)
: mDesc(std::move(desc))
, mTheme(theme)
, mValue(mDesc.defaultValue)
{
}

float ParameterField::Height() const
{
  return mTheme.textSmall + 12.f;
}

bool ParameterField::IsEnumerated() const
{
  return galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped) ||
         galah::HasFlag(mDesc.flags, galah::ParameterFlags::Boolean);
}

IRECT ParameterField::ValueBounds(const IRECT& bounds) const
{
  const bool enumerated = IsEnumerated();
  const float maxWidth = enumerated ? 140.f : 96.f;
  const float fraction = enumerated ? 0.64f : 0.6f;
  return bounds.GetFromRight(std::min(maxWidth, bounds.W() * fraction))
    .GetPadded(0.f, -3.f, 0.f, -3.f);
}

std::string ParameterField::Format() const
{
  char text[96] = {};

  if (IsEnumerated() && !mDesc.valueLabels.empty() && mValue >= mDesc.minValue &&
      mValue <= mDesc.maxValue)
  {
    const int label = static_cast<int>(std::llround(mValue - mDesc.minValue));

    if (label >= 0 && label < static_cast<int>(mDesc.valueLabels.size()))
    {
      std::snprintf(text, sizeof(text), "%s",
                    mDesc.valueLabels[static_cast<std::size_t>(label)].c_str());
      return text;
    }
  }

  // Keep the stored value first: it is what the user edits ("1.5 (150%)").
  return galah::FormatParameterValue(mValue, mDesc.unit, mDesc.displayScale);
}

void ParameterField::Draw(IGraphics& g, const IRECT& bounds) const
{
  const IRECT valueBounds = ValueBounds(bounds);
  g.DrawText(IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody),
             (mLabel.empty() ? mDesc.id : mLabel).c_str(),
             bounds.GetReducedFromRight(valueBounds.W() + 6.f));

  const bool enumerated = IsEnumerated();
  const ::iplug::igraphics::IColor color = mReadOnly ? mTheme.dimText : mTheme.text;
  g.FillRoundRect(mReadOnly ? mTheme.panel : mTheme.background, valueBounds, 3.f);
  g.DrawRoundRect(mTheme.panelBorder, FramedButtonRect(valueBounds), 3.f, nullptr, 1.f);

  if (enumerated)
  {
    // Enums and Booleans are always dropdown fields: current label + chevron.
    const float chevronWidth = std::min(mTheme.textSmall + 4.f, valueBounds.W() * 0.3f);
    const IRECT textBounds = valueBounds.GetPadded(-4.f, 0.f, -chevronWidth, 0.f);
    const IText textStyle =
      IText(mTheme.textSmall, EAlign::Near, color).WithFont(mTheme.fontBody);
    g.DrawText(textStyle, FitText(g, Format().c_str(), textStyle, textBounds.W()).Get(),
               textBounds);
    const IText chevron =
      IText(mTheme.textSmall, EAlign::Center, mTheme.dimText).WithFont(kRemixIconFont);
    g.DrawText(chevron, kIconRiArrowDownSLine, valueBounds.GetFromRight(chevronWidth));
    return;
  }

  g.DrawText(IText(mTheme.textSmall, EAlign::Center, color).WithFont(mTheme.fontBody),
             Format().c_str(), valueBounds);
}

void ParameterField::OpenEditor(::iplug::igraphics::IControl& control, const IRECT& bounds)
{
  const IRECT valueBounds = ValueBounds(bounds);
  const bool enumerated = IsEnumerated();

  if (enumerated && std::isfinite(mDesc.minValue) && std::isfinite(mDesc.maxValue) &&
      mDesc.maxValue >= mDesc.minValue)
  {
    mMenu = std::make_unique<IPopupMenu>();
    const int rangeCount =
      static_cast<int>(std::floor(mDesc.maxValue - mDesc.minValue + 0.5)) + 1;
    const int labelCount = mDesc.valueLabels.empty()
                             ? rangeCount
                             : std::min<int>(static_cast<int>(mDesc.valueLabels.size()),
                                             rangeCount);

    for (int item = 0; item < labelCount; ++item)
    {
      std::string label;

      if (!mDesc.valueLabels.empty())
        label = mDesc.valueLabels[static_cast<std::size_t>(item)];
      else
        label = galah::FormatParameterValue(mDesc.minValue + static_cast<double>(item),
                                            mDesc.unit, mDesc.displayScale);

      mMenu->AddItem(new IPopupMenu::Item(label.c_str(), IPopupMenu::Item::kNoFlags,
                                         static_cast<int>(mDesc.minValue) + item));
    }

    control.GetUI()->CreatePopupMenu(control, *mMenu, valueBounds, 0);
    return;
  }

  const IText entryText = IText(mTheme.textSmall, EAlign::Center, mTheme.text)
                            .WithTEColors(mTheme.background, mTheme.text)
                            .WithFont(mTheme.fontBody);
  char text[64];
  FormatNumericEntryValue(mValue, text, sizeof(text));
  control.GetUI()->CreateTextEntry(control, entryText, valueBounds, text, 0);
}

bool ParameterField::CompleteText(const char* str)
{
  double parsed = 0.0;

  if (!ParseNumericEntry(str, parsed))
    return false;

  const double value = galah::SnapToDomain(mDesc, parsed);
  mValue = value;

  if (OnChange)
    OnChange(value);

  return true;
}

bool ParameterField::CompleteMenu(IPopupMenu* pSelectedMenu)
{
  if (pSelectedMenu == nullptr)
    return false;

  IPopupMenu::Item* item = pSelectedMenu->GetChosenItem();

  if (item == nullptr)
    return false;

  mValue = static_cast<double>(item->GetTag());

  if (OnChange)
    OnChange(mValue);

  return true;
}
} // namespace galah::iplug
