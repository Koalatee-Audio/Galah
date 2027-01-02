# Editor tools: GalahLab and GalahStudio

## GalahLab

GalahLab is the pure graph editor (`.galahlab.json`). Every node body starts
with an inline name row above its parameters: click the value box to set a
display name and clear it to fall back to the type title. A custom name wins in
the header and the node type is shown as a small dim caption beneath whenever
the header differs from the type title. Every
node header and probe-dropdown label carries a `#<stable id>` suffix for
consistent identification. Renaming is editor metadata and does not rebuild
the audio graph. The canvas dims a node when its own power toggle is off or a
structural switch disables it; the structural dim mask is cleared while a
rebuild is pending or failed so a stale compiled graph never dims nodes from
the current document. A subgraph node shows its referenced lab's exposed rows
labelled by the inner exposed node display name (falling back to
`Value`/`Output`/`File`/`Action`), and those rows are normal editable parent
bindings unless a control wire drives them. Inner `exposed_file` nodes appear
as file slot rows with destination file sockets (`n<innerIndex>` slot key);
selecting a file stores the path in the subgraph node state and compiling the
subgraph copies it into the inner loader's file state, so parent
`exposed_file` wires and product file selection work through the composite.
Inner `exposed_action` nodes appear as action slot rows with destination
action sockets (`n<innerIndex>`); a parent `exposed_action` wired to that slot
re-exposes the inner action. Action wires (and their drag preview) use the
theme accent colour, matching exposed-node headers, never white, so they stay
distinct from audio paths.
`level_normalize` nodes expose a `calibrate`
action socket beside their CALIBRATE button; `exposed_action` nodes have one
id row and an action source socket. Exposed parameters are explicit
`exposed_value`/`exposed_output` nodes configured inline on the canvas;
exposed files/actions use explicit `exposed_file`/`exposed_action` nodes.
The left sidebar has a unified `EXPOSED` list (parameters, files and actions
together, display order) with up/down controls beside the selected exposed
node. Clicking a row selects its node on the canvas, canvas selection
highlights the row, and reordering marks the document dirty and is undoable;
it is presentation metadata only (no DSP rebuild). Newly exposed, pasted and
exploded exposed nodes append to the end of the list.
Right-clicking a node parameter row/socket offers `Expose parameter` (or
`Expose as output` for `Output` parameters): it creates a preconfigured
`exposed_value`/`exposed_output` at a free canvas spot, derives its name,
unique slug id, finite domain (unbounded sides get a +/-1 fallback around the
current value), unit, display scale, value labels, stepped/Boolean/hidden
flags and initial value from `ParameterDesc` and the current stored value, and
wires it in the correct direction; an existing exposed source is offered as
`Select exposed ...` instead. Right-clicking a wired
`exposed_value`/`exposed_output` offers `Sync from target parameter`, which
refreshes those derived fields while preserving id, name, group, skew and
clamping the exposed value into the new range. Both commands are one undo step
and rebuild the DSP graph. Loader nodes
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
`Ctrl+C` copies the selected node into an in-memory clipboard and `Ctrl+V`
pastes a clone with fresh stable ids and a 24 px offset per repeat; wires whose
endpoints are both copied are remapped, copied exposed nodes get fresh unique
product ids, and paste is undoable. `Ctrl+Z`/`Ctrl+Shift+Z` (or `Ctrl+Y`)
undo/redo, `Ctrl+S` saves directly to the current document path (an untitled
document opens Save As), `Ctrl+Shift+S` always opens Save As, and `Ctrl+N`/
`Ctrl+O` create/open a document with discard confirmation while dirty. An open
text entry keeps its own undo and an open modal owns the keyboard. The header
shows the current file name or `Untitled`, appends ` *` while dirty and
tooltips the full path; Save and Save As are separate header icons.
The sidebar's output control is a bipolar `SliderControl` (-24..+24 dB, default
0 dB, readout shows the parameter's unit label as `0.0 dB`) with a next-to-it
`IconToggleControl` mute button; the lab opens muted by default (unmute
explicitly to monitor), and muting zeroes the preview output without changing
the slider value or the document. The footer status readout prefixes every
message with a category-colored Remix icon: Info (accent `i`), Success (green
check), Warning (amber `!`), Error (red `X`) and Busy (accent loader, e.g.
`calibrating...`); compile/subgraph/loader/calibration failures are Error,
stale or rejected actions are Warning, and long messages fit the footer width
with the full text in a tooltip. Dragging a
node (or a boundary node) updates its saved x/y position, marks the document
dirty and is recorded as one undo gesture without rebuilding the DSP graph.
`Save` writes directly even when the document is clean; the dirty state drives
the header ` *` indicator and the New/Open discard confirmation.
Startup hook: `GALAH_LAB_DOCUMENT` opens a pure `.galahlab.json` graph (scripts
and captures cannot click the file dialog).

## GalahStudio

GalahStudio is one unified designer view:

- The left block has product metadata, the UI element list with
  add/edit/duplicate/delete/order actions, canvas size/tempo controls and the
  RESOURCES, THEME and LAYOUT/LIVE buttons. There is no global CALIBRATE
  button: calibration is triggered by product UI `button`/`icon_button`/
  Action-footswitch elements bound to exposed actions (`exposed:<id>`), and
  nested actions calibrate the inner `level_normalize` node and store its gain
  as a parameter override on the top-level subgraph node. `auto_recalibrate`
  nodes use the same fingerprint tracking and dirty queue as GalahLab after
  project rebuilds/resources changes, running one node at a time. Start
  calibration status appears in the Studio status line.
- The main area is the preview canvas: layout box editing is the default and
  LIVE toggles the interactive preview.
- Add/edit open a modal built on `ModalPopupControl`, with a `ListControl` of
  element types on the left and the selected element's properties on the
  right, using CREATE/CANCEL or UPDATE/CANCEL actions. Element types include
  `icon_toggle` (two-state icon toggle), `icon_button` (borderless action
  glyph built on `IconButtonControl`) and `tuner` (pitch display); style
  menus list the per-type styles (knob ticks/stepped/bipolar, slider
  vertical/bipolar, toggle Pill/Checkbox/Icon, label alignment/readout, meter
  mono/horizontal/compact, footswitch action). Element options add Footswitch
  Design/LED, Knob Centre fill, Icon off/on/single ids (icon ids from
  `IconCatalog.h`, including `calibrate`) and per-meter
  Low/High/Ideal low/Ideal high dB overrides. A Button/IconButton or Action
  footswitch hides the parameter field and takes an action name; the preview's
  `tap-tempo` action updates the stand-in preview tempo and status, and
  `exposed:<id>` triggers that exposed graph action (including nested
  subgraph calibration) in the preview.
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
