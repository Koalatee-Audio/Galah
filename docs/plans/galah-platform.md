# Galah platform plan

**Status:** planned, not started (skeleton only).
**Created:** 2026-12-16.
**Basis:** architecture discussion on 2026-12-16 about splitting Dropbear
Loader's DSP and UI into reusable libraries.
**Rules:** root `AGENTS.md` in this repository.

## Goal

Turn the internals of Dropbear Loader into a reusable platform:

- **`galah`** - a headless graph of sound transformations with explicit ports,
  wires, mixers, latency compensation and graph state.
- **`galahui`** - reusable iPlug2 controls and transformation views.
- **`galahost`** (later) - a mostly generic wrapper that turns a graph preset
  plus a UI skin into an app/VST3, so a pedal, a rack unit or an amp+pedal
  combo can ship as its own product.

Dropbear Loader keeps shipping while its internals are replaced piece by piece.

## Vocabulary

- **Transformation / Processor** - a unit with N audio inputs and M audio
  outputs (mono or stereo ports), its own parameters and optional latency.
- **Wire** - a connection from one output port to one input port.
- **Mixer** - a transformation that combines several inputs into one output
  with gain/pan/EQ and an explicit channel policy (mono/stereo downmix).
- **Graph** - a directed acyclic set of transformations and wires; a graph is
  itself a transformation (composite).
- **Description / runtime** - the editable graph model on the UI thread versus
  the compiled graph used by the audio thread.

## Repository split

| Project | Contents | Depends on |
|---|---|---|
| `Koalatee-Audio/Galah` | `galah`, `galahui`, later `galahost` | iPlug2 (UI only) |
| `Koalatee-Audio/Dropbear-Loader` | product shell, state, presets, editor, pedals | Galah |

Rule: product code never leaks back into Galah. The DSP library stays
headless; `galahui` is the only place that may include iPlug2/IGraphics.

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
   flattened parameter namespace for UI and host exposure.
6. **State model** - a versioned graph chunk: node type ids, parameters,
   wires and layout. Composite graphs nest their children's state.
7. **Composition and recursion** - a pedal is a subgraph; a product is a
   bigger subgraph.
8. **Invalid input** - cycles, unconnected ports and channel mismatches are
   rejected at compile time with a diagnosable error.

## Non-goals (v1)

- No feedback loops (a delay node can implement one later).
- No control-rate/CV modulation graph.
- No plugin-host integration in `galah` (that is `galahost`).
- No UI, drawing or geometry in `galah`.

## Migration phases

- [ ] **G0 - Contracts and skeleton.** Define the processor/port/graph
  interfaces, keep a green build, and review the contract before writing DSP.
  - **2026-12-16:** first draft in `docs/design/processor-contract.md`:
    `AudioBlock.h`, `Port.h` and `Processor.h` are implemented, with a trivial
    gain processor in the tests. Parameters, state and graph compilation are
    proposed in the note and await review.
- [ ] **G1 - Graph runner.** DAG evaluation, buffer allocation, PDC and tests
  with trivial processors (gain, delay, mixer, splitter).
- [ ] **G2 - Wrap existing DSP.** Adapt `IEffect`, the band splitter and the
  NAM/IR chain behind the contract; add golden tests against current renders.
- [ ] **G3 - Adopt in Dropbear Loader's FX chain.** Port `EffectChain` first
  because it is already a graph.
- [ ] **G4 - Adopt one band path.** Move band, IR and reverb processing onto
  the graph and keep the DBLR v3 state format through adapters.
- [ ] **G5 - Extract GalahUI.** Move reusable controls out of the product into
  `galahui`.
- [ ] **G6 - Pedal library and product wrapper.** `galahost` plus the first
  generated product.

Each phase must leave Dropbear Loader shippable; never a big-bang rewrite.

## Open questions

- Is `Processor` or `Transformation` the public name? (`Processor` is the
  current default; `Transform` is the short form.)
- How much of the parameter surface does a product expose to the host, and how
  do dynamic graph parameters map to iPlug2's fixed compile-time count?
- Does `galahui` stay a second target in this repository or become its own
  repository once it has a second consumer? (Current default: same repo.)
- Sample-accurate automation or per-block parameter updates only?

## Risks

- PDC across parallel paths, resampling latency and per-band split alignment.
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
