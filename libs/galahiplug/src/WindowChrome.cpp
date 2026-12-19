#include "galahiplug/WindowChrome.h"

#if defined(_WIN32)
#include <windows.h>
#include <dwmapi.h>
#pragma comment(lib, "dwmapi.lib")
#endif

namespace galah::iplug
{
void ApplyDarkTitleBar(void* nativeView)
{
#if defined(_WIN32)
  if (nativeView == nullptr)
    return;

  HWND topLevel = GetAncestor(static_cast<HWND>(nativeView), GA_ROOT);

  if (topLevel == nullptr)
    return;

  const BOOL dark = TRUE;
  // DWMWA_USE_IMMERSIVE_DARK_MODE: 20 on current Windows, 19 on Windows 10.
  DwmSetWindowAttribute(topLevel, 20, &dark, sizeof(dark));
  DwmSetWindowAttribute(topLevel, 19, &dark, sizeof(dark));
#else
  (void)nativeView;
#endif
}
} // namespace galah::iplug
