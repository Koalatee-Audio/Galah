#include "galahiplug/UiLayoutControl.h"

#include <algorithm>
#include <cmath>

#include "IPlugConstants.h"

namespace galah::iplug
{
// Implementation file: iPlug graphics names are used throughout.
using namespace ::iplug::igraphics;

namespace
{
constexpr float kHandleSize = 12.f;
constexpr float kMinSpecSize = 10.f;
// Snapping works in spec coordinates: a 4 px design grid, and guides within
// six screen pixels of an edge.
constexpr float kGridStep = 4.f;
constexpr float kSnapPixels = 6.f;

float GridSnap(float value)
{
  return std::round(value / kGridStep) * kGridStep;
}

/** Images may hang over the canvas edge (a background or logo that bleeds
 *  past it); every other element stays inside the canvas. The parts outside
 *  are clipped when drawn. */
bool CanLeaveCanvas(const UiElement& element)
{
  return element.type == UiElementType::Image;
}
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
  // A zero-size element (an older document or a hand edit) still gets a
  // grabbable box so it can be resized instead of being lost off the canvas.
  const float width = std::max(element.width, kMinSpecSize);
  const float height = std::max(element.height, kMinSpecSize);
  return ::iplug::igraphics::IRECT(frame.L + element.x * scale,
                                   frame.T + element.y * scale,
                                   frame.L + (element.x + width) * scale,
                                   frame.T + (element.y + height) * scale);
}

::iplug::igraphics::IRECT UiLayoutControl::HandleBounds(
  const ::iplug::igraphics::IRECT& bounds) const
{
  return ::iplug::igraphics::IRECT(bounds.R - kHandleSize, bounds.B - kHandleSize,
                                   bounds.R, bounds.B);
}

bool UiLayoutControl::AlignEdge(float& value, bool horizontal, float threshold,
                                float& guide) const
{
  // Candidate guide lines: the canvas edges and centre, and every other
  // element's edges and centre.
  std::vector<float> candidates;

  if (horizontal)
  {
    candidates = {0.f, static_cast<float>(mSpec.width) * 0.5f, static_cast<float>(mSpec.width)};
  }
  else
  {
    candidates = {0.f, static_cast<float>(mSpec.height) * 0.5f, static_cast<float>(mSpec.height)};
  }

  for (int index = 0; index < static_cast<int>(mSpec.elements.size()); ++index)
  {
    if (index == mIndex)
      continue;

    const UiElement& element = mSpec.elements[static_cast<std::size_t>(index)];

    if (horizontal)
    {
      candidates.push_back(element.x);
      candidates.push_back(element.x + element.width * 0.5f);
      candidates.push_back(element.x + element.width);
    }
    else
    {
      candidates.push_back(element.y);
      candidates.push_back(element.y + element.height * 0.5f);
      candidates.push_back(element.y + element.height);
    }
  }

  float bestDelta = 0.f;
  bool found = false;

  for (const float candidate : candidates)
  {
    const float delta = candidate - value;

    if (std::abs(delta) <= threshold && (!found || std::abs(delta) < std::abs(bestDelta)))
    {
      bestDelta = delta;
      guide = candidate;
      found = true;
    }
  }

  if (found)
    value += bestDelta;

  return found;
}

void UiLayoutControl::SnapMove(float& left, float& top, float width, float height)
{
  mGuidesX.clear();
  mGuidesY.clear();
  const float threshold = kSnapPixels / std::max(Scale(), 1e-4f);

  // Three anchors per axis: the element snaps when any edge or centre aligns.
  float guide = 0.f;
  float best = 0.f;
  bool found = false;

  for (const float anchor : {left, left + width * 0.5f, left + width})
  {
    float aligned = anchor;
    float candidateGuide = 0.f;

    if (AlignEdge(aligned, true, threshold, candidateGuide))
    {
      const float delta = aligned - anchor;

      if (!found || std::abs(delta) < std::abs(best))
      {
        best = delta;
        guide = candidateGuide;
        found = true;
      }
    }
  }

  if (found)
  {
    left += best;
    mGuidesX.push_back(guide);
  }
  else
  {
    left = GridSnap(left);
  }

  found = false;

  for (const float anchor : {top, top + height * 0.5f, top + height})
  {
    float aligned = anchor;
    float candidateGuide = 0.f;

    if (AlignEdge(aligned, false, threshold, candidateGuide))
    {
      const float delta = aligned - anchor;

      if (!found || std::abs(delta) < std::abs(best))
      {
        best = delta;
        guide = candidateGuide;
        found = true;
      }
    }
  }

  if (found)
  {
    top += best;
    mGuidesY.push_back(guide);
  }
  else
  {
    top = GridSnap(top);
  }
}

void UiLayoutControl::SnapResize(float left, float top, float& width, float& height,
                                 bool keepAspect, float aspect)
{
  mGuidesX.clear();
  mGuidesY.clear();
  const float threshold = kSnapPixels / std::max(Scale(), 1e-4f);
  float right = left + width;
  float bottom = top + height;
  float guide = 0.f;

  if (AlignEdge(right, true, threshold, guide))
    mGuidesX.push_back(guide);
  else
    right = GridSnap(right);

  if (AlignEdge(bottom, false, threshold, guide))
    mGuidesY.push_back(guide);
  else
    bottom = GridSnap(bottom);

  width = std::max(kMinSpecSize, right - left);

  if (keepAspect && aspect > 0.f)
    height = std::max(kMinSpecSize, width / aspect);
  else
    height = std::max(kMinSpecSize, bottom - top);
}

void UiLayoutControl::Draw(::iplug::igraphics::IGraphics& g)
{
  const IRECT frame = Frame();
  g.DrawRect(mTheme.panelBorder, frame, nullptr, 1.f);
  // Elements (an image in particular) may extend past the canvas: clip their
  // boxes to it so the outside part is not drawn.
  g.PathClipRegion(frame);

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

  // Alignment guides for the gesture in progress.
  const float scale = Scale();

  for (const float guide : mGuidesX)
  {
    const float x = frame.L + guide * scale;
    g.DrawLine(mTheme.accent, x, frame.T, x, frame.B, nullptr, 1.f);
  }

  for (const float guide : mGuidesY)
  {
    const float y = frame.T + guide * scale;
    g.DrawLine(mTheme.accent, frame.L, y, frame.R, y, nullptr, 1.f);
  }
}

void UiLayoutControl::OnMouseDown(float x, float y, const ::iplug::igraphics::IMouseMod& mod)
{
  if (!mod.L)
    return;

  if (auto* ui = GetUI())
    ui->SetKeyboardFocus(this);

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

      if (OnSelect)
        OnSelect(mSelected);

      SetDirty(false);
      return;
    }
  }
}

