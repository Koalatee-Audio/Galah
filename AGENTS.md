# Agent instructions

Galah is the shared audio platform for Koalatee Audio: a reusable sound
transformation graph plus a UI toolkit that products (Dropbear Loader first)
are built on. These rules apply to every agent and every change in this
repository. Workspace-specific operational constraints live in
`.agent/AGENT_INSTRUCTIONS.md`; read it before starting.

## Precedence

1. Explicit user instruction.
2. Workspace constraints in `.agent/AGENT_INSTRUCTIONS.md`.
3. This file.

If a request conflicts with licensing, real-time audio safety or state-format
rules, stop and ask instead of guessing.

## Project invariants

- **Stay MIT-compatible.** The license is not decided yet, but no code, asset,
  dependency or other resource may prevent releasing this project under the
  MIT license. Prefer MIT/BSD/Apache/zlib/OFL/public-domain inputs and flag any
  conflict before adding it.
- **Leave changes uncommitted** unless the user explicitly asks for a commit.
- **Keep the audio thread real-time-safe:** no allocation, locks, file I/O,
  logging or blocking calls while processing audio.
- **Respect the dependency direction:** `galah` (DSP/graph) depends on nothing
  local; `galahiplug` may depend on `galah` and iPlug2; products depend on Galah,
  never the other way around.
- **`galah` stays headless.** No iPlug2, IGraphics, UI headers or product code
  in the DSP library.
- **Do not modify third-party code** (once vendored under `external/`) unless
  the user asks.
- **Never change a state format silently.** Version it and document it.

## Architecture map

- **`libs/galah`** - platform core: transformation/processor contract, ports
  and channel layouts, wires and mixers, graph compilation, latency
  compensation and graph state. Headless and unit-testable.
- **`libs/galahiplug`** - reusable iPlug2 controls and transformation views.
  Depends on `galah`; never the reverse.
- **`libs/galahost`** - (later) generic product wrapper that turns a graph
  preset plus a UI skin into an app/VST3.
- **`docs/plans/`** - long-lived plans.
- **`src/`** - tools: whole applications built on the platform (GalahLab).
- **`tests/`** - first-party tests for the libraries.

Product-specific code (pedal skins, presets, the Dropbear Loader shell) stays
in the product repository.

## Design rules

- One responsibility per file; headers are self-contained and include their
  direct dependencies.
- Prefer small named functions and explicit ownership.
- A transformation declares its ports and latency; the graph owns the buffers
  and the routing.
- Description (UI thread) and runtime (audio thread) graphs are separate;
  edits move one way through a handoff.
- Geometry and drawing live in `galahiplug`, never in `galah`.
- Keep the control gallery current: `examples/ControlGallery` is the visual
  reference for the `galahiplug` kit, one row per component with its class
  name, its parameter description and a live example. A change that adds,
  removes or restyles a UI component updates the gallery in the same change
  set. After a theme or style change, rebuild and look at it: layout that
  clips text is a bug, so derive row sizes from the controls' preferred size
  instead of hard-coding them.

## Code style

- C++20, standard library, value semantics, RAII.
- Match the surrounding style: 2-space indentation, `mCamelCase` members,
  `pCamelCase` pointer arguments.
- Namespaces are lowercase: `galah::`, `galah::iplug::`.
- Qualify iPlug types (`iplug::`, `igraphics::`) in headers.
- Do not mix reformatting with behaviour changes.

## Verification

```powershell
cmake --preset windows-x64
cmake --build --preset release
ctest --preset release
```

- Build before claiming a change works, and report exactly what was and was
  not verified.
- DSP changes: run the test suite (and the ASan build when it exists).

## Plans and handoff

- Active plans go in `.agent/plans/`; long-lived plans in `docs/plans/`.
- Keep one task per change set, update checkboxes and record deviations in the
  plan.

## Definition of done

- The change builds and the tests pass (or the unverified part is reported).
- The diff is focused and follows the dependency direction above.
- No scratch files or build artifacts are left outside the ignored folders.
- Changes remain uncommitted unless the user asked for a commit.
