# Editor tools: GalahLab and GalahStudio

## GalahLab

GalahLab is the pure graph editor (`.galahlab.json`). Every node body starts
with an inline name row above its parameters: click the value box to set a
display name and clear it to fall back to the type title. A custom name wins in
the header (over an exposure name too) and the node type is shown as a small
dim caption beneath whenever the header differs from the type title. Renaming
is editor metadata and does not rebuild the audio graph. Exposed parameters are
explicit `exposed_value`/`exposed_output` nodes configured inline on the
canvas; exposed files use explicit `exposed_file` nodes. Loader nodes
(`nam_loader` / `ir_loader`) show both a user file row (`state["file"]`,
native dialog) and a bundled-default row (`state["default"]`, popup listing
`.nam`/`.wav` files under the document's adjacent `resources/` folder as
`resources/<relative>`). GalahLab's preview resolves bundled defaults from
that folder through the memory loaders. Startup hook:
`GALAH_LAB_DOCUMENT` opens a pure `.galahlab.json` graph (scripts and captures
cannot click the file dialog).

## GalahStudio

GalahStudio is one unified designer view:

- The left block has product metadata, the UI element list with
  add/edit/duplicate/delete/order actions, canvas size/tempo controls and the
  RESOURCES, THEME and LAYOUT/LIVE buttons.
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
