# Menus, tool bars, popups and tooltips

![A menu bar with an open menu and a tool bar](../images/ui-menus.png)

```xml
<!-- Editor.fxml -->
<Window Class="Editor" Title="Editor" Width="480" Height="260">
  <DockPanel Width="480" Height="260">
    <MenuBar Name="menu" DockPanel.Dock="Top">
      <Menu Header="File">
        <MenuItem Header="New" Icon="File" Shortcut="Ctrl+N" OnClick="NewFile"/>
        <MenuItem Header="Open..." Icon="Folder" Shortcut="Ctrl+O" OnClick="OpenFile"/>
        <MenuItem Header="Recent">
          <MenuItem Header="notes.txt"/>
          <MenuItem Header="todo.md"/>
        </MenuItem>
        <MenuSeparator/>
        <MenuItem Header="Word wrap" Checkable="true" IsChecked="true" OnClick="ToggleWrap"/>
        <MenuItem Header="Print" Enabled="false"/>
        <MenuSeparator/>
        <MenuItem Header="Exit" Icon="Close" OnClick="Quit"/>
      </Menu>
      <Menu Header="Edit">
        <MenuItem Header="Undo" Shortcut="Ctrl+Z"/>
      </Menu>
      <Menu Header="Help">
        <MenuItem Header="About"/>
      </Menu>
    </MenuBar>
    <ToolBar DockPanel.Dock="Top">
      <Button Text="New" Icon="Add" Width="-1" OnClick="NewFile"/>
      <Button Text="Open" Icon="Folder" Width="-1" OnClick="OpenFile"/>
      <Separator/>
      <Button Icon="Home" Width="30"/>
    </ToolBar>
    <TextArea Name="text" Width="-1" Height="-1" Margin="4" WordWrap="true"/>
  </DockPanel>
</Window>
```

```fire
#include "Editor.fxml"

class EditorWindow : EditorBase {
    public override undefined NewFile(any sender) { this.text.SetText("") }
    public override undefined OpenFile(any sender) { print("open ...") }
    public override undefined ToggleWrap(any sender) { this.text.WordWrap = !this.text.WordWrap }
    public override undefined Quit(any sender) { this.Window.Close() }
}

var window = new EditorWindow()
window.Run()
```
<!-- shot: window.UIRoot.Tick();; window.menu.Open(window.UIRoot, 0) -->

## Menu bar and menus

