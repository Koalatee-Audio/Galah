# Pedal vocabulary plan: processors, logic, UI and host behavior

**Status:** complete (2026-12-29): Phases 0-5 implemented and verified.
Buffer/specialty effects were moved to `docs/plans/backlog.md`. Follow-up UI
kit refinements (control cleanup, numeric entry, meter ranges and the v4
schema revision) are tracked in `docs/plans/ui-kit-followup.md`.
**Created:** 2026-12-27.
**Updated:** 2026-12-29.
**Basis:** review of the current processor and logic vocabulary, `galahiplug`
controls, Control Gallery and product host behavior against the guitar/bass
pedal families.
**Rules:** root `AGENTS.md`; run every phase through the verification in that
file and update `docs/design/state-versions.md` and
`docs/design/processor-contract.md` when a format or processor changes.

## Goal

Close the gaps between today's Galah graph and UI vocabulary and the set of
primitives needed to compose essentially every common guitar/bass pedal: tuner,
boost/buffer/volume, overdrive/distortion/fuzz, amp/cab/IR, compressor/gate,
EQ/tone stack, wah/auto-wah/envelope filter, tremolo/pan, chorus/flanger/
phaser/vibrato/rotary, digital/analog/tape/ping-pong/reverse delay, reverb,
pitch/octave/harmonizer/whammy, synth/ring-mod/bitcrusher, and the
stereo/expression/tap-tempo routing around them. Buffer/specialty families
(`looper`/freeze/stutter/reverse delay, vocoder/talk-box, frequency shifter)
are deferred to `docs/plans/backlog.md`.

Follow the existing design rules:

- **Compose, don't combine.** A pedal is a graph, not a new combined node. Add
  small primitives (or append a parameter/mode to an existing primitive); prove
  chorus, phaser, auto-wah, shimmer, synth pedals and so on as composite lab
  files/tests instead of adding one node per pedal.
- **Headless `galah`.** DSP, latency, parameter domains and descriptions live
  in `galah`; geometry, drawing and iPlug2 types stay in `galahiplug`.
- **Real-time-safe.** No allocation, locks, file I/O, logging or blocking calls
  in `Process()`. Preallocate buffers in `Prepare()` and report latency,
  feedback breaks and `RequiresPrepare` honestly.
- **One UI mapping.** Every new product UI element is added to `UiSpec`,
  `UiElementFactory`, GalahStudio's element editor and the Control Gallery in
  the same change.

## Handoff - how to pick this up

**Current state (2026-12-29):** Phases 0-5 are complete. Phases 0-2 added the
processor/logic/pitch vocabulary; Phase 3 added the UI kit/Gallery/Studio
elements and schema v4; Phase 4 added tap tempo, action footswitches and tuner
wiring; Phase 5 added the pedal-family recipe fixtures and conventions. Phase
2 added `is_mono`/`is_stereo` layout queries,
`oscillator`/`bitcrusher`/`pitch_detector`/`pitch_shift`, the
waveshaper/echo/reverb extensions, and the control/analysis additions
(`compare`, `threshold`, `logic`, `lookup`, `remap`, `slew`, `latch`, `edge`,
`sample_hold`, `clock`, `counter`, `random`, expanded `math`,
`tempo_sync`, `unit_conversion`, and block-rate outputs from
`envelope_follower`, `compressor` and `noise_gate`). Phase 2 verification:
release build of `galah_tests`, GalahLab and GalahStudio, `ctest --preset
release`, ASan build of `galah_tests` and `ctest --preset asan` all passed;
new coverage is in `tests/test_synthesis.cpp`, `test_pitch.cpp`,
`test_logic.cpp`, `test_modulation.cpp`, `test_processors.cpp`,
`test_waveshaper.cpp`, `test_echo.cpp`, `test_recipes.cpp` and
`test_product_runtime.cpp`. Phase 3-4 verification (2026-12-29): Control
Gallery dark/light off-screen captures of the new rows and the opened preset
browser showed no clipping; GalahStudio preview showed the new tuner/action
footswitch UI, the action click updated the status to `tap tempo: 120.0 BPM`,
and a scratch archive with `oscillator -> pitch_detector -> exposed_output ->
TunerControl` showed `A3 +0 cents IN TUNE` in both GalahStudio LIVE and the
standalone host (`BinChicken` app scratch build). `tests/test_ui_spec.cpp`,
`test_studio_project.cpp` and `test_tap_tempo.cpp` pass; CLAP state check
reported `state round-trip ok`; the VST3 validator passed 47 tests. The
checked-in BinChicken archive was updated to project v4 (v1-v3 rejected).
Runtime NAM/IR file selection
(`nam_loader`/
`ir_loader`, `exposed_file`, `file_selector`), host-driven input layout and
fit/scale product windows landed separately on 2026-12-28. Phase 1 made
`nam_model` share the layout-flexible per-channel `NamModelBank` with
`nam_loader`, gave `ir`/`ir_loader` all four mono/stereo input/IR rules plus
`OutputLayoutForInput` widening (stereo IR split into per-channel mono linear
DSPs), and removed `ir_stereo`/`StereoIrProcessor` (old graphs decode and fail
compilation as an unknown type; no format bump, recorded in
`docs/design/state-versions.md`). It added `stereo_split`, `stereo_merge`,
`pan`, `lfo`, `envelope_follower`, `vca` and `mod_delay`, extended `svf` with
`AllPass`/optional `Mod`/`mod_depth`, and styled `Mod` ports in the graph
canvas (verified by an off-screen capture and, on 2026-12-29 in Roam, with
real mouse drags in GalahLab from the LFO output to the SVF and VCA `Mod`
sockets; both wires connected on input port 1 and the preview stayed `ok`).
GalahStudio's preview canvas shows product UI elements rather than graph
ports; it runs the same compiled graph. The standard registry now registers 61
type IDs (Phase 2 added `is_mono`, `is_stereo`, `oscillator`, `bitcrusher`,
`pitch_detector`, `pitch_shift`, `compare`, `threshold`, `logic`, `lookup`,
`remap`, `slew`, `latch`, `edge`, `sample_hold`, `clock`, `counter` and
`random`); `LabTypes()` has 62 entries including `subgraph`. Phase 1 verification: release build and
`ctest --preset release`; ASan build of `galah_tests` and `ctest --preset
asan` also passed. See `tests/test_nam.cpp`, `test_band_path.cpp`,
`test_routing.cpp`, `test_modulation.cpp`, `test_svf.cpp` and
`test_product_runtime.cpp`. GalahStudio project JSON is v4; BinChicken is the
only checked-in `.galahstudio.zip` archive (updated to v4) and uses none of
the NAM/IR nodes; older v1/v2/v3 projects are rejected without migration. The
buffer/specialty phase was moved to `docs/plans/backlog.md` (2026-12-29).

1. Read `AGENTS.md`, `.agent/AGENT_INSTRUCTIONS.md` (if present),
   `docs/design/processor-contract.md`, `docs/design/state-versions.md` and
   this plan. README has the build, format and gallery notes.
2. Confirm the branch and working tree (`git branch --show-current`,
   `git status`). Keep scratch files under `.agent/temp/<branch>/`.
3. Build and test the baseline before changing code:
   ```powershell
   cmake --preset windows-x64
   cmake --build --preset release
   ctest --preset release
   ```
4. Work through the phases in order, starting with **Phase 0**. Phase 0's
   decisions gate the modulation/format work; record the answers in this plan
   and in the design docs before starting Phase 1. Tick a checklist item only
   when it is built, tested and (for UI) captured; leave real-input checks open
   and state what a manual pass still needs to verify.
5. Keep format changes deliberate: new processor type ids, parameter ids and
   optional append-only ports are append-only vocabulary (old builds reject
   unknown types/ports with clear errors), while anything that changes
   persisted schema or otherwise breaks an existing format contract must be
   versioned and listed in `docs/design/state-versions.md`. New product UI
   element types/styles bump `StudioProject::kProjectVersion` (currently 4;
   future element-type phases bump it again).

Where the code lives:

- **Core DSP:** `libs/galah/include/galah/` and `libs/galah/src/`; NAM/IR
  nodes in `libs/galahnam/include/galahnam/NamProcessors.h` and
  `libs/galahnam/src/NamProcessors.cpp`.
- **Registries (keep in sync):** `src/GalahLab/LabRegistry.cpp`,
  `src/GalahStudio/LabRegistry.cpp`, `libs/galahhost/src/StandardRegistry.cpp`.
- **Tests:** `tests/` (`tests/CMakeLists.txt` and `tests/test_main.cpp` wire
  new `Run*Checks` functions into `galah_tests`).
