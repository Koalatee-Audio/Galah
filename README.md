# Galah

<p align="center">
  <img src="assets/galah-logo-dark-1024.png" alt="Galah logo" width="140">
</p>

Galah is Koalatee Audio's shared audio platform: a headless modular graph of
sound transformations, an iPlug2 UI toolkit, and tools for designing reusable
graphs and building products on top of them.

Product authoring is split across three parts:

1. **GalahLab** designs reusable graphs and components, saved as
   `.galahlab.json` lab files.
2. **GalahStudio** builds the product UI, metadata and theme on top of a lab
   file (collecting referenced lab files and resources), saved as a
   `.galahstudio.zip` project archive.
3. **GalahHost** embeds and hosts that archive to produce a finished app or
   plugin (standalone, VST3 or CLAP).

Exposed parameters live in the graph as explicit `exposed_value` and
`exposed_output` nodes configured inline in GalahLab, or created by
right-clicking a node parameter to derive its exposure fields from the
parameter. Exposed files use an
explicit `exposed_file` node wired to a loader's file socket (`nam_loader` /
`ir_loader`); exposed actions use an explicit `exposed_action` node wired to a
`level_normalize` node's `calibrate` action socket, including through subgraph
action slots. GalahLab's sidebar lists parameters, files and actions in one
editable display order, which is also the product/host parameter order. Graph
sections can be level-calibrated with `level_probe` and
`level_normalize` nodes (GalahLab per-node calibrate button; product UI
`button`, `icon_button` or Action footswitch bound to `exposed:<id>`), and
`level_normalize` nodes support opt-in `auto_recalibrate`. A product UI
`file_selector` element browses for the file and the selected path lives in
the loader node's state. An optional `state["default"]` may name a bundled
`resources/...` model/IR from the product archive (assigned in GalahLab or
GalahStudio's RESOURCES modal, and treated as design data rather than user
session state). Exposed nodes inside a referenced subgraph stay internal until
a parent exposed node binds or re-exposes them through a subgraph slot. Old
pre-split product documents and descriptors are not supported.

## Screenshots

### GalahLab

![GalahLab graph editor editing the BinChicken lab graph](docs/images/galahlab.png)

### GalahStudio

![GalahStudio product UI designer previewing the BinChicken product](docs/images/galahstudio.png)

## Repository layout

| Path | Purpose |
|---|---|
| `libs/galah` | Headless platform core: processors, ports, wires, mixers, latency compensation, control/file wires, graph compilation and versioned graph state |
| `libs/galahnam` | Neural Amp Modeler and impulse response processor integration, including runtime-selectable loader nodes |
| `libs/galahiplug` | Reusable iPlug2 controls, the pure graph document, the studio project archive, UI spec and the single element-to-control factory |
| `libs/galahhost` | Generic product wrapper: host parameter registration, runtime graph, product state/presets, shared chrome, fit/scale resizable UI, `ProductPlugin` and `galah_add_product()` |
| `src/GalahLab` | Pure graph editor (standalone + Wasm), including reusable subgraph/component nodes and explode |
| `src/GalahStudio` | Product UI designer (standalone + Wasm): metadata, UI elements/theme, live preview and studio archive save/load |
| `examples/ControlGallery` | Visual reference gallery for the `galahiplug` control kit |
| `examples/std-effects/BinChicken` | First Standard Line product: a pure lab graph plus a studio archive built as APP, VST3 and CLAP |
| `tests` | Headless unit tests for the libraries, graph formats, studio projects and host runtime |
| `docs/plans` | Platform, level-calibration and design-defaults plans, plus the backlog |
| `docs/design` | Architecture (`architecture.md`), state formats (`state-versions.md`), processor contract (`processor-contract.md`) and UI element lookup (`ui-elements.md`) |
| `docs/working-notes` | Subject guides for working on Galah: build/tests, tools, capture, formats, host, iPlug2 and assets |
| `installer` + `scripts` | Inno Setup script, capture/validation helpers and installer build script |

## Build and test

Prerequisites on Windows x64:

