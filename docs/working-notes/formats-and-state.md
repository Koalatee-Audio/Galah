# Formats and state

Current split formats (the full registry and migration rules live in
`docs/design/state-versions.md`):

- `.galahlab.json` v15: pure graph, node positions, optional node display
  names and exposed-node `displayOrder`, inline exposed-node/file/action
  config (no exposure/file name; display names come from `NodeDesc::name` with
  `Value`/`Output`/`File`/`Action` fallbacks), `exposed_file` file wires,
  `exposed_action` action wires and `subgraph` relative paths; graph chunk/JSON
  v13. v9-v14 lab documents load through the embedded graph upgrade; legacy
  exposure/file names copy into empty node names during migration and older
  graphs receive sequential exposed-node orders in node order.
- `.galahstudio.zip` archive v1, project JSON v5: `project.galahstudio.json`
  with metadata including `product.version`, UI spec/theme,
  `main.galahlab.json`, `labs/` dependency lab files and `resources/`.
  Project v5 is current and adds `icon_button` and the optional `icon` field;
  v4 upgrades to v5 (v4 has `tuner`, `icon_toggle` and Boolean `toggle`
  styles; `selector` removed; optional footswitch design/LED, knob centre
  fill, meter default/override fields; v3 added `file_selector`). Older
  project v1/v2/v3 drafts are rejected without migration.
- Product state and `.galahpreset` v2: the outer layout embeds graph chunk/JSON
  v13 and loads v7-v12 through the graph upgrade (older graphs get node names
  from legacy exposure/file names when present, otherwise empty names, and
  sequential exposed-node display orders in node order).

Other ownership rules:

- `galah_add_product()` supplies iPlug's `PLUG_VERSION_HEX` and
  `PLUG_VERSION_STR` compile definitions from `product.version`; product
  `config.h` files keep their version macros behind `#ifndef` fallbacks.
- Legacy `ProductDescriptor`, old single product documents,
  `ProductRuntime::Load`, the JSON `ProductPlugin` constructor and the legacy
  `galah_add_product()` JSON branch are removed; old formats are rejected.
- Logic blocks (`value`, `math`, `scale_offset`, `clamp`, `tempo_sync`,
  `unit_conversion`, `select`) are graph nodes connected by plain
  `GraphDesc::controlWires`; exposure is configured inline on explicit
  `exposed_value`/`exposed_output` nodes. Footswitch and LED elements bind to
  an exposed parameter through their ordinary `parameter` field; there is no
  implicit host footswitch or bypass parameter.
- Node channel layouts are derived by `Compile` from external input layouts,
  not from a per-node parameter. The host supplies the input layout at runtime
  (`ProductRuntime::Prepare/Rebuild`; the GalahLab/GalahStudio footer toggles
  are a test-only stand-in) and it is never persisted in graph state, presets
  or lab documents (`GraphEndpoint::layout` is transient). Graph JSON/chunk
  v9+ discard the layout field from older payloads.
- Node display names are the top-level `name` field on graph nodes (graph
  chunk/JSON v10+), separate from opaque node state such as loader
  `state["name"]`. Since v11/v12 they are also the exposed parameter/file/
  action display names (`ExposedNodeDisplayName`/`ExposedFileDisplayName`/
  `ExposedActionDisplayName`, fallback `Value`/`Output`/`File`/`Action`);
  `ExposureConfig`/`FileExposureConfig`/`ActionExposureConfig` carry no name.
  They are optional, non-unique display metadata: renaming never bumps
  `GraphDocument::Revision` or rebuilds DSP, and older graph versions upgrade
  with empty names or a migrated legacy exposure/file name.
- Exposed-node display order: `NodeDesc::displayOrder` (non-negative int;
  graph chunk/JSON v13+, lab documents v15+) is shared by parameter, file and
  action exposure nodes. `SortedExposedNodeIndices` sorts by `(displayOrder,
  node index)`; `DeriveExposedParameters/Files/Actions`, GalahStudio's exposed
  lists and `ProductRuntime::ParameterIds` follow it, while value paths and
  file/action slot keys stay `n<realNodeIndex>`. Older graphs upgrade with
  sequential orders over exposed nodes in node order. New exposed nodes append
  after the current maximum; pasted and exploded exposed nodes append while
  preserving their relative display order. Reordering is presentation
  metadata (`GraphDocument::MoveExposedNode` normalizes orders to 0..N-1 and
  does not bump `Revision` or rebuild DSP).
