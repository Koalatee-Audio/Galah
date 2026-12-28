# Agent instructions

Galah is the shared audio platform for Koalatee Audio: a reusable sound
transformation graph plus a UI toolkit that products (Dropbear Loader first)
are built on. These rules apply to every agent and every change in this
repository: all tools (GalahLab, the planned GalahStudio and GalahHost), the
libraries, the Control Gallery and the tests share them. Workspace-specific
operational constraints live in `.agent/AGENT_INSTRUCTIONS.md`; read it before
starting.

## Precedence

1. Explicit user instruction.
2. Workspace constraints in `.agent/AGENT_INSTRUCTIONS.md`.
3. This file.

If a request conflicts with licensing, real-time audio safety or state-format
rules, stop and ask instead of guessing.

## Project invariants

- **Stay MIT-compatible.** Galah is released under the MIT License (see
  `LICENSE`). No code, asset, dependency or other resource may prevent
  distributing the project under MIT. Prefer MIT/BSD/Apache/zlib/OFL/public-
  domain inputs and flag any conflict before adding it.
- **Leave changes uncommitted** unless the user explicitly asks for a commit.
- **Keep the audio thread real-time-safe:** no allocation, locks, file I/O,
  logging or blocking calls while processing audio.
- **Respect the dependency direction:** `galah` (DSP/graph) depends on nothing
  local; `galahiplug` may depend on `galah` and iPlug2; products depend on Galah,
  never the other way around.
- **`galah` stays headless.** No iPlug2, IGraphics, UI headers or product code
  in the DSP library.
- **Do not modify third-party code** (once vendored under `external/`) unless
  the user asks.
- **Never change a state format silently.** Version it and document it: any
  schema change bumps its version, even an optional field. Loaders upgrade
  older versions and reject newer ones, and the bump is recorded in the plan.

## Architecture map

- **`libs/galah`** - platform core: transformation/processor contract, ports
  and channel layouts, wires and mixers, graph compilation, latency
  compensation and graph state. Headless and unit-testable.
- **`libs/galahiplug`** - reusable iPlug2 controls and transformation views.
  Depends on `galah`; never the reverse. It also owns the pure graph document
  (`GraphDocument.h`), the studio project archive (`StudioProject.h`,
  `UiSpec.h`) and the single element-to-control mapping
  (`UiElementFactory.h`).
- **`libs/galahhost`** - the generic product wrapper: it owns everything a
  product shares - host parameter registration, the product runtime graph,
  the versioned product state and the rebuild loop. `galah::host::ProductPlugin`
  is the base a product derives from; a product supplies its embedded studio
  archive, its skin and its `config.h`, not the plumbing.
- **`docs/plans/`** - long-lived plans.
- **`src/`** - tools: whole applications built on the platform (`GalahLab`
  pure graph editor and `GalahStudio` product UI editor).
- **`tests/`** - first-party tests for the libraries.

Product-specific code (pedal skins, product-specific preset data, the
Dropbear Loader shell) stays in the product repository; the generic product
chrome and preset browser live in `galahhost`/`galahiplug`.

### Tool split (decided 2026-12-27, implemented)

The single-document product builder is split into three parts: GalahLab,
GalahStudio and GalahHost. The exposure schema, pure lab document, subgraph
node, studio archive, host loading, legacy cleanup and BinChicken conversion
are implemented. See `docs/design/state-versions.md` for the formats and
`docs/plans/galah-platform.md` for the remaining phase work.

- **GalahLab** edits a reusable pure graph document saved as
  `.galahlab.json`: graph, node positions, wires and inline exposure
  configuration. It owns no UI spec, theme, product metadata or resources.
  Graphs can be reused by other lab files through a subgraph/component node
  that references another `.galahlab.json` by relative path; only the current
  file is editable, and a referenced component can be exploded/flattened in
  place. A subgraph node shows only the referenced lab's exposed nodes as
  bindable rows (regular inner parameters stay internal; explode to edit them
  or copy them into the working graph).
- **GalahStudio** edits the product layer on top of a lab file: product
  metadata, UI spec/theme and element bindings. It saves a
  `.galahstudio.zip` containing `project.galahstudio.json`, the main
  `.galahlab.json`, a `labs/` folder of dependency lab files and the
  `resources/` folder.
- **GalahHost** embeds and hosts a `.galahstudio.zip` to produce a finished
  app/plugin. It derives exposed parameters from the graph's explicit
  `exposed_value` and `exposed_output` nodes plus the studio project; there is
  no separately persisted product descriptor.
