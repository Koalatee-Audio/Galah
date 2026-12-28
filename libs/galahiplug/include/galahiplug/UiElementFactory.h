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
  /** Whether a bound id exists at all (including display-only outputs that
   *  have no host index). When set, missing ids disable/placeholder their
   *  controls instead of counting as active. */
  std::function<bool(const std::string&)> parameterBound;
  /** Labels for a multi-position element (toggle, tab); may be empty. */
  std::function<std::vector<std::string>(const UiElement&)> labels;
  /** Bitmap for an image element's asset name; may be empty. */
  std::function<::iplug::igraphics::IBitmap(const std::string&)> bitmap;
  /** Whether a bound parameter/macro is active in the running graph. Bound
   *  controls whose parameters are all inactive are disabled. Null means
   *  everything is active. */
  std::function<bool(const std::string&)> parameterActive;
  /** Runs a button's named action; may be empty. */
  std::function<void(const std::string&)> action;
  /** Whether an exposed file id exists. When set, a file selector bound to a
   *  missing id shows a placeholder instead of a live control. */
  std::function<bool(const std::string&)> fileBound;
  /** Whether an exposed file is active in the running graph. Null means
   *  everything is active. */
  std::function<bool(const std::string&)> fileActive;
  /** Current path for an exposed file id (shown as its filename). */
  std::function<std::string(const std::string&)> filePath;
  /** Runs the browse action for an exposed file id; may be empty. */
  std::function<void(const std::string&)> chooseFile;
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

/** True when at least one parameter an element binds to is active (unbound
 *  elements and a missing predicate are always active). */
bool UiElementActive(const UiElement& element, const UiBinding& binding);

/**
 * Attaches the controls a UI spec describes - the one mapping shared by the
 * lab preview and the product editor, so the two cannot drift.
 *
 * mapBounds places an element: the identity in a product editor, fitted into
 * the preview panel in the lab. scale shrinks text sizes with the preview.
 * Controls bound only to inactive parameters are attached disabled; call
 * UpdateUiElementDisabled() after a graph rebuild to refresh them.
 *
 * The returned list lets the caller drive value displays (meters) that are not
 * host parameters and refresh disabled states.
 */
std::vector<AttachedUiElement> AttachUiElements(
  ::iplug::igraphics::IGraphics& graphics, const UiSpec& spec, const Theme& theme,
  const UiBinding& binding,
  const std::function<::iplug::igraphics::IRECT(const UiElement&)>& mapBounds, float scale = 1.f);

/** Applies the binding's active state to every attached control: controls
 *  whose bound parameters are all inactive are disabled, the rest enabled. */
void UpdateUiElementDisabled(const std::vector<AttachedUiElement>& attached,
                               const UiBinding& binding);
} // namespace galah::iplug
