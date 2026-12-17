# User interfaces (`#import "ui"`)

The library `ui` (package `fire-ui`, project `packages/ui`, namespace `UI`) builds windows out of **elements**: labels, buttons, text fields, lists,
trees, menus, panels that lay out their children, shapes and drawing areas. It is written entirely in fire - there is no native code in it - and
draws into a [framebuffer](../graphics/README.md) that a window shows. Its model is close to WPF: two-pass layout, styles with triggers, control
templates, data templates and bindings.

An interface is usually **designed in markup**: a `.fxml` file (XML in the style of XAML) describes the elements, and a fire class - the
code-behind - reacts to them. spark shows the markup in a designer next to the text ([Markup](markup.md)). The same can be built in code, element
by element; both use the same classes and the same property names, so everything on these pages applies to both.

![A first window](../images/ui-first.png)

```xml
<!-- Greeter.fxml -->
<Window Class="Greeter" Title="Greeter" Width="360" Height="200">
  <StackPanel Margin="16" Spacing="8">
    <Label Text="Your name:"/>
    <TextBox Name="nameBox" OnEnter="Greet"/>
    <Button Text="Greet" OnClick="Greet"/>
    <Label Name="answer" Text="Type a name and press Greet."/>
  </StackPanel>
</Window>
```

```fire
// main.fire - the code-behind
#include "Greeter.fxml"                 // in a project the .fxml files are compiled with it, no #include needed

class Greeter : GreeterBase {     // GreeterBase is generated from the markup
    public override undefined Greet(any sender) { this.answer.Text = "Hello, " + this.nameBox.Text + "!" }
}

var window = new Greeter()
window.Run()                            // until the window is closed
```
<!-- shot: window.nameBox.Text = "Ada";; window.Greet(undefined) -->

The markup becomes a class `GreeterBase` with a field for every named element (`nameBox`, `answer`), an empty method for every handler (`Greet`)
and a window with its framebuffer and root (`Framebuffer`, `Window`, `UIRoot`: the generated class derives from `UI.Markup.Window`). The code-behind inherits from it and overrides the handlers. In spark,
*Add > New > FXML Window* makes both files (`Name.fxml` and `Name.fxml.fire`, a class marked `[Markup]`).

### The same in code

```fire
#import "ui"

var fb = new Framebuffer(360, 200)
var win = new Window(fb, "Greeter")
var ui = new UI.Root(fb, win)

var stack = new UI.StackPanel()
stack.Margin = new UI.Thickness(16)
stack.Spacing = 8
var name = new UI.TextBox("")
var greet = new UI.Button("Greet")
var answer = new UI.Label("Type a name and press Greet.")
stack.Add(new UI.Label("Your name:"))
stack.Add(name)
stack.Add(greet)
stack.Add(answer)
ui.Add(stack)

greet.OnClick = func () => { answer.Text = "Hello, " + name.Text + "!" }
name.OnEnter = func () => { greet.Click() }

ui.Run()
```

`#import "ui"` brings `graphics` (framebuffers, brushes, pens, fonts), `windows` (the window and its events) and `reflection` (styles set
properties by name) with it; a markup file imports `ui` itself.

## The pages of this chapter

