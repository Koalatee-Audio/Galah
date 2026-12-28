#pragma once

namespace galah::iplug
{
/**
 * Asks the window manager to draw a dark (or light) title bar on the window
 * that owns nativeView (an HWND on Windows). A no-op where the platform has no
 * such setting.
 */
void ApplyDarkTitleBar(void* nativeView, bool dark = true);
} // namespace galah::iplug
