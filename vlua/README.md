# VisualLua

VisualLua makes programs on Nugget Linux the way Visual Basic did. You draw
buttons, text boxes and lists on a form, set their properties, and write a
little Lua code for what should happen when someone clicks or types. Run
tries the program at once, and Make App turns it into an app of its own.

It runs on the 68030 Macs (the SE/30). Open it from Apps > Developer.

## Your first program

1. VisualLua opens with three windows: the **form** you're making (left),
   the **Toolbox** with the **properties** list under it (right), and,
   when you ask for it, the **code**.
2. Click the Button tool in the Toolbox (the rounded rectangle), then drag
   on the form to draw a button. Draw a Label the same way.
3. With the button picked, find **Caption** in the properties list, type
   `Say Hello` in the field under the list, and press Return.
4. Double-click the button. The code window opens with an empty function,
   `Button1_Click`, the code that runs when the button is clicked. Type
   inside it:

   ```lua
   Label1.Caption = "Hello!"
   ```

5. Choose Run > Start (Command-R). Your form appears as a real window.
   Click the button, and the label changes. Close the window (or Run >
   Stop, Command-period) to go back to designing.
6. File > Save Project (Command-S) keeps it in Nugget HD's VisualLua folder.
   File > Make App... makes it an app in Nugget HD's Applications folder.

The examples (File > Open Project..., the ones marked "Examples:") are
small, complete programs to read and change: Hello, Clock, Sketch, To Do
and Guess; Weather, which asks a weather API on the internet (a Web
control, and JsonDecode); three widgets to leave open in a corner, each
refreshing itself with a Timer -- Headlines (Hacker News's front page, its
RSS read with Lua's patterns), Exchange Rates and Word of the Day (two Web
controls, one after the other); and three games: Snake, Pong and
Tic-Tac-Toe.

## Designing

- **Drawing a control.** Pick a tool, then drag on the form, or just click
  for its usual size. The Toolbox goes back to the pointer afterwards.
- **Picking, moving, sizing.** Click a control to pick it (the black
  handles show which). Drag it to move it, or drag a handle to size it.
  Click the form's empty part to pick the form itself. The arrow keys (or
  W, A, S, D) move the picked control a pixel at a time, Tab picks the
  next one, and Delete deletes it. Edit > Cut, Copy and Paste work on
  controls.
- **The form's size** is its window's: drag its size box.
- **Properties.** Pick one in the list, type its value in the field under
  the list, and press Return. A true-or-false one turns over with a
  double-click. The pop-up above the list picks a control by name.
- **Names.** Each control has a Name, which is how your code reaches it.
  Rename one and its functions in the code are renamed with it.

## Menus

View > Menu Editor... (Command-E) gives your program menus of its own, in
the menu bar while it runs (up to three, beside VisualLua's).

- **New Menu** adds a menu; type its title in Caption.
- **New Item** adds an item to the menu picked: its Caption is what's
  shown, its Name what your code calls it (it follows the caption,
  `New Game` becoming `mnuNewGame`, till you type one of your own), and
  its Command-key a letter.
- **New Line** puts a line between items. **Move Up** and **Move Down**
  reorder; **Delete** deletes.
- **Write Code** goes to the item's function: choosing it calls
  `mnuNewGame_Click()`.

In code, an item has `Checked` (a check mark by it) and `Enabled`:
`mnuPause.Checked = true`. While your program runs inside VisualLua, its
own File items are off, so Command-N, O, S and E are your program's.

## Code

Each control is reachable in code by its name, and so is the form (by its
name, or simply `Form`). Properties are read and set with a dot:

```lua
Label1.Caption = "Total: " .. total
if CheckBox1.Value then ... end
TextBox1.Text = ""
Button1.Enabled = false
```

**Events** are functions named for the control and what happened to it:
`Button1_Click()`, `TextBox1_Change()`, `Form1_Load()`. Double-click a
control to write its main one. The code window's two pop-ups (the control,
then the event) go to any of them, writing an empty one if it isn't there
yet.

**Methods** are called with a dot or a colon, whichever you like:
`ListBox1.AddItem("milk")` or `ListBox1:AddItem("milk")`.

Lines outside any function run once, when the program starts, before
`Form1_Load`.

### The controls

| Control | Properties | Events | Methods |
|---|---|---|---|
| Form | Caption, Width, Height (read) | Load, KeyPress(key), Unload | |
| Label | Caption, Align ("left", "center", "right"), Bold | Click | |
| Button | Caption, Default (Return pushes it) | Click | |
| TextBox | Text, Password | Change, Enter (Return pressed) | Clear, SetFocus |
| CheckBox | Caption, Value (true or false) | Click | |
| ComboBox | Items, ListIndex, Text (read), ListCount (read) | Change | AddItem, RemoveItem, Clear |
| ListBox | Items, ListIndex, Text (read), ListCount (read) | Click, DblClick | AddItem, RemoveItem, Clear |
| TextArea | Text | Change | Clear, SetFocus |
| Timer | Interval (milliseconds), Enabled | Timer | |
| Canvas | | MouseDown(x, y), MouseMove(x, y), MouseUp(x, y) | Line, Box, Fill, Point, Text, Cls |
| Web | Busy, Status, Text, URL (all read) | Done(text, status), Error(message) | Get, Post, Cancel |
| Menu item | Checked, Enabled | Click | |

Every control except the Timer and the Web also has Left, Top, Width, Height, Enabled,
Visible and Name. Setting Left or Width moves or sizes it while the
program runs.

- **Lists count from 1**, as Lua's tables do. `ListIndex` is the picked
  item's number, 0 when nothing's picked. `Items` is a table of strings
  (set it to a table, or to `"one|two|three"`). `AddItem(text)` adds at
  the end, `AddItem(text, n)` at place n; `RemoveItem(n)` takes one out.
