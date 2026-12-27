# Tabs, splitters, property grids, tables, progress

All of them can be written in [markup](markup.md#elements-and-properties) as well (`<TabControl>` with `<TabItem>`s, `<SplitPanel>` with two elements,
`<PropertyGrid SelectedObject="{Binding ...}">`, `<DataGrid>` with `<DataGridColumn>`s, `<ProgressBar>`), with their events bound to handlers.

The controls an editor or a tool is made of: pages with tabs (`TabControl`), two panes with a splitter (`SplitPanel`), the properties of an object
(`PropertyGrid`), a table that can be edited (`DataGrid`) and a progress bar (`ProgressBar`). They are part of `#import "ui"`; the documents in the centre of
a dock manager build on the `TabControl` ([docking](docking.md#documents)).

```fire
#import "ui"

class Part {
    [Category "Layout"]
    int Width = 40
    [Category "Look"]
    string Title = "box"
    [Category "Look"]
    bool Visible = true
}

var fb = new Framebuffer(640, 360)
var win = new Window(fb, "Workbench")
var ui = new UI.Root(fb, win)
var split = new UI.SplitPanel(true, 0, 0, 640, 360)
split.MinFirst = 200
var tabs = new UI.TabControl()
tabs.AddTab("main.fire", new UI.TextArea("// code", 0, 0, -1, -1), true)
tabs.AddTab("Output", new UI.Label("ready"))
split.SetFirst(tabs)
var grid = new UI.PropertyGrid()
grid.SetObject(new Part())
split.SetSecond(grid)
split.Position = 420
ui.Add(split)
ui.Run()
```

## TabControl

```xml
<TabControl OnClosing="Closing">
  <TabItem Header="main.fire" CanClose="true"><TextArea Text="..."/></TabItem>
  <TabItem Header="Output"><Label Text="ready"/></TabItem>
</TabControl>
```

Pages with tabs on top; one page is shown at a time.

| Member | Meaning |
| --- | --- |
| `AddTab(header, content, canClose = false)`, `Add(tab, at = -1)` | a page (`UI.TabItem`: `Header`, `Content`, `CanClose`, `IsDirty`, `IsPinned`, `ToolTip`, `Tag`); it belongs to the control |
| `SelectedIndex`, `SelectedTab`, `Select(i)`, `SelectNext(backwards)` | the page shown (setting `SelectedIndex` from outside works like `Select`) |
| `Close(index)` | as the close button: `OnClosing` may keep the page, then `OnClosed`, then it is destroyed |
| `Remove(index, destroy = true)` | takes the page out without asking |
| `Move(from, to)` | another order (the selection goes with its page) |
| `AllowReorder` (true) | tabs are dragged to another place |
| `Shortcuts` (true) | Ctrl+Tab / Ctrl+Shift+Tab and Ctrl+PageDown/PageUp go through the pages, Ctrl+W and Ctrl+F4 close the selected one - wherever the focus is inside the control |
| `HandleKey(key, mod)` | the same keys for a program that wants them from elsewhere (`root.OnKeyPreview`) |
| `AllowPin` (false), `SetPinned(tab, pinned)`, `PinnedCount()` | pinned pages: they stay before the others (`Add` and dragging keep them there), a pinned tab shows a pin (a click on it unpins the page), the others that can be closed show the pin button while the pointer is on them |
| `OnSelect`, `OnClosing` (`lambda<UI.TabItem>` -> `bool`), `OnClosed`, `OnReorder` (`lambda<int, int>`), `OnPin` (`lambda<UI.TabItem>`) | the hooks |
| `MaxTabWidth` (220), `ShowBorder`, `FillContent` (true: the pages lose their fixed size and fill the control) | the look |
| `MostRecentOrder` (true), `RecentTabs()` | Ctrl+Tab goes through the pages in the order they were last used: while Ctrl is held, every Tab goes one further (Shift+Tab back); letting Ctrl go makes the page reached the last used one. A closed page gives way to the one used before it. false: in the order of the tabs |

A tab that can be closed has an x; one with unsaved changes (`IsDirty`) shows a dot instead, and the x while the pointer is on it. The middle button closes
a tab as well. Tabs that do not fit go into the menu of the button at the right end; the selected tab is always visible. With the focus on the tab row,
Left/Right/Home/End select. The tooltip of a tab is `TabItem.ToolTip`.

The short keys inside the control come from `Element.PreviewKey(root, key, mod)`: the root asks the focused element and the elements around it, from the inside
out, before the focused element gets the key (after `root.OnKeyPreview`) - any container can take keys this way.

## SplitPanel

Two panes and a splitter that the user drags: `new UI.SplitPanel(horizontal = true)` puts them side by side (a vertical splitter), `false` one above the other.

| Member | Meaning |
| --- | --- |
| `SetFirst(element)`, `SetSecond(element)`, `Add(e)` | the panes (they belong to the panel; the one before is destroyed); `Add` fills the first, then the second |
| `Position` (-1) | the length of the first pane in pixels; -1: `Ratio` (0.5) of the room |
| `MinFirst`, `MinSecond` (40) | the least each pane keeps while the splitter is dragged or the panel shrinks |
| `KeepRatio` | a drag changes `Ratio` instead of `Position`: the panes keep their shares when the panel is resized |
| `SplitterSize` (5), `OnSplitterMoved`, `MoveSplitter(pos)` | the bar, the hook after a move, a move from code |

A double click on the splitter puts it back to `Ratio`. The pointer shows the arrows of the direction over the splitter.

## PropertyGrid

The properties of one object or of several, grouped by category, with an editor in every row.

| Member | Meaning |
| --- | --- |
| `SetObject(target)`, `SetObjects(targets)` | the public fields and properties of the kinds `int`, `float`, `bool`, `string` and `Brush`, and of the enums the grid knows (those of ui - `HAlign`, `VAlign`, `Dock`, `Cursor`, `SelectionMode`, the flag enum `Anchor` - and the ones added with `UI.PropertyGrid.AddEnumType("App.Mode", App.Mode.Values(), flags)`), read by reflection; `[Category "..."]`, `[Description "..."]` (the tooltip of the row) and `[Browsable false]` are read from the attributes. Several objects: what they have in common; a value that differs shows `(mixed)`, an edit sets it in all |
| `AddText`, `AddNumber`, `AddInteger`, `AddBool`, `AddColor (category, name, target, member = name)` | an item (`UI.PropertyItem`) of the program; `member` may be a path `a.b` |
| `AddEnum(category, name, target, choices)` | a choice of values: an array (`UI.HAlign.Values()`) or a `List` |
| `AddFlags(category, name, target, choices)` | the members of a flag enum: a check box for each choice that is not `None` (`UI.Anchor.Values()`; the value is the checked ones combined with `\|`). Choices that are texts (`["Top", "Left"]`) work on a text value: the checked names joined with `, ` |
| `AddCustom(category, name, target, editor)` | a row with an editor of the program: `editor` is a `lambda<UI.PropertyItem>` that makes the element |
| `EditorFor` | a hook for every row: `lambda<UI.PropertyItem>` that gives an element, or `undefined` for the built-in editor |
| `OnChanged` | after every edit (`lambda<UI.PropertyItem>`); `PropertyItem.OnChanged` for one item |
| `Categorized` (true), `Toggle(category)`, `NameWidth` (120) | groups (a click on a heading folds it), or one list sorted by name; the column of names (the line between the columns can be dragged) |
| `Find(name)`, `RowOf(item)`, `Clear()` | the items and their rows |

A `PropertyItem` has `Name`, `Category`, `Description`, `Kind` (`UI.PropertyKind`: `Text Number Integer Bool Enum Color Custom Flags`), `Targets`, `Member` - or
`Getter`/`Setter` (lambdas) instead -, `ReadOnly`, `Decimals` (a `Number` with this many digits), `GetValue()`, `SetValue(v)`, `Mixed()`. The editors: a text
field (an edit goes in with Enter or when it loses the focus; a number that is none goes back to the value), a check box, a combo box, check boxes side by side (`UI.FlagsEditor`, `BoxOf(name)`), a colour as `#RRGGBB`
with a swatch (the value is an `int[32]` `0xRRGGBB` or a `SolidBrush`). A value that changes elsewhere shows at the next layout.

## DataGrid

A table that can be edited, with virtual rows: only the rows that can be seen are drawn, with a fixed row height - a hundred thousand rows scroll like ten.

| Member | Meaning |
| --- | --- |
| `AddColumn(header, member, width)`, `InsertColumn(column)` | a column (`UI.DataGridColumn`: `Header`, `Member` - a path, "" the row itself -, `Width`, `MinWidth`, `ReadOnly`, `Sortable`, `Kind` - `UI.ColumnKind.Auto` (the kind of the value there), `Text`, `Number`, `Integer`, `Bool` (check boxes) -, `Format` - a `lambda<any>` giving the text of a value, `Icon` - a `lambda<any>` giving a `UI.Geometry` (a glyph of a font of icons) for a value, drawn 16 px big and centred instead of the text, in the colour of `IconBrush` (a `lambda<any>` giving a `Brush`; selected rows and `undefined`: the colour of the text); both only in code, not in markup); in markup `<DataGridColumn Header="..." Member="..." Width="..." Type="Integer"/>` |
| `Add(row)`, `ItemsSource` | the rows: objects of the table, or a list of the program (it stays its owner's) |
| `Sort(columnIndex, descending = undefined)`, `SortDescending` | sorted by the values of the column (a stable sort; a click on the header, again: the other way); `OnSort` (`lambda<UI.DataGridColumn, bool>`): the program puts its list in order itself |
| `SelectedIndex`, `SelectedItem`, `CurrentColumn`, `RowAt(display)`, `Select(i)`, `OnSelect` | the selection (as shown) |
| `BeginEdit(row, columnIndex)`, `CommitEdit()`, `CancelEdit()`, `IsEditing` | editing in place |
| `OnCommit` (`lambda<any, UI.DataGridColumn, any>` -> `bool`), `OnCellEdited` (`lambda<any, UI.DataGridColumn>`) | refuse a value, hear of a change |
| `RowHeight` (-1: from the font), `Refresh()` | the look; after a change inside the rows |

F2, Enter or a double click on a cell opens a text field over it; Enter or leaving it takes the text, Escape drops it, Tab goes on to the next cell. The text
becomes a value of the kind the cell had (a whole number, a number, `true`/`false`, a text) - one that is none of that kind is dropped. A column of truth values
shows check boxes; a click or Space toggles them. The line at the right of a header resizes its column. Up/Down/Page Up/Page Down/Home/End go through the rows,
Left/Right through the cells.

## ProgressBar

`new UI.ProgressBar(value)` shows `Value` between `Minimum` (0) and `Maximum` (100); `ShowText` writes the percentage in it. `IsIndeterminate` makes a piece run
along the track (`IndeterminateWidth`: its length in percent of the track, `Speed`: pixels per cycle) while the length of the work is not known - the bar asks for a
new picture in every cycle while it is visible. `Background` is the track, `Foreground` the bar. (`ToolStripProgressBar` of `ui.docking` is the small one of the
tool strips.)

## Tests

`packages/ui/testing/controls_tests.fire` (`forge test packages/ui/ui.fireproj`, also `--engine native`): roots without a window driven by `Dispatch`, and
pictures of the root compared pixel by pixel with `packages/ui/testing/references/*.png` (`FIRE_UPDATE_REFERENCES=1` writes them anew; a picture that differs
is written next to it as `*.actual.png`). Run them with `FIRE_SYSTEM_THEME=off`, so that the font of the desktop stays out.