- CMake 3.21+
- Visual Studio 2022 or 2026 with the C++20 toolchain
- Git submodules (`external/iPlug2`, `external/NeuralAmpModelerCore`):
  `git submodule update --init --recursive`

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
```

`build/out/` receives the standalone tools and product builds, including
`GalahLab.exe`, `GalahStudio.exe`, `ControlGallery.exe` and `BinChicken.exe`
(plus VST3/CLAP plugin bundles). Build one target at a time when iterating,
for example:

```powershell
cmake --build --preset release --target GalahLab-app
cmake --build --preset release --target GalahStudio-app
```

For local development, `run-galahlab.bat`, `run-galahstudio.bat` and
`run-control-gallery.bat` build and launch the corresponding standalone tool.

Only Windows has been built and run so far. Tests can also be run with the
`asan` or `debug` presets; the `wasm` preset builds the web/Wasm modules.

## Formats and product builds

- **GalahLab document** (`.galahlab.json`, v15): pure graph, node positions
  and optional node display names and exposed-node display order, inline
  exposed-node/file/action config, file and action wires and relative subgraph
  references. No UI spec, theme,
  product metadata or resources. Exposed parameter/file/action labels come
  from node display names, with `Value`/`Output`/`File`/`Action` fallbacks;
  their order is set in GalahLab's sidebar and is also the host parameter
  order.
- **GalahStudio archive** (`.galahstudio.zip`, archive v1 / project v5):
  `project.galahstudio.json` (metadata including semantic `product.version`,
  UI spec/theme and element bindings including `file_selector`, `icon_toggle`,
  `icon_button`, Boolean `toggle` styles and `tuner`, plus the current control
  style sets and optional design/centre-fill/icon/meter fields),
  `main.galahlab.json`, `labs/` for referenced lab files and `resources/` for
  fonts/images. Project v5 is current; v4 upgrades to v5, older v1-v3 drafts
  are rejected.
- **Host state/presets**: `GLSP` product state v2 and `.galahpreset` v2,
  embedding graph chunk/JSON v13 (v7-v12 upgrade through the graph codecs,
  migrating legacy exposure/file names into empty node names and assigning
  exposed-node display orders); selected file
  paths travel in the graph node state and exposed actions bind product UI
  controls as `exposed:<exposedActionId>`.
- **`galah_add_product()`** embeds the studio archive in the product binary
  and derives iPlug's `PLUG_VERSION_HEX` / `PLUG_VERSION_STR` from the
  archive's `product.version`. Products link `Galah::galahhost` and derive
  from `galah::host::ProductPlugin`. Product windows fit/scale their designed
  `UiSpec` canvas centered in the host or standalone window (set
  `PLUG_HOST_RESIZE 1` in `config.h`); the standalone footer is app-only and
  the VST3/CLAP window uses the host's resizing chrome.

The full format registry and migration/rejection rules are in
[`docs/design/state-versions.md`](docs/design/state-versions.md); the
processor/node contract is in
[`docs/design/processor-contract.md`](docs/design/processor-contract.md); the
current architecture and registry responsibilities are in
[`docs/design/architecture.md`](docs/design/architecture.md); and the UI
element/style lookup is in
[`docs/design/ui-elements.md`](docs/design/ui-elements.md). The
platform plan lives in
[`docs/plans/galah-platform.md`](docs/plans/galah-platform.md), the planned
design-default/runtime-state separation in
[`docs/plans/design-defaults.md`](docs/plans/design-defaults.md), and deferred
ideas in [`docs/plans/backlog.md`](docs/plans/backlog.md). Practical build,
tooling and iPlug2 notes are collected in
[`docs/working-notes/README.md`](docs/working-notes/README.md).

## Installer (Windows)

GalahLab and GalahStudio can be packaged into one Windows installer with Inno
Setup:

```powershell
./scripts/build-installer.ps1
```

The script builds both apps, finds `ISCC.exe` (Inno Setup 7 or 6), and writes
`build/installer/Galah-Setup-<version>.exe`. The installer is per-user (no
admin prompt), offers GalahLab and GalahStudio as selectable components (both
selected by default), creates Start Menu entries and optional desktop
shortcuts, and includes the license and third-party notices. The version comes
from the root `CMakeLists.txt`; use `-Version` to override it or `-SkipBuild`
to reuse existing `build/out/` executables. The Inno script is
`installer/Galah.iss`.

## License

Galah is released under the MIT License; see [`LICENSE`](LICENSE). Bundled
third-party software and assets remain under their own licenses, listed in
[`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) with full texts in
`LICENSES/`.
