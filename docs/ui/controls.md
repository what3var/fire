# Controls

The controls of `ui`: text, buttons, choices and input fields. Lists and trees have [a page of their own](lists.md).

![The controls](../images/ui-controls.png)

```xml
<!-- Controls.fxml -->
<Window Class="Controls" Title="Controls" Width="560" Height="330">
  <Grid Width="536" Height="306" Columns="*, *" Rows="auto, *" Margin="12">
    <StackPanel Grid.Column="0" Spacing="8" Margin="0,0,12,0">
      <Label Text="Order" FontSize="20"/>
      <TextBox Name="customer" Width="-1" Text="Ada Lovelace"/>
      <AutoSuggestBox Name="city" Width="-1" Text="Lo">
        <Suggestion>London</Suggestion>
        <Suggestion>Los Angeles</Suggestion>
        <Suggestion>Lyon</Suggestion>
      </AutoSuggestBox>
      <CheckBox Text="Gift wrap" IsChecked="true"/>
      <CheckBox Text="Express" Enabled="false"/>
      <RadioButtons Header="Payment" Horizontal="true" SelectedIndex="1">
        <Item>Card</Item>
        <Item>Invoice</Item>
        <Item>Cash</Item>
      </RadioButtons>
    </StackPanel>
    <StackPanel Grid.Column="1" Spacing="8">
      <ComboBox Name="size" Width="-1" SelectedIndex="1">
        <Item>Small</Item>
        <Item>Medium</Item>
        <Item>Large</Item>
      </ComboBox>
      <TextArea Height="96" Width="-1" WordWrap="true" Text="A note that is long enough to wrap onto the next line of the text area."/>
      <StackPanel Orientation="Horizontal" Spacing="6">
        <Button Text="Order" Icon="Check"/>
        <Button Text="Cancel" Icon="Close"/>
      </StackPanel>
    </StackPanel>
  </Grid>
</Window>
```

```fire
#include "Controls.fxml"

class ControlsWindow : ControlsBase { }

var window = new ControlsWindow()
window.Run()
```
<!-- shot: window.UIRoot.Tick();; window.size.OpenDropDown() -->

