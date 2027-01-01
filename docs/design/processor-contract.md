# Processor contract

**Status:** current contract, reviewed 2026-12-31. This file records the
implemented processor/node/parameter contract only; proposals, phase status and
next work belong in `docs/plans/` and `docs/plans/backlog.md`.
**Architecture/current state:** [`architecture.md`](architecture.md).
**Format registry:** [`state-versions.md`](state-versions.md).
**UI element lookup:** [`ui-elements.md`](ui-elements.md).

## Scope

This is the core contract: ports, block processing, latency, lifecycle, graph
compilation and invalid input. Parameters, state encoding and the lock-free
handoff are implemented and documented below.

## Implemented

- `galah/AudioBlock.h` - `Sample` alias and a planar, non-owning audio view.
- `galah/Port.h` - `ChannelLayout` (mono/stereo; the value is the channel count).
- `galah/Parameter.h` - `ParameterDesc`, `ParameterInfo` and the graph-owned
  `ParameterStore` of atomic values.
- `galah/Processor.h` - port declarations (with optional editor-facing port
  names), parameter declarations, `Prepare`/`Reset`, latency, known audible
  tail (`TailSeconds()`, 0 by default), load diagnostics
  (`SetDiagnostic()`/`Diagnostic()`) and the audio-thread `Process`.
- `galah/Graph.h` - `NodeId`, `NodeDesc`, `Wire`, `GraphEndpoint`, `GraphDesc`,
  `GraphError`, `CyclePolicy` and `ValidateGraph` (endpoints, port indices,
  duplicate inputs, and cycles when the policy rejects them).
- `galah/ProcessorRegistry.h` - type id to factory mapping used by `Compile`.
- `galah/Chain.h` - linear chain description helper.
- `galah/Mixer.h` - summing mixer with per-input gains, the stereo-to-mono
  downmix node (averaging, per decision 8) and the mono-to-stereo upmix.
- `galah/Routing.h` - stereo split/merge and equal-power pan processors.
- `galah/Modulation.h` - audio-rate LFO, envelope follower, VCA and modulated
  fractional delay; `SvfProcessor` has an optional `Mod` input and `AllPass`
  mode.
- `galah/Smoothing.h` - linear parameter ramp used to de-click changes.
- `galah/LevelCalibration.h` - deterministic pink-noise calibration probe
  (3 s, shared left seed, decorrelated stereo right), tail sizing, streaming
  meter (RMS/power level, BS.1770-style K-weighted gated loudness with 400 ms
  blocks/100 ms hop, 4x oversampled peak with tail flush, latency discard,
  optional Level window) and gain rules (`target - measured`, `max_gain_db`,
  `ceiling_db - peak_db`, `-60 dB` floor; default ceiling 0 dB). Level
  averages the probe plus any known slice tail, excluding minimum silent tail
  padding; loudness and peak cover the full rendered tail. Stereo averages
  channel power for level and loudness and takes peak as the channel maximum.
- `galah/LevelCalibrationNodes.h` - `LevelProbeProcessor` (`level_probe`) and
  `LevelNormalizeProcessor` (`level_normalize`) calibration nodes, their
  parameter/output descriptors and the compile-time `probe` node-reference
  validation; unit-tested by `tests/test_level_nodes.cpp`.
- `galah/GraphCalibration.h` - headless synchronous slice calibration service.
  `CalibrateGraph(graph, live, registry, setup)` resolves every
  `level_normalize` node's `probe`, extracts the forward/backward-reachable
  slice, copies current parameter values and effective enabled state, drops
  control wires and boundary-crossing wires, compiles/prepares/renders a
  scratch graph with the same registry at the live resolved layouts, freezes
  current inner-normalizer gains bottom-up, and returns per-node
  `gainDb`/`measuredDb`/`peakDb`/`clamped`/`fingerprint`/`error` results.
  `ComputeCalibrationFingerprint()` hashes slice node types/stable ids,
  sound-affecting parameters, state/file paths, subgraph paths, effective
  enabled flags, resolved ports/layouts, internal wiring, target settings and
  `ProcessSetup`, excluding names, positions and the target's own `gain_db`.
  Diagnostics name the affected `level_normalize` node; nested dependency
  cycles and failed inner normalizers produce per-node errors. Each result
  lists `innerNormalizerIds` for nested normalizers inside its slice, and the
  optional final `cancelled` callback lets a UI job stop between render blocks.
  Unit-tested by `tests/test_graph_calibration.cpp`.
- `galah/RuntimeGraph.h` - `Compile` diagnostics and `RuntimeGraph`, which is
  itself a `Processor`: dependency-order evaluation (strongly connected
  components run sample by sample), liveness-based buffer reuse, PDC delay
  lines and graph-level inputs/outputs. After compilation it exposes read-only
  per-node port counts, resolved input/output layouts, known tail seconds,
  effective enabled state and captured processor load diagnostics
  (`GetNodeInputPortCount`, `GetNodeOutputPortCount`, `GetNodeInputLayout`,
  `GetNodeOutputLayout`, `GetNodeTailSeconds`, `GetNodeDiagnostic`,
  `IsNodeEnabled`), plus `TailSeconds()` (max child tail).
- `tests/test_processor.cpp`, `tests/test_graph.cpp` and
  `tests/test_graph_runner.cpp` - a trivial gain processor, the validation
  cases and the runner tests with gain, delay, mixer and splitter processors.

## Processor vocabulary

Every DSP capability is a small `Processor`; a pedal or product is a graph that
chains them. A document names a node by the registry id stored in
`NodeDesc::typeId`, which is the processor's `TypeId()`: `MixerProcessor`
reports `mixer2`/`mixer4` for its configured input count.

