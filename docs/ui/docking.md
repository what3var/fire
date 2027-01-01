# Docking (`#import "ui.docking"`)

The standard library `ui.docking` (package `fire-ui.docking`, project `packages/ui.docking`, fire only, namespace `UI.Docking`) adds what the windows of IDEs and editors
are made of to the [user interface library](README.md):

* a **dock manager** that fills the window and arranges **tool windows** at its four edges - in panes with a caption, as tabs on top of each other, with splitters - or lets them
  float above the window; the user drags them by their caption or tab, guides show where they can go;
* **toolstrips** - bars with buttons, labels, separators, text fields, combo boxes and split buttons - in rows at all four edges, movable by their grip, or floating; what does not fit
  goes into an **overflow menu**;
* a **status bar**;
* the **documents** in the centre: tabs with close buttons, the dot of unsaved changes, reordering, overflow, Ctrl+Tab and Ctrl+W ([below](#documents));
* floating tool windows in **windows of their own** if wanted ([below](#windows-of-their-own)).

Docking is built in code or in [markup](#in-markup) (a whole main window of an IDE: menus, tool strips, tool windows, documents, status bar).

![Tool windows, tool strips and a status bar](../images/ui-docking.png)

```fire
#import "ui.docking"

var fb = new Framebuffer(800, 600)
var window = new Window(fb, "Editor")
var ui = new UI.Root(fb, window)
var dock = new UI.Docking.DockManager()
ui.Add(dock)

// a toolstrip at the top
var tools = new UI.Docking.ToolStrip("Standard")
tools.AddButton("New", func () => { print("new") }, UI.Icons.File())
tools.AddButton("Open", func () => { print("open") }, UI.Icons.Folder())
tools.AddSeparator()
var run = tools.AddSplitButton("Run", func () => { print("run") })
run.AddItem("Run without debugging", func () => { print("run only") })
tools.AddLabel("Target:")
var target = tools.AddComboBox(90)
target.Add("Debug")
target.Add("Release")
target.SelectedIndex = 0
tools.AddTextBox("", 120)
dock.AddToolStrip(tools)

// tool windows
var files = new UI.ListBox()
files.Add("main.fire")
dock.Add(new UI.Docking.ToolWindow("Explorer", files), UI.Dock.Left)
var output = dock.Add(new UI.Docking.ToolWindow("Output", new UI.TextBox("")), UI.Dock.Bottom)
dock.AddTabbed(new UI.Docking.ToolWindow("Errors", new UI.ListBox()), output)

// the centre and the status bar
dock.SetContent(new UI.TextArea("the document"))
var status = new UI.Docking.StatusBar()
status.AddLabel("Ready", true)
status.AddLabel("Ln 1, Col 1")
dock.SetStatusBar(status)

ui.Run()
```

## The dock manager

`new UI.Docking.DockManager()` - added to the root (or to a panel), it fills the space it gets; without one of its own (`width`/`height` -1, in the root) the whole window.
From the outside in it holds: the status bar (bottom), the four **toolstrip panels** (`TopStrips`, `BottomStrips`, `LeftStrips`, `RightStrips`), the **edges** with the docked panes
(left and right over the whole height, top and bottom between them), the **centre** (`SetContent(element)`), and the floating frames above everything.

| | |
|---|---|
| `SetContent(element)` | the element in the centre; it belongs to the manager (the previous one is destroyed). It gets no fixed size and fills the centre |
| `SetStatusBar(bar)` | the status bar at the bottom |
| `AddToolStrip(strip, side = UI.Dock.Top, row = 0, offset = -1)` | docks a strip at an edge, in row `row` (-1: a new row), at `offset` pixels (-1: after the strips of the row) |
| `FloatToolStrip(strip, x, y)` | lets a strip float |
| `Add(window, side = UI.Dock.Left)` | docks a tool window at an edge in a pane of its own (at the end of the edge) |
| `AddTabbed(window, other)` | adds a tool window as a tab to the pane of `other` |
| `AddFloating(window, x, y, width, height)` | lets a tool window float |
| `SetSideSize(side, size)`, `LeftSize` ... | the width (left, right) or height (top, bottom) of an edge |
| `ToolWindows()`, `FindToolWindow(title)`, `ToolStrips()` | all tool windows (docked, floating, hidden to an edge, hidden), all strips |
| `LeftPanes` ..., `Floats`, `Hidden` | the panes of the edges, the floating frames, the hidden tool windows |
| `Documents()` | the [document area](#documents) in the centre (made and set as the content the first time) |
| `SeparateWindows` | floating panes in [windows of their own](#windows-of-their-own) (default false: inside the manager) |
| `AutoHidePane(pane)`, `AutoHideTool(window)`, `PinTool(window)`, `PinAll()` | [auto hide](#auto-hide): a docked pane to the strip of its edge, a window docked again (with its group) |
| `AutoHidden(side)`, `SlideOut(window, focus)`, `SlideIn()`, `SlidOut`, `SlidePane` | the windows hidden to an edge, the one slid out and the pane that shows it |
| `HoverCycles` (20), `LeaveCycles` (40), `SlideSteps` (4) | cycles of pointing before a tab slides its window out, cycles away from it before it slides back, cycles of the slide (0: at once) |

The **splitters** - between an edge and the centre, and between two panes of an edge - are dragged with the mouse; an edge leaves at least 40 pixels for the centre.

## Tool windows

`new UI.Docking.ToolWindow(title, content)` - a title and one element. The content belongs to the window (`SetContent` replaces it) and fills it (it
loses a fixed width and height).

| | |
|---|---|
| `Title`, `Icon` (a `UI.Geometry`, shown in the caption) | |
| `CanClose`, `CanFloat` | may the user close it, let it float |
| `OnClose` | a lambda, called when it is closed (the close button, or `Close()`) |
| `Show()` | shows a hidden window where it was: as a tab of its last pane if that still exists, otherwise in a pane of its own at its place along the edge, or floating (one closed from the strip of its edge: back in that strip); a visible one becomes the visible tab (one in the strip of its edge slides out) |
| `Hide()`, `Close()` | hides it (Close calls `OnClose` first) |
| `Float(x = -1, y = -1)`, `DockTo(side)` | lets it float (-1: where it floated last), docks it at an edge |
| `SetAutoHide(hide)` | hides its pane to its edge (a hidden or floating window is docked at its last edge first) or docks it again with its group ([auto hide](#auto-hide)) |
| `Activate()` | makes it the visible tab of its pane; one hidden to its edge slides out with the focus |
| `IsDocked`, `IsFloating`, `IsHidden`, `IsAutoHidden`, `IsSlidOut`, `Side`, `Pane()` | where it is (`Side` of a window hidden to an edge: that edge) |
| `AutoHide` (markup) | starts hidden to its edge (`DockSide`), with the others of its `Group` |

A **pane** (`UI.Docking.DockPane`) shows one or more tool windows: the caption with the title of the visible one (in the accent colour while the focus is inside), the pin
button (docked: [auto hide](#auto-hide)), a button to float/dock and the close button; with several windows tabs at the bottom. A click on the caption gives the focus to the
first element of the window that takes it. Its context menu (a right click on the caption): Float or Dock, Auto hide (docked), Close.

**With the mouse:**

* **Drag the caption** (the whole pane) or **a tab** (only that window) a few pixels: it floats and follows the pointer. **Guides** appear: one at each edge of the dock area, and
  over a docked pane a small compass - its centre adds the window as a tab, the two arrows put it before or after that pane along the edge. A shaded area shows where it would go.
  Releasing over a guide docks it there, elsewhere it stays floating.
* **Double click** on the caption, or the float button: a docked pane floats, a floating one goes back to the edge it came from.
* A floating pane is **resized** at its edges and corners.

### Auto hide

The **pin button** of a docked pane (or *Auto hide* in its context menu, `AutoHidePane`, `ToolWindow.SetAutoHide(true)`) hides the pane to its edge: its windows become
tabs in a narrow **strip** at that edge (inside the toolstrip panels; at the left and right edge the titles read from the top down; the windows of one pane are one group,
with a gap to the next), and the centre gets the room. Pointing at a tab for `HoverCycles` cycles, or clicking it, **slides** its window out over the centre and the docked
panes - as wide (left, right) or high (top, bottom) as the edge's size - in `SlidePane`, a pane whose pin lies on its side. It slides back by itself: one opened by pointing
when the pointer has been away from it and its tab for `LeaveCycles` cycles, one opened by a click or `Activate()` (or one the focus went into) when the focus goes elsewhere;
a click on its tab lets it slide back too. Its pin button (or *Dock* in its context menu, `PinTool`, `SetAutoHide(false)`) docks the group again as one pane where it was,
with that window as the visible tab. A window closed from the strip comes back there with `Show()` (`Activate()` slides it out); `DockTo`, `Float` and dragging take it out of the strip.
`PinAll()` docks every hidden one again.

## Toolstrips

`new UI.Docking.ToolStrip(text)` - `Text` (the argument `text`) is the title while it floats. Items are added with:

| | |
|---|---|
| `AddButton(text, onClick, icon)` | a `ToolStripButton`: text and/or symbol (`Icon` a UI.Geometry such as `UI.Icons.Folder()`, or `Image` a Framebuffer, `IconSize`), flat until the pointer is over it; `Checkable`/`IsChecked`; `ShowText = false` shows only the symbol; `OnClick`/`TakeClicked()` |
| `AddSplitButton(text, onClick, icon)` | a `ToolStripSplitButton`: the button runs `OnClick`, the arrow opens a menu: `AddItem(header, onClick)`, `Add(item)` (MenuItem as in menus, also with submenus) |
| `AddLabel(text, spring = false)` | a `ToolStripLabel`; with `spring` it takes the room that is left (several springs share it) |
| `AddSeparator()` | a `ToolStripSeparator`: a line, across a horizontal strip, along a vertical one |
| `AddTextBox(text, width)` | a `ToolStripTextBox` (a `UI.TextBox`) |
| `AddComboBox(width)` | a `ToolStripComboBox` (a `UI.ComboBox`, see [controls](controls.md#combobox)) |
| `Add(new UI.Docking.ToolStripTreeComboBox(width))` | a combo box whose list is **one tree** (a menu, no submenus): `AddEntry(text, indent = 1)` appends an entry that can be chosen (returns its index), `AddHeading(text)` a bold caption that can not be chosen (`MenuItem.Heading`), `ClearTree()` empties it. It is a `ToolStripComboBox`: closed it shows the text of the chosen entry; `Select`, `SelectedIndex`, `Text` and `OnSelect` count the **entries only**. Open (click, Alt+Down, F4, Enter, Space) the chosen entry is marked with a check mark and the pointer rests on it; Up/Down/Home/End move over the entries (headings are skipped), Enter chooses, Escape closes; closed, Up/Down choose the previous/next entry as in any combo box. `OnOpen` runs before the tree opens (it may fill it again). spark's target box is one |
| `AddProgressBar(width)` | a `ToolStripProgressBar`: `Value` of `Maximum` |
| `Add(element)` | any other element |

**Overflow:** when the strip is shorter than its items, the ones that do not fit go into the menu of the **»** button at its end (in it, buttons show their text, split buttons
open their menu to the side, text fields and combo boxes work as in the strip). An item's `Overflow` decides: `UI.Docking.Overflow.AsNeeded` (default), `Never` (always stays in
the strip), `Always` (only in the menu). `CanOverflow = false` switches the menu off.

**Moving:** a strip is dragged by its **grip** (the dots at its start): along its row, into another row (or a new one at the inner side of the panel), to another edge (at the left and
right edge it stands upright), or out of the panels - then it floats in a small frame with its title and a close button (which hides it: `strip.Visible = true` shows it again).
Dragged by the title back onto a panel, it docks there. In a row the strips sit at their `Offset` as far as there is room; otherwise they are pushed together and finally shortened -
their items go into the overflow menu. `ShowGrip = false` fixes a strip in place.

`Row`, `Offset`, `Horizontal`, `Floating` tell where a strip is; `ToolStripPanel` (`TopStrips` ...) has `Strips`, `RowCount()`, `RowStrips(row)`.

## Documents

`manager.Documents()` puts a `UI.Docking.DocumentArea` in the centre - a [`TabControl`](workbench.md#tabcontrol) made for editors - and returns it:

```fire fragment
var docs = manager.Documents()
docs.EmptyText = "Open a file"
var doc = docs.OpenNew("main.fire", new UI.TextArea("", 0, 0, -1, -1), "/src/main.fire")
doc.IsDirty = true                                     // the dot on its tab
docs.OnClosing = func (UI.TabItem d) => { return !d.IsDirty }   // false keeps it (ask whether to save)
```

| | |
|---|---|
| `Open(document)`, `OpenNew(title, content, path = "")` | a `UI.Docking.Document` (a `TabItem` with `Path`, shown as the tooltip of its tab, and `CanClose`) as the last tab, made the active one |
| `Find(path)`, `Activate(document)`, `ActiveDocument` | the open document of a file (to activate it instead of opening it twice) |
| `DirtyDocuments()`, `CloseAll()` | the documents with unsaved changes; closing all, the pinned ones too (OnClosing may keep some; true when none is left) |
| `Pin(document, pinned = true)`, `PinnedDocuments()`, `AllowPin` (default true) | pinning: a pinned document stays at the front of its group (after the other pinned ones), its tab shows a pin - a click on it unpins it; the other tabs show the pin button while the pointer is on them |
| `CloseOthers(keep)`, `CloseAllButPinned()` | close the documents but that one and the pinned ones / but the pinned ones |
| `OnSelect`, `OnClosing`, `OnClosed`, `OnReorder`, `OnPin` | the hooks of the TabControl (`OnPin`: a document was pinned or unpinned) |
| `OnTabMenu` | `lambda<UI.TabItem, UI.MenuItem>`: the menu of a tab opens; what the program adds to the item comes at its end |
| `EmptyText` | shown while no document is open |

Every tab can be closed (its x, the middle button, Ctrl+W, Ctrl+F4), is dragged to another place, and those that do not fit are in the menu at the right end;
Ctrl+Tab / Ctrl+Shift+Tab go through all documents in the order they were last used, wherever the focus is inside the area (while Ctrl is held every Tab goes
one further; letting it go makes the document reached the last used one - `RecentDocuments()`); Ctrl+PageDown/PageUp go through the tabs of the active group.

**Groups side by side.** The area holds one or more `UI.Docking.DocumentGroup`s (each a `TabControl`) side by side (`Horizontal`, the default) or one above
the other, with splitters between them that the user drags:

| | |
|---|---|
| `MoveToNewGroup(document, before = false)`, `MoveToGroup(document, target)` | a new group next to the document's own (after it), or another group |
| `GroupCount`, `GroupAt(index)`, `GroupOf(document)`, `ActiveGroup()` | the groups; the active one is where `Open` puts a document (`Document.Group` names one in the markup) |
| `Documents()`, `Count`, `TabAt(index)`, `SelectedIndex`, `Select(i)`, `Close(document)` | all documents, group by group |

With the mouse a tab dragged out of its band goes into another group (its middle) or into a new group (the outer quarter of a group, left or right); a
shaded area shows where. The context menu of a tab (a right click on its tab, made in the culture of that moment - `TabMenu(d)`) has "Pin tab" (or
"Unpin tab"), "New group", "Move to the next group", "Close", "Close others" and "Close all but pinned"; a right click inside a document leaves it to the document.
A pinned tab stays among the pinned ones when it is dragged, another one after them. A group that becomes empty goes (the last one stays).

## Windows of their own

With `manager.SeparateWindows = true` a pane that floats - its float button, a double click on its caption, `Float`, `AddFloating`, or a pane dragged out and
let go where no guide takes it - gets a window of its own (for a second monitor): a `UI.Root` with its own `Window`, attached to the manager's root
([several windows](windows.md)), with the look of the manager's root (dark or light, accent, the colours of the theme - `UI.SparkTheme` too -, font, materials).
The desktop moves it (by its caption) and resizes it; its dock button or a double click on its caption docks it again at the edge it came from, its close button
hides its tool windows (`Show()` opens the window again). A manager whose root has no window gives the pane a root without a window
(`manager.Hosts[i].Root`), which the main root's `Tick` draws along - the tests drive it with `Dispatch`.

**Docking back by dragging.** The program moves such a window itself while its caption is dragged (a client-side drag: the mouse events of the window it
was pressed in tell the manager where the pointer is, relative to the window, and the manager knows where it put the window - `FloatHost.X/Y`, the screen
position of the main window and its scale). So the guides of the main window appear while it is dragged over it, and a drop on one docks it - at an edge, as
a tab of a pane, before or after it. A tab dragged out of such a window gets a window of its own under the pointer and goes on the same way (onto a guide, or
let go elsewhere: it stays a window). This works wherever the desktop tells and lets programs place windows (Windows, X11, macOS; `Window.Position()` and
`SetPosition`). **Wayland** places windows itself and says nowhere where they are: there the desktop moves the window (`BeginMove`) and it docks with
its button or a double click on its caption. Not there: the DPI of each monitor (the window takes the scale of the system). The elements in it report their changes to the root they
belong to now (`UI.Root.TouchedElement`), so a tool window can move between the roots.

## In markup

The root binds the namespace (`<Window Class="..." namespace:dock="UI.Docking" ...>`); the generated class imports `ui.docking` by itself.

```xml
<dock:DockManager Name="dock" LeftSize="170" BottomSize="110" SeparateWindows="true">
  <dock:ToolStrip Text="Standard" Side="Top" Row="0">
    <dock:ToolStripButton Text="Open" Icon="Folder" ShowText="false" ToolTip="Open (Ctrl+O)" OnClick="OpenFile"/>
    <dock:ToolStripSeparator/>
    <dock:ToolStripButton Text="Quick" Checkable="true"/>
  </dock:ToolStrip>
  <dock:ToolWindow Title="Explorer" Side="Left" Group="left"><TreeView/></dock:ToolWindow>
  <dock:ToolWindow Title="Git" Side="Left" Group="left"><Label Text="main"/></dock:ToolWindow>
  <dock:ToolWindow Title="Output" Side="Bottom" OnClose="OutputClosed"><TextArea ReadOnly="true"/></dock:ToolWindow>
  <dock:ToolWindow Title="Properties" Side="Right" Hidden="true"><PropertyGrid/></dock:ToolWindow>
  <dock:Documents EmptyText="Open a file" OnClosing="Closing">
    <dock:Document Title="main.fire" Path="/src/main.fire"><TextArea/></dock:Document>
    <dock:Document Title="Errors" Group="1" CanClose="false"><DataGrid/></dock:Document>
  </dock:Documents>
  <dock:StatusBar>
    <dock:ToolStripLabel Text="Ready" Spring="true"/>
    <dock:ToolStripProgressBar Value="30"/>
  </dock:StatusBar>
</dock:DockManager>
```

| element | properties | events |
|---|---|---|
| `DockManager` (an element: common properties) | `LeftSize`, `TopSize`, `RightSize`, `BottomSize`, `SeparateWindows` | |
| `ToolWindow` (one element: its content) | `Title`, `Icon`, `Side` (`Left Top Right Bottom`), `Group` (the tool windows of one group are tabs of one pane), `Floating` with `FloatX`, `FloatY`, `FloatWidth`, `FloatHeight`, `Hidden`, `CanClose`, `CanFloat` | `OnClose` |
| `Documents` (`<dock:Document>`s) | `EmptyText`, `Horizontal`, `Shortcuts` | `OnSelect`, `OnClosing(tab)` -> `bool`, `OnClosed(tab)`, `OnReorder(from, to)` |
| `Document` (one element) | `Title`, `Path`, `ToolTip`, `IsDirty`, `CanClose`, `Group` (the group it opens in: 0, 1, ...) | |
| `ToolStrip` (items) | `Text`, `Side`, `Row`, `ShowGrip`, `CanOverflow` | |
| `StatusBar` (items) | | |
| `ToolStripButton` | `Text`, `ToolTip`, `Icon`, `Checkable`, `IsChecked`, `ShowText`, `Spring`, `Enabled` | `OnClick` |
| `ToolStripLabel` | `Text`, `ToolTip`, `Spring` | |
| `ToolStripSeparator`, `ToolStripProgressBar` (`Value`, `Maximum`, `Width`) | | |

The code behind them: `DockManager.Place(window)` (by `ToolWindow.DockSide`, `Group`, `Floating`, `Hidden`), `PlaceStrip(strip)` (by `ToolStrip.DockSide`,
`Row`). With a `MenuBar` above it in a `DockPanel` this is the whole main window of an IDE: `packages/ui.docking/testing/WorkbenchSample.fxml` (menus with short
keys, a tool strip with symbols, tool windows docked, tabbed and hidden, documents in two groups, a status bar), loaded without a window by
`workbench_tests.fire` and compared with `references/workbench.png`. The markup has no separate concept of commands: a menu row and a tool strip button name
the same handler (`OnClick="Start"`), and the short key of the menu row runs it.

## The status bar

`new UI.Docking.StatusBar()` - a strip without grip and overflow at the bottom of the manager (`SetStatusBar`), with the same items: `AddLabel("Ready", true)` (spring: fills the
room), further labels, buttons, a `ToolStripProgressBar`.

## Notes

* Everything is drawn by the UI library and works in the VM and in native programs alike.
* The manager owns its panes, tool windows and strips; moving them between edges, tabs and floating frames never destroys them. Destroying the manager destroys all of them.
* The dragged pane floats while it is dragged; a drop that docks it puts the same pane (with all its tabs) at the new place.
* Tests: the logic in `packages/ui.docking/testing/` (`forge test packages/ui.docking/ui.docking.fireproj`, also `--engine native`): the strips and the manager,
  the documents, windows of their own and the theme of spark in roots without a window driven by `Dispatch`, with pictures compared to
  `testing/references/*.png` (`FIRE_UPDATE_REFERENCES=1` writes them anew; run with `FIRE_SYSTEM_THEME=off`); dragging, drawing and the overflow menu are
  tested with spark in a headless window (`tools/spark/app/testing`).
