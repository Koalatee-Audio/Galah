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
- **`docs/working-notes/`** - working notes, gotchas and workflow details
  split by subject.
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

Lessons, gotchas, tool details and workflow notes live in
[`docs/working-notes/`](docs/working-notes/README.md), one file per subject:
build/tests, editor tools, UI capture, formats/state, product host,
galahiplug/iPlug2, assets/installer and workflow. Add new findings there
instead of growing this file.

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
- Documentation and README/plan files are updated when the change affects
  behaviour, formats, tooling, UI or project vocabulary.
- No scratch files or build artifacts are left outside the ignored folders.
- Changes remain uncommitted unless the user asked for a commit.
