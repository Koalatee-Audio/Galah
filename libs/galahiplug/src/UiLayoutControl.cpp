#include "galahiplug/UiLayoutControl.h"

#include <algorithm>
#include <cmath>

namespace galah::iplug
{
// Implementation file: iPlug graphics names are used throughout.
using namespace ::iplug::igraphics;

namespace
{
constexpr float kHandleSize = 12.f;
constexpr float kMinSpecSize = 10.f;
} // namespace

UiLayoutControl::UiLayoutControl(const ::iplug::igraphics::IRECT& bounds, const UiSpec& spec,
                                 const Theme& theme)
: ::iplug::igraphics::IControl(bounds)
, mSpec(spec)
, mTheme(theme)
{
}

::iplug::igraphics::IRECT UiLayoutControl::Frame() const
{
  const float specWidth = std::max(1.f, static_cast<float>(mSpec.width));
  const float specHeight = std::max(1.f, static_cast<float>(mSpec.height));
  const float scale = std::min(mRECT.W() / specWidth, mRECT.H() / specHeight);
  const float width = specWidth * scale;
  const float height = specHeight * scale;
  return ::iplug::igraphics::IRECT(mRECT.MW() - width * 0.5f, mRECT.MH() - height * 0.5f,
                                   mRECT.MW() + width * 0.5f, mRECT.MH() + height * 0.5f);
}

float UiLayoutControl::Scale() const
{
  const float specWidth = std::max(1.f, static_cast<float>(mSpec.width));
  const float specHeight = std::max(1.f, static_cast<float>(mSpec.height));
  return std::min(mRECT.W() / specWidth, mRECT.H() / specHeight);
}

::iplug::igraphics::IRECT UiLayoutControl::ScreenBounds(const UiElement& element) const
{
  const ::iplug::igraphics::IRECT frame = Frame();
  const float scale = Scale();
  return ::iplug::igraphics::IRECT(frame.L + element.x * scale,
                                   frame.T + element.y * scale,
                                   frame.L + (element.x + element.width) * scale,
                                   frame.T + (element.y + element.height) * scale);
}

::iplug::igraphics::IRECT UiLayoutControl::HandleBounds(
  const ::iplug::igraphics::IRECT& bounds) const
{
  return ::iplug::igraphics::IRECT(bounds.R - kHandleSize, bounds.B - kHandleSize,
                                   bounds.R, bounds.B);
}

void UiLayoutControl::Draw(::iplug::igraphics::IGraphics& g)
{
  const IRECT frame = Frame();
  g.DrawRect(mTheme.panelBorder, frame, nullptr, 1.f);

  const IText text = IText(mTheme.textSmall, EAlign::Near, mTheme.text).WithFont(mTheme.fontBody);

  for (int index = 0; index < static_cast<int>(mSpec.elements.size()); ++index)
  {
    const UiElement& element = mSpec.elements[static_cast<std::size_t>(index)];
    const IRECT bounds =
      mDragging && mIndex == index ? mDragged : ScreenBounds(element);
    const bool selected = element.id == mSelected;

    g.FillRect(mTheme.panel.WithOpacity(0.65f), bounds);
    g.DrawRect(selected ? mTheme.accent : mTheme.dimText, bounds, nullptr,
               selected ? 2.f : 1.f);
    g.DrawText(text, element.id.c_str(), bounds.GetPadded(-3.f).GetFromTop(14.f));
    g.FillRect(mTheme.accent, HandleBounds(bounds));
  }
}

void UiLayoutControl::OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod)
{
  if (!mod.L)
    return;

  mIndex = -1;
  mMode = DragMode::None;

  // Topmost element first.
  for (int index = static_cast<int>(mSpec.elements.size()) - 1; index >= 0; --index)
  {
    const IRECT bounds = ScreenBounds(mSpec.elements[static_cast<std::size_t>(index)]);

    if (HandleBounds(bounds).Contains(x, y))
      mMode = DragMode::Resize;
    else if (bounds.Contains(x, y))
      mMode = DragMode::Move;

    if (mMode != DragMode::None)
    {
      mIndex = index;
      mDragged = bounds;
      mGrabX = x;
      mGrabY = y;
      mDragging = true;
      mSelected = mSpec.elements[static_cast<std::size_t>(index)].id;
      SetDirty(false);
      return;
    }
  }
}

void UiLayoutControl::OnMouseDrag(float x, float y, float /*dX*/, float /*dY*/,
                                  const ::iplug::igraphics::IMouseMod& /*mod*/)
{
  if (!mDragging || mIndex < 0)
    return;

  const float scale = Scale();

  if (scale <= 0.f)
    return;

  const UiElement& element = mSpec.elements[static_cast<std::size_t>(mIndex)];
  const IRECT frame = Frame();
  const float specWidth = static_cast<float>(mSpec.width);
  const float specHeight = static_cast<float>(mSpec.height);
  const float deltaX = (x - mGrabX) / scale;
  const float deltaY = (y - mGrabY) / scale;
  float left = element.x;
  float top = element.y;
  float width = element.width;
  float height = element.height;

  if (mMode == DragMode::Move)
  {
    left = std::clamp(std::round(element.x + deltaX), 0.f, specWidth - element.width);
    top = std::clamp(std::round(element.y + deltaY), 0.f, specHeight - element.height);
  }
  else
  {
    width = std::clamp(std::round(element.width + deltaX), kMinSpecSize,
                       specWidth - element.x);
    height = std::clamp(std::round(element.height + deltaY), kMinSpecSize,
                        specHeight - element.y);
  }

  mDragged = IRECT(frame.L + left * scale, frame.T + top * scale,
                   frame.L + (left + width) * scale, frame.T + (top + height) * scale);
  SetDirty(false);
}

void UiLayoutControl::OnMouseUp(float /*x*/, float /*y*/,
                                const ::iplug::igraphics::IMouseMod& /*mod*/)
{
  if (!mDragging || mIndex < 0)
  {
    mDragging = false;
    return;
  }

  const IRECT frame = Frame();
  const float scale = Scale();
  const std::string id = mSpec.elements[static_cast<std::size_t>(mIndex)].id;
  mDragging = false;
  mIndex = -1;
  mMode = DragMode::None;

  if (scale <= 0.f || !OnChange)
    return;

  const IRECT bounds(
    static_cast<float>(std::lround((mDragged.L - frame.L) / scale)),
    static_cast<float>(std::lround((mDragged.T - frame.T) / scale)),
    static_cast<float>(std::lround((mDragged.R - frame.L) / scale)),
    static_cast<float>(std::lround((mDragged.B - frame.T) / scale)));
  OnChange(id, bounds);
  SetDirty(false);
}
} // namespace galah::iplug
