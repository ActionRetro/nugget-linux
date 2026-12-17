# nugui

C++ controls on the desktop's SDK (`../nugapp`), for the native apps of the
68030 Macs (the SE/30; the NeXT would build them with `-DNEXT`). They're
drawn the way the desktop draws its own: Chicago, rounded buttons with the default one ringed, the
Mac's pop-up menus and check boxes, fields and lists in a black frame,
scroll bars with arrows, a gray track and a white thumb, and grayed
controls dimmed. Not for the Plus: its apps stay C (its toolchain has no
C++).

- **Controls:** `Label`, `Button` (`def` for the ringed default), `Check`,
  `Popup`, `Field` (single-line, on the SDK's `nugfield` editing; `secret`
  for passwords), `Scroll` (down the side, or across if it's made wider
  than tall; an arrow or the track held scrolls again and again), `List`
  (columns, one or many picked, W/S and the arrows, D or Return to open;
  a column's `line` makes rows of two lines), and `Splitter` (a divider
  between panes, dragged: `on_moved` says where, the app lays them out;
  the pointer shows which way it goes).
- **Text** (`nugui_text.cxx`): `TextView`, read-only paragraphs of styled
  spans (bold, links, monospaced, quotes with a bar for each level,
  indents, rules), wrapped to its width and scrolled with the desktop's
  own scroll; and `TextEdit`, a multi-line editor (word wrap, the
  selection by dragging, double- and triple-click, the clipboard, Undo),
  drawing only the rows that changed.
- **Windows:** each widget draws only what changed (`redraw`), and a
  window's dirty parts are drawn and sent to the desktop in one batch
  before each wait. Tab moves the focus, Return pushes the default button,
  and Escape or Command-period the cancel one. Widgets follow a resize by
  their `anchor`.
- **The app:** `App::get()` runs one loop over the desktop's events, any
  file descriptors it's given (`watch`: a worker thread's pipe) and timers
  (`after`). Menus are added with `menu` and `item`; the Edit menu's
  standard items go to the focused field.
- **Alerts:** `alert`, `ask`, `choose` (three buttons: Don't Save, Cancel,
  Save) and `input`, laid out as the desktop's own
  (`wrap_text` wraps words the same way for an app's own labels).
- **Closing:** every window's close box only asks (`NUG_ASK_CLOSE`), so a
  window's `on_close` can keep it open ("Close without sending?").

Text is UTF-8. The desktop's Chicago draws printable ASCII, so `to_chicago`
makes the rest plain for showing (é as e, curly quotes straight); the text
itself is kept as it is.

Build an app with `build-030.sh OUT app.cxx` in the project's container
(`demo.cxx` is a test of every control, `editdemo.cxx` of the text ones).
Apps that need more libraries build nugui.cxx (and nugui_text.cxx) and
`../nugapp/nugapp.c` in with their own sources, as `../../ftp/make-ftp.sh`
and `../../mail/make-mail.sh` do.

`NUGUI_TRACE=1` logs the desktop's events and each wait to stderr.
