# Design defaults and runtime state

**Status:** planned (no code started)
**Created:** 2027-01-02.
**Updated:** 2027-01-02.
**Dependencies:** current graph document/state formats at GalahLab document v15
(graph chunk/JSON v13) and product state/preset v2.
**Basis:** exposed parameters currently use the exposed node's `value`
parameter as both the design default and the live value; GalahLab/GalahStudio
preview edits and several product-runtime paths write live values back into
the design document. This plan starts separating the design default from the
current/runtime value for the whole graph, not just for exposed parameters.
**Rules:** root `AGENTS.md` in this repository; `.agent/AGENT_INSTRUCTIONS.md`
for workspace modes, scratch files and commit/push rules.

## How to pick this up

1. Read `AGENTS.md`, `.agent/AGENT_INSTRUCTIONS.md`,
   `docs/design/architecture.md`, `docs/design/state-versions.md`,
   `docs/design/processor-contract.md` and the completed
   `docs/plans/level-calibration.md` for the current graph/runtime model.
2. Read the working decisions below before changing formats or UI. Phase 0 is
   safe to start headless; confirm any revised format/UI decision with the
   user before the Phase 1 format bump or user-visible reset behavior lands.
3. Create a feature branch from `Develop` for each phase (the
   `feature/level-calibration` branch was merged on 2027-01-02); never commit
   on `Develop`/`main`. Keep one coherent change set per phase.
4. Build the baseline:
   ```powershell
   cmake --preset windows-x64
   cmake --build --preset release
   ctest --preset release
   ```
5. Update checkboxes and append deviations/verification to the progress log
   as items land. Mark an item `[x]` only after it is built, tested and (for
   UI) captured; leave interactive-only checks `[ ]` with what remains for a
   manual pass.
6. Before every commit run `.opencode/skills/docs-sync/SKILL.md`. In
   particular, format changes must update `docs/design/state-versions.md` and
   its round-trip/migration/rejection tests; architecture/flow changes update
   `docs/design/architecture.md`; tool behavior updates the working notes and
   README when user-facing.

## Goal

Give every graph a single, explicit design state and a separate runtime state:

- **Design state** is what a product/graph is: structure, wiring, exposure
  metadata, design-owned node state (bundled defaults/model paths) and a design
  default for every non-output parameter.
- **Runtime state** is what the product/graph is currently doing: current
  values for all parameters (exposed and internal), user-selected files and
  other runtime-owned node state. It overlays the design state and never edits
  it.

Consequences this plan delivers:

- GalahLab and GalahStudio preview tweaks are non-destructive; playing in a
  tool does not change the design file.
- Exposed parameters have a real `defaultValue` distinct from their current
  value, so host double-click, the product Default preset, Studio preview
  resets and "modified from default" indicators agree.
- Host state and user presets carry runtime state only; product updates keep
  the new design structure and defaults while restoring saved performance
  values.
- Resetting current values and editing design defaults are distinct,
  predictable actions in both design tools.

## Vocabulary and model

- **Built-in default:** the processor type's declared
  `ParameterDesc::defaultValue`. A node parameter omitted from a design graph
  falls back to this.
- **Design graph/document:** the graph owned by a `GraphDocument` (GalahLab
  `.galahlab.json`, GalahStudio project's `main.galahlab.json` and dependency
  lab files). Its `NodeDesc::parameters` are **design defaults**; its
  design-owned `NodeDesc::state` entries are design state. It never stores
  preview/runtime current values.
- **Runtime state:** a design-independent overlay keyed by stable node id
  (`NodeDesc::id`) and parameter id / state key. It holds current parameter
  values and runtime-owned node state (for example loader `state["file"]`).
  Parameter overrides are complete enough to reconstruct current values; a
  missing entry means the design default.
- **Effective graph:** design graph + runtime state, compiled to a
  `RuntimeGraph`. The live parameter store is authoritative while the graph is
  running; snapshots capture it back into runtime state.
