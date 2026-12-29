# UI elements and styles lookup

**Last reviewed:** 2026-12-29.
This is the single lookup table for `UiSpec`/`UiElementType` mapping. Keep it
current in the same change as `UiSpec.h/.cpp`, `UiElementFactory.cpp`, validation,
host/preview consumers or gallery rows. `docs/plans/ui-kit-followup.md` tracks
the current open revision of the v4 element/style set (including the planned
removal of `selector` and the bat-lever toggle).

| Element type (JSON) | Styles (`UiStyleName` index order) | Default size (w x h) | Binding / validation | Factory mapping (`UiElementFactory`) | Host / preview consumers and notes |
|---|---|---|---|---|---|
| `knob` | `Default`, `Ticks`, `Stepped`, `Bipolar` (0-3) | 100 x 100 | `parameter` required (exposed parameter/macro) | Parameter-bound `DialKnobControl`, style passed as `knobStyle` | Stepped draws parameter display texts around the dial; value readout is below. GalahStudio shows Parameter/Text/Style; gallery DialKnob row. |
| `slider` | `Default`, `Vertical`, `Bipolar`, `Bipolar Vertical` (0-3) | 200 x 40 | `parameter` required | `SliderControl`, style passed as `style` | Horizontal/vertical track and value readout; GalahStudio Parameter/Text/Style; gallery Slider row. |
| `button` | `Default` | 120 x 32 | `action` non-empty -> action button; otherwise `parameter` required | Action: `ActionButtonControl` invokes `UiBinding::action(action)`. Parameter: `FlagButtonControl` | Button `action` is shown in GalahStudio; gallery Action/Flag rows. |
| `toggle` | `Default` (currently bat-lever multi-position) | 160 x 48 | `parameter` required | `ToggleSwitchControl` with `labels(element)` | Labels from exposed parameter `valueLabels` or pipe-separated `text`; gallery Toggle row. |
| `meter` | `Default`, `Mono`, `Horizontal`, `Compact` (0-3) | 80 x 140 | `parameter` (left) and/or `parameterRight` (right) must exist | `GainMeterControl`, style passed as `meterStyle` | Host `ProductEditor` collects `ProductMeter` store indices; GalahStudio collects `PreviewMeter`; host/preview update on idle. Gallery shows all four styles; `meter::` range/ideal defaults are in `MeterMath.h`. |
| `label` | `Body`, `Display`, `Caption`, `Body Left`, `Body Right`, `Caption Left`, `Caption Right`, `Readout` (0-7) | 200 x 28 | No parameter; `text` is the label | `ITextControl` except `Readout` -> `ReadoutLabelControl` | Alignment/typography styles; GalahStudio hides Parameter; gallery Label styles row. |
| `panel` | `Filled`, `Recessed` (0-1) | 240 x 160 | No parameter | `UiPanelControl` (`Recessed` when style 1) | Non-interactive background; GalahStudio hides Parameter; gallery Text/draw helpers or panel use. |
| `tab` | `Default` | 200 x 32 | `parameter` required | `ChoiceStripControl` with `labels(element)` | Multi-choice strip; `OuterRoundedTabSwitchControl` is a toolkit-only control not mapped as an element. Gallery ChoiceStrip row. |
| `footswitch` | `Default` (latching parameter), `Action` (momentary action) (0-1) | 100 x 100 | Default: `parameter` required. Action: `action` required; Parameter hidden/optional | Default: `FootswitchControl(bounds, index, theme)`. Action: callback overload invoking `UiBinding::action(action)` | Host `ProductPlugin` handles built-in `tap-tempo`; GalahStudio shows action result in status. Gallery row shows latching/action + LED. |
| `led` | `On When High`, `On When Low` (0-1) | 40 x 40 | `parameter` required | `LedControl` with `invert = (style == 1)` | Shows boolean/stepped state; host/preview update via parameter binding. Gallery LED row. |
| `image` | `Fit`, `Stretch`, `Fill`, `Tile` (0-3) | 160 x 100 | `asset` required; binds no parameter | `UiImageControl` using `UiBinding::bitmap(asset)`; clipped to `UiBinding::clipBounds` | Only element allowed to extend/resize outside canvas; GalahStudio Asset/Style fields; PNG/JPG only. |
| `file_selector` | `Default` | 300 x 36 | `parameter` required and must be an exposed file id (not a numeric exposed parameter) | `FileSelectorControl` using `UiBinding::fileBound/fileActive/filePath/chooseFile`; `text` is the browse label (default `Browse...`) | Host `ProductPlugin::ChooseExposedFile` / `RefreshFileSelectors`; GalahStudio preview file picker; gallery FileSelector row. |
| `selector` | `Default` | 140 x 140 | `parameter` required (stepped) | `RotarySelectorControl` with `labels(element)` | Discrete rotary selector; gallery RotarySelector row. Follow-up UI plan removes this element in favor of stepped `knob`. |
| `tuner` | `Default` | 280 x 140 | `parameter` required (pitch frequency `Output`); `parameterRight` optional (level `Output`) | `TunerControl` | Host `ProductEditor::ProductTuner` and GalahStudio `PreviewTuner` feed `SetPitch(frequency, level)` from graph store values on idle. Gallery Tuner row. |

## Toolkit controls not mapped through `UiElementFactory`

- `IconButtonControl` is used directly by host/tool chrome (for example the
  standalone/tool input Mono/Stereo button); the follow-up plan adds a reusable
  `IconToggleControl` and an `icon_toggle` element.
- `OuterRoundedTabSwitchControl` is the rounded tab-strip variant
  (`TabSwitchControl.h`), currently toolkit/gallery-only.
- `IconButtonControl`, `DialKnobControl`, `SliderControl`, `GainMeterControl`,
  `Dialog`/modal controls, `PresetDropdownControl`/`PresetMenuModal`,
  `ProductChromePlaceholderControl` and drawing helpers are demonstrated in
  `examples/ControlGallery`.
- `UiSpec` colors are plain `UiColor` data because `UiSpec.cpp` compiles
  headlessly; only `UiElementFactory`/controls convert to iPlug colors.

## Maintenance checklist

When adding/removing/renaming an element type or style, changing a default
size, validation rule, factory control or host/tool consumer:

1. Update `UiSpec.h/.cpp`, `UiElementFactory.cpp`, GalahStudio element editor
   and tests (`tests/test_ui_spec.cpp`, `tests/test_studio_project.cpp`,
   `tests/test_product_runtime.cpp` as applicable).
2. Update this table and `docs/plans/ui-kit-followup.md` or the active plan.
3. Update the Gallery row and capture dark/light if a control changed.
4. If the UI document schema changes, update `docs/design/state-versions.md`
   and the BinChicken archive as required by the current version policy.
