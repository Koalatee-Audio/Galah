# UI elements and styles lookup

**Last reviewed:** 2026-12-31.
This is the single lookup table for `UiSpec`/`UiElementType` mapping. Keep it
current in the same change as `UiSpec.h/.cpp`, `UiElementFactory.cpp`, validation,
host/preview consumers or gallery rows. Project JSON v5 adds `icon_button` and
its optional `icon` field over v4 (which was revised in place on 2026-12-30;
replacing `selector` with `icon_toggle`, the Boolean toggle styles and the new
optional element/meter fields); v4 loads through the explicit v4->v5 upgrade.

| Element type (JSON) | Styles (`UiStyleName` index order) | Default size (w x h) | Binding / validation | Factory mapping (`UiElementFactory`) | Host / preview consumers and notes |
|---|---|---|---|---|---|
| `knob` | `Default`, `Ticks`, `Stepped`, `Bipolar` (0-3) | 100 x 100 | `parameter` required (exposed parameter/macro) | Parameter-bound `DialKnobControl`, style passed as `knobStyle`, `centerFill` passed as the centre-disk fill option | Stepped draws parameter display texts outside the ring with margins derived from the theme text sizes; the top label has breathing room and the value readout is below. Clicking a continuous value readout opens numeric entry (invalid/non-finite text is rejected; enum/Boolean values open a menu). `centerFill` (optional bool) fills the centre disk with the theme background. GalahStudio shows Parameter/Text/Style/Centre; gallery DialKnob row. |
| `slider` | `Default`, `Vertical`, `Bipolar`, `Bipolar Vertical` (0-3) | 200 x 40 | `parameter` required | `SliderControl`, style passed as `style` | Horizontal/vertical track and value readout (the readout includes the parameter unit label, e.g. `0.0 dB`); vertical and bipolar variants use thinner tracks/thumbs and vertical label/value rows are centred. Clicking a continuous value readout opens numeric entry. GalahStudio Parameter/Text/Style; gallery Slider row. |
| `button` | `Default` | 120 x 32 | `action` non-empty required | `ActionButtonControl` invokes `UiBinding::action(action)` | Action button only (parameter-bound flags are covered by `toggle`). Button `action` is shown in GalahStudio; action strings include built-in `tap-tempo` and exposed graph actions as `exposed:<exposedActionId>` (legacy direct `normalize:<stableNodeId>` remains accepted); gallery Action row. |
| `icon_button` | `Default` | 48 x 48 | `action` non-empty required; optional `icon` id from `IconCatalog.h` (empty uses `power`) | `IconButtonControl` invokes `UiBinding::action(action)` with the configured glyph and theme accent hover | Borderless glyph action button built on the existing `IconButtonControl`; GalahStudio shows Action/Icon; product host built-ins include `tap-tempo`, `exposed:<exposedActionId>` and legacy `normalize:<stableNodeId>`; gallery IconButton row. |
| `toggle` | `Pill`, `Checkbox`, `Icon` (0-2) | 160 x 32 | `parameter` required (Boolean or two-state) | `ToggleControl` with style, `text` label and optional `offIcon`/`onIcon` ids | Boolean toggle; default style `Pill` (leading default), `Checkbox` draws a tick box, `Icon` uses the configured glyphs (default `power`). Click handling hits the whole control bounds and toggles on mouse-down. GalahStudio shows Parameter/Text/Style and icon fields for the Icon style; gallery Toggle row. |
| `icon_toggle` | `Default` | 160 x 32 | `parameter` required (Boolean or two-state stepped) | `IconToggleControl` bound to the parameter with `offIcon`/`onIcon` ids and `text` label | Two-state icon toggle for product controls such as phase invert; icon ids come from `IconCatalog.h` (`phase`, `power`, `mono`, `stereo`, `waveform`, `mute`, `loop`, `headphones`, `microphone`); empty ids use `power`. The same reusable control is used by the standalone/tool footer Mono/Stereo toggles through its external-state callback overload. GalahStudio shows Off icon/On icon/Text. Gallery IconToggle row. |
| `meter` | `Default`, `Mono`, `Horizontal`, `Compact` (0-3) | 80 x 140 | `parameter` (left) and/or `parameterRight` (right) must exist | `GainMeterControl`, style passed as `meterStyle`; dB settings resolved element `meter` override -> product `UiSpec.meter` defaults -> built-in `meter::` defaults | Every style draws the desired/optimal band and target line semi-transparently above the volume bars; Default is the rich stereo vertical baseline, Mono is a half-width single-channel vertical meter with an automatic dB scale when width allows, Horizontal is a stacked two-bar meter with a bottom dB scale, and Compact is a thin framed strip that adapts to horizontal or vertical bounds. Per-element `meter` fields (`lowDb`, `highDb`, `idealLowDb`, `idealHighDb`) override product defaults; validation checks finite values, low < high and desired band inside the range. Host `ProductEditor` collects `ProductMeter` store indices; GalahStudio collects `PreviewMeter`; host/preview update on idle. GalahStudio shows the four meter fields and Style; gallery shows all four styles. |
| `label` | `Body`, `Display`, `Caption`, `Body Left`, `Body Right`, `Caption Left`, `Caption Right`, `Readout` (0-7) | 200 x 28 | No parameter; `text` is the label | `ITextControl` except `Readout` -> `ReadoutLabelControl` | Alignment/typography styles; GalahStudio hides Parameter; gallery Label styles row. |
| `panel` | `Filled`, `Recessed` (0-1) | 240 x 160 | No parameter | `UiPanelControl` (`Recessed` when style 1) | Non-interactive background; GalahStudio hides Parameter; gallery Text/draw helpers or panel use. |
| `tab` | `Default` | 200 x 32 | `parameter` required | `ChoiceStripControl` with `labels(element)` | Multi-choice strip; the strip owns its geometry/drawing. `OuterRoundedTabSwitchControl` is a toolkit-only control not mapped as an element. Gallery ChoiceStrip row. |
| `footswitch` | `Default` (latching parameter), `Action` (momentary action) (0-1) | 100 x 100 | Default: `parameter` required. Action: `action` required; Parameter hidden/optional | `FootswitchControl` with `design`, label from `text` and optional `led` bool; Action callback invokes `UiBinding::action(action)` | `design` (0-2) selects the silhouette: 0 Cap Collar (default), 1 Stomp Pad, 2 Threaded Nut; the switch itself communicates engaged state. `text` is an optional label and `led` (optional bool) draws an LED indicator with a fixed white `Theme::highlight` hotspot in both modes. Host `ProductPlugin` handles built-in `tap-tempo`, exposed graph actions `exposed:<exposedActionId>` and legacy `normalize:<stableNodeId>` actions; GalahStudio shows Design/LED/Text and action result; gallery rows show all designs and Action. |
| `led` | `On When High`, `On When Low` (0-1) | 40 x 40 | `parameter` required | `LedControl` with `invert = (style == 1)` | Shows boolean/stepped state; host/preview update via parameter binding. On-state hotspot is always white via `Theme::highlight`. Gallery LED row. |
| `image` | `Fit`, `Stretch`, `Fill`, `Tile` (0-3) | 160 x 100 | `asset` required; binds no parameter | `UiImageControl` using `UiBinding::bitmap(asset)`; clipped to `UiBinding::clipBounds` | Only element allowed to extend/resize outside canvas; GalahStudio Asset/Style fields; PNG/JPG only. |
| `file_selector` | `Default` | 300 x 36 | `parameter` required and must be an exposed file id (not a numeric exposed parameter) | `FileSelectorControl` using `UiBinding::fileBound/fileActive/filePath/chooseFile`; `text` is the browse label (default `Browse...`) | Host `ProductPlugin::ChooseExposedFile` / `RefreshFileSelectors`; GalahStudio preview file picker; gallery FileSelector row. |
| `tuner` | `Default` | 280 x 140 | `parameter` required (pitch frequency `Output`); `parameterRight` optional (level `Output`) | `TunerControl` | Host `ProductEditor::ProductTuner` and GalahStudio `PreviewTuner` feed `SetPitch(frequency, level)` from graph store values on idle. Gallery Tuner row. |

