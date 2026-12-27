# GalahLab / GalahStudio / GalahHost split plan

**Status:** implemented (decided 2026-12-27; final verification in progress).
**Created:** 2026-12-27.
**Basis:** the 2026-12-26/27 exposed-node redesign discussion and the
2026-12-27 decision to split the single-document product builder into separate
tools.
**Rules:** root `AGENTS.md`; every format is recorded in
`docs/design/state-versions.md`.

## Handoff - how to pick this up

**Current state (2026-12-27):** the split is implemented on branch
`G13-split`: core exposure schema, pure `.galahlab.json` v9, subgraph/component
nodes, `.galahstudio.zip` v1, GalahHost archive loading, GalahLab/GalahStudio,
legacy-format cleanup and the BinChicken conversion are done. Remaining work
is final verification and close-out; work follows the active operating mode
(new conversations start in Den unless the user enables Roam).

1. Read `AGENTS.md`, `.agent/AGENT_INSTRUCTIONS.md` (if present),
   `docs/design/state-versions.md` and `docs/design/processor-contract.md`.
2. Confirm the branch and working tree (`git branch --show-current`,
   `git status`). Keep scratch files under `.agent/temp/<branch>/`.
3. Build and test the baseline before changing code:
   ```powershell
   cmake --preset windows-x64
   cmake --build --preset release
   ctest --preset release
   ```
4. Work through the checklist below in order: **core schema/exposure ->
   GalahLab pure graph + subgraph node -> GalahStudio -> GalahHost -> examples,
   docs and verification**. Keep changes reviewable; tick an item only when it
   is built, tested and (for UI) captured. Record deviations and decisions in
   this plan and update `docs/design/state-versions.md` whenever a format
   version changes.
5. Confirm the items under **Open details** with the user before locking any
   persisted schema they affect (archive field names, subgraph node schema, UI
   binding form, state/preset version).

### Where the code lives

- **Core model/formats:** `libs/galah/include/galah/Graph.h`,
  `Product.h`, `GraphState.h`; `libs/galah/src/Product.cpp`,
  `GraphState.cpp`, `GraphJson.cpp`, `Logic.cpp`; node registrations in
  `libs/galah/CMakeLists.txt`.
- **Editor, document, exposure lookup and UI binding:**
  `libs/galahiplug/include/galahiplug/GraphDocument.h`,
  `GraphCanvasControl.h`, `UiSpec.h` and their `.cpp` files;
  `UiElementFactory.h`.
- **GalahLab app:** `src/GalahLab/GalahLab.cpp`, `GalahLab.h`,
  `LabRegistry.cpp`, `copy-example.cmake`.
- **Host/runtime:** `libs/galahhost/include/galahhost/ProductPlugin.h`,
  `ProductParameters.h`, `ProductState.h`, `ProductPresets.h`;
  `libs/galahhost/src/*.cpp`, `StandardRegistry.cpp`,
  `libs/galahhost/cmake/Galahhost.cmake`.
- **Tests and example:** `tests/test_product.cpp`,
  `tests/test_product_runtime.cpp`, `tests/test_logic.cpp`,
  `tests/test_ui_spec.cpp`, `tests/CMakeLists.txt`;
  `examples/std-effects/BinChicken/BinChicken.galahlab.json`.
- **Build targets/presets:** `GalahLab-app`, `BinChicken-app`,
  `BinChicken-vst3`, `BinChicken-clap`, `ControlGallery-app`, `galah_tests`;
  presets `windows-x64`, `release`, `debug`, `asan`, `wasm` (see `AGENTS.md`).

## Goal

Split product authoring so reusable sound graphs and product UI work live in
separate applications:

1. **GalahLab** designs full products or reusable components as pure graph
   files saved as `.galahlab.json`.
2. **GalahStudio** builds the product UI on top of the exposed parameters of a
   lab file and saves a product archive as `.galahstudio.zip`.
3. **GalahHost** embeds and hosts that archive to produce a finished app or
   plugin.

GalahLab files must be reusable in other lab files. A referenced graph is
represented by a subgraph/component node that can be exploded/flattened in the
current file; only the current file is editable.

## Decisions

- **Graph-owned exposure.** The per-node exposure configuration is a typed
  block on `NodeDesc`. `exposed_value` and `exposed_output` are explicit node
  types added in GalahLab and configured inline on the node (`name`, `id`,
  `group`, range, `skew`, unit, `displayScale`, flags/kind, `valueLabels`).
  Plain `value` nodes remain internal and cannot be exposed. Deleting an
  exposed node removes the exposure; there is no separate exposed-parameter
  list and no Parameters tab.
