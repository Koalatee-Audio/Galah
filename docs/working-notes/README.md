# Working notes

Practical notes for working on Galah: build/test setup, tool workflows,
iPlug2 gotchas, format rules and product-host details that are easy to
forget when picking the project up. They are split by subject so a new session
can load only the area it needs; add new findings to the matching file (or a
new subject file) rather than growing `AGENTS.md`.

- [build-and-tests.md](build-and-tests.md) - targets, build concurrency,
  plugin synthetic tests and headless test wiring.
- [editor-tools.md](editor-tools.md) - GalahLab/GalahStudio structure, startup
  hooks and designer conventions.
- [ui-capture.md](ui-capture.md) - off-screen capture, PrintWindow offsets and
  display/sleep gotchas.
- [formats-and-state.md](formats-and-state.md) - versioned split formats,
  legacy rejection, state ownership and serialization rules.
- [product-host.md](product-host.md) - `ProductPlugin`, product chrome,
  fit/scale windows, runtime file selection, presets and host state.
- [galahiplug-and-iplug.md](galahiplug-and-iplug.md) - controls, themes,
  layout clipping and iPlug2/Windows gotchas.
- [assets-and-installer.md](assets-and-installer.md) - archives, fonts/images,
  store-only zip rules and the Windows installer.
- [workflow.md](workflow.md) - commits, scratch files, where the project
  documentation lives and the docs-sync checklist before committing
  (`.opencode/skills/docs-sync/SKILL.md`).
