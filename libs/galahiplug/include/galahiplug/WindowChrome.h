#pragma once

namespace galah::iplug
{
/**
 * Asks the window manager to draw a dark title bar on the window that owns
 * nativeView (an HWND on Windows). A no-op where the platform has no such
 * setting.
 */
void ApplyDarkTitleBar(void* nativeView);
} // namespace galah::iplug