- **UI kit and product mapping:** `libs/galahiplug/include/galahiplug/`,
  `libs/galahiplug/src/UiSpec.cpp`, `UiElementFactory.cpp`,
  `StudioProject.h/.cpp`, `GraphCanvasControl.h/.cpp`.
- **Control Gallery:** `examples/ControlGallery/ControlGallery.cpp` (one row
  per component; rebuild `ControlGallery-app` and capture it).
- **GalahStudio:** `src/GalahStudio/GalahStudio.cpp` (element picker icons,
  editor fields, live preview).
- **GalahHost:** `libs/galahhost/src/ProductPlugin.cpp`,
  `ProductEditor.cpp`, `ProductRuntime.cpp`.
- **Docs:** `docs/design/processor-contract.md` (processor table and
  modulation contract), `docs/design/state-versions.md`, `AGENTS.md` rules,
  `examples/std-effects/README.md` (recipes).
- **Verification helpers:** `scripts/capture-window.ps1`,
  `scripts/vst3-validator.ps1`, `clap_state_check`.

## Review of the current vocabulary

### Processor types

At the start of the plan (before Phase 1), the core (`libs/galah` plus the
`galahnam` nodes when NAM is built) registered 37 type IDs (the standard
registry; `LabTypes()` also lists `subgraph`). Phase 1 changes are recorded in
the handoff above and in `docs/design/processor-contract.md`:

| Area | Type IDs | Current capability |
|---|---|---|
| Gain/utility | `gain`, `gain_db`, `bias`, `dc_block`, `delay`, `delay_ms`, `meter` | Linear/dB gain, DC offset/blocker, sample/ms alignment delays, stereo peak meter. |
| Filters | `svf`, `band_splitter` | LP/HP/BP/notch/peak/bell/LP shelf/HP shelf, Q and gain; 1/2/3-band splitter with BW2/LR2/LR4 and per-band post-filter builders. |
| Distortion | `waveshaper` | Soft, Hard, Cubic and Fold curves, bias before it, DC blocker after it, 1x/2x/4x oversampling. |
| Dynamics | `compressor`, `noise_gate` | Feed-forward RMS compressor (amount, attack, release, ratio, mix); downward-expander gate (threshold, attack, close fade, detection smoothing, hold, hysteresis). |
| Time/reverb | `echo`, `reverb` | Echo up to 1000 ms with feedback/mix and time-change crossfade; Spring/Hall/Plate/Room/Chamber reverb with one wet-amount control. |
| Models/IR | `nam_model`, `ir`, `ir_stereo`, `nam_loader`, `ir_loader` | Fixed nodes are still mono (mono NAM model, mono in/out IR, and `ir_stereo` for mono in -> two mono outputs L/R). The runtime-selectable `nam_loader`/`ir_loader` nodes added for file selection are already layout-flexible from the host-supplied input layout: mono uses one model/IR instance, stereo runs one per channel. Mono/stereo is a host/application input property propagated through the graph, never a graph or node property. The plan makes `nam_model`/`ir` native layout-flexible with the same rules, adds stereo-IR output widening on `ir`/`ir_loader`, and removes `ir_stereo` (see below). |
| Routing | `mixer2`, `mixer3`, `mixer4`, `downmix`, `upmix`, `switch`, `switch_structural`, `router` | Summing mixers with per-input gain (gains are unbounded, so negative/inverted mixes work), averaging downmix, duplicating upmix, 1->N switches and N->1 routers (2..8 ports). |
| Control/logic | `value`, `exposed_value`, `exposed_output`, `exposed_file`, `scale_offset`, `math`, `clamp`, `tempo_sync`, `unit_conversion`, `select` | Block-rate control pass; arithmetic, clamping, note-division-to-ms, unit conversion, A/B selection, and file-exposure markers wired to loader file slots. |
| Structure | `subgraph` | Reusable `.galahlab.json` component with derived ports and explode. |

What the current set already does well:

- **Routing and bypass:** `switch`/`router`/`mixer` compose bypass, A/B,
  parallel blend, channel switching and structural branch disabling.
- **Gain staging and nonlinear shaping:** gain -> bias -> waveshaper ->
  dc_block -> filters covers a large range of boosts, overdrives, distortions,
  fuzz-style clipping and wavefolding, with oversampling and PDC.
- **Basic dynamics and EQ:** compressor/gate and SVF banks + mixers cover many
  compressor, gate and EQ/tone-stack pedals.
- **Basic delay and reverb:** `echo` covers a simple musical delay and
  `reverb` the five main characters; `delay_ms`/`delay` provide exact alignment.
- **Amp/cab:** NAM models, mono IRs and stereo-output IRs are present.

### What is structurally missing

1. **Audio-rate modulation.** Logic/control wires run once per block and write
   parameters; they are appropriate for macros, tempo sync, mode switches and
   slow set-and-forget changes, but not for sample-rate modulation. There is no
   LFO, envelope follower, VCA, or sample-rate modulation input for delay time
   or filter frequency. That blocks tremolo, chorus, flanger, phaser, vibrato,
   auto-wah, rotary and synth-style modulation without zipper/stepping.
2. **Pitch and pitch tracking.** There is no pitch shifter, pitch detector, or
   audio oscillator. Octave, harmonizer, whammy, tuner and synth pedals are not
   expressible.
3. **Stereo routing.** `downmix`/`upmix` change width but there is no way to
   split a stereo wire into independent L/R mono wires or merge two mono wires
   into a stereo wire. Ping-pong delay, dual-mono processing, true stereo
   modulation and damped stereo chains cannot be wired. (NAM and IR themselves
   will handle stereo internally as described below; `stereo_split`/
   `stereo_merge` remain needed for general routing.)
4. **Buffer/sample manipulation.** No bitcrusher; reverse delay, looper,
   freeze, stutter and granular buffer primitives are deferred to the backlog.
5. **Damping/shape controls on existing time effects.** `reverb` has only mode
   and wet amount (no decay/time, damping/tone, pre-delay or low cut); `echo`
   has no repeat damping/tone control and a 1000 ms construction maximum.
6. **Tuner/display and tap-tempo plumbing.** Even with pitch detection added,
   the product UI has no tuner element; the host has no built-in tap-tempo
   action and standalone tempo falls back to the host's `GetTempo()`.
7. **Logic/control vocabulary.** There are no layout queries (`is_mono`/
   `is_stereo`), comparisons/thresholds, multi-way control lookup, curved
   remapping, musical/frequency unit conversions, stateful control helpers
   (latch/toggle/slew/sample-hold) or control-rate clock/sequence sources.

### UI kit and Control Gallery review

`galahiplug` currently has: Theme and draw/text helpers, `ParameterField`,
`TextEntryControl`, `MenuFieldControl`, `ColorSwatchControl`, `SliderControl`,
`ActionButtonControl`, `FlagButtonControl`, `ModeToggleControl`,
`IconButtonControl`, `DialKnobControl`, `FootswitchControl`, `LedControl`,
`GainMeterControl`, `OuterRoundedTabSwitchControl`, `SegmentStripControl`,
`ChoiceStripControl`, `ToggleSwitchControl`, `SplitButtonControl`,
`FileSelectorControl`, `ListControl`, `ModalPopupControl`/`ModalStack`,
`ConfirmModal`, `InfoModal`,
`ThemeModal`, `PresetDropdownControl`/`PresetMenuModal`, `ProductChrome`
geometry/placeholders, GraphCanvasControl and `UiPlaceholderControl`.

The Control Gallery has 28 rows covering most of that: Theme/typography, text
and draw helpers, ParameterField, TextEntry, MenuField, ColorSwatch, Slider,
ActionButton, FlagButton, ModeToggle, IconButton, Disabled state, icon fonts,
DialKnob, Footswitch/LED, GainMeter, rounded tabs, SegmentStrip, ChoiceStrip,
ToggleSwitch, SplitButton, List, ModalPopup, ConfirmModal, InfoModal,
ThemeModal, FileSelectorControl and GraphCanvasControl.

Gaps in the kit and gallery for guitar/bass pedals:

- **Gallery completeness for existing components:** there are no rows for
  `PresetDropdownControl`/`PresetMenuModal` or `ProductChromePlaceholderControl`
  (the product chrome is part of the kit; `ProductStatusControl` is host-only).
  A developer cannot visually inspect the full product chrome/preset flow in
  the one reference gallery.
- **No discrete rotary selector:** `DialKnobControl` is a continuous knob;
  `ToggleSwitchControl` is a physical bat lever and `ChoiceStripControl` is a
  horizontal strip. Pedals commonly use a rotary mode/voice selector with
  labelled detents (e.g. 6-position filter/mode switch) or a knob with values
  printed around it.
