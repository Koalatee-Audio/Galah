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
  GalahStudio project v1/v2/v3 drafts are likewise rejected without migration
  (the current project version is v5; v4 upgrades explicitly to v5).
- **Vocabulary additions and removals do not bump these formats.** New
  processor type ids, new parameter ids and optional append-only ports (for
  example the optional `Mod` input added to `svf` in the pedal-vocabulary
  work) keep the current graph chunk v13 / graph JSON v13 / GalahLab document
  v15. Phase 1 added `stereo_split`, `stereo_merge`, `pan`, `lfo`,
  `envelope_follower`, `vca` and `mod_delay` together with `svf`'s optional
  `Mod` input and `mod_depth` parameter the same way. Phase 2's `is_mono`,
  `is_stereo`, `oscillator`, `bitcrusher`, `pitch_detector` and `pitch_shift` nodes and the appended
  `waveshaper` `Diode`/`Tube`/`Rectify` modes plus the appended `echo`
  `damping` and `reverb` `decay`/`damping`/`pre_delay`/`low_cut` parameters
  follow the same append-only rule. Phase 2's control additions (`compare`,
  `threshold`, `logic`, `lookup`, `remap`, `slew`, `latch`, `edge`,
  `sample_hold`, `clock`, `counter`, `random`), the appended `math`
  operations, `tempo_sync` divisions/multiplier/`bpm`, `unit_conversion`
  units, and the appended `envelope_follower` `level`, `compressor`
  `gain_reduction` and `noise_gate` `gain` output parameters are also
  append-only (existing indices and stored parameter ids are unchanged). The
  calibration node types `level_probe` and `level_normalize` and their
  parameters/output parameters are likewise append-only vocabulary that keeps
  the current graph chunk/JSON and lab document versions. The Phase 1 stereo
  behavior of `nam_model`/`nam_loader`/`ir`/`ir_loader` also changes no stored
  fields: those nodes continue to decode unchanged and follow the host-supplied
  input layout at compile time (`ir`/`ir_loader` widen their output for a
  stereo IR file through `OutputLayoutForInput`). The schema does not change;
  an older build rejects a wire to an unknown port with `InvalidPort` and an
  unknown type at compile time. Removing a type id (`ir_stereo`/
  `StereoIrProcessor`) likewise leaves decoded documents loadable and rejects
  them at compile time as an unknown type. Changing an existing serialized
  field's meaning or chunk layout still bumps the affected version with an
  explicit migration or rejection.
- **Approved pre-release revision (2026-12-29, applied 2026-12-30):** project
  JSON v4 was revised in place by the UI kit follow-up (removing `selector`,
  adding `icon_toggle`, Boolean `toggle` styles and optional v4 fields for
  footswitch design/LED, knob centre fill, icon toggles and meter
  defaults/overrides). The next schema change now bumps normally: project v5
  adds `icon_button` and the optional `icon` field, and v4 upgrades explicitly
  to v5. Older v1-v3 project drafts remain rejected without migration.

## Formats