- **Graph-owned exposure:** `NodeDesc` carries a typed exposure configuration
  block. `exposed_value` and `exposed_output` are explicit node types added in
  GalahLab and configured inline on the node; plain `value` nodes stay internal
  and unexposed. Deleting an exposed node removes the exposure, and the
  Parameters tab is removed. Meter/output element binding to an exposed output
  is a GalahStudio UI responsibility.
- **Deliberate break:** old v7 product documents, product descriptors, host
  state and presets are not migrated (state/preset wrappers are v2). There is
  no separately persisted descriptor. Exposed nodes inside a referenced
  subgraph stay internal to it; the main graph must add its own top-level
  exposed nodes to expose something to the product. Host parameter order
  follows graph node order (no separate `order` field).

## Design rules

- One responsibility per file; headers are self-contained and include their
  direct dependencies.
- **Compose, don't combine.** A pedal or product is a graph of small
  processors. One node does one job (shape, filter, gain, delay) and a
  variation is a parameter of that node (`Svf`'s mode), not a new type. Add a
  combined node only when splitting would duplicate work the graph cannot
  share (oversampling around a nonlinearity, a model plus its cab).
- **Composites are processors too.** A composite (a band splitter, a pedal,
  a product) implements the same `Processor` contract and is used like any
  other node - the graph does not special-case it. Internally it is a graph
  of nodes, and that inner graph stays available: the lab should offer a way
  to explode a composite into its components so a chain is edited instead of
  rebuilt by hand.
- Prefer small named functions and explicit ownership.
- A transformation declares its ports and latency; the graph owns the buffers
  and the routing.
- Description (UI thread) and runtime (audio thread) graphs are separate;
  edits move one way through a handoff.
- Geometry and drawing live in `galahiplug`, never in `galah`.
- Icons come from the icon fonts (`galahiplug/Icons.h`); never hand-draw an
  icon from lines and rects.
- Controls are theme-driven: a `galahiplug` control takes a `Theme` (or a
  style built from one); no hard-coded palette values.
- **One UI mapping.** The lab preview and `galahhost` render a product
  document through `galahiplug::AttachUiElements`
  (`libs/galahiplug/include/galahiplug/UiElementFactory.h`); never add an
  element type to one of them only. Element order in a `UiSpec` is draw order
  (first element is the background); `style` is a named per-type preset
  (`UiStyleName`). A new `UiSpec` defaults to a 960x640 canvas, and newly added
  elements take `DefaultUiElementSize(type)`; every element must have a
  positive size.
- **Document-driven skin.** A product's `ui.theme` (mode dark/light/custom,
  fonts, palette, type scale) is its only skin source; both the lab preview and
  `galahhost::ProductPlugin` apply it through `galah::iplug::ApplyUiTheme`.
- **Keep the node info current.** Every processor type's description and every
  parameter's description feeds the editor's info panel and is aimed at
  people who may not know audio terms. When you add, rename or change a
  processor or a parameter, update its description in the same change (and
  name stepped values with `valueLabels` instead of leaving bare numbers).
- Keep the control gallery current: `examples/ControlGallery` is the visual
  reference for the `galahiplug` kit, one row per component with its class
  name, its parameter description and a live example. A change that adds,
  removes or restyles a UI component updates the gallery in the same change
  set. After a theme or style change, rebuild and look at it: layout that
  clips text is a bug, so derive row sizes from the controls' preferred size
  instead of hard-coding them.

## Code style

- C++20, standard library, value semantics, RAII.
- Match the surrounding style: 2-space indentation, `mCamelCase` members,
  `pCamelCase` pointer arguments.
- Namespaces are lowercase: `galah::`, `galah::iplug::`.
- Qualify iPlug types (`iplug::`, `igraphics::`) in headers.
- iPlug rect helpers use outer padding: `IRECT::GetPadded` expands with
  positive values (use negative to inset), and `IRECT::Empty()` is only true
  for an all-zero rect - check the size explicitly after translating.
- Do not mix reformatting with behaviour changes.

## Working notes

- Build one target at a time (`cmake --build --preset release --target
  GalahLab-app`). The first build of an iPlug2 target compiles the framework
  and can take many minutes: start it in the background instead of blocking.
  Targets: `GalahLab-app`, `GalahStudio-app`, `BinChicken-app`,
  `BinChicken-vst3`, `BinChicken-clap`, `ControlGallery-app`, `galah_tests`;
  executables land in `build/out/`. Presets: `windows-x64`, `release`, `debug`,
  `asan`, `wasm`.
