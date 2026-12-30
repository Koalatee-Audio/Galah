# Galah platform plan

**Status:** in progress (G0-G11 and G13 are implemented and closed; runtime
NAM/IR file selection, host-driven input layout and fit/scale resizable product
windows are implemented and merged; pedal-vocabulary Phases 0-5 are complete,
including the project v4 UI element/style set, tap tempo/action footswitches,
tuner wiring and recipe fixtures; the UI kit follow-up is complete (v4
controls/schema revised in place); G8 is closed with the pedal-board view deferred to G12 and Dropbear product adoption
owned by the product repository; G11 (the first product, Bin Chicken) is
closed including its final listening acceptance; packaged NAM/IR defaults
from archive resources are implemented (2026-12-30); G12 is not started).
**Created:** 2026-12-16.
**Updated:** 2026-12-30.
**Dependencies:** G0 review must settle `docs/design/processor-contract.md`
before G1. Each later phase depends on the previous one; the product phases
also depend on the Dropbear Loader checkout.
**Basis:** architecture discussion on 2026-12-16 about splitting Dropbear
Loader's DSP and UI into reusable libraries.
**Rules:** root `AGENTS.md` in this repository.

## Goal

Turn the internals of Dropbear Loader into a reusable platform:

- **`galah`** - a headless graph of sound transformations with explicit ports,
  wires, mixers, latency compensation and graph state.
- **`galahiplug`** - reusable iPlug2 controls and transformation views.
- **`galahhost`** - the generic wrapper that turns a graph document plus a UI
  skin into an app/VST3, so a pedal, a rack unit or an amp+pedal combo can ship
  as its own product. It owns the shared plumbing (host parameters, runtime
  graph, calculations, bypass, versioned state, rebuild loop); a product is
  its document, skin and `config.h`.

Dropbear Loader keeps shipping while its internals are replaced piece by piece.

## Vocabulary

- **Transformation / Processor** - a unit with N audio inputs and M audio
  outputs (mono or stereo ports), its own parameters and optional latency.
- **Wire** - a connection from one output port to one input port.
- **Mixer** - a transformation that combines several inputs into one output
  with gain/pan/EQ and an explicit channel policy (mono/stereo downmix).
- **Graph** - a directed set of transformations and wires; cycles are
  feedback loops, supported through delay-bearing nodes (G6). A graph is
  itself a transformation (composite).
- **Description / runtime** - the editable graph model on the UI thread versus
  the compiled graph used by the audio thread.

## Design principles

- **Galah leads; Dropbear follows.** The product is not the blueprint. Galah
  follows its own guidelines and the product's internals are replaced later.
- **Compose small processors.** Every DSP capability is a small `Processor`
  with a narrow port surface; bigger components (band splitter, pedal, product)
  are graphs built from them. Filter stages are one `SvfProcessor` with the
  mode as data; a band-pass is an HP -> LP composite, not a dedicated node.
- **No environment defaults.** Galah provides processors; the embedding
  project always supplies the sample rate, format and block size. Processors
  are configured explicitly before use and assert when unconfigured instead of
  falling back to 44.1/48 kHz style defaults.
- **Product renders are evidence, not an oracle.** A Dropbear render can seed
  a test or demonstrate required functionality, but it is not automatically
  the golden render; golden tests must be justified on their own terms.
- **No product chain classes.** Galah exposes a NAM model processor and an IR
  processor; the product chains them to recreate its old `NamChain`.
- **The GraphLab drives the UI toolkit.** Reusable controls are built for the
  graph editor first and extracted into `galahiplug` as they settle.
- **UI components are responsive.** Anything in `galahiplug` must scale with
  the editor bounds and reflow under a responsive layout; fixed pixel sizes
  only where the design demands them.
- **Declare parameter domains honestly.** A processor type states a finite
  range when it knows one (audible band, dB limits) and leaves it unbounded
  only when it truly does not; the embedding app may narrow a domain further
  for display or safety, but never silently widens it. This is separate from
  the no-environment-defaults rule, which is about sample rate, format and
  block size.

## Repository split

| Project | Contents | Depends on |
|---|---|---|
| `Koalatee-Audio/Galah` | `galah` (core plus the NAM nodes behind one target), `galahiplug`, later `galahhost` | NeuralAmpModelerCore (NAM only), iPlug2 (UI only) |
| `Koalatee-Audio/Dropbear-Loader` | product shell, state, presets, editor, pedals | Galah |

Rule: product code never leaks back into Galah. The DSP library stays
headless; `galahiplug` is the only place that may include iPlug2/IGraphics.

## Core contracts to settle first

1. **Port and channel model** - typed ports, mono/stereo layouts, and an
   explicit downmix/upmix policy owned by the mixer.
2. **Block processing** - fixed maximum block size, preallocated planar
   buffers owned by the graph, in-place only where the graph proves no
   aliasing, no allocation or locks on the audio thread.
3. **Latency and PDC** - every processor reports its latency; parallel paths
   are delay-compensated at the mixers. Design this in from the start.
4. **Description to runtime** - mutable graph on the UI thread, immutable
   compiled graph swapped atomically to the audio thread, lock-free command
   handoff for edits.
5. **Parameter model** - stable ids, smoothing, per-block updates, and a
   flattened parameter namespace for UI and host exposure. Parameters are
   named in the description (`{id, value}` per node) and every value is
   finite. `Compile` validates values against the type's declared domain and
   rejects an out-of-range one with a diagnostic naming the node and the
   parameter; the app may narrow the domain further, never widen it.
6. **State model** - a versioned graph chunk: node type ids, named
   parameters and wires; external input layout is supplied by the host at
   compile time and not persisted. Composite graphs nest their children's
   state. The binary chunk is canonical; a JSON codec with the same version
   serves the graph editor and debugging.
7. **Composition and recursion** - a pedal is a subgraph; a product is a
   bigger subgraph.
