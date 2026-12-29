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
- **Studio archive:** `<Pedal>.galahstudio.zip` carries project JSON v3
  (product metadata, UI spec/theme, main lab file, referenced labs and
  resources; v1/v2 project drafts are rejected) and is what
  `galah_add_product()` embeds in the product build. Product archives include
  `resources/fonts/remixicon.ttf` and `resources/fonts/fontaudio.ttf` for the
  fixed product chrome; image assets stay to `.png`/`.jpg`/`.jpeg`.