- **Design default vs output:** `Output`-flagged parameters are runtime
  diagnostics/readouts and are not editable or persisted design defaults. They
  may still be captured in runtime state/readouts, but calibration and
  preview never write them into a design document.
- **Exposed parameter default:** `ExposedParameter::defaultValue` is derived
  from the exposed node's design `value` parameter. No second value field is
  added to `ExposureConfig`. `exposed_output` nodes have no reset default —
  they are display sinks.
- **Reset current:** discard runtime overrides (selected parameter/node/all
  exposed/all graph) and return current values to design defaults. No
  document dirty flag or undo entry.
- **Set default:** explicitly change a design default (from current, by
  editing the default, or via design authoring such as calibration). Marks
  the document dirty and is undoable. Current preview value is unchanged
  unless the action is "set default to current" or a rebuild/reset requires
  clamping.

## Working decisions (baseline)

The separation of design default from runtime current is confirmed. The
following implementation choices are the baseline for this plan; revisit any
of them explicitly with the user before changing a persisted format or
user-visible workflow.

1. **Defaults live in the existing design document node parameters.** We do
   not add `ExposureConfig::defaultValue` or a parallel default-parameter map.
   `GraphDocument`/`StudioProject::Graph()` values become defaults by contract,
   and runtime current values live in runtime state/the live store. This keeps
   graph chunk/JSON layout unchanged and avoids two copies of defaults drifting
   apart in design files.
2. **Runtime state is an overlay keyed by stable node id**, not a replacement
   graph snapshot. Product host state and presets therefore no longer store a
   graph structure. Preset loading keeps the current product archive's design
   and overlays saved runtime values by stable id. Nodes with id `0` cannot be
   addressed this way; product design validation requires unique non-zero
   stable ids for nodes that carry state.
3. **Host state and `.galahpreset` move to v3 "runtime state only".** Old v2
   blobs/presets are migrated at load/restore using their embedded graph and
   host parameter array, mapped by stable node id onto the current design
   archive. Old structure is not restored.
4. **The Default preset is computed, not captured.** Remove
   `ProductPlugin::mDefaultState = CaptureState()`. Loading Default resets
   runtime state and host parameters to the design defaults (including default
   file selections and default parameter values). User presets remain runtime
   snapshots.
5. **Design tools calibrate as an authoring edit; products calibrate at
   runtime.** In GalahLab/GalahStudio, applying calibration updates `gain_db`
   as a design default (dirty, undoable) and measured readouts as current-only.
   In `ProductRuntime`, calibration updates runtime state only, never the
   archive's design defaults; its result is saved in host state/presets and
   cleared by the Default preset.
6. **Tool preview tweaks are always runtime state.** Parameter edits,
   `RequiresPrepare` preview changes, file auditioning and live control tweaks
   stay in the in-memory runtime overlay. Save writes design defaults only;
   re-opening/loading clears the preview overlay.
7. **Formats:** GalahLab document bumps to v16 for the design-default contract
   (graph chunk/JSON layout stays v13); Studio project v5/archive v1 stays but
   embeds/loads lab v16; product state and presets bump to v3. Exact codec
   layout is settled in Phase 1 and documented in `state-versions.md` before
   merging that phase.

## Ownership matrix

| Artifact | Owns | Must not contain |
|---|---|---|
| `.galahlab.json` / design `GraphDocument` | Structure, positions, exposure metadata, design defaults, design-owned state | Preview current values, runtime file selections, transient output readouts |
| GalahStudio archive | UI/product metadata + design lab files/resources | Preview current values or runtime user selections |
| GalahLab/Studio preview runtime state | Current preview values, preview file selections, preview build state | Anything saved by document/archive Save |
| `RuntimeGraph` live store | Current values for all node parameters and resolved graph state | Design-only ownership decisions on the audio thread |
| Product runtime state | Current values for all nodes, runtime node state, calibration current values | Structure, exposure metadata, design-owned state/defaults |
| Host state (`GLSP`) / `.galahpreset` | Runtime state snapshot | Full design graph, defaults or structure |
| `ProductPlugin`/host `IParam` | Design default per exposed parameter + host current value mirror | Preset-dependent defaults |