- **No pedal-ready knob/slider styles:** continuous knobs lack tick marks,
  labelled stepped positions and a centre-zero/bipolar presentation; sliders
  are horizontal only, while graphic-EQ pedals use vertical sliders. No
  centre-detent/bipolar style exists for either.
- **Footswitch limitations:** `FootswitchControl` (and `UiElementType::
  Footswitch`) is latching and parameter-bound only. Action-bound footswitches
  (tap tempo or another host action) are not available.
- **Meter limitations:** `GainMeterControl` is a stereo vertical dB meter.
  There is no mono/horizontal/compact style or level/gain-reduction mode for
  small pedal layouts.
- **Label/readout limitations:** `Label` has Body/Display/Caption styles but
  text is centre-aligned; pedal panels need left/right alignment and caption
  placement around controls. A dedicated numeric readout style would help
  tuner/tempo/BPM displays.
- **No tuner display:** no `TunerControl` element or tuning-needle/note display
  for a tuner pedal (and no pitch-detector output to drive it yet).
- **No display-oriented primitives:** waveform/scope/XY displays are not
  needed for most pedals, but should be listed as a non-goal unless a product
  asks for them.

Product UI element types today are: knob, slider, button, toggle, meter,
label, panel, tab, footswitch, led, image and file selector. Any new element
type or style must be added to `UiSpec`, `UiElementFactory`, GalahStudio's
type picker/icons/editor fields, GalahHost's binding and the Control Gallery
together.

## Gap matrix by pedal family

| Pedal family | Covered today | Missing for full coverage |
|---|---|---|
| Tuner | input routing, `switch_structural` mute | `pitch_detector`; `TunerControl`/`tuner` element; display-only outputs. |
| Boost, buffer, volume, line driver | `gain`, `gain_db`, `upmix`/`downmix`, `meter` | None as primitives; expression/host automation already works through exposed values. |
| Overdrive/distortion/fuzz/wavefolder | `gain`, `bias`, `waveshaper`, `dc_block`, `svf`, mixers | Extra waveshaper curves (`Diode`, `Tube`, `Rectify`/full-wave for octave-up fuzz) and `bitcrusher` for glitch/grit. Fuzz/starve can be composed with envelope follower + VCA/bias later. |
| Amp/cab/IR | `nam_model`, `ir`, `nam_loader`, `ir_loader` | None for Phase 1: completed in Phase 1 (NAM/IR follow host-supplied layout natively; `ir`/`ir_loader` widen to stereo for stereo IR files; `ir_stereo` removed). |
| Compressor/limiter/gate/sustainer | `compressor`, `noise_gate` | Optional limiter preset via compressor ratio; optional gain-reduction/level output for UI meters; external sidechain input is optional (rare on guitar pedals). |
| EQ/tone stack/notch | `svf` bands + `mixer`/`band_splitter` | No new filter primitive is required; add reusable composite recipes (3-band tone stack, graphic/parametric EQ) rather than one combined node. |
| Wah/auto-wah/envelope filter | `svf` band-pass | `envelope_follower`, audio-rate modulation into `svf`, `vca`; expression wah works through automation. |
| Tremolo/pan | `gain`, `upmix` | `lfo`, `vca`, `pan`; pan modulation via two VCAs + two phase-offset LFOs or `pan` with modulation. |
| Chorus/flanger/vibrato/rotary | delay/gain/filter building blocks | `lfo`, `mod_delay` (fractional delay + audio-rate mod + feedback/mix), `svf` modulation/all-pass, `stereo_split`/`stereo_merge` for stereo/rotary; good modulation smoothing. |
| Phaser | `svf` (no all-pass mode) | `AllPass` mode on `svf`, audio-rate modulation input, `lfo`; compose parallel all-pass stages + dry mix. |
| Delay (digital/analog/tape/ping-pong/tap) | `echo`, `delay_ms` | `mod_delay` for wobble/tape/analog loops with filters in feedback; `stereo_split`/`stereo_merge` for ping-pong; `echo` damping/tone and longer max; tap-tempo host/UI action; reverse delay in buffer phase. |
| Reverb (spring/plate/hall/room/chamber/shimmer) | `reverb`, `ir` | Add `decay`, `damping`/`tone`, `pre_delay` (and low cut if needed) to `reverb`; shimmer as `pitch_shift` + `reverb`; reverse reverb via IR or buffer phase. |
| Octave/harmonizer/whammy/pitch | none | `pitch_shift`; `pitch_detector`; `oscillator`/`vca` for synth-like pitch effects; composite harmonizer/shimmer. |
| Synth/ring-mod/frequency-shifter | filter/gain/envelope building blocks | `oscillator`, `envelope_follower`, `vca`, `pitch_detector`; frequency shifter/vocoder are deferred to the backlog. |
| Bitcrush/glitch/stutter/looper/freeze | none | `bitcrusher`; buffer processors (`looper`/`reverse_delay`/`freeze`/`stutter`) are deferred to the backlog. |
| Stereo rig/parallel/mix | mixer, down/upmix, switch/router | `stereo_split`, `stereo_merge`, `pan`; negative mixer gains already allow M/S matrixing. |
| Expression/tap-tempo | host automation, latching footswitch | Tap-tempo action-bound footswitch behavior in UI + host; standalone tempo fallback. |

## Proposed processor additions

The following are **primitives**; do not add combined pedal nodes. Keep
parameter ids append-only and give every parameter a plain-language
description and finite/stepped labels where known.

### Model and IR nodes: native host-driven stereo (decided)

The mono/stereo property comes from the **host application's input
configuration** (host-connected channels for a plugin; standalone input mode
for an app; the lab/studio Mono/Stereo toggle is a test-only stand-in). It is
supplied on the graph's external inputs at compile time and propagates through
wires; it is never a node parameter, graph property or persisted field.
`nam_model` and `ir` should implement the same native layout-flexible
behavior the runtime-selectable `nam_loader`/`ir_loader` nodes already
started.

- **`nam_model` handles host-driven stereo natively.** Keep one input and one
  output port and make the node layout-flexible from the host-supplied input
  layout reaching it (same behavior as `nam_loader`; share the implementation
  so the loader stays in sync). Run the loaded mono model once per input
  channel with independent model state per channel: host/input mono runs one
  instance (no behaviour change) and outputs mono; host/input stereo runs two
  independent instances/Loads of the same model file, one per channel, and
  outputs stereo. `lite` applies to both instances; latency is the model
  latency for either layout. CPU and model memory double in stereo, as
  expected. Non-mono model files remain rejected.
- **Remove `ir_stereo`; `ir` and `ir_loader` handle host-driven input layout
  and stereo IR files natively.** Remove the `StereoIrProcessor` class/type ID
  and its registry, contract and test entries. `ir` keeps one input and one
  output port, takes its input layout from the host-supplied layout reaching
  it, and follows this rule (shared by `ir_loader`):
  - **mono input + mono IR ->** mono out (one convolution).
  - **stereo input + mono IR ->** stereo out; the same mono IR runs on both
    channels (dual-mono).
  - **mono input + stereo IR ->** stereo out; the mono signal is sent through
    both the left and right channels, convolving with IR channel 0 (left) and
    IR channel 1 (right) (the old `ir_stereo` widening behavior, now
    automatic).
  - **stereo input + stereo IR ->** stereo out; input L convolves with IR
    channel 0 (left) and input R convolves with IR channel 1 (right).

  The node's input layout follows the host-supplied layout, while its output
  is stereo whenever either the input layout or the loaded IR file is stereo.
  The current `IsLayoutFlexible()` contract assumes one resolved layout shared
  by inputs and outputs, so Phase 0 extends the layout contract with an
  output-widening rule/hook for processors like `ir`/`ir_loader` when a mono
  input feeds a stereo IR file (and updates `RuntimeGraph` layout resolution,
  `Processor` docs, and editor port display accordingly).
  - The current NAM WAV loader treats a two-channel WAV as a one-input,
    two-output decomposition; Phase 0 verifies the implementation route for
    stereo-input + stereo-IR (split channels, own loading/convolution, or two
    wrapped instances selecting opposite outputs) without modifying
    third-party code.
  - Removing `ir_stereo` is a vocabulary break: update the registries,
    `docs/design/processor-contract.md`, the BandPath test (`ir` with the
    stereo IR on a mono input now produces stereo directly) and
    `test_product_runtime.cpp`; no checked-in product archive currently
    references `ir_stereo` (BinChicken uses none of the NAM/IR nodes). Record
    in `docs/design/state-versions.md` whether old graphs containing
    `ir_stereo` are simply rejected as unknown types or need a version bump.