| Processor | `TypeId()` | Ports | Parameters | Notes |
|---|---|---|---|---|
| `LinearGainProcessor` | `gain` | 1 in, 1 out (layout derived: mono or stereo) | `gain` - linear amplitude, shown as % | 10 ms smoothing |
| `DecibelGainProcessor` | `gain_db` | same | `gain` - dB | 10 ms smoothing |
| `LevelProbeProcessor` | `level_probe` | 1 in, 1 out (layout derived) | none | zero-latency bit-identical passthrough marker; a `level_normalize` node's `probe` references its stable node id |
| `LevelNormalizeProcessor` | `level_normalize` | 1 in, 1 out (layout derived) | `probe` (node id of a `level_probe` in the same graph; validated by `Compile`), `input_target_db` (-60..0, dB, default -12), `output_target_db` (-60..0, dB, default -12), `max_gain_db` (0..60, dB, default 24), `ceiling_db` (-24..0, dB, default 0), `metric` (stepped: Level, Loudness), `auto_recalibrate` (Boolean Off/On), `gain_db` (-60..60, dB, default 0), `measured_level_db` (dB, `Output`), `measured_peak_db` (dB, `Output`), `gain_clamped` (Boolean, `Output`) | zero latency; applies `gain_db` with 10 ms linear smoothing; `Compile` rejects a `probe` that is not an existing `level_probe` node id in the same graph; exposes action slot `calibrate` for `exposed_action` wires; the output parameters hold the last calibration result for meters/readouts |
| `SvfProcessor` | `svf` | 2 in (audio, optional `Mod`) -> 1 out (layout derived) | `mode` (stepped: LP, HP, BP, notch, peak, bell, LP shelf, HP shelf, All-Pass), `frequency` (Hz), `q`, `gain` (dB), `mod_depth` (octaves, -8..8; default 0) | one filter stage; a band-pass is an HP -> LP composite; `Mod` shifts frequency as `frequency * 2^(mod * mod_depth)`, clamped to [0.001 Hz, 0.499 * sampleRate] and recomputed per sample; an unconnected `Mod` (or `mod_depth = 0`) follows the original unmodulated path bit for bit |
| `WaveshaperProcessor` | `waveshaper` | 1 in, 1 out (layout derived) | `mode` (stepped: Soft, Hard, Cubic, Fold, Diode, Tube, Rectify), `oversample` (stepped: 1x, 2x, 4x; `RequiresPrepare`) | curve as data; existing Soft/Fold/etc. indices and output unchanged; Diode is asymmetric exponential clipping, Tube algebraic saturation and Rectify full-wave rectification; reports 16 or 24 samples of latency at 2x/4x |
| `BiasProcessor` | `bias` | 1 in, 1 out (layout derived) | `bias` - DC offset, unbounded | 10 ms smoothing; pair with `dc_block` after a nonlinearity |
| `DcBlockerProcessor` | `dc_block` | 1 in, 1 out (layout derived) | `frequency` (Hz, default 10) | one-pole high-pass |
| `NoiseGateProcessor` | `noise_gate` | 1 in, 1 out (layout derived) | `enabled` (boolean), `threshold` (dB, -90..0), `attack` (ms), `close_fade` (ms), `detect_smooth` (ms), `hold` (ms), `hysteresis` (dB), `gain` (0..1, `Output`) | downward-expander gate; linked detector across channels; `gain` publishes the block-rate gate gain for meters/control wires; zero latency |
| `CompressorProcessor` | `compressor` | 1 in, 1 out (layout derived) | `amount` (%), `attack` (ms), `release` (ms), `ratio`, `mix` (%), `gain_reduction` (dB, `Output`) | feed-forward RMS compressor with soft knee and coupled makeup; `gain_reduction` publishes block-rate reduction after Mix (excluding makeup) on the loudest channel; zero latency |
| `ReverbProcessor` | `reverb` | 1 in, 1 out (layout derived) | `mode` (stepped: Spring, Hall, Plate, Room, Chamber), `reverb` (%), `decay` (0..100%, default 50), `damping` (0..100%, default 50), `pre_delay` (0..200 ms, default 0), `low_cut` (0..1000 Hz, default 0) | 4 damped combs + 2 allpasses adding wet on top of dry; `decay`/`damping` at 50 keep each mode's original character (defaults preserve existing renders); `pre_delay` delays the wet path and `low_cut` removes lows from the reverb input; zero latency; reports a conservative -60 dB comb decay plus pre-delay as `TailSeconds()` |
| `SampleDelayProcessor` | `delay` | 1 in, 1 out (layout derived) | `delay` (samples, stepped, `RequiresPrepare`; max at construction) | reports its delay as latency and as a feedback break |
| `MillisecondDelayProcessor` | `delay_ms` | 1 in, 1 out (layout derived) | `delay` (ms, `RequiresPrepare`; max at construction) | converted at the project sample rate |
| `EchoProcessor` | `echo` | 1 in, 1 out (layout derived) | `time` (ms, max at construction; 2000 ms in the registries), `feedback` (%), `mix` (%), `damping` (%) | musical delay: reports zero latency, crossfades a time change instead of clicking or shifting pitch; damping (0..100, default 0) low-passes the feedback path so repeats darken (0 is an exact bypass) |
| `SwitchProcessor` | `switch` | 1 in, N out (N = 2..8, layout derived) | `select` (stepped: A..), `outputs` (2..8, `RequiresPrepare`: N at construction) | parameter switch: gates the input into one output, all outputs stay live; paired with `router` it is bypass or A/B |
| `SwitchProcessor` | `switch_structural` | 1 in, N out (N = 2..8, layout derived) | `select` (stepped: A.., `RequiresPrepare`), `outputs` (2..8, `RequiresPrepare`) | like `switch`, and nodes reachable only from unselected outputs compile to silence with inactive parameters |
| `RouterProcessor` | `router` | N in, 1 out (N = 2..8, layout derived) | `select` (stepped: A..), `inputs` (2..8, `RequiresPrepare`: N at construction) | chooses one input; PDC aligns all |
| `MixerProcessor` | `mixer2`/`mixer3`/`mixer4` | N in, 1 out (layout derived) | `gain0`..`gain<N-1>` - linear amplitude, % | port count fixed at construction |
| `BandSplitterProcessor` | `band_splitter` | 1 in, 3 out (Low, Mid, High; layout derived) | `split_mode` (stepped: 1/2/3 bands), `alignment` (stepped: BW2, LR2, LR4), `low_hz`, `high_hz` (all `RequiresPrepare`) | composite node: internally a compiled `RuntimeGraph` of `svf`/`gain` nodes from `MakeBandSplitterGraph`; zero latency |
| `DownmixProcessor` | `downmix` | stereo in, mono out | none | averages the channels |
| `UpmixProcessor` | `upmix` | mono in, stereo out | none | duplicates into both channels |
| `StereoSplitProcessor` | `stereo_split` | stereo in -> 2 mono out (0 = `L`, 1 = `R`) | none | fixed layout; splits channels into independent mono wires |
| `StereoMergeProcessor` | `stereo_merge` | 2 mono in (0 = `L`, 1 = `R`) -> stereo out | none | fixed layout; rebuilds stereo from independent channels (inverse of `stereo_split`) |
| `PanProcessor` | `pan` | mono in -> stereo out | `pan` (-1..1, default 0) | fixed layout; equal-power law `angle = (pan + 1) * pi / 4`, left = cos(angle), right = sin(angle) (centre ~-3 dB, constant power); 10 ms smoothing |
| `LfoProcessor` | `lfo` | 0 in -> 1 mono out | `waveform` (stepped: Sine, Triangle, Square, Saw Up, Saw Down, Sample & Hold), `rate` (0.01..1000 Hz), `phase` (0..360 deg) | fixed mono; audio-rate modulation source in -1..1; deterministic sample-and-hold; phase advances per sample |
| `EnvelopeFollowerProcessor` | `envelope_follower` | 1 in -> 1 out (layout derived, same layout) | `mode` (stepped: Peak, RMS), `attack` (ms, 0..10000), `release` (ms, 0..10000), `gain` (%), `level` (linear, `Output`) | smooth positive modulation from input level; independent per-channel detector state; `level` publishes the block-rate envelope (after gain) of the loudest channel; zero added latency |
| `VcaProcessor` | `vca` | 2 flexible in (signal, `Mod`) -> same-layout out | `depth` (linear/%, unbounded, default 1), `bias` (linear/%, unbounded, default 0) | `out = in * (bias + depth * mod)`; 10 ms smoothing of depth/bias; unconnected `Mod` reads 0 (default bias 0 silences; bias 1 passes through) |
| `ModDelayProcessor` | `mod_delay` | 2 flexible in (signal, `Mod`) -> same-layout out | `time` (ms, 0..2000 max at construction), `depth` (ms, 0..200 max at construction), `feedback` (0..0.95, %), `mix` (0..1, %) | fractional linearly interpolated reads, per-channel rings allocated in `Prepare`, 10 ms smoothing; read time `time + depth * mod` clamped to [1 sample, capacity - 2]; reports zero latency; `FeedbackBreakSamples()` is 0 when `mix < 1`, else the floor of `max(1, time - depth)` at the prepared rate (1 before `Prepare`) |
| `OscillatorProcessor` | `oscillator` | 1 optional `Mod` input -> 1 mono out | `waveform` (stepped: Sine, Triangle, Saw, Square, Pulse), `frequency` (Hz, 0.01..20000, default 440), `pulse_width` (0..1, default 0.5), `mod_depth` (octaves, -8..8, default 0) | fixed mono; base frequency smoothed over 10 ms; per-sample pitch mod `frequency * 2^(mod * mod_depth)` clamped below Nyquist; phase resets to 0 |
| `BitcrusherProcessor` | `bitcrusher` | 1 in, 1 out (layout derived) | `bits` (stepped 1..16, default 16), `downsample` (stepped 1..64, default 1) | sample quantization and hold; per-channel hold state; zero latency and no allocation in `Process` |
| `PitchDetectorProcessor` | `pitch_detector` | 1 in, 1 out (layout derived, passthrough) | `min_hz`, `max_hz` (Hz, default 50/2000), `frequency` (Hz, `Output`), `level` (linear, `Output`), `confidence` (0..1, `Output`) | monophonic YIN over a preallocated ~40 ms window on channel 0; audio passes through unchanged with zero added latency; block-rate results once per block |
| `PitchShiftProcessor` | `pitch_shift` | 1 in, 1 out (layout derived) | `semitones` (-24..24, default 0), `mix` (0..1, % default 1), `method` (stepped: Time Domain/Phase Vocoder, `RequiresPrepare`), `quality` (stepped: Fast/Balanced/High, `RequiresPrepare`, default Balanced) | phase-aligned dual read-pointer time-domain crossfade (256/512/1024-sample windows) or STFT phase vocoder (1024/2048/4096-sample frames); reports latency equal to the window/frame size and delays dry by the same amount; all buffers and FFT tables allocated in `Prepare()` |
| `NamModelProcessor` | `nam_model` | 1 in, 1 out (layout derived; one model instance per channel) | `lite` (stepped: Off/On; `RequiresPrepare`) | opaque node state for the model file (`state["model"]`); same DSP and per-channel independence as `nam_loader`; latency from the model |
| `NamLoaderProcessor` | `nam_loader` | 1 in, 1 out (layout derived; mono or stereo with one model instance per channel) | `lite` (stepped: Off/On; `RequiresPrepare`) | same DSP as `nam_model`; file slot `"file"` driven by `exposed_file`; opaque state `file` (user selection) with optional `default` fallback (filesystem path or `resources/...` archive resource); `LoadModelFromMemory()` loads the same .nam bytes without filesystem access; reloads on rebuild |
| `IrProcessor` | `ir` | 1 in, 1 out (layout derived; output widens to stereo for a stereo IR file or stereo input) | none | opaque node state for the IR file (`state["ir"]`); rules: mono+mono -> mono, stereo+mono -> stereo (mono IR on both channels), mono+stereo IR -> stereo (mono input sent to both IR channels), stereo+stereo IR -> stereo (input L/R map to IR channels 0/1); `OutputLayoutForInput` reports the widened layout; convolution latency; reports the loaded IR length as `TailSeconds()` |
| `IrLoaderProcessor` | `ir_loader` | 1 in, 1 out (layout derived; same four mono/stereo IR rules as `ir`, including output widening) | none | same DSP as `ir`; file slot `"file"` driven by `exposed_file`; opaque state `file` (user selection) with optional `default` fallback (filesystem path or `resources/...` archive resource); `LoadIRFromMemory()` decodes the same mono/stereo WAV bytes without filesystem access; reloads on rebuild; reports the loaded IR length as `TailSeconds()` |
| `ValueNode` | `value` | no audio ports | `value` - a number | internal plain value source; product exposure uses explicit `exposed_value`/`exposed_output` nodes |
| `ExposedFileNode` | `exposed_file` | no audio ports | none | marker carrying inline `FileExposureConfig`; a `FileWire` connects it to a loader's `"file"` slot; UI-only, not a host parameter |
| `ScaleOffsetNode` | `scale_offset` | no audio ports | `input`, `scale`, `offset`, `out` (`Output`) | out = offset + scale * input |
| `MathNode` | `math` | no audio ports | `operation` (stepped: Add/Subtract/Multiply/Divide/Min/Max/Absolute/Power/Exponential/Logarithm/Square Root/Round/Sign/Modulo; existing indices 0..3 unchanged), `a`, `b`, `out` (`Output`) | arithmetic control node; unary operations use `a`; non-finite or domain-invalid results become 0 |
| `CompareNode` | `compare` | no audio ports | `operation` (stepped ==, !=, <, <=, >, >=), `a`, `b`, `out` (Boolean `Output`) | compares two values; non-finite operands produce 0 |
| `ThresholdNode` | `threshold` | no audio ports | `input`, `threshold` (default 0.5), `hysteresis` (default 0.1), `out` (Boolean `Output`) | Schmitt trigger: on at >= threshold, off below threshold - hysteresis; state resets off |
| `LogicOperationNode` | `logic` | no audio ports | `operation` (stepped AND/OR/XOR/NOT), `a`, `b`, `out` (Boolean `Output`) | Boolean control gate; inputs >= 0.5 are true, non-finite is false; NOT uses `a` |
| `LookupNode` | `lookup` | no audio ports | `select` (stepped 1..8), `value0`..`value7`, `out` (`Output`) | selects one of eight stored values; `select` rounds and clamps |
| `RemapNode` | `remap` | no audio ports | `input`, `in_min`, `in_max`, `out_min`, `out_max`, `shape` (stepped Linear/Exponential/Logarithmic/Power), `curve` (0.01..10, default 1), `out` (`Output`) | clamps input to the input range, applies the curve, maps onto output range (reversed ranges work) |
| `ClampNode` | `clamp` | no audio ports | `input`, `min`, `max`, `out` (`Output`) | limits a value between two bounds |
| `TempoSyncNode` | `tempo_sync` | no audio ports | `division` (stepped: existing 1/4, 1/8, 1/8D, 1/8T, 1/16, 1/32 plus 1/1, 1/2, 1/2D, 1/2T, 1/4D, 1/4T, 1/16D, 1/16T, 1/32D, 1/32T, 1/64), `out` (`Output`, ms), `multiplier` (0..64, default 1), `bpm` (`Output`, BPM) | turns a note division (times multiplier) into ms from `ProcessContext::tempoBpm` and publishes the current tempo (`bpm` = 0 when no tempo) |
| `UnitConversionNode` | `unit_conversion` | no audio ports | `input`, `from`, `to` (stepped: percent, linear, db, hz, khz, samples, ms, s, bpm, period ms, midi, semitones, cents, ratio; existing indices 0..6 unchanged), `out` (`Output`) | converts within amplitude (percent/linear/dB), frequency/tempo/pitch (Hz/kHz/BPM/period ms/MIDI), time (samples/ms/s at the project rate) and ratio (semitones/cents/ratio); cross-dimension pairs leave the value unchanged |
| `SelectNode` | `select` | no audio ports | `select` (stepped A/B), `a`, `b`, `out` (`Output`) | chooses A or B |
| `SlewNode` | `slew` | no audio ports | `input`, `rise_ms` (0..10000), `fall_ms` (0..10000), `out` (`Output`) | block-rate slew limiter; times are for a full 0-to-1 move and 0 follows immediately; state resets to 0 |
| `LatchNode` | `latch` | no audio ports | `set`, `reset`, `toggle`, `out` (Boolean `Output`) | remembers state; Reset wins over Set, Toggle flips on rising edges; state resets off |
| `EdgeNode` | `edge` | no audio ports | `input`, `mode` (stepped Rising/Falling/Change), `out` (Boolean `Output`) | one-block pulse on the selected Boolean edge; previous state resets off |
| `SampleHoldNode` | `sample_hold` | no audio ports | `input`, `trigger`, `out` (`Output`) | captures Input on a rising Trigger edge and holds it; resets to 0 |
| `ClockNode` | `clock` | no audio ports | `rate` (Hz, 0.01..1000), `pulse` (Boolean `Output`), `phase` (`Output`, 0..1) | block-rate control clock; advances phase by rate * block length, pulses when a cycle wraps |
| `CounterNode` | `counter` | no audio ports | `trigger`, `reset`, `min`, `max` (default 0..7), `step` (default 1), `mode` (stepped Wrap/Clamp), `out` (`Output`) | steps on rising Trigger edges between Min and Max, wrapping on the step grid or clamping; Reset returns to Min |
| `RandomNode` | `random` | no audio ports | `trigger`, `out` (`Output`) | holds a deterministic random value in -1..1 refreshed on rising Trigger edges; Reset restarts the same sequence |
| `IsMonoNode` | `is_mono` | no audio ports | `out` (Boolean `Output`) | 1 when the containing graph's external input layout is mono, else 0; layout delivered by `Compile` via `SetGraphInputLayout` |
| `IsStereoNode` | `is_stereo` | no audio ports | `out` (Boolean `Output`) | 1 when the containing graph's external input layout is stereo, else 0; mutually exclusive with `is_mono` |
| `RuntimeGraph` | `graph` | the document's external inputs and outputs | the nested flattened namespace | a compiled graph is itself a processor; as a composite node it exposes inner `exposed_file` nodes as file slots `n<innerIndex>` and inner `exposed_action` nodes as action slots `n<innerIndex>` |

