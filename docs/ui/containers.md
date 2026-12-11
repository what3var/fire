# Layout and containers

Containers hold other elements and decide where they go. Like WPF, the layout runs in two passes before every paint: **measure** asks each
element how big it wants to be (with limited or unlimited space), **arrange** gives it its place. Everything is in whole logical pixels.

![A window laid out with DockPanel, Grid, WrapPanel and Border](../images/ui-layout.png)

```xml
<!-- Layout.fxml -->
<Window Class="Layout" Title="Layout" Width="520" Height="320">
  <DockPanel Width="520" Height="320">
    <Border DockPanel.Dock="Top" Padding="8" Thickness="0" Background="#2B579A">
      <Label Text="Customer" Color="#FFFFFF" FontSize="18"/>
    </Border>
    <WrapPanel DockPanel.Dock="Bottom" Margin="8">
      <Button Text="Save" Margin="0,0,6,0"/>
      <Button Text="Cancel" Margin="0,0,6,0"/>
      <Button Text="Help"/>
    </WrapPanel>
    <ListBox DockPanel.Dock="Left" Width="140" Margin="8">
      <Item>Ada Lovelace</Item>
      <Item>Grace Hopper</Item>
      <Item>Alan Turing</Item>
    </ListBox>
    <Grid Columns="auto, *" Rows="auto, auto, auto, *" Margin="8">
      <Label Grid.Row="0" Text="Name" Margin="0,4,8,4"/>
      <TextBox Grid.Row="0" Grid.Column="1" Width="-1" Text="Ada Lovelace"/>
      <Label Grid.Row="1" Text="City" Margin="0,4,8,4"/>
      <TextBox Grid.Row="1" Grid.Column="1" Width="-1" Text="London"/>
      <CheckBox Grid.Row="2" Grid.Column="1" Text="Newsletter" IsChecked="true" Margin="0,6,0,0"/>
      <TextArea Grid.Row="3" Grid.ColumnSpan="2" Width="-1" Height="-1" Margin="0,8,0,0" Text="Notes ..."/>
    </Grid>
  </DockPanel>
</Window>
```

```fire
#include "Layout.fxml"

class LayoutWindow : LayoutBase { }

var window = new LayoutWindow()
window.Run()
```

## Filling the window

The root places what it gets like a `Canvas`: an element at the top of a window gets the size it asks for, not the size of the window - the default
`Fill` does not apply there. Say `HorizontalAlign="Fill" VerticalAlign="Fill"` (from `Left`/`Top`, which are 0 for the top element) and it takes the
size of the window, or give the top container the size of the window (`<DockPanel Width="520" Height="320">`, as above). The size is set when the window
is laid out; `ui.onResize = func (int w, int h) => { panel.Width = w; panel.Height = h }` is still the way for a fixed size that follows the window. (The
`DockManager` of [docking](docking.md) fills the window by itself. Filling the window by default is planned, see the [roadmap](../ROADMAP.md).)

## What every element has

