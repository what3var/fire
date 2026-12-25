# Dialogs (`#import "dialogs"`)

The standard library `dialogs` (package `fire-dialogs`, project `packages/dialogs`, fire only) has the dialogs a program needs now and then: choosing a file to open,
a file to save, a folder, and a message with buttons - like the common dialogs of Windows. They are built with the user interface library (`ui`) and use
`filesystem`, so they look and work the same everywhere a window can open (Windows, Linux, macOS, in the VM and in a native program); they are no dialogs of the
operating system.

![The open file dialog](../images/dialog-open.png)

```fire
#import "dialogs"

var path = Dialogs.OpenFileDialog.Show("Text files|*.txt|All files|*.*")     // undefined when cancelled
if (path != undefined) { print(IO.File.ReadAllText(path)) }

var target = Dialogs.SaveFileDialog.Show("Text files|*.txt", "notes.txt")
var folder = Dialogs.FolderBrowserDialog.Show("Where should the pictures go?")

if (Dialogs.MessageBox.Show("Save the changes?", "Editor", Dialogs.MessageBoxButtons.YesNoCancel) == Dialogs.DialogResult.Yes) { print("save") }
```

With more settings, like in .NET:

```fire
var d = new Dialogs.OpenFileDialog()
d.Title = "Open a picture"
d.Filter = "Pictures|*.png;*.bmp;*.gif|All files|*.*"
d.FilterIndex = 1
d.InitialDirectory = IO.Directory.GetHomeDirectory()
if (d.ShowDialog() == Dialogs.DialogResult.OK) { print(d.FileName) }
```

Several files:

```fire
var d = new Dialogs.OpenFileDialog()
d.MultiSelect = true
d.Filter = "Pictures|*.png;*.bmp|All files|*.*"
if (d.ShowDialog() == Dialogs.DialogResult.OK) { foreach (path in d.FileNames) { print(path) } }
```

`FileNames` is a property of the dialog: the list belongs to the dialog and goes with it. Read it while the dialog is there, or keep a list of your own with
`copy` - `var names = copy d.FileNames` - when the names are needed after the dialog is gone. A method that **returns** a list gives its caller the ownership:
`Dialogs.OpenFileDialog.ShowMultiple(...)` returns a copy that belongs to the caller.