### Routing primitives

| Type ID | Ports | Parameters | Purpose |
|---|---|---|---|
| `stereo_split` | 1 stereo in -> 2 mono out (L, R) | none | Split a stereo bus into independent channels for dual-mono, ping-pong, M/S and stereo IR chains. |
| `stereo_merge` | 2 mono in (L, R) -> 1 stereo out | none | Rebuild a stereo bus from independent channels; pair with `upmix`/`pan` for width. |
| `pan` | 1 mono in -> 1 stereo out | `pan` (-1..1, default 0) | Place a mono signal in the stereo field; equal-power or clearly documented law. |

### Audio-rate modulation primitives

The modulation design uses **sample-rate modulation signals carried over
normal mono/stereo audio wires** into explicit modulation input ports
(`InputPortName` = "Mod"). Generators output normal audio blocks; a
layout-flexible consumer derives its layout from all its inputs, duplicates a
mono modulation signal when needed, and reads the modulation signal per sample
instead of through the block-rate control layer. Block-rate `controlWires`
remain for logic, macros, tempo sync, modes and switches.

| Type ID | Ports | Parameters | Purpose |
|---|---|---|---|
| `lfo` | 0 in -> 1 mono out | `waveform` (stepped: Sine, Triangle, Square, Saw Up, Saw Down, Sample & Hold/Random), `rate` (Hz, finite positive domain), `phase` (degrees, 0..360) | Audio-rate modulation source (-1..1). Two instances + `stereo_merge` give stereo/phase-offset modulation. Tempo sync can be wired through existing `tempo_sync` + `math` (`1000 / ms`). |
| `envelope_follower` | 1 flexible audio in -> same-layout envelope out | `mode` (Peak/RMS), `attack` (ms), `release` (ms), `gain` (linear/percent) | Turns an input signal into a smooth positive modulation signal for auto-wah, envelope filters, auto-swell, synth and dynamic drive. |
| `vca` | 2 flexible inputs: signal, `Mod` -> same-layout out | `depth` (linear, default 1), `bias` (linear, default 0) | Sample-rate amplitude multiplier: `out = in * (bias + depth * mod)`. Covers tremolo/pan (with LFO), ring modulation and synth envelopes (with oscillator/envelope). Allow negative depth/bias for inversion and phase-opposite stereo panning. |
| `mod_delay` | 2 flexible inputs: signal, `Mod` -> same-layout out | `time` (ms base), `depth` (ms modulation amount), `feedback` (0..0.95), `mix` (0..1) | Fractional, smoothly modulated delay with feedback and dry/wet mix. Read time is sampled per block/smoothed per sample; modulation is added per sample with interpolated reads. Covers chorus, flanger, vibrato, tape/analog delay wobble and external feedback loops with filters/saturation (set mix=1, feedback=0 to use as a pure modulated delay in a graph cycle). Document the shortest guaranteed delay for `FeedbackBreakSamples()` so feedback loops remain valid. |

Upgrade the existing `svf` node:

- Append `AllPass` to `Svf::Mode` (preserving existing enum values and labels)
  for phaser stages.
- Add an optional `Mod` input port (silence when unconnected) and a `mod_depth`
  parameter in octaves or Hz with a documented mapping (for example
  `frequency * 2^(mod * mod_depth)` for musical filter sweeps). Base frequency
  remains the centre; mod input shifts it per sample. Existing patches with the
  port unconnected must behave identically.

### Logic and control vocabulary additions

The block-rate control layer stays as-is for logic, macros, modes and switches;
these additions fill its gaps. They are zero-audio-port logic nodes (unless
noted) and must follow the existing one-incoming-control-wire-per-destination,
domain snapping and control-cycle rules.

**Layout queries (decided, implemented 2026-12-29):**

- `is_mono` and `is_stereo` are boolean logic sources for the **host-supplied
  external input layout of the graph they belong to**: the root graph reports
  the host application's input layout (connected host channels, or the
  standalone input mode; the lab/studio Mono/Stereo toggle is a test-only
  stand-in during editing), and a subgraph reports its declared external input
  layout. Layout is never a graph or node property. `out` is 1/0 respectively
  and they are mutually exclusive.
- They are resolved at compile time from the layout solution and exposed as
  `Output` parameters so ordinary control wires can consume them. A Mono/
  Stereo input-layout change rebuilds/recompiles the graph and updates their
  values through the normal rebuild lifecycle.
- Per-signal/per-node layout probing is **not** part of `is_mono`/`is_stereo`;
  if needed later, add a separate layout-probe node with an explicit target or
  audio input rather than overloading these.
- Implementation needs a compile-time layout context available to processors
  or an equivalent compile/`Prepare` output-resolution step; record the
  mechanism in `docs/design/processor-contract.md`.

**Proposed logic additions:**

- **Comparison/threshold:** `compare` or `threshold` with stepped operators
  (`==`, `!=`, `<`, `<=`, `>`, `>=`) producing 0/1, plus a hysteresis/Schmitt
  variant (thresholds + state) to stop chatter from envelope/level logic.
  `select` already provides the conditional A/B choice once a boolean exists.
- **Boolean logic:** optional `logic` node for AND/OR/NOT/XOR (composable from
  math/clamp/scale_offset today, but explicit nodes are clearer).
- **Multi-way control selection / lookup:** N-way stepped control selector or
  `lookup`/`table` node (index -> value, or N inputs with stepped select), so a
  3–6 position pedal mode switch can map to values without cascaded A/B
  selects.
- **Remap/curve and math functions:** a `remap`/`curve` node mapping an input
  range to an output range with skew/linear/exponential/log/power, or extend
  `math`/add a functions node with `min`, `max`, `abs`, `pow`, `exp`, `log`,
  `sqrt`, `round`, `sign`, modulo. Needed for expression->frequency/time and
  nonlinear parameter curves.
- **Unit/domain conversions:** extend `unit_conversion` (or add a musical
  conversion node) for Hz↔period/ms, BPM↔Hz/ms, MIDI note↔Hz,
  semitones/cents↔ratio, direct percent↔dB, and expand `tempo_sync` divisions
  (whole/half/dotted/triplet variants, 1/64, multipliers) plus a BPM output.
- **Stateful control helpers:** `slew`/glide (control smoothing), `latch` or
  `toggle`/flip-flop (set/reset/toggle), edge/one-shot trigger, sample-and-hold
  and optional counter/step source; useful for stateful control, mode
  stepping and chatter-free switching.
- **Optional rhythm/control sources:** a control-rate clock/sequencer/step
  node and random/S&H control output where audio-rate LFO/modulation is not
  appropriate.
- **Audio-to-control bridge:** ensure planned `envelope_follower` and
  `pitch_detector` expose block-rate `Output` parameters (in addition to
  audio-rate signals where needed) for compare/threshold/slew logic; keep
  `meter` as the level bridge and consider RMS/peak-hold modes if needed.

### Pitch, synthesis and character primitives

| Type ID | Ports | Parameters | Purpose |
|---|---|---|---|
| `pitch_shift` | 1 flexible in -> 1 flexible out | `semitones` (stepped/finite, e.g. -24..24), `mix` (0..1), `method` (stepped: Time Domain, Phase Vocoder; `RequiresPrepare`), `quality` (stepped: Fast, Balanced, High; `RequiresPrepare`) | Pitch shifting for octave, harmonizer, whammy and shimmer composites, with selectable algorithm/quality so products can expose live vs mix/render behavior. Report selected latency through `LatencySamples()`; allocate buffers in `Prepare()`. |
| `pitch_detector` | 1 flexible audio in -> 1 flexible audio passthrough out | `min_hz`/`max_hz` (finite positive), tracking/mode if needed; output parameters `frequency` (Hz), `level` (linear), `confidence` or `gate` | Audio passthrough analysis node (like `meter`) that publishes pitch on `ParameterFlags::Output` parameters for tuner displays and synth control wires. Must not allocate in `Process()`. |

**Pitch shift/detector decisions (2026-12-29).**

