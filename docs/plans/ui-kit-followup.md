# UI kit follow-up plan: controls, meters and schema v4 revision

**Status:** open.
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

## Handoff - how to pick this up

**Current state (2026-12-30):** Phase A prototypes are in the Control Gallery
(`examples/ControlGallery/PrototypeControls.h` and the three prototype rows at
the top of `ControlGallery.cpp`): footswitch designs A (cap + collar), B
(rounded stomp pad) and C (threaded nut) with optional label/LED variants, and
Boolean toggle candidates (pill switch, checkbox/tick, IconToggle with labelled
and compact footer Mono/Stereo examples). Dark and light captures were taken;
waiting for feedback to lock the footswitch design and default Boolean control.
No production controls or schema changes have started. The current code has
project JSON v4 with `selector`/`tuner` and the first style set from
`pedal-vocabulary.md`; this plan revises that v4 schema in place and updates
the BinChicken archive. The existing behaviour is documented in
`docs/design/state-versions.md`, `docs/design/processor-contract.md` and
`docs/working-notes/`.

Start with **Phase A** in `examples/ControlGallery`: add the footswitch and
Boolean-toggle prototypes, capture them in dark/light mode, and settle those
visual decisions before changing production controls or the schema. Phase C's
v4 field names (`onIcon`/`offIcon`, knob centre-fill, meter defaults/overrides)
are proposed names; keep them consistent across `UiSpec.cpp`,
`UiSpec.h`, `UiElementFactory.cpp`, GalahStudio and tests.

Key files:
- Controls: `libs/galahiplug/include/galahiplug/` (`DialKnobControl.h`,
  `SliderControl.h`, `PedalControls.h`, `GainMeterControl.h`,
  `ParameterField.h` + `src/ParameterField.cpp`, `PresetControls.h`,
  `IconButtonControl.h`, new `TunerControl.h`, `RotarySelectorControl.h`,
  `ReadoutLabelControl.h`, `Controls.h`) and `Buttons.h`/`ChoiceControls.h`/
  `SplitButtonControl.h`/`SegmentStripControl.h` for removals/merges.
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

- [ ] Add gallery prototypes for footswitch designs (with optional label/LED
  variants) and Boolean toggle candidates (pill switch, checkbox/tick toggle,
  icon toggle); capture dark/light and get feedback before locking the chosen
  designs.
- [ ] Confirm the final Boolean default control and footswitch design, then
  record the decisions here.

### Phase B - Controls and interaction

- [ ] Add shared numeric-entry-on-value-click behavior to continuous controls
  and `ParameterField`; test commit/cancel/invalid input and drag coexistence.
- [ ] Adjust `DialKnobControl` label/stepped-label spacing and centre-disk fill
  option; ensure no clipping at default sizes.
- [ ] Redesign `FootswitchControl` (latching + action, optional label/LED) and
  `LedControl` white highlight; apply the chosen footswitch design.
- [ ] Redesign `GainMeterControl` with rich stereo baseline plus consistent
  Mono/Horizontal/Compact styles, desired ranges and configurable defaults/
  overrides; test samples, clip behavior and light/dark colors.
- [ ] Replace bat-lever `ToggleSwitchControl` with the chosen Boolean control;
  fix whole-bounds/rapid-click handling.
- [ ] Thin vertical/bipolar `SliderControl` and center label/value.
- [ ] Remove `RotarySelectorControl`, `SplitButtonControl`, `FlagButtonControl`,
  `ModeToggleControl`, `ToggleSwitchControl`; fold `SegmentStripControl` into
  `ChoiceStripControl` and update every reference/example.
- [ ] Add `IconToggleControl` and replace footer input-mode `IconButtonControl`
  uses in GalahHost, GalahLab and GalahStudio.
- [ ] Replace `PresetMenuModal` two-stage delete with `ConfirmModal` and wire
  the confirmation in the host/gallery.

### Phase C - Schema v4 revision, Studio and checks

- [ ] Revise `UiSpec` elements/types/styles: remove `selector`, add
  `icon_toggle`, knob centre-fill, `onIcon`/`offIcon`, product meter defaults
  and per-meter overrides; update validation, default sizes and serialization.
- [ ] Update `UiElementFactory`, GalahStudio element picker/editor/icons/fields
  and product preview/host attachments for the revised elements/options.
- [ ] Update `tests/test_ui_spec.cpp`, `test_studio_project.cpp` and product
  runtime tests for the revised v4 schema, validation and rejection rules;
  update the BinChicken archive to revised v4.
- [ ] Update `docs/design/state-versions.md`, `processor-contract.md`,
  `architecture.md`, `ui-elements.md`, README, platform plan, working notes
  and this plan as changes land.

### Phase D - Gallery and verification

- [ ] Update Control Gallery with final controls only, descriptions and live
  examples; verify dark/light captures have no clipping.
- [ ] Verify numeric entry, rapid repeated toggle clicks, footswitch clicks,
  confirm-delete flow and meter ranges with real input in Roam, then run
  release build, `ctest --preset release`, ASan tests, CLAP state check and VST3
  validator.
