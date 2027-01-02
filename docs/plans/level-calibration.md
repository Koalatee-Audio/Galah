# Graph level calibration and normalization

**Status:** complete (Phases 0-6 implemented and verified)
**Created:** 2026-12-30.
**Updated:** 2027-01-02.
**Dependencies:** none beyond the current build; Phase 0 (node names/format
bump) is a prerequisite for the picker/calibration UI in later phases.
**Basis:** Dropbear Loader's NAM/IR/reverb-IR level normalization, redesigned as
configurable input/output targets on arbitrary graph segments.
**Rules:** root `AGENTS.md` in this repository; `.agent/AGENT_INSTRUCTIONS.md`
for workspace modes and scratch-file rules.

## How to pick this up

1. All phases below are implemented and checked. Read `AGENTS.md`,
   `.agent/AGENT_INSTRUCTIONS.md`, `docs/design/processor-contract.md`,
   `docs/design/state-versions.md` and `docs/design/architecture.md` for the
   current state and follow-up work.
2. This plan was implemented on `feature/level-calibration` (branched from
   `Develop`) and merged into `Develop` on 2027-01-02. Start a new branch from
   `Develop` for any follow-up; never commit on `Develop`/`main`.
3. Build the baseline:
   ```powershell
   cmake --preset windows-x64
   cmake --build --preset release
   ctest --preset release
   ```
4. Keep one change set per follow-up, update any affected checkboxes and
   append deviations/verification to the progress log at the bottom. The
   progress log records the completed phases, editor follow-ups and exposed
   node ordering work.
5. Before every commit run the docs-sync checklist
   (`.opencode/skills/docs-sync/SKILL.md`).

## Goal

Add configurable input/output level calibration to arbitrary graph segments
(the NAM/IR/reverb-IR case and anything else), replacing the fixed `-12` in /
`-12` out behavior with explicit targets:

- a **`level_probe`** marker node (1-in/1-out zero-latency flexible passthrough)
  marks where a calibration probe enters;
- a **`level_normalize`** node (1-in/1-out zero-latency flexible passthrough +
  smoothed dB gain) sits at the point to calibrate and references its
  `level_probe` node;
- a graph-level offline calibration pass extracts the slice between the two,
  renders a deterministic probe through a scratch copy, measures its level, and
  computes the gain so the slice output lands at `output_target_db` when fed at
  `input_target_db`;
- calibration is triggered manually by default (GalahLab, GalahStudio, or a
  product UI action), with opt-in `auto_recalibrate` for dirty slices.

NAM/IR/reverb IR and any other processor stay pure DSP: no normalization
parameters are added to `nam_model`/`nam_loader`/`ir`/`ir_loader`.

## Confirmed decisions

- **Two-node slice design**, not per-node NAM/IR parameters and not
  subgraph/component-only.
- **Node type ids (locked):** `level_probe` and `level_normalize`; the
  `level_normalize` reference parameter is `probe`. The earlier working names
  `level_start`, `normalize` and `start` are retired.
- **Slice definition:** all nodes/ports reachable from `level_probe`'s output
  that can also reach `level_normalize`'s input. Parallel branches that recombine
  inside the slice are included.
- **External audio inputs into a node inside the slice** are not taken into
  account (read as silence). **Feedback edges crossing the slice boundary** are
  dropped. Neither is a blocking diagnostic.
- **Current parameter values** are snapshotted for the probe copy; the control
  layer is not re-evaluated during the probe.
- **Nested `level_normalize` nodes** are allowed: if a `level_normalize` node
  is inside another `level_normalize` node's slice, calibration computes inner
  ones first (bottom-up) and uses their fresh gains for the outer probe.
  Dependency cycles between `level_normalize` nodes are a diagnostic error.
- **Recompute policy:** manual trigger by default. An opt-in
  `auto_recalibrate` boolean per `level_normalize` node recomputes when its
  slice is dirty on rebuild. Manual calibration may take seconds (NAM probe
  render).
- **Configurable gain limits:** `gain_db` is the computed applied gain (normal
  parameter, saved with the graph); `max_gain_db` caps positive gain; the probe
  output peak must stay under the configurable `ceiling_db` (reduce the gain if
  exceeded). Both `max_gain_db` and `ceiling_db` are parameters.
