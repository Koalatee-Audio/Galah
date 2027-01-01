# `galahiplug`, themes and iPlug2 gotchas

- `IVStyle`'s default label/value text is black (`DEFAULT_TEXT_FGCOLOR`). A
  theme-driven control must build its `IVStyle` from the Theme (see
  `DialKnobControl::ThemedStyle`); otherwise its text is invisible in dark
  mode.
- Call `IGraphics::AttachControl()` before `SetDisabled()` on a control.
  `SetDisabled()` calls `SetDirty()`/`SetValue()`, which needs the control to
  be attached first; disabling before attaching crashes (this affected the
  document UI factory's inactive-parameter handling).
- `BundleResourcePath` is only implemented for VST3 on Windows. A standalone
  app gets an empty path and must fall back to `PluginPath`.
- `IControl` values are **normalized** (0..1), even for a parameter with a
  wider range. Convert with `IParam::ToNormalized` / `FromNormalized` before a
  control writes a parameter value, or every position past the first two clips
  to 1.
- `IControl::OnMouseUp()` receives `mod.L == false` on Windows because the
  button is already released when the up event arrives. Do not gate a button's
  click on `mod.L` in `OnMouseUp()`; record the press in `OnMouseDown()` and
  check `mRECT.Contains(x, y)` on release, like `ActionButtonControl` and
  `IconButtonControl`. (`PresetDropdownControl` had this bug and was unclickable
  until fixed.)
- Rapid clicks on Windows arrive as `WM_LBUTTONDBLCLK` and iPlug routes those
  to `OnMouseDblClick()` instead of `OnMouseDown()` unless the control sets
  `mDblAsSingleClick = true`. Set it on press-toggle/tap controls (footswitches,
  `ToggleControl`, action buttons) so fast bursts never drop clicks.
- A control that opens numeric text entry from its value readout while
  `valueIsEditable` is false must override `IsHit()`: `IVKnobControl::IsHit`
  excludes the value bounds when the prompt is disabled.
- In a CLAP build the unqualified name `Plugin` resolves to
  `clap::helpers::Plugin`'s injected class name, not the `iplug::Plugin` alias,
  so a product must write `iplug::Plugin` in its constructor initializer and
  in qualified base calls (`iplug::Plugin::OnRestoreState()`).
- Windows headers define `small` (and `near`/`far`) as macros, so never use
  those identifiers as struct field or variable names in headers compiled with
  iPlug2 on Windows.
- Layout clipping: only `UiElementType::Image` may be dragged/resized/nudged
  outside the canvas in `UiLayoutControl`; `UiBinding::clipBounds` clips image
  drawing to the canvas (the lab preview uses its fitted frame, `galahhost`
  the editor bounds), and `UiLayoutControl::Draw` clips element boxes too.
- `UiElementType::Image` assets are rasterised through iPlug2's NanoVG
  `LoadBitmap`, which only decodes `.png`, `.jpg` and `.jpeg`
  (`BitmapExtSupported`), so keep image assets to those.
- GalahLab and GalahStudio embed their own fonts through the `TTF` lines at
  the bottom of `resources/main.rc`; the CMake `RESOURCES` list alone is not
  enough on Windows, and a missing `LoadFont` silently drops glyphs.
- The product fixed chrome draws Remix icons and the fontaudio input glyph, so
  product archives include `resources/fonts/remixicon.ttf` and
  `resources/fonts/fontaudio.ttf`.
- Parameter-bound numeric text entry needs the raw string to validate input:
  open `IGraphics::CreateTextEntry` with `kNoValIdx` (see `NumericEntry.h`)
  so completion calls `IControl::OnTextEntryCompletion`; passing a parameter
  valIdx routes through iPlug's permissive `IParam::StringToValue()` instead.
- `Theme::highlight` is the fixed white material highlight (LED hotspots,
  metal arcs, pill knob); it is deliberately outside the palette so light mode
  keeps a white lit-LED hotspot.
- `Theme` carries semantic status roles beyond the eight persisted `UiPalette`
  colors: `danger`, `success` and `warning` have dark/light default theme
  values (used by the GalahLab footer status icons). Custom `UiTheme` palettes
  override the eight serialized roles only, so these status roles follow the
  base dark/light mode.
