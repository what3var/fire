# Styles, templates and binding

The properties of the elements are their fields. Styles, triggers and bindings set them by name, so markup, code, styles and the
[designer](markup.md#the-editor) all speak of the same `Text`, `Background` and `Margin`.

![Implicit and named styles, a trigger and a control template](../images/ui-styles.png)

```xml
<!-- Styled.fxml -->
<Window Class="Styled" Title="Styles" Width="460" Height="190">
  <Resources>
    <!-- without a key: every CheckBox of this window -->
    <Style Target="CheckBox">
      <Setter Property="Foreground" Value="#2B579A"/>
    </Style>
    <Style Key="Heading" Target="Label">
      <Setter Property="Color" Value="#2B579A"/>
      <Setter Property="FontSize" Value="18"/>
    </Style>
    <!-- with a key: for the elements that ask for it -->
    <Style Key="Primary" Target="Button">
      <Setter Property="Background" Value="#2B579A"/>
      <Setter Property="Foreground" Value="#FFFFFF"/>
      <Setter Property="Width" Value="120"/>
      <Trigger Property="Hover" Value="true">
        <Setter Property="Background" Value="#3D6FBF"/>
      </Trigger>
    </Style>
    <!-- a new look for a control: one root element made of other elements -->
    <ControlTemplate Key="Pill" Target="Button">
      <Border Name="bd" Background="#3DA35D" Padding="14,6" Thickness="0">
        <Label Name="txt" Text="{TemplateBinding Text}" Color="#FFFFFF"/>
      </Border>
      <Trigger Property="Pressed" Value="true">
        <Setter Target="bd" Property="Background" Value="#1F5E33"/>
      </Trigger>
    </ControlTemplate>
  </Resources>
  <StackPanel Margin="16" Spacing="12">
    <Label Text="Styles and templates" Style="Heading"/>
    <CheckBox Text="Implicit style: every check box is blue" IsChecked="true"/>
    <StackPanel Orientation="Horizontal" Spacing="12">
      <Button Text="Default"/>
      <Button Text="Primary" Style="Primary"/>
      <Button Text="Pill template" Template="Pill" Width="-1"/>
    </StackPanel>
  </StackPanel>
</Window>
```

```fire
#include "Styled.fxml"

class StyledWindow : StyledBase { }

var window = new StyledWindow()
window.Run()
```

## Properties

Every element has `Background`, `Foreground` (brushes), `Pen` (the pen of its frame), `Font`, `FontSize` and `Name`, plus its own properties
(`Text`, `IsChecked`, ...). `undefined` means: the control takes the colours of the [theme](#the-theme) and colours its states (hover, pressed) itself;
a `Background` that is set applies in every state until a trigger changes it. A `Label` uses `Color`, then `Foreground`.

In markup a colour is `#RRGGBB` (`#RGB`, `#AARRGGBB`, or the raw number) and becomes a `SolidBrush`; a pen is `#RRGGBB` or `#RRGGBB,width`.
`{Expr new SolidBrush(0x80FF0000)}` is any fire expression, `[SolidBrush #336699]` a new object ([values in markup](markup.md#elements-and-properties)).

## Styles

A style collects setters (and triggers) for one kind of element. Its `Target` is the **style key** of the kind: `Button`, `Label`, `CheckBox`,
`TextBox`, `TextArea`, `ListBox`, `ListView`, `TreeView`, `ComboBox`, `Panel`, `StackPanel`, `DockPanel`, `WrapPanel`, `Grid`, `Border`, `Canvas`,
`ScrollViewer`, `Image`, the shapes ... (the name of the class), or `Element` for the properties all share. A class of your own is a target too: its
key is its qualified name (`<Style Target="local:Toolbar">` for a `[Markup]` class `App.Toolbar`, in code `new UI.Style("App.Toolbar")`), and the same
`Target="local:Toolbar"` names the class for a `ControlTemplate`.

### Styles and classes

An element gets the styles of **every class in its chain**, not only of its own: a `Toolbar` (a `Stack` made in markup) is styled by the rules for `Element`,
`Panel`, `StackPanel`, `Stack` and `Toolbar`. `element.StyleKeys()` lists the keys, the base class first (`Element Panel StackPanel Stack App.Toolbar`); a
class of ui counts by its simple name, a class of a project by its qualified name, and a `StyleKey()` of its own that is none of them (`ToolTipPopup` is
`ToolTip`) comes last.

- **The more derived class wins.** The styles are applied from the base class to the derived one, so where two of them set the same property the one of the
  derived class is applied last (`Toolbar` beats `Stack` beats `Element`); properties that only one sets simply add up. This does not depend on the
  dictionary a style is in.
- **Each key uses the nearest dictionary**, as before: the rule for `Stack` of the nearest panel above the element, else of the one above that, the root
  last. A rule of a far dictionary for the derived class still beats the rule of a near one for its base.
- Where the first rule should win instead of the last, there is one place to change: the loop in `Element.ApplyImplicitStyles` (`packages/ui/20_elements.fire`).
- Rules that nothing applied before now do: `Target="Element"` reaches every element, `Target="Panel"` every container (`Stack`, `Grid`, ...),
  `Target="StackPanel"` every `Stack`, and a style for `Stack` is no longer the style of a `StackPanel` (it was, because a `Stack` answered `StackPanel`).
- The keys of a class are found once per class (and what a dictionary has for it once per dictionary); without a style anywhere above, an element looks for
  none. An element with an explicit `Style` gets no implicit one.

| | Markup | Code |
| --- | --- | --- |
| implicit (all elements of the kind below) | `<Style Target="Button">` in `<Resources>` | `ui.Resources.AddStyle(style)`, `panel.Resources().AddStyle(style)` |
| named | `<Style Key="Primary" Target="Button">`, used with `Style="Primary"` | `element.Style = style` |
| a setter | `<Setter Property="Margin" Value="4"/>` | `style.Set("Margin", new UI.Thickness(4))` |
| based on another | `BasedOn="Base"` | `style.BasedOn = base` (the program keeps `base`) |

- For one key the nearest implicit style above an element wins, the root's last (the classes of a chain: see above). A named style replaces the implicit ones.
- A style applies at the **first layout** of the element and overrides what the constructor, the code **or an attribute in the markup** set before
  (unlike WPF, where the local value wins) - an implicit `Label` style also changes the labels inside control templates. To keep a value of your own, set
  it after the first paint, or give the element an empty style (`element.Style = new UI.Style()`).
- A property the element does not have is skipped. A property that is set by a method (`Rows`, `Columns` of a `Grid`) cannot be set by a style.

```fire
#import "ui"

var fb = new Framebuffer(300, 100)
var win = new Window(fb, "Styles in code")
var ui = new UI.Root(fb, win)
var style = new UI.Style("Button")
style.Set("Margin", new UI.Thickness(4))
style.Set("Background", new SolidBrush(UI.Color.Rgb(60, 120, 200)))
var hover = new UI.Trigger("Hover", true)
hover.Set("Background", new SolidBrush(UI.Color.Rgb(200, 60, 60)))
style.AddTrigger(hover)
ui.Resources.AddStyle(style)               // every Button
var row = new UI.StackPanel(10, 10, -1, -1, true)
row.Add(new UI.Button("One"))
row.Add(new UI.Button("Two"))
ui.Add(row)
ui.Run()
```

## Triggers

A trigger sets values while a condition holds and puts the old ones back afterwards:

| | Markup | Code |
| --- | --- | --- |
| condition | `<Trigger Property="Hover" Value="true">` | `new UI.Trigger("Hover", true)` |
| more conditions | `<Condition Property="IsChecked" Value="true"/>` | `trigger.And("IsChecked", true)` |
| a value | `<Setter Property="Background" Value="#4477BB"/>` | `trigger.Set("Background", brush)` |
| on a part of a template | `<Setter Target="bd" .../>`, `<Condition Source="bd" .../>` | `trigger.Set("Background", brush, "bd")`, `trigger.And("Hover", true, "bd")` |

Besides the element's own properties a trigger can test the state the library keeps: `Hover`, `Pressed`, `Focused` and `Dark` (the look of
`Root.Dark`: one style brings its colours for both looks), and `Enabled`, `IsChecked`, ... which are properties anyway. Triggers are checked at every layout. `element.AddTrigger(trigger)` puts one on a single element.

## Control templates

A template replaces the look of a control with a tree of other elements. Size, clicks and focus stay with the control.

- Markup: `<ControlTemplate Key="Pill" Target="Button">` with **one** root element; the control says `Template="Pill"` (or a style sets `Template`).
- `{TemplateBinding Text}` keeps a property of a part equal to the control's; named parts can be changed by the template's triggers.
- Code: `new UI.ControlTemplate(func (UI.Element owner) => { ...; return root })`, `template.Bind("txt", "Text", "Text")` (part, property of the part,
  property of the control), `template.AddTrigger(trigger)`, `element.Template = template`. `element.FindPart("bd")` finds a part.
- `Label`, `Button` and `CheckBox` take templates. A `TextBox` always draws itself (caret and selection).
- Event handlers do not work inside a template - react to the control itself. `{Binding Text, RelativeSource=TemplatedParent}` reads any member of the control (`{TemplateBinding}` is the short form for a property), `{Binding ..., ElementName=...}` an element of the view.

## Data templates

A data template builds the element that shows one data item - a row of a `ListBox` or `ListView`:

```xml
<Resources>
  <DataTemplate Key="Person">
    <StackPanel Orientation="Horizontal" Spacing="6">
      <Label Text="{Binding Name}"/>
      <Label Text="{Binding Address.City}"/>
    </StackPanel>
  </DataTemplate>
</Resources>
<ListBox ItemsSource="{Binding People}" ItemTemplate="Person"/>
```

In code: `list.ItemTemplate = new UI.DataTemplate(func (any item) => { return new UI.Label(item.Name) })`. `{Binding}` without a path is the item
itself; `{Binding DataContext.Title, RelativeSource=Ancestor:ListBox}` reads the context of the list, `{Binding Text, ElementName=filter}` a named element of the view. Rows built by a template are for display only. More on lists: [lists and trees](lists.md).

## Binding

A binding ties a property of an element to a property of another object - the **data context** of a markup window, or any object in code:

| Markup | Meaning |
| --- | --- |
| `Text="{Binding Name}"` | follows `Name` of the data context (`window.SetDataContext(context)`) |
| `{Binding Player.Stats.Hp}` | a path through objects; replacing an object on the way reconnects |
| `Mode=TwoWay` | the element writes back (a `TextBox` while typing, a `CheckBox` when toggled) |
| `Mode=OneTime` | read once |
| `Converter=Upper` | a converter in between |
| `ElementName=peopleList` | the source is another named element (`{Binding SelectedItem.Name, ElementName=peopleList}`) |
| `RelativeSource=Self` / `Parent` / `TemplatedParent` / `Ancestor:ListBox[:2]` | the source is the element itself, its parent, the control of a template, or an ancestor of a type; the path starts at that element (`{Binding Width, RelativeSource=Ancestor:ListBox}`) - also in a data template |

In markup bindings are built on [probes](../language/16-probes-and-reflection.md): nothing polls, a write to the source field updates the element. A
property with only a `get` follows the fields its getter reads.

In code: `element.Bind("Text", source, "Name", twoWay, converter, once)` - reconciled at every layout; the sources of a relation: `element.Bind("Text", undefined, "DataContext.Title", false, undefined, false, UI.BindingSource.Ancestor, "ListBox", 1)`. Details and the checks of the translator: [markup](markup.md#binding-sources-the-data-context-elementname-relativesource).

```fire
#import "ui"

class Settings {
    public string User = "ada"
    public bool Loud = false
}

var fb = new Framebuffer(300, 120)
var win = new Window(fb, "Binding in code")
var ui = new UI.Root(fb, win)
var settings = new Settings()
var box = new UI.TextBox("", 10, 10)
box.Bind("Text", settings, "User", true)          // two-way
var echo = new UI.Label("", 10, 50)
echo.Bind("Text", settings, "User")               // one-way
ui.Add(box)
ui.Add(echo)
ui.Run()
```

### Converters

A converter is a class with `any Convert(any value)` (source to element) and, for `TwoWay`, `any ConvertBack(any value)`; deriving from
`UI.Converter` gives the identity for the one you leave out.

```fire
class UpperConverter : UI.Converter {
    public override any Convert(any value) { return value?.ToUpper() }      // undefined when the path is broken
}
```

In markup a converter is declared with a key - `<Converter Key="Upper" Type="UpperConverter"/>` in `<Resources>`. Four come with the library and
need no declaration: `Not` (`UI.NotConverter`, a bool turned round), `IsEmpty`, `NotEmpty` (a text or list is empty / not empty) and `Text` (any value
as text).

## Resources

Every element can hold named values, and the root holds the last ones:

| Markup | Code |
| --- | --- |
| `<Resources>` of the window | `ui.Resources.Set("accent", brush)`, `element.Resources().Set(...)` |
| a style or template key | `ui.Resources.AddStyle(style)` |
| | `element.FindResource("accent")` - searched upwards from the element, last in the root; `undefined` if there is none |

A `ResourceDictionary` owns its values and styles; `Merge(other)` takes over the entries of another one.

## The theme

`ui.Theme` (`UI.Theme`) holds the colours every control falls back to:

| Field | Used for |
| --- | --- |
| `Back`, `Panel` | window background, panels |
| `Face`, `FaceHover`, `FacePressed`, `FaceDisabled` | buttons and other faces in their states |
| `InputBack` | text fields, lists |
| `Accent` | focus, selection, check marks |
| `AccentText` | text on the accent (the caption of the active pane, the hot dock guide) |
| `Text`, `TextDisabled` | text |
| `Selection`, `SelectionText` | selected text and rows |
| `ScrollTrack`, `ScrollThumb`, `ScrollThumbHover` | scroll bars |
| `MenuBack` | menus, tooltips, popups |
| `Bar`, `BarTray` | the bars (menu bar, tool strips, title bar) and the panel of the tool strips and the status bar while the desktop draws a material behind the window: colours with alpha over the material (`undefined`, the default: opaque like `Panel` and `Back`) |
| `Border`, `BorderFocus`, `Caret` (pens) | frames, the focus frame, the caret |
| `Font`, `FontSize` | the font of everything that names none |
| `TextSubpixel`, `TextContrast` | TrueType text: LCD anti-aliasing (0 off - the default -, 1 RGB, 2 BGR; used only while the window is opaque, no `WindowBackdrop` shown) and the contrast of small text (0..100, default 50) - see [text quality](../graphics/fonts.md#text-quality) |
| `Radius`, `PopupRadius`, `ShadowSize` | corners (4, 8) and shadows (8) - `Radius = 0` gives square controls |
| `Glass`, `Transparency` | effects (see [appearance](windows.md#corners-shadows-glass-and-acrylic)) |

`ui.Theme.SetColors(dark, accent)` sets all colours at once for a light or dark look with an accent (`0xRRGGBB`); brushes of your own that are not a
`SolidBrush` stay. `AccentText` and `SelectionText` get the text colour that reads best on the accent: `UI.Theme.ForegroundOn(back)` takes white, or black
where the accent is light (yellow, orange, light green) - by the WCAG contrast ratio (`UI.Theme.Contrast(a, b)`, `UI.Theme.Luminance(rgb)`); a third argument
`ui.Theme.SetColors(dark, accent, 0x202020)` gives it yourself. A list (`ItemsControl.FocusPen`) and a text box (`TextBox.FocusPen`) can have a focus frame of their own instead of
`BorderFocus` (a transparent pen: none). A change of the theme repaints everything. Usually you do not touch it: the root follows the system
([dark mode, accent, font](windows.md#the-look-of-the-system)).

### The look of spark

`UI.SparkTheme.Apply(root, dark = true, acrylic = true)` gives a root the colours of spark, the IDE of fire: the accent `#B70052`, the shell `#1B181E` (`Back`, `MenuBack`), the panels and
editors `#242028` (`Panel`, `InputBack`, `ScrollTrack`), header bands `#2B2631` (`Face`), the hover `#38323F`, the frames `#3C3544`, the text `#F4F0F2`, dimmed text
`#7E7388`, the scroll thumb `#4A4252`; pressed faces and selected rows are the accent over the panel (35 % and 45 %). spark has only a dark look - `dark: false` gives
the light look of `ui` with spark's accent. With `acrylic` the window gets `Backdrop.Acrylic`: where the desktop gives it, the shell colour is translucent over the
blurred desktop (`root.BackdropShown()`; the dock manager and the band of tabs leave their background out then), panels and editors stay opaque; the bars
(`Theme.Bar`: title bar, menu bar, tool strips - `Theme.BarTray`: the panel of the tool strips, the status bar) are spark's tint `AcrylicTint()` (white in the
light look) at `BarAlpha` (`0x80`) and `TrayAlpha` (`0x40`). `UI.SparkTheme.ApplyMaterial(root, dark, Backdrop.Mica)` chooses the material - spark's main
window lies on **Mica**, the windows of its dialogs keep acrylic. Over Mica the shell and the bars are open (`MicaBarAlpha` 0: the band at the top is Mica, as in
the programs of Windows 11) and the panel of the tool strips and the status bar are a layer over it, as WinUI's `LayerFillColorDefault`: `MicaLayerDark`
`#1E1A22` (the frame colour `#3C3544` halved, for contrast) at `0x4C` (30 %), `MicaLayerLight` white at `0x80` (50 %). What the desktop gave counts: Mica asked on Windows 10 gives acrylic and the bars of
acrylic; where it gives nothing (Linux, macOS, transparency off) every bar is opaque in the colours above. spark lets the user choose the material of its
main window (*Tools > Options > General*, *Window background*: Mica - the default -, Acrylic or None, the setting `spark.backdrop`); it calls
`ApplyMaterial` with that choice at once, so the bars follow it (`Backdrop.None`: opaque bars). Its own dialogs (welcome, assistant) keep acrylic; the
open, save and message dialogs of `dialogs` follow the choice and the theme (`Dialogs.DialogWindow.DefaultBackdrop`, `DarkMode`, `SparkLook`,
[dialogs](dialogs.md#the-look)); its panels in windows of their own take the main window's choice. The other colours of
spark are there for programs: `UI.SparkTheme.AccentText()` (`#FF479A`), `TextDim()`, `LineNumber()`, `HeaderText()`, `RowHover()`, `RowPressed()`, `Separator()`,
the fire colours `Magenta()`, `Purple()`, `WineRed()`, `Orange()`, `Yellow()`, `Comment()`, and `Error()`, `Warning()`, `AcrylicTint()`.

The look also colours code - the code editor and the code blocks of Markdown ([ui.code](code.md)) - with these fire colours (`UI.SparkTheme.CodeColors(dark)`):
keywords magenta, the types of the language purple, the names of classes, interfaces and enums lilac, strings yellow, characters wine red, numbers orange, comments grey, names and operators in the colour of the text; the light look has
the same hues, darker (the names of classes blue violet). A program gives its theme colours for code of its own with `root.Theme.CodeColors = new UI.CodeColors(dark, kinds)`: `kinds` are the colours
`0xRRGGBB` (an `int[32][]`) in the order of `UI.Code.TokenKind`, and the fields `LineNumber`, `CurrentLine`, `Selection`, `DebugLine`, `Match`, `MatchCurrent`, `Breakpoint`,
`Error` and `Warning` are the rest of the editor. They count only while the theme is as dark or light as `Dark` says.
