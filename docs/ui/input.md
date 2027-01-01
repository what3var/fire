# Input: keyboard, mouse, touch, joystick, drag & drop

An interface can be used with all four inputs; they arrive at the same methods of the elements (`MouseDown`, `KeyDown`, ...), so an element need not
know which one the user has.

## Focus and keyboard

| Key | Effect |
| --- | --- |
| Tab / Shift+Tab | the next / previous focusable element (visible, enabled; in drawing order) |
| Arrow keys | the focus moves to the nearest element in that direction, by position on the screen; inside a `ScrollViewer` the element is scrolled into view, and when there is none left in that direction the arrow scrolls like the wheel |
| Enter / Space | clicks the focused button, toggles a check box |
| Escape | closes a menu or popup |

An element keeps the arrows it needs itself: the text field Left/Right/Home/End, the list and the tree Up/Down (at the first and last row the list
lets the key go, so the user can leave it), `RadioButtons` the arrows between their options, `Slider` and `Stepper` Left/Right (Up/Down move on), the `TextArea` all arrows and Page Up/Down. Own elements
override `bool WantsKey(UI.Keys key)`; Tab goes to an element only when `bool TakesTab()` says so (a `TextArea` with `AcceptsTab`) - Shift+Tab
moves the focus unless the element also says `bool TakesShiftTab()` (the code editor: one level of indentation back), Ctrl+Tab always does.
`ui.SetFocus(element)` sets the focus from code; `ui.FocusedElement` is the focused one. `element.HasFocus` (live; `HasFocus = true` or `HasFocus="true"` in the
markup: the start focus - the later of several wins) and `element.Focus()` do the same from the element's side, `window.Activate()` brings the window forward:
[Focus and activation](windows.md#focus-and-activation).

**Focus follows the pointer:** with `ui.FocusFollowsPointer = true` the element under the pointer that takes the focus (or the next one around it)
gets it as the pointer moves onto it - hover and focus are one and the same row, as in the menu of a game that is used with the mouse and the gamepad
alike. Over nothing focusable the focus stays where it is; a key that moves the focus elsewhere takes the hover off the element under the pointer until
the pointer moves again. Not while a button is held, during a drag, or over a menu or popup.

**Keys before the elements:** `ui.OnKeyPreview = func (UI.Keys key, UI.KeyMods mod) => { ... }` sees every key first; returning `true` uses it up. That is where
shortcuts go:

```fire
#import "ui"

var fb = new Framebuffer(300, 100)
var win = new Window(fb, "Shortcuts")
var ui = new UI.Root(fb, win)
var status = new UI.Label("Press Ctrl+S", 16, 16)
ui.Add(status)
ui.OnKeyPreview = func (UI.Keys key, UI.KeyMods mod) => {
    if (UI.Keyboard.Shortcut(mod) && key == UI.Keys.S) {      // Ctrl+S (Cmd+S on the Mac)
        status.Text = "saved"
        return true
    }
    return false
}
ui.Run()
```

**The key and its modifiers** are enums. `UI.Keys` names the keys: `Enter`, `Escape`, `Tab`, `Space`, `Backspace`, `Delete`, `Insert`, `Left`, `Right`,
`Up`, `Down`, `Home`, `End`, `PageUp`, `PageDown`, `F1` to `F12`, the letters `A` to `Z` and the digits `D0` to `D9` (`None`: no key). The code of a key is
the character it types without shift (a letter in lower case: `UI.Keys.A!int` is 97, `'a'`), for a key without one the scan code with bit 30 (the codes
of SDL), the same on every display. A key that has no member (`;`, a key of the number block) still comes as a `UI.Keys` value - `print` shows its
number; `key!int` gives the code (to compute with it), `n!UI.Keys` the key of a code, and `key == 59` compares with a number. `UI.KeyMods` is a flag
enum of the modifier keys held with it - `LeftShift`, `RightShift`, `LeftCtrl`, `RightCtrl`, `LeftAlt`, `RightAlt`, `LeftGui`, `RightGui` (Cmd, the
Windows key), `NumLock`, `CapsLock`, `AltGr`, `ScrollLock` (`None`: none) - and `UI.Keyboard` says what they mean: `Shift(mod)`, `Shortcut(mod)` (Ctrl,
or Cmd on the Mac - the key of the short keys) and `Alt(mod)`; `mod.HasFlag(UI.KeyMods.LeftCtrl)` asks for one key. `ui.Modifiers` holds the keys held
right now. Only the root takes the display's numbers (`ui.Dispatch(e)` converts them with `e[1]!UI.Keys`, `e[3]!UI.KeyMods`); a key handed over from
code is a `UI.Keys` value - a plain `int` there is an `ArgumentException` at run time (and a type checker warning).

**Scancodes:** while a key event is handed out (an element's `KeyDown`, `OnKeyPreview`), `ui.KeyScancode` is the scancode of the key - its place
on the keyboard, the same whatever the layout (WASD stays WASD on an AZERTY keyboard; 0 when the event has none) - and `ui.KeyRepeated` says whether it
repeats a held key; `KeyDown(Root root, UI.Keys key, UI.KeyMods mod)` of the elements reads them as `root.KeyScancode`.
`ui.KeyDown(key, mod, scancode, repeated)` hands a key over from code (all but the key are optional: `ui.KeyDown(UI.Keys.Tab)`,
`ui.KeyDown(UI.Keys.Z, UI.KeyMods.LeftCtrl)`). A key that is let go comes as `KeyUp(Root root, UI.Keys key, UI.KeyMods mod)` to the element with the focus - for what
holds only as long as the key does; an element that lost the focus in between gets none.

**Faults of handlers:** `ui.OnFault = func (Exception e) on app => { ... }` takes what an element's handler, `Poll` or `Draw` throws while the root
hands out an event or brings the interface up to date (`Dispatch`, `Tick`, `Draw`); the root goes on with the next event and the next frame (the clips
and the painting mark of the frame that threw are put back). Without it the exception goes on to the caller, as before. spark uses it to close the
editor of an extension that threw (docs/spark/API.md "Loading extensions").

**Input methods (IME):** an input method (Chinese, Japanese, Korean; dead keys on some systems) sends what it is composing before the finished text:
the event `EventType.TextEditing` (`[5, text, cursor, length]`; `text` "" when the composition ended), which the root hands to the focused element as
`TextEditing(Root root, string text, int cursor, int length)` (`ui.TextEditing(text, cursor, length)` from code). The finished text comes as
`TextInput` as always. An element that shows the composition tells the window where its caret is - `ui.SetTextInputArea(x, y, width, height)` in
logical pixels - so that the input method puts its list of candidates there. `TextArea` and the code editor (`ui.code`) do both: the composition
stands at the caret, underlined, the rest of the line moves aside. (Tested without a window; with the real input methods of Windows, ibus/fcitx
and macOS it still has to be tried.)

## Mouse

Click, drag, wheel (the horizontal wheel or Shift+wheel scrolls sideways), the right button for [context menus](menus.md#context-menus).
`ui.MouseX`/`ui.MouseY` are the last position. Every element has a mouse pointer: `element.Cursor = UI.Cursor.Hand` (`Arrow`, `IBeam`, `Wait`, `Cross`,
`Progress`, `SizeNWSE`, `SizeNESW`, `SizeWE`, `SizeNS`, `SizeAll`, `No`, `Hand`; `Inherit`: that of the element around it); text fields show the
I-beam by themselves. In markup: `Cursor="Hand"`.

**Busy pointer:** while a program works in the background the whole window can show a busy pointer, whatever the elements under it say: `ui.BeginBusy()` (the arrow with the spinner,
`UI.Cursor.Progress` - the program still answers) or `ui.BeginBusy(UI.Cursor.Wait)` (the hourglass - it does not), and `ui.EndBusy()` when the work is over (in a `finally`, so that an error does not leave the window
busy). Calls count: the pointer stays until every `BeginBusy` has had its `EndBusy` (the one that came last decides which pointer it is); `ui.BusyCount` says how many works are busy. A drag still shows its own pointer.
A root with `OnCursor` hands the busy pointer to it like any other.

### Double clicks

`ui.ClickCount` is, during the `MouseDown` of an element, 1 for a single click, 2 for a double click, 3 for a triple click and so on. A press counts
on when it is the same button as before, at most 400 milliseconds later and at most 4 pixels away.
The time comes from `ui.Clock` (a lambda returning milliseconds, for example `func () => { return DateTime.Now.Ticks / 10000 }` with `#import "time"`);
without one, the root counts cycles (60 per second). Lists report a double click on a row as `OnActivate`, a tree also opens or closes the node, a text
field selects a word (a line or everything with three clicks).

## Touch

A finger acts like the left mouse button: it presses on touch-down and clicks when lifted on the same element (lifted elsewhere: nothing). Moved more
than 10 pixels over a `ScrollViewer`, a list, a tree or a text area, it **swipes**: the content follows the finger and the element
under it does not click; a scroll bar thumb under the finger is dragged instead. Only one finger counts, except on elements that take one of their own:
while the first finger is down, an element whose `TakesFingers()` is true (a push button or a knob of `UI.CircuitFace`) gets a further one on it as `FingerDown`,
`FingerMove` and `FingerUp(root, finger, x, y)`; the first one always comes as the mouse. No hover highlight stays after lifting. Own swipeable elements override
`CanPan()`, `Dragging()` and `PanBy(root, dx, dy)`.

The root switches off the window's mouse emulation of touches (`window.TouchMouse = false`), so a finger does not arrive twice.

## Joystick

The hat and the left stick (axes 0 and 1, with a dead zone: out at 0.6, back under 0.3) become the arrow keys; holding repeats them
(after 24 cycles, then every 6 cycles). Button 0 = Enter, button 1 = Escape, buttons 4 / 5 = Shift+Tab / Tab
(on an Xbox pad: A, B, LB, RB). An interface can be used with a game pad alone.

## Clipboard

Text fields copy, cut and paste by themselves (Ctrl+C/X/V, also from their methods `Copy()`, `Cut()`, `Paste()`). Programs use `Clipboard` of
`#import "windows"`: `Clipboard.SetText(text)`, `Clipboard.GetText()`, `Clipboard.HasText` (a property) (see [graphics](../graphics/README.md#clipboard)).

## Drag & drop

An element becomes a **source** with `OnDragStart`: when the user holds the left button on it and moves 4 pixels, the root calls
`OnDragStart(x, y)` (where the button went down); a `UI.DragData` starts the drag, `undefined` asks the element around it. The pressed element then
gets no `MouseUp` (a button does not click).

An element becomes a **target** with `AllowDrop = true`:

| Lambda | Meaning |
| --- | --- |
| `OnDragOver(data, x, y)` | what a drop here would do: `UI.DropEffect.None`, `Copy`, `Move`, `Link` (nothing returned: `Copy`) |
| `OnDrop(data, x, y)` | takes the data |
| `OnDragLeave()` | the pointer left the target |
| `OnDragDone(data, effect)` (on the source) | how it ended: `None` (Escape, refused), `Copy`, `Move` (remove what you gave) |

```fire
#import "ui"

var fb = new Framebuffer(360, 200)
var win = new Window(fb, "Drag & drop")
var ui = new UI.Root(fb, win)
var list = new UI.ListBox(10, 10, 160, 150)
foreach (f in ["apple", "banana", "cherry"]) { list.Add(f) }
var basket = new UI.StackPanel(190, 10, 160, 150)
basket.ShowBorder = true
basket.Add(new UI.Label("Basket"))
list.OnDragStart = func (int x, int y) => {
    if (list.SelectedItem == undefined) { return undefined }
    return new UI.DragData(list.SelectedItem!string, list.SelectedItem, "fruit")
}
basket.AllowDrop = true
basket.OnDragOver = func (UI.DragData d, int x, int y) => {
    if (d.Kind == "fruit") { return UI.DropEffect.Move }
    return UI.DropEffect.None
}
basket.OnDrop = func (UI.DragData d, int x, int y) => {
    basket.Add(new UI.Label(d.Text))
    return UI.DropEffect.Move
}
list.OnDragDone = func (UI.DragData d, UI.DropEffect e) => { if (e == UI.DropEffect.Move) { list.Remove(d.Value) } }
ui.Add(list)
ui.Add(basket)
ui.Run()
```

`UI.DragData(text, value, kind)` carries `Text`, `Files` (paths), `Value` (any value of the program), `Kind` (a word for targets to tell drags apart),
`Source` (the element it comes from), `HasText`, `HasFiles`, `External` (from another program). Own elements override `DragStart`, `AcceptsDrops`,
`DragOver`, `Drop`, `DragLeave` and `DragDone` instead of the lambdas. `ui.IsDragging` tells whether a drag is going on. In markup they are
attributes like every event: `AllowDrop OnDragStart="..." OnDragOver="..." OnDrop="..." OnDragLeave="..." OnDragDone="..."`.

**From other programs:** files and text dropped on the window go to the same targets - the element under the point that accepts
(the root's top panel `ui.Content` for a drop anywhere). While something is dragged over the window, the target already gets `OnDragOver` with `External` true and `Pending` true
(the content is not known before the drop), so it can highlight itself. Text fields take text and files (their paths) by themselves. `ui.OnDrop = (data, x, y) => ...` gets what no element takes;
`ui.OnDragOver` (a `UI.DropEffect`: `None` refuses the drop) and `ui.OnDragLeave` go with it while something is dragged over that place.

**Into other programs:** a drag whose data has `Text` or `Files` leaves the window when the pointer does: a file manager, an editor or a browser
takes it, and the source learns with `OnDragDone` what happened (`Move`: a file manager moved the files). This works on Windows, X11 and Wayland;
on macOS and in the browser (`window.CanStartDrag()` is false) the drag stays in the window. `AllowExternal = false` keeps a drag inside; a drag with
only a `Value` stays inside anyway.

**The picture at the pointer:** `data.Image` (a framebuffer, with its corner at `ImageX`/`ImageY` from the pointer), else a see-through snapshot of the
source element (not for text fields, lists and trees - an element says so with `DragSnapshot()`; `data.Snapshot = false` switches it off), else a
small label with the text, the file name or the kind. `data.ShowImage = false`: no picture.
