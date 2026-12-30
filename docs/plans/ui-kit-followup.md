# UI kit follow-up plan: controls, meters and schema v4 revision

**Status:** complete (2026-12-30).
**Created:** 2026-12-29.
**Updated:** 2026-12-30.
**Basis:** UI element feedback after the pedal-vocabulary Phases 0-5 completion
(see `docs/plans/pedal-vocabulary.md`).
**Rules:** root `AGENTS.md`; keep the one `UiElementFactory` mapping, theme-driven
colors, MIT-compatible assets and the verification rules. Because project JSON
v4 has not shipped yet, this plan **revises v4 in place** (no v5) and updates the
only checked-in archive, BinChicken, to the revised v4 shape. Older v1-v3
project drafts remain rejected without migration.

## Decisions

- **Numeric entry on click:** for every continuous numeric control (dB, Hz, %,
  time, etc.; not stepped/enum/Boolean), clicking the **value text/readout**
  opens a numeric text-entry editor with the current value, matching
  `ParameterField`. Clicking/dragging the body keeps continuous adjustment.
  Enter/defocus commits, Escape cancels, and invalid/non-finite input is
  rejected. Apply this consistently to `DialKnobControl`, `SliderControl`,
  `ParameterField` and any replacement numeric controls.
- **Preset delete confirmation:** `PresetMenuModal` opens the shared
  `ConfirmModal` instead of its two-stage `DELETE`/`CONFIRM?` button. Deleting
  stays in the preset browser, and cancelling closes only the confirmation.
- **`ParameterField` enums:** always draw enums/Booleans as a dropdown field
  (current label + chevron) that opens the popup menu. Remove the inline
  segmented-label rendering and its click-segment path.
- **Knob spacing/fill:** add space between the top label and the dial; push
  stepped value labels further outside the ring, deriving margins from the
  theme text sizes. Add an option for filling the centre disk with the
  background color (transparent vs filled) as a control option and a
  `UiElement` property.
- **Remove `RotarySelectorControl` and the `selector` element:** the stepped
  `DialKnobControl` covers mode/voice/filter selection. Remove the control,
  element type, gallery row, validation and docs; update any references.
- **Footswitch/LED redesign:** prototype 2-3 footswitch designs in the gallery
  before deciding (metal stomp cap with collar/travel, rounded rectangular
  stomp pad, threaded-nut-style silhouette). The switch itself should
  communicate engaged/disengaged state; optional label text and an optional
  LED indicator are supported. The LED's on-state highlight is always white
  (light-mode highlight must not become black); add a non-palette material/
  highlight default or theme field for this.
- **Gain meters:** keep the richer stereo vertical meter as the baseline and
  make Mono/Horizontal/Compact adaptations of the same visual language. Add
  desired/optimal range bands to all meter styles, configurable at three
  levels: control constructor parameters, product/`UiSpec` meter defaults, and
  per-meter element overrides (element override -> product default -> built-in
  default).
- **Boolean toggle:** remove the bat-lever `ToggleSwitchControl`. Prototype a
  web-style pill toggle switch, a checkbox/tick toggle and the new
  `IconToggleControl` in the gallery, then settle the default Boolean control
  (pill switch is the leading candidate for the `toggle` element). Click
  handling must hit-test the whole control bounds and never miss rapid clicks
  because of animation/state updates.
- **Slider variants:** make vertical and bipolar variants thinner (track and
  thumb) and horizontally center their label and value inside the control.
- **Remove redundant controls:** remove `ToggleSwitchControl` (bat lever),
  `SplitButtonControl`, `FlagButtonControl`, `ModeToggleControl`, and remove
  `SegmentStripControl` from the public kit/gallery by folding its geometry and
  drawing into `ChoiceStripControl`. Update every gallery/example use.
  - `SegmentStripControl` is the low-level strip base with virtual segment
    count/labels/activation; `ChoiceStripControl` is the concrete
    parameter-bound multi-choice strip. Only `ChoiceStripControl` stays public.
- **`IconToggleControl` (new, reusable + product UI element):** add a two-state
  icon toggle with on/off icons, optional label, and parameter-bound or
  action/state callback use. Expose it as `UiElementType::IconToggle`
  (`"icon_toggle"`) bound to a Boolean (or two-state stepped) exposed parameter,
  with configurable `onIcon`/`offIcon` glyphs and optional label. Use it in
  the standalone/tool footers for the Mono/Stereo input toggle
  (`ProductPlugin`, GalahLab, GalahStudio) and general product toggles such as
  phase invert.
