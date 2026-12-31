# Editor tools: GalahLab and GalahStudio

## GalahLab

GalahLab is the pure graph editor (`.galahlab.json`). Every node body starts
with an inline name row above its parameters: click the value box to set a
display name and clear it to fall back to the type title. A custom name wins in
the header (over an exposure name too) and the node type is shown as a small
dim caption beneath whenever the header differs from the type title. Every
node header and probe-dropdown label carries a `#<stable id>` suffix for
consistent identification. Renaming is editor metadata and does not rebuild
the audio graph. The canvas dims a node when its own power toggle is off or a
structural switch disables it; the structural dim mask is cleared while a
rebuild is pending or failed so a stale compiled graph never dims nodes from
the current document. A subgraph node shows its referenced lab's exposed rows
labelled by the inner exposed node display name (falling back to the exposure
name/type), and those rows are normal editable parent bindings unless a
control wire drives them. Inner `exposed_file` nodes appear as file slot rows
with destination file sockets (`n<innerIndex>` slot key); selecting a file
stores the path in the subgraph node state and compiling the subgraph copies
it into the inner loader's file state, so parent `exposed_file` wires and
product file selection work through the composite. Exposed parameters are
explicit `exposed_value`/`exposed_output` nodes configured inline on the
canvas; exposed files use explicit `exposed_file` nodes. Loader nodes
(`nam_loader` / `ir_loader`) show both a user file row (`state["file"]`,
native dialog) and a bundled-default row (`state["default"]`, popup listing
`.nam`/`.wav` files under the document's adjacent `resources/` folder as
`resources/<relative>`). GalahLab's preview resolves bundled defaults from
that folder through the memory loaders. `level_normalize` nodes show their
`probe` as a live node-picker dropdown (probe nodes listed by name with `#id`,
refreshed on rename/add/remove) and a regular CALIBRATE button below the
parameter list (CALIBRATING... while busy). Calibration runs asynchronously
through `galahiplug/CalibrationRunner`; results update `gain_db` and the
measured output readouts in both the document and live graph, mark the document
dirty, and show a status line. Starting another calibration supersedes the
previous one; stale results are rejected by fingerprint and show a status
message. `auto_recalibrate` nodes track slice fingerprints and queue a fresh
calibration whenever a parameter, state or structural change rebuilds or
updates the live graph (or when auto is switched on), running one node at a
time through the same runner. If the last compile failed or a rebuild is
pending, parameter edits (including fixing the `probe` picker) keep the
document value and schedule a rebuild; `probe` changes always recompile so
reference validation runs again. Compile diagnostics name the stable node as
`node #<stable id> (index <position>)` to match node headers. Palette
categories are contiguous (one header per category), and routed wires keep a
24 px clearance around other nodes so they clear parameter connection sockets;
direct curves still avoid their own endpoint node bodies while ignoring only
the endpoint clearance padding.
Startup hook: `GALAH_LAB_DOCUMENT` opens a pure `.galahlab.json` graph (scripts
and captures cannot click the file dialog).

## GalahStudio

GalahStudio is one unified designer view:

- The left block has product metadata, the UI element list with
  add/edit/duplicate/delete/order actions, canvas size/tempo controls and the
  RESOURCES, CALIBRATE, THEME and LAYOUT/LIVE buttons. CALIBRATE runs the shared
  calibration service for the project graph's `level_normalize` nodes and
  applies consistent results to the packaged lab and live preview (shown as
  `CALIBRATING...` until the UI poll completes). `auto_recalibrate` nodes use
  the same fingerprint tracking and dirty queue as GalahLab after project
  rebuilds/resources changes, running one node at a time.
- The main area is the preview canvas: layout box editing is the default and
  LIVE toggles the interactive preview.
- Add/edit open a modal built on `ModalPopupControl`, with a `ListControl` of
  element types on the left and the selected element's properties on the
  right, using CREATE/CANCEL or UPDATE/CANCEL actions. Element types include
  `icon_toggle` (two-state icon toggle) and `tuner` (pitch display); style
  menus list the per-type styles (knob ticks/stepped/bipolar, slider
  vertical/bipolar, toggle Pill/Checkbox/Icon, label alignment/readout, meter
  mono/horizontal/compact, footswitch action). Element options add Footswitch
  Design/LED, Knob Centre fill, Icon off/on ids (icon ids from
  `IconCatalog.h`) and per-meter Low/High/Ideal low/Ideal high dB overrides.
  An Action footswitch hides the parameter field and takes an action name;
  the preview's `tap-tempo` action updates the stand-in preview tempo and
  status.
- Delete uses the confirmation modal. Clicking a modal backdrop dismisses the
  modal. The preset browser's DELETE also opens the shared `ConfirmModal`;
  cancelling returns to the browser and confirming deletes the loaded user
  preset.
- Undo/redo uses 100-entry snapshot histories (`Ctrl+Z` / `Ctrl+Shift+Z` and
  header buttons).

Startup hooks:

- `GALAH_STUDIO_ARCHIVE` - open a `.galahstudio.zip`.
- `GALAH_STUDIO_LAB` - import a main `.galahlab.json` plus its `resources/`
  folder.
- `GALAH_STUDIO_NEW_PROJECT` - open the new-project modal;
  `GALAH_STUDIO_NEW_PROJECT_LAB` preloads a lab path.
- `GALAH_STUDIO_LAYOUT` - start in box-drag mode.
- `GALAH_STUDIO_LIVE` - start in the interactive live preview.
- `GALAH_STUDIO_ADD_ELEMENT` - open the add-element modal.
- `GALAH_STUDIO_RESOURCES` - open the archive resources / loader defaults
  modal (add/remove `.nam`/`.wav` files and assign `nam_loader`/`ir_loader`
  `state["default"]` values in the main graph).
- `GALAH_STUDIO_THEME` - open the theme editor.

GalahStudio's lab import copies `.ttf/.otf/.png/.jpg/.jpeg/.nam/.wav` from the
lab's adjacent `resources/` folder; the RESOURCES modal (sidebar button) adds
files at the resource root by filename and removes selected files (clearing
loader defaults that reference them).

## Scratch drivers

Put scratch scripts under `.agent/temp/<branch>/`. Synthetic mouse/keyboard
input is only allowed when the user has explicitly approved interactive
control for the session; otherwise keep captures off-screen and non-interactive.
