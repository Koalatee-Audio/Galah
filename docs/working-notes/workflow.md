# Workflow and documentation map

- Commit messages are one imperative sentence about the change ("Add ...",
  "Record ...", "Fix ..."), with no type prefixes.
- Put scratch scripts and temporary captures under `.agent/temp/<branch>/`,
  never in the repository root or other tracked locations; clean them up when
  done.
- Single sources of truth:
  - `docs/design/architecture.md` - current application/architecture state,
    dependency direction, flows, registry differences and active-plan links.
  - `docs/design/processor-contract.md` - implemented processor/node/port/
    parameter contract only (no proposals, phase status or next steps; those
    go in `docs/plans/` or `docs/plans/backlog.md`).
  - `docs/design/state-versions.md` - all format versions, schema shapes,
    migration and rejection policy.
  - `docs/design/ui-elements.md` - `UiSpec` element/style/default-size/
    validation/factory/host/gallery lookup.
  - `docs/plans/` - active/completed plans and `backlog.md`.
  - `docs/working-notes/` - gotchas, tools and workflows.
- **Before every commit**, run the docs-sync skill/checklist
  (`.opencode/skills/docs-sync/SKILL.md`): update the applicable design docs,
  active plan checkboxes, README (only user-facing/links, avoid duplicating
  mutable status/versions) and working notes; keep contracts contract-only and
  `AGENTS.md` free of implementation/planning history. Update
  `docs/design/state-versions.md` whenever a version constant, chunk layout,
  UI schema shape or preset format changes.
- Git commit/push permissions follow `.agent/AGENT_INSTRUCTIONS.md` for the
  active mode; never commit on `develop`/`main`.
- License and third-party notices: `LICENSE`, `THIRD_PARTY_NOTICES.md` and
  `LICENSES/`; Galah is MIT-compatible only and no bundled asset or dependency
  may prevent distribution under MIT.
- Local active plans live in `.agent/plans/`; long-lived plans live in
  `docs/plans/`. Move a plan to `docs/plans/` once it is longer-lived or
  survives a handoff.
