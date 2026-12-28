#include "galahiplug/WindowChrome.h"

#if defined(_WIN32)
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

namespace galah::iplug
{
void ApplyDarkTitleBar(void* nativeView, bool dark)
{
#if defined(_WIN32)
  if (nativeView == nullptr)
    return;

  HWND topLevel = GetAncestor(static_cast<HWND>(nativeView), GA_ROOT);

  if (topLevel == nullptr)
    return;

  // Force a non-client repaint so a theme change shows immediately. Do this
  // before setting the DWM attribute: SWP_FRAMECHANGED reinitialises the frame
  // and clears the dark-mode attribute on Windows 11.
  SetWindowPos(topLevel, nullptr, 0, 0, 0, 0,
               SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

  const BOOL value = dark ? TRUE : FALSE;
  // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 on current Windows, 19 on Windows 10.
  DwmSetWindowAttribute(topLevel, 20, &value, sizeof(value));
  DwmSetWindowAttribute(topLevel, 19, &value, sizeof(value));
#else
  (void)nativeView;
  (void)dark;
#endif
}
} // namespace galah::iplug