- **Metric:** stepped `metric` parameter with `Level` (deterministic probe
  RMS/power) and `Loudness` (BS.1770-style K-weighted gated loudness). Default
  `Level`; reverb-type IRs can select `Loudness`.
- **Calibration surfaces:** GalahLab, GalahStudio designer, and GalahHost
  product action (`normalize:<stableNodeId>` using the existing UI action hook;
  the placeholder `normalize-output` action string becomes a real action).
- **Node names:** add `NodeDesc::name` (optional display name), usable in the
  node picker; requires a format bump (approved).
- **Node rename UI:** inline name row at the top of every node body (no
  separate inspector); clearing falls back to the type title. A custom name
  wins in the header and the node type is shown as a small dim caption beneath
  when the header differs from the type title.
- **Computed gain storage:** normal `gain_db` parameter on the `level_normalize`
  node (smoothed, editable, saved with graph/presets); `measured_level_db`,
  `measured_peak_db` and `gain_clamped` are `Output` parameters.
- **UI update on completion:** calibration writes parameters through the normal
  main-thread parameter-update path so bound controls/readouts update (not a raw
  parameter-store poke).

## Node / parameter contract (planned)

### `level_probe` (type id `level_probe`)

- 1 in, 1 out, layout-flexible, zero latency, zero processing (bit-identical
  passthrough). No parameters.
- Purpose: a referenceable probe injection point; works at graph start (after
  external input) as well as mid-chain.

### `level_normalize` (type id `level_normalize`)

- 1 in, 1 out, layout-flexible, zero latency; applies `gain_db` with the existing
  10 ms linear-smoothing pattern.
- Parameters:
  - `probe` - probe marker reference (stable `NodeDesc::id` of a `level_probe`
    node; node-picker UI). Validated by `Compile` (must exist and be a
    `level_probe`; reachability validated at calibration).
  - `input_target_db` - reference input RMS level, `-60..0`, default `-12`.
  - `output_target_db` - desired slice output level, `-60..0`, default `-12`.
  - `max_gain_db` - `0..+60`, default `+24`.
  - `ceiling_db` - probe peak ceiling, `-24..0`, default `0`.
  - `metric` - stepped `Level` / `Loudness`, default `Level`.
  - `auto_recalibrate` - Boolean, default Off.
  - `gain_db` - normal parameter, `-60..+60`, default `0`, 10 ms smoothing.
- Output parameters: `measured_level_db`, `measured_peak_db`, `gain_clamped`
  (Boolean).
- Units: dB is `20*log10(rms)` relative to full-scale RMS (`0` = full-scale
  square, full-scale sine = `-3.01`), matching Galah's unitless sample domain.
  The STD `0 dBFS = +12.5 dBu` convention remains a product/meter concern.
- Parameter descriptions explain inputs/outputs plainly; `valueLabels` name the
  metric values.

## Calibration math (implemented, `galah/LevelCalibration`)

- Deterministic pink-noise probe with fixed seeds, 3 s of noise at
  `10^(input_target_db/20)` RMS; stereo layout uses decorrelated L/R seeds
  while sharing the mono/left seed so the left channel is identical across
  layouts.
- Silent tail after the probe: `max(0.25 s, IR/reverb length)` capped at 8 s
  when an IR length is known; otherwise `0.25 s` (matching Dropbear's auto-level
  conventions). Gated loudness and peak cover the rendered tail. The Level
  power average covers the probe plus any reported known tail (capped at the
  rendered tail) and excludes mandatory minimum silent tail padding, so a dry
  unity chain measures the probe level exactly and requests 0 dB gain.
- Render in chunks of `ProcessSetup::maxBlockSize`, discard the slice's reported
  latency from the measured output, then accumulate RMS/power, K-weighted gated
  loudness (BS.1770-style biquads reimplemented in MIT code, validated against
  known signals) and peak (`true-peak`-style 4x oversampled windowed-sinc
  estimate with tail flushing).