- Never run two MSBuild/`cmake --build` invocations against the same build
  tree at once: `BinChicken-vst3` and `BinChicken-clap` (and other formats)
  share the same intermediate `.lib`/`.exp` and one fails with `LNK1104`.
  Run targets sequentially, or one full `cmake --build --preset release`.
- Never deploy local builds into the user's plugin library: `IPLUG_DEPLOY_PLUGINS`
  stays OFF so plugins remain in `build/out/`, and the host is pointed at that
  folder for development. Only a deliberate release installs into the common
  VST3/CLAP folders.
- The unit tests use the first-party harness in `tests/test_harness.h`
  (`CHECK`, `CHECK_EQ`, `CHECK_NEAR`): a new test file goes into
  `tests/CMakeLists.txt` and its `Run*Checks` into `tests/test_main.cpp`.
- `galah_tests` links only `Galah::galah`. To test product-side code, compile
  the specific sources into the test target (see the `if(TARGET galahhost)`
  block in `tests/CMakeLists.txt`): `GraphDocument`, `UiSpec`,
  `ProductRuntime`, `ProductPresets`, `ProductState` and `StandardRegistry`
  are headless and need no iPlug2.
- `galahiplug` is an INTERFACE library: iPlug2 sources compile inside each
  consuming plugin target, so a change there is verified by building the app.
- UI changes are verified by launching the app off-screen and capturing its
  window with `scripts/capture-window.ps1` (Windows). This is safe in Den mode
  because it only starts the app in the background. GalahLab startup hook:
  `GALAH_LAB_DOCUMENT` (open a pure `.galahlab.json` graph). GalahStudio
  startup hooks: `GALAH_STUDIO_ARCHIVE` (open a `.galahstudio.zip`),
  `GALAH_STUDIO_LAB` (import a main `.galahlab.json` plus its `resources/`
  folder), `GALAH_STUDIO_NEW_PROJECT` (open the new-project modal;
  `GALAH_STUDIO_NEW_PROJECT_LAB` preloads a lab path), `GALAH_STUDIO_LAYOUT`
  (start in box-drag mode), `GALAH_STUDIO_LIVE` (start in the interactive live
  preview), `GALAH_STUDIO_ADD_ELEMENT` (open the add-element modal) and
  `GALAH_STUDIO_THEME` (open the theme editor).
  Synthetic mouse/keyboard input is only allowed in Roam mode; put scratch
  driver scripts under `.agent/temp/<branch>/`.
- GalahLab is the pure graph editor (`.galahlab.json`); exposed parameters are
  explicit `exposed_value`/`exposed_output` nodes configured inline on the
  canvas. GalahStudio is one unified designer view:
  the left block has product metadata, the UI element list with add/edit/
  duplicate/delete/order actions, and canvas size/tempo/theme/layout controls;
  the main area is the preview canvas (layout box editing is the default and
  LIVE toggles the interactive preview). Add/edit open a modal built on
  `ModalPopupControl` with a `ListControl` of element types on the left and the
  selected element's properties on the right, with CREATE/CANCEL or
  UPDATE/CANCEL actions; delete uses the confirmation modal. Clicking a modal
  backdrop dismisses the modal. Undo/redo uses 100-entry snapshot histories
  (`Ctrl+Z` / `Ctrl+Shift+Z` and header buttons).
- Current split formats (see `docs/design/state-versions.md`):
  `.galahlab.json` v11 (pure graph, positions, inline exposed-node config,
  `exposed_file` file wires and `subgraph` relative paths; graph chunk/JSON
  v9); `.galahstudio.zip` archive v1, project JSON v2
  (`project.galahstudio.json` with metadata including `product.version`, UI
  spec/theme, `main.galahlab.json`, `labs/` dependency lab files and
  `resources/`); product state and `.galahpreset` v2 (outer layout embeds graph
  v9 and loads v7/v8 through the graph upgrade).
  `galah_add_product()` supplies iPlug's `PLUG_VERSION_HEX` and
  `PLUG_VERSION_STR` compile definitions from `product.version`; product
  `config.h` files keep their version macros behind `#ifndef` fallbacks.
  Legacy `ProductDescriptor`, old single product documents,
  `ProductRuntime::Load`, the JSON `ProductPlugin` constructor and legacy
  `galah_add_product()` JSON branch are removed; old formats are rejected.
  Logic blocks (value, math, scale_offset, clamp, tempo_sync, unit_conversion,
  select) are graph nodes connected by plain `GraphDesc::controlWires`;
  exposure is configured inline on explicit `exposed_value`/`exposed_output`
  nodes. Footswitch and LED elements bind to an exposed parameter through
  their ordinary `parameter` field; there is no implicit host footswitch or
  bypass parameter. Node channel layouts are derived by `Compile` from external
  input layouts, not from a per-node parameter. The host supplies the input
  layout at runtime (`ProductRuntime::Prepare/Rebuild`; GalahLab's footer
  toggle is a test-only stand-in) and it is never persisted in graph state,
  presets or lab documents (`GraphEndpoint::layout` is transient).
  `UiSpec.h`/`UiSpec.cpp` are compiled headlessly into `galah_tests`, so they
  must never reference iPlug2 types (colors are stored as plain `UiColor`).