**2026-12-27 split (implemented; legacy formats removed).** `value` remains an internal
value source. `exposed_value` and `exposed_output` become explicit
zero-audio-port node types carrying typed exposure configuration on `NodeDesc`
(configured inline on the node; deleting the node removes the exposure).
Exposed parameter/file/action display names come from `NodeDesc::name`
(falling back to `Value`/`Output`/`File`/`Action`); `ExposureConfig`/
`FileExposureConfig`/`ActionExposureConfig` carry no separate name.
`exposed_action` nodes wire through `actionWires` to an action slot
(`level_normalize` exposes `calibrate`; subgraphs expose inner
`exposed_action` nodes as `n<innerIndex>`). `exposed_value` exposes an input the host and UI can drive; `exposed_output`
exposes a display-only output (meter/logic result) and binding a meter element
to it is a UI responsibility owned by GalahStudio. GalahLab saves reusable
`.galahlab.json` graph files containing those nodes and no UI/product
metadata; a subgraph/component node references another lab file by relative
path, exposes its external inputs/outputs as ports and can be
exploded/flattened in the current file. GalahStudio builds the product UI and
packages the studio project, main lab file, dependency lab files and resources
into `.galahstudio.zip`; GalahHost embeds and hosts that archive. No product
descriptor or separate exposed-parameter list remains; host parameter order
follows the exposed-node display order (`NodeDesc::displayOrder`, ties broken
by node index), while value paths and file/action slot keys stay keyed by the
real node index (`n<nodeIndex>`).

