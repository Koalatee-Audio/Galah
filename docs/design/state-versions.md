# State formats and migration

Every persisted format in Galah carries its own version. This file is the one
place to see the whole chain, so a change to any of them is a deliberate,
documented step instead of a silent reinterpretation.

## Policy

- A version newer than the build knows is rejected as a whole, with an error.
  A build never drops fields it does not understand.
- An older version is upgraded, in order, by an explicit migration step before
  its fields are read. It is never parsed as if it already had the current
  layout.
- Each format's version constant lives next to its codec and its round-trip /
  rejection tests live in `tests/`.

## Formats

| Format | Where | Version | Notes |
|---|---|---|---|
| Product document (`.galahlab.json`) | `libs/galahiplug/src/GraphDocument.cpp`, `kDocumentVersion` | 7 | v1: graph + positions. v2: product sections + UI spec. v3: UI theme. v4: custom theme overrides, image element `asset`, meter `parameterRight`. v5: the UI element's named `action` (button actions) and parameter-bound `footswitch`/`led` elements (no implicit host bypass parameter). v6: product-level `macros`/`calculations` removed in favour of graph logic nodes and control wires; v1-v5 load by upgrade (v5 macros/calculations are migrated into logic nodes). v7: exposed product parameters carry `displayScale` (default 1.0 for v1-v6 documents). Newer is rejected. |
| Product descriptor | `libs/galah/include/galah/Product.h`, `ProductDescriptor::kVersion` | 3 | Versioned JSON (`SaveProductJson`/`LoadProductJson`); the product document embeds the sections. v2 drops the separate macro/calculation lists (logic lives in the graph). v3 adds the exposed parameter `displayScale`; v2 descriptors load with `displayScale` 1.0; v1 descriptors (pre-graph product logic) remain rejected; newer is rejected. |
| Graph state chunk | `libs/galah/include/galah/GraphState.h`, `kGraphStateVersion` | 7 | Magic `GLSG`. v7 adds `NodeDesc::subgraphPath` for subgraph/component lab references; v6 added the typed inline `NodeDesc::exposure` configuration for explicit `exposed_value`/`exposed_output` nodes. Older chunks are rejected as a whole. |
| Product state blob | `libs/galahhost/include/galahhost/ProductState.h`, `kProductStateVersion` | 2 | Magic `GLSP`: graph state chunk plus every host parameter value in host order (exposed parameters). Used by host state save/restore. v2 belongs to the split formats (v7 graph chunk); pre-split v1 blobs are rejected. |
| Preset file (`.galahpreset`) | `libs/galahhost/include/galahhost/ProductPresets.h`, `kPresetFileVersion` | 2 | JSON: `version`, `name`, `graph` (graph JSON), `parameters` (host order). User presets live in `%APPDATA%\Koalatee Audio\<Product>\presets` on Windows (`~/Library/Application Support/...` on macOS, `$XDG_CONFIG_HOME` or `~/.config/...` elsewhere). v2 belongs to the split formats; pre-split v1 files are rejected. |
| Standalone app settings | `libs/galahhost/include/galahhost/ProductSettings.h`, `kProductSettingsVersion` | 1 | JSON next to the presets folder (`<user config>/<manufacturer>/<product>/settings.json`): `version`, `inputStereo`. Not part of host state or presets. |

> **Current tree vs split in progress.** The table above describes the legacy
> single-document product formats (still used by the old BinChicken example
> and compatibility tests). The 2026-12-27 tool split below replaces them;
> GalahLab already writes `.galahlab.json` v9, GalahStudio writes
> `.galahstudio.zip` and GalahHost loads archives, while old product documents,
> descriptors, host state and presets are deliberately not migrated.

## Split formats (decided 2026-12-27; implementation in progress)

The application split changes the persisted formats:

