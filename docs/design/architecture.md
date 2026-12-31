# Architecture and current state

**Last reviewed:** 2026-12-31.
**Maintenance:** keep this document current whenever the library/tool layout,
dependency direction, host flow, registries or active work pointers change. It
describes the current shape; exact serialized versions and policies live only
in [`state-versions.md`](state-versions.md), processor behaviour only in
[`processor-contract.md`](processor-contract.md), and UI element mapping only
in [`ui-elements.md`](ui-elements.md).

## Dependency direction

```
galah (headless DSP, graph, runtime)
 ├─ galahnam (NAM/IR processors; optional node implementations)
 ├─ galahiplug (iPlug2 controls, GraphDocument, StudioProject, UiSpec, factory)
 │   └─ galahhost (ProductRuntime, ProductPlugin, state/presets/chrome)
 │       └─ products (e.g. examples/std-effects/BinChicken)
 ├─ GalahLab / GalahStudio / ControlGallery (desktop tools and gallery)
 └─ tests (headless; product/UI-document codecs compile without iPlug2)
```

- `galah` stays independent of iPlug2 and product code. Product-specific
  processors or shaders belong in products, not here.
- `galahiplug` owns all UI geometry/drawing and the single UI element mapping;
  it never depends on `galahhost` or a product.
- `galahhost` owns the generic product runtime, host parameters, versioned
  product state/presets and `ProductPlugin`; products supply an archive, skin
  and `config.h` only.
- `GalahLab`, `GalahStudio` and `ControlGallery` are tools built on
  `galah`/`galahiplug`; `GalahStudio` also uses the shared `TapTempo` helper.
- `galahnam` provides the optional NAM and IR processor nodes; products/tools
  link it where those node types are offered.

## Core graph flow

1. **Edit/document layer:** `GraphDocument` (GalahLab/Studio) stores node
   positions and display names, exposure nodes, file wires and control wires
   and serializes the pure lab document. `GraphDesc` is the compiled
   description (nodes with optional editor-only display names, parameters,
   wires, endpoints, control/file wires). `NodeDesc::name` is presentation
   metadata: renaming it does not bump `GraphDocument::Revision` or rebuild
   the DSP graph.
2. **Compile:** `Compile(desc, registry)` validates types, parameters, node
   references, ports, layouts, control/file wires and feedback cycles and
   produces an immutable `RuntimeGraph` with processors, buffers, schedule and
   PDC delay lines. The runtime keeps per-node resolved layouts, effective
   enabled state, known tails and processor load diagnostics for read-only
   queries (`RuntimeGraph::GetNode*`).
3. **Prepare/process:** `RuntimeGraph::Prepare` allocates and prepares all
   processors; `Process` runs the control layer once per block before audio,
   then processes each chunk in schedule order. `GraphHandoff` publishes a
   prepared graph from the UI thread to the audio thread lock-free.
   `GraphCalibration` (headless `galah/GraphCalibration`) runs offline
   calibration: it snapshots the current `GraphDesc`, extracts each
   `level_normalize` node's probe-to-input slice, renders the deterministic
   probe through a scratch graph built with the same registry and resolved
   layouts, and returns per-node gain/measurement/fingerprint results without
   touching the live audio graph. `galahiplug/CalibrationRunner` wraps it for
   tools: a worker thread with cancellation/supersede, UI-thread completion
   polling, fingerprint-checked stale rejection, and shared apply helpers that
   update `GraphDocument` plus the live parameter store (including nested
   normalizer gains). GalahLab exposes a per-node picker/calibrate action and
   live result readout; GalahStudio exposes a CALIBRATE action for the packaged
   lab graph and preview.
4. **Products:** `ProductRuntime` loads a `StudioProject` archive, builds the
   graph and host parameter namespace, and prepares/rebuilds it when required.
   During compile it wraps the registry with `ArchiveResources` so loader
   `state["default"]` entries naming `resources/<path>` load archived model/IR
   bytes through the `galahnam` memory loaders. Host state/presets capture only
   runtime user selections (`state["file"]`); on restore design-owned node
   state (loader defaults and fixed model/IR paths) is overlaid from the
   current archive. `ProductRuntime` also owns async level calibration
   (`StartCalibration`/`PollCalibration` over `galahiplug/CalibrationRunner`):
   manual runs apply `gain_db` and output readouts to the packaged graph and
   live store, keep direct exposed-value gain controls and display outputs in
   sync, and track per-node fingerprints; `auto_recalibrate` nodes are queued
   as dirty when Prepare/Rebuild detects a changed slice fingerprint.
   `ProductPlugin` is the generic iPlug wrapper around that runtime, chrome,
   presets and state; its built-in UI actions are `tap-tempo` and
   `normalize:<stableNodeId>`.

## Studio product and UI flow