8. **Invalid input** - cycles that no delay can break (G6 settles the rule),
   unconnected ports and channel mismatches are rejected at compile time
   with a diagnosable error.

## Non-goals (v1)

- No control-rate/CV modulation graph.
- No plugin-host integration in `galah` (that is `galahhost`).
- No UI, drawing or geometry in `galah`.

## How to pick this up

1. Read `AGENTS.md` and `docs/design/processor-contract.md`.
2. Build the baseline:
   ```powershell
   cmake --preset windows-x64
   cmake --build --preset release
   ctest --preset release
   ```
3. Take the first unchecked phase in order. Do not start a later phase while an
   earlier one is open.
4. Keep each change set reviewable, tick the checkbox only when the phase's
   acceptance is verified, and record deviations and decisions here.

## Migration phases

- [x] **G0 - Contracts and skeleton.** Define the processor/port/graph
  interfaces, keep a green build, and review the contract before writing DSP.
  - **2026-12-16:** contract reviewed and all ten questions resolved in
    `docs/design/processor-contract.md`. Implemented `AudioBlock.h`, `Port.h`,
    `Processor.h`, `Graph.h` (description types plus `ValidateGraph`) and the
    gain/validation tests. `Compile()`/`RuntimeGraph` are G1.
- [x] **G1 - Graph runner.** DAG evaluation, buffer allocation, PDC and tests
  with trivial processors (gain, delay, mixer, splitter).
  - **2026-12-16:** `ProcessorRegistry` (type id to factory) and
    `RuntimeGraph`/`Compile` implemented. `GraphDesc` gained external
    `inputs`/`outputs` (`GraphEndpoint`) so a compiled graph is itself a
    `Processor`; `ValidateGraph` checks endpoint references and one source per
    input port. `Prepare` computes longest-path latencies, inserts PDC delay
    lines at node inputs and graph outputs, and allocates liveness-reused
    buffers; `Process` is allocation-free and chunks blocks larger than
    `maxBlockSize`. Runner tests cover gain/delay/mixer/splitter, parallel
    paths with different latencies (bit-identical to the hand-written chain),
    external-input and output alignment, buffer reuse, nested graphs, stereo,
    downmix, reset and compile diagnostics. Release and Debug builds pass.