## Current gaps to fix

This is the audit list; check each call site during the relevant phase.

- `galah`:
  - `NodeDesc::parameters` is documented/used as both initial/default and
    current state; `RuntimeGraph::CaptureState()` writes live values back into
    a `GraphDesc` that callsites treat like a document.
  - `RuntimeGraph::GetParameterDescs()` currently defaults composite inner
    parameters to the live store value instead of the inner design default.
  - `DeriveExposedParameters()` reads the exposed node `value` as
    `ExposedParameter::defaultValue`; this becomes correct once the graph it is
    called on is design-only. `ValidateExposedParameters()` validates only
    that value, not current-vs-range separately.
- `galahiplug`:
  - `GraphDocument` has one `SetParameter`/value model and serialization;
    it needs explicit design-default APIs and v16 migration.
  - `CalibrationRunner`'s apply helpers write `gain_db` **and** measured
    outputs directly into `GraphDocument` and the live store; it must return
    updates or take design/runtime targets so tools can write design defaults
    while products write runtime state. Outputs must stay current-only.
  - `GraphCanvasControl` parameter edits call the host parameter callback with
    no distinction between preview current and design default; add the
    required default/reset actions and keep preview edits off the document.
- `GalahLab`:
  - `ApplyParameterToGraph()` writes `RequiresPrepare`/`probe` values into
    `mDocument`; `SyncRequiresPrepareToDocument()` writes control-pass
    `RequiresPrepare` results into the document; `ApplyCalibrationResults`/
    calibration helpers mutate the document; `Save` writes the document
    directly. `WriteDocument` must save design defaults only.
- `GalahStudio`:
  - Same `RequiresPrepare`/calibration/file-selection document write-backs
    in `OnParamChange`, `OnMessage`, `SyncRequiresPrepareToDocument` and the
    calibration apply path.
  - `ConfigurePreviewParameters()` initializes preview `IParam`s from
    `HostParameterDomainOf`; it must refresh defaults when the design changes
    and re-sync current values.
  - Custom parameter controls (`SliderControl`, `ToggleControl`,
    `IconToggleControl`, choice/menu/footswitch controls) need a shared
    double-click-reset path; several inherit `IControl` and currently lack
    iPlug's `OnMouseDblClick` reset.
- `galahhost`:
  - `ProductRuntime` mutates `mProject.Graph()` in `Rebuild` (RequiresPrepare
    write-back), `SetParameter` (wired RequiresPrepare target),
    `SetExposedFile` (`state["file"]`), and `SyncExposedAfterCalibration`.
  - `CaptureGraph` snapshots the project document rather than live runtime
    state; `RestoreGraph` replaces the whole document with saved state and
    overlays only design-owned node state keys.
  - `ProductPlugin::FinishConstruction()` captures `mDefaultState` from the
    initial live graph; `LoadPreset(Default)` replays that snapshot.
  - `ProductState`/`ProductPresets` store the full graph chunk/JSON plus a
    host parameter array, duplicating current values and carrying structure.
- Docs:
  - `state-versions.md` currently documents graph v13/doc v15/state v2/preset
    v2 and the design-owned-state rule; update only when each phase lands.

## Target invariants

1. Compiling a design graph uses design defaults for initial values; applying
   runtime state before `Prepare()` sets current values without losing the
   recorded design defaults.
2. Every runtime value is either an explicit override or the design default;
   clearing an override returns to the default. Range/step/toggle validation
   applies to defaults when the design is edited/compiled and to current
   overrides when applied (clamping only at explicit reset/sync boundaries,
   never by silently rewriting the design document).