void UiLayoutControl::OnMouseDrag(float x, float y, float /*dX*/, float /*dY*/,
                                  const ::iplug::igraphics::IMouseMod& mod)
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
  const bool snap = !mod.A;
  float left = element.x;
  float top = element.y;
  float width = element.width;
  float height = element.height;

  const bool canLeaveCanvas = CanLeaveCanvas(element);

  if (mMode == DragMode::Move)
  {
    left = element.x + deltaX;
    top = element.y + deltaY;

    if (snap)
      SnapMove(left, top, width, height);
    else
    {
      mGuidesX.clear();
      mGuidesY.clear();
      left = std::round(left);
      top = std::round(top);
    }

    if (!canLeaveCanvas)
    {
      left = std::clamp(left, 0.f, std::max(0.f, specWidth - width));
      top = std::clamp(top, 0.f, std::max(0.f, specHeight - height));
    }
  }
  else
  {
    width = element.width + deltaX;
    height = element.height + deltaY;

    const float aspect = element.height > 0.f ? element.width / element.height : 0.f;

    if (mod.S && aspect > 0.f)
    {
      if (std::abs(deltaX) >= std::abs(deltaY))
        height = width / aspect;
      else
        width = height * aspect;
    }

    if (snap)
      SnapResize(left, top, width, height, mod.S, aspect);
    else
    {
      mGuidesX.clear();
      mGuidesY.clear();
      width = std::round(width);
      height = std::round(height);
    }

    if (canLeaveCanvas)
    {
      width = std::max(kMinSpecSize, width);
      height = std::max(kMinSpecSize, height);
    }
    else
    {
      width = std::clamp(width, kMinSpecSize, std::max(kMinSpecSize, specWidth - left));
      height = std::clamp(height, kMinSpecSize, std::max(kMinSpecSize, specHeight - top));
    }
  }

  mDragged = IRECT(frame.L + left * scale, frame.T + top * scale,
                   frame.L + (left + width) * scale, frame.T + (top + height) * scale);
  SetDirty(false);
}

void UiLayoutControl::OnMouseUp(float /*x*/, float /*y*/,
                                const ::iplug::igraphics::IMouseMod& /*mod*/)
{
  mGuidesX.clear();
  mGuidesY.clear();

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

bool UiLayoutControl::OnKeyDown(float /*x*/, float /*y*/, const ::iplug::IKeyPress& key)
{
  if (mSelected.empty())
    return false;

  const UiElement* element = nullptr;

  for (const UiElement& candidate : mSpec.elements)
  {
    if (candidate.id == mSelected)
      element = &candidate;
  }

  if (element == nullptr || !OnChange)
    return false;

  const float step = key.S ? 10.f : 1.f;
  float left = element->x;
  float top = element->y;

  switch (key.VK)
  {
    case ::iplug::kVK_LEFT: left -= step; break;
    case ::iplug::kVK_RIGHT: left += step; break;
    case ::iplug::kVK_UP: top -= step; break;
    case ::iplug::kVK_DOWN: top += step; break;
    default: return false;
  }

  if (!CanLeaveCanvas(*element))
  {
    left = std::clamp(left, 0.f, std::max(0.f, static_cast<float>(mSpec.width) - element->width));
    top = std::clamp(top, 0.f, std::max(0.f, static_cast<float>(mSpec.height) - element->height));
  }
  OnChange(element->id,
           IRECT(left, top, left + element->width, top + element->height));
  SetDirty(false);
  return true;
}
} // namespace galah::iplug
