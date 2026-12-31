# Product host (`galahhost`)

- Product chrome is fixed by `galahhost` over the document UI: `ProductChrome.h`
  holds the shared geometry (header with the centred preset dropdown in every
  format; standalone-only footer with the status readout, the input
  Mono/Stereo toggle and the settings button). GalahLab and GalahStudio use the
  same footer for their own status readout, test-only input Mono/Stereo toggle
  and settings cog; GalahStudio draws product placeholders with the same
  functions. Its measurements come from `galahiplug::Theme::chrome` (derived
  from the type scale and padding by `Theme::ResetChrome()`); don't hard-code
  chrome sizes.
- Both tools reserve iPlug's 20 px corner-resizer square to the right of the
  footer controls because `IGraphics::GetMouseControl` checks the corner
  resizer before ordinary controls; otherwise the resize handle steals clicks
  from the settings cog.
- Products fit/scale their designed `UiSpec` canvas centered in the host or
  standalone window (the GalahStudio preview mapping):
  `ProductPlugin` rebuilds the layout on resize, scales the theme, element and
  chrome coordinates from `UiSpec.width`/`height`, and products set
  `PLUG_HOST_RESIZE 1`. On Windows the standalone wrapper adds
  `WS_THICKFRAME | WS_MAXIMIZEBOX`. Hosted VST3/CLAP then report
  `canResize() == true`.
- Product UI fit/scale gotcha: controls keep `const Theme&` references, so
  `ProductPlugin` owns the scaled theme (`mScaledTheme`) for the editor
  session. On resize `mLayoutFunc` removes every control, recomputes
  `mProductFrame`/`mProductScale`, then rebuilds `AttachEditor` and
  `AttachChrome`; do window-style or titlebar
  `SetWindowPos(SWP_FRAMECHANGED)` changes only on first editor attach, not
  during the resize layout, or the resulting `WM_SIZE` recursively re-enters
  layout.
- Mode choice for products: a standalone product's input mode is persisted in
  its app settings; VST3/CLAP host input layouts come from the connected host
  channels. The graph document stores no input layout.
- Product presets and host state: when a preset is applied from the editor,
  call `DirtyParametersFromUI()` after writing parameter values so a VST3 host
  updates its parameter view in a group edit; host-initiated restores keep
  using `OnParamReset`/`OnRestoreState` without it. Never leave test presets
  in `%APPDATA%\Koalatee Audio` after UI checks.
- User presets are `.galahpreset` JSON files under
  `<user config>/<manufacturer>/<product>/presets`; every state format and its
  migration path is listed in `docs/design/state-versions.md`.
- `ProductPlugin::ChooseExposedFile()` updates the runtime and calls
  `ApplyPendingRebuild()` immediately (OnIdle also retries); file selection is
  UI state and must not create a host parameter.
- Bundled loader defaults: a `nam_loader`/`ir_loader` node's `state["default"]`
  may be `resources/<path>` referring to the product archive's `resources/`
  entry. `galahhost::RegisterArchiveResourceLoaders` (used by `ProductRuntime`
  compile, GalahStudio's and GalahLab's preview compiles) overrides the loader
  factories to call the `galahnam` memory loaders; `state["file"]` from a user
  selection always takes precedence. A missing/malformed archive resource is
  reported in the `Prepare()`/`Rebuild()` error (GalahStudio shows `loader: ...`)
  and leaves the loader unloaded/pass-through; nothing is written to disk.
- Host state/preset restore keeps only user file selections; loader defaults
  and fixed model/IR paths are design-owned and re-read from the current
  archive by stable node id on restore (`ProductRuntime::CaptureGraph()` /
  `RestoreGraph()`). This makes product updates change bundled defaults without
  discarding user overrides; older blobs with saved defaults are overridden.
- Preset dropdown geometry and browser panel scale with the product theme;
  standalone footer controls must stay clear of the corner-resizer hit square.
- Tap tempo (`galahhost/TapTempo.h`): `ProductPlugin` handles the built-in
  `tap-tempo` UI action before calling the product's `OnUiAction` override.
- Calibration: `ProductPlugin` also handles the built-in
  `normalize:<stableNodeId>` UI action. `ProductRuntime::StartCalibration`
  snapshots the active graph and runs `galah::CalibrateGraph` on the shared
  calibration worker; `PollCalibration()` in OnIdle applies results through
  the document + live store, updates direct exposed-value gain controls and
  exposed-output readouts, and reports exposed ids so `ProductPlugin` can
  update the host parameter (`InformHostOfParamChange` +
  `SendParameterValueFromDelegate`) and attached controls. `level_normalize`
  exposed calibration actions bind product UI `button`/`icon_button`/Action
  footswitches as `exposed:<id>`, resolve subgraph action slots to the inner
  `level_normalize`, and store nested calibration as parameter overrides on
  the top-level subgraph node. Top-level nodes with `auto_recalibrate` On are
  queued when Prepare/Rebuild sees a
  changed slice fingerprint; clean rebuilds skip calibration. Computed
  `gain_db`, output readouts and exposed source values travel with graph
  state and presets; without auto-recalibrate a changed model/IR keeps the old
  gain until the action or calibration tool is run again.
  Intervals inside a 2 s timeout are averaged over the last 4 taps and clamped
  to 30..300 BPM; a longer gap starts a new tapping session without changing
  the current tempo. Standalone (`APP_API`) always uses the tapped tempo
  (default 120 BPM); plugin formats pass the host tempo when it is valid and
  otherwise fall back to the tapped/standalone tempo. The effective tempo is
  passed in every `ProcessContext` to `tempo_sync` and other control nodes.