**Channel layout is derived, not a node parameter.** Each `GraphDesc` external
input carries a transient `ChannelLayout` in its `GraphEndpoint` that the
caller supplies before `Compile`: `ProductRuntime::Prepare/Rebuild` takes the
host's input layout (the DAW's connected channels, or the standalone product's
input mode), and the GalahLab/GalahStudio footer toggles supply a test-only
layout. It is never persisted in graph state, presets or lab documents. `Compile` propagates
layouts along wires: layout-flexible
processors (`IsLayoutFlexible()`, nearly all audio processors) adopt the widest
layout reaching their inputs, and a mono wire feeding a stereo flexible node is
duplicated at input setup. A flexible node's output layout is queried per port
through `OutputLayoutForInput(outputPort, inputLayout)`: ordinary flexible
nodes return the resolved input layout, while `ir`/`ir_loader` widen to stereo
for a stereo IR file or stereo input without widening their input. Fixed-layout
processors (`downmix`, `upmix`, `stereo_split`, `stereo_merge`, `pan`, `lfo`)
must match their declared layouts exactly; mismatches are compile errors.
Processors keep independent DSP state per channel.

**Structural switches.** `switch_structural` is the only type whose
`StructuralActiveOutputs()` marks output ports active. `Compile` derives an
effective per-node enabled mask: starting from the graph's external inputs it
follows wires except those leaving inactive structural outputs, and disables
nodes reachable only from an inactive output (never nodes that manual
`NodeDesc::enabled` alone turned off, and nodes unrelated to structural
switches keep their manual state). Disabled nodes keep their namespace entries
with `ParameterInfo::active` false; `RuntimeGraph::IsNodeEnabled(index)` exposes
the effective mask. Changing `select` carries `RequiresPrepare`, so the host or
lab rebuilds and hands over a new graph; latency follows the rebuild.

