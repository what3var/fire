# Windows and appearance

![The same window in the dark look with a violet accent](../images/ui-dark.png)

```xml
<!-- Dark.fxml -->
<Window Class="Dark" Title="Dark" Width="380" Height="200">
  <StackPanel Margin="16" Spacing="10">
    <Label Text="Appearance" FontSize="20"/>
    <TextBox Width="-1" Text="Follows the system - or not"/>
    <CheckBox Text="Glass and transparency" IsChecked="true"/>
    <StackPanel Orientation="Horizontal" Spacing="8">
      <Button Text="OK"/>
      <Button Text="Cancel"/>
    </StackPanel>
  </StackPanel>
</Window>
```

```fire
#include "Dark.fxml"

class DarkWindow : DarkBase {
    construct() {
        this.UIRoot.Dark = true              // whatever the system says
        this.UIRoot.Accent = 0x8854D0
    }
}

var window = new DarkWindow()
window.Run()
```

The markup can say the same on its root element - `<Window ... UIRoot.Dark="true" UIRoot.Accent="0x8854D0">` - without a constructor in the code-behind
([markup](markup.md#the-ui-root-of-a-window)).

## Run, Show and Tick

Windows run on a **window manager** (see [graphics](../graphics/README.md#windows-and-the-window-manager)): the root hooks into the cycle of its
window, and in every cycle it distributes the events, paints what changed and calls `OnTick`.

| Root | Window from markup | Effect |
| --- | --- | --- |
| `ui.Run()` | `window.Run()` | the start of the program: runs the manager on this thread until the windows are closed (if it runs already, the window is only shown there) |
| `ui.Show()` | `window.Show()` | shows the window and goes on; if nobody runs the manager yet it gets a thread of its own, the events are handled at the program's safe points, and the program waits at its end until the window is closed |
| `ui.Show(true)` | `window.Show(true)` | **modal**: returns when the window is closed; the other windows take no input meanwhile - this is how a click opens a dialog |
| `while (ui.Tick()) { }` | | one cycle of this root and the attached ones, in a loop of your own |
| `ui.OnTick` | override `OnTick()` | runs once per cycle |
| `ui.IdleRest = ms` | `UIRoot.IdleRest = ms` | [a window at rest](#a-window-at-rest) |

### A window at rest

A window runs its cycle at the screen's beat, about 60 times a second, also when nothing happens: every element is asked for its bindings and `OnTick` runs. In a
large interface that is a few percent of a processor core for nothing. `ui.IdleRest = 100ms` (a time value, a `TimeSpan` or milliseconds) lets the loop wait: after a second in which nothing happened - no event,
nothing painted, no button held, no drag - up to that long passes from one cycle to the next. An event of the window ends the wait at once, and so does
what a waiting program looks at in a native build (a task or a thread that ended, a message in a channel; in the VM only the events do); a second at full speed follows.

It is off by default (0), because a program may count cycles in `OnTick` or read a process there. Such a program calls `ui.Awake()` while that goes on: the next second
runs at full speed. The rest needs the loop on this thread (`Run`, `Show(true)`), and all windows of the manager must agree. Without a `UI.Root` a window says it itself,
in each `OnCycle`: `window.Rest(ms)`. An animation needs nothing: whoever paints does not rest.

## A root without a window: the interface as a layer

A game draws its own picture (a `scene3d` image, a framebuffer of its own) in its own loop, and puts a menu or a HUD over it. For that the root gets
only a framebuffer - `new UI.Root(framebuffer)` - and touches no window: it does not take its events (`EnableEvents`), hooks into no cycle
(`OnCycle`), resizes nothing (`AutoResize` stays `None`), leaves `TouchMouse` and the cursor of the window alone and hands no area to the window
(`PresentArea`). The program does that part:

```fire
#import "ui"

var screen = new Framebuffer(1280, 720)
var win = new Window(screen, "Game")
win.EnableEvents()
var layer = new Framebuffer(1280, 720)                 // the menu draws here, see-through
var menu = new UI.Root(layer, systemScale: false)
menu.WindowBackground = new SolidBrush(UI.Color.Transparent())
menu.FocusFollowsPointer = true                         // hover and focus are one row
menu.OnCursor = func (int cursor) => { win.Cursor = cursor }
var volume = new UI.Slider(0.0, 100.0, 80.0, 40, 40, 300, -1)
volume.Step = 5.0
menu.Add(volume)
var screenRenderer = new Renderer(screen)
screenRenderer.AlphaBlending = true
while (win.Tick()) {
    any e = win.NextEvent()
    while (e != undefined) {
        menu.Dispatch(e)                                // (or keep it for the game when the menu is closed)
        e = win.NextEvent()
    }
    menu.Tick()                                         // draws what changed into `layer`
    // ... draw the scene into `screen` ...
    screenRenderer.Blit(layer, 0, 0, BlitMode.Blend)
}
```

| Member | Without a window |
| --- | --- |
| `Dispatch(e)` | hands over one event - an array as `Window.NextEvent` gives it (mouse, wheel, keys, text, touch, joystick, drops, `Close`), positions in pixels of the framebuffer; counts in `Events` |
| `Update()` | arranges and draws what changed into the framebuffer; true when it drew |
| `Tick()` | the whole cycle of the interface: the repeats of joystick keys, tooltips, `Update`, `OnTick`; false once a `Close` event was handed over |
| `OnCursor` | `func (int cursor)`: the shape of the pointer the interface wants (a `UI.Cursor`), when it changes - with a window too it replaces setting `window.Cursor` |
| `BeginBusy(cursor = UI.Cursor.Progress)` / `EndBusy()` / `BusyCount` | the busy pointer over the whole window while a work runs in the background (counted; [Input](input.md#mouse)) |
| `Activate()` / `IsActive` / `FocusElement(element)` | the window comes forward / is it the active one / the element takes the focus - [Focus and activation](#focus-and-activation) |
| `Window` | undefined |

`Run` and `Show` do nothing without a window; `Attach` only lets `Tick` take the other root along.

**Scale without resizing.** `menu.SetScale(2.0, resize: false)` draws at twice the size and keeps the framebuffer as it is: the logical size becomes
the framebuffer's divided by the scale (1920 x 1080 at 2.0 is an interface of 960 x 540, `OnResize` hears it), the positions of `Dispatch` are divided
too. `SetScale(scale)` (`resize` true) is what `Scaling = s` does with a window: the framebuffer and the window grow to the logical size times the scale.
Without a window `Scaling = s` keeps the framebuffer as well. `new UI.Root(fb, systemScale: false)` (also `new UI.Root(fb, window, false)`) starts at
1.0 instead of the scaling of the system - dark mode, accent and font still come from it.

## Several windows

Each window is a root with a framebuffer and a `Window` of its own. `ui.Attach(other)` hangs another root onto this one: `Run`, `Show` and `Tick` serve
both until the other window is closed; `ui.Run(other)` attaches and runs until both are closed; `ui.Detach(other)` takes it off again, `ui.Attached`
is the list. Only the main window waits for the display's refresh (vsync), the attached ones do not.

With markup, `window.Open(other)` attaches another window (an object of another generated class, or a root); the other window's `OnTick()` runs in
every cycle. Keep it alive as long as it is open - for example as a field of the window that opened it:

```fire fragment
#include "Main.fxml"
#include "Tools.fxml"

class MainWindow : MainBase {
    ToolsWindow tools
    public override undefined ShowTools(any sender) {
        this.tools = new ToolsWindow()
        this.Open(this.tools)
    }
}
```

## Window size

The root makes the window resizable into its framebuffer (`window.AutoResize = AutoResizeMode.Fluent`): when the user resizes the window, the framebuffer gets the new
size, the interface is laid out anew and painted. `ui.Width`, `ui.Height` are the current size, `ui.OnResize = func (int w, int h) => { ... }` is
called afterwards. Note that the top container does not stretch by itself ([filling the window](containers.md#filling-the-window)).

`AutoResize` has three stages (`AutoResizeMode`; it was a `bool` before):

| Value | What happens when the user drags the window's edge |
| --- | --- |
| `None` | the fixed picture is stretched |
| `Trivial` | the framebuffer follows the window and the interface is laid out anew - on Windows only when the user lets go (the system holds the program in its own loop while the edge is dragged) |
| `Fluent` | the same, and the program goes on while the edge is dragged: the interface is laid out and painted live. The root uses this. It needs the desktop's help: on Windows the window's cycle is run from the resize loop (not for a window shown by a manager thread of its own - `Show` without `Run` - there it is `Trivial`), X11 and Wayland deliver the events while dragging anyway (`Fluent` is the same as `Trivial` there), macOS and the browser: `Trivial` |

`window.AutoResize = AutoResizeMode.None` stretches the fixed picture instead; a program that draws its own picture in its own loop (a game) takes `Trivial`.

An element that is taken out of its panel or destroyed while the pointer is on it (a click that makes its buttons anew) is forgotten by the root: hover,
pressed, focus, drag and tool tip let go of it (`Root.Forget`, called by `Panel.Remove`, `Panel.Clear` and the lists).

The program can size the window itself: `ui.SetSize(width, height)` (logical pixels) brings the framebuffer and the window to it (times the scale) and lays the
interface out anew - for a window that is as big as what it shows (the assistant's bubble grows with its text; with `window.Position()` and `SetPosition` its
bottom stays where it was).

### What the user may do with the size: `Resizable`, smallest and largest size

`ui.Resizable = false` keeps the user from changing the size of the window: no sizing border, no maximize button (the desktop's, and the one of a `UI.TitleBar` -
it hides it, and its double click and the edges of its window do nothing). The program still sizes it (`SetSize`, `AutoSize`). `ui.MinWidth`, `ui.MinHeight`,
`ui.MaxWidth` and `ui.MaxHeight` (of the root: the window) are the smallest and the largest size (logical pixels as `Width`/`Height`, times the scale; 0, the default, is no limit - on that side).
In markup they are attributes of `<Window>`, like `Title`, `Width` and `Height`:

```xml
<Window Class="Login" Title="Sign in" Width="320" Height="180" Resizable="false"/>
<Window Class="Editor" Title="Editor" MinWidth="480" MinHeight="320" MaxWidth="1600"/>
```

`AutoSize`, `Resizable`, `MinWidth`, `MinHeight`, `MaxWidth` and `MaxHeight` on `<Window>` are the settings of the root `UIRoot.AutoSize`, `UIRoot.Resizable`,
`UIRoot.MinWidth`, `UIRoot.MinHeight`, `UIRoot.MaxWidth` and `UIRoot.MaxHeight` under a shorter name (the long names keep working). A
`UI.DialogWindow` has `Resizable` and the four sizes `MinWidth` ... `MaxHeight` as well and passes them on to its root. `ui.MinWidth` (the root: the size of the
*window*) is not `ui.Content.MinWidth` (the content element: the size of the *content*, see below), nor the `MinWidth` of any other element.

The root passes them to `Window.Resizable`, `Window.MinWidth`, `Window.MinHeight`, `Window.MaxWidth` and `Window.MaxHeight` (size of the content of the window in pixels,
as `SetSize` takes it; reading gives what was set last) - a program that has no root takes them from the window. They can be set before the window is shown and while
it is open; a window that is outside the new limits is brought inside (a resize event follows).

- They hold for the user dragging an edge, and `SetSize` (`ui.SetSize`) is kept inside them: the size comes out as the nearest one inside. Where the largest is below the
  smallest, the smallest wins. A window in full screen has no limits, and `Maximize()` is the program's choice: it works for a window that is not `Resizable` as well
  (the window manager may refuse).
- An `AutoSize` window stays inside them in addition to `Content.MinWidth` ... `MaxHeight`: what the content asks for is raised to the smallest size and bounded by the
  largest (a text wraps, a `ScrollViewer` scrolls there, as at the edge of the screen). With `Resizable = false` the user cannot drag it at all. A window the user dragged
  stays as the user left it until the size the content wants changes (see below) - there is no jump back by itself.
- A window opens inside them as well: a `Width`/`Height` of `<Window>` outside the limits comes out as the nearest limit.

| Display | How |
| --- | --- |
| Windows | `WM_GETMINMAXINFO` (the sizes of the frame are those of the content plus the frame); not `Resizable`: no `WS_THICKFRAME` and no `WS_MAXIMIZEBOX` |
| X11 | `WM_NORMAL_HINTS` (`PMinSize`, `PMaxSize`; not `Resizable`: the current size as both) and `_MOTIF_WM_HINTS` without resize and maximize |
| Wayland | `xdg_toplevel.set_min_size` / `set_max_size` (not `Resizable`: the current size as both; the title bar of the program's own is counted) |
| macOS | `contentMinSize`, `contentMaxSize` and no resizable bit in the style mask |
| the browser | not supported: the page decides how big the canvas is; the values are kept and `SetSize` stays inside them |
| headless | the values are kept, `SetSize`, the size the window opens with and the size of a window that is open are kept inside (the events of a host that drives the window are its own) |

## A window as big as its content

A window can take its size from its content instead of the other way round. `ui.AutoSize = true` (in markup `UIRoot.AutoSize="true"` on `<Window>`; it is the same as
`ui.Content.AutoSize = true`, see [AutoSize](containers.md#autosize) for the rules of the elements) makes the framebuffer - and the window with it, `SetSize` - the size the
content wants:

```xml
<Window Class="About" Title="About" UIRoot.AutoSize="true">
  <StackPanel AutoSize="true" Padding="12" Spacing="6">
    <Label Text="spark"/>
    <Label Text="The version and the licence"/>
  </StackPanel>
</Window>
```

- The root's content is a canvas: the children are at their `Left`/`Top` and as big as they ask for (their `Margin` counts - a `Margin` on the child is the border around it). The
  `Width`/`Height` of the `<Window>` are the size of the framebuffer before the first layout.
- The window gets its size before it opens (`Show`, `Run`) and again whenever the size of the content changes: a text that changes, an element that is added, removed or
  hidden. It never gets more than the work area of the screen less the frame of the window; what does not fit wraps or scrolls where the elements can (a `Label` with
  `WordWrap`, a `ScrollViewer`, a `Grid` with stars - see the rules of `AutoSize`).
- `ui.Content.MinWidth`, `MinHeight`, `MaxWidth` and `MaxHeight` are the smallest and the largest size of the window, and so are `ui.MinWidth` ... `ui.MaxHeight`
  ([above](#what-the-user-may-do-with-the-size-resizable-smallest-and-largest-size)): the window is inside both (the larger smallest size and the smaller largest one win).
- The user can still drag the window to another size (the content stays where it is; with `Resizable = false` they cannot). The window does not spring back: it keeps
  the size the user gave it until the size that the content asks for changes - a text that changes, an element that is added, removed or hidden - and then it is the size of the content
  again (inside the limits). Not while the window is maximized or in full screen, and not for a root without a window.
- A `Label` with `WordWrap` and `AutoSize` that sits directly in the root breaks at the width of the window; so does any `AutoSize` child of the root's canvas: it gets what is
  left of the room behind its `Left`/`Top`. When the window takes its size from the content, that room is the work area of the screen (less the frame of the window) or
  `ui.MaxWidth`/`ui.MaxHeight`, whichever is smaller. Elements without `AutoSize` are not limited.
- The frame of the window (what the desktop adds around the content) is `Size()` of the window less the framebuffer, where the display reports the size of the frame
  (Windows, macOS) once the window is open; X11, Wayland and a window that is not open yet report none (0), and a window that reports no size at all gets a guess
  of 16 x 48 pixels. The room of the first layout is therefore a few pixels more than the window can have on those.
- A dialog: `dialog.AutoSize = true` on a `UI.DialogWindow` does the same for its body: the `width` and `contentHeight`
  of the constructor are the first size before the layout; `RunModal` lays it out first so that the dialog opens at the right size.

## Where a window opens

`window.StartupPosition` (also `ui.StartupPosition` on the root, and `UIRoot.StartupPosition="..."` on `<Window>` in the markup) says how a window comes onto
the screen when it is first shown (`Show`, `Run`, `Tick`):

| value | the window opens |
|---|---|
| `StartupPosition.Default` | where the desktop puts it (the default) |
| `StartupPosition.ParentCenter` | centred on `window.Owner` - without an owner, or where the desktop does not say where it is, as `ScreenCenter` |
| `StartupPosition.ScreenCenter` | centred in the work area (without the task bar and panels) of the monitor the owner is on - without an owner the one the mouse is on |
| `StartupPosition.Minimized` | minimized |
| `StartupPosition.Maximized` | maximized |

```fire fragment
var dialog = new Window(new Framebuffer(480, 300), "Options")
dialog.Owner = mainWindow
dialog.StartupPosition = StartupPosition.ParentCenter
dialog.Show(true)
```

Set it before the window is shown; later it changes nothing (`SetPosition`, `Maximize` move it then). A centred window is kept inside the work area: one larger
than it opens at its top left corner. `window.Owner` is only looked at - the owner is not kept open or closed by the dialog. The place is computed by
`Window.StartupPlacement(position, width, height, owner, work)` - a function without a display, which the tests of `ui` check - from what the
desktop says: `owner.Position()` and `owner.Size()`, `owner.WorkArea()` (the monitor the owner is on) or `window.PointerWorkArea()` (the monitor the mouse
is on - asked also before the window opens). The display takes the place (and the minimized or maximized state) before it shows the window, so it does not
jump after it appeared: Windows creates the window there (`SW_SHOWMAXIMIZED`/`SW_SHOWMINIMIZED`), X11 moves it before it is mapped (`_NET_WM_STATE`
maximized and `WM_HINTS` iconic on the window before the window manager takes it), macOS sets its frame instead of centring it.

**Wayland** does not let a program place its windows and does not say where they are: `ParentCenter` and `ScreenCenter` are `Default` there - the
compositor places the window (GNOME and KDE put a new window in the middle of the screen or where there is room); `Maximized` comes with its first
configure, `Minimized` is asked of the compositor (which may ignore it before the window is shown). A window on the thread of a manager that was started
(`Show` without `Run`) learns the owner's place only after a cycle: until then `ParentCenter` centres on the screen.

spark's dialogs in windows of their own (the welcome dialog, the assistant of the first start) open `ParentCenter` over the main window.


**The owner.** `window.Owner = main` makes `main` the window this one belongs to: `ParentCenter` centres on it, and the desktop keeps the window above it
(Windows: an owned window, without a button of its own in the task bar; X11: `WM_TRANSIENT_FOR` and the type of a dialog). Shown modal (`Show(true)`), the
owner also takes no input from the desktop meanwhile: Windows disables it - a click on it, its button in the task bar or Alt+Tab bring the modal window
forward and flash it, as with the dialogs of Windows -, X11 gets `_NET_WM_STATE_MODAL`. `Show(true)` takes the window whose event (or cycle) opens it as
the owner when none is set (`Window.Running`: the window whose events or `OnCycle` run now). Wayland (each window of fire has a connection of its own:
`xdg_toplevel.set_parent` cannot name it) and macOS keep no owner; the program's own blocking of the other windows still holds there.

## Focus and activation

Two things are called focus, and both are in the API:

- the **active window** - the window of the program that has the keyboard (the desktop's say), and
- the **focused element** inside a window - the element of a `UI.Root` that gets the keys (`ui.FocusedElement`).

**Activating a window.** A window that opens is activated (it comes forward and has the keyboard); of several that open one after the other the last one
is the active one, a modal window (`Show(true)`) is one of them. `window.ActivateOnShow = false` (before it is shown) lets one open without taking the
keyboard from what the user does; a window that opens minimized is never activated. From code:

| | |
|---|---|
| `window.Activate()` / `ui.Activate()` | brings the window forward and gives it the keyboard (a minimized one is restored). Windows `SetForegroundWindow`, X11 `_NET_ACTIVE_WINDOW`; Wayland and macOS leave it to the desktop. A desktop may refuse a program that is not in front (Windows flashes the task bar button then) |
| `window.IsActive` / `ui.IsActive` | live: is it the active window? (Wayland and macOS: what the program last asked for) |
| `window.ActivateOnShow` | true (default): opening activates |

**When a modal window closes** (`Show(true)`, the welcome dialog of spark, a message box), its owner - `window.Owner`, or the window whose event opened it -
becomes the active window again if the closed one was: the main window does not fall behind the other programs (it did, when the desktop picked the next
window itself - the window of another thread or program). Windows hands the activation to the owner at the close itself, the other displays through
`Activate`; a user who went to another program while the dialog was up is not pulled back.

**The focused element.** `element.HasFocus` is live: true while the element is the focused one of its window (the same as `Focused`). Setting it:

- **before the element is shown** (a tree built in code, or `HasFocus="true"` in the markup) it asks for the **start focus**: when the window shows the
  element for the first time, the root gives it the focus. Only one element has the focus in the end, so when several elements of a window ask,
  the **later one in the tree wins** (the order of the markup or of the `Add` calls); the earlier ones lose it silently. An element that cannot take the focus
  (not `Focusable`, not `Visible`, not `Enabled` - a label, say) is passed over: it does not take the start focus from another. `HasFocus = false` before
  the show withdraws the request. An element added later that asks gets the focus when it is shown, the same way.
- **while the program runs**, `element.HasFocus = true` moves the focus there (as `ui.SetFocus(element)`, but an element that does not take it leaves the
  focus where it is); `false` on the focused element takes the focus away: the window has it, no element (the keys go to `ui.OnKeyPreview`), and `false` on
  any other element changes nothing.

`element.Focus()` is `HasFocus = true` and says whether the element has it now; `ui.FocusElement(element)` is the same from the root's side
(`false` when the element does not take it); `ui.SetFocus(element)` stays what it was (also `undefined` for no element). Tab, the arrow keys and
`FocusFollowsPointer` move the same focus. Focusing an element does not activate the window: `ui.Activate()` does (`element.Focus(); ui.Activate()` brings
a window forward with the element focused).

```fire
#import "ui"
var fb = new Framebuffer(320, 120)
var window = new Window(fb, "Name")
var ui = new UI.Root(fb, window)
var name = new UI.TextBox("", 10, 10, 200, 24)
name.HasFocus = true                  // the start focus
ui.Add(name)
ui.Add(new UI.Button("OK", 10, 50, 80, 28))
window.Run()
```

## Closing a window

`window.OnClosing` (in the markup `<Window OnClosing="...">`, `ui.OnClosing` on the `UI.Root`) is asked before the window closes; `false` keeps it open. `window.OnClosed` comes once, when it has
closed. A window without them closes as it always did. A closed window leaves the screen at once, also when the program keeps its object, and is not opened again.

| what closes the window | `OnClosing` | `OnClosed` |
|---|---|---|
| the close button of the frame or of a `UI.TitleBar`, Alt+F4, the task bar, the desktop | asked | yes |
| `window.Close()` | asked, as `Form.Close()` and WPF's `Window.Close()` do; `window.IsClosed` says whether it closed | yes |
| `UI.DialogWindow.Finish(answer)` (its buttons, Escape) | asked; refused, the dialog stays open and has no answer | yes |
| the user's request with `AutoClose = false` | not asked: the program hears `RegisterCloseRequest` and decides; its `Close()` asks | with the `Close()` |
| the system took the window: its display is gone or could not open it, Windows destroyed it together with its `Owner` | not asked, there is nothing left to keep | yes |
| the window object is destroyed, the program ends | not asked | no |

- The handler may show a modal question and wait for the answer; another request to close the same window meanwhile is ignored.
- Closing an owner does not ask the windows it owns: on Windows they go with it, elsewhere they stay open.
- A manager's `Run()` ends when its windows are closed, so each of them was asked.
- A window with `ui.OnFault`: an `OnClosing` that throws keeps the window open, the exception goes to `OnFault`. Without it the exception goes on to the caller, and the window stays open too.
- `ui.OnClosing` is asked from the moment the window is shown; a `window.OnClosing` the program set itself comes before it.

```fire outline
window.OnClosing = func () => { return ui.ShowMessage("Close?", "Notes", UI.MessageButtons.YesNo) == UI.MessageResult.Yes }
```

`window.OnActivated` and `window.OnDeactivated` (and those of `ui`) tell when `IsActive` changed, looked at once per cycle.

## A title bar of your own

`window.Frameless = true` takes away the frame and title bar of the desktop; the program draws its own. `UI.TitleBar` is such a bar (in markup
`<TitleBar>`): a `DockPanel` for the program's elements, with minimize, maximize/restore and close at its right end. A press where nothing takes the mouse
(the bar, a label, an image, a panel in it) moves the window (`window.BeginMove()` - the desktop moves it, with its snapping), a double click maximizes or
restores it, and with `ResizeBorder` (5) the root resizes the window at its edges (`Root.ResizeBorder`, the arrows of the pointer there,
`window.BeginResize(edge)`). The bar makes the window frameless the first time it is laid out (`MakeFrameless`, default true); `OnClose` replaces closing
the window (ask whether to save first).

| | Windows | X11 | Wayland | macOS | headless |
|---|---|---|---|---|---|
| `Minimize()` | `ShowWindow` | `WM_CHANGE_STATE` (iconic) | `xdg_toplevel.set_minimized` | `miniaturize:` | the state |
| `Maximize()`, `Restore()` with the frame | `ShowWindow` | `_NET_WM_STATE_MAXIMIZED_VERT/HORZ` | `set_maximized`, `unset_maximized` | `zoom:` | the state |
| `Maximize()`, `Restore()` frameless | `ShowWindow` (a popup: the whole monitor) | `_NET_WM_STATE_FULLSCREEN`; without a window manager that has it: moved over the monitor (XRandR) and back | `set_fullscreen`, `unset_fullscreen` | the frame of the screen, menu bar and Dock auto-hidden | the state |
| `IsMaximized`, `IsMinimized` | `IsZoomed`, `IsIconic` | `_NET_WM_STATE` (with its PropertyNotify) | the configure (minimized: never said) | `isZoomed`, `isMiniaturized` | the state |
| `BeginResize(edge)` | `WM_NCLBUTTONDOWN` with the edge | `_NET_WM_MOVERESIZE` | `xdg_toplevel.resize` | the window's own edges | - |

Edges: 0 top left, 1 top, 2 top right, 3 right, 4 bottom right, 5 bottom, 6 bottom left, 7 left. Only Linux (X11, headless) is tried; the Windows part is
compiled with MinGW, macOS not compiled.

**Maximized is the whole monitor for a frameless window, the work area for one with its frame** - on every desktop. A window that draws its own title bar
is maximized over its whole monitor, the task bar, panels and the menu bar too (what Windows does for a window without a caption, and how a video plays
in full screen); a window with the desktop's frame gets the work area (without the panels), as usual. `IsMaximized` says `true` for both, `IsFullscreen`
stays `false`, and `Restore()` brings back the place and size from before (from minimized: the state before - a maximized window comes back maximized).
A window that gets or loses its frame while maximized is maximized the other way.

| Display | A frameless window maximized |
| --- | --- |
| Windows | `ShowWindow(SW_MAXIMIZE)` of a popup window (no caption): Windows gives it the whole monitor (`rcMonitor`) |
| X11 | `_NET_WM_STATE_FULLSCREEN` when the window manager has it (EWMH: GNOME/Mutter, KWin, Xfwm, Openbox, i3 ... - it picks the monitor the window is on and keeps the old geometry); without one that has it (no window manager: Xvfb, a kiosk) the window moves itself over its monitor (XRandR 1.5's monitors, else the X screen) and back |
| Wayland | `xdg_toplevel.set_fullscreen` on the output the compositor chooses (the one the window is on); `Restore`: `unset_fullscreen`, the compositor gives the size from before |
| macOS | the window's frame becomes the frame of its screen (the strip of the menu bar too), the menu bar and the Dock hide while the program is in front and come when the mouse goes to them (`NSApplicationPresentationAutoHideMenuBar` and `AutoHideDock`) - at once, without the animation and the Space of its own of `toggleFullScreen:` |
| Browser | nothing (the page is the window) |
| headless | only the state |

### Keeping the desktop's frame: `CustomTitleBar`

A frameless window loses everything the frame gave: the shadow, snapping to the sides of the screen, the snap layouts of Windows 11, being maximized
into the work area. `window.CustomTitleBar = true` (in a `UI.TitleBar`: `KeepDesktopFrame="true"`) keeps all of that and replaces only the title bar.
The bar is the program's - as high as it likes (`BarHeight`, also maximized: the caption of the desktop gets narrow then, the program's does not), in
the colour it likes (`Background`; undefined: the surface of a menu bar, so that the bar and a `MenuBar` below are one surface), with anything in it (a
menu bar, a search box: what takes the mouse stays the program's). The bar tells the desktop which parts move the window and where its buttons are
(`window.SetTitleBarAreas(areas)`: groups of `TitleBarArea` kind, x, y, width, height in pixels of the framebuffer; `UI.TitleBar` gives them whenever
its layout changes, converted from its logical layout - at 150 % the close button of a 1280 wide window ends at pixel 1920, not 1280).

| | Windows | X11 | Wayland | macOS |
|---|---|---|---|---|
| the frame | `WS_OVERLAPPEDWINDOW`; `WM_NCCALCSIZE` gives the caption to the client area (maximized: without the part beyond the monitor, so nothing of the bar is cut off) | no decorations (`_MOTIF_WM_HINTS`) | client side decorations | borderless |
| moving, double click, window menu | `WM_NCHITTEST` says `HTCAPTION` over the bar: Windows moves, snaps, maximizes, opens the window menu | `BeginMove` (`_NET_WM_MOVERESIZE`) | `xdg_toplevel.move` | `BeginMove` |
| resizing | the frame's edges (`HTTOP` on the top edge) | `Root.ResizeBorder` (`BeginResize`) | the same | the window's own edges |
| maximized | the work area | `_NET_WM_STATE_MAXIMIZED_*` (the work area) | `set_maximized` | the visible frame of the screen (menu bar and Dock stay) |
| the buttons | `HTMINBUTTON`, `HTMAXBUTTON` (the snap layouts of Windows 11 appear over it), `HTCLOSE`; the mouse over them comes to the program as its own moves and clicks (a press captures the mouse: the release comes wherever it is let go) | drawn and run by the bar | the same | the same |
| the pointer leaves | one `MouseLeave` when it leaves the client area and the bar together (Windows tracks the two apart: going from one to the other is no leave) | `LeaveNotify` | `wl_pointer.leave` | the tracking area |

`window.ResizedByProgram` says whether the program resizes the window at its edges (frameless, or `CustomTitleBar` except on Windows); `UI.Root`
asks it. Only X11 and headless are tried; the Windows part is compiled with MinGW, macOS not compiled.

**Windows' own buttons under the bar.** With a backdrop (`Backdrop.Acrylic`, `Mica`: the frame is extended into the whole client area, or the window is
translucent) DWM draws its caption buttons - minimize, maximize, close - at the top right of the window, under the program's bar, and they shine through
a translucent bar. DWM draws them only for a window with a window menu (`WS_SYSMENU`), so a window with its own title bar and a backdrop has none: the
style that keeps everything else (snapping, the snap layouts over `HTMAXBUTTON`, the animations, the shadow) - Firefox does the same for its bar over Mica.
The window menu is then the program's - Windows' own menu (`GetSystemMenu`) at Alt+Space, at a right click on the bar and when the task bar asks for it;
the command goes to the window as Windows' would (`WM_SYSCOMMAND`). Not taken: `SetWindowThemeAttribute` with `WTNCA_NOSYSMENU` (documented only for the
menu of the icon, not for DWM's buttons over an extended frame) and an opaque strip under the buttons (it covers the material). Without a backdrop the
window keeps `WS_SYSMENU` (its opaque client area covers DWM's buttons). `CanClose = false` also refuses `SC_CLOSE` itself (Alt+F4, the task bar), with or
without the window menu.

`UI.Root` takes `MouseLeave`: the element under the pointer loses its hover (a button of the bar its light), unless a button is held. After
`Window.BeginMove` - the desktop moves the window and keeps the release - `UI.TitleBar` gives the press back (`Root.ReleasePress`), so the moves after it
light the buttons again.

### Buttons that are off

`window.CanMinimize`, `CanMaximize`, `CanClose` (default true) say which buttons the window offers - for the desktop's frame, its shortcuts and its window
menu; `UI.TitleBar` has the same three and passes them on. What becomes of a button that is off follows the system (`TitleBar.ButtonRule`: `"windows"`,
`"macos"`, `"linux"`; empty: the system the program runs on):

| | minimize or maximize off | both off | close off |
|---|---|---|---|
| Windows | shown greyed (`WS_MINIMIZEBOX`/`WS_MAXIMIZEBOX` taken away) | neither shown | greyed (`SC_CLOSE` greyed: Alt+F4 does nothing) |
| macOS | greyed (the traffic lights are always there) | greyed | greyed |
| Linux (X11: `_MOTIF_WM_HINTS` functions) | left out | left out | left out |

A program's `Close()` works whatever they say (`OnClosing` is asked). A `UI.TitleBar` inside a floating element (a dialog the program shows over its window, `Root.ShowPopup`) moves that
element inside the window instead of the window, has only close (it closes the element, or runs `OnClose`) and leaves the window alone.
`Dialogs.DialogWindow.OwnTitleBar = true` gives the dialogs of the dialogs package (open, save, message boxes - real windows, modal with `Show(true)`) such
a bar as well, with the title and close (off by default; spark leaves it off: only its main window has its own bar, its dialog windows the desktop's).

## The title

`new Window(framebuffer, title)` names the window; `window.Title` reads and sets that text at any time - the title bar, the button in the task bar and
Alt+Tab follow (a frameless window still sets it: the task bar shows it). spark names the open file: `main.fire - spark`.

| Display | `Title = text` |
| --- | --- |
| Windows | `SetWindowTextW` (Windows 3.x: `SetWindowText`) |
| X11 | `_NET_WM_NAME` (UTF-8) and `WM_NAME` |
| Wayland | `xdg_toplevel.set_title`; fire's own title bar shows it |
| macOS | `setTitle:` |
| Browser | `document.title` (the window of the page's canvas) |
| headless, DOS | kept (a window opened later takes it) |

## The class and the handle of a window

`window.WindowHandle` is the handle of the window in the window system - for native code of the program (an API of the system that takes a window):

| Display | `WindowHandle` |
| --- | --- |
| Windows | the `HWND` |
| X11 | the `Window` (XID) |
| Wayland | Wayland has no number for a window: the address of the window's `wl_surface` proxy - **opaque**, only for native code of the same process (each window of fire has its own connection) |
| macOS | the address of the `NSWindow` (what AppKit takes; `windowNumber` is a message to it) |
| headless | the window's number in the process (from 1) |
| Browser, DOS | 0 |

It is 0 before the native window exists - it opens when the window is first shown - and after `Close()`; it can change when the window is made anew
(it moves to the thread of a manager; on Windows when DirectComposition goes away).

`window.WindowClass` is what the desktop groups windows by and finds the program's entry with. It can be set at any time, also while the window is open:

| Display | `WindowClass` |
| --- | --- |
| X11 | `WM_CLASS` (`res_name` and `res_class` both); set again while the window is open |
| Wayland | `xdg_toplevel.set_app_id` (again while it is open: the compositor may regroup the window) |
| Windows | the **AppUserModelID of the window** (its property store, `PKEY_AppUserModel_ID`) - the task bar groups windows by it. The class of the Win32 window (`RegisterClass`) is internal and stays fire's. With the shared default the window gets no AppUserModelID of its own and keeps the identity of the program (pinned shortcuts and jump lists stay with it); a class that is set - also the program's name - becomes the window's AppUserModelID |
| macOS | nothing: the Dock groups the windows by the program (its bundle) |
| headless, Browser, DOS | kept |

Without it a window takes **`Window.DefaultClass`**, made once per process: the program's name (`Window.ProgramName`, the file name of the program
without `.exe` - `fire` in the VM under `forge run`), which is what forge writes as `StartupWMClass` into the desktop entry of a program for Linux
([projects](../tools/projects.md#desktop-entry-and-file-types-linux)). The project setting **`"windowClass": "instance"`** makes it the name and two
random numbers (`spark-48213-90127`): every running instance of the program has its own class, so the desktop does not group the windows of two
instances together - without any agreement between the processes. The default is `"shared"`. forge passes it as the symbol `windowclass_instance`
(`#if windowclass_instance`), in the VM and in a native build.

The price of `"instance"`: on Linux the desktop can no longer match the windows to the program's desktop entry (`StartupWMClass`, the `app_id`), so they
get no icon from it - the program sets its icon itself (`window.SetIcon`; spark does that for its main window, its dialogs and the splash screen). On
Windows the windows leave the group of the pinned shortcut of the program.

A `UI.Root` forwards both (`root.WindowHandle`, `root.WindowClass`; a root without a window keeps the class and has the handle 0). The floating panels
of a dock manager in windows of their own take the class of the main window when that was given one.

## Full screen

`window.Fullscreen = true` puts the window over the whole screen it is on, without a frame or title bar (a game); `false` brings back the size, place
and frame it had before. The new size comes as a resize event (`EventType.Resize`), so with `AutoResize` (a root has it on: `Fluent`) the framebuffer follows and
the interface is laid out anew. A size the program asks for while the window is in full screen (`SetSize`) is the size it gets afterwards.

`window.Fullscreen` says what the program asked for last; `window.IsFullscreen` says the state the desktop reports. They differ for a moment while a window
manager answers (with a manager's thread: until its next cycle), and the desktop may end full screen by itself - the user presses Esc in the browser, a key
of the window manager - then both read `false`. No key toggles full screen by itself (no F11): the program decides, e.g. in its `RegisterKeyDown`.

```fire
win.RegisterKeyDown(func (int key, int scan, int mods, bool repeat) => {
    if (scan == 68) { win.Fullscreen = !win.IsFullscreen }   // 68: the scan code of F11
})
```

| Display | How |
| --- | --- |
| Windows | a popup without frame over the monitor of the window (`MonitorFromWindow`, its whole rectangle - also over the task bar); back: the style and the placement from before |
| X11 | `_NET_WM_STATE_FULLSCREEN` when the window manager has it (EWMH: it chooses the monitor and keeps the old place); without a window manager (Xvfb, a kiosk) an override-redirect window over the whole X screen |
| Wayland | `xdg_toplevel.set_fullscreen` (the compositor chooses the output, the one the window is on); the size comes with its configure, fire's own title bar is away meanwhile |
| macOS | a borderless window over the frame of its screen, the menu bar and the Dock hidden - at once, without the animation and the Space of its own of `toggleFullScreen:` |
| Browser | `requestFullscreen` of the canvas; the browser allows it only shortly after a click or a key of the user (a handler of `MouseDown`/`KeyDown` is such a moment), else nothing happens and `IsFullscreen` stays `false`; Esc leaves it |
| headless | only the state, and the size of the screen there is not: `FIRE_DISPLAY_SCREEN=<width>x<height>`, else 1920 x 1080 (also `WorkArea`) |

## The look of the system

Every root looks like the other programs of the computer. At its start it asks `SystemTheme.Current()` and takes

- the **scaling** of the display (Windows: DPI; GNOME: `scaling-factor` x `text-scaling-factor`; KDE/Qt/GDK: `QT_SCALE_FACTOR`, `GDK_SCALE`; macOS
  scales the window itself),
- **dark or light mode** (Windows: `AppsUseLightTheme`; GNOME: `color-scheme`, the GTK theme; KDE: the colour scheme; macOS: `AppleInterfaceStyle`;
  the browser: `prefers-color-scheme`),
- the **accent colour** (focus, selection, hovered buttons),
- the **font** of the interface and its size (Segoe UI, Cantarell, Noto Sans, SF Pro ... - the first that `Fonts.Has` finds; else the console font).

Three properties of the root override it:

```fire
#import "ui"

var fb = new Framebuffer(300, 120)
var win = new Window(fb, "Override")
var ui = new UI.Root(fb, win)
ui.Scaling = 1.0        // 1.0 = 100 %: no system scaling (1.5 = 150 %)
ui.Dark = true          // the dark look
ui.Accent = 0x8854D0    // the accent colour as 0xRRGGBB
ui.Add(new UI.Button("OK", 16, 16))
ui.Run()
```

`new UI.Root(fb, win, systemScale: false)` does not take the scaling of the system in the first place (a game that scales its interface itself,
see [SetScale](#a-root-without-a-window-the-interface-as-a-layer)).

With every accent - the system's or `Accent` - the root also chooses the colour of **text on the accent** (selected rows of lists, trees and combo boxes,
the highlighted menu item, selected text, the caption of the active pane): white, or black on a light accent, whichever has the higher contrast ratio
(WCAG; white as long as it keeps 3:1, so the blue of Windows keeps white text). `ui.AccentForeground` reads it as `0xRRGGBB`; setting it overrides the
choice (`ui.AccentForeground = 0x202020`), `-1` lets the root choose again. A picture of your own on the accent (a white icon) follows it with
[`Framebuffer.Tinted`](../graphics/README.md#framebuffer): make the tinted copy when the colour changes, keep it, and blit that:

```fire fragment
defined int fg = ui.AccentForeground
var icon = white.Tinted(UI.Color.Rgb((fg >> 16) & 255, (fg >> 8) & 255, fg & 255))   // (white: the icon as loaded)
```

The elements keep working in **logical pixels**: positions, sizes, `ui.Width` and the mouse positions stay the same, the renderer converts to screen
pixels while drawing (`ui.Renderer.Scale`). TrueType text is drawn at the larger size and stays sharp; the bitmap fonts keep their size. Window and
framebuffer grow with the scale: a 400 x 300 framebuffer at 150 % is a 600 x 450 window.

On a **board without a desktop** (ESP32, FreeRTOS: `SystemTheme.Embedded`) the look is dark with a violet accent, the fast built-in font and only
whole-number scaling. What cannot be found keeps the default (100 %, light, accent `0x0078D7`, console font). On Linux without the
settings of GNOME or KDE (Xfce, Sway), the font is the one fontconfig calls `sans-serif` (`fc-match`), else the first installed one of the usual fonts (Noto Sans, DejaVu Sans,
Liberation Sans, FreeSans, ...); the console font only where none of them is installed. `FIRE_SYSTEM_THEME=off` in the
environment switches the query off: programs then draw in the console font, a bitmap font. `FIRE_SCALE=1.5` (also `150%`; 0.5 to 8) sets the scale instead of the system's, also with the query
off: a host that shows a program in a [view](host.md#scaling) gives it its own scale so, and tests try other scales with it
(`SystemTheme.ForcedScale(value)` reads such a value).

## Corners, shadows, glass and acrylic

Controls have rounded corners (`theme.Radius`, 4 px; menus and popups `theme.PopupRadius`, 8 px), fine borders and - when focused - a 2 px frame in the
accent colour. Floating elements cast a soft shadow (`theme.ShadowSize`); menus lie on **acrylic**: what is behind them, blurred and tinted, with a
hairline at the edge. `theme.Radius = 0` gives square controls.

Two switches, for every new root and per root:

```fire
#import "ui"

UI.Effects.Glass = false          // before the roots are made: no glass or acrylic
UI.Effects.Transparency = false   // nothing see-through, no shadows
var fb = new Framebuffer(200, 80)
var win = new Window(fb, "Flat")
var ui = new UI.Root(fb, win)
ui.Glass = false                  // only this root (also later)
ui.Transparency = false
ui.Add(new UI.Button("Flat", 16, 16))
ui.Run()
```

Both follow the system (`SystemTheme.Transparency`: Windows "transparency effects", macOS "reduce transparency", the browser
`prefers-reduced-transparency`); on a board they are off. Without them the interface is complete, only flatter and cheaper to draw.
`WindowBackdrop = Backdrop.Transparent` stays even then: it is the shape of the window (only what is drawn is seen), not an effect.
The interface fills the window with the background of the theme (translucent where the desktop draws behind it); `ui.WindowBackground` replaces that with a
brush of its own, copied with its alpha. A figure on the desktop takes `Backdrop.Transparent` and `new SolidBrush(UI.Color.Transparent())` - only what it
draws is seen. (A colour from 0 to 255 is an index of the palette: `0` is black, not transparent - `UI.Color.Transparent()` is the transparent one.)

**The window itself** can get a material of the desktop: `ui.WindowBackdrop = Backdrop.Mica` (Windows 11), `Backdrop.Acrylic`, `Backdrop.Blur`
(Windows, macOS, KDE) or `Backdrop.Transparent`. The desktop gives what it can (`window.Backdrop` tells what it gave: Mica on Windows 11, acrylic on
Windows 10 from 1803 on, else blur - Mica -> Acrylic -> Blur -> Transparent); where it gives something, the background of the interface becomes see-through
while panels and controls stay as they are: over Mica - dense, only tinted by the wallpaper - the background of the theme is left out entirely, over acrylic it
covers it at alpha `0x40`, over blur at `0x80`. Bars that should be translucent over the material take `theme.Bar` and `theme.BarTray` (`root.BarBack`;
spark's values: [the look of spark](styling.md#the-look-of-spark)). A window from markup sets it on its root element:
`<Window ... UIRoot.WindowBackdrop="Acrylic">` (in code `window.UIRoot.WindowBackdrop = Backdrop.Acrylic`).

**Light or dark.** The desktop draws the frame of the window and the material behind it light or dark. `window.Dark` says which one: `true`, `false` or `undefined` (as the system is set).
A `UI.Root` sets it to its own `Dark`, so a light program on a dark Windows gets light Mica. On Windows it is the attribute `DWMWA_USE_IMMERSIVE_DARK_MODE`, on macOS the appearance of the
window, on X11 the property `_GTK_THEME_VARIANT`.

**A likeness where the desktop draws none.** `ui.BackdropEmulation = true` (off by default) makes the root paint a likeness of the material when it asks
for Mica, Acrylic or Blur and the desktop gives none of them (Linux without KWin, macOS for Mica, Windows 10 for Mica, the headless display): the
background of the theme with a soft, blurred wash of the accent and a hue next to it - faint for Mica, stronger and finely grained for Acrylic and Blur.
It is opaque, painted once per size (and again when the material, the theme's background or the accent change) and copied from then on; panels and bars
lie over it as over the real material. `ui.BackdropEmulated()` tells whether the likeness is shown. The [dialogs](dialogs.md#the-look) switch it on.

The effects are drawn by the C library of `graphics` (`Renderer.FillRoundRect`, `DrawRoundRect`, `DrawShadow`, `Blur`, `DrawMaterial` - usable by
any program, see [graphics](../graphics/README.md#rounded-shapes-shadows-and-materials)); with a GPU they run there.

## Where the windows come from

fire draws its windows itself, with its own display layer. The display is chosen when the first window opens:

| System | Display |
| --- | --- |
| Linux, BSD | Wayland when `WAYLAND_DISPLAY` is set (own title bar), else X11 when `DISPLAY` is set; the libraries are loaded at run time |
| Windows | Win32, presented through DirectComposition |
| macOS | Cocoa |
| Browser (wasm) | the canvas of the page |
| everywhere | headless (`FIRE_DISPLAY=headless`): windows are only sizes, for tests and servers |

`FIRE_DISPLAY=x11|wayland|win32|cocoa|web|headless` asks for one. The VM uses the same C library as native programs, so a window looks the same in
both. Details for contributors: [display layer](../spec/UI_PLATFORM.md).
