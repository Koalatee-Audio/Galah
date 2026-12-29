# Editor tools: GalahLab and GalahStudio

## GalahLab

GalahLab is the pure graph editor (`.galahlab.json`). Exposed parameters are
explicit `exposed_value`/`exposed_output` nodes configured inline on the
canvas; exposed files use explicit `exposed_file` nodes. Startup hook:
`GALAH_LAB_DOCUMENT` opens a pure `.galahlab.json` graph (scripts and captures
cannot click the file dialog).

## GalahStudio

GalahStudio is one unified designer view:

- The left block has product metadata, the UI element list with
  add/edit/duplicate/delete/order actions, and canvas size/tempo/theme/layout
  controls.
- The main area is the preview canvas: layout box editing is the default and
  LIVE toggles the interactive preview.
- Add/edit open a modal built on `ModalPopupControl`, with a `ListControl` of
  element types on the left and the selected element's properties on the
  right, using CREATE/CANCEL or UPDATE/CANCEL actions. Element types include
  `selector` (rotary selector) and `tuner` (pitch display); style menus list
  the per-type styles (knob ticks/stepped/bipolar, slider vertical/bipolar,
  label alignment/readout, meter mono/horizontal/compact, footswitch action).
  An Action footswitch hides the parameter field and takes an action name;
  the preview's `tap-tempo` action updates the stand-in preview tempo and
  status.
- Delete uses the confirmation modal. Clicking a modal backdrop dismisses the
  modal.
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
- `GALAH_STUDIO_THEME` - open the theme editor.

## Scratch drivers

Put scratch scripts under `.agent/temp/<branch>/`. Synthetic mouse/keyboard
input is only allowed when the user has explicitly approved interactive
control for the session; otherwise keep captures off-screen and non-interactive.