The band splitter is also available as graph builders
(`MakeBandSplitterGraph`, `MakeBandPostFilterGraph`), which return the
underlying `svf`/`gain` composite for callers that want to own the topology.
File-backed processors interpret their opaque state keys themselves; Galah only
stores the key/value pairs.

Adding a node type: register it in both lab registries (`src/GalahLab/` and
`src/GalahStudio/`) and in the standard registry (`libs/galahhost`), add a row
to this table, declare its parameters honestly (finite domain when known,
`RequiresPrepare` when read in `Prepare`), give it a one-line description (the
editor's info panel shows it with the parameter list, and every core type
should have one), and cover it with a test in `tests/`. Exact registry
responsibilities are in [`architecture.md`](architecture.md).

## Pedal vocabulary contract

These are the implemented contract rules for modulation inputs, layout
resolution, pitch/control/analysis nodes and product UI/schema behavior.

- **Audio-rate modulation uses ordinary audio wires.** Sample-rate modulation
  travels on normal audio wires into explicit `Mod` input ports (port names
  from `InputPortName`); there is no new wire kind, port kind or serialized
  field. `controlWires` remain the block-rate layer for logic, macros, modes,
  switches and tempo sync. Generators (`lfo`, `envelope_follower`,
  `oscillator`) output normal audio blocks. A flexible consumer derives its
  layout from all inputs, duplicates a mono modulation signal when needed, and
  reads the modulation input per sample; an unconnected `Mod` input reads as
  silence. `vca` and `mod_delay` have a `Mod` input, and `svf` has an optional
  `Mod` input plus `mod_depth`; existing patches with `svf` port 1 unconnected
  keep their previous behavior bit for bit. Adding optional ports and new type
  ids is append-only vocabulary and does not bump the graph/document formats
  (see `docs/design/state-versions.md`).
