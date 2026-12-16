# Processor contract (G0 draft)

**Status:** draft for review, 2026-12-16. No DSP yet.
**Plan:** [`docs/plans/galah-platform.md`](../plans/galah-platform.md).

## Scope

This is the first pass at the core contracts: ports, block processing, latency,
lifecycle and invalid input. Parameters, graph state and graph compilation are
proposed here but not implemented yet.

## Implemented in this draft

- `galah/AudioBlock.h` - `Sample` alias and a planar, non-owning audio view.
- `galah/Port.h` - `ChannelLayout` (mono/stereo; the value is the channel count).
- `galah/Processor.h` - port declarations, `Prepare`/`Reset`, latency and the
  audio-thread `Process`.
- `galah/Graph.h` - `NodeId`, `NodeDesc`, `Wire`, `GraphDesc`, `GraphError` and
  `ValidateGraph` (endpoints, port indices, duplicate inputs, cycles).
- `tests/test_processor.cpp` and `tests/test_graph.cpp` - a trivial gain
  processor and the validation cases run against the contracts.

## Decisions in this draft

1. **Sample type is `double`.** It matches the product's `iplug::sample` and
   the NAM inference core. `using Sample = double;` is the only place to change
   it, so a float build can become an option later.
2. **The graph owns buffers; processors get views.** `AudioBlock` carries
   channel pointers and a frame count. A processor never allocates in `Process`.
3. **Ports are explicit.** N inputs and M outputs, each with a declared channel
   layout, in a fixed order. The graph validates connections against them.
4. **Lifecycle is split.** `Prepare`/`Reset` run off the audio thread and may
   allocate; `Process` runs on it and must not allocate, lock, log or touch
   files. `LatencySamples()` is meaningful after `Prepare`.
5. **A processor is deterministic** for a given input and parameter state.

## Proposed, not implemented

### Parameters

- Each processor type declares `ParameterDesc` entries: stable string id,
  display name, range, default, unit and flags.
- Values live in a graph-owned store (`std::atomic<double>` per parameter
  instance). A processor reads its values at the start of each block and
  smooths internally where a jump would click.
- The product flattens the graph's parameters into host parameters with stable
  path-based ids, and the UI binds to the same ids through `galahui`.

### State

- Per node: type id, node version, parameter values and any opaque inner state
  (for example an IR file path).
- Per graph: a versioned chunk containing the node list, wires, mixer settings
  and layout. Composite graphs nest their children's chunks.
- Never reinterpret an old chunk; bump the version and migrate.

### Graph description and runtime

The description types are implemented in `galah/Graph.h`: `NodeId` (an index
into `GraphDesc::nodes`), `NodeDesc` (type id plus parameter values), `Wire`
(output port to input port) and `GraphDesc`. `ValidateGraph` rejects unknown
endpoints, negative port indices, a second wire into one input port, and
cycles (Kahn's algorithm reports one node on a cycle).

Still proposed for G1:

- `Compile(const GraphDesc&, const ProcessorRegistry&)` returns either a
  `RuntimeGraph` or diagnostics: unknown types, out-of-range ports and
  channel-layout mismatches on top of the structural checks.
- `RuntimeGraph` is immutable: topological order, per-node buffer assignment by
  liveness analysis, PDC delays and the processor instances. Edits build a new
  one and swap it atomically behind a lock-free handoff.
- A graph itself implements `Processor`, so a pedal or a product is a
  composite node.

### Latency compensation

- Each node reports its latency; each wire accumulates the latency of its
  source path.
- At every mixer input, delay shorter paths so all contributions to a node
  input share the same latency.
- The graph reports the maximum path latency to the host.
- A processor whose latency can change must require a new `Prepare` and a graph
  rebuild.

### Invalid input

- Rejected at compile time: cycles, unknown processor types, port or channel
  mismatches, wires into a node that does not exist.
- Unconnected inputs are allowed and read as silence (documented and tested).
- Implemented today by `ValidateGraph`: unknown endpoints, negative port
  indices, duplicate wires into one input port, and cycles. Type and layout
  checks arrive with the registry in G1.

## Resolved questions (2026-12-16)

| # | Question | Decision |
|---|---|---|
| 1 | Core type name | **`Processor`**; "transformation" stays the prose concept |
| 2 | Sample type | **`double`** - matches iPlug2's sample here and the NAM/matching precision; revisit after profiling |
| 3 | In-place processing | **Out-of-place** graph-owned buffers for v1 |
| 4 | Aliasing | **Forbidden**; assert in debug builds |
| 5 | Parameter storage | **Graph-owned atomics**, read once per block by the processor |
| 6 | Error handling | **Diagnostics from `Compile`**, `Process` never throws |
| 7 | Port kinds | **Audio only** in v1; control/CV later |
| 8 | Downmix | **Average** stereo to mono by default, documented and tested |
| 9 | State encoding | **Versioned binary chunk**, JSON only as a debug dump |
| 10 | Parameter-to-UI mapping | **`galahui`**; `galah` never includes a UI header |

## Framework note (resolved 2026-12-16)

`galah` does not depend on iPlug2; only `galahui` and the product wrapper bind
to a UI framework. The project stays on iPlug2 for now:

- iPlug2 here is permissive (zlib-style) and MIT-compatible; its
  `iplug::sample` is `double` in this build (`SAMPLE_TYPE_DOUBLE` default).
- JUCE is GPL/AGPL or commercial, which conflicts with the MIT goal unless a
  licence is bought.
- `Sample` stays `double` in `galah` to match the product and the NAM core;
  the alias is the single place to change it if profiling ever favours float.

## Next

After review: G1, the graph runner with trivial processors (gain, delay,
mixer, splitter), buffer assignment and PDC tests.