- `pitch_shift` has two stepped selectors in addition to `semitones` and `mix`, both marked `RequiresPrepare` because they change latency and/or algorithm allocation:
  - `method`: `Time Domain` (default) is the phase-aligned dual read-pointer crossfade shifter (polyphonic, low CPU, live/performance use; jump points are picked by correlation search so periodic tones stay phase-coherent instead of accumulating a pitch offset). `Phase Vocoder` is STFT time-scale plus resampling with phase propagation (smoother sustained pitch for recording/mixing/rendering, higher CPU and latency).
  - `quality`: `Fast`, `Balanced` (default) or `High`, choosing the window/frame size. Time Domain uses 256/512/1024-sample windows (~5.3/10.7/21.3 ms at 48 kHz). Phase Vocoder uses 1024/2048/4096-sample frames (~21.3/42.7/85.3 ms order; the exact latency including hop/resampler alignment is measured and reported, never hidden). The dry path is delayed to the same latency inside `pitch_shift` when `mix` blends wet and dry.
  - Changing `method` or `quality` rebuilds/re-prepares the graph through the normal `RequiresPrepare` path so `LatencySamples()`, host PDC and buffers update; `semitones` and `mix` remain live parameters. The default `Time Domain` + `Balanced` is ~10.7 ms at 48 kHz, leaving room for a typical ASIO round trip under 20 ms. Both selectors are ordinary processor parameters, so final products can expose either or both through `exposed_value` nodes and `selector` UI elements (for example a live preset defaulting to Time Domain/Balanced and a studio preset exposing Phase Vocoder/High).
  - All buffers/FFT scratch are allocated in `Prepare()` for the selected method/quality; `Process()` never allocates. Implement original MIT-compatible DSP (own FFT for the phase vocoder; no third-party code). Tests cover every method/quality combination for pitch accuracy, reported latency, `RequiresPrepare`, reset and no process allocation.
- `pitch_detector`: monophonic YIN analysis over a preallocated ~40 ms window; audio passes through with no added latency, while block-rate `Output` parameters publish frequency, level and confidence for tuner displays and control wires.
| `oscillator` | optional `Mod` audio input (for frequency/vibrato mod) -> 1 mono out | `waveform` (Sine, Triangle, Saw, Square, Pulse), `frequency` (Hz), `pulse_width` (0..1, relevant to pulse), `mod_depth` (octaves if Mod used) | Audio-rate oscillator for synth pedals, ring mod with `vca`, and pitch-tracking synths. Frequency smoothing prevents control-wire stepping; mono output can be `stereo_merge`'d for stereo. |
| `bitcrusher` | 1 flexible in -> 1 flexible out | `bits` (stepped 1..16), `downsample` (stepped/integer factor >= 1) | Quantization and sample-rate reduction for glitch/lo-fi effects. Zero allocation in `Process()`; no latency. |

Extend existing nodes without adding combined types:

- **`waveshaper`:** append curve modes `Diode`, `Tube` (if distinct from
  soft/bias) and `Rectify` (full-wave rectification useful for octave-up fuzz).
  Preserve existing mode indices; update labels/descriptions and golden tests.
- **`reverb`:** add `decay` (percent/seconds mapped across modes), `damping`
  or `tone` (percent/Hz), `pre_delay` (ms, wet path) and optionally `low_cut`
  (Hz). Defaults must reproduce the current implementations' character for
  existing archives as closely as practical; update golden tests deliberately
  and note the decision if a default changes.
- **`echo`:** add repeat damping/tone (low-pass in the repeat path) and raise
  the registry maximum delay from 1000 ms to a documented longer value
  (e.g. 2000/4000 ms) or make it configurable without leaking allocation into
  `Process()`. Keep the existing time-change crossfade and tempo-sync behavior.
- **`compressor` / `noise_gate` (optional):** publish gain reduction/level
  output parameters for UI meters if a meter binding wants them; do not turn
  them into combined nodes.

### Deferred buffer/specialty effects

`looper`/`buffer` primitives (record/play/overdub/freeze/stutter),
`reverse_delay`, `frequency_shifter` and `vocoder`/`talkbox` are deferred to
[`docs/plans/backlog.md`](backlog.md) (decided 2026-12-29). They need
preallocated buffers, transport/state definitions and host actions, so they do
not gate the current pedal vocabulary phases.

## Proposed UI components and Gallery work

### Gallery completeness for existing components

- Add Control Gallery rows for `PresetDropdownControl`/`PresetMenuModal` and
  `ProductChromePlaceholderControl` (and show the product header/footer chrome
  as a section). `ProductStatusControl` can be documented as host-only or have
  a row if the gallery links `galahhost`; it is not a `galahiplug` control.
- Keep one row per component with class name, parameter description and live
  example; derive row heights from preferred sizes so text never clips.

### Styles and controls to add

Chosen names (decided 2026-12-29; can be adjusted later):
- Element types: `selector` (`UiElementType::Selector`) and `tuner`
  (`UiElementType::Tuner`). All other new views are styles of existing types.
- Knob styles: `Default` (existing index 0), `Ticks`, `Stepped`, `Bipolar`.
- Selector style: `Default`.
- Slider styles: `Default` (horizontal), `Vertical`, `Bipolar`,
  `Bipolar Vertical`.
- Footswitch styles: `Default` (latching parameter), `Action` (host action).
- Meter styles: `Default` (existing stereo vertical), `Mono`, `Horizontal`,
  `Compact`.
- Label styles: existing `Body`, `Display`, `Caption` (indices 0..2) plus
  `Body Left`, `Body Right`, `Caption Left`, `Caption Right`, `Readout`.
- Tuner style: `Default`.

1. **Knob styles (`DialKnobControl`):** add `Ticks`, `Stepped` (labels around
   the dial) and `Bipolar` (centre-zero display) alongside `Default`. These
   are `Knob` element styles in `UiSpec`, not a second mapping.
2. **Rotary selector (`RotarySelectorControl`):** new discrete stepped knob
   with detent positions and labels around it, bound to one stepped parameter;
   intended for 2..N position pedal mode/voice/filter selectors. Add
   `UiElementType::Selector` / `"selector"` mapped through
   `UiElementFactory`, with default size, validation and a gallery row. Do not
   fake it with a continuous knob.
3. **Slider styles (`SliderControl`):** add `Vertical`, `Bipolar` and
   `Bipolar Vertical` styles alongside horizontal `Default`. Use theme values
   only; derive layout from bounds.
4. **Footswitch behavior/styles (`FootswitchControl` + `UiElementType::
   Footswitch`):** support:
   - latching parameter binding (current `Default` behavior),
   - action-bound footswitch (`Action` style, for tap tempo or product
     actions), with validation allowing an action when no parameter is bound.
   Add gallery rows for latching and action/tap use (simulate tap action in
   the gallery). Momentary parameter footswitches are intentionally not
   planned (2026-12-29); no momentary UI element exists today.
5. **Meter styles (`GainMeterControl` + `UiElementType::Meter`):** add `Mono`,
   `Horizontal` and `Compact` styles alongside the existing stereo vertical
   `Default` (and optional gain-reduction reading when bound to an output
   parameter). Keep theme-driven colors, ideal bands and clip behavior scaling
   with bounds.
6. **Label styles (`Label`):** add aligned styles plus `Readout` while keeping
   `Body`/`Display`/`Caption` indices 0..2. Consider rotation only if a real
   pedal layout needs it.
7. **Tuner display (`TunerControl` + `UiElementType::Tuner` / `"tuner"`):**
   new control bound to display-only pitch outputs (frequency and optionally
   level/cents), drawing a note/cent needle with an in-tune indicator; add to
   `UiElementFactory` and GalahStudio, and a gallery row with a simulated
   tuning input. This pairs with `pitch_detector` and provides the tuner pedal
   UI.
8. **LED styles (optional):** keep On When High/On When Low; consider a
   clip/threshold style using the theme's `danger` role if product layouts need
   it.
9. **Not planned for pedal vocabulary:** scope/waveform/XY displays and
   spectrum analyzers unless a concrete product requires them; record them as
   non-goals so the gallery stays focused.

### Product UI/schema changes

- New element types/style values are a `UiSpec`/project schema change:
  bump `StudioProject::kProjectVersion` (currently 3, which includes the
  `file_selector` element from the runtime file-selection work) to 4 and
  record it in `docs/design/state-versions.md`; older project versions are
  rejected without migration and newer versions are rejected. BinChicken is
  the only checked-in `.galahstudio.zip` archive and uses none of the NAM/IR
  nodes; update that archive to a v4 project in the same change instead of
  adding a v3 migration. Use the element names `selector` and `tuner` and the
  style names recorded above. Update
  `UiSpec.cpp` (`UiElementTypeName`, styles, default sizes, validation),
  `UiElementFactory.cpp`, `GalahStudio` element picker/icons/editor fields,
  `ProductRuntime`/tests, and `GalahHost` bindings if needed.
- Add lines for new processor types to the processor contract table, and add
  parameter descriptions/info text to lab and host registries (all three
  copies: `src/GalahLab/LabRegistry.cpp`, `src/GalahStudio/LabRegistry.cpp`,
  `libs/galahhost/src/StandardRegistry.cpp`).

