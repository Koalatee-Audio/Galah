# Bin Chicken (STD)

The first Standard Line product: a boutique black-metal distortion pedal,
built by `galahhost` from its product document.

## Files

- `BinChicken.galahlab.json` - the product document: the pedal graph, the six
  exposed parameters (Drive, Bias, Low, High, Presence, Level), the UI spec
  and the product metadata. It opens in GalahLab like any document.
- `BinChicken.audition.galahlab.json` - the lab test rig: the same pedal
  followed by a clean NAM amp model and a cab IR. Lab only; the product graph
  stays the pedal alone. The amp and cab paths are relative to the repository
  root, so launch the lab from there (`run-galahlab.bat` does).
- `BinChicken.cpp` / `config.h` - the thin iPlug2 host target; `galahhost`
  builds the parameters, graph and editor from the document.

## Pedal chain

`in -> drive (gain_db) -> waveshaper (hard, 2x) -> bias -> drive 2 (gain_db)
-> [waveshaper (soft, 4x) | waveshaper (hard, 4x)] -> mixer2 -> dc_block ->
low cut (svf HP) -> high cut (svf LP) -> presence (svf bell) -> level (gain_db)
-> echo -> out`

The `echo` is a short tempo-synced slapback that fattens the guitar: a
`tempo_sync` calculation sets its time to a 1/32 note at the host tempo, and
the Fat knob is its wet mix. The Mix macro drives the two parallel shaper
gains (`gain0 = mix`, `gain1 = 1 - mix`).

A `waveshaper` is one nonlinear stage - the curve only; the drive around it is
a separate gain node - so the pedal stacks clipping stages and blends two of
them in parallel: drive 2 fans out to the soft and hard shapers, and `mixer2`
sums them (its `gain0`/`gain1` are the blend). Every stage is a small
processor, so the pedal can be reordered, extended or turned into another
Standard Line pedal without new DSP code.

Levels follow the STD convention in `../README.md`: 0 dBFS = +12.5 dBu.