| Format | Planned version | Notes |
|---|---|---|
| GalahLab graph document (`.galahlab.json`) | 9 (implemented) | A reusable pure graph document: graph, node positions, wires, exposed-node configuration and reusable subgraph references. It has no UI spec, theme, product metadata, resource list or product parameter sections. `exposed_value` and `exposed_output` are explicit graph node types; regular `value` nodes stay internal. v9 adds the `subgraph` node's relative lab path (`NodeDesc::subgraphPath`) and embeds graph v7; older formats are rejected (breaking compatibility accepted). |
| GalahStudio project archive (`.galahstudio.zip`) | 1 (implemented) | A zip containing a `project.galahstudio.json` (product metadata, UI spec/theme and element bindings), the main `main.galahlab.json` (v9), a `labs/` subfolder with the dependency lab files referenced by subgraph nodes by relative path, and the `resources/` folder. `.galahstudio.zip` replaces the old product document as what GalahHost embeds and runs. |
| Product descriptor | removed | There is no separately persisted product descriptor. GalahHost derives exposed parameters from the graph's `exposed_value`/`exposed_output` nodes plus the studio project, and embeds the studio archive at build time. |
| Graph state chunk (`GLSG`) | 7 (implemented) | Magic `GLSG`. v7 adds `NodeDesc::subgraphPath` for reusable subgraph/component node references; v6 added the typed inline exposure configuration. Older chunks/documents are rejected. |
| Product state blob / `.galahpreset` | 2 / 2 (implemented) | Wrappers bumped to v2 for the split formats; v1 blobs/presets are rejected. Host parameter order follows graph node order (no separate `order` field). |

The split is a deliberate exception to the "older versions are upgraded"
policy: old v7 product documents and their state/presets are not migrated.
The new formats each start with their own version and migration/rejection
rules as they are implemented.

## Product state migration path

`galah::host::LoadProductState()` checks the magic, then switches on the
version: a newer version returns `UnknownVersion`, an older version gets a
migration case that upgrades it before the graph chunk and parameter array are
read, and the current version reads directly. A change to the product state
layout bumps `kProductStateVersion` and adds a migration case for every older
supported version.

Presets carry the same graph chunk and host parameter array as the product
state, so a graph chunk migration (`GLSG` v2 -> v3 -> v4 -> v5) applies to both,
and the preset file has its own wrapper version for changes to the file itself.

The product document's v5 -> v6 upgrade also converts the old top-level
`macros` and `calculations` arrays into graph logic nodes (`value`,
`scale_offset` where the old target had a mapping, `tempo_sync`,
`unit_conversion`) and `GraphDesc::controlWires`; the graph chunk v3 -> v4
upgrade defaults external inputs to mono and adds an empty control wire list,
and v4 -> v5 drops the per-wire scale/offset fields.

The product document's v6 -> v7 and product descriptor's v2 -> v3 upgrade let
missing exposed `displayScale` default to 1.0; exposed values stay stored
unscaled and the scale is presentation metadata for canvas fields, preview
controls and host readouts.

## Platform notes

- All preset and state file I/O runs on the UI thread (the preset browser's
  save/load/delete and state restore); the audio thread only ever sees the
  compiled graph and plain parameter values.
- Linux and macOS use their native user config directories (see the table);
  only Windows has been built and run so far.
- WASM is preview-only: Emscripten's in-memory filesystem does not survive a
  reload, so user presets are not persisted in a WASM build. iPlug2's
  `WEB_API` mounts IDBFS at `/<PLUG_NAME>_data` if a wasm product ever needs
  persistence.

## DBLR v3 adapter

Dropbear Loader's v3 state is not a `GLSP` product state blob: it predates
galahhost and must not be fed to `LoadProductState()`. When Dropbear Loader
adopts galahhost, its product code (in the Dropbear Loader repository) owns an
adapter that:

1. reads the DBLR v3 chunk with its existing parser,
2. maps its graph into a `galah::GraphDesc` and serializes it with
   `galah::SaveGraphState()` (the current graph chunk version),
3. maps its parameters into the product document's host parameter order
   (exposed parameters) as `ProductState::parameters`,
4. hands the resulting `ProductState` to the runtime (`RestoreGraph` plus the
   host parameter values) or stores it as a preset.

`galahhost` only sees a current `ProductState`; it never parses legacy DBLR
chunks.