- **Output-layout resolution hook.** `Processor::OutputLayoutForInput(
  outputPort, inputLayout)` is the per-output layout query `Compile` calls
  after the node's incoming layout is resolved; its default returns the input
  layout for flexible processors and the declared `OutputLayout(port)` for
  fixed processors. Fixed processors keep their declared output layouts;
  ordinary flexible processors return the input layout; `ir` and `ir_loader`
  return stereo when either the input layout is stereo or the loaded IR file
  is stereo (output widening), and mono otherwise. Input layout remains
  entirely host-supplied at the graph's external inputs and propagates through
  wires; it is never a graph or node parameter or persisted field. Runtime and
  editor layout resolution use this per-output result for port validation and
  buffer sizing (the canvas itself displays ports by count and name; the live
  preview reads the compiled runtime's resolved layouts).
- **NAM and IR stereo rules.** `nam_model` and `nam_loader` share native
  layout-flexible behavior: one model instance per input channel (mono: one;
  stereo: two independent instances of the same model file), output follows
  input, latency follows the model. `ir` and `ir_loader` share native rules:
  mono input + mono IR -> mono; stereo input + mono IR -> stereo with the mono
  IR on both channels; mono input + stereo IR -> stereo (the mono input drives
  both L/R channels); stereo input + stereo IR -> stereo with L/R convolved
  with IR channels 0/1. `ir_stereo`/`StereoIrProcessor` are removed; files
  referencing the old type decode but fail compilation as an unknown type (no
  format version bump, recorded in `docs/design/state-versions.md`). Stereo
  IR loading uses NAM's `nam::detail::load_wav_ir` channel-major kernels split
  into per-channel mono linear IR DSPs via `nam::get_dsp(dspData)`, without
  modifying third-party code.
- **`is_mono` / `is_stereo` layout context (implemented 2026-12-29).** These
  Boolean logic sources report the host-supplied external input layout of the
  containing graph: a root graph reports the host application's input
  configuration (with the lab/studio Mono/Stereo toggle as a test-only
  stand-in), resolved by `Compile` as the widest layout on `GraphDesc::inputs`
  (a graph with no external inputs defaults to mono). `Compile` delivers that
  layout with `Processor::SetGraphInputLayout(ChannelLayout)` before
  `Prepare()`, and the nodes publish mutually exclusive Boolean `Output`
  parameters `out` (1/0) in the control pass. A nested `RuntimeGraph`
  composite keeps the input layout it was compiled with (its declared
  external input layout) and does not inherit the parent graph's layout. A
  layout change rebuilds/recompiles the graph and refreshes those outputs
  through the normal rebuild lifecycle. Per-signal probing is not part of
  these nodes.
- **Pitch shifter method/quality and detector.** `pitch_shift` exposes stepped
  `method` (`Time Domain` = phase-aligned dual read-pointer crossfade; `Phase Vocoder` = STFT
  time-scale + resampling with phase propagation) and `quality`
  (`Fast`/`Balanced`/`High`, selecting window/frame size). Both are
  `RequiresPrepare` because changing them changes latency and/or work
  buffers; `LatencySamples()` reports the selected setting after `Prepare()`,
  host PDC updates through the normal rebuild, and the internal dry path is
  delayed to match the wet path for `mix`. Defaults are `Time Domain` +
  `Balanced` (about 10.7 ms at 48 kHz; Time Domain windows 256/512/1024
  samples, Phase Vocoder frames 1024/2048/4096 samples with exact latency
  measured and reported). Both selectors are ordinary processor parameters
  and can be exposed by products through `exposed_value` nodes and stepped
  `knob` UI elements. `pitch_detector` uses monophonic YIN over a preallocated ~40 ms
  analysis window and publishes frequency/level/confidence as block-rate
  `Output` parameters while passing audio through without added latency.
  Implementation is original MIT-compatible DSP (including any FFT) with all
  buffers allocated in `Prepare()`.
- **Block-rate control additions (implemented 2026-12-29).** Logic nodes remain
  zero-audio-port processors evaluated once per block in the control pass;
  their output parameters carry `ParameterFlags::Output` and their stepped or
  Boolean inputs are snapped by the graph (non-finite values fall back safely;
  node math clamps or returns 0 rather than propagating NaN/Inf). `compare`,
  `threshold`, `logic`, `lookup`, `remap`, `slew`, `latch`, `edge`,
  `sample_hold`, `clock`, `counter` and `random` fill the comparison,
  multi-way selection, curve, stateful-control and control-source gaps;
  `math` appends function operations and `unit_conversion`/`tempo_sync` append
  new units/divisions/parameters without changing existing indices. Analysis
  and dynamics nodes publish block-rate `Output` parameters (`pitch_detector`
  frequency/level/confidence, `envelope_follower` level, `compressor`
  gain_reduction, `noise_gate` gain, `meter` levels) for meters, tuner displays
  and control wires; these are read on the next control pass after the audio
  block that wrote them.
- **Pedal UI element mapping.** `UiElementType` includes `icon_toggle`
  (two-state icon toggle on a Boolean/two-state parameter) and `tuner` (pitch
  display fed by `pitch_detector` output parameters), while element types
  expose styles through `UiStyleName`/`UiStyleCount`: knob
  Default/Ticks/Stepped/Bipolar, slider Default/Vertical/Bipolar/Bipolar
  Vertical, toggle Pill/Checkbox/Icon (Boolean `toggle`), label
  Body/Display/Caption/Body Left/Body Right/Caption Left/Caption Right/Readout,
  footswitch Default/Action (an Action footswitch binds `action` and calls
  `UiBinding::action`, so host built-ins such as `tap-tempo` run without a
  parameter; `design` selects Cap Collar/Stomp Pad/Threaded Nut and `text`/`led`
  add an optional label/LED), and meter Default/Mono/Horizontal/Compact with
  product defaults and per-meter overrides for the scale range and desired
  band. Continuous value readouts open numeric entry (rejecting invalid or
  non-finite text), enums/Booleans draw as dropdown fields, and
  `UiElementFactory` is the single mapping for host and Studio preview; hosts
  feed `TunerControl` and meters from graph store output values on idle. The
  complete element/style/default-size/validation lookup is
  [`ui-elements.md`](ui-elements.md). Element JSON uses type names and style
  indices; project format version and rejection rules are in
  [`state-versions.md`](state-versions.md).
- **Pedal recipe conventions.** Every pedal family in the vocabulary plan is a
  graph of core nodes, with headless compile/prepare/render fixtures in
  `tests/test_recipes.cpp` and worked recipes in
  `examples/std-effects/README.md`. Because an external input feeds
  one node input, fan-out recipes start with a unity `gain` buffer and branch
  from its output; parallel paths sum through mixers and A/B bypass uses
  `router`. Expression and macro mappings are `exposed_value` ->
  `scale_offset`/`remap` -> control wire into a parameter, while audio-rate
  modulation stays on normal audio wires into `Mod` ports. Analysis/dynamics
  `Output` parameters drive `exposed_output` nodes through control wires
  (with one control block of delay), and feedback cycles run through
  delay-bearing/musical-delay nodes whose latency and feedback breaks feed
  PDC and cycle breaking. Tuner, stereo, expression-mapped, feedback/tail and
  parallel/bypass recipes are covered by the recipe integration tests.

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
6. **The embedding project supplies the setup.** `ProcessSetup` has no
   defaults: sample rate, block size and format come from the project, and
   processors assert when used unconfigured instead of falling back to a
   built-in rate.

## Parameters

Implemented in `galah/Parameter.h` and `RuntimeGraph`:

- Each processor type declares `ParameterDesc` entries: stable string id, display
  name, domain (unbounded unless the type knows better), default, unit and
  flags (`Stepped`, `Boolean`, `Hidden`, `RequiresPrepare`). `valueLabels` name
  stepped values, `description` explains the parameter in plain language for
  the editor's info panel, and `countParameter` points at a sibling parameter
  that sets how many of them are valid (a switch's `select` follows its
  `outputs`).
  `RequiresPrepare` marks a value read in `Prepare()` (a delay length, an
  oversampling factor): changing it must rebuild and re-prepare the graph and
  update the reported latency, not just write the store.
  `NarrowParameterDesc(desc, count)` gives the counted slice used by editors
  and control units, and `SnapToDomain(desc, value)` enforces a domain
  (Boolean snaps to 0/1, Stepped rounds, values clamp to min/max; a non-finite
  input falls back to the default).
- `NodeDesc` values are named (`{id, value}`): a missing id takes the declared
  default, while an unknown id, a duplicate, a non-finite value or one outside
  the declared domain is an `InvalidParameter` error from `Compile`.
- `Processor::ValidateNodeReferences(graph, nodeId, errors)` is the compile-time
  hook for node references stored in parameter values; `level_normalize` uses
  it to require `probe` to be the integer stable id of an existing `level_probe`
  node in the same graph (otherwise `InvalidParameter`).
- `NodeDesc::id` is a stable identity (a small per-graph counter, 0 when
  unassigned) used by editor bindings and saved state. `NodeId` remains the
  node's position in the description, which is what wires and endpoints
  reference; the editor remaps them when it edits the graph.
- Values live in a graph-owned store (`std::atomic<double>` per parameter
  instance, `ParameterStore`). `SetParameterValues` binds a node's range before
  `Prepare`, so latency and allocation can depend on parameters; processors
  read the values again at the start of each block and smooth internally where
  a jump would click (`LinearSmoother`, e.g. the gain node's 10 ms ramp).
- `RuntimeGraph::GetParameters()` exposes the flattened namespace with stable
  path-based ids (`n<nodeId>/<parameter id>`); the product maps them to host
  parameters, and the UI binds to the same ids through `galahiplug`.
- Composite nodes nest their children's namespace: a subgraph reports its inner
  parameters with path-qualified ids (`n0/gain`), so the parent lists
  `n3/n0/gain`. The parent store is the source of truth; its range is synced
  into the inner store before `Prepare` and once per block. A composite's
  current configuration is the default a parent description inherits.

## State

Implemented in `galah/GraphState.h`:

- The graph's own state is the `GraphDesc`: node type ids, stable node ids,
  named parameter values, opaque per-node state (file paths, names - the
  processor interprets the keys, Galah only stores them), wires and external
  endpoints. `RuntimeGraph::CaptureState()` snapshots the live parameter
  values into it.
- `SaveGraphState`/`LoadGraphState` encode it as a versioned little-endian
  binary chunk. Version 12 adds inline `NodeDesc::actionExposure` and
  `actionWires`; version 11 removes the duplicate exposure/file name fields
  and derives exposed display names from `NodeDesc::name` (v7-v10 legacy
  exposure/file names copy into empty node names); version 10 adds
  `NodeDesc::name`; version 9 stops persisting external input layouts (the host
  supplies them at compile time; v7/v8 chunks drop their stored layouts);
  version 8 adds `NodeDesc::fileExposure` and `fileWires` (v7 upgrades with
  empty file fields); version 5 adds plain control wires; version 3 adds the
  per-node enabled flag; version 2 stores each node's stable id, named
  parameter values and opaque state and loads as all-enabled. A newer version
  is rejected and an older one is migrated, never reinterpreted. Version 1
  (positional values, no ids) is rejected: the project is pre-release and has
  no v1 documents.
- File selection: `exposed_file` nodes carry `FileExposureConfig` inline
  (id, group, extension; display name from `NodeDesc::name` with `File`
  fallback);
  `GraphDesc::fileWires` targets a loader node's `"file"` slot (validated
  against `Processor::HasFileSlot`). A composite/subgraph node accepts slot
  `n<innerIndex>` for each inner `exposed_file`; the selected path is stored in
  the parent subgraph node's state under that slot key and copied into the
  inner loader's file slot when the subgraph compiles. The selected absolute
  path stays in the target node's opaque state (`state["file"]`) and is the
  only loader state carried by host state and presets; host restore keeps it
  and overlays design-owned state from the current archive. Exposed actions
  bind product UI actions as `exposed:<id>`; `ResolveExposedActionTarget`
  follows subgraph action slots to the target `level_normalize`, and nested
  calibration results are stored as parent subgraph node parameter overrides
  (`n<inner>/gain_db`, `measured_level_db`, `measured_peak_db`,
  `gain_clamped`). An optional `state["default"]`
  is the design-time fallback when `state["file"]` is unset: a plain filesystem
  path, or a `resources/<path>` entry from the product archive. Archive
  resources load from the archive bytes by the main-thread rebuild through
  `LoadModelFromMemory()` / `LoadIRFromMemory()` (the path loaders and memory
  loaders accept the same .nam and WAV formats); missing or malformed defaults
  are reported in the `Prepare()`/`Rebuild()` error and captured as the
  node's `RuntimeGraph::GetNodeDiagnostic()` while leaving the loader unloaded
  (pass-through) and the graph compiled. Changing a file does
  not use the numeric parameter store: `ProductRuntime::SetExposedFile()`
  updates the node state and requests a main-thread rebuild; the UI binds a
  `file_selector` element to the exposed file id.
- A disabled node stays in the document with its parameters and wiring, but
  `Compile` runs it as a port-matched silence: the real processor is never
  executed, so a switched-off branch costs nothing on the audio thread. Its
  parameter declarations stay in the flattened namespace with
  `ParameterInfo::active` false, so paths and indices survive a bypass; the
  values are still validated and saved, and re-enabling the node reuses the
  same entries. The same effective mask includes branches disabled by a
  `switch_structural`'s unselected outputs (see the processor table).

## Control layer

Logic blocks are ordinary graph nodes with no audio ports and a block-rate
control pass (`Processor::HasControlProcessing()` / `ProcessControl()`).
`GraphDesc::controlWires` connects a parameter output socket of one node to a
parameter input socket of another:

- A logic node reads its input parameters and writes its `ParameterFlags::Output`
  parameters each block.
- A control wire reads its source parameter and writes it unchanged, snapped
  to the destination parameter's declared domain (Boolean to 0/1, Stepped
  rounded, clamped; a sibling `countParameter` narrows the range used by the
  control unit). One incoming wire per destination parameter. Range mapping is
  an explicit `scale_offset` or `math` node, so a wire never hides a transform.