The v5 element JSON shape keeps `id`, `type`, `bounds`, `parameter`,
`parameterRight`, `asset`, `action`, `text` and `style`, and adds optional
fields when non-default: `design` (footswitch), `centerFill` (knob), `led`
(footswitch), `onIcon`/`offIcon` (icon toggles), `icon` (icon button), and
`meter` (per-element `lowDb`/`highDb`/`idealLowDb`/`idealHighDb` overrides).
`UiSpec` also carries an optional product-level `meter` object with the same
four dB keys. v4 project JSON upgrades with empty `icon` fields.

## Toolkit controls not mapped through `UiElementFactory`

- `ToggleControl` and `IconToggleControl` are the reusable Boolean controls
  (`ToggleControls.h`); `IconToggleControl` also powers host/tool footer chrome
  (standalone input Mono/Stereo toggles) through its external-state callback.
- `IconButtonControl` is used directly by host/tool chrome for plain actions
  (settings, header actions) and is mapped through `UiElementFactory` for the
  `icon_button` element; it is not a state toggle.
- `OuterRoundedTabSwitchControl` is the rounded tab-strip variant
  (`TabSwitchControl.h`), currently toolkit/gallery-only.
- `DialKnobControl`, `SliderControl`, `GainMeterControl`, `ParameterField`,
  `NodePickerField` (editor node-reference dropdown used for `level_normalize`
  `probe`, with live names always suffixed by `#id` and `TYPE #id` fallback),
  `Dialog`/modal controls,
  `PresetDropdownControl`/`PresetMenuModal` (delete opens the shared
  `ConfirmModal`), `ProductChromePlaceholderControl` and drawing helpers are
  demonstrated in `examples/ControlGallery`. `CalibrationRunner` is the shared
  headless async runner behind the GalahLab/GalahStudio calibration actions
  (including exposed actions propagated through subgraphs); it is not a UI
  element.
- `PresetMenuModal` delete now opens the shared `ConfirmModal`; cancelling
  returns to the preset browser and confirming deletes the loaded user preset.
- `UiSpec` colors are plain `UiColor` data because `UiSpec.cpp` compiles
  headlessly; only `UiElementFactory`/controls convert to iPlug colors.

## Maintenance checklist

When adding/removing/renaming an element type or style, changing a default
size, validation rule, factory control or host/tool consumer:

1. Update `UiSpec.h/.cpp`, `UiElementFactory.cpp`, GalahStudio element editor
   and tests (`tests/test_ui_spec.cpp`, `tests/test_studio_project.cpp`,
   `tests/test_product_runtime.cpp` as applicable).
2. Update this table and the active plan in `docs/plans/` if one exists.
3. Update the Gallery row and capture dark/light if a control changed.
4. If the UI document schema changes, update `docs/design/state-versions.md`
   and the BinChicken archive as required by the current version policy.