| Property | Meaning |
| --- | --- |
| `Width`, `Height` | the size the element asks for; `-1` (the default for most): from its content or from the space it gets |
| `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight` | limits (`-1` for the maximum: none) |
| `Margin` | space around the element: `4` (all sides), `8,4` (horizontal, vertical), `1,2,3,4` (left, top, right, bottom); in code `new UI.Thickness(...)` with the same forms |
| `HorizontalAlign` | `Fill` (default), `Start`, `Center`, `End` - where the element sits in the width its container gives it, see [Alignment](#alignment) |
| `VerticalAlign` | `Fill` (default), `Start`, `Center`, `End` - the same for the height |
| `Left`, `Top` | the position - only in a `Panel` and a `Canvas` |
| `Visible` | an invisible element takes no space in a stack, dock or wrap panel and gets no input |
| `ClipToBounds` | `true` (default): what the element draws stays inside its rectangle and that of its parent - a label too long for its `Width` is cut at the edge; `false` lets it reach out (popups and their shadows are drawn by the root and are never cut by the element that opened them) |
| `Enabled` | a disabled element is drawn greyed and takes no input |

After the layout, `actualWidth` and `actualHeight` hold the size the element got.

**One difference to WPF:** an element with `Fill` and a fixed `Width` (or `Height`) sits at the start (left, top) instead of in the middle. Many
controls have a fixed default width (a `Button` 90, a `TextBox` 160, a `ListBox` 160 x 120); set `Width="-1"` to let them fill, as the text boxes
in the grid above do.

## Alignment

`HorizontalAlign` and `VerticalAlign` take the same four values, whatever the direction:

| Value | Meaning |
| --- | --- |
| `Start` | at the start of the space the container gives (left, top), as big as the element asks for |
| `Center` | in the middle of it |
| `End` | at the end (right, bottom) |
| `Fill` | the element takes all of it (within `MinWidth`...`MaxHeight`); with a fixed `Width` (`Height`) it keeps that size and sits at the start |

The names of earlier versions are the same values and still work in markup (in any case) and in code: `Stretch` = `Fill`, `Left` and `Top` = `Start`,
`Right` and `Bottom` = `End` (`UI.HAlign.Left == UI.HAlign.Start`). New code and the documentation use the new names.

A property that was never set (in code `UI.HAlign.Auto`, which is why `element.HorizontalAlign == UI.HAlign.Fill` is `false` for an untouched element;
`element.FillsWidth()` / `FillsHeight()` ask for "Fill or never set") behaves like `Fill` - with one exception, the running direction of a
`StackPanel`: there an element stays the size it asks for, unless you say `Fill` yourself. That way all layouts written before `Fill` took the rest keep
their look.

How the containers use the values:

| Container | What `HorizontalAlign` / `VerticalAlign` do |
| --- | --- |
| `StackPanel`, `Stack` | across the running direction: `Start`, `Center`, `End`, `Fill` in the whole width (height) of the stack. In the running direction see [StackPanel](#stackpanel) |
| `DockPanel` | across the side of a docked child: the space that is left (a `Top` child has the whole width, a `Left` child the height that is left). In the dock direction the child gets its size, whatever the value; the last child gets all that is left and positions itself in it |
| `Grid` | in the cell (or in the cells it spans) |
| `WrapPanel` | across the row (column): the thickness of the row is that of its biggest child; in the running direction every child gets its size (`ItemWidth`/`ItemHeight`) |
| `Panel`, `Canvas` | `Start` (and the default) puts the child at `Left`/`Top` with the size it asks for. `Fill` stretches it from `Left`/`Top` to the edge of the panel, `Center` and `End` place it in the whole panel (`Left`/`Top` do not apply on that axis) |
| `Border`, `ScrollViewer`, `SplitPanel`, tab pages, `DockManager`... | in the space the container gives the one child (the pane, the page, the viewport; in the `ScrollViewer` the content is at least as big as the viewport) |

The top element of a window is a child of the root's `Panel`: it follows the `Panel` row (`Fill` fills the window, `Center` centers it).

## Panel and Canvas

A `Panel` places its children at their `Left`/`Top` and draws a background (`Filled`, `Background`; the theme's panel colour by default) and, with
`ShowBorder`, a frame (`Pen`). A `Canvas` is the same without background and frame. The root's own top element (`ui.content`) is such a panel, which
is why `ui.Add(new UI.Button("OK", 20, 40))` places the button at (20, 40).

```xml
<Canvas>
  <Label Left="20" Top="20" Text="At (20, 20)"/>
  <Button Left="20" Top="50" Text="At (20, 50)"/>
</Canvas>
```

`panel.Add(child)`, `panel.Remove(child)` (not destroyed: it still belongs to the panel), `panel.Clear()` (destroys all children), `panel.children`.

## StackPanel

Lines its children up below each other, or side by side with `Orientation="Horizontal"` (`Horizontal = true` in code). Each child gets the size it
wants in the running direction and the whole space across it, where `HorizontalAlign`/`VerticalAlign` place it (`Start`, `Center`, `End`, `Fill`).

In the running direction (the width of a horizontal stack, the height of a vertical one) the alignment of the children decides what happens with the
space the children do not need:

- **`Fill`** (set explicitly; a child with a fixed `Width`/`Height` does not count): the child takes a share of the free space. Several children with `Fill`
  share it equally, **added** to the size each one asks for (so a stack that is as big as its children changes nothing, and a `MinWidth` is kept); a
  child with a `MaxWidth` takes at most that, the others share what it leaves. An element between a fixed-size label and a button, e.g. a text box with
  `HorizontalAlign="Fill"`, takes exactly the rest.
- **`Start`, `Center`, `End`** (and the default): used only for what is left when no child (or no child that could grow) has taken it. The children stay
  in their order; the free space lies before the first child with `Center` (half of it) and before the first child with `End` (all that is left of it), so
  a toolbar of `Start` buttons, a `Center` title and an `End` close button can be told apart. The default (`Auto`) is the same as `Start` here.

| Property | Meaning |
| --- | --- |
| `Orientation` / `Horizontal` | `Vertical` (default) or `Horizontal` |
| `Spacing` | pixels between the children |
| `Padding` | inner margin on all sides |

`Stack` is a `StackPanel` with the defaults of earlier versions: a background, spacing and padding 4 (in markup also 100 x 100 if no size is given).

```xml
<StackPanel Orientation="Horizontal" Width="320" Height="30" Spacing="4">
  <Label Text="Name:" VerticalAlign="Center"/>
  <TextBox HorizontalAlign="Fill" Width="-1"/>   <!-- takes what the label and the button leave -->
  <Button Text="OK"/>
</StackPanel>
```

## DockPanel

Children lie at the edges in the order they were added - each says where with `DockPanel.Dock` (`Left` default, `Top`, `Right`, `Bottom`; `Dock`
in code, or `dock.AddDocked(child, UI.Dock.Top)`). The last child fills what is left, unless `LastChildFill="false"`.

## WrapPanel

Lines its children up and starts a new row when the width is used up (a new column with `Vertical="true"`). `ItemWidth`/`ItemHeight` give every child
the same size.

## FlowPanel: text with objects in it

Text that flows over lines like a paragraph, with elements in it (a button, a check box, an image) that stand in the line like a big letter. The children
are `UI.Run`s (a piece of text with its own `Font`, `FontSize` and `Color` - else those of the panel), `UI.LineBreak`s and any other elements. The text is
broken at the spaces, word by word across the runs; every piece of a line stands on the bottom of the line; `LineSpacing` adds pixels between the lines.
The lines are as wide as the panel (without a width: one line, broken only at the LineBreaks).

```xml
<FlowPanel Width="300">Hello <Run Color="#C00000" Text="world"/>, please <Button Text="OK" OnClick="Ok"/> click.<LineBreak/>A new line.</FlowPanel>
```

In markup the text between the elements is a `Run` each (spaces folded to one). In code: `flow.AddText("Hello ")` (returns the Run), `flow.Add(button)`,
`flow.Add(new UI.LineBreak())`; `flow.Text` is the text of all runs. In the browser (`http.pages`, docs/networking/http.md) a FlowPanel is HTML text that the
browser breaks itself.

## Grid

Rows and columns, each `auto` (as big as its content), a number (pixels) or a star (`*`, `2*`: a share of what is left):

```xml
<Grid Columns="100, auto, *, 2*" Rows="auto, *">
  <Label Grid.Row="0" Grid.Column="0" Text="top left"/>
  <TextArea Grid.Row="1" Grid.ColumnSpan="4" Width="-1" Height="-1"/>
</Grid>
```

| Markup | Code |
| --- | --- |
| `Columns="..."`, `Rows="..."` | `grid.SetColumns("...")`, `grid.SetRows("...")` |
| `Grid.Row`, `Grid.Column`, `Grid.RowSpan`, `Grid.ColumnSpan` on the child | `GridRow`, `GridColumn`, `GridRowSpan`, `GridColumnSpan`, or `grid.AddAt(child, row, column, rowSpan, columnSpan)` |

Without rows or columns a grid has one star row and one star column.

## Border

Exactly one child with a frame (`Thickness`, pixels; `0`: none), the frame's `Pen`, a `Background` and an inner margin (`Padding`). In code:
`border.SetChild(element)`.

## ScrollViewer

Shows one child in a section and adds scroll bars when it does not fit:

![A ScrollViewer with a WrapPanel of tiles](../images/ui-scroll.png)

```xml
<!-- Tiles.fxml -->
<Window Class="Tiles" Title="Tiles" Width="340" Height="220">
  <ScrollViewer Width="340" Height="220">
    <WrapPanel Name="tiles" ItemWidth="96" ItemHeight="40"/>
  </ScrollViewer>
</Window>
```

```fire
#include "Tiles.fxml"

class TilesWindow : TilesBase {
    construct() {
        for (var i = 1; i <= 24; i++) {
            var b = new UI.Button("Tile " + i)
            b.Margin = new UI.Thickness(3)
            this.tiles.Add(b)
        }
    }
}

var window = new TilesWindow()
window.Run()
```

| Property / method | Meaning |
| --- | --- |
| `VerticalScrollMode` | `Auto` (default: a bar when needed), `Visible` (always), `Disabled` |
| `HorizontalScrollMode` | `Disabled` (default: the child gets exactly the width of the section, so a `WrapPanel` wraps), `Auto`, `Visible` |
| `SetContent(element)` | the child, in code |
| `ScrollIntoView(x, y, w, h)` | scrolls so that this area of the child can be seen |
| `vbar`, `hbar` | the two `UI.Scroller`s (`offset`, `extent`, `viewport`, `Set(value)`, `By(delta)`) |

The mouse wheel scrolls (with the horizontal wheel or Shift sideways), the thumbs can be dragged, a click next to a thumb pages, a finger swipes.
When the focus moves into an element that is hidden (Tab, arrow keys), the viewer scrolls it into view.

## Own containers

A container derives from `UI.Panel` (or `UI.Element`) and overrides `MeasureCore(root, availableWidth, availableHeight)` - measure the children with
`child.Measure(root, w, h)` and set `this.cw`/`this.ch` to the content size - and `ArrangeCore(root, w, h)` - place each child with
`child.Arrange(root, x, y, w, h)`. `-1` as available size means unlimited. The panels in `packages/ui/20_elements.fire` are short examples.