- `Compile` validates the wires, rejects cycles and evaluates the control layer
  in dependency order before the audio nodes each block
  (`RuntimeGraph::ProcessControl`, called from `RuntimeGraph::Process`). It is
  allocation free and safe on the audio thread.
- Disabling a logic node (or its source node) makes its units inactive: its
  writes and outgoing wires are skipped, so its effect is bypassed.
- `RuntimeGraph::RequiresPrepareChanged()` reports when a control write changed
  a `RequiresPrepare` parameter, so `galahhost` / the lab can rebuild the graph
  off the audio thread.
- In the lab canvas audio wires attach to ports on a node's top (inputs) and
  bottom (outputs) edges; control sockets sit on the left and right edges of
  each parameter row. Parameter fields show live values from the running graph
  (written parameters are read-only).
- `SaveGraphJson`/`LoadGraphJson` carry the same model as versioned JSON
  (nlohmann/json, MIT) for the graph editor and hand edits. The binary chunk
  remains the product state format.
- The consuming application owns its state document and embeds this chunk
  (Dropbear keeps its DBLR chunk around it).

Opaque per-node state is implemented (`NodeDesc::state`, for example an IR or
NAM file path) and travels in the graph chunk/JSON. A per-node state schema
version for processor-owned opaque payloads and embedded composite chunks
remain deferred ideas in `docs/plans/backlog.md`.