- **Output exposure.** `exposed_output` is an explicit graph node type for
  output-only/meter/logic outputs. It is display-only (never a host
  parameter). Meter/output element binding to an exposed output is a UI
  responsibility owned by GalahStudio.
- **Exposure boundary for subgraphs.** Exposed nodes inside a referenced
  subgraph stay internal to that subgraph; they are never surfaced directly as
  product/UI parameters. If the product needs to expose something, the main
  graph must add its own top-level `exposed_value`/`exposed_output` nodes.
- **State and preset wrappers.** `GLSP` product state and `.galahpreset` files
  are bumped to v2 for the split formats; pre-split v1 files are rejected.
- **No boundary output exception.** Showing an output in a product always goes
  through an explicit `exposed_output` node. Global graph `in`/`out` boundaries
  are not directly bindable in Studio; if a product needs their levels, the
  graph adds meter nodes and exposes them with `exposed_output` nodes.
- **Host ordering.** Host parameters follow graph node order. There is no
  `order` field; old ordering and backwards compatibility are deliberately
  dropped.
- **Subgraph/component node.** A node references another `.galahlab.json` by
  relative path, derives its ports from the referenced graph's external
  inputs/outputs, and packages that dependency under `labs/` when saved into a
  Studio archive. Explode/flatten expands the referenced graph's nodes into
  the current file; only the current file is edited.
- **GalahLab document (`.galahlab.json`, v9).** Graph, node positions, wires
  and inline exposed-node configuration. No UI spec, theme, product metadata,
  resource list or product parameter sections. v7 product documents are
  rejected, not migrated.
- **GalahStudio archive (`.galahstudio.zip`, v1).** Contains:
  - `project.galahstudio.json`: product metadata, UI spec/theme and element
    bindings;
  - `main.galahlab.json`: the main lab graph file;
  - `labs/`: the dependency lab files the main graph references;
  - `resources/`: UI/font/image assets.
- **GalahHost.** Embeds the `.galahstudio.zip` at build time (through the
  product build helper) and hosts it. It derives exposed parameters from the
  graph's `exposed_value`/`exposed_output` nodes plus the studio project.
  There is no separately persisted product descriptor.
- **Breaking formats.** Old v7 product documents, v3 product descriptors, v1
  host state/presets belong to the pre-split model and are not migrated.
  Graph state chunk/JSON v7 carries the typed exposure configuration and the
  subgraph/component reference (`NodeDesc::subgraphPath`); GalahLab document
  v9. New formats version and reject as recorded in
  `docs/design/state-versions.md`.

## Implementation checklist

### Core schema and exposure

- [x] Add the typed exposure configuration block to `NodeDesc` in `Graph.h`.
- [x] Add `exposed_value` and `exposed_output` processor types (same
  control-rate value behaviour as `value`, plus exposure metadata); keep
  `value` internal; register them in the lab and standard registries.
- [x] Bump the graph state chunk to v6 with the exposure configuration codec;
  reject pre-split chunks/documents as a whole.
- [x] Update graph validation/serialization and unit tests for exposed nodes
  (`DeriveExposedParameters`, `ValidateExposedParameters`,
  `ValidateProductMetadata` added; graph JSON/state v6 tests pass).
- [x] Add the subgraph/component reference representation to the graph schema
  and codecs: `NodeDesc::subgraphPath`, graph chunk/JSON v7, GalahLab document
  v9. Subgraph nodes compile as nested `RuntimeGraph` composites with relative
  path resolution, cycle detection and nested parameter namespaces.

### GalahLab

- [x] Save/load pure `.galahlab.json` documents at v9 (graph, positions, wires,
  exposed-node configuration, subgraph references); reject old v7 product
  documents.
- [x] Remove the product UI editor, theme editor, product metadata,
  resource/product sections and the Parameters tab from GalahLab.
- [x] Add palette entries for `exposed_value` and `exposed_output`; edit their
  exposure configuration inline on the graph canvas (`GraphCanvasControl`).