| Markup | Code | Meaning |
| --- | --- | --- |
| `<MenuBar>` | `new UI.MenuBar()` | the bar with the menus of the top level |
| `<Menu Header="File">` | `bar.Add(new UI.MenuItem("File"))` | a menu of the bar |
| `<MenuItem Header="Open" OnClick="Open"/>` | `menu.Add(new UI.MenuItem("Open", func () => { ... }))` | a row with an action (in markup a handler of the code-behind) |
| nested `<MenuItem>` | `item.Add(new UI.MenuItem(...))` | a submenu |
| `<MenuSeparator/>` | `menu.Add(UI.MenuItem.Separator())` | a line |
| `Shortcut="Ctrl+O"` | `item.Shortcut = "Ctrl+O"` | the short key: shown on the right, and the key runs the row of a `MenuBar` of the window (below) |
| `Checkable`, `IsChecked` | the same | a check mark; a click toggles it before the action runs |
| `Radio="true"` | `item.Radio = true` | a choice of one: a dot instead of the check mark; a click checks the row (a checked one stays checked) and unchecks the other radio rows of the menu between the same separators (`UI.MenuItem.CheckRadio(rows, chosen)` does the same in code) |
| `OnOpen="Fill"` | `item.OnOpen = func () => { ... }` | called right before the submenu of the row opens (a menu of the bar too): it may fill `item.Items` anew - a list that changes (what is installed, the files of a folder). A row with it is a submenu while it has no rows yet; it opens only when it has rows after the call |
| `Enabled="false"` | `item.Enabled = false` | greyed, cannot be chosen |
| `ToolTip="Writes the file"` | `item.ToolTip = "Writes the file"` | a hint next to the row ([tooltips of menu rows](#tooltips)); `{I18n spark:menu.save.tip}` as for `Header` |
| `Icon="Folder"` | `item.Icon = UI.Icons.Folder()` | a symbol in a column on the left (16 px, in the colour of the text): a name of `UI.Icons`, path data or `{Expr ...}` giving a `UI.Geometry` |

**Headings and indent (a tree in one menu).** `item.Heading = true` makes a row a heading: bold (the bold face of the menu's font - "<font> Bold" - where the system has one, else the synthetic bold of the renderer, `Renderer.TextBold`; the width of the menu counts it), not to be chosen - the pointer and the keys (Up/Down,
Home/End, access keys) pass it by - and `item.Indent = 1` moves the header of the rows below it to the right (14 pixels per step). A flat menu with
headings and indented rows reads like a tree without submenus (code only; `item.Selectable()` tells whether a row can be chosen). The toolstrip box
[`ToolStripTreeComboBox`](docking.md#toolstrips) shows such a menu as the list of a combo box.

**Symbols.** As soon as one row of a menu has an `Icon`, the menu gets a column for the symbols on its left (36 instead of 28 pixels); rows without
one keep their text in line with the others. A checked row with a symbol shows the symbol framed in the accent instead of the check mark. Any
`UI.Geometry` does: the shapes of `UI.Icons` (`UI.Icons.Folder()`, `UI.Icons.Home()`, ...), a glyph of the icon font (`UI.Icons.Glyph("FileCode")`,
undefined where the font is missing) or one of an application (spark gives its menus the symbols of its tool bars: `SparkApp.Icons.Save()`).

**Short keys.** A row of a menu bar with a `Shortcut` runs (as if chosen) when its key is pressed anywhere in the window: `Ctrl+S`, `Ctrl+Shift+N`,
`Alt+F4`, `F5`, `Del`, `Ctrl++` (`UI.Shortcut.Matches(text, key, mod)`; Ctrl means Cmd on a Mac as well; letters, digits, F1-F12, Del, Ins, Home, End, PgUp,
PgDn, Enter, Esc, Tab, Space, Backspace and the arrows). Only keys with Ctrl or Alt and the function keys are looked up, so a letter typed into a text field stays
a letter; rows that are disabled (or in a disabled menu) do not run; the elements around the focus (`PreviewKey`) and `ui.OnKeyPreview` get the key first. A bar
registers itself with its root when it is drawn (`Root.RegisterShortcuts`).

A click on a title opens its menu; while a menu is open, moving the pointer over another title switches to it. In a menu, Up/Down (Home/End) move, Right opens a
submenu, Left closes it, Enter chooses, Escape closes. `bar.Open(root, index)` opens a menu from code.

**The keyboard.** A `_` in a header marks its **access key** (`"_File"`, `"Save _As..."`; `"__"` is an underscore): **Alt** and the key opens that menu
of the bar, **F10** opens the first one (and closes an open one); a menu opened so has its first row chosen and its access keys underlined (they are also
underlined while Alt is held). In an open menu the access key of a row chooses it (a submenu opens with its first row), **Left/Right** at the top level
(or Right on a row without a submenu) go to the menu before/after it, around the ends. `UI.MenuItem.Label()` is the header without the marks,
`AccessKey()` the key.

Menus lie on **acrylic** - what is behind them, blurred and tinted - with a fine shadow ([appearance](windows.md#corners-shadows-glass-and-acrylic)).

## Context menus

A list of `MenuItem`s in an element's `ContextMenu` appears on a right click on the element or on any element inside it:

```fire
#import "ui"

var fb = new Framebuffer(300, 160)
var win = new Window(fb, "Context menu")
var ui = new UI.Root(fb, win)
var area = new UI.TextArea("Right-click me", 10, 10, 280, 140)
var items = new List<UI.MenuItem>()
items.Add(new UI.MenuItem("Copy", func () => { area.Copy() }))
items.Add(new UI.MenuItem("Paste", func () => { area.Paste() }))
items.Add(UI.MenuItem.Separator())
items.Add(new UI.MenuItem("Select all", func () => { area.SelectAll() }))
area.ContextMenu = items
ui.Add(area)
ui.Run()
```

Without a menu of your own a text control shows the edit menu (Undo ... Select all); one that is read-only (a log) has *Copy all* below them, which copies the
whole text without selecting it first.

`ui.ShowMenu(items, x, y)` opens such a menu anywhere (it returns the `UI.MenuPopup`). `element.SetContextMenu(holder)` takes the rows of one `MenuItem`
(its submenu) and keeps the holder - what the markup does:

```xml
<TextArea Name="area" Text="Right-click me" ToolTip="Notes">
  <ContextMenu>
    <MenuItem Header="Copy" OnClick="Copy"/>
    <MenuItem Header="Paste" OnClick="Paste"/>
    <MenuSeparator/>
    <MenuItem Header="More">
      <MenuItem Header="Select all" OnClick="SelectAll"/>
    </MenuItem>
  </ContextMenu>
</TextArea>
```

`<ContextMenu>` may stand in any element of the interface (whatever it contains otherwise - a `Button` or a `TextArea` has no other children, a `Border` keeps
its one child); it holds `MenuItem`s and `MenuSeparator`s as a `Menu` does.

## ToolBar

A horizontal row of buttons and separators (a `StackPanel` with spacing 2 and padding 3). In markup it holds `Button`s and `Separator`s; in code
`bar.AddButton("Save", func () => { ... })` returns the button, `bar.AddSeparator()` adds a line.

Tool strips that can be dragged to the edges of the window, with an overflow menu, and a status bar come with
[`ui.docking`](docking.md#toolstrips).

## Popups

Anything can float above the interface:

| Call | Meaning |
| --- | --- |
| `ui.ShowPopup(popup, x, y, transient = true, owner = undefined)` | shows the element at (x, y), drawn last and hit first; `transient`: it is destroyed when it closes |
| `ui.ClosePopup(popup)`, `ui.CloseAllPopups()`, `ui.IsPopup(popup)` | closing |
| `element.PopupOutside(root, px, py)` | called for a click outside; by default the popup closes (and the click is used up if it hit `owner`) |
| `element.GrabsKeys = true` | the popup gets the keys first while it is on top |

Menus, the list of a `ComboBox` and the suggestions of an `AutoSuggestBox` are such popups. A popup has the rounded corners of
`theme.PopupRadius` and casts a shadow.

## Tooltips

Every element can have a short hint: `button.ToolTip = "Saves everything"`, in markup `<Button Text="Save" ToolTip="Saves everything"/>`. When the pointer rests on the element
for half a second, the text appears below the pointer; a child without a tooltip shows its parent's. It takes no input and goes
when the pointer moves to another element, a button is pressed, the wheel turns or a key is pressed. The time comes from `ui.Clock` (see
[double clicks](input.md#double-clicks)), else from the cycles.

**Tooltips of menu rows.** A row of a menu has `MenuItem.ToolTip` (markup `<MenuItem Header="Install" ToolTip="Installs the library into the package store"/>`, also on a `<Menu>`
that is a submenu row; `""` = none). When the pointer rests on the row in an open menu - the menu of a bar, a submenu or a context menu - for half a
second, the text appears below the row (above it when the window has no room below), at the left of the headers. The keyboard's choice (Up/Down, Right into a submenu)
shows it after the same delay. The menu stays open and keeps its choice: the tooltip takes no input - the pointer over it is over the row of the menu under it -
and it goes when the pointer moves to another row or out of the menu, with a click or a key, and when the menu closes. A separator has none; a disabled row may have one
(it can say why). The titles of the menu bar itself have none.