A dialog is **modal**: `ShowDialog()` (and `Show`) open a window of their own on `WindowManager.Default` with `Window.Show(true)` ([windows](windows.md#run-show-and-tick)) and return when
the user is done; meanwhile the other windows of that manager take no input but go on being shown. It works from a click handler of an interface (`Run()` or `Show()`)
as well as from a program without any window (the manager then gets its thread). Closing the window with its frame or Escape cancels.

`Dialogs.DialogWindow.OwnTitleBar = true` (static, for all dialogs opened afterwards) gives the dialog windows a title bar of their own instead of the system's:
a `UI.TitleBar` with the caption and only the close button (minimize and maximize off), `TitleBarHeight` high (default 32) and in `TitleBarColor` (`-1`: the
colour of the theme's bars), while the window keeps the desktop's frame ([windows](windows.md#keeping-the-desktops-frame-customtitlebar)). The dialog stays a
real window and modal, as much higher as the bar; its close button cancels like the frame's. Off by default - spark leaves it off as well: only its main
window draws its own title bar, the dialog windows (these and spark's welcome dialog and assistant) keep the desktop's frame and title bar.

## The file dialogs

They have the layout of the Explorer dialogs of Windows 11: on top the buttons Back, Forward and Up and Refresh, the path as a **breadcrumb** (each part a
button; a click beside the parts, `Ctrl+L` or `Alt+D` turns it into a text box - type a path and press Enter, Escape or leaving it goes back) and a
**search box** that filters the open folder as you type; on the left the **navigation pane** (Home and its Desktop, Documents, Downloads, Pictures, Music
and Videos - under Linux where `~/.config/user-dirs.dirs` puts them -, the current and the temporary folder, then the drives: under Windows the drive
letters, elsewhere the root and, like file managers, the drives and network shares mounted under `/media`, `/run/media`, `/mnt` or the home folder); in the middle the folders and files with a symbol for
their kind, **Name**, **Date modified**, **Type** and **Size** (folders first; a click on a column title sorts by it, a second click the other way round);
below the name, the file type as a drop-down button, the accent button (Open, Save, Select folder) and Cancel.

- Keys: Alt+Left/Right go back and forward, Alt+Up (or Backspace in the list) up a folder, F5 reads the folder again, Ctrl+F or Ctrl+E goes to the
  search box, Ctrl+L or Alt+D edits the path, Escape cancels.
- A double click or Enter on a folder opens it, on a file chooses it; Backspace in the list goes up a folder; Tab moves between the parts.
- The name box: a file name (or a path) and Enter chooses it; a folder name opens the folder; a pattern like `*.log` filters the list.
- `Filter`: pairs of a text and patterns, `"Text|*.txt|Pictures|*.png;*.bmp"` (empty: all files); `FilterIndex` counts from 1 and tells at the end which one was chosen.
- `FileName`: the result (a full path; with several files the first, all of them in `FileNames`) - set before, it is the proposed name (and its folder the start folder); `InitialDirectory` (else the current directory).
- `ShowHiddenFiles` also shows names that start with `.`.
- `OpenFileDialog`: `CheckFileExists` (default true) - a file that is not there is not taken (a line below says why).
- `OpenFileDialog.MultiSelect` (default false): **several files** at once. Click selects one, **Ctrl+click** adds or removes a file, **Shift+click** and
  **Shift+Up/Down/Home/End/PageUp/PageDown** select a range, **Ctrl+A** all files shown (the type filter and the search apply: only what the list shows).
  Only **files** can be selected - a folder is never part of the selection (a click on one only moves the cursor, Enter or a double click opens it). The name box
  shows the selection like Windows 11: `"a.fire" "b.fire"`, or - when that gets long - the number (`12 files`); typed names in quotes work as well, each is
  checked like a single name (`CheckFileExists`). Enter, a double click or Open takes all of them. The result is **`FileNames`** (`List<string>`, full paths in
  the order of the list); `FileName` is the first of them, so a program that only reads `FileName` still works. Without `MultiSelect` nothing changes, and
  `FileNames` has the one file. Quick way: `Dialogs.OpenFileDialog.ShowMultiple(filter, title, initialDirectory)` gives the list (a copy that belongs to the caller) or `undefined`.
- `SaveFileDialog` and `FolderBrowserDialog` have **no** multiple selection - a program writes one file and chooses one folder; there is no option to set (the
  folder dialog stays as it was).
- `SaveFileDialog`: `OverwritePrompt` (default true) asks before an existing file is taken; `CheckPathExists`; a name without an extension gets `DefaultExt`
  (`"txt"` or `".txt"`), else the extension of the chosen file type if it has exactly one (`*.txt`).
- `FolderBrowserDialog`: shows only folders; `SelectedPath` (start and result), `Description` (the caption); a name chooses that folder in the open one, an empty name the open folder.

Static shortcuts: `OpenFileDialog.Show(filter = "", title = "", initialDirectory = "")`, `SaveFileDialog.Show(filter = "", fileName = "", title = "", initialDirectory = "")`,
`FolderBrowserDialog.Show(description = "", selectedPath = "")` - each gives the path or `undefined`.

## The look

Rounded, light or dark, on a **material** like the dialogs of Windows 11: the window has the backdrop Mica (or Acrylic) where the desktop gives one
(Windows 11; [windows](windows.md#corners-shadows-glass-and-acrylic)), and the list, the boxes and buttons are lighter or darker layers over it. Where the desktop draws no
material (Linux, macOS, Windows 10, the headless display), the dialog paints a **likeness** of it (`Root.BackdropEmulation`, [windows](windows.md#corners-shadows-glass-and-acrylic)):
the background of the theme with a soft wash of the accent - faint for Mica, stronger and finely grained for Acrylic.

The statics of `Dialogs.DialogWindow` set it for the dialogs opened afterwards (they are those of `UI.DialogWindow`, the modal window of `ui` that the
dialogs build on - so the message boxes of `ui` look the same):

| Static | Default | Meaning |
| --- | --- | --- |
| `DefaultBackdrop` | `Backdrop.Mica` | the material: `Mica`, `Acrylic`, `Blur` or `None` (opaque) |
| `DarkMode` | `-1` | `-1` as the system, `0` light, `1` dark |
| `AccentColor` | `-1` | `0xRRGGBB` for the accent (the button, the selection), `-1` the system's |
| `SparkLook` | `false` | the colours of spark (`UI.SparkTheme`) instead of the system's |

A single dialog can have its own: `d.Backdrop = Backdrop.Acrylic` before `ShowDialog()` (and `DialogWindow.Backdrop` for one that is open). spark sets the
statics from its own choice of material and theme (Tools > Options), so its dialogs look like its main window.

The symbols (arrows, places, kinds of files) come from the icon font of `ui` (`packages/ui/Assets/ui-icons.ttf`, Material Design Icons; `UI.Icons.Glyph`);
without it the drawn shapes of `UI.Icons` stand in.

## Message boxes

`Dialogs.MessageBox.Show(text, caption = "", buttons = Dialogs.MessageBoxButtons.OK, icon = Dialogs.MessageBoxIcon.Automatic, owner = undefined)` gives a
`Dialogs.DialogResult`: `OK`, `Cancel`, `Yes`, `No`. `MessageBoxButtons`: `OK`, `OKCancel`, `YesNo`, `YesNoCancel`. The text may have several lines (`\n`).
The first button is the accent button and has the focus (Enter), Tab moves to the next, Escape gives `Cancel` (with `YesNo`: `No`, with `OK`: `OK`).

![A message box with the symbol of a warning](../images/dialog-message.png)

- **The symbol** (`MessageBoxIcon`, as in .NET): `Information`, `Warning`, `Error`, `Question` or `None`; `Automatic` (the default, so older calls get one
  as well) is `Question` for `YesNo` and `YesNoCancel` and `Information` for the others. The symbols are the filled ones of Windows 11 from the icon font of
  `ui` (`MessageInformation`, ...), in the colours of Fluent: information and question in the accent, the warning amber, the error red (lighter in the dark).
- **Centred** over its owner: `owner`, else the window whose event opens the box (`Window.Show(true)` takes it, see below), else on the screen. Every
  dialog of `dialogs` opens so (`Window.StartupPosition.ParentCenter`; `DialogWindow.Owner` sets the owner of a file dialog's window).
- **Always above the owner**: the desktop keeps a modal dialog above its owner - a click on the owner, its button in the task bar or Alt+Tab bring the
  dialog forward (Windows also flashes it); see [windows](windows.md#where-a-window-opens).

### Messages from anywhere: `ShowMessage`

A program (or a library) that has a `UI.Root` asks with `root.ShowMessage(text, caption = "", buttons = UI.MessageButtons.OK, icon = UI.MessageIcon.Automatic)`
- a window of the markup has the same as `window.ShowMessage(...)` (it hands it to its `UIRoot`). The answer is a `UI.MessageResult` (`None`, `OK`, `Cancel`,
`Yes`, `No`). `UI.Messages.Show(owner, text, ...)` does it without a root. The box is the one above: it lives in `ui` (`UI.MessageBox` on
`UI.DialogWindow`, with `UI.MessageButtons`, `UI.MessageIcon` and `UI.MessageResult` - `Dialogs.MessageBox` is the same box with the enums of `dialogs`,
which have the same order), so a program shows it without importing `dialogs`, and nothing is looked up by name (it is in every native build, whatever the
stripping). `UI.Messages.Handler` (`func (Window owner, string text, string caption, UI.MessageButtons buttons, UI.MessageIcon icon) => UI.MessageResult`)
comes first - the tests answer so, without a window; `UI.MessageBox.OnShow` (`func (UI.DialogWindow box)`) sees each box right before it shows.

```fire fragment
#import "ui"

if (window.ShowMessage("Save the changes to notes.txt?", "Editor", UI.MessageButtons.YesNoCancel, UI.MessageIcon.Warning) == UI.MessageResult.Yes) { print("save") }
```

spark asks so before a document with changes closes.

## Limits

- One file at a time (no multiple selection); no new folder from inside the dialog; no preview; the search looks only into the open folder (not into its subfolders).
- Only the windows of `WindowManager.Default` are blocked; windows of another manager (`new Window(fb, title, manager)`) keep taking input.
- While the dialog is open, the window that opened it is not redrawn (its click handler is still running): a window that changes its size meanwhile keeps its old picture.
- The font is that of the `ui` library; the real material (not its likeness) needs a desktop that draws one.

Tests: `packages/dialogs/testing` (`forge test packages/dialogs/dialogs.fireproj`: the parts without a window) and the checks of spark that open the dialogs in a headless window (`tools/spark/app/testing`).