## Product/host behavior for pedals

- **Tap tempo:** add built-in handling in `ProductPlugin` for a `tap-tempo`
  UI action (average recent taps with a timeout, clamp to a sane BPM range).
  Use the host's tempo when the host supplies a valid tempo, otherwise the
  standalone/tapped tempo, and pass it through `ProcessContext::tempoBpm`.
  Product-specific `OnUiAction` overrides keep their current role. Update
  `tempo_sync` tests/preview behavior if the fallback tempo changes.
- **Action-bound footswitches:** the product UI binding already has an
  action callback; extend the footswitch control/element as above, and ensure
  GalahStudio's preview shows the action result without editing live host
  code. Ensure focus/host parameter updates stay real-time-safe and call
  `DirtyParametersFromUI()` where applicable after UI parameter writes.
- **Expression/pedal controls:** host automation already covers continuous
  expression parameters; no dedicated node is needed. Document a suggested
  exposed parameter mapping (e.g. a `pedal` exposed value wired to `mod_depth`
  or `vca.depth` through `scale_offset`) and test one in the recipes.

## Implementation phases

Every phase must build, pass `ctest --preset release`, update docs/descriptions
and keep the demo products working. Do not start a later phase while a previous
one is unchecked unless its open item is explicitly deferred.

### Phase 0 - Decisions and format policy

- [x] Confirm the modulation-input representation (sample-rate modulation on
  normal audio wires into explicit `Mod` input ports; block-rate control wires
  remain for logic/modes). Confirmed 2026-12-29 and recorded in
  `docs/design/processor-contract.md`.
- [x] Decide and document whether adding optional `Mod` ports to existing types
  (`svf`) or new `Mod` wires bumps the graph JSON/chunk and GalahLab document
  versions; if so bump them and record migration/rejection in
  `docs/design/state-versions.md`. Decided 2026-12-29: no bump; append-only
  vocabulary and old builds reject new port/type uses with clear errors.
- [x] Specify the output-widening layout hook so `ir`/`ir_loader` can emit
  stereo from a mono input with a stereo IR file (current `IsLayoutFlexible()`
  shares one layout between inputs and outputs). Decided 2026-12-29:
  `OutputLayoutForInput(outputPort, inputLayout)` queried by `Compile`; input
  layout stays host-supplied, widening only for the IR stereo-file case.
  Recorded in `docs/design/processor-contract.md`.
- [x] Record the `is_mono`/`is_stereo` semantics in
  `docs/design/processor-contract.md`: host-supplied external input layout of
  the containing graph (root = host application input configuration, with the
  lab/studio toggle as a test-only stand-in; subgraph = declared external
  input layout), compile-time resolved `Output` parameters, re-evaluated on
  layout rebuild. Decided 2026-12-29: `Compile` delivers the layout as
  `SetGraphInputLayout(ChannelLayout)` context; nodes publish `out` 1/0.
- [x] Confirm the stereo-input + stereo-IR implementation route (NAM's WAV
  loader currently treats a stereo WAV as one-input/two-output; verify whether
  to split channels, own the loading/convolution, or wrap instances selecting
  opposite outputs, without changing third-party code). Decided 2026-12-29:
  use `nam::detail::load_wav_ir` channel-major kernels split into per-channel
  mono linear IR DSPs via `nam::get_dsp(dspData)`; remove `ir_stereo`.
- [x] Choose the pitch-shift algorithm (MIT-compatible; latency, quality and
  CPU tradeoff) and pitch-detector algorithm; record latency/window constraints
  and test strategy. Decided 2026-12-29: `pitch_shift` exposes stepped
  `method` (`Time Domain`/`Phase Vocoder`) and `quality` (`Fast`/`Balanced`/
  `High`) selectors, both `RequiresPrepare`, so products can expose live vs
  mix/render settings; `pitch_detector` uses monophonic YIN over a preallocated
  ~40 ms window. See the pitch section for window/latency details and tests.
- [x] Decide the later buffer/specialty phase (`looper`, `reverse_delay`,
  `vocoder`/`frequency_shifter`): deferred to `docs/plans/backlog.md`
  (2026-12-29).
- [x] Record the UI project version bump plan (`StudioProject::kProjectVersion`
  3 -> 4) and the new element names/styles. Decided 2026-12-29: reject v3
  without migration, update the only checked-in archive (BinChicken) to v4 in
  Phase 3, and use the element/style names recorded above.

### Phase 1 - Model/IR stereo, routing and modulation primitives

- [x] Rework `nam_model` to be layout-flexible from the host-supplied input
  layout and run one model instance per channel (mono: one instance; stereo:
  two independent instances of the same model file), natively matching
  `nam_loader` (share/unify the implementation so the loader stays in sync),
  keep `lite`/latency behavior, and add mono/stereo tests including
  independent per-channel state.
  - Implemented (2026-12-29): shared `NamModelBank`; `tests/test_nam.cpp`
    covers independent per-channel stereo output, loading before/after
    `Prepare()`, `lite`, latency and non-mono rejection.
- [x] Remove `ir_stereo`/`StereoIrProcessor`; make `ir` and `ir_loader` follow
  the host-supplied input layout and IR file rules above (all four mono/stereo
  combinations, with mono input into a stereo IR sent through both L/R
  channels), implement the output-widening layout hook for mono input +
  stereo IR, update the BandPath and registry tests/docs, and record the
  vocabulary removal/version decision in `docs/design/state-versions.md`.
  - Implemented (2026-12-29): `ir_stereo` removed from core/registries/tests;
    `tests/test_nam.cpp` covers all four mono/stereo combos against NAM
    references, `tests/test_band_path.cpp` covers graph-level widening;
    `tests/test_product_runtime.cpp` rejects `ir_stereo`; no format bump,
    recorded in `docs/design/state-versions.md`.
- [x] Add `stereo_split`, `stereo_merge` and `pan` to `galah` with honest fixed
  ports/layout validation, parameter descriptions, tests (independent L/R,
  mono/stereo errors, pan law) and registry entries.
  - Implemented (2026-12-29): `tests/test_routing.cpp` covers ports, L/R
    independence, equal-power pan law, 10 ms smoothing, graph wiring and
    fixed-layout errors.
- [x] Add `lfo`, `envelope_follower`, `vca` and `mod_delay` with
  real-time-safe `Prepare`/`Process`, parameter descriptions/labels, tests
  (waveforms, rates, smoothing, interpolation, feedback/mix, layout) and
  allocated-buffer limits.
  - Implemented (2026-12-29): `tests/test_modulation.cpp` covers waveforms,
    phase, S&H determinism, attack/release/Peak/RMS, VCA formula/smoothing/
    unconnected Mod, fractional delay, feedback/mix, modulation, ramp,
    capacity/constructor limits, feedback break and graph wiring.
- [x] Extend `svf` with the `AllPass` mode and optional `Mod` input +
  `mod_depth`; ensure existing patches remain bit-identical when unmodulated;
  add modulation/alias tests and update the Svf coefficient update path for
  audio-rate modulation.
  - Implemented (2026-12-29): `tests/test_svf.cpp` covers All-Pass magnitude/
    phase, octave mapping, frequency clamping, zero-mod bit identity for all
    modes, per-sample mod independent of block size, base-frequency restore and
    graph-level stereo/mono-Mod wiring; existing SVF parameter count test
    updated.
- [x] Expose modulation input ports in the GalahLab/GalahStudio canvas with
  clear port names/distinct styling as needed; test Compile validation and
  unconnected mod inputs.
  - Implemented (2026-12-29): `GraphCanvasControl` draws `Mod` inputs as accent
    rounded squares with the port name; verified with an off-screen GalahLab
    capture and a Roam-mode real-mouse drag check in GalahLab (LFO output to
    SVF and VCA `Mod` sockets; both wires landed on input port 1 and the
    preview stayed `ok`). `tests/test_routing.cpp`/`test_modulation.cpp`/
    `test_svf.cpp` cover Compile validation and unconnected Mod reading
    silence. GalahStudio's preview canvas shows UI elements rather than graph
    ports and runs the same compiled graph.
- [x] Register all new types and descriptions in the lab, studio and standard
  registries; update `docs/design/processor-contract.md` and any format docs.
  - Implemented (2026-12-29): all three registries updated (standard 43 type
    IDs; `LabTypes()` 44 including `subgraph`), contract and state-version
    docs updated, `tests/test_product_runtime.cpp` checks the standard
    registry entries.

### Phase 2 - Logic, pitch, synthesis, character and time-effect upgrades

