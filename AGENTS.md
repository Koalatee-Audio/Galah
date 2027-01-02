# Agent instructions

Galah is the shared audio platform for Koalatee Audio: a reusable sound
transformation graph plus a UI toolkit that products (Dropbear Loader first)
are built on. These rules apply to every agent and every change in this
repository: all tools (GalahLab, GalahStudio and GalahHost), the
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
- **Git permissions follow `.agent/AGENT_INSTRUCTIONS.md`** (workspace modes
  govern commits/pushes; never commit on `develop`/`main`, and do not push
  without the permission the active mode grants).
- **Keep the audio thread real-time-safe:** no allocation, locks, file I/O,
  logging or blocking calls while processing audio.
- **Respect the dependency direction:** `galah` (DSP/graph) depends on nothing
  local; `galahiplug` may depend on `galah` and iPlug2; products depend on Galah,
  never the other way around.
- **`galah` stays headless.** No iPlug2, IGraphics, UI headers or product code
  in the DSP library.
- **Do not modify third-party code** (once vendored under `external/`) unless
  the user asks.
- **Never change a state format silently.** Version it and document it in
  `docs/design/state-versions.md`: any schema change bumps its version, even
  an optional field; loaders upgrade older versions and reject newer ones. An
  approved pre-release in-place revision is an explicit exception recorded in
  that file and its plan.

## Documentation and single sources of truth

Update these sources rather than growing this file:

- `docs/design/architecture.md` - current application/architecture state,
  library/tool layout, registries and active-plan pointers. **Keep it current
  before every commit.**
- `docs/design/processor-contract.md` - implemented processor/node/port/
  parameter contracts only. Proposals, phase plans and next steps belong in
  `docs/plans/` and `docs/plans/backlog.md`.
- `docs/design/state-versions.md` - the single source for format versions,
  schema changes, migration and rejection policy.
- `docs/design/ui-elements.md` - the `UiSpec` element/style/default-size/
  validation/factory/host/gallery lookup. Update it with every UI element or
  style change.
- `docs/plans/` - active/completed plans and `backlog.md`; keep checkboxes,
  decisions and handoff notes current.
- `docs/working-notes/` - practical gotchas, tools and workflows.
- `README.md` - user-facing overview and links; avoid duplicating mutable
  status/version details that belong in the design docs.
- `.agent/AGENT_INSTRUCTIONS.md` - workspace modes and local operating rules.

**Before every commit**, run the documentation sync checklist in
`.opencode/skills/docs-sync/SKILL.md` (also summarized in
`docs/working-notes/workflow.md`). A change is not complete until the
applicable design docs, plans, README and working notes are updated alongside
the code/tests; the skill lists the files to check for each kind of change.

## Architecture map

- **`libs/galah`** - headless DSP/graph core.
- **`libs/galahnam`** - optional NAM/IR processor nodes.
- **`libs/galahiplug`** - reusable iPlug2 controls and UI element mapping;
  owns the pure graph document, studio project archive and `UiSpec`.
- **`libs/galahhost`** - generic product runtime, host wrapper, state and
  presets.
- **`src/`** - desktop tools (`GalahLab` pure graph editor, `GalahStudio`
  product UI editor).
- **`examples/`** - Control Gallery and the BinChicken example product.
- **`tests/`** - first-party tests.
- **`docs/design/`** - architecture, processor contract, format versions and
  UI element lookup.
- **`docs/plans/`** - long-lived plans and backlog.
- **`docs/working-notes/`** - practical notes split by subject.

The detailed dependency direction, current application state, registry
differences and data flow live in `docs/design/architecture.md`. Product-
specific code (pedal skins, product presets, the Dropbear Loader shell) stays
in the product repository; generic product chrome and the preset browser live
in `galahhost`/`galahiplug`.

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
  element type to one of them only. Keep `docs/design/ui-elements.md` current
  whenever an element type, style, default size, validation rule, factory
  control or consumer changes. Element order in a `UiSpec` is draw order
  (first element is the background); `style` is a named per-type preset
  (`UiStyleName`). A new `UiSpec` defaults to a 960x640 canvas, and newly added
  elements take `DefaultUiElementSize(type)`; every element must have a
  positive size.
- **Document-driven skin.** A product's `ui.theme` (mode dark/light/custom,
  fonts, palette, type scale) is its only skin source; both the lab preview and
  `galahhost::ProductPlugin` apply it through `galah::iplug::ApplyUiTheme`.
- **Exposed-node order is shared metadata.** `NodeDesc::displayOrder` is the
  single display/order source for exposed parameters, files and actions (ties
  fall back to node index) and determines host parameter order; do not add
  separate order fields to exposure configs. Paths and slot keys stay tied to
  the real node index (`n<nodeIndex>`), newly exposed/pasted/exploded nodes
  append, and reordering is presentation metadata that never bumps
  `GraphDocument::Revision` or rebuilds DSP.
- **Derive exposure fields from parameters.** Creating or syncing an exposed
  node from a node parameter goes through the shared derivation
  (`DeriveExposureFromParameter` / `GraphDocument::AddExposedNodeForParameter`
  / `SyncExposedNodeFromParameter`) so name, id, domain (with bounded fallback),
  unit, display scale, value labels, flags and initial value come from
  `ParameterDesc` and the stored value. Do not duplicate exposure metadata or
  hand-copy those fields.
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
instead of growing this file; keep implementation/planning history out of
`AGENTS.md` and contracts. The docs-sync checklist in
`.opencode/skills/docs-sync/SKILL.md` explains which design doc to update for
each kind of change.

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
  If an interaction still needs real input that the current mode cannot
  perform, leave `[ ]` and record exactly what was verified and what remains
  for a manual/interactive pass (see `.agent/AGENT_INSTRUCTIONS.md`).
- Keep contracts contract-only: proposed/next items belong in `docs/plans/` or
  `docs/plans/backlog.md`, never in `docs/design/processor-contract.md`.
- Every versioned format and its migration path is listed in
  `docs/design/state-versions.md`; update that file whenever a version
  constant, chunk layout, UI schema shape or preset format changes.

## Definition of done

- The change builds and the tests pass (or the unverified part is reported).
- The diff is focused and follows the dependency direction above.
- Documentation is synced using `.opencode/skills/docs-sync/SKILL.md`:
  `architecture.md`, `state-versions.md`, `processor-contract.md`,
  `ui-elements.md`, active plan/backlog, README and working notes are updated
  whenever the change affects behaviour, formats, tooling, UI, architecture or
  project vocabulary.
- No scratch files or build artifacts are left outside the ignored folders.
- Git state (commit/push) follows `.agent/AGENT_INSTRUCTIONS.md` for the
  active mode.