- [x] Implement the subgraph/component node: relative-path reference, ports
  derived from the referenced graph's external inputs/outputs, resolution of
  dependencies, explode/flatten in the current file, useful diagnostics for
  missing/invalid referenced files. GalahLab resolves disk paths, shows dynamic
  ports and an explode action (`ExplodeSubgraph` clones inner nodes with fresh
  ids and reattaches wires/endpoints); `ValidateSubgraphs` reports missing,
  invalid and cyclic references.
- [x] Update GalahLab startup hooks/tests for pure graph documents.

### GalahStudio

- [x] Add the GalahStudio application in `src/GalahStudio`.
- [x] Open a main `.galahlab.json`, edit product metadata, UI spec/theme and
  element bindings against exposed value/output nodes, with live preview over
  the graph.
- [x] Resolve and package referenced lab files under `labs/` and UI assets
  under `resources/`: importing a main lab recursively collects and validates
  referenced lab files into the archive's `labs/` folder, and preview compile
  resolves them from the archive map.
- [x] Save/load `project.galahstudio.json` inside a `.galahstudio.zip` archive
  (`main.galahlab.json`, `labs/`, `resources/`) at archive version 1.
- [x] Keep the single `galahiplug::AttachUiElements` mapping and document-driven
  skin rules shared with GalahHost.

### GalahHost

- [x] Derive exposed host parameters and UI bindings from the graph exposed
  nodes plus the studio project; host order follows graph node order.
- [x] Remove the separate persisted product descriptor path and old
  product-document loading; reject old state/presets. Removed
  `ProductDescriptor` and its codecs, `GraphDocument` legacy document
  codecs/migrations, `ProductRuntime::Load`, the JSON `ProductPlugin`
  constructor and the legacy `galah_add_product()` JSON branch; wrappers are
  v2.
- [x] Embed the `.galahstudio.zip` in product builds at build time and load it
  from embedded data; update the product CMake helper (`galah_add_product()`
  is archive-only; Bin Chicken rebuild done).
- [x] Update `ProductRuntime`, parameter registration, plugin state/presets and
  tests for the new archive graph.

### Examples, docs and verification

- [x] Convert `examples/std-effects/BinChicken` to the split formats (pure lab
  v9 graph plus `.galahstudio.zip` v1 archive with packaged resources) and
  update its audition lab/make script and README.
- [x] Add tests for exposed-node round-trip/rejection, subgraph dependency
  handling (including binding an inner exposed node by control wire), zip
  archive packaging/loading and host parameter mapping/state.
- [x] Update `docs/design/state-versions.md`,
  `docs/design/processor-contract.md` and `AGENTS.md` for the implemented
  split formats; `product-from-graph.md` is marked superseded above it.
- [ ] Build, run `ctest --preset release`, run CLAP/VST3 validators and verify
  UI changes with off-screen captures. Full release build, tests, CLAP/VST3
  validators and captures are done; interactive canvas editing still needs a
  manual check, so this stays open.

## Open details

None right now.

## Progress log

- **2026-12-27 (core exposure schema):** `NodeDesc` now carries
  `ExposureConfig`; `exposed_value`/`exposed_output` node types are implemented
  and registered in the lab and standard registries; `ValueNode` stays
  internal; graph state chunk and graph JSON are v6 and reject pre-split
  versions; `DeriveExposedParameters`, `ValidateExposedParameters` and
  `ValidateProductMetadata` are in `galah/Product.h`. Verified with a
  `galah_core`/`galah_tests` release build and `galah_tests` (4149 checks,
  0 failures). The pre-split document/host/UI code still uses the old
  product-level list until the next implementation step.
- **2026-12-27 (headless project/archive codec):** `GraphDocument` gained pure
  `.galahlab.json` v8 save/load (graph, positions and next id only; v7 and
  older rejected) and inline exposure editing/lookup by exposed node type.
  `galahiplug::StudioProject` now owns the product layer (metadata, UI spec,
  dependency labs and resources) and saves/loads deterministic store-only
  `.galahstudio.zip` archives with project v1, `main.galahlab.json`, `labs/`
  and `resources/`; paths are validated and corrupt/unsafe archives are
  rejected without replacing the target. Verified with `galah_tests`
  (4193 checks, 0 failures, including the new `test_studio_project.cpp`).