All controls have the properties of every element ([layout](containers.md#what-every-element-has), [appearance](styling.md)), a `Name` in markup
(a field of the generated class) and `ToolTip` (a short text shown when the pointer rests on the element, see [tooltips](menus.md#tooltips)).

## Label

A line of text. `Text`, `Color` (the brush of the text; else `Foreground`, else the theme).

```xml
<Label Text="Total:" FontSize="18" Color="#C00000"/>
<Label WordWrap="true" Text="An explanation that is longer than the panel is wide breaks into lines."/>
```

`WordWrap` (false): true breaks the text at its spaces and at `\n` into the lines that fit the width the label gets (in a stack, a dock or a
grid cell: the width of its place), and the label grows in height with them; a word longer than the width keeps a line of its own. `Lines(root, room)`
gives the lines for a width. Without `WordWrap` a label is one line, and what does not fit is cut off by its container.

## Button

| Member | Meaning |
| --- | --- |
| `Text` | the caption |
| `Icon` | a vector symbol in front of the text: a name of `UI.Icons` (`Up`, `Down`, `Back`, `Forward`, `Home`, `Folder`, `File`, `Close`, `Check`, `Add`) or path data (`M 8 1 L 15 8 L 1 8 Z`, see [shapes](shapes.md#path-and-geometry)); drawn in the text colour, greyed when disabled |
| `Image` | a picture in front of the text - in markup a file (it is embedded as a [resource](../stdlib/resources.md)), in code a `Framebuffer` |
| `IconSize` | size of icon and image in pixels (16) |
| `ContentAlign` | where text and symbol stand in the button: `UI.HAlign.Center` (default), `Start` or `End` |
| `WordWrap` | false; true: a text wider than the button breaks at spaces into lines, and a button without a fixed height grows with them. Text that does not fit is cut off at the button's edge |
| `OnClick` / `TakeClicked()` | the click (mouse, Space or Enter while focused, a finger, joystick button 0) |
| `Click()` | clicks it from code |

A button without a fixed size (`Width="-1"`) grows with its content; by default it is 90 x 26.

## CheckBox

`Text`, `IsChecked`; `OnChange` / `TakeChanged()` when the user toggles it (click, Space); `Toggle()` from code.

## RadioButtons

One choice out of several, as one element:

| Member | Meaning |
| --- | --- |
| `<Item>text</Item>` / `Add(item)` | an option (a text, a number or an object; with `DisplayMember` the property of the object that is shown) |
| `Header` | a title above the options |
| `Horizontal`, `Spacing` | the options side by side, the gap between them |
| `SelectedIndex`, `SelectedItem`, `Select(i)` | the choice (-1: none) |
| `OnChange` / `TakeChanged()` | the user chose |

The arrow keys move the choice while the element has the focus.

## Slider

A number between two ends, chosen with a thumb on a track - a volume, a speed:

```xml
<Slider Name="volume" Width="220" Minimum="0" Maximum="100" Step="5" Value="{Binding Volume, Mode=TwoWay}" ShowValue="true" OnChange="VolumeChanged"/>
```

| Member | Meaning |
| --- | --- |
| `Minimum`, `Maximum` | the ends (0, 100); numbers with a fraction (`float`) |
| `Value` | the value - a plain field: a binding or a probe follows it; setting it from code is taken as it is |
| `SetValue(v)` | sets it as the user does: snapped to `Step`, kept between the ends, `OnChange` when it changed |
| `Step` | what a key moves and the grid the values snap to (1; 0: no grid, a key moves a hundredth) |
| `LargeStep` | what Page Up/Down move (0: a tenth of the range) |
| `ShowValue`, `Decimals` | the number on the right of the track; with `Decimals` digits after the point (-1: as many as `Step` has, at most 3) - `ValueText(value)` gives the text |
| `OnChange` / `TakeChanged()` | the user changed the value |

Left/Right move one `Step`, Page Up/Down one `LargeStep`, Home/End go to the ends; the mouse (or a finger) drags the thumb or clicks it to a place of
the track. Up and Down stay free for the focus, so a slider is one row of a menu - the D-pad and the stick of a gamepad arrive as the arrow keys.
`new UI.Slider(minimum, maximum, value, x, y, width, height)`.

## Stepper

One of a few choices, shown in place between two arrows - no list opens: the choice of a settings menu ("Quality  < High >").

```xml
<Stepper Name="quality" Width="160" SelectedIndex="2" OnChange="QualityChanged">
  <Item>Low</Item>
  <Item>Medium</Item>
  <Item>High</Item>
</Stepper>
```

| Member | Meaning |
| --- | --- |
| `<Item>text</Item>` / `Add(item)`, `SetItems(list)`, `ItemsSource`, `Clear()` | the choices (texts, numbers or objects; with `DisplayMember` the property that is shown); the first one added is chosen |
| `SelectedIndex`, `SelectedItem`, `Text`, `Select(i)` | the choice (-1: none) |
| `Wrap` | true: from the last one on to the first and back; false: the arrow at the end is greyed and does nothing |
| `StepBy(direction)`, `CanStep(direction)` | one further (-1 back, 1 on), from code |
| `OnChange` / `TakeChanged()` | the user chose |

Left/Right (the D-pad) and a click on an arrow go back and on, Enter, Space (gamepad button A) and a click on the text go on. Up and Down move the
focus. `new UI.Stepper(x, y, width, height)`.

![Slider and Stepper in a game menu: a root without a window over a scene](../images/ui-slider-stepper.png)

## TextBox

One line of text.

| Member | Meaning |
| --- | --- |
| `Text`, `SetText(text)` | the text (setting it clears the undo history) |
| `MaxLength` | 0: no limit; typed text that does not fit is refused, pasted text is cut |
| `ReadOnly` | can be selected and copied, not changed; Enter still reports |
| `Hint` | a grey hint while the box is empty ("Search...") - not part of the text |
| `OnChange` / `TakeChanged()` | the text changed by the user |
| `OnEnter` / `TakeEntered()` | Enter was pressed |
| `SelectionStart`, `SelectionLength`, `SelectedText`, `Select(start, length)`, `SelectAll()`, `ReplaceSelection(value)` | the selection |
| `Copy()`, `Cut()`, `Paste()` | the clipboard |
| `CanUndo`, `CanRedo`, `Undo()`, `Redo()`, `ClearUndo()`, `UndoLimit` (100; 0: no history) | undo |
| `PasswordChar` | `""`; one character (`"*"`): the box shows it for every character typed - a password. Its text cannot be copied, cut or dragged out, a double click selects all |

**Keys:** arrows, Home/End, Backspace/Delete, Ctrl+Left/Right word by word (with Shift selecting), Ctrl+A, Ctrl+C / Ctrl+Insert, Ctrl+X / Shift+Delete,
Ctrl+V / Shift+Insert, Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z (Cmd on the Mac). Line breaks become spaces when pasted.

**Mouse:** a click sets the caret, dragging selects, a double click selects a word (letters, digits and `_`), a triple click everything; dragging after
a double click extends word by word. Pressing on the selection and moving drags its text: into another text field it is copied, inside the same field
it is moved (copied with Ctrl), out of the window into another program as text ([drag & drop](input.md#drag--drop)). Text and files dropped onto
the field are inserted where they are dropped (`AllowDrop = false` switches that off).

**Undo:** typing is grouped into one step per word (a new step starts after a space or line break, after a pause of more than a second, or when
typing continues elsewhere); paste, cut, deleting a selection and drops are steps of their own. The caret and the selection come back with each step.
Setting `Text` from the program clears the history.

With a proportional font the field measures the text up to the caret; with the console font it counts columns.

## TextArea

Several lines with scroll bars:

```xml
<TextArea Name="notes" Width="300" Height="160" WordWrap="true" AcceptsTab="true" OnChange="NotesChanged"/>
```

Everything of the `TextBox` (selection, clipboard, undo, drag & drop, `MaxLength`, `ReadOnly`), and:

| Member | Meaning |
| --- | --- |
| `WordWrap` | wraps long lines at the last space that fits (a too long word where the line is full) instead of scrolling sideways |
| `AcceptsReturn` (true), `AcceptsTab` (false) | Enter inserts a line break; Tab inserts a tab (else Tab moves the focus) |
| `TabSize` | 4: a tab reaches to the next column that is a multiple of it |
| `FadeBottom` | 0; pixels at the bottom edge in which the text fades into the background while more text follows below (not scrolled to the end) |
| `LineCount`, `GetLine(index)`, `CaretLine`, `CaretColumn` | the lines (`Text` separates them with `"\n"`; `"\r\n"` and `"\r"` become `"\n"`) |
| `SetText(text)` | sets the text, the caret to the start |
| `ContentHeight(root, width)` | the height the text needs in an area that wide (wrapped rows, padding and border) - for an area that grows with its text |
| `AppendText(value)` | appends and scrolls to the end - for a log |
| `Vbar` | the vertical scroll bar (a `UI.Scroller`) |
| `OnKey(key, modifiers)` | called for every key before the area acts on it; returns `true` to take the key (the area then ignores it), anything else lets the area go on (typed text does not come here) |

`OnKey` makes a key of its own (Ctrl+Enter commits, a plain Enter still makes a line break):

```fire fragment
area.OnKey = func (UI.Keys key, UI.KeyMods mod) on this => {
    if (key == UI.Keys.Enter && UI.Keyboard.Shortcut(mod)) {
        this.Commit()
        return true
    }
    return false
}
```

Up/Down keep the column across shorter lines, Ctrl+Home/End go to the start/end of the text, Page Up/Down page; a triple click selects the line.
The composition of an input method is shown at the caret (see [Input](input.md)).

**Long texts stay fast.** The text is a `UI.TextBuffer` (`Buffer`): a piece table - the text it started with and what was typed since are strings
that never change, the text is a list of pieces of them, and an edit splits a piece and adds one instead of copying the whole text - with an index
of the lines in blocks of 512 lines (an edit renumbers one block and moves the starts of the blocks behind it). With `WordWrap` the area also keeps
where each row on the screen starts. Only the visible rows are drawn, and after a key only the rows that changed: the caret, the selection and what
else changes with every key live in an object of their own (`UI.TextAreaState` - a field of the element that changes would repaint all of it),
a move of the caret repaints the rows it left and reached, an edit within a line that line, one that adds or removes lines everything below it. Typing one character in the middle of a text
(1200 x 800, Linux x64, gcc; `tests/ui-bench/typing.fire`):

| Text | the edit alone, native |
| --- | --- |
| 20 000 lines, 1 MB | 0.004 ms |
| 100 000 lines, 5.8 MB | 0.007 ms |
| 200 000 lines, 11.8 MB | 0.006 ms |

With the update - the drawing of the rows that changed - a key costs 0.06-0.09 ms natively and 0.23-0.36 ms in the VM, whatever the length of the text.

`Text` is a **property**: reading it puts the whole text together (once per edit; then the pieces are that one string again), setting it replaces
the text and clears the undo history (setting the same text changes nothing). Read `Text` only when the whole text is needed - the
lines, `GetLine`, `SelectedText` and `Buffer.Sub(start, count)` do not put it together. A probe on `Text` hears what the program sets; the edits of the
user come with `OnChange` / `TakeChanged()`. The same `UI.TextBuffer` is the text of the code editor ([`ui.code`](code.md)).

## AutoSuggestBox

A `TextBox` that shows suggestions while typing:

| Member | Meaning |
| --- | --- |
| `<Suggestion>text</Suggestion>` / `AddSuggestion(item)` | a suggestion; shown are those that contain the text (ignoring case) |
| `Provider` | instead of the list: a lambda `func (string text) => list` that returns the suggestions for a text |
| `DisplayMember` | the property shown for objects |
| `MaxSuggestions` | 6 |
| `OnChosen` / `TakeChosen()`, `ChosenItem` | a suggestion was taken (Enter or a click) |

Up/Down move in the list, Escape closes it.

## ComboBox

A choice out of a list that drops down:

| Member | Meaning |
| --- | --- |
| `<Item>text</Item>` / `Add(item)`, `Remove(item)`, `Clear()`, `SetItems(list)` | the items |
| `ItemsSource` | a list of someone else's that the box shows without owning it |
| `DisplayMember` | the property shown for objects |
| `SelectedIndex`, `SelectedItem`, `Text` (the text of the choice), `Select(i)`, `SelectText("x")` | the choice |
| `OnSelect` / `TakeChanged()` | the choice changed |
| `MaxDropDownItems` | 8 rows at most, more scroll |
| `IsDropDownOpen()`, `OpenDropDown()`, `CloseDropDown()` | the list |

A click (or Alt+Down, F4, Enter, Space) opens the list; a click on a row chooses, Escape or a click elsewhere closes it. Closed, Up/Down and
Home/End choose directly.

## Image

Shows a picture with its alpha:

```xml
<Image Source="images/logo.png" Width="64" Height="64" Stretch="Uniform"/>
```

`Source` - in markup a file next to the markup (embedded as a [resource](../stdlib/resources.md)), in code a `Framebuffer`
(`Framebuffer.FromResource(new Resource("logo.png"))`, a loaded or a painted one). `Stretch`: `None`, `Fill`, `Uniform` (default: as large as fits,
keeping the proportions), `UniformToFill`. `SourceConverter` shows the picture as a `UI.Converter` makes it: `UI.InvertLightnessConverter`
turns the lightness round (white symbols on a light background).

## Separator

A thin line between the items of a [tool bar](menus.md#toolbar) or a stack.

## In code

Every control has a constructor with its most used properties - `new UI.Button("OK", left, top, width, height)`, `new UI.Label("text", left, top)`,
`new UI.CheckBox("text", left, top, isChecked)`, `new UI.TextBox("text", left, top, width, height)`, `new UI.TextArea("text", left, top, width, height)`,
`new UI.ComboBox(x, y, width, height)`, `new UI.RadioButtons(x, y)`, `new UI.Slider(minimum, maximum, value, x, y, width, height)`,
`new UI.Stepper(x, y, width, height)`, `new UI.AutoSuggestBox("text", left, top, width, height)`,
`new UI.Image(source, x, y, width, height)` - and the same fields as in markup:

```fire
#import "ui"

var fb = new Framebuffer(300, 140)
var win = new Window(fb, "In code")
var ui = new UI.Root(fb, win)
var size = new UI.ComboBox(16, 16, 160, 26)
size.Add("Small")
size.Add("Medium")
size.Select(0)
var label = new UI.Label("Small", 16, 60)
size.OnSelect = func () => { label.Text = size.Text }
ui.Add(size)
ui.Add(label)
ui.Run()
```
