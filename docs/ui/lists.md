# Lists and trees

`ListBox`, `ListView` (a list with columns) and `TreeView` show many items, scroll, select with keyboard, mouse and finger, and report a double
click or Enter as *activation*. Their items can come from the element itself, from a list of the program or from a sorted and filtered view of one.

![A ListView bound to a list, and a TreeView](../images/ui-lists.png)

```xml
<!-- People.fxml -->
<Window Class="People" Title="People" Width="560" Height="260">
  <Grid Width="560" Height="260" Columns="*, 180">
    <ListView Name="table" Grid.Column="0" Width="-1" Height="-1" Margin="8" ItemsSource="{Binding People}" OnActivate="ShowPerson">
      <Column Header="Name" Member="Name" Width="140"/>
      <Column Header="Born" Member="Born" Width="60"/>
      <Column Header="Known for" Member="Field" Width="-1"/>
    </ListView>
    <TreeView Grid.Column="1" Width="-1" Height="-1" Margin="0,8,8,8">
      <TreeNode Text="Computing" Expanded="true">
        <TreeNode Text="Languages" Expanded="true">
          <TreeNode Text="fire"/>
          <TreeNode Text="COBOL"/>
        </TreeNode>
        <TreeNode Text="Machines"/>
      </TreeNode>
      <TreeNode Text="Mathematics"/>
    </TreeView>
  </Grid>
</Window>
```

```fire
#include "People.fxml"

class Person {
    public string Name
    public int Born
    public string Field
    construct(string name, int born, string field) { this.Name = name; this.Born = born; this.Field = field }
}

class Model {
    public List<any> People = new List<any>()
}

class PeopleWindow : PeopleBase {
    public override undefined ShowPerson(any sender) { print("open " + this.table.SelectedItem.Name) }
}

var model = new Model()
model.People.Add(new Person("Ada Lovelace", 1815, "the first program"))
model.People.Add(new Person("Grace Hopper", 1906, "compilers, COBOL"))
model.People.Add(new Person("Alan Turing", 1912, "computability"))
model.People.Add(new Person("Edsger Dijkstra", 1930, "shortest paths"))
var window = new PeopleWindow()
window.SetDataContext(model)
window.Run()
```
<!-- shot: window.table.Select(1) -->

## Items

| Way | Markup | Code |
| --- | --- | --- |
| items of the element | `<Item>Ada</Item>` | `list.Add(item)`, `Remove(item)`, `Clear()`, `SetItems(list)` |
| a list of the program | `ItemsSource="{Binding People}"` | `list.ItemsSource = people` (`= undefined` lets go of it) |
| a sorted / filtered view | `View="ByName"` with a `<CollectionView Key="ByName" .../>` in the resources | `list.SetView(view, false)` |