- [x] **G2 - Wrap existing DSP.** Adapt the band splitter and the NAM/IR chain
  behind the contract; add golden tests against current renders.
  - **2026-12-16 (partial):** Vendored `NeuralAmpModelerCore` (MIT, pinned to
    the product's commit) as `external/NeuralAmpModelerCore` and added
    `Svf` (headless port of the iPlug2 filter math), `SvfProcessor` and
    `GainProcessor` as the filter/utility vocabulary. The band splitter is
    rebuilt as a composite graph of those nodes (see the design principles),
    with regression renders from the product as an initial reference, not an
    authoritative golden. NAM work lives in its own `galahnam` library:
    `NamModelProcessor` and `IrProcessor` as separate nodes, with the
    iPlug-derived header shims kept there so `galah` never references NAM or
    iPlug names. Product-derived parameter defaults and clamps were removed
    from the library; callers supply their own policy. `galahui` was renamed to
    `galahiplug` (iPlug integration, not only UI controls). Slimmable models
    and IR parity against the NAM core are covered by tests. The old
    mono-to-stereo `StereoIrProcessor` (`ir_stereo`, 1 in -> 2 out) was
    replaced in Phase 1 of the pedal-vocabulary plan by `ir`/`ir_loader`
    stereo widening (`OutputLayoutForInput`).
  - **Still open:** `IEffect` adaptation, which is product-side glue -
    `IEffect` is Dropbear code and `galah` stays headless.
  - **2026-12-17:** Closed here. The remaining `IEffect` adaptation stays with
    the product as part of its adoption step.
- [x] **G3 - Pedal building blocks.** Parameter store and flattened namespace,
  the versioned graph state chunk, chain description helper, and the primitives
  an FX chain needs, so a product can describe a pedal chain as a graph. The
  graph's own state chunk belongs to the library; the consuming application
  owns its state document and embeds the chunk. A compiled chain is already a
  `Processor` (`RuntimeGraph`), so no chain class is needed; the Dropbear
  `EffectChain` adoption happens in the product repository on top of these.
  - **2026-12-17 (partial):** Parameter model implemented: `ParameterDesc`,
    `ParameterInfo` and the graph-owned atomic `ParameterStore`;
    `Processor::GetParameterDescs`/`SetParameterValues`; the flattened
    path-based namespace (`n<nodeId>/<id>`) with get/set on `RuntimeGraph`;
    `SvfProcessor` and `GainProcessor` read the store instead of their interim
    atomics. Parameters are attached before `Prepare` because latency can
    depend on them.
  - **2026-12-17:** Graph state chunk implemented in `GraphState.h/.cpp`:
    versioned little-endian binary format with a migration hook;
    `RuntimeGraph::CaptureState` snapshots live values; `GraphDesc` is kept by
    the compiled graph.
  - **2026-12-17:** Chain helper (`MakeLinearChain`) and FX primitives
    (`MixerProcessor` with per-input gain parameters, `DownmixProcessor`
    averaging stereo to mono, `DelayProcessor` as a latency-reporting integer
    signal delay with a construction-time maximum).
  - **Still open:** further FX primitives as the product needs them.
  - **2026-12-17:** Closed. Further primitives and the lock-free graph handoff
    are follow-ups for when the product needs live edits or nested pedals.
- [x] **G4 - Band path in Galah.** Provide the processors and assembly helper a
  product needs to describe one full band path (split -> model -> post filter ->
  mix -> IR/reverb output) with the Galah vocabulary, and prove it with an
  integration test in this repository. Integration into Dropbear Loader follows
  later in the product repository, keeping the DBLR v3 state format through
  adapters.
  - **2026-12-17 (partial):** The band path is assemblable from Galah
    processors alone: `tests/test_band_path.cpp` builds split -> 3x (NAM model
    -> post filter -> gain) -> mix -> stereo IR and runs it. NAM nodes now
    accept a load before `Prepare` (activated by it), so graph factories can
    create them. Composite parameters nest into the parent namespace, and
    `GraphHandoff` swaps a prepared graph onto the audio thread lock-free.
    Parameter smoothing (`LinearSmoother`), `ParameterDesc` flags and the
    stereo gain/upmix primitives are in place; the ASan preset verifies the
    whole suite.
  - **2026-12-17:** Closed. The band path runs end to end from Galah processors;
    integration into Dropbear Loader is the product repository's step.
- [x] **G5 - Examples.** A standalone example app in `examples/` built on
  `galah` + `galahnam` (input -> NAM model -> IR -> output) with a minimal
  iPlug2 editor. Pulls iPlug2 into this repository as a real dependency.
  - **2026-12-17 (partial):** iPlug2 added as `external/iPlug2` and NAM kept as
    `external/NeuralAmpModelerCore`; both then bumped ahead of the product's
    pins: iPlug2 to `master` (`2171bc7`, still no release past
    `v1.0.0-beta`) and NAM to `v0.6.2`. Product adoption will have to move to
    the same versions. `examples/SimpleAmp` is the first example: input -> NAM
    model -> IR -> output gain, mono input fanned to all outputs, with a knob
    editor. Formats: APP, VST3 and CLAP build in this checkout; VST2 and AAX
    are skipped until their SDKs are present; AU is macOS-only. WASM builds
    with the `wasm` configure preset (Emscripten 3.1.51, the version iPlug2's
    CI pins); the example converts between iPlug's format-dependent sample
    type and galah's double, and preloads its data files into the Emscripten
    filesystem.
  - **2026-12-17:** The Wasm UI briefly needed a shim for `Browser.preloadedImages`
    (iPlug2 never defined it at the old pin). The iPlug2 bump fixed it upstream,
    so the shim was removed.
  - **2026-12-23:** Removed. The Standard Line products cover the example role
    now; its NAM/IR data files moved to `examples/assets/` (the Bin Chicken
    audition document uses them).
  - **2026-12-17:** `galahiplug` does not link iPlug2 yet: iPlug2's targets are
    configured per plugin target by `iplug_add_plugin`, not by a bare library.
    The dependency arrives with the first real controls in G7.
- [x] **G6 - Cyclic graphs (feedback).** Allow feedback loops in a graph: a
  cycle is valid only when it contains a node that breaks it at block
  boundaries (a delay), and the runner schedules the graph accordingly.
  - **2026-12-18:** Sample-accurate scheduling chosen. `Processor::
    FeedbackBreakSamples()` declares the break; the runner groups nodes by
    strongly connected component and evaluates a cyclic component sample by
    sample, with a one-sample carry on feedback edges. No PDC delay is
    inserted inside a loop and no buffer is reused inside a component.
    Tests cover a comb, a decaying three-node comb, a delay self-loop, a
    nested composite with an inner cycle, and rejected cycles (no delay or a
    zero delay). An FDN/allpass render test waits for the reverb processors.
    `docs/design/processor-contract.md` is revised for feedback.
  - Scope: the `ValidateGraph`/`Compile` rule, `RuntimeGraph` scheduling and
    buffer liveness with cycles, a way for a `Processor` to declare that it
    breaks feedback, a PDC policy inside loops, and tests (comb filter,
    allpass, FDN reverb, a cycle without a delay rejected, a nested composite
    with a cycle). A revision of `docs/design/processor-contract.md` is
    required - it still records cycles as rejected at compile time.
  - This reverses the v1 non-goal "No feedback loops" (2026-12-18).
  - Design to settle at phase start: block-quantized feedback (the delay
    costs at least one block) versus sample-accurate scheduling within a
    block; how a node declares it breaks feedback; how latency compensation
    treats a loop without shortening the feedback path.
- [x] **G7 - GalahLab.** A standalone tool for designing and prototyping
  processor graphs live: add/remove/rewire nodes, edit each node's
  parameters, and hear the result while playing. It lives in a new top-level
  `src/GalahLab` (it is a tool, not an example) and builds for standalone and
  Wasm; SimpleAmp stays the plugin example.
  - The node-graph canvas and inspector talk to `RuntimeGraph` directly
    (UI-only bindings, no host parameters), so iPlug2's fixed parameter count
    stops mattering.
  - Live edits: debounce structural changes, transfer parameter values by
    path into the rebuilt graph, and swap through `GraphHandoff`; a short
    crossfade at the swap hides the click and the dropped tail.
  - Reusable controls built for the editor go straight into `galahiplug` as
    they settle; the library gains its iPlug2 dependency here.
  - UI components must scale with the editor bounds and work in a
    responsive layout, not only at a fixed pixel size.
  - Model prerequisites: a stable numeric node id (`uint64`, small
    per-graph counter) that survives insert/remove/reorder, named node
    parameters, graph chunk v2, and a JSON codec for editor files and quick
    hand edits.
  - Acceptance: design a reverb pedal from an empty graph in the app, hear
    edits while playing, save and reload the graph, and no audio-thread
    allocation occurs.
  - **2026-12-19:** Closed as a test case: live canvas editing, boundary
    nodes, themed parameter fields, NAM/IR nodes, save/load, crossfade and the
    Wasm transport all build and run. The usability pass moved to G9.
- [x] **G8 - Extract galahiplug.** (Was G6.) Move the remaining reusable
  controls out of the product into `galahiplug`, driven by what the product
  and the GraphLab need. iPlug2's targets are configured per plugin target,
  not by a bare library, so the consuming target supplies the backend.
  - **Control gallery.** Before extracting more controls: a preview
    application that shows each `galahiplug` control in isolation, the way a
    UI framework's component gallery does, so a new control lands together
    with its demo. It lives in `examples/ControlGallery` and grows with the
    kit.
  - **2026-12-19:** `examples/ControlGallery` is in: one APP window previewing
    the theme palette and type scale, the chrome strips, parameter fields,
    dial knobs, the rounded tab switch, the modal stack and the graph canvas,
    all driven by the shared `Theme`.
  - **2026-12-19 (partial):** The graph editor stack moved from
    `src/GalahLab` into `galahiplug`: `GraphDocument` (editable graph plus
    editor state and its JSON document codec), `NodeCatalog` (now taking a
    `NodeTypeSource` list instead of the lab's own type info) and
    `GraphCanvasControl`. GalahLab keeps only its processor registry. Also
    extracted from the lab: `ThemePopupMenu`, `ApplyDarkTitleBar` and
    `ResolveDialogPath`.
  - **2026-12-19 (partial):** First Dropbear-driven control kit in
    `galahiplug`: `ModalPopupControl`/`ModalStack` (theme-colored),
    `DialKnobControl`, `OuterRoundedTabSwitchControl` and the draw/text
    helpers, adapted from Dropbear Loader's UI to the shared Theme.
  - **2026-12-19:** Button family extracted from the product:
    `ActionButtonControl`, `FlagButtonControl` and `ModeToggleControl` in
    `galahiplug/Buttons.h`, demoed in the gallery; the toggle clicks and the
    action-opened modal were verified in the running app.
  - **2026-12-19:** Gain meter extracted (`GainMeterControl` plus
    `MeterMath`'s dB mapping and clip latch), Theme-colored and animated in
    the gallery from the idle timer.
  - **2026-12-19:** Segment strip and split button extracted
    (`SegmentStripControl`, `SplitButtonControl`); the strip measures its own
    labels and takes border/label colors from the Theme, the split button
    takes its edit icon as data and toggles itself when no parameter is
    linked. Both are demoed in the gallery's Switches panel.
  - **2026-12-19:** Icon fonts extracted: the complete Remix Icon and
    Fontaudio glyph sets as constants (`IconsRemix.h`, `IconsFontaudio.h`,
    `Icons.h`), not the product's used subset. The graph canvas trash/folder
    icons and the gallery modal close button now draw from Remix Icon
    instead of hand-drawn vectors.
  - **2026-12-19:** The control gallery is a scrollable component list now:
    one row per control with its class name, a constructor/parameter summary
    and a live example side by side. The viewport scrolls by wheel and
    scrollbar and clips a partially visible row's mouse target to the visible
    area; the window grew to 1400x900 so names are not ellipsized.
  - **2026-12-19:** The pedal-board transformation view is deferred: the
    product's pedal board will be reworked around the Galah graph model
    rather than moved as-is (it is built on the product's own EffectChain
    types and effect catalog). G8 closes for now with that exception noted.
  - **2026-12-29:** Closed. The reusable controls, gallery and theme kit are
    extracted; product-specific Dropbear adoption/rebuild belongs to the
    product repository, not this library, and the pedal-board view remains
    deferred to G12.
- [x] **G9 - GalahLab usability.** Make the editor pleasant for real graph
  work now that the live-edit loop exists. The list grows as the lab is used.
  - **2026-12-20:** Processor list reworked: types carry categories and the
    sidebar is a search field plus a grouped, scrollable list. Save/load moved
    to header icon buttons, plain wheel panning is gone, wires carry their own
    delete buttons, and panning is clamped so the graph cannot be lost.
  - **2026-12-21:** Review fixes: the theme palette is down to eight semantic
    colors, the kit gained `TextEntryControl` and `SliderControl`, canvas pan
    limits apply per axis, new nodes spawn at the view center, and the gallery
    list ignores the wheel while a control is being dragged.

  - [x] **Processor list:** search/filter and a grouped list instead of a flat
    row of buttons; processor types carry categories.
  - [x] **Save/load:** moved out of the processor-list column into the header.
  - [x] **Canvas navigation:** plain wheel panning unbound; pan clamped to the
    content; draggable scrollbars on both axes.
  - [x] **Wire delete:** a delete button on every wire instead of the port
    click action.
  - [x] **Header actions:** new-project icon button, confirming through a modal
    first when there are unsaved changes.
  - [x] **Header actions:** native iPlug menu bar removed; the settings icon
    now lives in the standalone footer (moved there with the status readout
    and input test toggle on 2026-12-28) and opens the preferences dialog (the
    accelerator table stays for the debug shortcuts).
  - [x] **Search field:** make it a themed galahiplug input - the text entry
    currently turns white because its colors are not taken from the Theme.
    (`TextEntryControl` now styles both the field and the entry from the Theme.)
  - [x] **List component:** `galahiplug/ListControl.h` - grouped, vertically
    scrollable list with optional filtering and a selection callback.
  - [x] **List look:** flat text rows with a hover highlight and group
    headers; the panel is the only chrome.
  - [x] **Canvas bug:** the stray × was a zero-size boundary button: iPlug's
    `IRECT::Empty()` is only true for an all-zero rect, so once translated into
    the canvas the missing button still drew its glyph at the origin. The draw
    and hit-test guards now check the size, not `Empty()`.
  - [x] **Canvas delete:** the node trash asks for a second click; wires
    delete in one click (cheap to redraw).
  - [x] **Canvas self-wire:** a node connected to itself loops visibly above
    it, with the delete button on the loop's apex.
  - [x] **Gain processor:** `LinearGainProcessor` (percent display) and
    `DecibelGainProcessor` (dB), renamed so their units are explicit.
  - [x] **Delay processor:** `SampleDelayProcessor` and
    `MillisecondDelayProcessor` (converted at the project sample rate),
    renamed for their units. Both share one ring-buffer base.
  - [x] **File-backed nodes:** a full-width, ellipsized file row in the node
    body instead of the cramped footer.
- [x] **G10 - Light theme.** Make `DefaultLightTheme()` a real product theme
  and let it be toggled live: an icon button in the header of GalahLab and the
  control gallery switches between dark and light.
  - [x] Audit every `galahiplug` control against the light palette: text and
    border contrast, meter zones, canvas wires and node chrome, modal
    backdrop, popup menu and text entry all pass. The pedal-board colors move
    with the pedal-board rework in G11.
  - Each app owns its `Theme` as a value and re-runs its layout on toggle, so
    no control keeps a stale theme reference.
  - The toggle icon reflects the active mode (a sun/moon glyph from Remix
    Icon) and the dark title bar is only applied in dark mode.
  - Keep both themes semantic: the same eight color roles, no per-control
    light variants.
  - **2026-12-21:** The header toggle is in for GalahLab and the gallery:
    `SetThemeMode()` swaps the palette in place (keeping fonts, sizes and
    padding), both apps defer the layout rebuild to `OnIdle` so the button is
    not deleted mid-callback, and the standalone title bar follows the mode.
    Both apps were captured in light mode; the detailed control audit is
    still open.
  - **2026-12-21:** Review fixes: the gallery lost its menu bar like the lab;
    the panel background is recreated with the current theme on every layout
    (keeping the old one painted the previous mode's color around the
    chrome); parameter field value boxes are inset inside their rows; and the
    modes swap their accent so text always contrasts with accent fills.
  - **2026-12-21:** Clickable kit controls gained a disabled state:
    `SetDisabled(true)` blocks input (buttons already did; text entry, slider
    and list now do too) and dims the drawing through iPlug's disabled blend.
    The gallery has a Disabled state row with enabled/disabled twins.
- [x] **G11 - The first product.** (Was G10, G9, and G7 before that.)
  Build one complete product instead of a pedal library: a boutique
  black-metal distortion pedal, packaged by `galahhost`. It proves the
  lab-file-to-product design in the G13 split formats; the wider pedal
  library comes once one product ships.
  - Named "Bin Chicken" (the ibis), with a boutique black-metal look.
  - DSP: a cold, high-gain distortion assembled from small nodes, not one
    distortion node: `in -> gain_db (Drive) -> bias -> waveshaper -> dc_block
    -> svf high-pass (Low) -> svf low-pass (High) -> svf peaking (Presence)
    -> gain_db (Level) -> out`, with a mixer for bypass. `galah` gains
    `waveshaper` (curve as data), `bias` and `dc_block`; the filters, gains,
    mixer and down/upmix already exist. The pedal stays a graph document, so
    stages can be reordered, reused or swapped without a new node.
  - Product document: the graph, a handful of exposed parameters (Drive,
    Bias, Low, High, Presence, Level) and a UI spec with a boutique skin.
  - UI: the kit's knobs and toggles plus a footswitch and an LED (new
    `galahiplug` controls, each with a gallery row), in the light/dark Theme.
  - Packaging: `galahhost` builds the standalone app (and VST3/CLAP once the
    wrapper was ready) from the document. The original demo scope had no
    preset system; P7 added the preset browser on 2026-12-24 (see below).
  - Test rig: in the lab only - the pedal is auditioned into a clean NAM amp
    model and a cab IR (the repo's example `.nam`/`.wav` assets stand in until
    a clean model is chosen). The product graph stays the pedal alone.
  - Acceptance: play through it, and the app sounds the same as the lab.
  - **2026-12-21:** The pedal is a chain of small processors, not one
    distortion node (see the DSP line). Any oversampling stays inside the
    waveshaper, the only nonlinearity, so the neighbouring stages remain plain,
    reusable nodes.
  - **2026-12-21 (partial):** Shaping nodes landed in `galah`: `waveshaper`
    (mode as data: soft, hard, cubic, fold), `bias` and `dc_block`. All three
    are registered in the lab and covered by tests; Release, Debug and ASan
    pass. The Bin Chicken document and `galahhost` are next.
  - **2026-12-21:** `ParameterFlags::RequiresPrepare` added: a parameter the
    processor reads in `Prepare()` (latency or allocation depends on it). The
    lab now rebuilds the graph and updates latency when one changes instead of
    writing the store; the waveshaper's `oversample` (1x/2x/4x, default 4x)
    and the delay lengths use it.
  - **2026-12-21 (partial):** The Bin Chicken product document is authored at
    `examples/std-effects/BinChicken/BinChicken.galahlab.json`: six exposed
    parameters over the pedal graph, a first UI spec (six knobs, wordmark,
    footswitch and LED elements), and product metadata. It validates against
    the compiled graph. The STD input-level convention (0 dBFS = 12.5 dBu) is
    recorded in `examples/std-effects/README.md`.
  - **2026-12-21 (partial):** `galahhost` and the Bin Chicken app are in:
    `libs/galahhost` holds the standard processor registry, `ProductRuntime`
    (document loading, graph compile/prepare, exposed parameter to store
    mapping) and `AttachProductUi` (knobs, labels, panels, footswitch and LED
    from the UI spec). `examples/std-effects/BinChicken` is the thin iPlug2
    host target; the six knobs, footswitch and LED render from the document and
    bypass is a smoothed, latency-aligned dry/wet in the app.
  - **2026-12-21 (partial):** The VST3 target builds and deploys next to the APP,
    and product state save/restore is implemented: one versioned chunk carries
    the graph document plus every host parameter, is restored into the runtime
    and re-prepared on `OnRestoreState`. Loading the VST3 in a host and
    confirming the state round-trip is still to be done.
  - **2026-12-22:** Product-builder work (P0-P4): the lab product editor
    (parameters, UI spec, live preview with layout editing), the pedal
    controls, tempo-synced calculations for the Fat slapback, and the
    logic-block primitives (`switch`/`router`, structural switches through
    `NodeDesc::enabled` with graph state v3). P0-P4 are done; P5's state
    round-trip is verified with the VST3 SDK validator and the CLAP state
    host.
  - **2026-12-24:** P5 and P6 of the product-builder work are done: the
    generic `ProductPlugin`, the versioned state, the descriptor/asset
    embedding, the shared UI element factory, theme editing, meter output
    parameters and designer undo/redo. P7 and P8 remain.
  - **2026-12-24 (P7):** P7 is done. Every product format now has a header with
    a searchable preset dropdown; the standalone app adds a footer with the
    CPU/latency readout and the settings button. User presets are versioned
    `.galahpreset` JSON files under `<user config>/<manufacturer>/<product>/
    presets` (`%APPDATA%\Koalatee Audio\Bin Chicken\presets` on Windows), and
    the state formats/migration path are documented in
    `docs/design/state-versions.md`. GalahStudio's preview draws matching
    placeholders for the fixed chrome, and image elements may be placed past
    the canvas edge (clipped). P8 remains partial: macros, parameter switches
    and the structural switch model are in; switch-driven
    structural disabling and disabling UI controls bound to inactive
    parameters are open.
  - **2026-12-23:** P5 detour into `galahhost`: `ProductState` (versioned
    graph chunk + host parameter values), `ProductParameters` (host parameter
    registration) and the `ProductPlugin` base that owns the generic plugin
    plumbing. `BinChicken` now derives from it and keeps only its document,
    theme and editor extras. The VST3 validator (47 tests, including state
    transitions) runs from the new `scripts/vst3-validator.ps1`.
  - **2026-12-24 (P8):** P8 is done: `switch_structural` drives structural branch disabling; document-driven bypass/on-off via graph branches and bound footswitch/LED elements; inactive UI controls disable themselves; new `noise_gate`, `compressor`, `reverb` and `band_splitter` composite nodes plus `ir_stereo`/NAM `lite` registration; canvas structural state. Verified with tests and the VST3/CLAP validators.
  - **2026-12-25 (P8 usability rework):** channel layouts are now derived from the graph (external input layout on the lab "in" node; flexible processors inherit along wires; no per-node `channels` toggle). Logic blocks are graph nodes connected by `GraphDesc::controlWires` through parameter input/output sockets (`macro`, `scale_offset`, `math`, `clamp`, `tempo_sync`, `unit_conversion`, `select`); the product-level macros/calculations lists were removed (document v6 migrates them). The input-layout ownership was superseded on 2026-12-28: the host supplies the layout at compile time and it is no longer persisted; the lab/studio footer toggle is a test-only stand-in.
  - **2026-12-30:** Closed. Final listening acceptance was closed by the user
    (play-through and lab-vs-app comparison).
- [ ] **G12 - The effects chain.** Rework the effect chain and pedal-board view
  around the Galah graph model (the pedal-board view deferred from G8): a chain
  becomes a graph document and the board is one view over it. Scope and
  acceptance to be filled in with the product adoption.
- [x] **G13 - GalahLab / GalahStudio / GalahHost split.** Implemented and
  merged (2026-12-27): split product authoring into a reusable pure-graph lab
  (`.galahlab.json`, v11 with graph chunk/JSON v9), a product UI studio
  (`.galahstudio.zip`, archive v1 / project v4 after the Phase 3 selector/tuner
  and style additions) and a host library that embeds the archive. Exposed parameters are explicit `exposed_value`/`exposed_output`
  graph nodes with inline typed configuration on `NodeDesc`; runtime file
  selection adds `exposed_file` nodes wired to loader file slots and
  `file_selector` UI elements. The Parameters tab and separate product
  descriptor are gone; subgraph/component nodes reference other lab files by
  relative path and can be exploded/flattened. This is a deliberate format
  break: old v7 product documents, descriptors, state and presets are
  rejected, not migrated. Full release build, tests, CLAP/VST3 validators and
  off-screen captures passed; hosted VST3 file selection was checked manually
  in Reaper on 2026-12-28. Interactive GalahLab canvas editing was checked on
  2026-12-29 with real mouse drags (LFO output wired into SVF and VCA `Mod`
  sockets, both landing on input port 1 with the preview staying `ok`).
  Formats are listed in `docs/design/state-versions.md`.

**Closed follow-up (2026-12-30):** packaged NAM/IR defaults from product
archive resources. `state["default"]` can name `resources/<path>` in the
product archive; `galahnam` gained `LoadModelFromMemory`/`LoadIRFromMemory`
and `galahhost::RegisterArchiveResourceLoaders` resolves archive bytes during
compile (ProductRuntime and GalahStudio preview). `state["file"]` still takes
precedence; missing/malformed resources are reported in compile errors.

The processor, logic and UI vocabulary gaps for covering guitar/bass pedal
families were completed in Phases 0-5 (2026-12-29), including the pedal-family
recipe fixtures and conventions in `tests/test_recipes.cpp` and
`examples/std-effects/README.md`. Follow-up UI kit cleanups, control redesigns,
numeric entry, meter ranges and the in-place project v4 schema revision are
complete (2026-12-30). Those completed plan files were removed after
completion; their details live in `docs/design/` and git history.

Each phase must leave Dropbear Loader shippable; never a big-bang rewrite.

## Open questions

None right now.

## Resolved questions

- Parameter updates stay per-block for v1; sample-accurate automation is on the
  backlog (`docs/plans/backlog.md`).
- `galahiplug` stays in this repository: this is the "tools to build a
  plugin/app on the Galah library" repository, not a library-per-repo split.
- **Tool split (2026-12-27):** GalahLab edits reusable pure graph files
  (`.galahlab.json`); GalahStudio edits the product UI on top of a lab file and
  saves `.galahstudio.zip` (project file, main lab file, `labs/` dependencies
  and `resources/`); GalahHost embeds and hosts the archive. Exposed values,
  outputs and files are explicit graph nodes configured inline on `NodeDesc`
  (`exposed_file` drives loader file slots over `fileWires`); the Parameters
  tab, product descriptor and old v7 formats are dropped rather than migrated;
  see `docs/design/state-versions.md` for the current formats.
- **Runtime NAM/IR file selection (2026-12-28):** `nam_loader` / `ir_loader`
  share the fixed NAM/IR DSP and expose a `"file"` slot; the selected absolute
  path stays in the loader node's opaque state so host state and presets carry
  it. File selection is UI state, not a host parameter; `file_selector` binds
  through `UiBinding` to the exposed file id.
- **Host-driven input layout and product fit/scale (2026-12-28):** `.galahlab`
  v11 and graph chunk/JSON v9 stop persisting external input layouts;
  `ProductRuntime::Prepare/Rebuild` take the host's layout and the tool footer
  toggle is a test-only stand-in. Product windows set `PLUG_HOST_RESIZE 1` and
  fit/scale the designed `UiSpec` canvas centered in the window like
  GalahStudio's preview.
- `Processor` is the public name (`Transform` was only a short form).
- Host parameter surface: iPlug2 parameter counts are runtime ints, so a
  product registers a curated list of exposed parameters and maps them onto the
  graph's flattened namespace.

## Risks

- PDC across parallel paths, resampling latency and per-band split alignment.
- Feedback loops interact with PDC and buffer liveness: a wrong schedule
  order adds an extra block of latency or leaves a cycle silent.
- True-stereo IR handling and the stereo/mono channel policy.
- Real-time-safety regressions when generalizing the current hand-written path.
- Migrating state from DBLR v3 without reinterpreting old chunks.
- Second-system scope creep: build the smallest graph that runs one real path.

## Acceptance

- `galah` builds and tests without iPlug2 or any product header.
- A graph of trivial processors renders bit-identical output to a hand-written
  chain, including a parallel path with different latencies.
- Dropbear Loader can switch one FX chain to the library without a state or
  behaviour change, and can switch back by reverting one dependency version.
- GraphLab designs a feedback reverb from an empty graph and runs it live;
  Galah's cycle tests pass in Release and under ASan.

## Verification

- Build and tests: `cmake --preset windows-x64`,
  `cmake --build --preset release`, `ctest --preset release`.
- DSP changes: add golden-buffer tests; run the ASan preset once it exists.
- Adoption phases (G3+): Dropbear Loader builds app, VST3 and tests, and a
  saved preset plus a host chunk round-trip unchanged.

## Progress log

| Date | Task | Result | Notes |
|---|---|---|---|
| 2026-12-16 | Repository initialized | Done | Skeleton, `galah`/`galahiplug` targets and this plan |
| 2026-12-16 | G0 | Done | Contract reviewed and all questions resolved; `AudioBlock.h`, `Port.h`, `Processor.h`, `Graph.h` + gain/validation tests |
| 2026-12-16 | G1 | Done | `ProcessorRegistry`, `RuntimeGraph` + `Compile`; external graph endpoints, PDC and liveness buffer reuse; runner tests pass in Release and Debug |
| 2026-12-16 | G2 (partial) | In progress | `Svf`, band splitter composites with regression renders (max difference 0); `galahnam` library (`NamModelProcessor`, `IrProcessor`) bit-identical to the NAM core, slimmable supported; `galahiplug` rename; no product defaults in the library |
| 2026-12-17 | G2 | Done | Stereo IR node added; `IEffect` adaptation moved to the product's adoption step; merged into `Develop` |
| 2026-12-17 | G3 | Done | Parameter model + flattened namespace, versioned graph state chunk, chain helper, mixer/downmix/delay primitives; 984 checks pass |
| 2026-12-17 | ASan preset | Done | `windows-x64-asan` configure preset and `asan` build/test presets; runtime DLL copied next to the tests |
| 2026-12-17 | G4 | Done | Band path assembled from Galah processors and tested; composite parameter nesting; lock-free `GraphHandoff`; smoothing, parameter flags, stereo gain/upmix |
| 2026-12-17 | Plan reordered | Done | Examples seed first (standalone app), then UI extraction, then the product wrapper; iPlug2 becomes a real dependency in G5 |
| 2026-12-18 | Plan reordered | Done | Cyclic graph support (G6) and the standalone GraphLab (G7) come first; galahiplug extraction moved to G8; feedback loops moved from non-goal to in scope; UI components must be responsive |
| 2026-12-18 | G6 | Done | Feedback cycles: `FeedbackBreakSamples`, SCC scheduling, sample-accurate loop evaluation, no PDC or buffer reuse inside a loop; `Cycle` errors for breaker-less loops; contract revised |
| 2026-12-18 | Named parameters and node ids | Done | `NodeDesc` carries a stable id and named values; `Compile` validates unknown/duplicate/non-finite/out-of-range values; graph chunk v2; JSON codec (nlohmann/json 3.12.0) with tests |
| 2026-12-18 | G7 naming and home | Decided | The tool is **GalahLab**, under a new top-level `src/`, standalone + Wasm; stable node ids are small numeric (`uint64` counter), not GUIDs |
| 2026-12-18 | State and parameter format | Decided | Named parameters in `NodeDesc`; binary graph chunk v2 (v1 rejected with a clear error - blank slate); JSON codec with the same version (nlohmann/json, MIT) for the GraphLab; finite values only; `Compile` hard-errors on a value outside its declared domain with a diagnostic naming the node and parameter; finite domains where a type knows them, and the app may narrow further |
| 2026-12-19 | G7 (partial) | In progress | `galahiplug` converted to an INTERFACE library (iPlug2 sources compile in the consuming plugin target); first reusable chrome controls in `galahiplug/ChromeControls.h`; new `src/GalahLab` tool builds standalone (APP) and as Wasm DSP/UI modules; live graph editor added (`GraphDocument`, `NodeCatalog`, canvas with add/remove/wire/move, parameter inspector, `GraphHandoff` rebuild) |
| 2026-12-19 | G7 (partial) | In progress | GalahLab graph editor: live canvas (add/remove/wire/move/pan, in/out boundary nodes), themed two-column parameter fields in `galahiplug`, save/load document JSON, NAM/IR nodes with file-backed opaque state; standalone and Wasm targets build |
| 2026-12-19 | G7 closed, G9 added | Done | G7 closed as a test case; crossfade and Wasm UI to DSP transport landed. A GalahLab usability phase is inserted as G9 (processor list search/tree with categories, save/load buttons moved out of the list, canvas navigation limits/scrollbars, unambiguous delete affordances); the product wrapper becomes G10 |
| 2026-12-19 | G8 (partial) | In progress | Graph editor stack moved to `galahiplug` (`GraphDocument`, `NodeCatalog`, `GraphCanvasControl`) plus `ThemePopupMenu`, `ApplyDarkTitleBar` and `ResolveDialogPath`; first Dropbear-driven kit (`Modal`/`ModalStack`, `DialKnobControl`, `OuterRoundedTabSwitchControl`, draw/text helpers) adapted to `Theme`. GalahLab-app builds in Release and `galah_tests` passes; product adoption and the remaining product controls are still open |
| 2026-12-19 | Control gallery | Done | `examples/ControlGallery` previews the `galahiplug` kit (theme palette, chrome, parameter fields, dial knobs, tab switch, modal stack, graph canvas) as a standalone APP; builds and runs, `galah_tests` passes |
| 2026-12-19 | Theme fonts + gallery | Done | `Theme::fontBody`/`fontDisplay`; IBM Plex Sans Medium and Space Grotesk bundled in the gallery with a root `THIRD_PARTY_NOTICES.md` and `LICENSES/`; the palette panel height now derives from the theme so the type samples never clip |
| 2026-12-27 | G13 tool split | Decided | Split GalahLab / GalahStudio / GalahHost; pure `.galahlab.json` graphs with `exposed_value`/`exposed_output` nodes configured inline on `NodeDesc`, subgraph/component nodes for reusable lab files, `.galahstudio.zip` product archive and embedded host loading; old v7 formats rejected. Documented in `docs/design/state-versions.md` and `docs/design/processor-contract.md`; implemented and merged with legacy formats removed and BinChicken converted |
| 2026-12-28 | Runtime NAM/IR file selection | Done | `nam_loader`/`ir_loader` (mono or per-channel stereo), `exposed_file` + `fileWires`, `FileSelectorControl`/`file_selector`, path persistence in node state and host rebuild; graph chunk/JSON v8 then v9 (input layout dropped), lab v11; ctest, VST3 validator and manual hosted VST3 file selection passed. Temporary LoaderTest example used for verification and removed before merge |
| 2026-12-28 | Host-driven input layout | Done | External input layouts are no longer persisted; `ProductRuntime::Prepare/Rebuild` take the host layout (DAW channel count or standalone input setting); GalahLab and GalahStudio footers carry status, test-only Mono/Stereo toggle and settings cog, with the resize-corner space reserved; merged into Develop |
| 2026-12-28 | Product fit/scale windows | Done | Products fit/scale the designed `UiSpec` canvas centered on resize like GalahStudio's preview; `ProductPlugin` rebuilds scaled layout/theme/chrome, examples set `PLUG_HOST_RESIZE 1`, Windows standalone gets a resizable frame; merged into Develop |
| 2026-12-29 | GalahStudio project v3 | Done | `StudioProject::kProjectVersion` bumped to 3 (adds `file_selector`), v1/v2 project JSON rejected without migration; `BinChicken.galahstudio.zip` updated; docs/tests updated and merged/pushed to Develop |
| 2026-12-29 | Pedal vocabulary Phase 3-5 | Done | UI kit/Gallery/Studio `selector`/`tuner` elements and styles, project JSON v4 (v1-v3 rejected, BinChicken archive updated), tap-tempo/action footswitch/tuner host wiring verified with captures and validator/CLAP checks, recipe fixtures/tests/docs; plan removed after completion |
| 2026-12-30 | UI kit follow-up | Done | Numeric entry, dropdown ParameterFields, footswitch designs/label/LED + white LED highlight, toggle styles and `IconToggleControl`, thin sliders, meter bands/defaults/overrides, control removals, preset delete confirmation, gallery final controls, revised v4 (`icon_toggle`, optional fields, meter settings, `selector` removed); release/ASan tests, CLAP state check, VST3 validator and interactive captures passed; plan removed after completion |
| 2026-12-30 | G11 closed / NAM-IR plan closed | Done | User closed G11 final listening acceptance and the hosted CLAP file-dialog check; local plan file removed |
| 2026-12-30 | Packaged model/IR defaults | Done | Reopened from the backlog and implemented: `NamLoaderProcessor::LoadModelFromMemory` / `IrLoaderProcessor::LoadIRFromMemory` (NAM JSON and mono/stereo WAV bytes); `galahhost::RegisterArchiveResourceLoaders` resolves `state["default"] = "resources/..."` in ProductRuntime and GalahStudio preview; `state["file"]` precedence and missing/malformed resource errors covered by tests. Release full build, release tests and ASan tests pass (ASan preset also restored `/DWIN32 /D_WINDOWS /EHsc` flags); plan removed after completion |
| 2026-12-30 | Design-owned loader defaults and editor resource UI | Done | Host state/presets capture only runtime `state["file"]` and restore design-owned loader defaults/fixed model-IR paths from the current archive (`ProductRuntime::CaptureGraph` / `RestoreGraph`); GalahLab loader nodes gain a bundled-default row (document `resources/` + preview resolution); GalahStudio imports `.nam`/`.wav` and gains a RESOURCES modal for archive files and loader defaults. Release/ASan tests pass; interactive verification passed: GalahLab loader default rows render without clipping, popup lists document resources and selects `lstm.nam` with preview `ok`; GalahStudio imported the lab's `.nam`/`.wav` resources, RESOURCES modal renders cleanly, assigning a loader default rebuilt the preview to `ok`, ADD copied `lstm.nam` and REMOVE cleared both the file and the referencing loader default |