- **v4 revision:** revise `UiSpec`/`StudioProject` v4 in place: remove
  `selector`; add `icon_toggle`; add optional knob centre-fill, icon on/off
  fields and meter defaults/override fields to the UI document; keep v1-v3
  rejected and update `docs/design/state-versions.md`, validation, round-trip/
  rejection tests and the BinChicken archive. No v5.

### Settled after Phase A feedback (2026-12-30)

- **Footswitch:** all three silhouettes stay selectable per instance via
  `UiElement.design` (0 Cap Collar default, 1 Stomp Pad, 2 Threaded Nut), and
  `FootswitchControl` takes the matching constructor parameter. `text` is an
  optional label and `led` (optional bool) adds the LED indicator.
- **Boolean toggle:** all three styles stay selectable via `toggle` styles
  `Pill` (default), `Checkbox` and `Icon`; `IconToggleControl` is also the
  reusable callback/parameter control for footers and `icon_toggle` elements.
  Icon glyphs are named ids in `IconCatalog.h` (`phase`, `power`, `mono`,
  `stereo`, `waveform`, `mute`, `loop`, `headphones`, `microphone`), stored as
  `onIcon`/`offIcon` and defaulting to `power`.
- **LED highlight:** `Theme::highlight` is a fixed non-palette white material
  used for LED hotspots, metal arcs and the pill knob so light mode keeps a
  white lit-LED hotspot.
- **Schema field names:** `design` (footswitch), `centerFill` (knob), `led`
  (footswitch), `onIcon`/`offIcon` (icon toggles), product `meter` defaults and
  per-meter `meter` overrides with `lowDb`/`highDb`/`idealLowDb`/`idealHighDb`.
- **`button` element:** action-only now that `FlagButtonControl` is removed;
  parameter-bound Boolean flags map to `toggle` instead.

## Handoff - how to pick this up

**Current state (2026-12-30, complete):** Phases A-D are implemented. Phase A
prototyped all three footswitch silhouettes and Boolean toggle styles in the
gallery, captures were reviewed, and the decisions above were settled. Phase B
landed the shared numeric-entry helper (`NumericEntry.h`), `ParameterField`
dropdown enums, knob spacing/centre fill, redesigned `FootswitchControl` and
`LedControl`, the `GainMeterControl` styles/bands, `ToggleControl`/
`IconToggleControl`, thin vertical/bipolar sliders and control removals
(`RotarySelectorControl`, `SplitButtonControl`, `FlagButtonControl`,
`ModeToggleControl`, `ToggleSwitchControl`; `SegmentStripControl` folded into
`ChoiceStripControl`). Phase C revised project v4 in place in `UiSpec`/
`UiElementFactory`/GalahStudio, added Studio fields/icons, and updated tests and
docs. Phase D updated the gallery to final controls only, verified dark/light
captures, exercised numeric entry (invalid/non-finite/Escape/drag), rapid
toggle clicks, footswitch clicks and the preset delete confirmation with real
input, and passed release tests, ASan tests, CLAP state round-trip and VST3
validator. The checked-in BinChicken archive had no `selector` elements and
needed no field/content change under the optional-field revision; it is now
covered by an archive-load-and-validate test (`test_studio_project.cpp`).
Captures and scratch drivers are under the ignored
`.agent/temp/ui-kit-followup/` folder. The existing behaviour is documented in
`docs/design/state-versions.md`, `docs/design/processor-contract.md`,
`docs/design/ui-elements.md` and `docs/working-notes/`.

All phases are complete; follow-up gallery feedback (knob value entry, meter
design refinements, equal dropdown field width, rapid 220 bpm footswitch taps
and bipolar slider centring) landed in subsequent commits on the same branch.
The v4 fields are settled: `design`, `centerFill`, `led`, `onIcon`/`offIcon`,
and `meter` overrides/defaults (`lowDb`/`highDb`/`idealLowDb`/`idealHighDb`),
consistent across `UiSpec.cpp`, `UiSpec.h`, `UiElementFactory.cpp`, GalahStudio
and tests.

Key files:
- Controls: `libs/galahiplug/include/galahiplug/` (`DialKnobControl.h`,
  `SliderControl.h`, `PedalControls.h`, `GainMeterControl.h`,
  `ParameterField.h` + `src/ParameterField.cpp`, `PresetControls.h`,
  `IconButtonControl.h`, `TunerControl.h`, `ToggleControls.h`, `NumericEntry.h`,
  `IconCatalog.h`, `ReadoutLabelControl.h`, `Controls.h`) and
  `Buttons.h`/`ChoiceControls.h` for the folded/removed controls.
- Mapping/schema: `libs/galahiplug/include/galahiplug/UiSpec.h`,
  `StudioProject.h`, `UiElementFactory.h`; `libs/galahiplug/src/UiSpec.cpp`,
  `UiElementFactory.cpp`, `StudioProject.cpp`.