- An **item** is any value: a text, a number or an object. The **list** that is shown owns its objects, the control owns no item itself: `list.Add(new Person(...))` and
  `list.Add(take person)` give the object to the list; `list.Add(person)` with an object that the caller keeps (a variable, a field, an object of somebody else)
  only refers to it - the caller has to keep it alive as long as the list shows it. `SetItems(list, own = true)` makes `list` the own list of the control (it goes
  with the control). `Remove`, `Clear` and `SetItems` act on the list that is shown and destroy what that **list owns** (what came in with `new` or `take`) - exactly what
  `List.Clear()` of the language does, see [ownership](../language/13-ownership.md) - never an object that belongs to somebody else: it is only taken out (see
  [ownership](README.md#ownership)). The same holds for `ComboBox`, `Stepper`, `DataGrid.Add` and `AutoSuggestBox.AddSuggestion`.
- **`ItemsSource`** shows a list that belongs to someone else (the control does not take it - except a list the call owns: `list.ItemsSource = new List(...)` or `list.ItemsSource = take mine`, also in a running window; that one belongs to the control and goes when another list is assigned): changes in it (items added or removed) appear by themselves.
  `Add`, `Remove` and `Clear` then work **on that list** - an item added with `new` or `take` goes to the list (its owner owns it, the control does not), `Clear` empties
  the list (it stays attached; the objects it owns are destroyed, the others are only taken out). Assigning another list shows that one; **`ItemsSource = undefined`**
  lets go of the source and shows the own list again - the one the control began with, with its items (the markup does this when a binding has no value). The
  own list is the only list the control owns, so `Clear` makes no ghost lists. After a change *inside* the items (a name changed) call `list.Refresh()`.
- **`DisplayMember`** names the property shown for an object; without it the item itself is shown as text.
- **`ItemTemplate`** (a [`DataTemplate`](styling.md#data-templates)) builds an element for every row; such rows are for display only.

## Selection and activation

| Member | Meaning |
| --- | --- |
| `SelectedIndex`, `SelectedItem`, `Select(i)` | the selected row (-1 / `undefined`: none); setting `SelectedIndex` from outside (also by a binding) acts like a selection. A probe on `SelectedItem` - a binding `{Binding SelectedItem.Name, ElementName=list}` - follows every change of the selection (`Select`, a click, a key, `SelectedIndex`, rows that change under it); `Select(0)` works before the first drawing (a view is built when it is first used) |
| `OnSelect` / `TakeChanged()` | the selection changed |
| `OnActivate` / `TakeActivated()`, `Activate()` | Enter, or a double click on a row |
| `OnContextMenu(row, holder)` (code) | a right click on a row selects it, then the program adds the rows of the menu to `holder` (`holder.Add(new UI.MenuItem(...))`); none added: no menu |
| `Count`, `Rows()` | the number of rows, the rows shown |
| `EnsureVisible(root, node)` | scrolls a row into view |

Keys: Up/Down, Home/End, Page Up/Down; at the first or last row Up/Down leave the list (the focus moves on). The mouse wheel scrolls, a finger
swipes.

## ListBox

The plain list. `new UI.ListBox(x, y, width, height)` (160 x 120 by default).

## ListView

A `ListBox` with columns and a header:

| Markup | Code | Meaning |
| --- | --- | --- |
| `<Column Header="Name" Member="Name" Width="140"/>` | `view.AddColumn("Name", "Name", 140)` | a column showing the property `Name`; width `-1`: the rest |

A click on a column header sorts by it (once more: the other way round) - the list itself, or with a `CollectionView` the view (`SortBy`).
`SortedBy` and `SortDescending` tell the state.

## TreeView

Nodes with children that open and close, with an arrow in front: to the right while a node is closed, down when it is open.

| Member | Meaning |
| --- | --- |
| `<TreeNode Text="..." Expanded="true">` nested | the nodes |
| `new UI.TreeNode("text", value)`, `tree.AddNode(node)`, `node.Add(child)` | in code: a node with a value of the program; `node.Bold = true` draws its text in bold (the bold face of the tree's font where there is one, else the synthetic bold of the renderer) |
| `node.Text`, `node.Value`, `node.Children`, `node.Parent`, `node.Expanded`, `Expand()`, `Collapse()`, `HasChildren()`, `Depth()` | the node |
| `Selected`, `SelectNode(node)` | the selected node (with `Multiple`: the *current* node, see below) |
| `OnSelect` / `TakeChanged()`, `OnActivate` / `TakeActivated()` | as with the lists; a double click also opens or closes the node |
| `node.Icon`, `node.IconOpen`, `node.Color`, `node.Faded` | a symbol of 16 pixels in front of the text (a `UI.Geometry`; `IconOpen`: another one while the node is open), the brush of the text and the symbol, `true`: drawn faint |
| `Indent` | pixels per level (16) |
| `Clear()` | removes all nodes; the nodes of the tree and the children of its nodes are destroyed when the tree (or the node) owns them (`Add`/`AddNode` gave them), a node that belongs to somebody else is taken out and stays; `node.Clear()` does the same for the children of one node |
| `TreeNode.Lazy`, `OnExpand(node)` (code) | `node.Lazy = true`: its children are not there yet - it has an arrow, and when it opens (a click, a key, `Expanded = true`) the tree calls `OnExpand` once, which adds them with `node.Add`; a node that gets none loses its arrow |
| `OnContextMenu(node, holder)` (code) | a right click on a row selects its node (see below for several selected), then the program adds the rows of the menu to `holder` (`holder.Add(new UI.MenuItem(...))`; `node` undefined next to the rows; no rows: no menu) |
| `NodeAt(root, px, py)` | the node of the row at a point - for the context menu and drag & drop |

Keys: Up/Down move, Right opens a node or goes to its first child, Left closes it or goes to its parent, Enter activates. A click on the arrow opens or
closes, a click on the row selects.

### Selecting several nodes

`tree.SelectionMode = UI.SelectionMode.Multiple` (`Single` is the default; in the markup `<TreeView SelectionMode="Multiple">`) lets the user select several nodes:

| Input | Selection |
| --- | --- |
| click | only that node (and the *anchor* of a Shift selection) |
| `Ctrl+click` (`Cmd` on a Mac) | the node joins the selection or leaves it |
| `Shift+click` | the rows from the anchor to the clicked one; `Ctrl+Shift+click` adds them to what was selected |
| `Shift+Up/Down/Home/End` | extend the selection from the anchor |
| `Ctrl+A` | every visible node - a key of the menu `Select All` of a program arrives only when it asks the tree: `tree.SelectAll()` |
| press on a selected node (of several) | the selection stays, so the whole selection can be dragged; the release without a drag makes that node the only one |
| right click | on a selected node the selection stays and the node becomes the current one; on another node that node is selected alone (as usual) |

| Member | Meaning |
| --- | --- |
| `SelectedNodes` | the selected nodes in the order of the tree (a copy; `Single`: the selected node, or none), `SelectedCount` |
| `Selected` | the *current* node: the one of the last click or key - what Enter activates and what a context menu is about; always one of `SelectedNodes` |
| `IsSelected(node)` | whether the node is selected |
| `SetSelection(list, current)`, `ToggleNode(node)`, `SelectRange(from, to, add)`, `SelectAll()`, `ClearSelection()`, `SelectNode(node)` | change the selection from code (`SelectNode`: only that node) |
| `OnSelectionChanged` | another set of nodes or another current node; `OnSelect` still means another *current* node only |

Nodes that a closed parent hides leave the selection (the current node stays). Without `Multiple` nothing of this applies
(`Ctrl`/`Shift` do nothing special; `SelectedNodes` has the selected node).

### Dragging nodes

`OnNodeDragStart(nodes)` - a drag starts on a node; `nodes` are the selected ones when the pressed node is among them, else only the pressed one; return the
`UI.DragData` (or `undefined`: no drag). `OnNodeDragOver(node, data)` says what a drop on `node` (`undefined`: next to the rows) would do
(`UI.DropEffect.None` refuses; `Move`, `Copy`; nothing returned: `Copy`), `OnNodeDrop(node, data)` takes it. While the pointer is over a node that a drop would take, its
row is framed (`DropNode`). Whether Ctrl is held (a copy instead of a move): `UI.Keyboard.Shortcut(root.Modifiers)`. The generic `OnDragStart`, `OnDragOver`
and `OnDrop` of [every element](input.md#drag--drop) work as well (with `NodeAt`); drops from other programs (files from the file manager) reach the same hooks.

While a drag (inside the window) is over the tree, two helpers work, in `Single` and `Multiple` mode alike:

| Member | Meaning |
| --- | --- |
| `DragAutoScroll` | `true` (default): near the top or bottom edge (about two rows) the tree scrolls, from 80 px/s at the inner border of that zone up to 600 px/s at the edge; it goes on while the pointer rests (the cycle of the root drives it). The drop target is asked anew after each step |
| `DragExpandDelay` | how long (time of `Root.ClickTime`: `Clock`, else 60 cycles per second) the pointer must rest on a closed node with children before it opens: a time value (`700ms`, `1.5s`, a `TimeSpan`) or milliseconds; it reads as milliseconds. Default 700, `0` switches it off |

Nodes that were opened by `DragExpandDelay` stay open when the drag ends or is cancelled (they are not closed again). Drags from other programs do not scroll or open nodes.

```fire fragment
tree.SelectionMode = UI.SelectionMode.Multiple
tree.OnNodeDragStart = func (List<UI.TreeNode> nodes) => { return new UI.DragData(nodes.Count + " items", nodes, "nodes") }
tree.OnNodeDragOver = func (UI.TreeNode node, UI.DragData d) => { return node != undefined && node.HasChildren() ? UI.DropEffect.Move : UI.DropEffect.None }
tree.OnNodeDrop = func (UI.TreeNode node, UI.DragData d) => { moveNodes(d.Value, node); return UI.DropEffect.Move }
```

## CollectionView

A view of a list: filtered, sorted and with a current item - without changing the list.

```xml
<Resources>
  <CollectionView Key="Adults" Source="{Binding People}" SortBy="Name" Filter="{Expr func (p) on this => { return p.Age &gt; 17 }}"/>
</Resources>
<ListBox View="Adults" DisplayMember="Name"/>
```

| Member | Meaning |
| --- | --- |
| `new UI.CollectionView(source)`, `Source` | the list it shows (replaceable) |
| `Filter` | `func (item) => bool` - true keeps the item |
| `SortBy("member", descending)`, `Descending` | sort by a property (stable) |
| `Comparer` | `func (a, b) => int` instead of a property |
| `Count`, `view[i]`, `Items` | the items of the view |
| `Current`, `CurrentItem()`, `MoveCurrentTo(index)`, `MoveCurrentToFirst/Last/Next/Previous()` | the current item; a list showing the view selects it |
| `Refresh()`, `Invalidate()` | recompute now / at the next paint |

The view updates itself when the number of items in its source changes; after other changes call `Refresh()`. In markup the view is a field of
the generated class (`fxView_Adults`), so the code-behind can change it: `this.fxView_Adults.SortBy("Age")`.

## In code

```fire
#import "ui"

var fb = new Framebuffer(260, 180)
var win = new Window(fb, "Fruit")
var ui = new UI.Root(fb, win)
var list = new UI.ListBox(10, 10, 160, 120)
foreach (f in ["apple", "banana", "cherry"]) { list.Add(f) }
list.Select(0)
list.OnActivate = func () => { print("chosen: " + list.SelectedItem) }
ui.Add(list)
ui.Run()
```
