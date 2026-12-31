# Formats and state

Current split formats (the full registry and migration rules live in
`docs/design/state-versions.md`):

- `.galahlab.json` v13: pure graph, node positions and optional node display
  names, inline exposed-node/file config (no exposure/file name; display names
  come from `NodeDesc::name` with `Value`/`Output`/`File` fallbacks),
  `exposed_file` file wires and `subgraph` relative paths; graph chunk/JSON
  v11. v9-v12 lab documents load through the embedded graph upgrade; legacy
  exposure/file names copy into empty node names during migration.
- `.galahstudio.zip` archive v1, project JSON v4: `project.galahstudio.json`
  with metadata including `product.version`, UI spec/theme,
  `main.galahlab.json`, `labs/` dependency lab files and `resources/`.
  Project v4 is the current split-format project, revised in place (`tuner`,
  `icon_toggle` and Boolean `toggle` styles; `selector` removed; optional
  footswitch design/LED, knob centre fill, icon id and meter default/override
  fields; v3 added `file_selector`); older project v1/v2/v3 drafts are
  rejected without migration.
- Product state and `.galahpreset` v2: the outer layout embeds graph chunk/JSON
  v11 and loads v7-v10 through the graph upgrade (older graphs get node names
  from legacy exposure/file names when present, otherwise empty names).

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
  `state["name"]`. Since v11 they are also the exposed parameter/file display
  names (`ExposedNodeDisplayName`/`ExposedFileDisplayName`, fallback
  `Value`/`Output`/`File`); `ExposureConfig`/`FileExposureConfig` carry no
  name. They are optional, non-unique display metadata: renaming never bumps
  `GraphDocument::Revision` or rebuilds DSP, and older graph versions upgrade
  with empty names or a migrated legacy exposure/file name.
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
  `version` (currently 4), `main: "main.galahlab.json"`, `product` metadata
  (`name`, `manufacturer`, `uniqueId`, `version`, `formats`), and `ui` (the
  `SaveUiJson` shape: `width`, `height`, `theme`, optional `meter` defaults,
  `elements` with `id`/`type`/`bounds`/`parameter`/`parameterRight`/`asset`/
  `action`/`text`/`style` and optional `design`/`centerFill`/`led`/`onIcon`/
  `offIcon`/`meter`). `main.galahlab.json` is the GalahLab document v13
  (`GraphDocument::SaveGraphDocumentJson`). For a throwaway verification
  archive, either use `StudioProject` from a test/helper or copy an existing
  archive and edit those JSON entries, then validate with
  `StudioProject::LoadArchive`; keep it under `.agent/temp/<branch>/` and
  clean it up. `UiSpec`/`GraphDocument` codecs are the source of truth for
  exact field validation.
