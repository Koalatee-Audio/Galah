# Product builder plan: from a lab file to a buildable app

**Status:** complete for the first product (P0-P8 done); superseded by the
implemented G13 GalahLab/GalahStudio/GalahHost split for future work.
Scoped by G11 to the first product only.
**Created:** 2026-12-20.
**Updated:** 2026-12-27.

> **2026-12-27 superseding direction:** the single-document model described in
> this plan (a product document carrying graph, exposed parameters, UI spec,
> theme and metadata, loaded through a separately persisted product descriptor)
> is replaced by the split documented in
> [`docs/plans/lab-studio-split.md`](lab-studio-split.md):
> - **GalahLab** saves reusable pure graph documents (`.galahlab.json`, v9).
>   Exposed parameters are explicit `exposed_value`/`exposed_output` graph nodes
>   configured inline on `NodeDesc`, not entries in a product parameter list;
>   the Parameters tab is removed and deleting the node removes the exposure. A
>   subgraph/component node references another lab file by relative path and
>   can be exploded/flattened in the current file.
> - **GalahStudio** edits product metadata, UI spec/theme and element bindings
>   against a lab file's exposed nodes and saves a `.galahstudio.zip` archive
>   containing `project.galahstudio.json`, the main `.galahlab.json`, `labs/`
>   dependency files and `resources/`. Meter/output element binding is a UI
>   responsibility.
> - **GalahHost** embeds and hosts `.galahstudio.zip` at build time and derives
>   exposed parameters from the graph's exposed nodes plus the studio project.
>   There is no separate persisted product descriptor.
>
> Host parameter order follows graph node order, and old v7 product documents,
> descriptors, state and presets are deliberately not migrated. The formats are
> tracked in `docs/design/state-versions.md`; P0-P8 below remain the record of
> how the current pre-split tree was built.

**Dependencies:** G8 (galahiplug kit) and G9 (GalahLab usability) for the designer
side; `galah` graph/state and `galahiplug` controls for the runtime side.
**Basis:** discussion on 2026-12-20 about turning a designed graph into a
product, and the `galahhost` idea in `docs/plans/galah-platform.md`. On
2026-12-21 the scope was cut from a pedal library to a single product: a
boutique black-metal distortion pedal.
**Rules:** root `AGENTS.md`.

## First product (G11)

Exactly one product for now, so the plan is proven end to end before it grows:

- **What:** "Bin Chicken", a boutique black-metal distortion pedal - cold,
  aggressive, treble-forward, tight low end - with a fancy enclosure look
  (the ibis gets its revenge).
- **Graph:** input -> drive (distortion node) -> low cut -> high cut ->
  presence -> level -> output, plus a bypass path. The product graph is the
  pedal alone. To audition it, the lab test setup continues from it into a
  clean NAM amp model and a cab IR (the repo's example `.nam`/`.wav` assets
  stand in until a clean model is chosen). Optional later: gate and a
  cathedral-ish ambience.
- **Exposed parameters:** Drive, Bias, Low, High, Presence, Level and Fat
  (the host parameter list), plus the Mix macro, with a footswitch for bypass
  and an LED in the UI.
- **UI:** a boutique skin from the Theme: eight knobs, a footswitch, an LED,
  a product wordmark and an ibis background image. The pedal-board view is not
  involved (it is deferred).
- **Deliverable:** a `galahhost` standalone app (and VST3/CLAP once the
  wrapper was ready) built from the product document. Presets were outside the
  original demo scope and were added on 2026-12-24 as P7.
- **Acceptance:** the same document that designs it builds it, and playing
  through the app sounds the same as the lab.

The rest of this plan describes the mechanism that product needs: P0-P8.
All phases are done, including P8's logic blocks (macros, parameter and
structural switches, document-driven bypass, inactive-control disabling).

## Goal

Turn one GalahLab document into a shippable product - graph, exposed
parameters the host and user can see, and a designed UI - packaged as a
standalone app and the usual plugin formats without writing graph code.

The user flow the plan targets:

1. Build and hear a graph in the lab.
2. Mark which node parameters are exposed, name them and set their display.
3. Design the product UI for them (place a knob, a switch, a meter; bind each
   to an exposed parameter).
4. Save one product document.
5. Package it: a `galahhost` binary that loads that document and behaves as the
   product - app now, VST3/CLAP later.

## Vocabulary

- **Product document** - the lab file, versioned: graph, editor positions,
  exposed parameters, macros, UI spec and product metadata.
- **Exposed parameter** - one curated entry from the graph's flattened
  parameter namespace (`n<nodeId>/<id>`) with a stable product id, display
  name, narrowed range, unit and flags. Only these reach the host and the UI.
- **Macro** - one exposed parameter that drives several graph parameters with
  weights (one "Amount" knob moving three gains).
- **Calculation** - a derived parameter: a graph parameter computed from other
  exposed parameters and host values (tempo, sample rate), e.g. a delay time
  from a note division instead of milliseconds.
- **Logic block** - a non-DSP element in the graph or product that shapes
  behaviour: macro, bypass, switch, MIDI mapping. Exact scope is an open
  question below; v1 assumes macros and a global bypass only.
- **UI spec** - the declarative layout: a list of elements (knob, slider,
  button, toggle, meter, label, panel, tab) with bounds, a parameter binding
  and style overrides.
- **Product descriptor** - the runtime form of the document that `galahhost`
  reads: graph + parameter map + UI spec + metadata, versioned separately from
  the authoring document.
- **Galahhost** - the generic wrapper: an iPlug2 plugin whose parameter list,
  DSP graph and editor are all built from a descriptor. It owns the shared
  product plumbing - host parameter registration, the runtime graph,
  calculations, bypass, the versioned product state and the RequiresPrepare
  rebuild loop - so a product is only its document, its skin and its
  `config.h`.

## Design principles

- **One document is the product.** The graph, the parameter curation and the
  UI layout live together so they cannot drift apart.
- **The graph stays the DSP truth.** The product never keeps a second audio
  path; `galahhost` compiles the document's graph like any other consumer.
- **Stable ids everywhere.** Exposed parameter ids and UI element ids survive
  graph edits; host parameter indices follow document order and never
  reorder silently.
- **Version everything.** Authoring document, descriptor and graph chunk each
  have their own version and migration hook (see the existing graph chunk v2).
- **The lab designs, `galahhost` runs.** The lab previews the UI against the
  live graph; `galahhost` builds the same spec against host parameters. Both
  share the galahiplug control mapping so the preview is honest.
- **Fast loop first, embedding for shipping.** A dev build loads a descriptor
  from disk; a product build embeds it.

## Architecture

### Document model

The current lab document is
`{version, nextId, graph, positions}`. It grows into:

```json
{
  "version": 3,
  "nextId": 42,
  "graph": { ... GalDesc JSON ... },
  "positions": { "3": {"x": 40, "y": 80} },
  "parameters": [
    {"id": "amp.gain", "path": "n3/gain", "name": "Gain", "group": "Amp",
     "min": -60, "max": 12, "default": 0, "unit": "dB", "skew": 1,
     "flags": ["stepped"], "valueLabels": []}
  ],
  "macros": [
    {"id": "amount", "name": "Amount",
     "targets": [{"path": "n3/gain", "scale": 1.0, "offset": 0}]}
  ],
  "ui": {
    "width": 960, "height": 640,
    "theme": {"mode": "dark", "fontBody": "Roboto-Regular",
              "fontDisplay": "SpaceGrotesk-Medium"},
    "elements": [
      {"id": "knob1", "type": "knob", "bounds": [20, 20, 140, 120],
       "parameter": "amp.gain", "text": "", "style": 0}
    ]
  },
  "product": {"name": "Dropbear", "manufacturer": "KoalateeAudio",
              "uniqueId": "Drpb", "formats": ["app", "vst3"]}
}
```

Loading keeps the document on failure and reports why (the current
`LoadDocumentJson` behaviour). Validation checks that every exposed path and
every UI binding resolves in the graph, and flags stale entries instead of
dropping them silently.

The file is one document, but the model is split by library: `galah` owns the
headless `ProductDescriptor` (graph, exposed parameters, macros, calculations
and product metadata) with its codec and validation; `galahiplug` owns the
editor half (node positions and the UI spec). The app joins both when it reads
or writes the file.

### Exposed parameters

- The lab lists the graph's flattened parameters (already available from a
  compiled graph) with an "expose" toggle; a parameter is exposed at most once.
- The exposed entry owns the display policy: name, group, narrowed range (the
  app may narrow a type's domain, never widen it), skew, unit and value
  labels. The graph keeps the honest domain.
- Runtime mapping is a table `host param index -> exposed id -> graph path ->
  ParameterStore index`. `galahhost` resolves the paths after compiling the
  graph and reports an exposed id that no longer resolves.
- **Inactive entries:** with structural switches a branch can be disabled, so
  an exposed parameter carries a runtime "active" state - its path resolves in
  the running graph. A UI element bound to an inactive parameter disables
  itself (the kit controls already have `SetDisabled`). A path that exists in
  the document but not in the runtime graph is inactive, not stale; only a path
  missing from the whole document is an error.
- Macros are applied when the host parameter changes (which may be the audio
  thread for automation): each target is computed and written to the store as a
  plain atomic. They are not part of the audio path.

### Calculations

Some product parameters are formulas, not values: a delay time in note
divisions from the host tempo, an LFO rate in Hz, a gain in dB from a
percentage. A calculation derives a graph parameter from other exposed
parameters and host values:

```json
"calculations": [
  {"target": "n3/time", "kind": "tempo_sync",
   "division": "delay.division", "reference": "quarter", "unit": "ms"}
]
```

- **Inputs:** other exposed parameters (the division enum), host tempo and
  sample rate; transport state, time signature or playhead position only when
  a named kind actually needs them.
- **Evaluation:** per block in the DSP, before the graph runs: read the host
  values, compute each target and write it into the graph's `ParameterStore`
  (plain atomic writes, no allocation). The audio thread only ever sees a
  plain value, and the existing smoothing covers a tempo jump. The UI thread
  may evaluate too for editor feedback, but it is never required - a plugin
  can run with no editor, and tempo changes arrive on the audio thread.
- **Division math:** one table of note values (1/4, 1/8, 1/8 dotted = 1.5x,
  1/8 triplet = 2/3x, ...) shared by the UI and the calculation, so the display
  ("1/8 dotted") and the stored milliseconds can never disagree.
- **Latency versus effect delay:** the graph's delay processors are alignment
  latencies - read at `Prepare`, reported through `LatencySamples()`, static
  for PDC. A tempo-synced echo is a different node: the ring is sized once,
  the target delay is read per block from the store (tempo + division -> ms),
  and the read position moves with a short crossfade or fractional read so a
  BPM jump neither clicks nor shifts pitch. It must not report its working
  delay as latency. Follow-up, tracked here until a product needs it.
- **Scope:** v1 ships a fixed set of named kinds (tempo sync, unit conversion,
  macro) rather than a general expression language. An expression evaluator
  is a later option only if real products need arbitrary formulas.
- **The lab has no host,** so a stand-in tempo field drives preview
  calculations next to the product preview.

The DSP evaluation happens in the app's `ProcessBlock` (galahhost or the lab's
runtime), which reads the host tempo before calling the graph - no control
path into the graph is needed, and a host tempo change takes effect on the
next block.