| Format | Where | Version | Notes |
|---|---|---|---|
| GalahLab graph document (`.galahlab.json`) | `libs/galahiplug/src/GraphDocument.cpp`, `kGraphDocumentVersion` | 15 | A reusable pure graph document: graph, node positions, wires, inline exposed-node/file/action configuration, reusable subgraph references and optional per-node display names. It has no UI spec, theme, product metadata, resource list or product parameter sections. `exposed_value`, `exposed_output`, `exposed_file` and `exposed_action` are explicit graph node types; regular `value` nodes stay internal. v15 embeds graph v13 (adds exposed-node `NodeDesc::displayOrder`; v7-v12 graphs migrate with sequential exposed orders in node order); v9-v14 documents load through the embedded graph upgrade (legacy exposure/file names copy into empty node names; nodes with no name and no legacy name stay unnamed). Older formats (including the pre-split v7 product document) are rejected. |
| GalahStudio project archive (`.galahstudio.zip`) | `libs/galahiplug/include/galahiplug/StudioProject.h`, `kProjectVersion` / `kArchiveVersion` | 5 / 1 | A store-only zip containing `project.galahstudio.json` (product metadata including semantic `product.version`, UI spec/theme and element bindings), `main.galahlab.json` (v15; v9-v14 load through the embedded graph upgrade), a `labs/` subfolder with dependency lab files referenced by subgraph nodes by relative path, and the `resources/` folder. Project v5 is the current split-format project: it adds `icon_button` elements and the optional `icon` field over v4 (which has `tuner`, `icon_toggle` and Boolean `toggle` styles Pill/Checkbox/Icon, removes `selector`, and adds knob/slider/label/footswitch/meter style sets, action-bound footswitch, optional `design`/`led`/`centerFill`/`onIcon`/`offIcon` element fields and product `meter` defaults/per-element overrides). Project v4 upgrades explicitly to v5; older v1/v2/v3 drafts are rejected without migration. GalahHost embeds and runs this archive, and `galah_add_product()` derives iPlug's `PLUG_VERSION_HEX`/`PLUG_VERSION_STR` from `product.version`. |
| Graph state chunk (`GLSG`) | `libs/galah/include/galah/GraphState.h`, `kGraphStateVersion` | 13 | Magic `GLSG`. v13 adds `NodeDesc::displayOrder` (a non-negative integer written after each node's exposure fields; a negative value is rejected as invalid data). v7-v12 chunks load with sequential display orders assigned to exposed nodes in node order, preserving their previous order. v12 adds inline `NodeDesc::actionExposure` for explicit `exposed_action` nodes and `GraphDesc::actionWires` connecting them to action slots (`level_normalize` "calibrate" or a subgraph node's `n<innerIndex>` slot); v7-v11 chunks load with empty action fields. v11 removed the duplicate `ExposureConfig::name` / `FileExposureConfig::name` fields: exposed display names come from `NodeDesc::name` (with `Value`/`Output`/`File`/`Action` fallbacks), and a v7-v10 legacy exposure/file name becomes the node name only when the node has no name of its own. v10 added optional `NodeDesc::name`; v7-v9 chunks load with empty names unless a legacy exposure/file name migrates. v9 stops persisting external input channel layouts (the host supplies them at compile time; v7/v8 chunks load and discard their stored layouts). v8 added `NodeDesc::fileExposure` for explicit `exposed_file` nodes and `GraphDesc::fileWires` connecting them to loader file slots; v7 chunks load with empty file fields. v7 added `NodeDesc::subgraphPath`; v6 added inline `NodeDesc::exposure`. Pre-split chunks are rejected as a whole. |
| Product state blob | `libs/galahhost/include/galahhost/ProductState.h`, `kProductStateVersion` | 2 | Magic `GLSP`: graph state chunk plus every host parameter value in host order (exposed parameters). Used by host state save/restore. The outer layout is v2; it embeds graph chunk v13 and accepts v7-v12 through the graph upgrade. Pre-split v1 blobs are rejected. |
| Preset file (`.galahpreset`) | `libs/galahhost/include/galahhost/ProductPresets.h`, `kPresetFileVersion` | 2 | JSON: `version`, `name`, `graph` (graph JSON v13; v7-v12 load through the graph upgrade), `parameters` (host order). User presets live in `%APPDATA%\Koalatee Audio\<Product>\presets` on Windows (`~/Library/Application Support/...` on macOS, `$XDG_CONFIG_HOME` or `~/.config/...` elsewhere). The outer file layout is v2; pre-split v1 files are rejected. |
| Standalone app settings | `libs/galahhost/include/galahhost/ProductSettings.h`, `kProductSettingsVersion` | 1 | JSON next to the presets folder (`<user config>/<manufacturer>/<product>/settings.json`): `version`, `inputStereo`. Not part of host state or presets. |

Node display names (`NodeDesc::name`) are optional, non-unique display
metadata: graph chunk/JSON since v10 and lab documents since v12 round-trip
them, and v11/v13+ make them the sole display-name source for exposed
parameters/files/actions (legacy exposure/file `name` fields copy into an
empty node name during migration; a graph JSON document below v10 ignores any
stray `name` field rather than reinterpreting it). Renaming never affects
compilation, ports, parameters or DSP.