- A product archive (`.galahstudio.zip`) contains `project.galahstudio.json`
  (metadata, theme and `UiSpec` elements), `main.galahlab.json`, optional
  `labs/` subgraphs and `resources/`. Product UI fonts/images and bundled
  loader defaults (`state["default"] = "resources/..."`) come from
  `resources/`; both `ProductRuntime` and GalahStudio's preview resolve them
  through `galahhost::RegisterArchiveResourceLoaders`. GalahLab's loader nodes
  show a bundled-default row choosing from the document's adjacent `resources/`
  folder (state `default`, resolved against that folder for local preview);
  GalahStudio imports `.nam`/`.wav` resources on lab import and has a RESOURCES
  modal to add/remove archive files and assign loader defaults.
- `UiSpec` elements are attached by `galahiplug::AttachUiElements` through
  `UiElementFactory`; the same mapping is used by GalahStudio's preview and
  `galahhost::AttachProductUi`.
- `ProductEditor` (host) and the GalahStudio preview collect attached meters
  and tuners and feed them store values on idle; meter dB settings resolve
  per-element `meter` overrides over product `UiSpec.meter` defaults over the
  built-in `meter::` values. Action buttons and Action footswitches call the
  shared `UiBinding::action`; `ProductPlugin` handles built-in actions such as
  `tap-tempo` and `normalize:<stableNodeId>` before product `OnUiAction`
  overrides.
- The standalone/tool footers, host chrome and product windows share the
  `ProductChrome` geometry and `Theme` tokens. Footer Mono/Stereo toggles and
  product icon toggles use `IconToggleControl`; `PresetMenuModal` deletion
  opens the shared `ConfirmModal` on the modal stack.

## Registries: what differs

There are three registry translation units today:

| Location | Function(s) | Used by | Contents/behaviour |
|---|---|---|---|
| `src/GalahLab/LabRegistry.cpp` | `MakeLabRegistry()`, `LabTypes()` | GalahLab palette/editor, subgraph compilation | All core processors plus NAM/IR nodes registered unconditionally; `LabTypes()` supplies palette order, category, description and file-slot metadata. |
| `src/GalahStudio/LabRegistry.cpp` | `MakeLabRegistry()`, `LabTypes()` | GalahStudio palette/editor, subgraph compilation | Currently an identical copy of the GalahLab file, built into the separate Studio target. |
| `libs/galahhost/src/StandardRegistry.cpp` | `MakeStandardRegistry()` | `ProductRuntime`/`ProductPlugin`, product/tests | Product runtime processor set. Core nodes always; NAM/IR registrations are guarded by `GALAH_HAVE_NAM`; no `LabTypes()` palette metadata. |

Functional difference: lab registries always expose the editor's full node
catalogue including NAM/IR and palette descriptions; the standard registry is
the product execution set and conditionally includes NAM/IR based on the build.
The two lab files are duplicate target-local copies, so keep them identical
when adding a type (a future cleanup can share one source). Product tests check
the standard registry entries.

## Current work/status pointers

- Platform plan (`docs/plans/galah-platform.md`): G0-G11 and G13 closed; G12
  effects-chain/pedal-board remains (unstarted, awaiting product adoption).
  The packaged NAM/IR defaults follow-up closed on 2026-12-30.
- Normalization plan (`docs/plans/level-calibration.md`): graph level
  calibration/normalization (`level_probe` + `level_normalize`, shared offline
  calibration pass). Phase 0 (node display names, graph chunk/JSON v10,
  GalahLab document v12, inline name row) is implemented and built/tested with
  layout capture; interactive rename click-to-edit and undo were verified in
  Roam. Phase 1 (calibration math engine `galah/LevelCalibration`: probe,
  meter, gain rules) is implemented and built/tested (release and ASan). Phase
  2 (`level_probe`/`level_normalize` nodes, parameter/output descriptors,
  `probe` reference validation and registrations) is implemented and
  built/tested (release and ASan). Phase 3 (slice extraction and calibration
  service `galah/GraphCalibration`, runtime layout/tail/diagnostic queries and
  tests) is implemented and built/tested (release and ASan). Phase 4 (editor
  integration in GalahLab/GalahStudio: `NodePickerField`, `CalibrationRunner`,
  per-node calibrate action, Studio CALIBRATE action, Gallery picker row) is
  implemented, built/tested and captured, with Roam interaction verified.
  Phase 5 (host integration: `ProductRuntime` async calibration/auto dirty
  queue/fingerprints, `ProductPlugin` built-in `normalize:<id>` action and
  exposed gain/readout sync) is implemented and tested (release tests, VST3
  validator, CLAP state check); Phase 6 (final sync/verification) is next.
  G12 waits until the plan is done or paused.
- Deferred work (`docs/plans/backlog.md`): buffer/specialty effects, larger
  DSP effects and deferred architecture items.
- Completed plans (pedal vocabulary Phases 0-5, the UI kit follow-up and the
  packaged NAM/IR defaults follow-up) are reflected in the design docs and
  commit history; their plan files were removed after completion.
- Exact format versions, migration rules and rejection policy:
  `docs/design/state-versions.md`.
