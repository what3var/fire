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
`Fill` does not apply there. Say `Docked` ([Filling a Panel or Canvas](#filling-a-panel-or-canvas)) and it takes the
size of the window (`<DockPanel Docked>`), or give the top container the size of the window (`<DockPanel Width="520" Height="320">`, as above). The size is set when the window
is laid out; `ui.OnResize = func (int w, int h) => { panel.Width = w; panel.Height = h }` is still the way for a fixed size that follows the window. (The
`DockManager` of [docking](docking.md) fills the window by itself. Filling the window by default is planned, see the [roadmap](../ROADMAP.md).)

## What every element has

| Property | Meaning |
| --- | --- |
| `Width`, `Height` | the size the element asks for; `-1` (the default for most): from its content or from the space it gets |
| `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight` | limits (`-1` for the maximum: none) |
| `Margin` | space around the element: `4` (all sides), `8,4` (horizontal, vertical), `1,2,3,4` (left, top, right, bottom); in code `new UI.Thickness(...)` with the same forms |
| `HorizontalAlign` | `Fill` (default), `Start`, `Center`, `End` - where the element sits in the width its container gives it, see [Alignment](#alignment) |
| `VerticalAlign` | `Fill` (default), `Start`, `Center`, `End` - the same for the height |
| `Docked` | `true`: `HorizontalAlign` and `VerticalAlign` are both `Fill` - the element fills its container, see [Filling a Panel or Canvas](#filling-a-panel-or-canvas) |
| `Left`, `Top` | the position - only in a `Panel` and a `Canvas` |
| `Anchor` | the edges of a `Panel`/`Canvas` the element keeps its distance to when the container changes its size: `Top, Left` (default), any of `Top`, `Bottom`, `Left`, `Right`, or `None` - see [Absolute layout and anchors](#absolute-layout-and-anchors) |
| `ZIndex` | the drawing order among the children of any panel: higher ones are drawn over the others and get the mouse first (default 0) - see [ZIndex](#zindex) |
| `AutoSize` | `false` (default). `true`: the element is as big as its content, on both axes - see [AutoSize](#autosize) |
| `Visible` | an invisible element takes no space in a stack, dock or wrap panel and gets no input |
| `ClipToBounds` | `true` (default): what the element draws stays inside its rectangle and that of its parent - a label too long for its `Width` is cut at the edge; `false` lets it reach out (popups and their shadows are drawn by the root and are never cut by the element that opened them) |
| `Enabled` | a disabled element is drawn greyed and takes no input |

After the layout, `ActualWidth` and `ActualHeight` hold the size the element got.

**One difference to WPF:** an element that says nothing about its alignment and has a fixed `Width` (or `Height`) sits at the start (left, top) instead of in the
middle. Many controls have a fixed default width (a `Button` 90, a `TextBox` 160, a `ListBox` 160 x 120); set `HorizontalAlign="Fill"` (or `Docked` for both
directions, or `Width="-1"`) to let them fill.

## Alignment

`HorizontalAlign` and `VerticalAlign` take the same four values, whatever the direction:

| Value | Meaning |
| --- | --- |
| `Start` | at the start of the space the container gives (left, top), as big as the element asks for |
| `Center` | in the middle of it |
| `End` | at the end (right, bottom) |
| `Fill` | the element takes all of it (within `MinWidth`...`MaxHeight`), also when it has a `Width` (`Height`) of its own - a `Button` has one from the start. That size is only what it asks its container for |

The names of earlier versions are the same values and still work in markup (in any case) and in code: `Stretch` = `Fill`, `Left` and `Top` = `Start`,
`Right` and `Bottom` = `End` (`UI.HAlign.Left == UI.HAlign.Start`). New code and the documentation use the new names.

A property that was never set (in code `UI.HAlign.Auto`, which is why `element.HorizontalAlign == UI.HAlign.Fill` is `false` for an untouched element;
`element.FillsWidth()` / `FillsHeight()` ask for "Fill or never set") behaves like `Fill` - with two exceptions: an element with a `Width` (`Height`) of its own keeps it and sits at the start, and in the running direction of a
`StackPanel` an element stays the size it asks for, unless you say `Fill` yourself. That way all layouts written before `Fill` took the rest keep
their look.

How the containers use the values:

| Container | What `HorizontalAlign` / `VerticalAlign` do |
| --- | --- |
| `StackPanel`, `Stack` | across the running direction: `Start`, `Center`, `End`, `Fill` in the whole width (height) of the stack. In the running direction see [StackPanel](#stackpanel) |
| `DockPanel` | across the side of a docked child: the space that is left (a `Top` child has the whole width, a `Left` child the height that is left). In the dock direction the child gets its size, whatever the value; the last child gets all that is left and positions itself in it |
| `Grid` | in the cell (or in the cells it spans): `Docked` fills them |
| `WrapPanel` | across the row (column): the thickness of the row is that of its biggest child; in the running direction every child gets its size (`ItemWidth`/`ItemHeight`) |
| `Panel`, `Canvas` | `Start` (and the default) puts the child at `Left`/`Top` with the size it asks for. `Fill` stretches it over the whole panel ([below](#filling-a-panel-or-canvas)), `Center` and `End` place it in the whole panel (`Left`/`Top` do not apply on that axis). A child with an `Anchor` other than `Top, Left` is placed by its anchors; of the alignments only `Fill` applies to it |
| `Border`, `ScrollViewer`, `SplitPanel`, tab pages, `DockManager`... | in the space the container gives the one child (the pane, the page, the viewport; in the `ScrollViewer` the content is at least as big as the viewport) |

The top element of a window is a child of the root's `Panel`: it follows the `Panel` row (`Fill` fills the window, `Center` centers it).

## Panel and Canvas

A `Panel` places its children at their `Left`/`Top` and draws a background (`Filled`, `Background`; the theme's panel colour by default) and, with
`ShowBorder`, a frame (`Pen`). A `Canvas` is the same without background and frame. The root's own top element (`ui.Content`) is such a panel, which
is why `ui.Add(new UI.Button("OK", 20, 40))` places the button at (20, 40).

```xml
<Canvas>
  <Label Left="20" Top="20" Text="At (20, 20)"/>
  <Button Left="20" Top="50" Text="At (20, 50)"/>
</Canvas>
```

### Filling a Panel or Canvas

`HorizontalAlign="Fill"` stretches a child over the whole width of the container, `VerticalAlign="Fill"` over the whole height. `Docked` is short for both:

```xml
<Window Class="Notes" Title="Notes" Width="400" Height="300">
  <Panel Docked>
    <TextArea Docked Margin="8,8,8,44"/>
    <Button Left="302" Top="264" Width="90" Text="Close" Anchor="Bottom, Right"/>
  </Panel>
</Window>
```

- On a stretched axis `Left` (`Top`) and `Width` (`Height`) do not count, whatever they say: the child starts at 0 and is as wide (high) as the container.
  Room at the edges is the child's `Margin`; `MinWidth` ... `MaxHeight` apply.
- The other axis stays absolute: `HorizontalAlign="Fill" Top="20" Height="30"` is a bar over the whole width, 20 pixels from the top.
- Only `Fill` that was set counts. A child that says nothing about its alignment sits at `Left`/`Top` with its size.
- `Fill` wins over the `Anchor` on its axis: `HorizontalAlign="Fill" Anchor="Bottom"` is a bar that stays at the bottom edge.
- `AutoSize` wins over `Fill`: an element as big as its content does not stretch.
- Several children that fill the same container lie on top of each other, in their [drawing order](#zindex). For parts side by side take a
  [DockPanel](#dockpanel) or a [Grid](#grid).

`Docked` is a property like any other: `element.Docked = true` in code, `<Setter Property="Docked" Value="true"/>` in a style, `Docked="{Binding Full}"`. Reading it says
whether both alignments are `Fill`. `false` takes both back to their default when both are `Fill`, and does nothing otherwise. It sets the two
alignments and nothing else, so in one element the attributes count in the order they are written: `Docked HorizontalAlign="End"` fills the height and
sits at the right, `HorizontalAlign="End" Docked` fills both. In the other containers it fills the space the element gets there: the inside of a `Border` (the border itself keeps its size),
the cells of a `Grid`, see [Alignment](#alignment) and the rest in the running direction of a `StackPanel`. (`DockPanel.Dock` is something else: the side of a `DockPanel` a child sits at.)

`panel.Add(child)`, `panel.Remove(child)` (not destroyed: it still belongs to the panel), `panel.Clear()` (destroys all children), `panel.Children`.

## Absolute layout and anchors

A `Canvas` (and a `Panel`, and the root's own panel - the window) is an absolute container like a WinForms form: every child sits at `Left`/`Top` with
`Width`/`Height` (`-1`: the size it asks for), and its `Anchor` says which edges it keeps its distance to when the container gets bigger or smaller.

```xml
<!-- Find.fxml -->
<Window Class="Find" Title="Find" Width="360" Height="200">
  <Canvas Docked>
    <Label   Left="10"  Top="14" Text="Find:"/>
    <TextBox Left="60"  Top="10" Width="190" Anchor="Top, Left, Right"/>
    <Button  Left="260" Top="10" Text="Next" Anchor="Top, Right"/>
    <TextArea Left="10" Top="44" Width="340" Height="110" Anchor="Top, Bottom, Left, Right"/>
    <Button  Left="260" Top="164" Text="Close" Anchor="Bottom, Right"/>
    <Label   Left="150" Top="168" Text="tip" ZIndex="1" Anchor="None"/>
  </Canvas>
</Window>
```

When the window is made wider, the text box grows with it, the buttons move along with the right edge, the text area grows in both directions, and the
"tip" stays in the middle. In code: `box.Anchor = UI.Anchor.Top | UI.Anchor.Left | UI.Anchor.Right`. In markup the members are separated by commas (or `|`,
any case): `Anchor="top|right"`; `None` is none of them.

What each axis does (the same for `Top`/`Bottom` and the height), as in WinForms:

| Anchor | when the container is `d` pixels wider |
| --- | --- |
| `Left` (and the default `Top, Left`) | the element stays where it is, with its size |
| `Right` | it moves `d` to the right: its distance to the right edge stays |
| `Left, Right` | it stays and gets `d` wider: both distances stay (smaller than designed: narrower, not below 0) |
| neither (`None`, `Top`, `Bottom`) | it moves `d / 2`: it keeps its place relative to the middle (WinForms: "moves half of the distance the container is resized") |

**The size the distances count from.** `Left`, `Top`, `Width` and `Height` are meant for the container's *designed* size - in WinForms the size of the
form in the designer:

- **The window** (the root's own panel): the size the window is made with - the `Width`/`Height` of its markup (`<Window Width="800" Height="600">`), or
  the framebuffer a `UI.Root` is made for. A window that opens bigger or smaller - maximized, with a size it had before, given by its window manager or by
  `root.SetSize` before it is first drawn - still places its children by their distances to the edges as designed: designed 800 wide and opened 1200
  wide, a `Right` button at `Left="700"` is at 1100, 100 pixels from the right edge, as in the designer.
- **A `Canvas`/`Panel` with `Width`/`Height`**: those, as they are at its first layout (set in the markup, the constructor or by the program before it
  is first laid out), also when it is laid out at another size then (`MinWidth`, ...).
- **A `Canvas`/`Panel` without them** that its container stretches (`Fill`): the size it got at its first layout, less what its container is bigger
  than designed then - a canvas that fills a window designed 800 wide counts from 800, whatever size the window opens with. The difference is passed
  on through elements in between that are stretched beyond the size they ask for; one that asks for all the space it gets (a `Grid` with `*` columns,
  for instance) stops it - a canvas in it counts from the size of its first layout. Give such a canvas a `Width`/`Height`, or put it straight into the
  window, when its anchors must count from the design.
- **Otherwise** (no `Width`/`Height`, not stretched): the size of its first layout, i.e. the size it asks for.

Only the children laid out together with the container's first layout count from the designed size. A child added later counts from the container's
size then (as in WinForms, where a control added at run time counts from the form's present size); one that is taken out and put into a panel again
counts from the size of its next layout there. Later changes of the container's size - the user drags the window, the program sets `Width`/`Height` or
calls `root.SetSize` - do not change the designed size: the children keep their distances to the edges they were designed with, and going back to the
designed size puts everything where it was. Two things take the present size anew, as WinForms does: a new `Anchor` on an element that is laid out
already keeps it where it is (its place becomes its `Left`/`Top`, its stretched size its `Width`/`Height`), and `SetBounds` (below). A `Left` or `Width`
set in code later is meant for the size it counts from.

A child with the default `Top, Left` keeps the alignments of the `Panel` row in [Alignment](#alignment) (`Fill`, `Center`, `End`); a child
with any other anchor is placed by its anchors, except on an axis with `Fill`: there it [fills the container](#filling-a-panel-or-canvas).

**For a designer** (moving and sizing children with the mouse):

| Code | Meaning |
| --- | --- |
| `canvas.SetBounds(child, x, y, w, h)` | puts the child at (x, y) - the corner of the element itself, its `Margin` lies outside - with the size w x h (`-1`: what it asks for), in the container's present coordinates; sets `Left`/`Top`/`Width`/`Height`, the anchors count from the present size. On an axis the child fills (`Fill`) nothing is set: it stays stretched |
| `canvas.BoundsOf(child)` | where the child is after the last layout: a `UI.Rect` (`X`, `Y`, `W`, `H`) in the same coordinates - what `SetBounds` takes |
| `child.Anchor = ...` | a new anchor; the child stays where it is |
| `canvas.ZOrder()`, `child.BringToFront()` ... | the drawing order, see [ZIndex](#zindex) |

## ZIndex

`ZIndex` (an `int`, default 0) orders the children of **any** panel - `Canvas`, `StackPanel`, `Grid`, `DockPanel` ... - when they overlap: a child with a
higher `ZIndex` is drawn later, over the others, and gets the mouse first (hover, clicks, drops). Children with the same `ZIndex` keep the order of the
panel's children (the last one on top), which is how panels drew before. A negative `ZIndex` puts a child under those with 0. Only the drawing and the hit
test change: the layout, `Children` and the order of the Tab key stay as they are.

```xml
<Canvas Width="200" Height="120">
  <Border Left="10" Top="10" Width="100" Height="60" Background="#FFB900" ZIndex="2"/>   <!-- on top, although it comes first -->
  <Border Left="40" Top="30" Width="100" Height="60" Background="#881798"/>
</Canvas>
```

| Code | Meaning |
| --- | --- |
| `child.ZIndex = 2` | sets it |
| `panel.ZOrder()` | the children in the order they are drawn (the last one on top) |
| `child.BringToFront()`, `child.SendToBack()` | over (under) all other children of its panel |
| `child.BringForward()`, `child.SendBackward()` | one step up (down) in that order |

The four methods change `ZIndex`, not the children: the child gets the value that puts it there, and others change theirs only where equal values in the
order of the children would not give the new order (`BringToFront` on one of three children with 0 makes it 1). Outside a panel they do nothing.

## StackPanel

Lines its children up below each other, or side by side with `Orientation="Horizontal"` (`Horizontal = true` in code). Each child gets the size it
wants in the running direction and the whole space across it, where `HorizontalAlign`/`VerticalAlign` place it (`Start`, `Center`, `End`, `Fill`).

In the running direction (the width of a horizontal stack, the height of a vertical one) the alignment of the children decides what happens with the
space the children do not need:

- **`Fill`** (set explicitly): the child takes a share of the free space, on top of the size it asks for (its `Width`/`Height`, when it has one). Several children with `Fill`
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

Rows and columns, each `auto` (as big as its content; a text that wraps in its column makes an `auto` row as high as its lines), a number (pixels) or a star (`*`, `2*`: a share of what is left):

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

## AutoSize

`AutoSize="true"` (a `bool`, off by default, for every element) makes the outer size follow the content: the text of a `Label`, the elements inside a
`StackPanel`, `Border`, `Grid` or `Canvas`, nested as deep as you like. It is one switch for both axes (a stack that should be as high as its children but as wide
as its space does not set it: it stays `Fill`).

```xml
<Border AutoSize="true" Padding="6" Thickness="1">
  <StackPanel AutoSize="true" Spacing="4">
    <Label Text="As big as what is in it"/>
    <Canvas Width="70" Height="10"/>
  </StackPanel>
</Border>
```

The rules:

- **It wins over `Width` and `Height`** while it is on: they are ignored (and count again when `AutoSize` is switched off). `MinWidth`, `MinHeight`,
  `MaxWidth`, `MaxHeight` and `Margin` still apply: the limits clamp the content's size, the margin is the room around it.
- **Nothing stretches.** `HorizontalAlign`/`VerticalAlign` `Fill` and `Auto`, a stretching `Anchor` and a `Fill` child in a `StackPanel` do not make the element
  take the room of its container; the element sits at the start of the space it is given, or in the middle or at the end with `Center` and `End`. Inside an
  `AutoSize` container the children that would stretch (`Fill`, the flexible children of a stack, the star tracks of a grid) count with their content, they do not claim the room
  (a `Fill` child is as wide as the widest one).
- **The content is measured without limit first.** Only if that is bigger than the space the container offers (or than `MaxWidth`/`MaxHeight`) is it measured
  again within that space: a `Label` with `WordWrap` breaks its lines there, a `Grid` shares the room among its star tracks, a `ScrollViewer` is as big as the
  room and shows its bars. A child of a `Canvas` with `AutoSize` is bounded by the room only in that second round. A child that has `AutoSize` itself is bounded by the room
  of a `Canvas` (the root's content, a `Panel`) always: what is left of the canvas behind the child's `Left` and `Top` - a `Label` with `WordWrap` and `AutoSize` put
  straight into a window breaks at the width of the window, a `ScrollViewer` scrolls. The other children of a `Canvas` are not limited.
- **Windows:** the root's content can be `AutoSize`; then the window is as big as the content, see [windows](windows.md#a-window-as-big-as-its-content).

From code: `element.AutoSize = true`.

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
| `Vbar`, `Hbar` | the two `UI.Scroller`s (`Offset`, `Extent`, `Viewport`, `Set(value)`, `By(delta)`) |

The mouse wheel scrolls (with the horizontal wheel or Shift sideways), the thumbs can be dragged, a click next to a thumb pages, a finger swipes.
When the focus moves into an element that is hidden (Tab, arrow keys), the viewer scrolls it into view.

## Own containers

A container derives from `UI.Panel` (or `UI.Element`) and overrides `MeasureCore(root, availableWidth, availableHeight)` - measure the children with
`child.Measure(root, aw, ah)` and set `this.Cw`/`this.Ch` to the content size - and `ArrangeCore(root, w, h)` - place each child with
`child.Arrange(root, px, py, pw, ph)`. `-1` as available size means unlimited. The panels in `packages/ui/20_elements.fire` are short examples.
