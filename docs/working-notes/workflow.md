# Workflow and documentation map

- Commit messages are one imperative sentence about the change ("Add ...",
  "Record ...", "Fix ..."), with no type prefixes.
- Put scratch scripts and temporary captures under `.agent/temp/<branch>/`,
  never in the repository root or other tracked locations; clean them up when
  done.
- The split formats are documented in `docs/design/state-versions.md`;
  `docs/plans/galah-platform.md` tracks the remaining phases,
  `docs/plans/pedal-vocabulary.md` covers the processor, logic and UI
  vocabulary for guitar/bass pedals, `docs/plans/ui-kit-followup.md` tracks
  the follow-up UI kit refinements and v4 schema revision, and
  `docs/plans/backlog.md` holds deferred work.
  `docs/design/processor-contract.md` is the processor/node contract.
- Update `docs/design/state-versions.md` whenever a version constant, chunk
  layout or preset format changes. Update docs/README/plans in the same change
  when behaviour, formats, tooling, UI or project vocabulary changes (also in
  the Definition of done in `AGENTS.md`).
- License and third-party notices: `LICENSE`, `THIRD_PARTY_NOTICES.md` and
  `LICENSES/`; Galah is MIT-compatible only and no bundled asset or dependency
  may prevent distribution under MIT.
- Local active plans live in `.agent/plans/`; long-lived plans live in
  `docs/plans/`. Move a plan to `docs/plans/` once it is longer-lived or
  survives a handoff.
