# UI capture and verification

- UI changes are verified by launching the app off-screen and capturing its
  window with `scripts/capture-window.ps1` (Windows). A compile is not a
  verification for layout work.
- With synthesized input (only when interactive control has been approved),
  raise the window first (topmost) and keep the cursor off child controls when
  sending wheel events - controls swallow the wheel.
- `PrintWindow` includes the 8 px border and 31 px caption, so the capture
  image is offset from the client area by those; compute click points from
  `ClientToScreen`, not `GetWindowRect`. The black band around a printed
  capture is that unpainted frame, not app chrome: the client area is the
  `(8, 31, width - 16, height - 39)` sub-rect (420x620 for Bin Chicken).
- `PrintWindow` can return a blank image while the display is asleep; call
  `SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED)` in the
  capture process first. For GL-rendered iPlug windows it can also capture a
  blank white client while the window is merely in the background, so raise
  the window with `SetForegroundWindow` just before `PrintWindow`. When
  scrolling the Control Gallery with the wheel, keep the cursor over the text
  column so child controls do not swallow the wheel events.
- After programmatically resizing a standalone product, capture the child
  `IPlugWndClass` window directly - the top-level dialog's `PrintWindow`
  capture can stay blank even though the child renders.
- Keep captures scoped to the app window/child window; do not capture the
  user's desktop or main display.
- `scripts/capture-window.ps1` is the safe non-interactive capture helper
  (background launch + `PrintWindow`). Scripts that use `SetForegroundWindow`,
  `SetCursorPos`/`mouse_event` or synthetic clicks/scrolls synthesize real
  input and are only usable when the user has granted interactive permissions;
  do not add or run such helpers as part of a non-interactive workflow.