- `galah::ParameterFlags::Output` marks parameters written by a processor for
  the UI (the `meter` node's `levelL`/`levelR`); they stay in the flattened
  namespace and the store but are never registered as host parameters
  (`ProductParameters.h`, `ProductPlugin::HostIndex`, `ProductRuntime`).
- iPlug2 gotcha: in a CLAP build the unqualified name `Plugin` resolves to
  `clap::helpers::Plugin`'s injected class name, not the `iplug::Plugin` alias,
  so a product must write `iplug::Plugin` in its constructor initializer and
  in qualified base calls (`iplug::Plugin::OnRestoreState()`).
- Assets: the `.galahstudio.zip` archive carries them under `resources/`
  (GalahStudio imports the `resources/` folder next to an imported lab file).
  `galah_add_product()` (`libs/galahhost/cmake/Galahhost.cmake`) embeds the
  whole archive as `kProductArchiveData`/`kProductArchiveSize`; the wrapper
  loads archive fonts under their file stem and images by file name. Nothing
  needs to be listed in `main.rc` or deployed next to the binary. iPlug2's
  NanoVG `LoadBitmap` only decodes `.png`, `.jpg` and `.jpeg`
  (`BitmapExtSupported`), so keep image assets to those. The fixed product
  chrome draws Remix icons and the fontaudio input glyph, so product archives
  include `resources/fonts/remixicon.ttf` and `resources/fonts/fontaudio.ttf`.
  The example lab copy in `src/GalahLab/copy-example.cmake` is optional by
  design: removing
  `examples/GalahLab` must never break the build.
- iPlug2 gotcha: `IVStyle`'s default label/value text is black
  (`DEFAULT_TEXT_FGCOLOR`). A theme-driven control must build its `IVStyle`
  from the Theme (see `DialKnobControl::ThemedStyle`); otherwise its text is
  invisible in dark mode.
- iPlug2 gotcha: call `IGraphics::AttachControl()` before `SetDisabled()` on a
  control. `SetDisabled()` calls `SetDirty()`/`SetValue()`, which needs the
  control to be attached first; disabling before attaching crashes (this
  affected the document UI factory's inactive-parameter handling).
- iPlug2 gotcha: `BundleResourcePath` is only implemented for VST3 on Windows.
  A standalone app gets an empty path and must fall back to `PluginPath`.
- iPlug2 gotcha: `IControl` values are **normalized** (0..1), even for a
  parameter with a wider range. Convert with `IParam::ToNormalized` /
  `FromNormalized` before a control writes a parameter value, or every position
  past the first two clips to 1.
- iPlug2 gotcha: `IControl::OnMouseUp()` receives `mod.L == false` on Windows
  because the button is already released when the up event arrives. Do not gate
  a button's click on `mod.L` in `OnMouseUp()`; record the press in
  `OnMouseDown()` and check `mRECT.Contains(x, y)` on release, like
  `ActionButtonControl` and `IconButtonControl`. (`PresetDropdownControl` had
  this bug and was unclickable until fixed.)
- iPlug2 gotcha: in an off-screen capture with synthesized input, raise the
  window first (topmost) and keep the cursor off child controls when sending
  wheel events - controls swallow the wheel. `PrintWindow` includes the 8 px
  border and 31 px caption, so the capture image is offset from the client
  area by those; compute click points from `ClientToScreen`, not
  `GetWindowRect`. The black band around a printed capture is that unpainted
  frame, not app chrome: the client area is the
  `(8, 31, width - 16, height - 39)` sub-rect (420x620 for Bin Chicken).
- iPlug2 gotcha: every image/font a product UI references must be packaged
  under `resources/` in its `.galahstudio.zip`. A missing image fails silently
  in the product (invalid bitmap, nothing drawn) while GalahStudio still shows
  it from disk - when the product looks different from Studio, check the
  archive's `resources/` first.
- Product presets and host state: when a preset is applied from the editor,
  call `DirtyParametersFromUI()` after writing parameter values so a VST3 host
  updates its parameter view in a group edit; host-initiated restores keep
  using `OnParamReset`/`OnRestoreState` without it. Never leave test presets
  in `%APPDATA%\Koalatee Audio` after UI checks.
- Layout clipping: only `UiElementType::Image` may be dragged/resized/nudged
  outside the canvas in `UiLayoutControl`; `UiBinding::clipBounds` clips image
  drawing to the canvas (the lab preview uses its fitted frame, `galahhost`
  the editor bounds), and `UiLayoutControl::Draw` clips element boxes too.
- iPlug2 gotcha: Windows headers define `small` (and `near`/`far`) as macros,
  so never use those identifiers as struct field or variable names in headers
  compiled with iPlug2 on Windows.
- Installer: `installer/Galah.iss` (Inno Setup, per-user) packages both
  `GalahLab.exe` and `GalahStudio.exe` as selectable components plus the
  notices/licenses. `scripts/build-installer.ps1` builds the app targets and
  writes `build/installer/Galah-Setup-<version>.exe` using ISCC from Inno Setup
  7/6; the version defaults to the root `CMakeLists.txt` project version.
- Commit messages are one imperative sentence about the change ("Add ...",
  "Record ...", "Fix ..."), with no type prefixes.
- The split formats above are the current tree and are documented in
  `docs/design/state-versions.md`; `docs/plans/galah-platform.md` tracks the
  remaining phases, `docs/plans/pedal-vocabulary.md` covers the processor,
  logic and UI vocabulary for guitar/bass pedals, and `docs/plans/backlog.md`
  holds deferred work.
- Product chrome is fixed by `galahhost` over the document UI: `ProductChrome.h`
  holds the shared geometry (header with the centred preset dropdown in every
  format; standalone-only footer with the status readout, the input Mono/Stereo
  toggle and the settings button), GalahLab and GalahStudio use the same footer
  for their status readout, test-only input Mono/Stereo toggle and settings
  cog, and GalahStudio draws product placeholders with the same functions.
  Both tools reserve iPlug's 20 px corner-resizer square to the right of the
  footer controls because the resizer wins hit testing over ordinary controls.
  Products fit/scale their designed `UiSpec` canvas centered in the host or
  standalone window (the GalahStudio preview mapping): `ProductPlugin` rebuilds
  the layout on resize, scales the theme/element/chrome coordinates from
  `UiSpec.width`/`height`, and products set `PLUG_HOST_RESIZE 1`; the Windows
  standalone wrapper also adds a resizable frame. Its
  measurements come from `galahiplug::Theme::chrome` (derived from the type
  scale and padding by `Theme::ResetChrome()`); don't hard-code chrome sizes.
  User presets are `.galahpreset` JSON files under `<user config>/<manufacturer>/
  <product>/presets`; every state format and its migration path is listed in
  `docs/design/state-versions.md`.

## Verification

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
```

- Build before claiming a change works, and report exactly what was and was
  not verified.
- UI changes: build, launch the app off-screen and capture the window; a
  compile is not a verification for layout work.
- DSP changes: run the test suite (and the ASan build when it exists).
- Plugin state: `./scripts/vst3-validator.ps1 -Plugin build/out/<Product>.vst3`
  runs the VST3 SDK validator, and `clap_state_check build/out/<Product>.clap`
  (built with the tests) checks the CLAP state round-trip.
- Ask before driving the user's DAW - it may be their recording session.
  Prefer the headless validators above; a DAW check is for what they cannot
  cover.

## Plans and handoff

- Active plans go in `.agent/plans/`; long-lived plans in `docs/plans/`.
- Read the active phase's checklist in `docs/plans/` before starting, and
  update it as items land so a fresh session can pick up.
- Keep one task per change set, update checkboxes and record deviations in the
  plan.
- Mark a plan item `[x]` only when it is built, tested and (for UI) captured.
  If an interaction still needs real input (Den cannot drive the UI), leave
  `[ ]` and record exactly what was verified and what remains for a Roam/manual
  check.
- Every versioned format and its migration path is listed in
  `docs/design/state-versions.md`; update that file whenever a version
  constant, chunk layout or preset format changes.

## Definition of done

- The change builds and the tests pass (or the unverified part is reported).
- The diff is focused and follows the dependency direction above.
- No scratch files or build artifacts are left outside the ignored folders.
- Changes remain uncommitted unless the user asked for a commit.