3. Exposed `defaultValue` == design exposed-node `value`; host `IParam`
   default == `HostParameterDomainOf(exposed).defaultValue`; Studio preview
   default and product Default preset use the same value.
4. A runtime parameter edit never changes `GraphDocument`, the Studio project,
   `mProject.Graph()` or any archive default. A design-default edit never
   silently changes the current preview value except through an explicit
   "set default to current" action.
5. Runtime state + preset loading never changes design structure, exposure
   metadata, design-owned node state or design defaults.
6. The audio thread sees only the compiled graph and plain parameter store;
   runtime-state capture/application, rebuilds and format I/O stay on the main
   thread. Real-time safety rules are unchanged.
7. Output parameters and `exposed_output` values are current-only; they are
   never design defaults or reset targets.

## Phases

### Phase 0 - Headless model and additive APIs

- [ ] Define a headless runtime-state type in `galah` (for example
      `GraphRuntimeState`): per stable node id, current parameter overrides and
      runtime state-key overrides. Include apply-to-design/effective-graph,
      capture-from-live, clear/query and validation helpers. Keep it independent
      of iPlug2 and serialization wrappers (codec work lands with Phase 1).
- [ ] Define the design/runtime state-key classification in one headless place
      instead of `ProductRuntime`-local `IsDesignOwnedStateKey`/`StripDesignState`
      (loader `default`, fixed model/IR paths are design-owned; loader `file` is
      runtime-owned).
- [ ] Make `RuntimeGraph` remember each parameter's design default separately
      from the live store. Compile from the design graph and apply runtime
      overrides before `Prepare()` (including nested subgraph paths). Make
      `GetParameterDescs()` return inherited **design defaults**, not live
      store values.
- [ ] Add helpers for the three distinct operations: apply runtime state,
      reset parameter/node/all runtime state, and edit a design default with
      undo/dirty handled by the document layer. Keep `RuntimeGraph::CaptureState`
      as an effective snapshot for calibration/serialization, and add a
      runtime-state capture path that can be persisted without structure.
- [ ] Tests: headless runtime-state overlay/clear/query; stable-id mapping and
      missing/duplicate ids; default vs current after compile/apply/capture;
      `RequiresPrepare` current survives rebuild without changing design;
      composite/subgraph inherited defaults; output parameters excluded from
      design default edits; reset restores defaults without touching design.
- [ ] Docs-sync for any public headless API contract; update this plan.

Exit: release tests pass; no persisted format or tool UI behavior has changed
yet (apart from additive headless APIs).

### Phase 1 - Product runtime, host state/presets and Default preset

- [ ] Keep the product archive's design graph immutable while the plugin runs.
      Replace the `ProductRuntime` runtime write-backs with runtime-state
      overlay updates in `Rebuild` (`RequiresPrepare`), `SetParameter` (wired
      targets), `SetExposedFile` and calibration/`SyncExposedAfterCalibration`.
      Calibration mutates runtime current values only.
- [ ] Rework `ProductRuntime::Prepare/Rebuild/RestoreGraph/CaptureGraph` so
      compile uses design defaults + runtime overlay, live values survive
      rebuilds, and capture produces runtime state rather than the project
      document. Keep design-owned state overlaid from the current archive.
- [ ] Replace `ProductState`/`.galahpreset` full-graph payload with runtime
      state at outer v3 (shared encode/decode helper). Derive host parameter
      values from runtime state when applying; do not store a duplicate host
      array. Include runtime node state such as loader `file`.
- [ ] Migrate v2 product state and preset files at load/restore: map saved
      graph node values and the old host parameter array to stable node ids,
      apply current values/runtime state over the **current** design archive,
      discard design-owned keys and old structure, and default nodes absent
      from the old state. Document that nodes with id `0` cannot be restored
      and fall back to defaults. Keep v1 rejection.