### Logic blocks

**Working definition (2026-12-22):** a logic block is a control or routing
element, not DSP. Example: a boolean parameter toggled by the pedal's UI
switch, with two outputs - one while true, one while false - wired so a branch
of the graph is bypassed. That is the "parameter node" and "switch" rows below
grown into one idea.

It raises one design question: whether those outputs are control signals (a
control-rate graph, today a non-goal) or whether the block is an audio switch
node - one audio input gated into two outputs by the boolean - which needs no
new port kind. The router (N audio in -> one out by a stepped parameter) is
the other half. Candidates, roughly in increasing cost:

| Candidate | What it is | Runtime work |
|---|---|---|
| Macro | one control, many graph parameters | UI-thread mapping |
| Calculation | derived parameter (tempo sync, conversions) | UI-thread mapping + host values |
| Global bypass | dry/wet around the whole graph | one mixer + smoothing |
| Switch (parameter) | UI toggles a routing or mix parameter; topology unchanged | selector or wet/dry node in the graph |
| Switch (structural) | UI enables/disables part of the designed chain | graph rebuild + `GraphHandoff` + crossfade |
| MIDI map | MIDI CC to exposed parameters | host MIDI input |
| Parameter node | a graph node that reads a control value into DSP | control-rate graph (today a non-goal) |

v1 should cover macros and bypass; anything that changes the graph at runtime
(A/B) or adds control-rate flow needs its own design pass.

### Switches and bypass

A UI switch can mean two very different things, and the document must say
which one an element uses:

1. **Parameter switch (default, real-time safe).** The chain always contains
   the node; the switch drives a parameter the processor honors: a wet/dry
   bypass, a mute/gate, or an input selector. A mixer + gain bypass saves no
   CPU by itself - the node still runs - so the expensive processors (IR,
   NAM) should early-out when their wet mix is zero; that keeps latency and
   PDC untouched because the node stays in the graph. The control is an
   ordinary exposed parameter (boolean or stepped), automatable and saved
   with the product state.
2. **Structural switch.** The switch changes the topology: a node is skipped,
   a branch unplugged, or one of two designed chains becomes active. This is a
   document edit + recompile + `GraphHandoff` swap with a short crossfade -
   exactly the lab's live-edit path. It changes latency, drops tails and is not
   sample-accurate, so it suits pedal on/off style changes where the crossfade
   covers it. Products do need it when the graph is large: Dropbear Loader's
   chain alone (gate -> input gain -> a 3-band split or three duplicated amps,
   shared effects before them, per-amp pre/post chains, three recombination
   modes, several speaker IRs and a room IR) cannot keep every branch running.
   The document keeps every variant: nodes carry enabled flags, so a disabled
   branch's parameters and layout stay saved while the runtime graph excludes
   it. The rebuild must never run on the audio thread (a host-automated switch
   defers to a worker and hands off).

Both need graph primitives that do not exist yet: a selector/router node
(n inputs to one output, driven by a stepped parameter) and the boolean switch
(one input gated to the true and false outputs). Wet/dry bypass can be built
from the existing mixer and gain.

Recommendation: ship parameter switches first; structural switches only when a
product proves it needs the CPU or the topology difference.

### UI spec

- v1 is form-based: a list of elements, each with a type, bounds, parameter
  binding and optional label/style. Adding, selecting and editing an element
  rebuilds the preview, which is a galahiplug canvas rendering real controls.
- The two lab views are one builder (2026-12-23): **UI ELEMENTS** creates an
  element and sets its data binding and limits, the **LAYOUT EDITOR** places it
  (drag, resize, snap, numeric bounds), sizes the canvas and edits the theme.
  `style` is a named preset per element type, resolved from the Theme.