- **2026-12-27 (host runtime on studio archives):** `ProductRuntime` now holds
  a `StudioProject`, loads `.galahstudio.zip` via `LoadArchive()`, derives
  exposed parameters from graph exposed nodes (host order = graph node order),
  validates UI against that derived view and persists direct control-wire
  RequiresPrepare changes into the document before rebuilding. `ProductPlugin`
  has an archive constructor and loads fonts/images from project resources;
  `ProductParameters` and `ProductEditor` consume the derived exposed view;
  `galah_add_product()` embeds `.galahstudio.zip` bytes as
  `kProductArchiveData`/`kProductArchiveSize` and validates project metadata at
  configure time (legacy JSON/constructor paths remain temporarily for the
  old BinChicken example). Verified with `galah_tests` (4234 checks, 0
  failures) and a `BinChicken-app` release compile.
- **2026-12-27 (inline exposure editing and GalahLab/GalahStudio split):**
  `GraphCanvasControl` draws editable inline exposure rows on
  `exposed_value`/`exposed_output` nodes (id, name, group, min, max, skew,
  unit, display scale, kind and labels) and header/field rendering uses the
  node's exposure config. GalahLab is now a pure graph editor: it saves/loads
  `.galahlab.json` v8, has no product mode, Parameters tab or UI preview, and
  only keeps the `GALAH_LAB_DOCUMENT` hook. Added `src/GalahStudio` with
  `GalahStudio-app` (standalone/WASM target): it imports a main
  `.galahlab.json` plus its `resources/` folder, edits product metadata, UI
  elements, layout/theme and bindings against graph-derived exposed nodes,
  previews over the live graph, and saves/loads `.galahstudio.zip`; the
  Parameters tab is gone (UI ELEMENTS / LAYOUT EDITOR remain). Verified with
  release builds of `GalahLab-app`/`GalahStudio-app` and `galah_tests` (4234
  checks, 0 failures), plus off-screen captures of GalahLab showing the inline
  exposure node rows and GalahStudio's UI ELEMENTS and LAYOUT EDITOR tabs.
  Interactive editing/saving through real input and the subgraph node remain
  pending.
- **2026-12-27 (unified designer view):** removed the UI ELEMENTS / LAYOUT
  EDITOR tabs from GalahStudio. The designer is now one view: left sidebar has
  metadata, the UI element list and add/duplicate/delete/reorder actions, the
  main area shows the live/layout preview canvas, and the right inspector edits
  the selected element (id, type, bindings, asset, text, style and X/Y/W/H)
  plus canvas size, tempo, theme and the LIVE/LAYOUT toggle. Add opens a
  type-picker modal (all 11 element types) and delete uses the confirmation
  modal. Verified with a release `GalahStudio-app` build and off-screen
  captures of the unified designer (live and layout modes) and the add-element
  modal.
- **2026-12-27 (element modal and layout fixes):** replaced the bespoke
  add-element button grid with an `ElementEditorModal` built on the shared
  `ModalPopupControl`: a scrollable `ListControl` of element types on the left
  and the selected type/element's properties (`TextEntryControl`,
  `MenuFieldControl`) on the right, with CREATE/CANCEL for new elements and
  UPDATE/CANCEL when editing an existing one (list edit action). The right
  inspector is gone; canvas size/tempo/theme/layout controls moved to the left
  sidebar. `ModalPopupControl` now dismisses on a backdrop click for every
  modal. Fixed modeless layout drags: `UiLayoutControl::OnSelect` no longer
  rebuilds the layout mid-gesture, and layout box mode is now the designer
  default so newly added elements are movable/scalable immediately. Verified
  with a release `GalahStudio-app` build, off-screen captures of the new modal
  and designer, a synthetic backdrop click closing the modal, and a synthetic
  drag moving the sample element by (100, 50) px. `galah_tests` remains
  4234 checks / 0 failures.
- **2026-12-27 (theme modal chrome):** `ThemeModal` now draws the standard
  `ModalPopupControl::DrawChrome` backdrop/panel instead of its old custom
  no-backdrop draw, and GalahStudio centers its 560x400 panel instead of
  anchoring it left of center. Verified with a release build and an off-screen
  capture of the centered, dimmed Theme modal.
- **2026-12-27 (live-view placeholders):** unbound/missing-parameter elements
  (knob, slider, toggle, tab, parameter button, footswitch, LED, meter) and
  images with a missing asset now render as disabled `UiPlaceholderControl`
  boxes in live view instead of disappearing; `UiBinding::parameterBound` lets
  `UiElementActive` keep missing bindings disabled in both GalahStudio and
  GalahHost. Verified with a release `GalahStudio-app` build,
  `galah_tests` (4234 checks, 0 failures), a `BinChicken-app` release compile
  and an off-screen capture of live view showing "Unbound / No parameter" and
  "Missing / Missing: missing" placeholders.