## Graph description and runtime

The description types live in `galah/Graph.h`: `NodeId` (an index into
`GraphDesc::nodes`), `NodeDesc` (type id, parameter values and the enabled
flag), `Wire` (output
port to input port), `GraphEndpoint` (one node port used as the graph's
external boundary) and `GraphDesc` (nodes, wires, external inputs and external
outputs). An external input is the only source of its node input port; external
outputs may fan out. `ValidateGraph` rejects unknown endpoints, negative port
indices, a second source for one input port, and - under the default
`CyclePolicy::Reject` - cycles (Kahn's algorithm reports one node on a cycle).
`Compile` passes `CyclePolicy::Allow` and validates cycles against the
processor types instead (see Feedback below).

Implemented in G1:

- `Compile(const GraphDesc&, const ProcessorRegistry&)` returns either a
  `RuntimeGraph` or diagnostics: unknown types, out-of-range ports and
  channel-layout mismatches on top of the structural checks.
- `RuntimeGraph` is immutable: topological order, per-node buffer assignment by
  liveness analysis, PDC delay lines and the processor instances. `Prepare`
  prepares every node, reads latencies and allocates; `Process` runs the nodes
  in order on preallocated buffers and never allocates. Read-only queries
  expose resolved per-node port counts and layouts, node/effective enabled
  state, known tail seconds and load diagnostics captured during compilation
  (the live audio path still compiles a failed loader to its existing
  pass-through).
- A graph itself implements `Processor`, so a pedal or a product is a
  composite node. Its input ports are the graph's external inputs and its
  output ports its external outputs, whose layouts come from the referenced
  node ports.

Implemented: `GraphHandoff` hands a prepared graph from the UI thread to the
audio thread lock-free - `BeginBlock()` on the audio side, `Publish()`/
`Collect()` on the UI side, with replaced graphs freed only after the block
that could still use them has finished.

## Feedback

Implemented in G6:

- `Processor::FeedbackBreakSamples()` declares the shortest delay between any
  input and any output for the current parameter values (0 by default). It is
  a guarantee, not an estimate: a filter with state still has a direct path,
  while `DelayProcessor` reports its current delay.
- A cycle is valid when it contains a processor with a non-zero break. The
  schedule groups nodes by strongly connected component (components in
  topological order) and, inside a cyclic component, treats the edges into
  delay-bearing nodes as feedback.
- A feedback edge carries one sample: the producer's output is latched and
  read by the consumer on the next sample (z^-1). A loop's period is therefore
  the sum of its delays plus one sample per feedback edge.
- A cycle with no delay-bearing processor is a `Cycle` error from `Compile`;
  a delay whose parameter is zero does not count as a break.
- Parameters are bound before scheduling so the break can depend on values.
  The structure is decided at compile time; changing a delay later does not
  reorder the graph.
- `ModDelayProcessor` reports a break only when `mix == 1` (a purely wet
  delay with no immediate dry path): the floor of the shortest read time
  `max(1, time - depth)` at the prepared sample rate, or 1 before `Prepare()`
  when the sample rate is not yet known. With `mix < 1` there is a direct dry
  path, so it reports 0 and cannot break a cycle.

## Latency compensation

Implemented by `RuntimeGraph::Prepare`:

- Each node reports its latency; the longest path into every node output is
  tracked.
- At every node input (mixers included), shorter paths are delayed with
  per-input delay lines so all contributions are sample-aligned. External
  inputs are delayed too when they feed a node that also sees a longer path.
- Graph outputs are aligned to the longest output path, which is the latency
  the graph reports to its host.
- A processor whose latency can change needs a new `Prepare`; the compiled
  topology stays valid and the delay lines are rebuilt.
- Edges inside a cycle never contribute to path latency and are never
  delay-compensated: a loop's period is part of the sound, not processing
  latency, and a delay inside it would retune the loop. External inputs to a
  loop node are aligned only among themselves.

## Invalid input

- Rejected at compile time: cycles that no delay breaks, unknown processor
  types, port or channel mismatches, wires or external endpoints into a node
  that does not exist.
- Unconnected inputs are allowed and read as silence (documented and tested).
- `ValidateGraph` covers structure; `Compile` adds type, port-range and
  channel-layout checks against the processor instances.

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
| 10 | Parameter-to-UI mapping | **`galahiplug`**; `galah` never includes a UI header |

## Framework boundary

`galah` does not depend on iPlug2; `galahiplug`, `galahhost`, the desktop tools
(GalahLab, GalahStudio, Control Gallery) and the product apps bind to iPlug2.
The project stays on iPlug2:

- iPlug2 here is permissive (zlib-style) and MIT-compatible; its
  `iplug::sample` is `double` in this build (`SAMPLE_TYPE_DOUBLE` default).
- JUCE is GPL/AGPL or commercial, which conflicts with the MIT goal unless a
  licence is bought.
- `Sample` stays `double` in `galah` to match the product and the NAM core;
  the alias is the single place to change it if profiling ever favours float.
