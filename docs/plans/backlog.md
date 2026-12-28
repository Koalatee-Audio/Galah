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