- [ ] Remove `ProductPlugin::mDefaultState`. Add an explicit runtime reset path
      used when loading the built-in Default preset: clear runtime overrides,
      restore design defaults (including default files) and refresh every host
      parameter/UI control. User preset apply remains runtime-only and tells
      the host about changed parameter values as today.
- [ ] Refresh host/UI parameter getters: `HostParameterDomainOf` defaults come
      from the design; preset/state restore sets `IParam` current values only;
      plugin construction/registration keeps the design default.
- [ ] Tests: host state/preset round-trip v3; v2 state/preset migration onto a
      newer archive with changed defaults/structure and reordered exposed
      params; preset load never changes archive defaults; Default preset clears
      files/calibration and restores defaults; `RequiresPrepare` state survives
      rebuild/preset restore; nested subgraph parameter/file state; product
      runtime calibration changes current only and is reset by Default.
- [ ] Docs-sync `state-versions.md` (product state/preset v3 layout and v2
      migration, graph version interactions), architecture and working notes.
- [ ] Verify: release build/tests, ASan tests for runtime paths, VST3
      validator and `clap_state_check` on BinChicken; state round-trip tests.

Exit: a product can save/restore state and presets without ever mutating or
persisting design defaults; Default is derived from the archive design.

### Phase 2 - GalahLab design/preview separation

- [ ] Bump GalahLab document to v16: document `NodeDesc::parameters` are design
      defaults; design-owned state stays. Migrate v9-v15 docs by keeping their
      stored parameter values as design defaults (previous preview/RequiresPrepare
      write-backs become defaults; document this in `state-versions.md`). Studio
      embedded docs follow through the same lab migration.
- [ ] Add explicit `GraphDocument` design-default APIs (for example
      `SetDefaultParameter`, `DefaultParameter`, reset/default-from-current
      helpers) and keep all document serialization/undo/dirty logic keyed to
      them. Audit every `SetParameter` call in tools and helpers.
- [ ] Keep the GalahLab preview runtime overlay in memory (all node param
      current values, preview file selections). Parameter field edits and
      `probe`/`RequiresPrepare` changes update the overlay and live store/rebuild
      as needed; they no longer edit `mDocument`. Saving/reloading discards the
      overlay.
- [ ] Separate defaults from current in GalahLab UI:
  - preview parameter edits remain the ordinary quick edit;
  - explicit "Set default to current" edits the document default (dirty,
    undoable, rebuild if required);
  - explicit reset of current value(s) to default (selected parameter/node and
    a reset-all-exposed-values action) clears overlay values and refreshes the
    live graph/readouts without dirtying the document;
  - exposed node/sidebar shows default vs current clearly enough to distinguish
    a preview tweak from a design change.
  - `exposed_output` has no reset/default edit.
- [ ] Treat GalahLab calibration as a design-authoring action: `gain_db`
      updates the design default and current; measured output readouts update
      live only. Refactor `CalibrationRunner` apply helpers accordingly. Keep
      auto-calibration working on preview changes; a calibration that changes a
      design default marks the document dirty/undoable.
- [ ] Tests/headless: document v15->v16 migration and round-trip; design default
      survives preview edits/save; preview reset returns defaults; RequiresPrepare
      preview rebuild does not edit document; calibration writes gain default
      but not output defaults; exposed derivation/sync uses design defaults;
      copy/paste preserves defaults; subgraph/file state rules.
- [ ] Off-screen UI captures for default/current presentation and reset
      actions; interactive menu/reset checks remain for a manual pass if needed.
- [ ] Docs-sync state versions, architecture, README, editor working notes.

Exit: playing in GalahLab never changes the saved design; saving writes only
design defaults; resetting preview and setting defaults are distinct.

### Phase 3 - GalahStudio preview, defaults and reset

- [ ] Keep `StudioProject::Graph()` design-only throughout preview. Replace
      `RequiresPrepare`/calibration/selection document mutations with the same
      preview runtime overlay; saving the project/archive writes design defaults
      only. Preview file selection is runtime state; bundled/default file
      assignment remains a design edit.
