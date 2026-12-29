---
name: docs-sync
description: Sync Galah design docs, plans, README and working notes before committing. Use before every commit or whenever a change touches processors, UI elements, formats, architecture, tooling or user-visible behavior.
---

# Documentation sync before commit

Run this checklist before committing any change in Galah. A change is not done
until the applicable documents match the code and tests. Do not add planning
or implementation history to `AGENTS.md` or to contracts; put that in plans or
backlog.

## Single sources of truth

- `docs/design/architecture.md` — current application/architecture state,
  dependency direction, data flow, registry responsibilities and active-plan
  pointers. Update it whenever the architecture, tools, components or current
  state changes.
- `docs/design/processor-contract.md` — implemented processor/node/port/
  parameter contract only. No proposals, phase plans, next steps or active
  status. Proposed/next work goes in `docs/plans/` or `docs/plans/backlog.md`.
- `docs/design/state-versions.md` — the single source for every persisted
  format version, schema shape, migration and rejection policy.
- `docs/design/ui-elements.md` — the `UiSpec` element/style/default-size/
  validation/factory/host/gallery lookup. Update it with every UI element,
  style, binding or factory change.
- `docs/plans/` — active/completed plans; update checkboxes, decisions,
  deviations and handoff notes. Deferred/proposed work goes in
  `docs/plans/backlog.md`.
- `docs/working-notes/` — practical gotchas, tool workflows and capture notes.
- `README.md` — user-facing overview/build/format links. Avoid duplicating
  mutable status/version detail that belongs in design docs.

## Checklist

1. **Identify the change type(s):**
   - processor/parameter/port/semantics → update
     `docs/design/processor-contract.md`, `docs/design/architecture.md` if the
     component list/flow changed, and `docs/design/state-versions.md` if a
     persisted format changed;
   - UI element/style/mapping → update `docs/design/ui-elements.md`,
     `docs/design/processor-contract.md` UI contract paragraph if behavior
     changed, `src/GalahStudio` editor/validation and the Control Gallery;
   - format/schema/version → update `docs/design/state-versions.md`, bump or
     explicitly record an approved exception, update tests and the checked-in
     BinChicken archive if required;
   - architecture/library/tool/registry/flow → update
     `docs/design/architecture.md` and `AGENTS.md` only if a rule changed;
   - plan work → update checkboxes and the plan's handoff/decisions; move
     deferred items to `docs/plans/backlog.md`;
   - tooling/capture/build gotcha → update the matching
     `docs/working-notes/` file.
2. **Update affected docs in the same change set** as code/tests. Never leave
   stale status headers, version numbers, element tables or contract notes.
3. **Keep contracts contract-only.** Move proposals/next steps to
   `docs/plans/` or `docs/plans/backlog.md`.
4. **Check `AGENTS.md`** only for durable rules/pointers/verification changes;
   keep implementation and planning notes out of it.
5. **Update `README.md`** when user-facing behavior, build steps, formats or
   plan links change; keep long-form details in design docs/working notes.
6. **Update the active plan** (`docs/plans/` or `.agent/plans/`) checkboxes and
   record what was and was not verified. Deferred items belong in
   `docs/plans/backlog.md`.
7. **Update tests/captures** required by the changed area and run the
   verification in `AGENTS.md` (release build, `ctest`, ASan for DSP, dark/light
   captures for UI, validators/state checks for host changes).
8. **Check clean scratch state** (`.agent/temp/<branch>/` cleaned; no
   generated artifacts outside ignored folders).
9. **Only then commit**, following `.agent/AGENT_INSTRUCTIONS.md` for the
   active mode's commit/push permissions.

## Documentation drift checks

- If you add/remove an element type or style, update
  `docs/design/ui-elements.md`; `tests/test_ui_spec.cpp` checks that every
  element type and style name appears there.
- If you touch a version constant or schema field, update
  `docs/design/state-versions.md` and its rejection/round-trip tests.
- Before finishing, search the docs for stale phase/status/version wording
  around the area you changed (`rg "v[0-9]|Phase|open|remaining|TODO" docs`).