- Exposed actions: `exposed_action` nodes carry `actionExposure.id` and wire
  via `actionWires` to an action slot (`level_normalize` -> "calibrate", or a
  subgraph node -> `n<innerIndex>` for an inner `exposed_action`). Product UI
  `button`/`icon_button`/Action-footswitch `action` strings bind an exposed
  action as `exposed:<id>`; `ResolveExposedActionTarget` follows subgraph slots
  to the inner `level_normalize`, and nested calibration writes inner gains as
  parent subgraph node parameter overrides (`n<inner>/gain_db`, etc).
- Runtime-selectable NAM/IR files use explicit `exposed_file` nodes connected
  by `GraphDesc::fileWires` to a loader's `"file"` slot (`nam_loader` /
  `ir_loader`); the selected absolute path travels in the loader node's opaque
  state (`state["file"]`), not as a host parameter. `file_selector` UI elements
  bind to the exposed file id, and `ProductRuntime::SetExposedFile()` updates
  the state and requests a main-thread rebuild. An optional `state["default"]`
  fallback (used when `file` is unset) is either a filesystem path or a
  `resources/<path>` archive resource loaded from bytes; the archive resource
  keys live in the same opaque state map, so no graph/state version changes.
  Missing/malformed archive defaults surface in `Prepare()`/`Rebuild()` errors
  and leave the loader pass-through.
- Design-owned state rule: `ProductRuntime::CaptureGraph()` strips loader
  `state["default"]` and fixed `nam_model`/`ir` `model`/`ir` state before
  host state/preset capture; `state["file"]` stays. `RestoreGraph()` overlays
  design-owned keys from the current archive by node id (removing them if the
  archive no longer defines them), including for pre-change blobs/presets that
  still carry stale defaults. `ProductState` v2 and preset v2 keep the same
  layout (no version bump).
- `galah::ParameterFlags::Output` marks parameters written by a processor for
  the UI (the `meter` node's `levelL`/`levelR`); they stay in the flattened
  namespace and the store but are never registered as host parameters
  (`ProductParameters.h`, `ProductPlugin::HostIndex`, `ProductRuntime`).
- `UiSpec.h`/`UiSpec.cpp` are compiled headlessly into `galah_tests`, so they
  must never reference iPlug2 types (colors are stored as plain `UiColor`).
- `.galahstudio.zip` must be store-only: `StudioProject::SaveArchive()` writes
  it, or a script can write entries with Python `zipfile.ZIP_STORED`. .NET
  `ZipArchive` with `CompressionLevel.NoCompression` still writes deflate
  entries, which `StudioProject` rejects ("unsupported compression") and the
  host then shows as an empty product UI.
- Scratch archive for UI/host checks: the format is fully defined by
  `StudioProject.cpp` and `GraphDocument.cpp`. `project.galahstudio.json` has
  `version` (currently 5), `main: "main.galahlab.json"`, `product` metadata
  (`name`, `manufacturer`, `uniqueId`, `version`, `formats`), and `ui` (the
  `SaveUiJson` shape: `width`, `height`, `theme`, optional `meter` defaults,
  `elements` with `id`/`type`/`bounds`/`parameter`/`parameterRight`/`asset`/
  `action`/`text`/`style` and optional `design`/`centerFill`/`led`/`onIcon`/
  `offIcon`/`icon`/`meter`). `main.galahlab.json` is the GalahLab document v15
  (`GraphDocument::SaveGraphDocumentJson`). For a throwaway verification
  archive, either use `StudioProject` from a test/helper or copy an existing
  archive and edit those JSON entries, then validate with
  `StudioProject::LoadArchive`; keep it under `.agent/temp/<branch>/` and
  clean it up. `UiSpec`/`GraphDocument` codecs are the source of truth for
  exact field validation.