- [x] Add `is_mono` and `is_stereo` logic nodes (decided semantics above) with
  compile-time layout context/output resolution and tests for root and
  subgraph graphs, Mono/Stereo input changes and control-wire use.
  - Implemented (2026-12-29): `Processor::SetGraphInputLayout(ChannelLayout)`
    called by `Compile` with the containing graph's external input layout
    (widest of `GraphDesc::inputs`; nested composites keep their declared
    layout). Nodes publish mutually exclusive Boolean `out` output parameters.
    `tests/test_logic.cpp` covers metadata, direct evaluation, root Mono/Stereo
    recompiles with a control wire, and subgraph declared Mono/Stereo layouts
    inside a parent graph; registries and processor-contract/state-version
    docs updated.
- [x] Add comparison/threshold (+ hysteresis), multi-way control
  lookup/selection, remap/curve and expanded math functions; add tests for
  domain snapping, non-finite inputs and stepped operators.
  - Implemented (2026-12-29): `compare` (==, !=, <, <=, >, >= -> Boolean
    Output), `threshold` (Schmitt trigger with hysteresis and Reset state),
    `lookup` (8-step selector with eight stored values), `remap` (input/output
    ranges with Linear/Exponential/Logarithmic/Power curves) and appended
    `math` operations Min/Max/Absolute/Power/Exponential/Logarithm/Square
    Root/Round/Sign/Modulo at indices 4..13 (existing 0..3 unchanged).
    `tests/test_logic.cpp` covers metadata/descriptions, every operator,
    non-finite operands, domain snapping and Reset.
- [x] Extend unit conversions and tempo divisions/conversions per the logic
  section; add stateful control helpers (slew, latch/toggle, edge/one-shot,
  sample-and-hold) and expose block-rate outputs from envelope/pitch analysis
  nodes; add descriptions and tests for every new logic node.
  - Implemented (2026-12-29): `unit_conversion` appends seconds/BPM/period
    ms/MIDI/semitones/cents/ratio units with percent<->dB, Hz<->period ms,
    BPM<->Hz/period, MIDI<->Hz, semitones/cents<->ratio and samples/ms/s
    conversions; `tempo_sync` appends whole/half/dotted/triplet divisions,
    1/64, a multiplier and a `bpm` output; new `slew`, `latch`, `edge`,
    `sample_hold`, `clock`, `counter` and `random` control nodes;
    `envelope_follower` appends a block-rate `level` Output (pitch analysis
    already publishes frequency/level/confidence). `tests/test_logic.cpp`
    covers old and new indices, conversions, state and Reset;
    `tests/test_modulation.cpp` covers the envelope `level` output and
    `tests/test_processors.cpp` covers compressor/noise-gate outputs.
- [x] Add `pitch_shift` (Time Domain and Phase Vocoder methods with
  Fast/Balanced/High `RequiresPrepare` quality selectors), `pitch_detector`
  (YIN), `oscillator` and `bitcrusher` with parameter/description metadata,
  latency and output-parameter tests; verify method/quality rebuilds update
  latency/PDC and no allocations occur in `Process()` (and ASan if available).
  - Implemented (2026-12-29): `pitch_shift` with Time Domain phase-aligned
    dual read-pointer crossfade (correlation-selected jump lag, overlapping
    crossfade, exact unity-pitch delayed copy) and Phase Vocoder STFT, all six
    method/quality combinations tested for metadata, latency, dry alignment,
    upward/downward pitch accuracy, live semitone changes and reset; buffers
    and FFT tables allocated in `Prepare()`. `tests/test_pitch.cpp` also covers
    `pitch_detector` (YIN), with `oscillator`/`bitcrusher` in
    `tests/test_synthesis.cpp`. Registries, contract and state-version docs
    updated; release `ctest` passed (ASan verified on this change set).
- [x] Append `Diode`, `Tube` (if kept) and `Rectify` modes to `waveshaper`;
  preserve existing mode indices and golden curves; add tests.
  - Implemented (2026-12-29): appended `Diode` (asymmetric exponential),
    `Tube` (smooth algebraic saturation, kept because it is distinct from
    Soft/Bias) and `Rectify` (full-wave rectification) at indices 4-6. Existing
    Soft/Hard/Cubic/Fold tests and renders are unchanged;
    `tests/test_waveshaper.cpp` covers labels, indices, curves and
    oversampled settling.
- [x] Extend `reverb` with `decay`, `damping`/`tone` and `pre_delay` (and
  optional low cut) with sane defaults; update golden tests and descriptions.
  - Implemented (2026-12-29): appended `decay` and `damping` (0..100%,
    default 50 = each mode's existing character), `pre_delay` (0..200 ms,
    default 0) and `low_cut` (0..1000 Hz, default 0). Defaults preserve the
    existing mode renders exactly; `tests/test_processors.cpp` covers the
    metadata plus decay length, high-frequency damping, pre-delay onset and
    low-cut behavior.
- [x] Extend `echo` repeat damping/max-time policy and tests; verify PDC and
  tempo-sync behavior.
  - Implemented (2026-12-29): appended `damping` (0..100%, default 0 =
    exact bypass; one-pole low-pass in the repeat path) and raised the registry
    maximum time to 2000 ms across all three registries. Existing crossfade,
    zero-latency/PDC and tempo-sync behavior are unchanged; `tests/test_echo.cpp`
    covers the new parameter, damping behavior and repeat tails, and
    `tests/test_stereo.cpp` still verifies per-channel independence.
- [x] Add optional gain-reduction/level output parameters for compressor/gate
  if UI meters need them.
  - Implemented (2026-12-29): `compressor` appends `gain_reduction` (dB,
    Output, loudest channel after Mix excluding makeup) and `noise_gate`
    appends `gain` (0..1 linear, Output); `envelope_follower` appends `level`
    as above. `tests/test_processors.cpp` covers the output metadata, active
    reduction/gain and disabled/zero state.
- [x] Register in all registries, update docs and add processor unit tests
  covering mono/stereo, sample-rate changes, reset, latency and invalid input.
  - Implemented (2026-12-29): every Phase 2 type is in the standard, Lab and
    Studio registries (61 standard type IDs, 62 `LabTypes()` entries including
    `subgraph`) and checked by `tests/test_product_runtime.cpp`; contract and
    state-version docs updated, and processor unit tests cover metadata,
    non-finite/invalid input, reset, layout and latency where applicable.

### Phase 3 - UI kit, Gallery and Studio

- [x] Add Control Gallery rows for `PresetDropdownControl`/`PresetMenuModal`
  and `ProductChromePlaceholderControl`; verify layout/text clipping with an
  off-screen capture.
  - Implemented (2026-12-29): both rows added with descriptions; the preset
    dropdown opens the searchable preset modal from a real click, and
    `ProductChromePlaceholderControl` shows the header/footer/preset/status
    geometry. Dark/light captures showed no clipping.
- [x] Add knob tick/centre-zero/stepped label styles, `RotarySelectorControl`,
  slider vertical/bipolar styles, `Label` alignment/readout styles, meter
  styles and the tuner control; keep all colors from `Theme`.
  - Implemented (2026-12-29): `DialKnobControl` styles Default/Ticks/Stepped/
    Bipolar in `DialKnobControl.h`; new `RotarySelectorControl.h`;
    `SliderControl` Default/Vertical/Bipolar/Bipolar Vertical;
    `ReadoutLabelControl.h` plus Label alignment styles in `UiElementFactory`;
    `GainMeterControl` Default/Mono/Horizontal/Compact; new `TunerControl.h`.
    Every color comes from `Theme`; dark/light gallery captures verified
    labels, ticks, needles and meters fit.
- [x] Extend `FootswitchControl` with action-bound behavior (`Action` style)
  and add `TunerControl`; add gallery rows and live simulated examples for each.
  - Implemented (2026-12-29): action-bound `FootswitchControl` overload takes
    a callback and calls it on click without a parameter; gallery row shows
    latching switch, action switch with click-count caption and LED, and a
    live simulated tuner whose frequency sweeps around A4 from OnIdle.
- [x] Update `UiSpec`/`UiElementFactory`/GalahStudio element editor and icons
  for new element types/styles/bindings; bump project version to v4, update
  `docs/design/state-versions.md`, update the BinChicken archive to v4 (the
  only checked-in studio archive; it uses no NAM/IR nodes and v3 is rejected
  without migration) and update round-trip/rejection tests.
  - Implemented (2026-12-29): `UiElementType::Selector`/`Tuner`, all style
    names/counts, default sizes and validation (`selector`/`tuner` require a
    parameter; Action footswitch requires an action instead of a parameter);
    `UiElementFactory` maps them; GalahStudio element list/icons/fields handle
    them and the embedded editor hides Parameter for Action footswitches;
    `StudioProject::kProjectVersion` is 4, v1-v3 rejected, BinChicken archive
    updated to v4, and `tests/test_ui_spec.cpp`/`test_studio_project.cpp`
    cover round-trip, style names, validation and version rejection.
