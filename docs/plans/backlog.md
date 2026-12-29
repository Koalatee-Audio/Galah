# Backlog

Deferred ideas that no phase owns yet. Each entry says what it is, why it was
deferred and what would bring it back.

- **Sample-accurate parameter automation.** Apply host automation at its exact
  sample offset inside a block (by splitting the block or passing per-sample
  ramps) instead of at block boundaries.
  - Deferred 2026-12-21: parameter smoothing already removes clicks, and the
    added runtime complexity is mostly inaudible.
  - Revisit if a product needs exact timing (a hard gate, for example). Even
    then, prefer a targeted event input to that one processor over making the
    whole runtime sample-accurate.
- **Buffer/looper and reverse effects.** `looper`/`buffer` primitives for
  record/play/overdub/freeze/stutter, `reverse_delay`, maximum loop length,
  clear/undo, transport states and the host/UI actions that drive them.
  - Deferred 2026-12-29 from `docs/plans/pedal-vocabulary.md`: they need
    preallocated buffers, stateful transport commands and host actions, so they
    were separated from the current pedal vocabulary phases.
  - Revisit when a product needs looping, freeze, glitch/stutter or reverse
    delay; bring back the real-time buffer and action design together with
    tests.
- **Frequency shifter and vocoder/talk-box effects.** `frequency_shifter`
  and/or `vocoder`/`talkbox` primitives (building formant/talk-box chains from
  `band_splitter` + `envelope_follower` + `vca` where possible).
  - Deferred 2026-12-29 from `docs/plans/pedal-vocabulary.md`: larger specialty
    algorithms outside the current pedal vocabulary phases.
  - Revisit when a product needs those effects; prove composites first and add
    a new DSP primitive only where composition cannot cover it.
