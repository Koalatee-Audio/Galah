#include "galahiplug/ParameterField.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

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

IRECT ParameterField::ValueBounds(const IRECT& bounds) const
{
  return bounds.GetFromRight(std::min(92.f, bounds.W() * 0.6f)).GetPadded(0.f, 3.f, 0.f, 3.f);
}

std::string ParameterField::Format() const
{
  char text[96] = {};

  if (!mDesc.valueLabels.empty() && mValue >= mDesc.minValue && mValue <= mDesc.maxValue)
  {
    const int label = static_cast<int>(std::llround(mValue - mDesc.minValue));

    if (label >= 0 && label < static_cast<int>(mDesc.valueLabels.size()))
    {
      std::snprintf(text, sizeof(text), "%s",
                    mDesc.valueLabels[static_cast<std::size_t>(label)].c_str());
      return text;
    }
  }

  // %.6g keeps ordinary audio values out of scientific notation (10000, not
  // 1e+04) while staying short enough for the field.
  if (mDesc.displayScale != 1.0)
  {
    // Keep the stored value first: it is what the user edits. "1.5 (150%)".
    std::snprintf(text, sizeof(text), "%.6g (%.6g%s)", mValue, mValue * mDesc.displayScale,
                  mDesc.unit.c_str());
  }
  else if (!mDesc.unit.empty())
  {
    std::snprintf(text, sizeof(text), "%.6g %s", mValue, mDesc.unit.c_str());
  }
  else
  {
    std::snprintf(text, sizeof(text), "%.6g", mValue);
  }

  return text;
}

void ParameterField::Draw(IGraphics& g, const IRECT& bounds) const
{
  const IRECT valueBounds = ValueBounds(bounds);
  g.DrawText(IText(mTheme.textSmall, EAlign::Near, mTheme.dimText).WithFont(mTheme.fontBody),
             mDesc.id.c_str(), bounds.GetReducedFromRight(valueBounds.W() + 6.f));
  g.FillRoundRect(mTheme.inputFill, valueBounds, 3.f);
  g.DrawText(IText(mTheme.textSmall, EAlign::Center, mTheme.inputText).WithFont(mTheme.fontBody),
             Format().c_str(), valueBounds);
}

void ParameterField::OpenEditor(::iplug::igraphics::IControl& control, const IRECT& bounds)
{
  const IRECT valueBounds = ValueBounds(bounds);

  // Enumerated parameters pick from a menu; everything else is typed.
  if (galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped) && !mDesc.valueLabels.empty() &&
      std::isfinite(mDesc.minValue) && std::isfinite(mDesc.maxValue))
  {
    mMenu = std::make_unique<IPopupMenu>();
    const int count = std::min<int>(static_cast<int>(mDesc.valueLabels.size()),
                                   static_cast<int>(mDesc.maxValue - mDesc.minValue) + 1);

    for (int item = 0; item < count; ++item)
    {
      mMenu->AddItem(new IPopupMenu::Item(mDesc.valueLabels[static_cast<std::size_t>(item)].c_str(),
                                         IPopupMenu::Item::kNoFlags,
                                         static_cast<int>(mDesc.minValue) + item));
    }

    control.GetUI()->CreatePopupMenu(control, *mMenu, valueBounds, 0);
    return;
  }

  const IText entryText = IText(mTheme.textSmall, EAlign::Near, mTheme.inputText)
                            .WithTEColors(mTheme.inputFill, mTheme.inputText)
                            .WithFont(mTheme.fontBody);
  char text[64];
  std::snprintf(text, sizeof(text), "%g", mValue);
  control.GetUI()->CreateTextEntry(control, entryText, valueBounds, text, 0);
}

bool ParameterField::CompleteText(const char* str)
{
  char* end = nullptr;
  const double parsed = std::strtod(str, &end);

  if (end == str || end == nullptr || *end != '\0' || !std::isfinite(parsed))
    return false;

  double value = std::clamp(parsed, mDesc.minValue, mDesc.maxValue);

  if (galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped))
    value = std::round(value);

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
