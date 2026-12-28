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
  // A segment strip needs room for its labels; plain values stay compact.
  const bool segments = IsSegmentField();
  const float maxWidth = segments ? 150.f : 92.f;
  const float fraction = segments ? 0.7f : 0.6f;
  return bounds.GetFromRight(std::min(maxWidth, bounds.W() * fraction))
    .GetPadded(0.f, -3.f, 0.f, -3.f);
}

std::string ParameterField::Format() const
{
  char text[96] = {};

  const bool enumerated =
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped) ||
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Boolean);

  if (enumerated && !mDesc.valueLabels.empty() && mValue >= mDesc.minValue &&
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

  // Enumerated values read better as a row of segments (A|B|C) than as text:
  // the labels are visible at a glance and one click picks a value.
  if (SegmentsFit(bounds))
  {
    const int count = SegmentCount();
    const float width = valueBounds.W() / static_cast<float>(count);
    const int active = static_cast<int>(std::llround(mValue - mDesc.minValue));

    for (int index = 0; index < count; ++index)
    {
      const IRECT segment(valueBounds.L + width * static_cast<float>(index), valueBounds.T,
                          valueBounds.L + width * static_cast<float>(index + 1), valueBounds.B);
      const bool on = index == active;
      g.FillRect(on ? mTheme.accent : mTheme.header, segment);

      if (index > 0)
        g.DrawLine(mTheme.panelBorder, segment.L, segment.T + 2.f, segment.L, segment.B - 2.f,
                   nullptr, 1.f);

      g.DrawText(IText(mTheme.textSmall, EAlign::Center, on ? mTheme.text : mTheme.dimText)
                   .WithFont(mTheme.fontBody),
                 mDesc.valueLabels[static_cast<std::size_t>(index)].c_str(), segment);
    }

    return;
  }

  g.FillRoundRect(mReadOnly ? mTheme.panel : mTheme.background, valueBounds, 3.f);
  g.DrawText(IText(mTheme.textSmall, EAlign::Center,
                   mReadOnly ? mTheme.dimText : mTheme.text)
               .WithFont(mTheme.fontBody),
             Format().c_str(), valueBounds);
}

void ParameterField::OpenEditor(::iplug::igraphics::IControl& control, const IRECT& bounds)
{
  const IRECT valueBounds = ValueBounds(bounds);

  // Enumerated parameters pick from a menu; everything else is typed.
  const bool enumerated =
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped) ||
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Boolean);

  if (enumerated && !mDesc.valueLabels.empty() && std::isfinite(mDesc.minValue) &&
      std::isfinite(mDesc.maxValue) && mDesc.maxValue >= mDesc.minValue)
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

  const IText entryText = IText(mTheme.textSmall, EAlign::Center, mTheme.text)
                            .WithTEColors(mTheme.background, mTheme.text)
                            .WithFont(mTheme.fontBody);
  char text[64];
  std::snprintf(text, sizeof(text), "%g", mValue);
  control.GetUI()->CreateTextEntry(control, entryText, valueBounds, text, 0);
}

bool ParameterField::IsSegmentField() const
{
  const bool enumerated =
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Stepped) ||
    galah::HasFlag(mDesc.flags, galah::ParameterFlags::Boolean);

  return enumerated && !mDesc.valueLabels.empty() && std::isfinite(mDesc.minValue) &&
         std::isfinite(mDesc.maxValue) && mDesc.maxValue >= mDesc.minValue &&
         SegmentCount() > 1;
}

bool ParameterField::SegmentsFit(const IRECT& bounds) const
{
  if (!IsSegmentField())
    return false;

  std::size_t longest = 0;

  for (int index = 0; index < SegmentCount(); ++index)
    longest = std::max(longest, mDesc.valueLabels[static_cast<std::size_t>(index)].size());

  // Rough advance per character for the body font, plus a little padding.
  const float needed = static_cast<float>(longest) * mTheme.textSmall * 0.62f + 4.f;
  return ValueBounds(bounds).W() / static_cast<float>(SegmentCount()) >= needed;
}

int ParameterField::SegmentCount() const
{
  return std::min(static_cast<int>(mDesc.valueLabels.size()),
                  static_cast<int>(mDesc.maxValue - mDesc.minValue) + 1);
}

bool ParameterField::ClickSegment(float x, const IRECT& bounds)
{
  if (!SegmentsFit(bounds))
    return false;

  const IRECT valueBounds = ValueBounds(bounds);
  const int count = SegmentCount();
  const float width = valueBounds.W() / static_cast<float>(count);
  const int index = std::clamp(static_cast<int>((x - valueBounds.L) / width), 0, count - 1);
  const double value = mDesc.minValue + static_cast<double>(index);

  if (value != mValue)
  {
    mValue = value;

    if (OnChange)
      OnChange(value);
  }

  return true;
}

bool ParameterField::CompleteText(const char* str)
{
  char* end = nullptr;
  const double parsed = std::strtod(str, &end);

  if (end == str || end == nullptr || *end != '\0' || !std::isfinite(parsed))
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
