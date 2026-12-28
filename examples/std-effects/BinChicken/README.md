# Bin Chicken (STD)

The first Standard Line product: a boutique black-metal distortion pedal,
built by `galahhost` from its product studio archive.

## Files

- `BinChicken.galahlab.json` - the pure pedal graph: nodes, wires, positions
  and the inline exposure nodes (Drive, Bias, Low, High, Presence, Level, Fat,
  Mix and Bypass). It opens in GalahLab like any lab file.
- `BinChicken.galahstudio.zip` - the product project: metadata, UI spec/theme,
  the main lab file and the packaged fonts/background image. GalahStudio edits
  it and `galah_add_product()` embeds it into the product binary.
- `BinChicken.audition.galahlab.json` - the lab test rig: the same pedal
  followed by a clean NAM amp model and a cab IR. Lab only; the product graph
  stays the pedal alone. The amp and cab paths are relative to the repository
  root, so launch the lab from there (`run-galahlab.bat` does).
- `BinChicken.cpp` / `config.h` - the thin iPlug2 host target; `galahhost`
  builds the parameters, graph, editor chrome and preset browser from the
  archive and this product adds only the embedded archive and the
  `ID_PREFERENCES` settings action.
- `resources/` - the source fonts and `background.png`, packaged into the
  archive and referenced by file name; a new font or image must be added to
  both the archive and the theme/UI references. The archive also carries
  `resources/fonts/remixicon.ttf` and `resources/fonts/fontaudio.ttf` for the
  shared product chrome.

## Header, footer and presets

The product wrapper draws a header with the searchable preset dropdown in
every format (standalone, VST3 and CLAP); the designed UI canvas is fit/scaled
and centered when the window is resized. The standalone app adds a footer with
the DSP/latency readout, the Mono/Stereo input test toggle and the settings
button. Presets are stored as `.galahpreset` JSON files under
`%APPDATA%\Koalatee Audio\Bin Chicken\presets` on Windows (with platform
equivalents on macOS/Linux); the built-in **Default** preset restores the
document's defaults. See `docs/design/state-versions.md` for the versioned
state formats and migration path.

## Pedal chain

`in -> hub (gain) -> [dry | drive (gain_db) -> waveshaper (hard, 2x) -> bias ->
drive 2 (gain_db) -> [waveshaper (soft, 4x) | waveshaper (hard, 4x)] -> mixer2
-> dc_block -> low cut (svf HP) -> high cut (svf LP) -> presence (svf bell) ->
level (gain_db) -> echo] -> bypass mixer2 -> out`

The `echo` is a short tempo-synced slapback that fattens the guitar: a
`tempo_sync` logic node sets its time to a 1/32 note at the host tempo, and
the Fat knob is its wet mix. The `mix` value node drives the two parallel shaper
gains through control wires (`gain0 = mix`, and `gain1 = 1 - mix` via a
`scale_offset` node).

The output `mixer2` is the pedal's on/off: its `gain0` (dry) follows the
`bypass` value node and its `gain1` (wet) is `1 - bypass` through a
`scale_offset` node. Every exposed knob is a named value node in the graph wired
to the parameter it drives. The footswitch and LED elements bind to the exposed
`bypass` parameter through their ordinary `parameter` field, so a product with
no bypass branch has no global on/off at all. The LED uses the "On When Low"
style so it lights while the effect is engaged (`bypass == 0`). Logic nodes are
ordinary graph nodes: disabling one in the lab bypasses its writes.

A `waveshaper` is one nonlinear stage - the curve only; the drive around it is
a separate gain node - so the pedal stacks clipping stages and blends two of
them in parallel: drive 2 fans out to the soft and hard shapers, and `mixer2`
sums them (its `gain0`/`gain1` are the blend). Every stage is a small
processor, so the pedal can be reordered, extended or turned into another
Standard Line pedal without new DSP code.

Levels follow the STD convention in `../README.md`: 0 dBFS = +12.5 dBu.