- Gain: `gainDb = output_target_db - measured_level_db`; clamp to
  `max_gain_db`; if the probe peak after gain exceeds `ceiling_db`, lower the
  gain to `ceiling_db - peak_db` (only reducing). Enforce the parameter floor
  `-60 dB`; report clamped state.
- Mono/stereo: stereo averages channel power for both the RMS level and the
  K-weighted gated loudness so mono and stereo levels stay comparable (one
  shared gain preserves L/R balance); peak is the maximum across channels;
  mono uses the mono slice.
- All math, probe allocation and scratch processors run off the audio thread.
  Audio `Process()` only applies the smoothed `gain_db`.

## Slice extraction / calibration service (planned, `galah/GraphCalibration`)

Inputs: current `GraphDesc` snapshot with live parameter values (for example
`RuntimeGraph::CaptureState()`), the same `ProcessorRegistry` used to compile
the live graph (so loaders, archive resources and subgraphs resolve), the
`ProcessSetup`, and resolved node layouts from the live prepared graph (add a
read-only layout query API on `RuntimeGraph`).

- Find `level_normalize` nodes; resolve `probe` to its `level_probe` node.
- Compute port-level reachability: forward from the probe node's outputs,
  backward from the `level_normalize` input; the slice is the intersection.
  Include the probe node as the scratch graph's external-input-fed pass-through
  so its resolved layout and fan-out are preserved. Measure at the source port
  feeding the `level_normalize` input (do not apply the `level_normalize`
  node's own gain).
- Copy slice `NodeDesc`s with frozen current parameter values; copy effective
  enabled state from the live runtime (`IsNodeEnabled`) so structural switches
  outside the slice are reflected. Drop control wires (values frozen), drop
  wires/edges crossing into or out of the slice (external inputs read as
  silence, boundary feedback dropped), keep internal wires and feedback loops.
- Compile and prepare the scratch `GraphDesc` with the same registry and setup;
  reset before rendering; clean up on error. Missing files/invalid slice
  internals return a diagnostic naming the `level_normalize` node.
- Nested normalizers: build containment dependencies between
  `level_normalize` nodes (B in A's slice => B before A); compute bottom-up,
  write each inner gain into the frozen description used for outer slices.
  Cycle => diagnostic error.
- Return per-node results (`gainDb`, `measuredDb`, `peakDb`, `clamped`, errors).
- Fingerprint per slice for dirty detection/caching: node types/ids, parameter
  values affecting sound, node state/file paths, effective enabled flags,
  resolved layouts and `ProcessSetup`; exclude names/positions and the
  `level_normalize` node's own `gain_db`. Used by `auto_recalibrate` and to
  reject stale async results.
- Core service is synchronous/headless and unit-testable; UI layers run it as a
  cancellable async job and post completion back to the UI thread.

## Node names and format bump (approved)

- Add optional `NodeDesc::name` (string, default empty; non-unique).
- Graph state chunk `v9 -> v10`; graph JSON `v9 -> v10`; GalahLab document
  `v11 -> v12`. Older versions upgrade with empty names (explicit migration,
  never reinterpret). GalahStudio project archive layout stays at v4/archive v1
  with embedded lab v12; product state v2 / preset v2 outer layouts stay and
  read graph v10 (older embedded graph versions upgrade).
- `docs/design/state-versions.md` updated with every version change and
  migration/upgrade behavior; codec round-trip/migration tests added.
- Editor: show the name in the node header when set (fallback to type title,
  with the node type as a small dim caption whenever the header differs from
  the type title). Edit it through the inline name row at the top of every
  node body (no separate inspector); clearing the row falls back to the type
  title. Names are saved in lab documents; renaming is editor metadata and
  does not bump the DSP revision.
- Node picker control (new reusable `galahiplug` control/field for `probe`):
  lists `level_probe` nodes with name (fallback `Type #id`), updates when nodes
  are added/removed/renamed; add a Control Gallery row if it becomes a public
  kit control and document in `docs/design/ui-elements.md`.

## Registries, actions and host integration

- Register `level_probe` and `level_normalize` in all three registries
  (`src/GalahLab/LabRegistry.cpp`, `src/GalahStudio/LabRegistry.cpp`,
  `libs/galahhost/src/StandardRegistry.cpp`) with clear info-panel descriptions
  and parameter descriptions.
- Shared async calibration runner (cancellation, supersede on newer request,
  fingerprint check before applying, progress/busy state) used by the tools.
- **GalahLab:** calibration action on `level_normalize` nodes, writes the
  result through `GraphDocument::SetParameter`/existing parameter edit path and
  updates the live graph parameter + canvas field redraw; document becomes dirty
  and serializes the new gain.
- **GalahStudio:** designer calibration action for `level_normalize` nodes in
  the project's graph/lab, using the same runner/service, updating the packaged
  lab file and preview.
- **GalahHost / ProductPlugin:** built-in action `normalize:<stableNodeId>`;
  runs the same service off the UI thread, applies `gain_db` through the
  product runtime parameter path (updates host parameter value/UI if exposed,
  persisted via graph state/presets), refreshes bound controls/readouts
  (`SetValueFromDelegate`/UI notification; `Output` displays follow existing
  idle polling). `auto_recalibrate`: on rebuild, detect dirty slices via
  fingerprint and schedule calibration for those nodes.
- Product state/preset saves capture the computed `gain_db` like any other
  parameter; changes to a model/IR file without recalibration leave the old
  gain until the user recalibrates or `auto_recalibrate` is enabled (documented
  behavior).

## Implementation phases

- [x] **Phase 0 - Node names and format bump.**
  - [x] `NodeDesc::name`; graph chunk/JSON v10, GalahLab doc v12, migrations
    from graph v7-v9 and lab v9-v11 (empty names), codec round-trip/migration/
    rejection tests, `GraphDocument::SetNodeName` (no revision bump);
    GalahStudio archive embedded-lab coverage and product state/preset
    embedded-graph coverage. Built, `ctest --preset release` passed.
  - [x] Canvas header name display (type caption when renamed) + inline name
    row rename with undo/dirty wiring; off-screen capture verified layout for
    named, unnamed and exposed nodes. Interactive click-to-edit rename and
    Ctrl+Z undo verified in Roam (2026-12-31), including live picker-label
    update on rename.
  - [x] Docs-sync for `state-versions.md`, `architecture.md`, README,
    working notes and this plan.
- [x] **Phase 1 - Calibration math engine.**
  - `galah/LevelCalibration.h/.cpp`: probe generator, RMS/power, K-weighted
    gated loudness, peak, tail/latency handling, gain/ceiling/max-gain result;
    unit tests for determinism, known signal levels, metrics, clamps and stereo.
    Built, `ctest --preset release` and `ctest --preset asan` passed.
- [x] **Phase 2 - `level_probe` and `level_normalize` nodes.**
  - Implement processors and parameter descriptors/Output parameters; register
    in all three registries with descriptions; `Compile` validation for `probe`
    reference; smoothing/write-through tests; update
    `docs/design/processor-contract.md` and node tables. Built; `ctest --preset
    release` and `ctest --preset asan` passed.
- [x] **Phase 3 - Slice extraction and calibration service.**
  - `galah/GraphCalibration.h/.cpp`: resolved-layout query API on
    `RuntimeGraph` if missing, slice extraction rules, scratch compile/prepare
    and probe render, current-value snapshot/effective-enabled copy, nested
    bottom-up ordering/cycle diagnostic, frozen control behavior, result and
    fingerprint types; headless tests for gain chain, NAM model, mono/stereo IR,
    loudness reverb tail, parallel/internal feedback, ignored external
    inputs/boundary feedback, nested and invalid references. Built; release
    and ASan test suites passed. Added `RuntimeGraph` layout/port/tail/
    diagnostic queries, `Processor::Diagnostic()`/`TailSeconds()` (IR and
    reverb tails), loader diagnostic capture in all three registries and
    `ArchiveResources`, and tests in `tests/test_graph_calibration.cpp`.
- [x] **Phase 4 - Editor integration (GalahLab + GalahStudio).**
  - Node picker control, names in picker, calibration action, async runner with
    cancel/stale-result rejection, UI parameter update/redraw; Gallery row and
    `ui-elements.md` if public control; build, off-screen captures for names,
    picker and calibration result readout; interactive check only in Roam or
    with explicit approval if needed. Implemented `NodePickerField` and the
    `CalibrationRunner`/apply helpers in `galahiplug`; GalahLab has per-node
    picker and calibrate action with live output readout, GalahStudio has a
    CALIBRATE action updating the packaged lab and preview, and the Control
    Gallery has a picker row. Built, captured and verified (release/ASan
    tests in Phase 6); interactions verified in Roam.
- [x] **Phase 5 - Host integration.**
  - `ProductRuntime`/`ProductPlugin` calibration action `normalize:<id>`,
    exposed-gain UI/host-parameter sync, `auto_recalibrate` rebuild hook and
    fingerprint tracking; tests for host action/state round-trip/preset save;
    VST3 validator and CLAP state check because the embedded graph format
    changed; off-screen product capture if UI-visible. Added
    `ProductRuntime::StartCalibration/PollCalibration` (shared worker, apply,
    exposed gain/readout sync and fingerprint map),
    `auto_recalibrate` queue/dirty detection on Prepare/Rebuild,
    `ProductPlugin` built-in `normalize:<stableNodeId>` action and host
    parameter/UI notification, and runtime tests covering manual calibration,
    graph-state round-trip, auto rebuild/recalibration and auto-off. Release
    tests, VST3 validator and CLAP state check passed; no packaged product UI
    became visible in BinChicken (no normalize nodes), so no product capture
    changed.
- [x] **Phase 6 - Final sync and verification.**
  - Full release build/tests, ASan tests for DSP/calibration math, VST3
    validator + CLAP state check, docs-sync checklist (`architecture.md`,
    `state-versions.md`, `processor-contract.md`, `ui-elements.md`, plans/
    backlog, README if needed, working notes), no scratch files outside
    `.agent/temp/<branch>/`. Verified: `cmake --build --preset release`,
    `ctest --preset release` (2.60 s pass), `ctest --preset asan
    --output-on-failure` (6.24 s pass), `scripts/vst3-validator.ps1 -Plugin
    build/out/BinChicken.vst3` (47 tests passed, 0 failed),
    `build/tests/Release/clap_state_check.exe build/out/BinChicken.clap`
    (`state round-trip ok`). Docs synced; scratch folder removed; working tree
    clean after the Phase 6 commit.

## Risks / things to watch

- Slice copy must use the same registry/resource resolution as the live graph;
  missing archives/resources must surface as calibration diagnostics.
- Probe cost for NAM models: async job, cancellation, supersede and fingerprint
  check are required; no calibration on load when manual mode is off.
- Format bump must update every consumer and fixture/test carefully; existing
  older lab documents and graph chunks must load through explicit upgrades.
- Computed gain is saved with graph/presets; stale gains after file/default
  changes are expected until recalibration, unless `auto_recalibrate` is on.
- Keep `galah` headless; calibration math and slicing live in `galah`, UI/async
  plumbing in `galahiplug`/`galahhost`; no audio-thread allocation or blocking.

## Progress log

| Date | Task | Result | Notes |
|---|---|---|---|
| 2026-12-30 | Plan agreed | Planned | Two-node slice calibration design (level_probe + level_normalize), node names/format bump and manual/auto trigger scope confirmed; no code started |
| 2026-12-31 | Phase 0 | Implemented | Added `NodeDesc::name`; graph chunk/JSON v10, GalahLab doc v12, embedded lab v12; explicit v7-v9 graph/v9-v11 lab upgrades with empty names; inline node-name row + header type caption; tests passed; off-screen layout capture verified. Interactive click-to-edit and rename undo still need a manual/Roam pass, so the Phase 0 checkbox stays open. |
| 2026-12-31 | Phase 1 | Implemented | Added `galah/LevelCalibration.h/.cpp`: deterministic pink probe with shared left seed, tail sizing, streaming meter (RMS/power level, BS.1770-style K-weighted gated loudness, 4x oversampled peak with flush), latency discard and gain/ceiling/max-gain/floor rules. Stereo averages channel power for level and loudness (mono-compatible) and takes peak as channel max. Unit tests cover probe determinism/levels, tail, known signal levels, stereo, latency/chunking/idempotent finish, loudness/K-weight/gating/absolute gate, inter-sample peak, and all clamp rules. Release and ASan test suites passed. |
| 2026-12-31 | Phase 2 | Implemented | Added `galah/LevelCalibrationNodes.h/.cpp` (`level_probe` bit-identical passthrough; `level_normalize` with probe/targets/limits/metric/auto-recalibrate/gain_db and Output result parameters, 10 ms gain smoothing), `Processor::ValidateNodeReferences` compile-time probe-reference checking (integer id of an existing `level_probe` in the same graph, `InvalidParameter` otherwise), and registration in both lab registries with palette descriptions plus the standard registry. Unit tests cover descriptors/defaults/labels, mono/stereo passthrough and gain, smoothing/Reset, graph write-through, layout propagation, probe validation errors and registry entries. Built; release and ASan test suites passed. |
| 2026-12-31 | Phase 3 | Implemented | Added `galah/GraphCalibration.h/.cpp` (slice extraction, scratch compile/prepare/render, current-value and effective-enabled copy, silent boundary inputs preserving live layouts, nested bottom-up gains with cycle/inner-failure diagnostics, result and fingerprint APIs) and `tests/test_graph_calibration.cpp`. Added `RuntimeGraph` resolved layout/port-count/tail/diagnostic queries, `Processor::TailSeconds()` for IR/reverb tails and `SetDiagnostic()` captured during compilation, and loader diagnostic capture in all registries and `ArchiveResources` (also fixed the map-overload lookup lifetime). Release and ASan test suites passed. |
| 2026-12-31 | Phase 4 | Implemented | Added `galahiplug/NodePickerField` (probe picker with live labels, fallback `TYPE #id` and missing/none display), `galahiplug/CalibrationRunner` (worker thread, cancellation/supersede, UI-thread validation and fingerprint-checked apply helpers with nested-normalizer consistency), `GraphCalibration` cancellation + `innerNormalizerIds`, GalahLab per-node calibrate action/busy glyph/result readout, GalahStudio CALIBRATE action over the packaged lab, and a Control Gallery picker row. Release build/tests passed; Roam captures verified renamed header/picker label, picker dropdown, calibration readout and Studio action; ASan verification carries to Phase 6. |
| 2026-12-31 | Phase 5 | Implemented | Added `ProductRuntime` async calibration (`StartCalibration`, `PollCalibration`, `CalibrationOutcome`, fingerprint tracking, `auto_recalibrate` dirty queue on Prepare/Rebuild, document/live/exposed-gain/readout sync) and `ProductPlugin` built-in `normalize:<stableNodeId>` UI action with host parameter/control updates. Tests cover manual calibration, state round-trip, auto dirty/clean rebuild and auto-off; release tests pass. VST3 validator (47 tests) and `clap_state_check` passed for BinChicken. |
| 2026-12-31 | Phase 6 | Verified | Final release build/tests and ASan tests pass; BinChicken VST3 validator and CLAP state check pass; docs-sync checklist applied across architecture, processor contract, UI element lookup, plans, README and working notes; `.agent/temp/feature-level-calibration` removed. |
| 2026-12-31 | Calibration follow-up | Implemented | `CalibrationMeter` takes an optional Level window; `GraphCalibration` averages Level over the probe plus any known slice tail (excluding minimum silent padding) while loudness/peak still cover the full tail. Default `ceiling_db` changed to 0 dB. Tests added for the Level window, dry unity chain resolving to 0 dB, and updated clamp/IR expectations; release and ASan tests passed. |
| 2026-12-31 | Lab UI follow-up | Implemented | Duplicate custom node names append `#<stable id>` in the node header and probe picker; GalahLab tracks structural active-mask staleness across pending/failed rebuilds so a stale compiled graph cannot dim current nodes (manual power-off still dims with the red power glyph) and stale calibration status does not hide a compile failure. Release build and tests passed. |
| 2026-12-31 | Lab feedback follow-up | Implemented | Palette categories made contiguous (single Utility/Filters/etc. group); all node headers and probe-picker labels always show `#<stable id>`; `level_normalize` calibration moved to a regular CALIBRATE button below its parameters (busy label while running); GalahLab `auto_recalibrate` now tracks slice fingerprints and queues calibration after parameter/state/structure changes; routed-wire node clearance increased to 24 px with endpoint-obstacle handling so direct curves still work. Release build passed. |
| 2026-12-31 | Lab follow-up 2 | Implemented | GalahLab parameter edits after a failed/pending compile or for an unknown live path now schedule a rebuild, and `probe` changes always recompile so fixing a blank probe recovers and later gain edits trigger auto-recalibrate; probe compile errors name `node #<stable id> (index <position>)`. Direct wire curves use the unpadded endpoint node body as their obstacle (not skipped entirely), so they still avoid their own nodes while clearing other nodes' parameter sockets. Release build and tests passed. |
| 2026-12-31 | Studio auto-calibrate | Implemented | GalahStudio now mirrors GalahLab's `auto_recalibrate` fingerprint tracking and dirty queue after rebuilds/resource changes, with per-node async jobs through the shared runner and manual CALIBRATE still calibrating all nodes. Release build and tests passed. |
| 2026-12-31 | Subgraph exposure follow-up | Implemented | Subgraph parameter rows use the inner exposed node display name (fallback exposure name/type) and are editable parent bindings unless control-wired; inner `exposed_file` nodes appear as file slot rows/sockets (`n<innerIndex>`) accepted by `RuntimeGraph::HasFileSlot`, with parent state paths propagated into the inner loader file state on subgraph compilation. Added headless subgraph file-slot selection/propagation test; release build and tests passed. |
| 2026-12-31 | Exposure name cleanup | Implemented | Removed the duplicate `ExposureConfig::name` / `FileExposureConfig::name`; exposed parameter/file display names derive from `NodeDesc::name` (fallbacks `Value`/`Output`/`File`). Graph chunk/JSON v10->v11 and lab document v12->v13 migrate legacy exposure/file names into empty node names (existing node names win); GalahLab exposure rows drop the name row (off-screen capture verified the node-name row/header and remaining rows fit); BinChicken graph/audition/archive fixtures refreshed; tests/docs synced. Release/ASan tests, VST3 validator and CLAP state check passed. |
| 2026-12-31 | Action wire colour | Implemented | GalahLab canvas now draws action wires and their drag preview in the theme danger colour instead of the text/white colour, keeping white for audio paths; off-screen capture verified a red action wire between `exposed_action` and `level_normalize`. Release build/tests passed. |
| 2026-12-31 | Node copy/paste | Implemented | Added in-memory `GraphDocument::NodeClipboard` with `CopyNodes`/`PasteNodes` (fresh stable ids/positions, internal audio/control/file/action wire remapping, unique exposure ids for pasted exposed nodes) and GalahLab `Ctrl+C`/`Ctrl+V` with undo/dirty integration. Headless tests cover every wire kind, offsets, state/name/parameters/enabled preservation, unique exposed ids and empty/unknown ids; release build passed. |
| 2026-12-31 | Save split and editor shortcuts | Implemented | GalahLab `Save` writes directly to the current document path (prompting only when untitled) and `Save As` always prompts; added `Ctrl+S`/`Ctrl+Shift+S`, `Ctrl+N`/`Ctrl+O` with discard confirmation, full shortcut tooltips and a Save As header icon. The header shows the current filename or `Untitled` with ` *` while dirty and the full path as tooltip. Off-screen captures verified the opened filename, Untitled state, header icons and red action wire; release/ASan tests passed. |
| 2026-12-31 | Exposed calibration actions | Implemented | Added `exposed_action` nodes and `actionWires` (graph chunk/JSON v12, lab v14); `level_normalize` exposes the `calibrate` action slot and subgraphs expose inner `exposed_action` nodes as action slots `n<innerIndex>` with parent re-exposure. GalahLab draws/connects action sockets/slots; GalahStudio drops the global CALIBRATE button, adds `icon_button` (backed by existing `IconButtonControl`, project JSON v5, v4 upgrades) and binds button/icon-button/action-footswitch `exposed:<id>` actions in the preview; `ProductRuntime::StartExposedAction` and ProductPlugin handle exposed actions, resolving nested targets and applying calibration as parent subgraph parameter overrides. Off-screen captures verified the GalahLab action socket/wire and Studio icon_button rendering; BinChicken fixtures refreshed. Release/ASan tests, VST3 validator and CLAP state check passed. Interactive Studio pass verified both a `button` and an `icon_button` bound to `exposed:normalize_nam` trigger nested subgraph calibration (status: calibrated 1 node, gain -14.0 dB, measured -6.0 dB). |
| 2027-01-01 | Action wire colour follow-up | Implemented | Action wires and their drag preview now use the theme accent colour matching exposed-node headers instead of danger; docs updated. |
| 2027-01-01 | Exposed node ordering | Implemented | Added shared optional `NodeDesc::displayOrder` (graph chunk/JSON v13, GalahLab document v15; v7-v12 graphs and v9-v14 labs upgrade with sequential exposed orders in node order); `DeriveExposedParameters/Files/Actions`, subgraph row resolvers and `ProductRuntime` host `ParameterIds` follow `(displayOrder, node index)` while value paths and slot keys stay `n<realNodeIndex>`. `GraphDocument` appends new/pasted/exploded exposed nodes (paste/explode preserve relative display order) and exposes `MoveExposedNode`/`ExposedNodeIds`; GalahLab sidebar `EXPOSED` list has up/down reorder, selection sync with the canvas, undo and dirty/header `*` integration. Release/ASan tests, VST3 validator and CLAP state check passed. Roam pass verified list/canvas selection sync, arrows enable/disable state, reorder, undo/redo, dirty asterisk, direct Ctrl+S save (v15/graph v13 with reordered `displayOrder`) and the native Save As dialog from the header icon; off-screen captures verified the sidebar layout, empty state and current-file header. Checked-in BinChicken v14 lab files still load through migration. Scratch folder removed. |
| 2027-01-01 | Node move dirty/undo follow-up | Implemented | GalahLab node moves now notify `GraphCanvasControl::OnNodeMoved` once per drag, marking the document dirty (header ` *` and New/Open discard guard) and pushing one undo snapshot (`move:<id>`) without marking the DSP graph dirty. Release build passed; interactive drag/undo/redo verified manually. |
| 2027-01-01 | Lab output control | Implemented | GalahLab's sidebar output is now a bipolar `SliderControl` (-24..+24 dB, default 0) with an `IconToggleControl` volume/mute button beside it; the lab starts muted on application open, and muting zeroes the preview output while preserving the slider gain and only affects the lab preview. `SliderControl` now appends the parameter unit label to its readout (`0.0 dB`). Release build passed; off-screen capture verified the sidebar layout and unit readout. |
| 2027-01-01 | Status readout categories | Implemented | GalahLab footer status messages now carry categories with colored Remix icons (Info accent `i`, Success green check, Warning amber `!`, Error red `X`, Busy accent loader) via a `StatusReadoutControl` and new `Theme::success`/`Theme::warning` roles; compile/subgraph/loader/calibration failures are Error, stale/rejected actions are Warning, healthy/compiling states are Success/Busy, and the full message is in the tooltip. Off-screen captures verified the green `ok` and red `compile failed` footer states. |
| 2027-01-02 | Parameter exposure creation | Implemented | Added `DeriveExposureFromParameter` (domain with unbounded fallback, unit, scale, labels, flags, initial value), `GraphDocument::AddExposedNodeForParameter`/`SyncExposedNodeFromParameter`, and GalahLab right-click menus for a parameter row/socket (`Expose parameter`/`Expose as output`, or `Select exposed ...` when already exposed) and a wired exposed node (`Sync from target parameter`). Creation derives id/name/fields and wires the control connection in one undo step; sync preserves id/name/group/skew and clamps the value. Headless derivation/document tests and release tests passed; build of GalahLab-app passed; interactive menu verification remains for a Roam/manual pass (Den mode). |
| 2027-01-02 | Merge to Develop | Complete | Branch `feature/level-calibration` merged into `Develop`; no code changes in the merge prep, only documentation/plan status cleanup. |