- **KeyPress** gets the key typed: a letter (`"a"`), or `"Up"`, `"Down"`,
  `"Left"`, `"Right"`, `"Return"`, `"Escape"`, `"Tab"`, `"Backspace"`,
  `"Delete"`, `"Home"`, `"End"`, `"PageUp"`, `"PageDown"`. Keys typed into
  a text box go to the text box instead.
- **A Timer** isn't seen while the program runs. Every Interval
  milliseconds it calls its Timer event (`Timer1_Timer()`) while it's
  Enabled; set Enabled to false to stop it.
- **A Web** isn't seen while the program runs either: it talks to the
  internet. `Web1.Get(url)` asks for a web address (`http://` or
  `https://`) and returns at once; when the answer comes, `Web1_Done(text,
  status)` gets it, `status` the server's number (200 is good, 404 not
  found). If the internet can't be reached at all, `Web1_Error(message)`
  says why. While it waits the program goes on, and `Web1.Busy` is true.
  - `Post(url, body [, contentType [, headers]])` sends something
    (`contentType` is `"application/json"`, say; a form's, else).
  - `Get(url, headers)` and Post's `headers` are a table of a request's
    headers: `{ Authorization = "Bearer " .. key }`.
  - One request at a time per Web control: a new `Get` forgets the one
    before, and so does `Cancel()`. For two at once, use two Web controls.
  - The answer's kept in `Text` and `Status`; `URL` is where it came from.
    An answer bigger than 4 MB is cut off.
  - HTTPS is checked as a browser checks it. On a 16 MHz Mac its
    handshake takes a few seconds; the window answers meanwhile.
- **A Canvas** is a picture. Its coordinates start at 0, 0 at its top left.
  It keeps everything drawn on it, so there's nothing to draw again later:
  - `Line(x1, y1, x2, y2)`, `Box(x1, y1, x2, y2)` (an outline),
    `Point(x, y)`
  - `Fill(x1, y1, x2, y2 [, color])`, the color `"black"` (the usual),
    `"gray"` or `"white"`
  - `Text(x, y, words [, bold])`
  - `Cls()` clears it

### Talking to the person

| | |
|---|---|
| `MsgBox(text)` | says something, with an OK button |
| `Ask(text [, ok [, cancel]])` | asks; true if they pressed OK (or your word for it) |
| `InputBox(prompt [, default])` | asks for words; nil if they pressed Cancel |
| `Beep()` | the beep |
| `print(...)` | writes a line under the code (for finding problems) |
| `End()` | stops the program |
| `JsonDecode(text)` | an API's JSON as Lua: objects and lists are tables (lists count from 1), `null` is nil; on a mistake, nil and what's wrong |
| `JsonEncode(value)` | a Lua value (a table, a string, a number) as JSON text, to Post |
| `UrlEncode(text)` | words fit to go in a web address: `"New York"` is `"New%20York"` |

All of Lua 5.4's own library is there too: `string`, `table`, `math`
(`math.random`), `os` (`os.date`, `os.time`), and `io` for files
(`io.open("/hd/notes.txt", "w")`). [lua.org/manual/5.4](https://www.lua.org/manual/5.4/)
is the reference, and *Programming in Lua* the book.

### When something goes wrong

If the code has a mistake, the program stops, the code window shows the
line, and an alert says what went wrong. A function that runs for more
than 15 seconds without finishing is stopped too, since it's probably a
loop that never ends. For something that should keep happening, use a
Timer.

## Projects and apps

- Projects are kept in Nugget HD's VisualLua folder, as `.vlu` files:
  plain text, a line for each control, then the code. The examples are in
  its Examples folder.
- **Make App** writes an app into Nugget HD's Applications folder. It's
  VisualLua's own runner with your project inside, so it's one file, runs
  without VisualLua, and can be copied to another SE/30. Open it from
  Nugget HD's Applications folder.

## How it's made

- `project.cxx`: the project, the kinds of control (their properties and
  events), and the `.vlu` file.
- `widgets.cxx`: the controls as nugui widgets (`../userland/nugui`), the
  same ones in the designer and in the running program, plus the canvas,
  a label that can be clicked, and the timer's icon.
- `run.cxx`: a running program. Its Lua state holds an object for each
  control, whose properties and methods reach the widgets. Events call the
  code's functions by name. A count hook stops an endless loop, and
  `End()` unwinds through an error of its own.
- `vlua.cxx`: the designer (the Toolbox, the properties, the form with its
  handles, the code), files, Make App, and the runner for a made app.
  The windows open where they belong (`nug_window_at`, the desktop's
  `NP_PLACE`). An app may have only four windows, so the form being made
  is put away while the program runs.

Build: `./make-vlua.sh` (it fetches Lua 5.4.9 with `./fetch.sh`, checked
against lua.org's checksum, never committed) → `build/VisualLua`.
`../mac030/make-mac030.sh` puts it in `/apps` and the examples in Nugget
HD's VisualLua folder.

Testing: `VLUA_TEST="open FILE;run;click Button1;dump;quit"` runs steps a
second apart, printing alerts instead of waiting on them. `dump` prints the
project and what the program printed; `add TYPE X Y`, `pick NAME`,
`set PROP VALUE`, `handler EVENT`, `type TEXT`, `text NAME WORDS`, `make
NAME` and `save PATH` do what the designer does; `key K` presses a key on
the running form, `menu NAME` chooses a menu item, `lua CODE` runs a line
in the running program, and `menueditor` opens the Menu Editor. Under qemu-m68k it runs
with a stand-in for the desktop, and the windows themselves were checked in
MAME.