- Element kinds: knob, slider, button (its behavior arrives with the logic
  blocks), toggle, meter (bound to a meter node's output parameters), label,
  panel, tab, footswitch, led and image (a bitmap from the product's resources,
  bound to nothing).
- The preview runs against the live graph's parameter store, so moving a knob
  in the designed UI sounds immediately - the main reason to design in the lab.
- Direct manipulation (drag, resize, snap) is in on top of the same model.
- Skinning reuses `galahiplug::Theme`: the document's `ui.theme` carries the
  mode (dark, light or custom), the font families and, in custom mode, the
  palette and type scale overrides. The preview and the product build the same
  Theme from it; the lab loads fonts from the document's `resources/fonts`
  folder and a product loads them from embedded data.

### Galahhost runtime

- iPlug2 parameter counts are runtime ints (`MakeConfig(nParams, ...)` plus
  `GetParam(i)->Init...` in the constructor), so `galahhost` can register the
  descriptor's exposed parameters without code generation.
- The plugin builds its `RuntimeGraph` from the descriptor at startup,
  registers exposed parameters in document order, and maps them to the store.
- The editor is attached from the UI spec with the same galahiplug mapping
  the lab preview uses, but bound to host parameters instead of the store.
- State is the graph chunk plus exposed parameter values, versioned
  (`galahhost/ProductState.h`); presets are the same chunk with a name.
- The standalone app shows DSP load (block time over callback time) and
  round-trip latency (graph latency plus two device buffers) in a footer
  readout; the plugin formats leave those numbers to the host.
- The target shape is a `galahhost::ProductPlugin` base that owns this
  plumbing (parameters, runtime, calculations, bypass, state, rebuild loop),
  with the product overriding only its skin and editor extras, plus the
  processor registry when it links extra node libraries. It landed in P5:
  `BinChicken` now derives from it and keeps only its document, theme and
  editor extras.

### Build pipeline

1. The lab saves `product.galahlab.json`.
2. `galah_add_product()` validates the document's product metadata at
   configure time - no separate manifest is generated, because the document
   already carries the ids, version, formats and asset references.
3. The CMake helper in `galahhost` creates the targets:

   ```cmake
   galah_add_product(MyProduct
     DESCRIPTOR product.galahlab.json
     SOURCES MyProduct.cpp MyProduct.h
     RESOURCES resources/fonts/Roboto-Regular.ttf
     LINK Galah::galah Galah::galahiplug Galah::galahhost
     FORMATS APP VST3 CLAP)
   ```

4. Each target links `galahhost` + `galah` + `galahnam` + `galahiplug` and
   embeds the descriptor; the resources are embedded in the product too (see
   Assets below).

## Phases

- [x] **P0 - Descriptor model.** `ProductDocument` types plus the versioned
  JSON codec and validation, next to `GraphDocument`; round-trip and
  invalid-document tests. Feeds nothing yet.
  - **2026-12-21:** Done. `ProductDescriptor` (graph, exposed parameters,
    macros, metadata), `SaveProductJson`/`LoadProductJson` and
    `ValidateProduct` live in `galah/Product.h` with round-trip and
    invalid-document tests. The editor half (`UiSpec`, product sections in
    `GraphDocument`) is in `galahiplug`; its codec is verified through the app
    and a scratch round-trip, not a committed unit test.
  - **2026-12-21 (partial):** The headless half landed: `galah::ProductDescriptor`
    in `galah/Product.h` (graph, exposed parameters, macros, product metadata),
    the versioned JSON codec (`SaveProductJson`/`LoadProductJson`) and
    `ValidateProduct` against a compiled graph's flattened namespace - stale
    paths and exposed ranges that widen a parameter's domain are errors.
    Round-trip and invalid-document tests in `tests/test_product.cpp`.
  - **2026-12-21 (partial):** The editor half landed: `galahiplug/UiSpec.h`
    (declarative element list with bounds and parameter bindings) and
    `GraphDocument` now carries the product sections plus the UI spec under
    document version 2 (version 1 documents still load). The product sections
    are shared through `SaveProductSectionsJson`/`LoadProductSectionsJson`.
    Both Bin Chicken documents upgrade and round-trip. The lab's expose/design
    UI and a committed test for the UI codec are still open.
- [x] **P1 - Exposed parameters in the lab.** Toggle on each flattened
  parameter, edit name/group/range, list and reorder; the document verifies
  paths against the compiled graph.
  - **2026-12-21:** Done in the lab's product mode (PARAMETERS tab): expose
    from the flattened list, edit id/name/group/unit/min/max/default/skew,
    remove and reorder. The status line reports `ValidateProduct` against the
    live graph, so stale paths and widened ranges are visible while editing.
- [x] **P2 - Calculations.** The named calculation kinds (tempo sync and unit
  conversion, with the shared note-division table), the DSP evaluator, host
  tempo and sample rate as inputs, and a stand-in tempo in the lab preview.
  - **2026-12-22:** Done. `CalculationRuntime` resolves targets and parses
    arguments off the audio thread; `Process()` runs per block in the DSP and
    is allocation free. `tempo_sync` (division table) and `unit_conversion`
    (percent/linear/dB, Hz/kHz, samples/ms at the project rate) are the first
    named kinds; the macro flavor lives in the macro mechanism (P8). The lab
    evaluates with its stand-in tempo field.
- [x] **P3 - UI spec and preview.** Element model (knob, slider, button,
  toggle, meter, label, panel, tab), a form-based editor and a live preview
  bound to the graph's parameter store through the shared galahiplug mapping.
  - **2026-12-21:** Done (preview first pass): the UI tab edits the element
    list and every field; the PREVIEW tab fits the spec to the panel and binds
    knobs, labels, panels, footswitch and LED to the live graph through
    reserved host parameter slots. The footswitch only drives the LED in the
    lab (no lab bypass). Direct manipulation stays P6.
- [x] **P4 - Galahhost APP.** Load a descriptor from disk, build the graph,
  register the exposed parameters, attach the spec-built editor; play and
  save state. First end-to-end "lab file -> app".
  - **2026-12-21:** Done: `libs/galahhost` (`ProductRuntime`, `AttachProductUi`,
    `StandardRegistry`) and the Bin Chicken app at
    `examples/std-effects/BinChicken` load the document next to the binary,
    register its parameters, run its graph and build its editor. Bypass and
    state save/restore are in the app.
- [x] **P4.5 - Review checkpoint (2026-12-22 session).** Before P5: review what
  the last session did - the lab product editor (parameters, UI spec, live
  preview, layout editing), the pedal controls, tempo-synced calculations and
  the Fat echo, the `switch`/`router` nodes, and structural switches through
  `NodeDesc::enabled` (graph state v3). Adjust or commit, then continue at P5.
  - **2026-12-23:** Review feedback (the user had a fever during the first
    pass). Decisions and fixes:
    - UI parameter bindings are pickers, never free text: the lab's UI tab
      lists the exposed parameters and macros (and the element type), and
      `galah::iplug::ValidateUi` reports unknown ids, duplicate element ids,
      empty sizes and controls with no binding. `galahhost` reports the same
      problems while still playing.
    - A `RequiresPrepare` value is never ignored: `CalculationRuntime` and
      `ApplyMacro` report a changed RequiresPrepare target, the lab rebuilds
      the graph, and `galahhost` defers the rebuild to `OnIdle` and hands the
      new graph over through `GraphHandoff` (the product keeps every live
      value and persists RequiresPrepare values in the document first).
    - Disabling a node bypasses it; it does not remove its parameters. A
      disabled node keeps its entries in the flattened namespace with
      `ParameterInfo::active` false, so paths, store indices and the
      host-to-store mapping never shift across a switch. Validation treats a
      disabled path as inactive, and a path missing altogether is the only
      stale error.
    - Calculation and macro writes are clamped to the target's declared
      domain before they reach the store.
    - The v2 graph chunk migration (nodes load as enabled) is now covered by a
      test, next to the v3 round-trip and the v1 rejection.
    - Bypass stays a graph concern (the `switch`/`router` nodes) rather than an
      app-side crossfader; whether the switch nodes need a short crossfade is
      still open.
    - Still open after this pass: disabling UI controls bound to inactive
      parameters and a crossfade for switch nodes. (The lab node toggle
      landed in the second pass below.)
  - **2026-12-23 (second pass, from the manual review):**
    - Canvas scrollbars: the strips are opaque and swallow clicks, so a node
      panned under them neither shows through nor gets grabbed at their edge.
    - `switch`/`router` port counts are configurable through the `outputs` /
      `inputs` parameter (`RequiresPrepare`, 2..8); `select` is labelled A..H
      and `ParameterDesc::countParameter` lets the canvas narrow it to the
      node's configured count.
    - Node clarity: port names (A/B/C, L/R) are part of the processor API and
      drawn on the canvas, and `NodeTypeSource` carries a description shown in
      an info modal (opened from the node header or the palette row) together
      with the type's parameter list. `NodeCatalog::Ports` resolves the port
      surface from the node's configured parameters, so a 4-output switch
      really shows four connection points.
    - Nodes can be enabled/disabled from the canvas footer (power glyph); a
      disabled node is dimmed but stays editable.
    - `ListControl` highlights the selected row (`SetSelected`, raised panel
      row with the palette text color), the lab's exposed-parameter and
      UI-element lists preselect and keep the highlight in sync, and the
      gallery shows it.
    - `galahiplug/ChoiceControls.h`: `ChoiceStripControl` (segments bound to one
      stepped parameter, caller-supplied labels) and `ToggleSwitchControl`
      (chrome bezel, bat lever, one label per position). Both have gallery
      rows; `toggle` and `tab` elements now render in the product UI and the
      lab preview.
    - Labelled stepped parameters in `ParameterField` draw as clickable
      segments (A|B|C) instead of a text box when the labels fit, with the
      palette's text color on the accent fill. Nodes are 230 px wide and the
      lab opens at 1280x720 to give those rows room.
    - Switch-driven structural disabling (a switch's inactive output disabling
      what is behind it) is approved for P8, not this pass.
  - **2026-12-23 (third pass):**
    - Switch/router stay hard-gated (decided): no crossfade.
    - `ChoiceStripControl`/`ToggleSwitchControl` convert through
      `IParam::ToNormalized`/`FromNormalized`; control values are normalized in
      iPlug2, so the earlier version clipped every position above 1. All three
      positions verified in the gallery (segment click and the lever both move).
    - The canvas enum narrowing now starts from the sibling parameter's
      declared default, so a fresh switch shows A|B, not A..H.
    - Node info moved into `InfoModal` (a reusable read-only modal): the
      palette rows and the node header carry an info affordance, and the text
      under the node title is gone. `NodeTypeInfoText` composes the type's
      behaviour and parameter list. The contract documents that every core type
      should carry a description.
    - List selection stays a raised `panel` row with the palette's text color
      (kept after review).
  - **2026-12-23 (fourth pass):**
    - Info screens explain themselves to readers who do not know audio terms:
      type descriptions are plain language, `ParameterDesc::description`
      explains each parameter (Q is "resonance", not a letter), stepped values
      list their names instead of a numeric range, and `InfoModal` word-wraps.
      AGENTS.md and the processor contract now require keeping those
      descriptions current.
    - Reducing a node's port count prunes wires and graph endpoints that
      reference ports that no longer exist, and clamps the dependent `select`
      into the remaining positions.
    - **Closed 2026-12-23** after four feedback passes; continue at P5.
- [x] **P5 - Plugin formats and packaging.** Embed the descriptor, add
  `galah_add_product()`; VST3/CLAP state round-trip.
  - **2026-12-21 (partial):** The VST3 target builds and deploys, and the
    versioned state chunk (graph + parameters) is implemented.
    `galah_add_product()` is in `galahhost/cmake`: it validates the document's
    product metadata, generates the embedded document source and configures
    the plugin targets, so the binary no longer reads a file next to it. Still
    open: a host state round-trip check.
  - **2026-12-23:** `ProductRuntime` defers a RequiresPrepare rebuild to
    `OnIdle` and hands the new graph over through `GraphHandoff`, but no
    automated test or audible check exercises that path yet - it is verified
    by compilation and review only. Cover it here (a test document with an
    exposed or calculated RequiresPrepare parameter, or a manual host check)
    before calling the runtime loop done.
  - **2026-12-23 (P5 pass):** The VST3 state round-trip is verified with the
    VST3 SDK's validator test host, built on demand by the new
    `scripts/vst3-validator.ps1`: 47 tests pass against `BinChicken.vst3`,
    including the 32- and 64-bit valid state transitions and bypass
    persistence. The RequiresPrepare rebuild loop is covered by
    `tests/test_product_runtime.cpp`: a changed exposed RequiresPrepare value
    requests a rebuild, the handoff serves the rebuilt graph to the next
    block, live values survive, the value is persisted into the document, and
    a disabled node's paths stay mapped as inactive across a rebuild.
    Remaining: the CLAP format, the manifest and assets handling below.
  - **2026-12-23 (P5 decisions):** Bin Chicken builds APP, VST3 and CLAP.
    There is no manifest: the document carries the metadata and
    `galah_add_product()` validates it at configure time. Resources are a
    development input; a bundled product embeds them (`main.rc` on Windows,
    the bundle on macOS), so `IPLUG_DEPLOY_PLUGINS` stays OFF and test builds
    live in `build/out/`. The footswitch parameter is titled "Footswitch" so
    it no longer shares iPlug's own "Bypass" parameter title.
  - **2026-12-23 (state codec):** The product state codec moved into
    `galahhost/ProductState.h`: a versioned blob holding the graph chunk
    (`galah::SaveGraphState`) and every host parameter value, covered by
    `tests/test_product_state.cpp` (round-trip, version rejection, truncation
    at every offset, trailing bytes). Parameter registration moved to
    `galahhost/ProductParameters.h` (exposed parameters, macros, footswitch).
    This replaced the previous layout (an int version, the graph JSON and
    iPlug's parameter block), so old chunks are rejected as a whole; a
    migration is P7's job. `BinChicken.cpp` keeps only the iPlug plumbing: it
    writes the blob into the host chunk and applies the restored values like
    `UnserializeParams` did. The VST3 validator still passes 47/47 after the
    change; CLAP builds, but its state round-trip has no automated host check
    yet (REAPER can host CLAP for a manual one).
  - **2026-12-23 (ProductPlugin base):** `galahhost/ProductPlugin.h` now owns
    the whole generic plugin: host parameter registration, the product
    runtime, calculations, the latency-aligned smoothed bypass, the versioned
    state, the `RequiresPrepare` rebuild loop and block processing. A product
    derives from it, passes its document and iPlug config, and overrides
    `MakeRegistry()` (to add node libraries) and `AttachEditor()` (its skin).
    `BinChicken.cpp` is down to the embedded document, the theme and the
    settings button. APP, VST3 and CLAP build; the VST3 validator passes 47/47
    through the base class.
  - **2026-12-23 (footer and document theme):** The standalone app shows DSP
    load and round-trip latency in a footer readout (`ProductStatusControl`,
    attached by `ProductPlugin` only under `APP_API`). The UI theme moved into
    the document: `ui.theme` carries the mode and font families, the document
    version is 3 (v1/v2 documents upgrade with the default theme), and the
    wrapper builds its `Theme` from it, so product code carries no skin
    values. The lab's theme editor remains P6.
  - **2026-12-23 (CLAP state):** `tests/clap-state-check` is a minimal console
    CLAP host (no DAW, no GUI) that loads a `.clap`, activates it, saves the
    state, changes the first automatable parameter, loads the state back and
    checks the parameter returned and a second save is byte-identical.
    `BinChicken.clap` passes, so the VST3 and CLAP state round-trips are both
    verified. P5 is done.
- [x] **P6 - Designer UX.** Direct manipulation in the preview (drag,
  resize, snap), element list polish, style presets from the Theme. **Closed
  2026-12-24** after manual sign-off.
  - **2026-12-22:** Full WYSIWYG confirmed as the direction, so this phase is
    in scope for the product document, not optional polish.
  - **2026-12-22 (partial):** Layout editing in the preview: `UiLayoutControl`
    draws each element as a box and drags or resizes it in spec coordinates,
    reporting new bounds on mouse up (one document edit per gesture); the lab's
    LAYOUT toggle swaps the live controls for it, and `GALAH_LAB_DOCUMENT`
    opens a document at startup for scripts and captures. Element list polish
    and theme style presets are still open (the document's theme block landed
    early in P5; editing it in the lab is what remains).
  - **2026-12-23 (P6 pass, code only - UI not yet verified):**
    - `UiLayoutControl` snaps to a 4 px grid and to sibling edges/centres with
      alignment guides (`Alt` suspends snapping), keeps the aspect ratio on
      Shift-resize and nudges the selection with the arrow keys.
    - The product tabs are **UI ELEMENTS** (create, bind, limits/defaults) and
      **LAYOUT EDITOR** (element list, bounds fields, canvas size, theme,
      tempo). The element list gained type icons, bound-parameter display and
      a duplicate action; list and canvas selection stay in sync.
    - One shared element factory (`galahiplug/UiElementFactory.h`) renders the
      spec for both the lab preview and `galahhost`, so the two cannot drift;
      slider, meter and image elements render now. `style` is edited as a
      named per-type preset instead of a bare number.
    - The theme editor edits mode, font families, the type scale and the eight
      palette colors through iPlug's color picker; the preview follows the
      document theme and loads its fonts from the document's resources folder.
    - Document version 4: custom theme overrides, the image element (`asset`)
      and the meter's right binding (`parameterRight`); v1-v3 documents load
      unchanged.
    - `galah_add_product()` embeds the product's `RESOURCES` as data (fonts
      under their file stem, images by file name) and the wrapper loads them by
      name; Bin Chicken no longer loads fonts itself.
    - A `meter` processor publishes per-channel peak levels through output-only
      parameters (`ParameterFlags::Output`); the UI reads them from the store.
    - Undo/redo (100 entries, `Ctrl+Z` / `Ctrl+Shift+Z`, header buttons) with
      separate histories for the graph canvas and the product editor.
    - Startup capture hooks: `GALAH_LAB_DOCUMENT` opens a file,
      `GALAH_LAB_PRODUCT` starts in the product editor, `GALAH_LAB_TAB`
      selects `parameters`/`ui`/`layout`, `GALAH_LAB_LAYOUT` starts in box
      mode and `GALAH_LAB_THEME` opens the theme editor.
  - **2026-12-24 (Roam verification):** all changes built
    (`GalahLab-app`, `BinChicken-app`, `BinChicken-vst3`, `BinChicken-clap`,
    `ControlGallery-app`, `galah_tests`), `galah_tests` passes in Release and
    under ASan (1580 checks), the VST3 validator passes 47/47 and the CLAP
    state round-trip passes. Driven through the running apps and captured:
    - Layout: move snaps to the 4 px grid and to sibling edges/centres with
      guides; `Alt` suspends snapping (X 33/Y 87); arrow nudge 1 px and Shift
      10 px; resize snaps (W 142/H 140) and Shift keeps the aspect ratio
      (160/160); list selection highlights the canvas box and updates the
      bounds fields.
    - UI ELEMENTS: type icons, bound-parameter labels, duplicate, named style
      dropdown (Body/Display/Caption), and `Ctrl+Z` plus the header undo/redo
      buttons across duplicate and style edits.
    - Theme editor: the color picker (Windows choose-color dialog) changed
      Background to `#80FFFF` and switched the mode to custom; the preview
      follows live behind the modal; mode light and Body font changes rebuild
      the preview with the modal kept open; the Small size entry edits the
      type scale; fonts come from the document's `resources/fonts` folder.
    - Documents: the preview follows the document theme (light document
      renders light); an image element renders from `resources/<asset>` and
      from embedded `RESOURCES` data inside the real Bin Chicken app (tested
      with a temporary `logo.png`, then reverted); a meter element renders in
      the preview.
    - Undo/redo: drag undo restores the previous bounds and redo re-applies
      them; the graph editor has its own stack (add node, undo, redo).
    - Control Gallery: the new `MenuFieldControl`, `ColorSwatchControl`,
      `ThemeModal` rows render with their descriptions.
    - Still for manual acceptance: real audio through the meter node (the lab
      capture ran in silence), and the rest of interactive feel as the user
      tests the designer.
  - **2026-12-24 (designer pass 2):**
    - `ListControl` gained `ScrollOffset()`/`SetScrollOffset()`; GalahLab
      remembers the element list scroll offset across the layout rebuilds a
      selection triggers, so selecting a row keeps it visible (both UI
      ELEMENTS and LAYOUT EDITOR).
    - The layout editor's element list takes the remaining sidebar height above
      its fixed rows instead of a fixed 140 px, so it scales with the window.
    - New elements default to 100x100 centered (with a small stagger) instead
      of zero size: a zero-size element could neither render in the preview nor
      be grabbed in box mode. `UiLayoutControl` also draws and hit-tests
      existing zero-size elements as a 10x10 box so they can be resized back
      into existence.
    - `AvailableImages()` scans the document's `resources` folder recursively,
      matches extensions case-insensitively and lists `.png .jpg .jpeg` - the
      bitmap formats iPlug2's NanoVG `LoadBitmap` supports
      (`IGraphicsNanoVG::BitmapExtSupported`). The UI ELEMENTS tab shows the
      Asset as a picker of those files (and keeps the current value if
      missing). Multiple image elements with distinct assets render through the
      same shared factory in the lab and the product; the element list shows
      the asset when nothing is bound.
    - `DialKnobControl` now passes a Theme-derived `IVStyle` (label `dimText`,
      value `text`, `fontBody`) to `IVKnobControl` instead of iPlug's default
      black label/value text.
    - The save dialog starts from the document's current file name and
      directory instead of `graph.galahlab.json`; the open dialog starts in the
      document's directory.
    - The optional example copy is now a build-time-checked CMake script
      (`src/GalahLab/copy-example.cmake`): removing `examples/GalahLab` no
      longer breaks `GalahLab-app` or `run-galahlab.bat`, even without
      reconfiguring.
    - Verified in the running apps (Roam): the background image renders once
      sized (and behind controls when first in the list), image elements move
      and resize in box mode, the Asset picker lists every image including an
      uppercase extension, a fresh Add creates a visible 100x100 control, the
      list keeps its scroll offset on selection, the save dialog suggests the
      open document's file, and `GalahLab-app` builds twice with
      `examples/GalahLab` renamed away.
  - **2026-12-24 (designer pass 3):**
    - Picking an image asset defaults the element's size to the bitmap's
      natural pixel size (through `IGraphics::LoadBitmap`), scaled down
      proportionally to fit the design canvas when it is larger than the
      canvas. Verified: `big.png` 1000x500 -> 420x210, `background.png`
      618x620 -> 420x421, `logo.png` 120x60 -> 120x60.
    - The LAYOUT EDITOR has UP/DOWN buttons for the selected element (shared
      `MoveSelectedUiElement` with the UI ELEMENTS tab), so draw order can be
      changed from either place; disabled at the list ends. Verified with two
      overlapping images: moving `blue` below `red` puts blue on top.
    - Changing an element's Type now rebuilds the form, so the image Asset row
      and the meter Right row appear immediately.
    - `examples/GalahLab` was confirmed removable: the user removed the echo
      example and the build still passes.
  - **2026-12-24 (layout clipping):** image elements may now be moved or
    resized past the canvas edge in the LAYOUT EDITOR (drag, resize and arrow
    nudge skip the canvas clamp only for `UiElementType::Image`; every other
    type still clamps to the canvas). Drawing is clipped to the canvas:
    `UiBinding::clipBounds` is passed to the shared factory (the lab preview
    uses its fitted frame, `galahhost` uses the editor bounds) and
    `UiImageControl` clips its bitmap/layer drawing with it;
    `UiLayoutControl::Draw` clips the element boxes to the frame too. Verified
    in the running lab: dragging the background image left gave X = -104 with
    the visible part clipped at the canvas edge in live and box modes, while
    dragging the Drive knob still clamped at X = 0.
    While checking the app capture it turned out `background.png` was never
    listed in Bin Chicken's `galah_add_product() RESOURCES`, so the embedded
    app had no image to draw; it is now embedded and the app shows the ibis.
- [x] **P7 - Presets and migration.** Default preset, preset browser, and a
  documented state version/migration path (including a DBLR v3 adapter when
  the product adopts this).
  - **2026-12-24 (implementation):**
    - **Preset model and storage** (`galahhost/ProductPresets.h/.cpp`): a
      preset is a name plus the `ProductState` shape (graph chunk + host
      parameter values in host order), stored as versioned JSON
      (`version`, `name`, `graph` from `galah/GraphJson.h`, `parameters`) in
      `<user config>/<manufacturer>/<product>/presets` (Windows
      `%APPDATA%\Koalatee Audio\Bin Chicken\presets`). `tests/test_product_presets.cpp`
      covers the JSON round-trip (including node ids, state and the disabled
      flag), version rejection, name sanitization, directory layout, listing,
      overwrite and delete.
    - **Default preset** is the document's defaults, captured when the product
      starts (`ProductPlugin::CaptureState()`), so it also resets structural
      graph state.
    - **Product chrome** (`galahhost/ProductPlugin.cpp`,
      `galahiplug/ProductChrome.h`, `galahiplug/PresetControls.h`): a full-width
      header with a centred preset dropdown in every format, and (standalone
      `APP_API` only) a footer with the CPU/latency readout on the left and the
      settings button on the right (moved from BinChicken's own editor code).
      Clicking the dropdown opens a searchable preset browser (filter field,
      list, "new preset name" + SAVE, two-step DELETE for the loaded user
      preset, CLOSE). The dropdown's mouse-up handler was fixed to not require
      `mod.L` (iPlug reports the left button already released on mouse-up, as
      the kit's other buttons assume), so the header field now opens the
      browser in the standalone app (verified with a real click + capture).
      Picking a row applies the state through the same restore
      path as host state, calls `DirtyParametersFromUI()` so a VST3 host's
      parameter view follows the preset (the hook iPlug documents for a custom
      preset mechanism), and updates the dropdown. A pure VST3 plugin has the
      same header/preset browser and shares the user preset folder with the
      app; only the standalone footer is absent.
    - **Theme-driven chrome sizing:** all chrome measurements live in
      `galahiplug::Theme::Chrome` (`Theme::chrome`), derived from the theme's
      type scale and padding by `Theme::ResetChrome()` (called by the default
      themes and `ApplyUiTheme`), so a theme change scales the chrome and no
      sizes are hard-coded in the chrome code.
    - **Lab placeholders:** the LAYOUT EDITOR preview (both live controls and
      box-drag mode) draws `galah::iplug::ProductChromePlaceholderControl`
      with the same geometry: a header placeholder with the centred PRESET
      field and, for products that list the `app` format, a footer placeholder
      with `CPU --%  -- ms` and the settings glyph. It ignores the mouse so
      box-drag editing still reaches the layout control underneath.
    - **Bin Chicken document:** the UI elements moved so nothing sits under
      the 36 px header or 28 px footer; `BinChicken.audition.galahlab.json` was
      regenerated from it with `make-audition.ps1` (it had been left at
      document version 2).
    - **State version/migration path:** recorded in
      `docs/design/state-versions.md` (product document v4, product descriptor
      v1, graph state v3, product state v1, preset file v1) together with the
      DBLR v3 adapter path. `LoadProductState` now distinguishes newer versions
      from unsupported ones and carries the migration switch.
    - **Verified:** `galah_tests` Release and ASan pass (1646 checks); Bin
      Chicken APP, VST3 and CLAP build; VST3 validator passes 47/47; CLAP
      state round-trip passes; window captures of the Bin Chicken app (header
      dropdown + footer readout/settings) and of GalahLab's LAYOUT EDITOR live
      preview and box mode (header/footer placeholders) were checked. With
      temporary startup hooks (removed afterwards) the preset modal was
      captured listing Default plus user preset files, and loading "Cold Black
      Metal" updated the dropdown and the Drive control to 42 dB. In Roam,
      the real UI flow was then driven in the standalone app: clicking the
      header dropdown opens the preset browser, typing a query filters the list
      (a non-matching query hid Default), SAVE wrote `My Pres.galahpreset` into
      the user folder and updated the dropdown, clicking the row reloaded it
      (Drive went back from 48 dB to 18 dB), and two-step DELETE showed
      `CONFIRM?`, removed the file and fell back to Default. The VST3/CLAP
      builds include the same fix but the editor was not opened in a DAW.
- [x] **P8 - Logic blocks.** Macros, parameter switches and bypass first;
  structural switches and the rest after the scope is settled.
  - **2026-12-21 (partial):** Macros are implemented for the first product:
    `Macro` carries a host range and default, `galah::ApplyMacro` fans a value
    out to its targets as offset + scale * value, `galahhost` registers macros
    after the exposed parameters, and the lab preview edits them live.
    Bin Chicken's Mix knob drives both mixer gains. Parameter switches,
    structural switches and the remaining logic blocks are open.
  - **2026-12-22 (partial):** Parameter routing landed: `switch` (one input
    gated into A/B outputs by a stepped parameter) and `router` (A/B into one
    output). Paired on the same parameter they are bypass or A/B without a
    topology change, and PDC aligns the branches - tested with a delayed
    branch.
  - **2026-12-22 (partial):** Structural switches landed in the model and
    compiler: `NodeDesc::enabled` (graph state v3; v2 loads as all-enabled) and
    a disabled node compiles to a port-matched silence processor that keeps its
    parameter entries in the namespace as inactive, so node indices, paths,
    store indices and saved state stay valid while the branch costs no
    audio-thread CPU. Validation treats those entries as inactive instead of
    stale. Still open: a lab toggle to disable a node, and disabling the
    inactive controls in the product UI.
  - **2026-12-24 (P8 completion, branch G11-P8):**
    - **Structural switch:** new node type `switch_structural` (same ports and
      `select`/`outputs`/`channels` parameters as `switch`). Its `select` is
      `RequiresPrepare`. `Compile` derives an effective enabled mask by
      walking from the graph's external inputs through active structural
      outputs only: nodes reachable only from inactive outputs compile to
      silence and keep their parameter paths as inactive. Manual
      `NodeDesc::enabled` stays the document flag and does not disable
      downstream on its own; graph chunk stays v3 (no new state field).
      `RuntimeGraph::IsNodeEnabled()` exposes the effective mask and the lab
      canvas dims structurally disabled nodes.
    - **Inactive UI controls:** `ProductRuntime::IsActive()` and the shared
      `galah::IsParameterActive`/`IsMacroActive` helpers report active state;
      `UiBinding`/`ProductUiBinding` carry a `parameterActive` predicate;
      `AttachUiElements` and `UpdateUiElementDisabled()` disable controls whose
      bound parameters are all inactive (galahhost refreshes after rebuilds, the
      lab preview after structural edits). A macro is active when any target is
      active.
    - **Document-driven on/off:** removed the implicit "Footswitch" host
      parameter, the always-on dry/wet bypass in `ProductPlugin` and
      `UiBinding::bypassParameter`. `footswitch`/`led` elements now bind through
      their ordinary `parameter` field to an exposed parameter or macro; a
      product with no bypass branch has no global on/off. Bin Chicken's
      document gained a dry/wet bypass branch (`mixer2` with a `bypass` macro)
      and binds its footswitch/LED to it. The lab preview plays the same graph
      (no separate lab bypass path).
    - **Button element:** `UiElement::action` (document version 5) plus
      `UiBinding::action`, rendered as `ActionButtonControl`; parameter-bound
      buttons use `FlagButtonControl`.
    - **Stereo:** processors gain a `channels` parameter (1 = Mono, 2 = Stereo;
      stepped + `RequiresPrepare`, default mono) with independent per-channel
      state; `ProductPlugin` passes up to 2 graph inputs/outputs instead of a
      mono input[0] path.
    - **New processors:** `noise_gate`, `compressor` (shared RMS soft-knee core
      with amount/attack/release/ratio/mix), `reverb` (Spring/Hall/Plate/Room/
      Chamber), `band_splitter` composite node (compiled `RuntimeGraph` from
      the SVF builder), `ir_stereo` registration, `nam_model` `lite` parameter,
      and NAM/IR registration in the standard registry when available.
    - **Tempo sync:** `tempo_sync` calculations accept `divisionSource`
      (an exposed parameter id or graph path) whose stepped value indexes its
      note labels (or the standard 1/4..1/16 table).
    - **Lab:** LOGIC tab authors macros (targets, range, default) and
      calculations; preview slot limit raised 32 → 128; structural state is
      shown on the canvas.
    - **Verified:** `galah_tests` Release and ASan pass (3887 checks); full
      `release` build; `ctest --preset release`; `clap_state_check` on
      `BinChicken.clap`; VST3 validator 47/47. Captured in Roam: Bin Chicken
      app renders and its footswitch toggles the LED; GalahLab LOGIC tab
      renders macros/calculations and adds a macro; structural switch preview
      dims/disables the inactive branch and switches it on selection; Bin
      Chicken's footswitch toggles the LED in the lab preview. Not covered
      interactively: hearing audio through the new processors (headless tests
      cover their output), and native DAW editor verification.
  - **2026-12-25 (usability rework on G11-P8, superseding the channels parameter
    and product logic sections above):**
    - **Layouts are derived from the graph, not toggled per node.**
      `GraphEndpoint` carries the external input layout (the lab "in" node shows
      a MONO/STEREO toggle; graph state v4 stores it, v2/v3 default to mono).
      `Processor::IsLayoutFlexible()` / `SetChannelLayout()` let `Compile()`
      propagate the widest incoming layout through wires and set every node
      before port validation and `Prepare()`; mono wires into a stereo flexible
      node are duplicated at input setup. Fixed-layout nodes (`downmix`,
      `upmix`, `nam_model`, `ir`, `ir_stereo`) still require an exact match and
      report a layout mismatch otherwise. The per-node `channels` parameter was
      removed from every processor and registry factory. `ProductPlugin` and
      GalahLab's preview are stereo-aware (up to 2 channels).
    - **Logic lives in the graph as nodes and control wires.**
      `GraphDesc::controlWires` connects a parameter output socket to a
      parameter input socket (`fromNode`, `fromParameter`, `toNode`,
      `toParameter`, `scale`, `offset`). Every node parameter has an input and
      output socket on the canvas; logic nodes are zero-audio-port processors
      that read their parameters and write `ParameterFlags::Output` parameters
      in a block-rate control pass (`RuntimeGraph::ProcessControl`, run before
      audio nodes in `RuntimeGraph::Process`, allocation free). Control wires
      compute `clamp(offset + scale * source, destination domain)`.
      Destination parameters have one source; control cycles and unknown
      endpoints are compile errors. Disabling a logic node skips its writes and
      outgoing wires.
    - **Logic node types:** `macro` (exposed `value` source), `scale_offset`,
      `math` (add/subtract/multiply/divide), `clamp`, `tempo_sync` (stepped
      1/4..1/32 with host tempo), `unit_conversion` (percent/linear/dB/Hz/kHz/
      samples/ms) and `select` (A/B). These replace the product-level
      `macros`/`calculations` sections: `ProductDescriptor` is version 2 and
      holds only exposed parameters, product metadata and the graph. Product
      document version 6 migrates v5 macros/calculations into logic nodes and
      control wires on load; the lab LOGIC tab was removed since logic is now
      edited in the graph.
    - **Bin Chicken:** its Mix and Bypass macros are `macro` logic nodes wired
      to the shaper/mixer gains; its 1/32 tempo sync is a `tempo_sync` node
      wired to the echo time; its footswitch/LED bind to the exposed `bypass`
      macro value.
    - **Standalone input toggle:** the standalone footer (APP_API only) gained a
      mic icon button left of the settings gear. It toggles whether
      `ProductPlugin` feeds both host input channels or only channel 1 (duplicated
      into a stereo graph), defaulting to stereo. It affects host input only;
      the graph's input layout stays as designed in the document. The choice is
      persisted per product in `<user config>/<manufacturer>/<product>/settings.json`
      (`galahhost/ProductSettings.h`, version 1).
    - **Verified:** `galah_tests` Release and ASan pass (3931 checks), full
      `release` build, `ctest --preset release`, `clap_state_check` on
      `BinChicken.clap`, VST3 validator 47/47. Off-screen captures (Den, no
      synthesized input): Bin Chicken app renders with LED lit and the new input
      icon in the footer; GalahLab opens Bin Chicken and reports `product ok`;
      GalahLab preview shows the footswitch/LED controls; a stereo-input
      document shows the STEREO toggle and runs; a control-wire document draws
      the macro node, parameter sockets, control wire label and delete
      affordance; GalahLab's structural switch preview still dims/disables the
      inactive branch (captured before the rework). Not covered interactively
      after the rework: clicking the new sockets/toggles and dragging a wire
      (Den mode; code paths covered by `GraphDocument` tests), clicking the
      standalone input button (settings codec covered by tests), and hearing the
      processors.
  - **2026-12-25 (UX rework pass 2, from user review):**
    - `macro` node type renamed to `value` (`ValueNode`, TypeId `value`); a
      value node whose `value` parameter is exposed shows the exposed
      parameter's name as its graph title.
    - Removed per-wire `scale`/`offset` mapping from `ControlWire`, the codec
      and the canvas. Control wires pass values through unchanged (clamped to
      the destination parameter's domain); mapping is an explicit
      `scale_offset` or `math` node. Graph state bumped to v5 (v4 wires still
      load; fields ignored).
    - Canvas usability: audio input ports moved to the top edge of a node and
      audio outputs to the bottom edge; control sockets stay on the left/right
      edges of each parameter row. Node heights now follow parameter rows only.
      Control wire edit pills and in-canvas text entry were removed.
    - Live values: `GraphCanvasControl::ReadLiveParameter` feeds every
      parameter field from the running graph; parameters written by a control
      wire or an `Output` parameter render read-only with their live value.
      GalahLab wires this to `mActiveGraph` and runs the control pass after
      canvas/parameter edits.
    - Exposed parameters are now named `value` nodes in the graph: exposing a
      graph parameter from the Parameters tab creates a `value` node wired to
      that parameter (unless it is already driven); exposing a `value` node's
      own `value` parameter binds that node directly instead of wrapping it in
      a second anonymous node. The tab's sidebar uses the exposed name.
      `Default` edits propagate into the value node and exposing starts from
      the node's current/live value. Removing an exposed parameter removes its
      value node (with control-wire and path-index maintenance in
      `GraphDocument::RemoveNode`; an entry whose own node was removed is
      dropped instead of pointing at the next node). The tab still holds all
      configuration (Id/Name/Group/Unit/Min/Max/Default/Skew) and shows the
      exposed parameter's target(s).
    - Bin Chicken migrated: all nine exposed parameters are named value nodes;
      the inverted Mix/Bypass gains go through explicit `scale_offset` nodes;
      the old `macro` node type and wire mapping are gone.
    - **Verified after pass 2:** `galah_tests` Release and ASan pass (3925
      checks), full `release` build. Off-screen captures: GalahLab graph shows
      named DRIVE/BIAS/LOW/HIGH value nodes, audio ports on top/bottom, control
      sockets at row sides; a live-value test document shows `scale_offset`
      output `1` and the driven `gain` field updating to `1 (100%)` read-only
      from its document default `0.5`; the Parameters tab lists named exposed
      parameters and the target (`gain_db.gain`); Bin Chicken app renders and
      runs with the migrated document. Not driven interactively after pass 2
      (Den mode): dragging new wires, clicking the in-node layout toggle, and
      hearing audio.
  - **2026-12-25 (Roam hands-on evaluation, branch G11-P8):** real mouse and
    keyboard input in the running app, building example graphs from the Logic
    palette:
    - **What the current logic nodes cover.** `value` + `scale_offset` (a
      0.5 value with scale 2 to `gain.gain` showed live `1 (100%)` and the
      driven gain field read-only), `math` (0.5 x 2 = 1), `unit_conversion`
      (50 percent -> 0.5 linear), `select` (A 0.25 / B 0.75, clicking A/B
      changed its out and the wired gain live), `clamp` (input 5, min 0,
      max 3 -> out 3, gain 3 (300%)), and `tempo_sync` (1/32 at the host
      tempo shows live ms) all work through control wires and update live.
      No new node type proved necessary for these products yet: boolean
      conditions (compare/and/not) can wait until a product graph needs a
      derived switch, and the existing audio `switch`/`switch_structural`
      nodes remain the path for routing/bypass. Explicit range mapping and
      arithmetic are already covered by `scale_offset` and `math`.
    - **Editing usability findings and fixes.** Adding nodes used to spawn
      every new node at the view centre offset only by the node count, so
      `value`, `unit_conversion`, `clamp` and `select` landed stacked and had
      to be dragged apart before their sockets were reachable. New nodes now
      spawn near the view centre in the nearest free spot that keeps node
      gaps and stays inside the canvas and off the graph boundaries
      (`GraphCanvasControl::SpawnPosition`); auto-created exposed value nodes
      use the same wider collision check. Control sockets were hard to hit
      (7 px target, 3 px dot): hit radius is 11 px and drawn radius 4 px.
      Dragging a wire from a socket left of or below its destination curled
      into a narrow hook between the nodes; backward control wires now arch
      around in a wide loop (`GraphCanvasControl::DrawWire`). Text search
      fields still filter only after Enter (`TextEntryControl` completes on
      Enter; iPlug2's native Windows edit does not report every keystroke),
      and the lab's document positions are not auto-laid-out beyond spawn
      placement.
    - **Verified:** `galah_tests` Release and ASan 3932 checks, 0 failures;
      full `release` build; `ctest --preset release`; `clap_state_check` on
      `BinChicken.clap`; VST3 validator on `BinChicken.vst3` 47/47. Captured in
      Roam with real input: fresh document, adding multiple logic nodes in the
      new free-spot positions, exposing an existing `value` node directly and
      exposing `gain.gain` (named VALUE/GAIN graph nodes), a live backward
      control wire from `value.value` to `gain.gain` arching below the node.
      Not verified interactively: audio output through the new logic graphs
      (headless tests cover values), host automation of an exposed value node,
      and the standalone product editor paths changed only in the shared
      canvas; the search-on-Enter behavior is a known limitation.
  - **2026-12-26 (exposure UX pass 4, branch G11-P8):** exposing was both
    implicit (clicking a graph parameter row immediately added it to the
    host) and hard to see on the graph canvas.
    - `GraphDocument::ExposureOf`/`ExposureOfPath` classify a parameter as
      `Direct` (its own path is exposed), `FromExposedSource` (driven by a
      wire from an exposed value), `FromLogic` (driven from unexposed logic)
      or `None`, with the exposed id and source path. Covered in
      `tests/test_ui_spec.cpp`; no state format change.
    - Parameters tab: clicking a graph parameter only selects and inspects
      it; exposing is an explicit `EXPOSE TO HOST` action shown when the
      selected parameter is internal. Other states explain themselves
      (`EXPOSED AS <id>`, `DRIVEN BY EXPOSED VALUE <id>`, `DRIVEN BY LOGIC
      <path>`), and exposed rows carry a pushpin icon and `EXPOSED` label.
      Selecting an exposed row or a parameter driven by it selects that
      exposed entry in the sidebar so the fields stay on one entry; a graph
      structure change now also requests a parameters-tab layout refresh.
    - Graph canvas: a value node whose `value` is directly exposed draws an
      accented header with a filled pushpin glyph and keeps its exposed
      name; unexposed value nodes stay plain.
    - **Verified:** `galah_tests` Release (3946 checks, 0 failures); full
      `release` build and `ctest --preset release`; ASan tests. Off-screen
      Den captures (no synthesized input): the graph canvas shows `DRIVE`
      accented with a pin and the unexposed `VALUE` node plain; the
      Parameters tab with an exposed entry shows pinned `EXPOSED` rows and
      the fields; a document with nothing exposed starts on the first graph
      parameter and explains it is driven by logic (the `EXPOSE TO HOST`
      button state still needs a manual click check). Not verified
      interactively in Den: clicking rows, pressing `EXPOSE TO HOST`, and
      remove/reorder actions.
  - **2026-12-26 (non-numeric logic values, branch G11-P8):** control wires and
    exposed parameters handle Boolean toggles and stepped choices instead of
    treating every value as a plain continuous number.
    - `galah/Parameter.h` adds `NarrowParameterDesc(desc, count)` and
      `SnapToDomain(desc, value)` (Boolean -> 0/1, Stepped rounded, clamped;
      non-finite falls back to the default) plus `operator~` for flags.
      `RuntimeGraph` precomputes each control wire's destination descriptor,
      narrowed from the sibling `countParameter` store value, and snaps writes
      through it; a `RequiresPrepare` destination reports only when its snapped
      value moves.
    - `Product.h` adds `HostParameterDomainOf`: Boolean is a Toggle (0/1 with
      Off/On fallback), a labelled stepped integer range is a Choice (labels
      truncated to the range, default clamped), everything else continuous.
      `ProductParameters` registers toggles with `InitBool`, choices with
      `InitEnum` (zero-based) or `InitInt` + display texts, and continuous
      values with `InitDouble`; stored values stay graph-native numbers.
      Exposed `flags`/`valueLabels` already round-trip through the product and
      document codecs, so no state version bump.
    - `ParameterField` treats Boolean as enumerated too and snaps typed values
      through `SnapToDomain`; `GraphCanvasControl` rebuilds directly-exposed
      `value` fields from the exposed domain, unit and labels (clearing labels
      on continuous entries and defaulting Boolean to Off/On) and snaps live
      display values.
    - GalahLab `ExposeParameter` copies the narrowed target domain, flags and
      labels, infers a bare `value` node's type/range/labels from agreeing
      destinations, and updates the value node when the default snaps. The
      Parameters tab shows `kind: Toggle: Off, On` / `Choice: ...` summaries and
      edits `Kind`/`Labels` alongside Min/Max/Default (clearing stray single
      labels, writing a changed direct-exposed default back to its value node).
      Preview host parameters mirror the same `HostParameterDomainOf` mapping
      through `IParam::Init`, replacing stale definitions and display texts on
      each layout.
    - **Verified:** `galah_tests` Release and ASan pass (4021 checks, 0
      failures: helper snapping/narrowing, control-wire snapping and
      RequiresPrepare behavior, switch output-count narrowing, domain
      classification and flag/label codec round-trips); full `release` build;
      `ctest --preset release`; `clap_state_check` on `BinChicken.clap`; VST3
      validator on `BinChicken.vst3` 47/47. Off-screen Den captures in
      `.agent/temp/G11-P8/boolean-choice-*.png` (demo documents
      `boolean-choice-demo.galahlab.json` and `boolean-choice-mode-demo`): the
      graph canvas shows the directly-exposed `BYPASS` value node as Off|On
      with On active and `MODE` as Dry|Warm|Lead with Warm active; the
      Parameters tab shows `kind: Toggle: Off, On` and `kind: Choice: Dry,
      Warm, Lead`; the Layout Editor preview renders the toggle at On, the
      choice strip at Warm and the LED lit. At that point not verified
      interactively in Den: editing Kind/Labels/Min/Max/Default fields,
      choosing another preview position, and host automation of a
      Boolean/Choice exposed parameter in a product (registration compiles;
      Bin Chicken's document exposes only numeric parameters).
    - **Roam interactive verification (2026-12-26):** drove GalahLab with real
      mouse/keyboard input on demo documents in `.agent/temp/G11-P8/`.
      - Parameters tab: selected exposed rows and graph parameters; exposed
        `waveshaper.oversample` (Stepped + RequiresPrepare) and confirmed it
        creates a named value node with `kind: Choice: 1x, 2x, 4x` and
        `DRIVEN BY EXPOSED VALUE`; exposed `noise_gate.enabled` (Boolean) and
        confirmed the new value node is `kind: Toggle: Off, On`, default `1`;
        edited `Labels` from 3 to 4 and saw `Max` follow and Default snap; edited
        `Kind` Choice -> Toggle (reset to Off/On) and Toggle labels to custom
        `Clean, Dirty`; typed an out-of-range Default and saw it snap; changed
        `Max` to `1` then `0` and saw Default snap to the new range; entered a
        single label and saw `kind: Number` with labels cleared; entered an
        invalid Skew and saw the header status report the validation error.
      - Graph canvas: clicked directly-exposed segmented fields (`BYPASS`
        Off/On, `MODE` Dry/Warm/Lead, `ENABLED` Off/On); values and wired
        targets updated live (`MODE Lead` -> `waveshaper.mode Cubic`,
        `BYPASS Off` -> `gain 0 (0%)`). With longer labels the field fell back
        to the current label; clicking it opened the popup menu (Clean/Dirty/
        Lead) and choosing Lead updated the wired target.
      - Preview: clicked the choice strip (`Lead`) and toggle (`Off` then `On`)
        and confirmed the active segment, lever and LED tracked the state; the
        changes showed up in the graph canvas when switching back. Edited
        labels in the Parameters tab and returned to Layout Editor: the
        preview rebuilt with the new labels and the live active position.
      - **Bug found and fixed:** after any layout rebuild (switching product
        tabs, metadata edits), newly attached parameter-bound preview controls
        started at normalized 0 instead of the live parameter value, so the
        preview showed Toggle Off / first choice / LED dark until clicked. The
        graph-mode Output gain slider had the same latent issue after a
        rebuild. GalahLab now calls `SendCurrentParamValuesFromDelegate()` once
        after attaching the preview controls and once after the graph-mode
        layout; re-verified the same flows above plus the Output slider.
      - **Other UX issues noted, not changed:** the `Labels` placeholder still
        says `comma-separated: Off, On` for Number/Choice entries; `Min`/`Max`
        stay editable for a Toggle and accept non-0/1 ranges without a hint;
        lowering `Max` below the label count leaves `Kind` reporting Choice
        with a single-value range that host registration treats as continuous
        (no mismatch warning); `Kind` is free text rather than a choice list.
      - **Final checks after the preview sync fix:** full `release` build;
        `ctest --preset release`. Release/ASan test counts, CLAP state check
        and VST3 validation above remain valid (GalahLab-only change).
    - **2026-12-26 (UX follow-up: parameter editor guards and cleaner graph
      wiring, branch G11-P8):** addressed the issues noted in the Roam pass and
      reworked the canvas connection geometry.
      - **Parameter editor consistency:** `Kind` is now a `MenuFieldControl`
        picker (Number / Choice / Toggle) instead of free text; the `Labels`
        placeholder follows the selected kind; Toggle locks `Min`/`Max` to the
        fixed 0/1 domain (disabled rows) and ignores programmatic min/max edits;
        Choice derives `Max` as `Min + labels - 1` (Max shown disabled, editing
        Min rounds it to an integer, choosing labels or Choice rounds Min and
        updates Max); a stepped parameter without two labels is classified
        Number, matching host registration, and single-label input clears to
        Number. This removes the Choice/continuous mismatch and nonsensical
        Toggle ranges.
      - **Canvas connection geometry:** audio inputs/outputs now sit on short
        stems above/below the node edges (drawn after the footer so an output
        socket is never covered), and control sockets sit on short stems outside
        the left/right edges. Parameter rows keep their 14 px inset, leaving a
        clear gutter between sockets and labels/value fields. Spawn collision
        padding, content bounds and usable view inset account for the outer
        stems.
      - **Wire routing and delete affordance:** a shared `RouteWire` builds a
        port-normal direct cubic when sampled samples clear every node (padded
        by clearance), otherwise routes on a sparse orthogonal lane grid around
        nodes with rounded corners and a turn penalty. The delete button is
        placed at the actual routed arc-length midpoint, so it cannot detach from
        a backward or routed wire. Only the hovered wire is highlighted and shows
        its delete control (proximity hit testing across wire paths); dense
        graphs (Bin Chicken) no longer carry an always-visible x on every wire.
        Boundary ports use the same stems/hover delete behavior.
      - **Latent crash fixed:** GalahLab's graph rebuild now collects retired
        graphs only when no crossfade is active (`mFadeRemaining == 0`), avoiding
        freeing the fading graph during a quick undo/rebuild observed while
        stress-testing wire deletion.
      - **Verified:** full `release` build (including ControlGallery); `ctest
        --preset release`; `clap_state_check` on `BinChicken.clap`; VST3 validator
        47/47. Roam UI checks: Kind menu picks Number/Choice/Toggle; Toggle
        shows disabled 0/1 Min/Max, deleting a label via Number placeholder clears
        labels; Choice Min change updates Max and disables Max; Default clamps to
        range; disabled Max ignores typing; graph shows no delete icons at rest,
        hovering a wire highlights it and shows a red delete button on the actual
        curve; deleting a control wire and the output boundary wire + Undo both
        work (4 rapid delete/undo cycles stayed alive); dragging a node reroutes
        both direct and orthogonal wires; Bin Chicken's dense canvas renders with
        external port stems and no inherited icon clutter (idle CPU 0). Control
        Gallery was rebuilt and its visible rows reviewed; its GraphCanvas row
        lies below the captured viewport and built with the updated description.
      - Screenshots in `.agent/temp/G11-P8/roam2-*`, `roam3-*` and
        `roam3-gallery-*`.
    - **2026-12-26 (exposed-parameter display formatting, branch G11-P8):**
      exposing a linear gain created a generated `value` node showing
      `0.5 %` while the gain node showed `0.5 (50%)`.
      - **Root cause and fix:** `ExposedParameter` had no display scale, so the
        generated value node copied only `unit` (%) and not the descriptor's
        `displayScale` (100 for linear gain/mixer gains and echo feedback/mix).
        `ExposedParameter` now carries `displayScale` (default 1.0),
        `ProductDescriptor` is version 3 and the product document version 7;
        older v2 descriptors / v6 documents load with `displayScale` 1.0 and
        newer versions are rejected (`docs/design/state-versions.md`).
        `ExposeParameter` copies the source parameter's scale and, for an
        existing exposed `value` node, infers unit and scale from agreeing
        destinations; `GraphCanvasControl` applies the exposed scale to
        directly-exposed value fields.
      - **Shared formatting:** `galah::FormatParameterValue` (headless) formats
        scaled values as `0.5 (50%)`, unscaled values as `440 Hz` or plain
        numbers, and ignores non-positive/non-finite scales. `ParameterField`,
        host registration (`ProductParameters`) and the GalahLab preview all
        use it. Continuous host and preview parameters now also apply the
        exposed `skew` as `ShapePowCurve(skew)` and a custom display function
        when `displayScale != 1`; the Parameters tab gained an editable
        `Scale` row that refreshes the canvas and preview.
      - **Verified:** full `release` build; `ctest --preset release`;
        `galah_tests` Release and ASan both 4050 checks, 0 failures (including
        `FormatParameterValue`, v2/v6 migration and v3/v7 validation checks);
        `clap_state_check` on `BinChicken.clap`; VST3 validator on
        `BinChicken.vst3` 47/47. Roam UI checks on `.agent/temp/G11-P8`
        demos: exposing `gain` creates a value node and both gain and value
        nodes show `0.5 (50%)`; opening and saving writes v7 with
        `displayScale: 100.0`; the Layout preview knob and slider show
        `0.5 (50%)`; editing Scale to 50 updates preview and value node to
        `0.5 (25%)` while the raw gain node stays `0.5 (50%)`; Skew 2 moves the
        knob dot/slider thumb to the 70.7% position while keeping the readout;
        exposing an existing value node wired to `gain` infers Unit `%` and
        Scale `100`. Not verified interactively: a DAW host's automation
        readout for a scaled/skewed parameter (host code mirrors the preview
        path and compiles; Bin Chicken exposes only unscaled dB/Hz values).
    - **2026-12-26 (Roam follow-up: shared readout and output exposure,
      branch G11-P8):** driving the committed build found two more metadata
      mismatches of the same family.
      - **Unscaled continuous readouts disagreed across views.** The
        Parameters-tab/formatter showed `18 dB`, but GalahLab's preview used
        IParam's range-derived precision (`18.000 dB`, `0.200`, `120.00 Hz`)
        and the host used step-derived precision (`18.00 dB`, `0.20`,
        `120.00 Hz`). Continuous host and preview parameters now always use
        the shared `galah::FormatParameterValue` display function, not only
        when `displayScale != 1`, so canvas fields, preview controls and host
        readouts agree (`18 dB`, `0.2`, `120 Hz`, `0.5 (50%)`). The unit is
        part of the formatted text, so the host/preview parameter label stays
        empty and is not duplicated.
      - **Output-only exposed parameters lost their `Output` flag.** Exposing
        a meter or logic output in the Parameters tab bound its path directly
        but stripped `ParameterFlags::Output` from the exposed entry (saved
        JSON had `flags: []`), so host registration treated it as an
        automatable input. `ExposeParameter` now preserves `Output`, keeps
        the declared neutral default instead of the live meter reading, and
        the GalahLab preview skips output-only entries when assigning
        host-style preview slots, matching `galahhost`'s host-index order.
        Meter elements still read exposed outputs by store index.
      - **Verified:** full `release` build; `ctest --preset release`;
        `galah_tests` 4050 checks, 0 failures; `clap_state_check` on
        `BinChicken.clap`; VST3 validator on `BinChicken.vst3` 47/47. Roam
        checks with real input: Bin Chicken's GalahLab preview now shows
        `18 dB`, `0.2`, `120 Hz`, `6000 Hz`, `4 dB`, `-20 dB`, `0.5`, `0.25`;
        dragging DRIVE moved it to `48 dB` and the graph canvas value node
        and driven `gain_db.gain` both showed `48 dB`; the Bin Chicken
        standalone app (galahhost ProductParameters path) showed the same
        formatted values and dragging DRIVE updated it to `48 dB` live. On
        `.agent/temp/G11-P8/meter-order-demo.galahlab.json`, exposing
        `meter.levelL` then `gain.gain` saved `levelL` with `flags:
        ["output"]` and default `0`, ordered before `gain`; the preview knob
        displayed `0.5 (50%)`, dragged to `9.67345 (967.345%)`, and the meter
        element rendered; reloading the saved document reported `product ok`.
        Not verified: a native DAW host's parameter display for output-only or
        scaled/skewed entries (standalone uses the same galahhost registration
        path; DAW hosts were not driven).
    - **2026-12-26 (UI element and canvas defaults, branch G11-P8):** a fresh
      product opened the layout editor at a 0x0 canvas and adding an element
      left it without a usable standard size for its type.
      - `UiSpec` now defaults to `960x640` (landscape 3:2, matching the design
        example and leaving room for a full control set while fitting a DAW
        editor window). `DefaultUiElementSize(type)` in `UiSpec.h/.cpp` defines
        the standard sizes: knob 100x100, slider 200x40, button 120x32,
        toggle 160x48, meter 80x140, label 200x28, panel 240x160, tab 200x32,
        footswitch 100x100, LED 40x40, image 160x100. `UiElement` defaults to
        the 100x100 knob size instead of 0x0.
      - GalahLab's add button places a new element at its standard size,
        centred (with stagger and clamped inside the canvas). Changing an
        element's Type applies the new type's standard size, keeps the old
        centre and clamps it inside the canvas; choosing the same type again
        leaves custom bounds untouched. `NewDocument()` now resets the whole
        document (including UI spec, product metadata and canvas) so a fresh
        project starts at the standard canvas instead of inheriting the
        previous product's design. No state schema or version changed.
      - **Verified:** full `release` build; `ctest --preset release`;
        `galah_tests` 4083 checks, 0 failures (new defaults and per-type size
        checks in `test_ui_spec.cpp`). Roam checks: a fresh project's UI
        element addition landed at X 430 / Y 270 / W 100 / H 100 on a 960x640
        canvas; switching Type to Slider resized it to 200x40 around the same
        centre (X 380 / Y 300), with the layout canvas rendering the 960x640
        design and chrome placeholders correctly; File > New on Bin Chicken
        cleared its UI/product and started at 960x640 with no stale elements.
        Not verified interactively: every remaining type's rendered control at
        its default size (all sizes and positive values are covered by tests;
        slider and knob were driven in the app).
    - **2026-12-26 (resizable left blocks, branch G11-P8; updated 2026-12-27):**
      the graph processor list and the product editor's EXPOSED / UI ELEMENTS
      / LAYOUT EDITOR left blocks shared a fixed 190 px width.
      - The shared left block is horizontally resizable by dragging a grip in
        the 8 px gap between the two rounded panels (with a horizontal resize
        cursor and an accent preview line while dragging). The width is
        clamped to 150 px minimum and half the body width (the main content
        keeps at least the other half), is kept in memory across mode/tab
        switches for the session, and persists across product-editor and graph
        mode switches.
      - **Live resize and overlay (2026-12-27):** the divider input is now a
        persistent control preserved across layout rebuilds, and each drag
        event synchronously re-lays out the content controls around it, so
        both sections resize live under the pointer instead of only on mouse
        release. A separate full-body visual overlay is recreated above all
        content (and below modals) on every layout pass, so the accent bar and
        grip are no longer clipped behind panels or product chrome while
        dragging.
      - **Verified:** `GalahLab-app` rebuilt successfully; `ctest --preset
        release` and `galah_tests` still pass (4083 checks, 0 failures). Roam
        checks on the first pass: dragged the graph divider from 190 px to
        ~310 px and the processor list, search field, output slider and graph
        canvas resized cleanly; in Bin Chicken's product editor dragged EXPOSED
        from 190 px to ~300 px, then switched through UI ELEMENTS and LAYOUT
        EDITOR with the wider block preserved in both and the preview
        re-fitting its content correctly; dragging to the far right clamped at
        half the body width and dragging far left clamped at 150 px; the width
        also carried across a product-editor-to-graph-mode switch. After the
        live-resize/overlay change, verified an off-screen Den capture of the
        layout editor (static layout and grip intact); the live drag itself was
        not re-driven interactively because the follow-up was in Den mode and
        needs a Roam/manual check. Not verified visually: the platform resize
        cursor glyph while hovering. Sidebar width is a session UI preference,
        not part of the document state (no schema change).
    - **2026-12-27 (dark-mode knob indicator track, branch G11-P8):**
      `DialKnobControl` drew its ring, dot, label and value from the Theme but
      passed `DEFAULT_STYLE` to iPlug's `IVKnobControl`, whose `kX1` track-arc
      color defaults to black (`DEFAULT_X1COLOR`). In dark mode the indicator
      arc on the outside of the knob was therefore black instead of following
      the theme. `DialKnobControl::ThemedStyle` now also sets `kX1` to
      `theme.dimText` (the Control Gallery's knob row had a manual workaround
      for the same issue). Verified with a full `release` build, `ctest
      --preset release` (4083 checks, 0 failures), CLAP state round-trip, and
      an off-screen Den capture of the dark product layout editor showing the
      arc in the theme's muted stroke color. No schema change.

## Open questions

None right now.

## Resolved questions

- **Switch node switching:** hard-gated, no crossfade (2026-12-23). The
  `switch`/`router` pair is the shape for bypass and A/B; a click on a hot
  signal is accepted as pedal behaviour.

- **Product document placement:** split by library, one document file. `galah`
  owns the headless `ProductDescriptor` (graph, exposed parameters, macros,
  calculations, product metadata) with its codec and validation;
  `galahiplug` owns the editor half (node positions and the UI spec). The app
  joins both when it reads or writes the file.
- **Logic blocks:** control/routing elements rather than DSP, now graph nodes:
  parameter switches (`switch`/`router`), structural switches
  (`switch_structural`), and a control layer (`controlWires`) connecting
  parameter sockets, with logic node types (`macro`, `scale_offset`, `math`,
  `clamp`, `tempo_sync`, `unit_conversion`, `select`). A boolean parameter
  driven by a UI switch can still bypass parts of the graph through audio
  switch nodes; logic nodes cover control/derived values.
- **Structural switches:** allowed in products, mainly for CPU savings on large
  multi-branch graphs (Dropbear Loader's amp/IR chain). Saved state is one
  document with enabled flags per node: a disabled branch keeps its parameters
  and layout, the runtime runs it as silence with its parameter entries
  inactive (indices never shift), and the switch rebuilds through the handoff
  (crossfade, latency update, never on the audio thread).
  Exposed parameters in a disabled branch report inactive rather than stale,
  and the UI elements bound to them disable themselves. The flag lives on
  `NodeDesc` with a documented graph chunk v3.
- **Calculation inputs:** tempo and sample rate first; transport state, time
  signature or playhead only when a named kind needs them.
- **Calculation updates:** evaluated per block in the DSP (the app's
  `ProcessBlock`), not on the UI thread - a plugin can run without an editor,
  and tempo arrives on the audio thread. The UI may evaluate too, but is never
  required.
- **Calculation kinds:** named kinds for now; an expression language only if a
  real product asks for a formula that does not fit.
- **Runtime descriptor:** runtime-loaded for the dev loop, embedded for
  shipping - `galah_add_product()` already embeds it, so a distributed plugin
  carries its descriptor in the binary.
- **UI designer:** full WYSIWYG is the agreed direction - direct manipulation
  in the preview (P6) is in scope, not only form-based editing.
- **Host automation:** the exposed entry's range, default and unit come from
  the document and its skew becomes the host parameter's shape; macros appear
  to the host as one parameter with their targets hidden.
- **Assets:** the product's `resources/` folder is a development input: the lab
  loads the files from disk next to the document. `galah_add_product()` embeds
  every file listed in `RESOURCES` as data in the binary - fonts under their
  file stem, images under their file name - and the wrapper loads them by name,
  so nothing is deployed loose next to the binary and the resource compiler is
  not involved. (2026-12-23: this replaced the earlier `main.rc` font embedding.)
- **Manifest:** none. The product document carries the ids, version, formats
  and asset references, and `galah_add_product()` validates the metadata at
  configure time.

## Risks

- Host parameter limits and dynamic parameter counts across formats.
- Stable ids versus graph edits: a deleted node strands exposed parameters.
- State format creep: three nested versions (document, descriptor, graph
  chunk) need one clear migration story.
- Designer scope: a WYSIWYG editor can swallow the whole project; keep the
  spec declarative and the preview honest.
- Two UI builders (lab preview and galahhost) drifting; share the mapping.

## Acceptance

- A graph designed in the lab, with two exposed parameters and one knob and
  one toggle in the UI, packages into a standalone app that sounds the same
  as the lab and round-trips its state.
- The same document builds a VST3 whose exposed parameters automate and
  whose state reloads unchanged.
- No graph code is written for the product: the document is the only
  difference between two products.