- [ ] Make `ConfigurePreviewParameters()` derive `IParam` defaults from the
      design graph and refresh current values when the project loads, defaults
      change or preview resets. Product UI double-click reset reaches the true
      design default, and preview controls reflect the reset.
- [ ] Add a shared parameter-control double-click reset behavior for custom
      `galahiplug` controls that do not inherit iPlug's knob/slider
      `OnMouseDblClick` reset (audit slider, toggle/icon-toggle, choice/menu,
      footswitch and any control bound to parameters; action buttons are not
      reset controls). Avoid hard-coded defaults; always read the bound
      `IParam` default.
- [ ] Add explicit Studio default/current actions:
  - live preview control tweaks are current-only;
  - "Set default to current" edits the design graph (dirty, undoable) and
    refreshes preview parameter definitions;
  - reset current graph/preview values to design defaults (all nodes and
    runtime selections, or the relevant exposed control) — not persisted and
    not dirty;
  - calibration in Studio (manual/auto) updates `gain_db` design default and
    measured readouts current-only, matching GalahLab authoring behavior.
- [ ] Ensure project/archive save and load preserve design defaults, migrate
      embedded lab v15->v16, and do not restore preview runtime values or
      preview file selections.
- [ ] Tests: Studio archive/main-lab save-load with defaults; preview
      RequiresPrepare and calibration do not leak into saved archive; preview
      parameter defaults update after default edits/reset; `exposed_output`
      not resettable; default reset covers nested subgraph overrides and files.
- [ ] Off-screen captures of Studio preview reset/default state in dark/light
      themes; manual interactive check of double-click reset across each custom
      control type remains recorded if not automatable.
- [ ] Docs-sync state versions, architecture, UI working notes if behavior
      changes apply to the shared kit.

Exit: Studio preview is non-destructive; double-click and reset actions land
on design defaults; saving preserves design changes only.

### Phase 4 - Cross-tool affordance polish and final verification

- [ ] Add "modified from default" indicators where useful (exposed controls,
      sidebar rows, parameter fields), using current != design default; make
      sure wired/control-driven values and readouts do not show misleading
      indicators.
- [ ] Ensure reset/authoring actions have consistent labels, tooltips, status
      categories and undo/dirty semantics in both tools; resetting does not
      mark a document dirty; setting a default does.
- [ ] Check binary/content state after all phases: `GraphState`/`GraphJson`
      remains a generic value snapshot (v13 unless a layout field is added),
      lab doc is v16, Studio project/archive versions are documented, product
      state/preset are v3, and no old format path silently reinterprets data.
- [ ] Full verification: release build and `ctest`, ASan tests for affected
      DSP/runtime paths, VST3 validator and CLAP state check on BinChicken,
      dark/light off-screen captures, and a manual interactive pass note for
      double-click/reset/default-edit gestures that cannot be automated.
- [ ] Docs-sync everything: `state-versions.md`, `architecture.md`,
      `processor-contract.md` if parameter/runtime semantics changed,
      README formats/overview, working notes, and plan checkboxes/log. Clean
      `.agent/temp/<branch>/` scratch files.

Exit: formats, docs, tests and captures are consistent; remaining manual-only
checks are explicitly listed rather than implied verified.

## Format and migration summary (planned)

| Format | Planned version | Rule |
|---|---|---|
| GalahLab document `.galahlab.json` | v16 | Design defaults only. v9-v15 load; stored parameter values become design defaults. Graph chunk/JSON remains a generic value snapshot at v13 unless implementation adds a field. |
| GalahStudio project archive | archive v1 / project v5 (unchanged) | Project metadata schema unchanged; embedded `main.galahlab.json` migrates to lab v16, dependency labs load through the same migration. |
| Graph state chunk/JSON | v13 (unchanged layout) | Still used for effective snapshots/calibration/subgraphs; runtime state persistence is a separate overlay, not a full graph snapshot. Bump only if a real schema field changes. |
| Product state `GLSP` | v3 | Runtime state only, keyed by stable node id (parameters + runtime node state). v2 migrates from embedded graph + host parameter array onto current design; v1 rejected. |
| Preset `.galahpreset` | v3 | Same runtime-state payload as product state; v2 migrates through the same helper; v1 rejected. |