- Host/tools: `libs/galahhost/include/galahhost/ProductEditor.h`,
  `ProductPlugin.h`; `libs/galahhost/src/ProductEditor.cpp`,
  `ProductPlugin.cpp`; `src/GalahStudio/GalahStudio.cpp/.h`,
  `src/GalahLab/GalahLab.cpp/.h`.
- Gallery/captures: `examples/ControlGallery/ControlGallery.cpp/.h`,
  `scripts/capture-window.ps1`, `docs/working-notes/ui-capture.md`.
- Archive/format/tests/docs: `examples/std-effects/BinChicken/`,
  `docs/design/state-versions.md`, `docs/design/architecture.md`,
  `docs/design/ui-elements.md`, `tests/test_ui_spec.cpp`,
  `tests/test_studio_project.cpp`, `tests/test_product_runtime.cpp`.

Verification when changes land: build `galah_tests`, `ControlGallery-app`,
`GalahStudio-app`, `GalahLab-app` and `BinChicken-app` (plus CLAP/VST3 for
host checks), run `ctest --preset release` and ASan, inspect dark/light
captures, exercise clicks/numeric entry/delete confirmation with real input,
then run the CLAP state check and VST3 validator.

## Phases and checklist

### Phase A - Prototype and settle visuals

- [x] Add gallery prototypes for footswitch designs (with optional label/LED
  variants) and Boolean toggle candidates (pill switch, checkbox/tick toggle,
  icon toggle); capture dark/light and get feedback before locking the chosen
  designs.
- [x] Confirm the final Boolean default control and footswitch design, then
  record the decisions here. (Settled: all three footswitch designs and all
  three toggle styles stay selectable; default Stomp Cap+Collar and Pill.)

### Phase B - Controls and interaction

- [x] Add shared numeric-entry-on-value-click behavior to continuous controls
  and `ParameterField`; test commit/cancel/invalid input and drag coexistence.
- [x] Adjust `DialKnobControl` label/stepped-label spacing and centre-disk fill
  option; ensure no clipping at default sizes.
- [x] Redesign `FootswitchControl` (latching + action, optional label/LED) and
  `LedControl` white highlight; apply the chosen footswitch design.
- [x] Redesign `GainMeterControl` with rich stereo baseline plus consistent
  Mono/Horizontal/Compact styles, desired ranges and configurable defaults/
  overrides; test samples, clip behavior and light/dark colors.
- [x] Replace bat-lever `ToggleSwitchControl` with the chosen Boolean control;
  fix whole-bounds/rapid-click handling.
- [x] Thin vertical/bipolar `SliderControl` and center label/value.
- [x] Remove `RotarySelectorControl`, `SplitButtonControl`, `FlagButtonControl`,
  `ModeToggleControl`, `ToggleSwitchControl`; fold `SegmentStripControl` into
  `ChoiceStripControl` and update every reference/example.
- [x] Add `IconToggleControl` and replace footer input-mode `IconButtonControl`
  uses in GalahHost, GalahLab and GalahStudio.
- [x] Replace `PresetMenuModal` two-stage delete with `ConfirmModal` and wire
  the confirmation in the host/gallery.

### Phase C - Schema v4 revision, Studio and checks

- [x] Revise `UiSpec` elements/types/styles: remove `selector`, add
  `icon_toggle`, knob centre-fill, `onIcon`/`offIcon`, product meter defaults
  and per-meter overrides; update validation, default sizes and serialization.
- [x] Update `UiElementFactory`, GalahStudio element picker/editor/icons/fields
  and product preview/host attachments for the revised elements/options.
- [x] Update `tests/test_ui_spec.cpp`, `test_studio_project.cpp` and product
  runtime tests for the revised v4 schema, validation and rejection rules;
  update the BinChicken archive to revised v4. (BinChicken needed no content
  change; load/validate test added.)
- [x] Update `docs/design/state-versions.md`, `processor-contract.md`,
  `architecture.md`, `ui-elements.md`, README, platform plan, working notes
  and this plan as changes land.

### Phase D - Gallery and verification

- [x] Update Control Gallery with final controls only, descriptions and live
  examples; verify dark/light captures have no clipping.
- [x] Verify numeric entry, rapid repeated toggle clicks, footswitch clicks,
  confirm-delete flow and meter ranges with real input in Roam, then run
  release build, `ctest --preset release`, ASan tests, CLAP state check and VST3
  validator. (Release build, ctest, ASan tests, CLAP state round-trip and VST3
  validator all passed; dark/light captures and interactive checks are under
  `.agent/temp/ui-kit-followup/`.)
