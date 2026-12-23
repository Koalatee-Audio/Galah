# STD effects

The Standard Line (STD): the pedal set that ships with Dropbear Loader's
effect chains and is designed in this repository with GalahLab. Each pedal is
a Galah graph document built from small processors; `galahhost` turns one into
an app.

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
- **Documents:** `<Pedal>.galahlab.json` is the pedal graph;
  `<Pedal>.audition.galahlab.json` is the lab test rig (the pedal into a clean
  amp and cab). The product graph stays the pedal alone.
- **Product document:** the exposed parameters and UI spec are added with
  `galahhost`; authored graphs stay loadable in the lab.
