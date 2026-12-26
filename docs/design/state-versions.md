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
| Graph state chunk | `libs/galah/include/galah/GraphState.h`, `kGraphStateVersion` | 5 | Magic `GLSG`. v2 (no enabled flag) loads with nodes enabled; v3 adds `NodeDesc::enabled`; v4 adds external input layouts and `GraphDesc::controlWires`; v5 makes control wires plain values (no per-wire scale/offset; mapping is an explicit `scale_offset`/`math` node). v2/v3 default inputs to mono; v1 is rejected (pre-blank-slate format). |
| Product state blob | `libs/galahhost/include/galahhost/ProductState.h`, `kProductStateVersion` | 1 | Magic `GLSP`: graph state chunk plus every host parameter value in host order (exposed parameters). Used by host state save/restore. |
| Preset file (`.galahpreset`) | `libs/galahhost/include/galahhost/ProductPresets.h`, `kPresetFileVersion` | 1 | JSON: `version`, `name`, `graph` (graph JSON), `parameters` (host order). User presets live in `%APPDATA%\Koalatee Audio\<Product>\presets` on Windows (`~/Library/Application Support/...` on macOS, `$XDG_CONFIG_HOME` or `~/.config/...` elsewhere). |
| Standalone app settings | `libs/galahhost/include/galahhost/ProductSettings.h`, `kProductSettingsVersion` | 1 | JSON next to the presets folder (`<user config>/<manufacturer>/<product>/settings.json`): `version`, `inputStereo`. Not part of host state or presets. |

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