- **2026-12-27 (subgraph/component nodes):** added `NodeDesc::subgraphPath`
  and graph chunk/JSON v7 (GalahLab document v9); `galah::RegisterSubgraph`
  compiles a referenced lab as a nested `RuntimeGraph` composite with relative
  path normalization, dependency cycle detection and nested parameter paths;
  `ValidateSubgraphs` reports missing/invalid/cyclic references.
  `GraphDocument::ExplodeSubgraph` flattens a node by cloning inner nodes with
  fresh stable ids and reattaching wires/endpoints; GalahLab shows dynamic
  subgraph ports, the referenced file row and an explode action, and resolves
  disk dependencies. GalahStudio recursively collects referenced lab files
  into the archive `labs/` folder; ProductRuntime resolves packaged labs and
  reports subgraph errors. Verified with release builds of `GalahLab-app`,
  `GalahStudio-app` and `galah_tests` (4274 checks, 0 failures), plus an
  off-screen GalahLab capture of a subgraph node with derived ports, file row
  and explode affordance. Parameter/state namespace nesting follows the
  runtime's existing composite flattening (`n<subgraph>/n<inner>/<param>`).
- **2026-12-27 (legacy cleanup, BinChicken archive, subgraph bindings):**
  removed `ProductDescriptor`/old product JSON codecs, `GraphDocument` legacy
  document codecs/migrations/UI state, `ProductRuntime::Load`, the JSON
  `ProductPlugin` constructor, generated `ProductAssets`/`RESOURCES` embedding
  and the legacy `galah_add_product()` branch; product state/presets reject
  v1 (wrappers are v2). Converted BinChicken to a pure v9 lab graph with
  inline exposure nodes plus `BinChicken.galahstudio.zip` v1 carrying the UI
  project and resources; its audition lab was regenerated. GalahLab subgraph
  nodes now show only the referenced lab's exposed nodes as bindable rows
  (regular inner parameters stay hidden until explode), mapped to the
  composite parameter path `n<inner>/value`; binding is read-only in the
  parent and control wires target it directly. GalahStudio removed the
  unreachable graph-canvas mode/catalog/info modal and now uses a single undo
  history. Removed the unused `ProductPlugin::Document()` accessor and the
  compatibility `ProductParameterCount(GraphDocument)` overloads. Verified
  with release builds and `galah_tests` (4166 checks, 0 failures, including a
  control-wire-into-subgraph runtime test) plus an off-screen GalahLab capture
  showing a subgraph row bound from a top-level exposed node. Interactive
  canvas editing still needs a Roam/manual check.
- **2026-12-27 (final verification):** full `cmake --build --preset release`
  passed for all targets (GalahLab, GalahStudio, ControlGallery, BinChicken
  APP/VST3/CLAP, `galah_tests`, `clap_state_check`). `ctest --preset release`
  passed; `galah_tests` 4166 checks / 0 failures; `clap_state_check` reported
  state round-trip ok; VST3 validator passed 47 tests / 0 failed with all 9
  exposed BinChicken parameters in graph order; off-screen captures verified
  the GalahLab subgraph exposed-row binding ("Inner Mix" bound from MIX),
  GalahStudio loading `BinChicken.galahstudio.zip` in layout and live modes
  ("product ok", resources/controls rendered) and `BinChicken.exe` rendering
  its archive UI/resources with audio running. Remaining: manual/interactive
  canvas editing check.

## Risks

- Subgraph references introduce relative-path, recursion, missing-dependency
  and parameter-namespace questions.
- Zip archives need stable packaging, deduplication and safe extraction.
- Splitting the UI/product layer out of GalahLab touches tests and examples
  that currently assume a single v7 document.
- Large UI and host changes cannot be fully verified interactively in Den
  mode; plan off-screen captures and flag manual checks.

## Acceptance

- GalahLab saves and reloads a reusable `.galahlab.json` with exposed nodes
  configured inline and a referenced component; another lab file can use that
  component and explode/flatten it.
- GalahStudio opens a lab file, binds UI elements to its exposed nodes, and
  saves/reloads a `.galahstudio.zip` containing the project, main lab file,
  `labs/` and `resources/`.
- GalahHost embeds that archive into the Bin Chicken build; the app/plugin
  registers the exposed parameters in graph node order and round-trips its
  state.
