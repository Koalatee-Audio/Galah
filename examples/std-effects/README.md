# STD effects

The Standard Line (STD): the pedal set that ships with Dropbear Loader's
effect chains and is designed in this repository with GalahLab and
GalahStudio. Each pedal is a pure Galah graph built from small processors; its
product UI and metadata live in a GalahStudio archive, which `galahhost`
embeds and runs.

## Conventions

- **Input level:** the STD pedal designs assume the input meters' usable range
  is calibrated for **0 dBFS = +12.5 dBu**, matching Dropbear Loader's input
  meters. Galah itself is unitless (samples are linear, 1.0 = full scale); the
  figure only sets where the meters top out and how drive values are chosen.
  (12.5 dBu is the working assumption recorded here; Dropbear Loader's meter
  code is the source of truth and should be checked when it is available.)
- **One folder per pedal,** named after the pedal. The effect type is product
  metadata, not part of the path, so a pedal can change category without a
  move.
- **Lab files:** `<Pedal>.galahlab.json` is the pedal graph (with inline
  `exposed_value`/`exposed_output` nodes, `exposed_file` file selectors wired
  to runtime loader nodes where needed, and any subgraph references);
  `<Pedal>.audition.galahlab.json` is the lab test rig (the pedal into a clean
  amp and cab). The product graph stays the pedal alone.
- **Studio archive:** `<Pedal>.galahstudio.zip` carries project JSON v5
  (product metadata, UI spec/theme, main lab file, referenced labs and
  resources; v1/v2/v3 project drafts are rejected) and is what
  `galah_add_product()` embeds in the product build. Product archives include
  `resources/fonts/remixicon.ttf` and `resources/fonts/fontaudio.ttf` for the
  fixed product chrome; image assets stay to `.png`/`.jpg`/`.jpeg`.

## Recommended primitive recipes

Every pedal family in the vocabulary plan is assembled from core processors;
the runnable graph fixtures live in `tests/test_recipes.cpp` and compile,
prepare and render headlessly.

| Family | Primitive graph recipe |
|---|---|
| Tuner | `pitch_detector` audio passthrough, with control wires from `frequency`/`level`/`confidence` to `exposed_output` nodes. |
| Boost/buffer | `gain` with an `exposed_value` control wire driving `gain.gain`; `gain=1` is a buffer. |
| Overdrive/fuzz | `gain` drive -> `bias` -> `waveshaper` (`Diode` or `Rectify`) -> `dc_block` -> output `gain`. |
| Amp/cab | `nam_model` (or `nam_loader`) -> `ir` (or `ir_loader`) -> output `gain`. |
| Compressor/gate | `noise_gate` -> `compressor` -> makeup `gain`. |
| 3-band EQ / tone stack | `band_splitter` Low/Mid/High -> three `gain` nodes -> `mixer3`. |
| Wah / auto-wah | Input buffer -> `svf` band-pass with `envelope_follower` audio out wired to `svf` `Mod`; expression wah uses `exposed_value` -> `scale_offset` -> control wire to `svf.frequency`. |
| Tremolo / pan | `lfo` -> `vca` `Mod` -> `pan` (stereo output). |
| Chorus | Input buffer + `mod_delay` (longer delay, low feedback) with `lfo` `Mod`, mixed by `mixer2`. |
| Flanger | Same as chorus with shorter delay and higher feedback. |
| Phaser | Input buffer -> series `svf` `AllPass` stages, each frequency-modulated by an `lfo` via `Mod`, mixed with dry by `mixer2`. |
| Vibrato / rotary | `mod_delay` with `lfo` on `Mod`; stereo rotary uses `stereo_split` -> two `mod_delay` nodes with phase-offset LFOs -> `stereo_merge`. |
| Digital delay | `echo` with damping at 0 and moderate feedback/mix. |
| Tape delay | `echo` with feedback and high repeat damping. |
| Ping-pong delay | Stereo pair of `delay_ms` nodes, feedback gain from right back into the left sum, `stereo_merge` output. |
| Spring/plate/hall reverb | `reverb` with mode Spring/Plate/Hall, plus decay/damping/pre-delay/low-cut to taste. |
| Shimmer reverb | Input buffer -> `pitch_shift` (+12) -> `reverb` -> `mixer2` with dry. |
| Octave/harmonizer | Input buffer -> two `pitch_shift` nodes (+12, +7) -> `mixer3` with dry. |
| Synth/ring-mod | `oscillator` -> `vca` `Mod` with audio input on the VCA signal input. |
| Bitcrusher/glitch | `bitcrusher` -> output `gain`. |
| Parallel/bypass | Input buffer -> parallel dry/wet paths -> `mixer2`; or input buffer -> dry path and wet path -> `router` (inputs 2, select A/B) for bypass. |

### Recipe conventions

- A graph's external input feeds one node input. Start fan-out recipes with a
  unity `gain` buffer node and fan out from its output port.
- Sum parallel paths explicitly with `mixer2`/`mixer3`/`mixer4`; use `router`
  for A/B bypass and `switch`/`switch_structural` for one-of-N routing.
- Map expression/control values with `exposed_value` -> `scale_offset` or
  `remap` -> control wire to the target parameter; keep audio-rate modulation
  on normal audio wires into `Mod` ports.
- Use `delay_ms`/`echo`/`mod_delay` nodes to break feedback cycles; mixers
  align parallel path latency automatically.
- Drive `exposed_output` nodes from analysis `Output` parameters with control
  wires (`pitch_detector`, `envelope_follower`, `compressor`/`noise_gate`,
  `meter`) for tuner and meter displays.