| Page | Contents |
| --- | --- |
| **This page** | the root, the loop, events, ownership, drawing only what changed, fonts |
| [Layout and containers](containers.md) | measure and arrange, margins and alignment; `Panel`, `Canvas`, `StackPanel`, `DockPanel`, `WrapPanel`, `Grid`, `Border`, `ScrollViewer` |
| [Controls](controls.md) | `Label`, `Button`, `CheckBox`, `RadioButtons`, `Slider`, `Stepper`, `TextBox`, `TextArea`, `AutoSuggestBox`, `ComboBox`, `Image`, `Separator` |
| [Lists and trees](lists.md) | `ListBox`, `ListView`, `TreeView`, `CollectionView`, item templates |
| [Tabs, splitters, property grids, tables](workbench.md) | `TabControl`, `SplitPanel`, `PropertyGrid`, `DataGrid`, `ProgressBar` |
| [Menus, tool bars, popups](menus.md) | `MenuBar`, `MenuItem`, context menus, `ToolBar`, popups, tooltips |
| [Shapes, images, drawing](shapes.md) | `Rectangle`, `Ellipse`, `Line`, `Path`, `Geometry`, `Icons`, `DrawingCanvas` |
| [Styles, templates, binding](styling.md) | properties, `Style`, `Trigger`, `ControlTemplate`, `DataTemplate`, `Binding`, converters, resources, the theme |
| [Input](input.md) | focus and keyboard, mouse, double clicks, touch, joystick, clipboard, drag & drop |
| [Windows and appearance](windows.md) | `Run`/`Show`/`Tick`, a root without a window (a layer over a game), several windows, window size, system theme (scaling, dark mode, accent, font), corners, shadows, glass, window backdrops, the display backends |
| [Common dialogs](dialogs.md) | open/save/folder dialogs, message boxes (`#import "dialogs"`) |
| [Docking](docking.md) | dock manager, tool windows, tool strips, status bar, documents with tabs, floating windows of their own (`#import "ui.docking"`) |
| [Code editor](code.md) | `CodeEditor`: syntax colours, gutter, markers, diagnostics, folding, completion, hover, find/replace, several carets (`#import "ui.code"`) |
| [Markdown](markdown.md) | `MarkdownView`: a Markdown document with the theme - headings, code with colours, tables, task lists, links, images, selection (`#import "markdown"`) |
| [Programs in a view](host.md) | `HostView`: a fire program in a process of its own shown in the interface, with mouse and keys (`#import "ui.host"`, `FIRE_DISPLAY_SHM`) |
| [Markup](markup.md) | designing the interface in a `.fxml` file, the designer in spark |
| [Markup reference](markup_reference.md) | every element, property and event of the markup (generated from the code) |

## The root

`new UI.Root(framebuffer, window)` is the top of every interface:

- it makes a `Renderer` for the framebuffer (`ui.Renderer`), a `Theme` (`ui.Theme`, the colours) and a `ResourceDictionary` (`ui.Resources`);
- it switches on the event queue of the window and hooks itself into the window's cycle;
- it takes the look of the system: scaling, dark or light mode, accent colour and font ([Windows and appearance](windows.md#the-look-of-the-system));
- it lets the window resize the framebuffer (`window.AutoResize = AutoResizeMode.Fluent`) and lays the interface out anew when the user resizes the window.

`new UI.Root(framebuffer)` - without a window - is an interface as a layer over a picture of the program's own (the menu of a game): the program
hands it the events (`ui.Dispatch(e)`), lets it draw (`ui.Update()`, `ui.Tick()`) and shows the framebuffer itself
([a root without a window](windows.md#a-root-without-a-window-the-interface-as-a-layer)).

`ui.Add(element)` puts an element into the root's top panel (`ui.Content`, a `Panel` with absolute positions); an element that stretches (the default)
fills the window. `ui.Width` and `ui.Height` are the current size in logical pixels.

## The loop

Three ways to run an interface:

| Call | What happens |
| --- | --- |
| `ui.Run()` | shows the window and handles it on the calling thread until it is closed (with `ui.Run(other)` another root as well) |
| `ui.Show()` | shows the window and lets the program go on; the events are handled at the program's safe points, and the program waits at its end until the window is closed. `ui.Show(true)` is **modal**: it returns when the window is closed, the other windows take no input meanwhile |
| `while (ui.Tick()) { ... }` | one cycle per round: update and draw, show the frame, distribute the events; `false` once the window is closed (without a window: the cycle of the interface only, the events come by `Dispatch`) |

A cycle distributes the events that came in, updates the interface (bindings, triggers, layout), paints what changed and then calls `ui.OnTick` (a
lambda without parameters) - the place for work that should happen in every frame of a program that uses `Run`:

```fire
#import "ui"
#import "time"

var fb = new Framebuffer(240, 80)
var win = new Window(fb, "Clock")
var ui = new UI.Root(fb, win)
var clock = new UI.Label("")
clock.Margin = new UI.Thickness(16)
clock.FontSize = 28
ui.Add(clock)
ui.OnTick = func () => { clock.Text = DateTime.Now.ToString("HH:mm:ss") }
ui.Run()
```

## Reacting: lambdas and flags

Every control that can be used reports in two ways - pick what fits the program:

| Element | Lambda field | Flag (true once, then reset) |
| --- | --- | --- |
| `Button` | `OnClick` | `TakeClicked()` |
| `CheckBox`, `RadioButtons`, `Slider`, `Stepper`, `TextBox`, `TextArea` | `OnChange` | `TakeChanged()` |
| `TextBox` | `OnEnter` (Enter pressed) | `TakeEntered()` |
| `ListBox`, `ListView`, `TreeView` | `OnSelect`, `OnActivate` (Enter or double click) | `TakeChanged()`, `TakeActivated()` |
| `ComboBox` | `OnSelect` | `TakeChanged()` |
| `AutoSuggestBox` | `OnChosen` | `TakeChosen()` |

```fire
#import "ui"

var fb = new Framebuffer(300, 120)
var win = new Window(fb, "Flags")
var ui = new UI.Root(fb, win)
var check = new UI.CheckBox("Loud", 16, 16)
var ok = new UI.Button("OK", 16, 50)
ui.Add(check)
ui.Add(ok)
while (ui.Tick()) {
    if (check.TakeChanged()) { print("loud: " + check.IsChecked) }
    if (ok.TakeClicked()) { print("OK") }
}
```

The lambdas run **in the main program** with its real global variables: the root fetches the events of the window from its queue instead of
receiving them by a callback (a window callback would run on an isolated copy of the globals).

## Ownership

`Add` hands the element to its container (`child.TakeTo(this)`): an element made in a helper method lives as long as the container. The root owns
the whole tree; when the root goes, everything in it goes. `panel.Remove(child)` takes a child out without destroying it - it still belongs to the
panel until it is added elsewhere. Brushes, pens, styles and templates assigned to an element's properties belong to the element from then on.

Code that runs in every frame (`MeasureCore`, `ArrangeCore`, `Draw`, a poll) must not give a field a new object with `=` (`this.items = new List<Row>()`): `=` never
destroys the old value, so every frame leaves one more list behind until the element goes (a `TreeView` did this in `Flatten` - 1 KB a frame, in spark 12 KB
a frame). Fill the list that is there again (`items.Clear()`), `replace this.items = new List<Row>()`, or keep what is made once. A native program built with
`--stats` and run with `FIRE_STATS=classes` names the classes that pile up ([forge](../tools/forge.md)).

### Leaks found so far, and how to avoid them

Every one of these was a field or an outer variable that got a new object with `=` in code that runs again and again:

| Where | What leaked | Now |
| --- | --- | --- |
| `FlowPanel.Flow` (Measure and Arrange of every frame) | a new `Pieces` list with all its `FlowPiece` objects and their substrings, twice a frame | `Pieces.Clear()` |
| `TreeView.Flatten` | a new list of rows per frame | the list is filled again |
| `ItemsControl` row cache (`DropRows`) and `CollectionView.Refresh` | new lists at every change of the row count or of the source - one per appended line in a log | `Clear()` and refill |
| `Element.ClearStyle`, `Panel.Clear`, `TreeView.Clear`, `ComboBox.Clear`, `Stepper.Clear`, `ToolStripTreeComboBox.ClearTree` | `Clear` replaced the list by an empty one and left the old one with what it owned (`TreeView.Clear` now also destroys the nodes it owns) | the list is cleared in place |
| `ItemsControl.Clear`/`Remove`/`SetItems`, `ComboBox`, `Stepper`, `TreeView.Clear`, `TreeNode.Clear`, `MenuItem.Clear`, `TabItem.SetContent`, `TabControl.Remove`, `Panel.Clear`, the setters of the docking panes, `PropertyGrid.Clear` | `Items.Clear()`, `Menu.Items.Clear()`, `Children.Clear()` or a new list took the rows, items and nodes out and left them behind - they belonged to the control and nobody else destroyed them (spark: the recent files, the menus of the assistant, the tree of the debugger) | the control destroys what it owns, see below |
| `PropertyItem.SetChoices` | a new `Choices` list with `=` at every change | the list is built first, then `replace` |
| `CodeEditor.Language` / `Lexer` | every switch of the language made a lexer (the lexer of fire holds two sets of words) and kept the old one: about 5 KB a switch | the editor destroys the lexer it made; one given with `Lexer` stays the program's |
| `Dialogs.FileList.Draw`, `AddressBar.Draw`, `FileDialog.ShowFolder`, marking | a brush and two lists for each frame of an open file dialog, new `Marks`/`Paths` lists, and the rows of every folder that was left (3 KB a navigation) | `replace`, lists filled again, the rows of the folder before go when the list shows the new ones |
| the drop-down list of a `ComboBox`, the suggestions of an `AutoSuggestBox`, the find bar, completion and hover boxes of the code editor, the overflow popup of a tool strip | `Root.ShowPopup` gave them to the root, which kept them after the element went (a list, its rows and its scroll bar for each box that was opened once) | a popup that stays (`transient: false`) and belongs to its owner stays with it, and `Forget` closes it with the element |
| spark: tool strips of the tool windows and of the editor | `Page.Remove(strip)` only takes the strip out, it stays owned by the page - every rebuild of a toolbar left the old one with its buttons and lambdas | `Remove`, then `delete strip` |

### Clearing destroys only what the control owns

`Clear`, `Remove`, `SetItems` and a new `ItemsSource` of a list control, a combo box, a stepper, a tree, a menu row, a panel and a tab control destroy the items,
rows, nodes and pages **that the control owns** - never an object that belongs to somebody else. An object that was given with `Add` (or made with `new` inside
the control, or handed over with `UI.M.Own(this, x)` / `x.TakeTo(this)`) belongs to the control; an object that the program put into the list itself (`list.Items.Add(x)`,
a model list shown with `ItemsSource`) is still the program's and is only taken out.

| Control | Takes out | Destroys (if it owns it) |
| --- | --- | --- |
| `ListBox`, `ListView`, `ItemsControl` | `Remove(item)`, `Clear()`, `SetItems(list)`, `ItemsSource = other` | the item (not while it is still elsewhere in the list - duplicates - or in the list that is shown now), the rows built for it, the old list of the control |
| `ComboBox`, `Stepper` | the same | the same; `Clear` closes the drop-down first and sets the selection to -1 |
| `TreeView`, `TreeNode` | `Clear()` (the nodes, recursively) | the nodes and their children; foreign children are taken out (`Parent = undefined`) and stay alive |
| `MenuItem` (a menu or submenu) | `Clear()` | the rows made with `Add` |
| `Panel` and the containers | `Clear()` | the children that belong to the panel (`Add` gave them); `Remove(child)` still never destroys |
| `TabControl`, `TabItem` | `Remove(index, destroy)`, `SetContent` | the page or content the tab owns |
| `PropertyGrid`, `ToolStripTreeComboBox`, `SplitPanel`, `DockPane` and `DockWindow` setters | `Clear`, `ClearTree`, `SetContent`, `SetStatusBar` | the items, rows and contents they own |

Two details: the control that was made with its own list keeps that first list (`ItemsSource = other` shows another list but does not destroy the home list, which
the markup falls back to when a binding has no value); and `Clear` on a list that belongs to somebody else (`ItemsSource`) only lets go of it - the program clears its
own list. The helpers are `UI.M.Owns(owner, list, item)`, `UI.M.Leaving(owner, old, keep)` and `UI.M.Destroy(owner, doomed)`.
`tests/cases/native/5496` checks that what is not owned survives, `5497` that the memory stays flat with the rounds.

### Families checked for growth

Each was run 1000 times (native, `--toolchain gcc`; the resident memory before and after, after a warm-up of 100 rounds): open and close, then paint. Numbers are KB
over 1000 rounds; "ids" is the number of ids of framebuffers the graphics bridge handed out (see below).

| Family | Growth | Remark |
| --- | --- | --- |
| popup (`ShowPopup` / `ClosePopup`) | 72 KB, 1 id | within the noise of the allocator |
| context menu with submenu and tool tips | 40 KB, 1001 ids | one framebuffer per open menu |
| menu bar, opening and closing menus | 48 KB, 2001 ids | the same |
| tool tips | 0 | one `ToolTipPopup`, deleted by `HideToolTip` |
| scroll bars | 0 | checked, no growth |
| tab headers and overflow | 0 (251 ids) | checked, no growth |
| text field with its built-in context menu | 44 KB, 1001 ids | checked, no growth |
| combo drop-down | 0 | the list is made once; stays with the box now |
| status bar, title bar | 0 | checked, no growth |
| dialog window (create, paint, destroy) | 32 KB, 2001 ids | the ids only |
| file dialog (marks, filters, folders, repaint) | was 3 KB per round | fixed, `tests/cases/native/5499` |
| code editor, language switch | was 5 KB per switch | fixed, `tests/cases/native/5498` |
| combo, suggestions and find bar of elements that go | was 4 KB per element | fixed, `tests/cases/native/5501` |

The tables of framebuffers and renderers of the graphics bridge never reuse an id (8 bytes per id and table, unlike brushes and pens, whose slots are reused). The
ids go up with a popup, a menu, a dialog or a resize that makes a new surface - never with a frame - so a window that is used all day grows by a few bytes per menu
opened; that is why they stay as they are.

Rules that came out of this:

- **A field that is rebuilt**: `list.Clear()` and fill again - never `this.list = new List<T>()` outside the constructor. If the old list may still be held elsewhere,
  `replace this.list = new ...` (destroys the old one when the holder owns it). `Clear()` destroys what the list owns (items added with `new` or `take`); a default list
  does not own objects that already belong to somebody else.
- **`Remove` does not destroy**: after `panel.Remove(child)` the child is still the panel's. If it is not added elsewhere, `delete child`.
- **Temporaries are fine**: `var pen = new Pen(...)` in `Draw` is destroyed at the end of the block. It used to cost an id of the pen table in the graphics bridge, which was
  never given back (8 bytes a pen and brush; at a TreeView of 50 rows that were 5 pens a frame) - the slots of destroyed brushes and pens are reused now, and an id carries a
  use counter, so an id kept longer than its object stays invalid and never reaches the next object in its slot ([graphics](../graphics/README.md)).
- **Look for it** with `spark --play steps.txt` and the step `frames <n>` ([spark](../tools/spark.md)): it repaints the whole window n times and prints the bytes a frame (a
  frame of an idle program should cost 0, the noise is a few dozen bytes); `tests/cases/native/5491` and `5492` and the leak cases next to them do the same for the
  families (items, trees, strips, tabs, text, markdown, docking). In a single-file program `FIRE_STATS=classes` names the classes that pile up.

The root does **not** own the framebuffer and the window it gets - keep them in variables of their own. `new UI.Root(fb, new Window(fb, "x"))`
fails: the window made inside the call belongs to that statement and is destroyed right after it (a `DestroyedException` at the first cycle).

## Drawing only what changed

`Update()` (and so every cycle) paints only when something changed, and only the area that changed - an idle window costs almost nothing. The
program keeps no books: the root watches the fields of every element with a [probe](../language/16-probes-and-reflection.md) (only a write that
really changes a value reports) and polls what does not live in fields: bindings, triggers, styles, templates, the number of list items and the
pointer state of the elements.

- A change inside one element (text, colour, hover) repaints that element's area. If an element moves or changes its size, everything is laid
  out and painted anew.
- Changes of the theme, the window size or a font repaint everything.
- Changes **inside** a brush, pen, geometry or picture are not seen (a `SolidBrush` whose `Color` is changed): call `element.Invalidate()` (or
  `ui.Invalidate()`), or assign a new brush. A `DrawingCanvas` with `Continuous = true` paints in every cycle.
- `ui.Draw()` paints everything. `ui.PartialPresent` (on) lets the window show only the changed area.
- Own elements start `Draw` with `if (!this.NeedsDraw(root, ax, ay)) { return }` and report changes that are not fields with `Invalidate()`.
- `Update()` returns true when it painted; a pass that only arranged (a size that changed nothing) returns false. A window that is repainted in every cycle with nobody
  touching it has something that asks for it in every cycle: `ui.OnInvalidate = func (any source, string what) on app => { ... }` hears every request with the element
  and what changed (`Invalidate`, the name of a field, `Root.Invalidate`) - a program's trace counts them by source (spark: `FIRE_SPARK_TRACE`, [spark.md](../tools/spark.md)).
  `ui.ElementCount()` counts the tree of the interface, for a trace that asks whether it grows.

## Fonts

Every element has `Font` (a name, `""` = the font of the element around it) and `FontSize` (pixels, `0` = inherited). A font on a panel applies to
everything in it; `ui.Theme.Font` and `ui.Theme.FontSize` are the last fallback - the root sets them to the font of the system. Names are those of
[`Fonts.Get`](../graphics/fonts.md): `"8x14"` and `"8x8"` (the built-in bitmap fonts), a font added with `Fonts.Add(new Resource("fonts/X.ttf"))`,
or one installed on the system; an unknown name gives the console font.

A TrueType font is drawn hinted, gamma-correct, kerned and shaped, with fallback fonts for the characters it lacks (CJK, symbols, Hebrew and Arabic in the right
order - [fonts](../graphics/fonts.md#text-quality)). `Element.Ligatures` (default `true`) turns the ligatures of the font off for an element's text - the
`CodeEditor` has them off, so that code shows every character as typed. The text fields (`TextBox`, `TextArea`, `CodeEditor`) move the caret and delete by
**grapheme clusters** (`Graphemes.Next`/`Previous`): a letter with its combining marks, a pair of surrogates or an emoji sequence is one step.

```fire
#import "ui"

var fb = new Framebuffer(320, 120)
var win = new Window(fb, "Fonts")
var ui = new UI.Root(fb, win)
var title = new UI.Label("Settings", 12, 8)
title.FontSize = 24                       // the same font, larger
var hint = new UI.Label("Esc closes", 12, 50)
hint.Font = "8x8"                         // a bitmap font
ui.Add(title)
ui.Add(hint)
ui.Run()
```

Own elements measure and draw text with `element.TextWidth(root, text)`, `element.TextHeight(root)` and `element.DrawString(root, x, y, text, brush)`.

## Colours

A colour is an `int` (`r + g*256 + b*65536 + a*16777216`): `UI.Color.Rgb(r, g, b)` makes an opaque one, `UI.Color.Transparent()` the transparent
one. Elements are painted with brushes and pens: `new SolidBrush(UI.Color.Rgb(200, 60, 60))`, `new Pen(color, width)`. `undefined` in a property means:
take the colour of the theme.

## Limits

- No animations; rows built by an `ItemTemplate` are for display only (they take no input).
- Touch knows one finger (no pinch, no two-finger scrolling, no long press, no fling); the menu bar opens with mouse and finger only.
- Several roots on one framebuffer paint over each other.
- The joystick repeat counts cycles, not time.