- [x] Update the gallery row list and descriptions for every added component;
  build `ControlGallery-app` and capture the new rows in dark and light modes.
  - Implemented (2026-12-29): built `ControlGallery-app` and captured top,
    preset modal, label/knob/selector/slider/footswitch/meter/tuner rows in
    both themes off-screen; no text or control clipping observed.

### Phase 4 - Host product behavior (tap tempo, actions, tuner wiring)

- [x] Add built-in `tap-tempo` action and standalone tempo fallback in
  `ProductPlugin`; pass the effective tempo through `ProcessContext`; test
  tap averaging/clamping and host-tempo precedence.
  - Implemented (2026-12-29): `TapTempo` averages the last 4 tap intervals
    inside a 2 s timeout, clamps to 30..300 BPM and defaults to 120;
    `ProductPlugin` consumes the built-in `tap-tempo` action before product
    `OnUiAction` overrides and passes the effective tempo (host tempo in plugin
    formats, tapped tempo in standalone) through `ProcessContext`.
    `tests/test_tap_tempo.cpp` covers averaging, timeout reset, clamping,
    reset and host-tempo precedence; clicking the bound action footswitch in
    GalahStudio preview updated the status to `tap tempo: 120.0 BPM`, and
    `BinChicken-app` standalone/clap/vst3 built with the integration.
- [x] Support action-bound footswitch elements through the existing
  `UiBinding::action` and GalahHost/GalahStudio previews; test parameter/action
  validation and UI captures.
  - Implemented (2026-12-29): `UiElementFactory` attaches an Action-style
    footswitch with `UiBinding::action`; validation tests require an action
    when no parameter is bound; GalahStudio preview shows the action result and
    a real click was captured; the standalone host rendered the action
    footswitch from the scratch archive while compiling the same binding.
- [x] Verify tuner wiring end-to-end: `pitch_detector` output parameters ->
  `exposed_output` nodes -> `TunerControl` in GalahStudio preview and host.
  - Verified (2026-12-29): a scratch archive with `oscillator(220 Hz) ->
    pitch_detector -> exposed_output frequency/level -> TunerControl` showed
    `A3 +0 cents IN TUNE` live in both GalahStudio LIVE preview and the
    standalone host app built from that archive; `tests/test_recipes.cpp`
    also covers the graph-level tuner wiring headlessly.
- [x] Verify plugin state/parameter behavior remains valid after new UI/schema
  changes with `ctest`, VST3 validator and CLAP state check where applicable.
  - Verified (2026-12-29): `ctest --preset release`, `clap_state_check
    build/out/BinChicken.clap` (`state round-trip ok`) and
    `scripts/vst3-validator.ps1 -Plugin build/out/BinChicken.vst3` (47 tests
    passed, 0 failed) all succeeded; ASan tests pass for the shared core.

### Phase 5 - Composite recipes and acceptance matrix

- [x] Add small reusable composite labs/subgraphs (or test fixtures) proving
  each pedal family can be built without new combined node types: tuner,
  boost/buffer, overdrive/fuzz, amp/cab, compressor/gate, 3-band EQ/tone stack,
  wah/auto-wah, tremolo/pan, chorus, flanger, phaser, vibrato/rotary, digital/
  tape/ping-pong delay, spring/plate/hall/shimmer reverb, octave/harmonizer,
  synth/ring-mod, bitcrusher/glitch, parallel/bypass routing.
  - Implemented (2026-12-29, headless while waiting for the interactive UI
    phases): all listed families exist as builder fixtures in
    `tests/test_recipes.cpp`; each compiles from `MakeStandardRegistry()`, the
    amp/cab fixture is included when NAM is built, and every fixture prepares
    and renders finite, non-silent audio. The expression recipe maps an
    `exposed_value` pedal through `scale_offset` to an SVF frequency.
- [x] Add integration tests (compile + render) for the representative recipes,
  including a feedback/tail case, a stereo case and a tuner case.
  - Implemented (2026-12-29): `tests/test_recipes.cpp` compiles/prepares/
    renders every fixture in 512-frame chunks and specifically tests the tuner
    (pitch_detector passthrough -> exposed outputs frequency/level/confidence),
    expression mapping, tape-delay feedback tail, stereo rotary
    (stereo_split/stereo_merge with phase-offset LFOs), ping-pong stereo
    feedback routing, and bypass-router A/B switching.
- [x] Update `examples/std-effects/README.md` with the recommended primitive
  recipes and any new conventions; update `docs/design/processor-contract.md`
  and `docs/plans/galah-platform.md` status/links.
  - Implemented (2026-12-29): README adds the recipe table plus buffer/fan-out,
    mixer/router, expression/control-wire, feedback-delay and analysis-output
    conventions; contract and platform plan updated with the Phase 2 status and
    recipe links.

## Risks and open questions

- **Modulation architecture scope:** adding `Mod` input ports to flexible
  processors changes port surfaces (and possibly validation/editor display).
  Keep the contract explicit about layout resolution, unconnected ports,
  domain scaling and sample-rate update cost. Decided 2026-12-29: optional
  append-only ports are vocabulary additions, so no graph/document version
  bump is needed; old builds reject new port/type uses with clear errors.
- **NAM/IR stereo internals:** mono/stereo input layout comes from the host
  application and propagates from external inputs; it is never a graph/node
  property. NAM stereo means two model instances per node (double model
  memory/CPU); clarify that this is per-channel processing, not a stereo model.
  IR output widening (mono input + stereo IR -> stereo out, audio through both
  L/R channels) needs a layout-contract extension beyond today's same-layout
  flexible nodes. IR stereo-file loading must reconcile NAM's mono-to-stereo
  WAV interpretation with true-stereo L/R channel mapping, and removing
  `ir_stereo` is a vocabulary/format compatibility decision.
- **Logic layout context/state:** `is_mono`/`is_stereo` depend on compile-time
  layout information not currently delivered to logic nodes, and layout-driven
  values must refresh on graph rebuilds (especially inside subgraphs). Stateful
  logic helpers must avoid allocation/locks and have clear reset behavior when
  graphs rebuild; block-rate control still cannot replace audio-rate
  modulation.
- **Pitch shift/detector quality and latency:** method/quality selectors change
  latency and allocation, so they carry `RequiresPrepare` and trigger a graph
  rebuild/PDC update rather than an instant knob change. Avoid hidden latency
  and align the internal dry path when mixing; detector output must remain
  stable enough for a tuner needle without allocation on the audio thread.
- **Reverb/echo backward compatibility:** adding parameters with defaults must
  preserve existing character where practical; any intentional sound change
  must be called out and golden tests updated.
- **Modulated delay feedback/PDC:** fractional delay interpolation, smoothing
  and `FeedbackBreakSamples()` need careful tests for cycles and high
  modulation depth.
- **Looper/vocoder complexity:** buffer/specialty effects (`looper`,
  `reverse_delay`, `vocoder`/`talkbox`, `frequency_shifter`) are deferred to
  `docs/plans/backlog.md` (2026-12-29) rather than pretending a primitive
  covers them.
- **UI schema/versioning:** adding element types/styles touches `UiSpec`,
  StudioProject project JSON and host/preview parity; keep the single mapping
  and test rejection of older project versions (no migration) and newer ones.
- **Gallery layout:** every new row must derive height from preferred sizes
  and be captured in both themes; text clipping is a bug.
- **Strict MIT compatibility:** all new DSP algorithms, fonts or assets must be
  original or MIT/BSD/Apache/zlib/OFL/public-domain; flag anything else before
  adding it.

## Acceptance

- A pedal built as a `.galahlab.json` + `.galahstudio.zip` product can cover
  each in-scope family in the gap matrix using only core primitives and
  composites, with no product-specific DSP classes. Buffer/specialty effects
  remain in `docs/plans/backlog.md`.
- Every new processor has parameter descriptions, labels, unit tests (including
  latency/feedback/layout/sample-rate behavior) and entries in all registries.
- Every new UI component is in the Control Gallery with a description and live
  example, and new product elements render identically in GalahStudio preview
  and GalahHost through `UiElementFactory`.
- Release build, `ctest --preset release`, ASan tests where available, and UI
  captures pass; documented format versions and migration/rejection rules are
  current.
