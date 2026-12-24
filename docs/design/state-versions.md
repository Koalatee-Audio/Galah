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
| Product document (`.galahlab.json`) | `libs/galahiplug/src/GraphDocument.cpp`, `kDocumentVersion` | 4 | v1: graph + positions. v2: product sections + UI spec. v3: UI theme. v4: custom theme overrides, image element `asset`, meter `parameterRight`. v1-v3 load by upgrade; newer is rejected. |
| Product descriptor | `libs/galah/include/galah/Product.h`, `ProductDescriptor::kVersion` | 1 | Versioned JSON (`SaveProductJson`/`LoadProductJson`); the product document embeds the sections. |
| Graph state chunk | `libs/galah/include/galah/GraphState.h`, `kGraphStateVersion` | 3 | Magic `GLSG`. v2 (no enabled flag) loads with nodes enabled; v3 adds `NodeDesc::enabled`. v1 is rejected (pre-blank-slate format). |
| Product state blob | `libs/galahhost/include/galahhost/ProductState.h`, `kProductStateVersion` | 1 | Magic `GLSP`: graph state chunk plus every host parameter value in host order (exposed parameters, macros, footswitch). Used by host state save/restore. |
| Preset file (`.galahpreset`) | `libs/galahhost/include/galahhost/ProductPresets.h`, `kPresetFileVersion` | 1 | JSON: `version`, `name`, `graph` (graph JSON), `parameters` (host order). User presets live in `%APPDATA%\Koalatee Audio\<Product>\presets` on Windows (`~/Library/Application Support/...` on macOS, `$XDG_CONFIG_HOME` or `~/.config/...` elsewhere). |

## Product state migration path

`galah::host::LoadProductState()` checks the magic, then switches on the
version: a newer version returns `UnknownVersion`, an older version gets a
migration case that upgrades it before the graph chunk and parameter array are
read, and the current version reads directly. A change to the product state
layout bumps `kProductStateVersion` and adds a migration case for every older
supported version.

Presets carry the same graph chunk and host parameter array as the product
state, so a graph chunk migration (`GLSG` v2 -> v3) applies to both, and the
preset file has its own wrapper version for changes to the file itself.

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
   (exposed parameters, macros, footswitch) as `ProductState::parameters`,
4. hands the resulting `ProductState` to the runtime (`RestoreGraph` plus the
   host parameter values) or stores it as a preset.

`galahhost` only sees a current `ProductState`; it never parses legacy DBLR
chunks.