Document exact field layouts and migration rejection cases in
`docs/design/state-versions.md` in Phase 1 before shipping the codec change.
Do not claim v16/v3 in README/state-versions until the phase implementing it
lands.

## Risks and edge cases to keep in mind

- **Old lab documents already contain some live write-backs** (RequiresPrepare,
  calibration, old file selections). Migration can only treat those stored
  values as defaults; it cannot recover the original pre-edit default. State
  this in migration notes.
- **Stable ids are the runtime-state key.** Duplicate/zero ids, copy/paste,
  explode, and subgraph parent overrides must stay well-defined. Missing ids
  in a saved preset fall back to defaults; renamed structure keeps matching by
  id, not index.
- **Subgraphs are composites with their own design defaults.** Parent design
  overrides (`n<inner>/...`) are defaults for the composite; parent runtime
  overrides are current state. A flat store reset must include nested values and
  not turn live child values into inherited defaults via `GetParameterDescs`.
- **Control wires and `RequiresPrepare`:** live current values of
  `RequiresPrepare` targets must survive rebuild without being written to the
  design. Reset/control passes need to run in the right order; setting a default
  on a wired target may be immediately overridden by its source — surface that
  as wired/read-only where appropriate.
- **Calibration scope differs by owner:** tool calibration is an authoring
  default edit; product calibration is runtime state. Auto-calibration
  fingerprints must be refreshed/reset with runtime state so Default/reset does
  not keep stale gains or auto-trigger unexpectedly.
- **Output/readout parameters:** never persist measured/display output values
  as design defaults or reset targets; they are recomputed live.
- **Double-click defaults already work for iPlug knob/slider-derived controls
  via `IParam::GetDefault`, but not automatically for all custom
  `galahiplug` controls.** Audit the actual element factory controls; don't
  add a separate default lookup in UI code.
- **Preset apply must not rewrite `IParam` definitions/defaults** in the
  product; only current values (`Set`) and host notification. Studio preview
  does update definitions because the design can change live.
- **No audio-thread work is added.** Runtime-state encoding, overlay
  application, reset and rebuild stay main-thread; the audio thread keeps only
  the compiled store/graph.
- **Reader/writer version policy:** newer versions stay rejected as a whole;
  add explicit migrations/tests rather than silently dropping fields. Avoid
  introducing a second default source that can drift from design documents.

## Decisions needing explicit confirmation before implementation

- Confirm the persisted shape in Phase 1: product state/preset v3 as
  runtime-state-only (archive provides design) and GalahLab document v16
  treating existing node parameters as defaults. This changes saved presets'
  ability to restore graph structure; current products are not runtime-edited
  structurally, but the user must approve the behavior/format change.
- Confirm calibration ownership: authoring tools save `gain_db` as a design
  default; product runtime calibration changes current state only.
- Confirm default-editing UX placement in GalahLab/GalahStudio (context menu
  actions vs inline fields/reset buttons) when the Phase 2/3 UI work starts;
  use existing `galahiplug` controls/theme roles and capture layouts before
  claiming UI verification.

## Progress log

| Date | Task | Result | Notes |
|---|---|---|---|
| 2027-01-02 | Plan agreed | Planned | Direction confirmed: start separating design defaults from runtime current values. Working baseline recorded; no code started. |
| 2027-01-02 | Plan handoff | Merged | Plan linked from architecture/README and merged into `Develop` with the level-calibration branch. Implementation starts on a new feature branch. |
