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
- The 2026-12-27 tool split is a deliberate exception: pre-split product
  documents, product descriptors, graph chunks, host state and presets are
  rejected, not migrated. The split formats below are the current tree.

## Formats

| Format | Where | Version | Notes |
|---|---|---|---|
| GalahLab graph document (`.galahlab.json`) | `libs/galahiplug/src/GraphDocument.cpp`, `kGraphDocumentVersion` | 9 | A reusable pure graph document: graph, node positions, wires, inline exposed-node configuration and reusable subgraph references. It has no UI spec, theme, product metadata, resource list or product parameter sections. `exposed_value` and `exposed_output` are explicit graph node types; regular `value` nodes stay internal. v9 adds the `subgraph` node's relative lab path (`NodeDesc::subgraphPath`) and embeds graph v7. Older formats (including the pre-split v7 product document) are rejected. |
| GalahStudio project archive (`.galahstudio.zip`) | `libs/galahiplug/include/galahiplug/StudioProject.h`, `kProjectVersion` / `kArchiveVersion` | 2 / 1 | A store-only zip containing `project.galahstudio.json` (product metadata including semantic `product.version`, UI spec/theme and element bindings), `main.galahlab.json` (v9), a `labs/` subfolder with dependency lab files referenced by subgraph nodes by relative path, and the `resources/` folder. Project v2 adds `product.version` (MAJOR.MINOR.PATCH); v1 project files load with the default `0.1.0`. GalahHost embeds and runs this archive, and `galah_add_product()` derives iPlug's `PLUG_VERSION_HEX`/`PLUG_VERSION_STR` from `product.version`. |
| Graph state chunk (`GLSG`) | `libs/galah/include/galah/GraphState.h`, `kGraphStateVersion` | 7 | Magic `GLSG`. v7 adds `NodeDesc::subgraphPath` for subgraph/component lab references; v6 added the typed inline `NodeDesc::exposure` configuration for explicit `exposed_value`/`exposed_output` nodes. Older chunks are rejected as a whole. |
| Product state blob | `libs/galahhost/include/galahhost/ProductState.h`, `kProductStateVersion` | 2 | Magic `GLSP`: graph state chunk plus every host parameter value in host order (exposed parameters). Used by host state save/restore. v2 belongs to the split formats (v7 graph chunk); pre-split v1 blobs are rejected. |
| Preset file (`.galahpreset`) | `libs/galahhost/include/galahhost/ProductPresets.h`, `kPresetFileVersion` | 2 | JSON: `version`, `name`, `graph` (graph JSON v7), `parameters` (host order). User presets live in `%APPDATA%\Koalatee Audio\<Product>\presets` on Windows (`~/Library/Application Support/...` on macOS, `$XDG_CONFIG_HOME` or `~/.config/...` elsewhere). v2 belongs to the split formats; pre-split v1 files are rejected. |
| Standalone app settings | `libs/galahhost/include/galahhost/ProductSettings.h`, `kProductSettingsVersion` | 1 | JSON next to the presets folder (`<user config>/<manufacturer>/<product>/settings.json`): `version`, `inputStereo`. Not part of host state or presets. |

There is no separately persisted product descriptor and no embedded resource
table: product metadata, the UI spec and resources live in the
`.galahstudio.zip` archive, and the graph-owned `exposed_value` /
`exposed_output` nodes are the only source of host parameters. Host parameter
order follows graph node order (no separate `order` field). Exposed nodes
inside a referenced subgraph stay internal to that subgraph; a product that
needs to expose one adds its own top-level exposed node in the main graph.

## Product state migration path

`galah::host::LoadProductState()` checks the magic, then switches on the
version: a newer version returns `UnknownVersion`, and the current version
reads directly. The split formats reject v1 explicitly; future layout changes
bump `kProductStateVersion` and add a migration case for every supported older
version before its fields are read.

Presets carry the same graph chunk and host parameter array as the product
state, so graph chunk migrations apply to both, and the preset file has its own
wrapper version for changes to the file itself.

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
3. maps its parameters into the product's host parameter order (exposed
   parameters) as `ProductState::parameters`,
4. hands the resulting `ProductState` to the runtime (`RestoreGraph` plus the
   host parameter values) or stores it as a preset.

`galahhost` only sees a current `ProductState`; it never parses legacy DBLR
chunks.