Exposed-node display order (`NodeDesc::displayOrder`) is optional shared
metadata on every node (graph chunk/JSON since v13, lab documents since v15;
omitted from JSON at its default 0 and always written in the binary chunk).
Exposed parameters, files and actions are sorted by `(displayOrder, node
index)`, so ties and legacy zero values fall back to node order; non-exposed
nodes and their `displayOrder` values are ignored. A v7-v12 graph upgrades by
assigning sequential orders to exposed nodes in node order, preserving their
previous order. The order is presentation metadata only: it never affects
compilation, paths, ports or DSP, and changing it does not bump
`GraphDocument::Revision`. Paths and slot keys (`n<nodeIndex>`) always keep
the real node index. New exposed nodes append after the current maximum; pasted
and exploded exposed nodes append while preserving their relative display
order. GalahLab's sidebar exposes this order with up/down controls.

There is no separately persisted product descriptor and no embedded resource
table: product metadata, the UI spec and resources live in the
`.galahstudio.zip` archive, and the graph-owned `exposed_value` /
`exposed_output` nodes are the only source of host parameters. Host parameter
order follows the exposed-node display order (`NodeDesc::displayOrder`, ties
broken by node index) shared by parameters, files and actions; there is no
separate `order` field on the exposure configs. Exposed nodes
inside a referenced subgraph stay internal to that subgraph; a product that
needs to expose one adds its own top-level exposed node in the main graph.

File selection is separate from host parameters: `exposed_file` nodes carry
`FileExposureConfig` inline (id, group and extension; the display name is the
node's `NodeDesc::name`, falling back to `File`) and connect through `fileWires` to a loader node's
file slot or a subgraph node's `n<innerIndex>` slot (an inner exposed_file).
The selected absolute path is stored in the loader node's opaque
state (for example `state["file"]` on `nam_loader`/`ir_loader`), so it travels
with the graph chunk/JSON in host state and presets. An optional
`state["default"]` is the fallback when `state["file"]` is unset: a plain
filesystem path or a `resources/<path>` archive resource. Both keys live in
the opaque node state map, so this convention does not change any format
version. `file_selector` UI elements bind to the exposed file id, and the
product UI browses for a file; `ProductRuntime::SetExposedFile` updates the
target state and requests a rebuild so the model/IR reloads on the main
thread.

Actions are also separate from host parameters: `exposed_action` nodes carry
`ActionExposureConfig` inline (id; display name from `NodeDesc::name`, falling
back to `Action`) and connect through `actionWires` to a node action slot. A
`level_normalize` node exposes slot `calibrate`; a subgraph node exposes inner
`exposed_action` nodes as action slots `n<innerIndex>`, so a parent
`exposed_action` can re-expose an inner calibration action. Product UI
`button`, `icon_button` and Action footswitch elements bind exposed actions as
`exposed:<exposedActionId>`; the target resolves through the subgraph chain
and calibration applies to the inner `level_normalize` node as parameter
overrides on the top-level subgraph node (`n<inner>/gain_db`, etc.). Product
state/preset restore keeps those parent overrides with the graph.

**Design-owned vs runtime node state (product state v2 and `.galahpreset`
v2, 2026-12-30):** host capture omits design-owned node state — loader
`state["default"]` and fixed `nam_model`/`ir` paths (`state["model"]` /
`state["ir"]`) — and keeps runtime user selections (`state["file"]`).
`ProductRuntime::RestoreGraph()` overlays design-owned keys from the current
archive by stable node id (erasing them when the current archive no longer
defines them), so product updates change bundled defaults while user file
selections still restore exactly. Older product state blobs and presets that
still contain design-owned keys are accepted and those values are overwritten
on restore. No version bump is needed because the chunk/JSON blob schemas and
opaque state map layout are unchanged; this is an explicit restore rule, not a
schema migration.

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
