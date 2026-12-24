#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galahiplug/Theme.h"
#include "galahiplug/UiSpec.h"

namespace galah::iplug
{
/** What the element factory needs from the app that hosts it. */
struct UiBinding
{
  /** Host or preview parameter index for a bound id, or -1. */
  std::function<int(const std::string&)> parameterIndex;
  /** Labels for a multi-position element (toggle, tab); may be empty. */
  std::function<std::vector<std::string>(const UiElement&)> labels;
  /** Bitmap for an image element's asset name; may be empty. */
  std::function<::iplug::igraphics::IBitmap(const std::string&)> bitmap;
  /** Parameter a footswitch toggles and an LED shows, or -1. */
  int bypassParameter = -1;
  /** Region element drawing is clipped to (the designed canvas). Unset keeps
   *  only the control's own bounds. An image may be placed partly outside the
   *  canvas, and its outside part must not draw over the surrounding UI. */
  std::optional<::iplug::igraphics::IRECT> clipBounds;
};

/** One control the factory attached, with the element that described it. */
struct AttachedUiElement
{
  const UiElement* element = nullptr;
  ::iplug::igraphics::IControl* control = nullptr;
};

/**
 * Attaches the controls a UI spec describes - the one mapping shared by the
 * lab preview and the product editor, so the two cannot drift.
 *
 * mapBounds places an element: the identity in a product editor, fitted into
 * the preview panel in the lab. scale shrinks text sizes with the preview.
 * Element types with no control yet (buttons until the logic blocks land) are
 * skipped so a document written ahead of the kit still opens.
 *
 * The returned list lets the caller drive value displays (meters) that are not
 * host parameters.
 */
std::vector<AttachedUiElement> AttachUiElements(
  ::iplug::igraphics::IGraphics& graphics, const UiSpec& spec, const Theme& theme,
  const UiBinding& binding,
  const std::function<::iplug::igraphics::IRECT(const UiElement&)>& mapBounds, float scale = 1.f);
} // namespace galah::iplug
