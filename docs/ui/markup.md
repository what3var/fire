# UI markup (`.fxml`)

The interface of a program can be designed in a markup file instead of being built in code. The file is XML in the style of XAML; the compiler turns it into a fire script
that defines **one class** - the base class of the code-behind. The code-behind (your script) inherits from it and overrides what it wants to react to, so it never needs to know
more of the generated code than the names it chose itself.

The elements are the ones of the library `ui` ([user interfaces](README.md)): the layout containers, the controls, lists, trees, menus, images and shapes.

```xml
<!-- Greeter.fxml -->
<Window Class="Greeter" Title="Greeter" Width="420" Height="200">
  <Resources>
    <Converter Key="Upper" Type="UpperConverter"/>
  </Resources>
  <Stack Left="10" Top="10" Width="400" Height="180" Spacing="6">
    <Label Text="Your name:"/>
    <TextBox Name="nameBox" Width="220" Text="{Binding Name, Mode=TwoWay}"/>
    <CheckBox Text="Shout" IsChecked="{Binding Shout, Mode=TwoWay}"/>
    <Label Text="{Binding Name, Converter=Upper}" Color="#C00000"/>
    <Button Name="ok" Text="OK" OnClick="Ok"/>
  </Stack>
</Window>
```

```
// Greeter.fxml.fire - the code-behind (in a project: next to Greeter.fxml)
#include "Greeter.fxml"                   // the script generated from the markup is included right here

class UpperConverter : UI.Converter {
    public override any Convert(any value) { return value?.ToUpper() }      // undefined when the path is broken
}

class Person {
    public string Name = "fire"           // public: the bindings of the markup read and write it
    public bool Shout = false
}

[Markup]                                   // makes the class usable as an element of other markup (and is in the file the templates make)
class Greeter : GreeterBase {              // the inheritance is declared here, in the code-behind
    public override undefined Ok(any sender) { print("Hello " + this.DataContext.Name) }       // overrides the (empty) handler of OnClick="Ok"
}

var window = new Greeter()
window.SetDataContext(new Person())
window.Run()
```

**Access** (SPEC 5.1.1): the generated class is the base class of the code-behind, not the code-behind itself, so the markup reaches only what is
public. Its elements with a `Name`, `UIRoot`, `Window`, `DataContext`, the handlers and `Run`/`Show`/`Open`/`Attach`/`SetDataContext` are public, its
helpers (`fx...`) private; the code-behind overrides a handler with `public override`, and the members a binding names (of the data context, of an element,
of the item of a template) are public - a binding reads public members only.

`SetDataContext` keeps an object that is handed to it (`new Person()` or `take model`); an object that belongs to someone else (`SetDataContext(model)`
with a variable of the caller) stays theirs and the window only points to it. Inside, it is `try context??.TakeTo(this)` ([Ownership](../language/13-ownership.md)),
so neither form gets a warning.

In a project the `#include` is not needed: the `.fxml` files of a project are compiled with it ([Projects and solutions](../tools/projects.md)), and the code-behind is simply a `.fire` file of the
project: by convention `Name.fxml.fire` next to `Name.fxml`. The templates **FXML Window** and **FXML View** (`forge new`, spark: Add > New) make both, and the code-behind
carries `[Markup]` from the start: `[Markup] class Name : NameBase { }`. The generated class is never the concrete class: `Class` always names a class that you write.
The solution explorer shows the markup as a node that opens: its first row **Designer** opens the markup editor (like a double click on the markup itself), below it is the code-behind.
**The class of the pair.** `Class="Greeter"` and `class Greeter : GreeterBase` in the code-behind are one name in two files. In spark they stay one: renaming the class of the code-behind
(*Edit > Refactor > Rename*) changes `Class` of the markup and `GreeterBase` everywhere (`HelloBase`); changing `Class` in the designer's Properties panel, or typing it and saving the markup, renames
the class of the code-behind, its base and their uses in the project; typing the class line of the code-behind and saving it changes `Class` of the markup ([spark](../tools/spark.md#rename-and-move)).
`Base="..."` keeps the name of the generated class whatever `Class` says. Renaming the files does not rename the class.

`#include` treats a file ending in `.fxml` like a script: it is translated on the fly, so there is nothing to keep in sync. `forge ui Greeter.fxml [-o Greeter.fire]` writes the generated
script (to look at it, or to ship it), and the editor shows it too (*Generated script* in the markup editor). Mistakes in the markup are reported with the line of the markup file.

## Namespaces

The root element says which namespace the markup belongs to and which other namespaces it uses:

```xml
<Window Class="Shop" namespace="App" namespace:m="App.Models" namespace:ui2="Widgets">
  <Resources>
    <Converter Key="Price" Type="PriceConverter"/>          <!-- unqualified: found in App, App.Models or Widgets -->
    <Converter Key="Name" Type="m:NameConverter"/>          <!-- App.Models.NameConverter -->
  </Resources>
  <Label Color="{Enum local:Palette.Accent}" Background="[ui2:Gradient #000000, #336699]"/>
</Window>
```

- `namespace="App"` puts the generated class into `namespace App` (`App.ShopBase`); `local:Name` is a name in it.
- `namespace:prefix="Name.Space"` binds another namespace to a prefix: `m:Person` is `App.Models.Person`.
- **The elements of the other packages are written with a prefix** (`ui` is the namespace of the elements without one): `namespace:dock="UI.Docking"` makes `<dock:DockManager>`,
  `<dock:ToolWindow>`, `<dock:Documents>`; `namespace:code="UI.Code"` the `<code:CodeEditor>` and `<code:FindBar>`; `namespace:host="UI.Host"` the `<host:HostView>`;
  `namespace:md="Markdown"` the `<md:MarkdownView>`. The binding is the import: the generated script gets the `#import` of the package by itself (`#import "ui.docking"`), the markup
  needs no more. An element of such a package without its prefix is the problem `E8036` that names the prefix to write.
- A type name without a prefix (a converter, `[Type ...]`) is looked up in the namespace of the markup first and then in all bound namespaces (the generated script carries a `#using` for
  each). As long as only one of them has the name, that is enough; when two bound namespaces have it, the compiler reports the name as ambiguous (`E4062`) - write it with its prefix.
- `{Enum ...}` and `{Static ...}` are fire code, and fire reaches a static member or an enum only by its full name (`#using` applies to type names): write them with a prefix (`{Enum m:Colors.Red}`) or fully qualified.

The `#using` lines of the generated script also apply to the file that includes it (`#include` inserts the script), so the code-behind can use the same names.

## Roots

The names `Window` and `View` are the two reserved roots. **Any other element can be the root** as well: the class then derives from the element and *is* it:

```xml
<!-- Toolbar.fxml -->
<Stack Class="Toolbar" namespace="App" Horizontal="true" Spacing="4">
  <Button Name="open" Text="Open" OnClick="OpenClicked"/>
  <Button Text="Save" OnClick="SaveClicked"/>
</Stack>
```

```
// Toolbar.fxml.fire
namespace App {
    [Markup]                                  // the class can be an element of other markup: <local:Toolbar/>
    class Toolbar : ToolbarBase {
        public override undefined OpenClicked(any sender) { ... }
    }
}
```

`ToolbarBase` is `class ToolbarBase : UI.Stack`. The root has no field and no `Name` (`E8042`: it is the object itself, `this` in the handlers and bindings); its attributes are set
on `this` in the constructor, which calls the constructor of the element (`base(...)`). A root from another namespace or package is written with its prefix (`<local:Toolbar Class="SearchBar" namespace="App">`),
and the class made from a root can be the root of another markup (visual inheritance); a class that contains itself or derives from itself is `E8037`.
The generated base class carries `[Markup]` itself, the derived class needs its own (markup that uses it without is `E8032`).

The attributes of a root are `Class` (the code-behind), `Base` (the name of the generated class), `namespace` and `namespace:prefix` ([namespaces](#namespaces)), `Binding` (`lax` or `strict`, the
[mode of the converters](#converters-lax-and-strict)), `DataType` (the class of the data context, [a declared data type](#a-declared-data-type)), for a window `Title`, `Width`, `Height`, `AutoSize`, `Resizable`, `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight` and the `UIRoot.` properties; the root of another element has the properties of that element as well.

## The generated class

For `<Window Class="Greeter">` the script defines `class GreeterBase` (`Base="..."` chooses another name). The boilerplate of a window or a view is not generated: it lives in two classes of the
library that are always there, `UI.Markup.Window` (`Framebuffer`, `Window`, `UIRoot`, `Run`, `Show`, `ShowMessage`, `Open`, `OnTick`) and `UI.Markup.View` (`View`, `Attach`). `GreeterBase` derives from
one of them (a program can use them without markup as well). `GreeterBase` has

| member | |
|---|---|
| a field per element with `name="..."` | typed with the class of the element: `UI.TextBox nameBox` |
| `Framebuffer`, `Window`, `UIRoot` | a `Window`: the framebuffer, the window and the `UI.Root` that is created for it (`Title`, `Width`, `Height` and the `UIRoot.` attributes from the root element, below) |
| `View` | a `View` (below) instead of the three above: a `UI.Panel` |
| one method per handler name | `undefined Ok(any sender) { }` - empty; the derived class overrides it. `sender` is the element |
| `Run(other = undefined)`, `OnTick()` | a window: `Run()` is the start of the program - it runs the window's manager ([Grafik – Framebuffer, Zeichnen und Fenster](../spec/GRAPHICS_LAYER.md), *Window managers*) on this thread until the windows are closed (if it already runs, the window is only shown there) and calls `OnTick()` once per cycle (override it for a loop of your own); `Run(other)` opens another window first (below) |
| `Show(modal = false)` | a window: shows it and goes on - a window manager that nobody runs yet gets a thread of its own, the program handles the events at its safe points and waits at its end until the window is closed. `Show(true)`: modal - returns when the window is closed, the other windows of the manager take no input meanwhile |
| `ShowMessage(text, caption, buttons, icon)` | a window: a message box over it (`UIRoot.ShowMessage`; with `dialogs` imported its message box with a symbol, centred over the window - [dialogs](dialogs.md#messages-from-anywhere-showmessage)); the answer as `UI.MessageResult` |
| `Open(other)` | a window: another window of the markup (an object of another generated class) or a `UI.Root` is attached to this one: this window's `Run`/`Tick` works it off as well, its own `OnTick()` is called in each cycle, until it is closed. Keep the other window alive as long as it is open (the call moves it under this window) |
| `Attach(container)` | a view: adds the panel to a container (the `UIRoot` of a window itself, a `Panel` or a `Stack`) |
| `DataContext`, `SetDataContext(context)` | only with bindings, see below |

The names of the generated members start with `fx`, plus `Framebuffer Window UIRoot View DataContext SetDataContext OnDataContextChanged Run Show ShowMessage OnTick Attach Open`: a named element or a handler must not use them (`E8042`, `E8043`).

`<View Class="Settings" Width="300" Height="200">` is the root of a part of an interface: no window of its own, but a panel that a window adds with `Attach` - the same markup language, so
that a window can be composed of views.

## Events of the window and of a view

The roots have events as the elements have them: the attribute names a method of the code-behind, `sender` is the window or the view object itself.

```xml
<Window Class="Main" Title="Notes" Width="520" Height="320" OnLoaded="Ready" OnClosing="Leave">
```

```fire fragment
class Main : MainBase {
    public override undefined Ready(any sender) { this.LoadNotes() }
    public override bool Leave(any sender) {
        if (!this.changed) { return true }
        return this.ShowMessage("Close without saving?", "Notes", UI.MessageButtons.YesNo) == UI.MessageResult.Yes
    }
}
```

| `<Window ...>` | the method | when |
|---|---|---|
| `OnLoaded` | `undefined M(any sender)` | once: the interface was built and painted for the first time, its sizes are known; what the handler changes is still in the first picture the user sees |
| `OnClosing` | `bool M(any sender)` | before the window closes, whoever closes it: `false` keeps it open (not overridden: `true`). All the ways to close: [windows](windows.md#closing-a-window) |
| `OnClosed` | `undefined M(any sender)` | once: the window has closed. After the `OnUnloaded` of its views, before `Run()` or `Show(true)` returns |
| `OnActivated`, `OnDeactivated` | `undefined M(any sender)` | the window became the active one, or is it no longer ([windows](windows.md#focus-and-activation)); looked at once per cycle |
| `OnResize` | `undefined M(any sender, int width, int height)` | the interface was brought to a new size of the window (`Root.OnResize`, logical pixels); not for the size it opens with |
| `OnKeyPreview` | `bool M(any sender, UI.Keys key, UI.KeyMods mods)` | every key first, before the elements: `true` uses it up (not overridden: `false`) |
| `OnDrop` | `undefined M(any sender, UI.DragData data, int x, int y)` | something from another program was dropped where no element takes it |
| `OnDragOver` | `UI.DropEffect M(any sender, UI.DragData data, int x, int y)` | the same place while it is dragged over the window: what a drop would do. Its content is not known yet (`data.Pending`); with the drop it is asked once more, and `None` refuses it (`OnDrop` is not called) |
| `OnDragLeave` | `undefined M(any sender)` | it left the window, went to an element that takes drops, or was refused |

| `<View ...>` | the method | when |
|---|---|---|
| `OnLoaded` | `undefined M(any sender)` | the view was added to an interface and painted there for the first time; before the `OnLoaded` of the window. Again when it was taken out and added again. A view on a tab page that was never shown is not loaded yet; one that is only hidden stays loaded |
| `OnUnloaded` | `undefined M(any sender)` | it was taken out of the interface (told with the next frame), or its window has closed. Not when the view object itself is destroyed: use the destructor for that |
| `OnResize` | `undefined M(any sender, int width, int height)` | it got another size after `OnLoaded` |
| `OnKeyPreview` | `bool M(any sender, UI.Keys key, UI.KeyMods mods)` | a key while the focus is inside the view, before the focused element: `true` uses it up |
| `OnDragStart`, `OnDragOver`, `OnDrop`, `OnDragLeave`, `OnDragDone` | as on every element | drag & drop with the view as the source or the target; `OnDragOver` and `OnDrop` make it a target (`AllowDrop`) |

In code they are members of `window.UIRoot` (`UI.Root.OnClosing`, ...) and of `view.View` (`UI.Markup.ViewPanel`). The generated class only sets the ones the markup names. The design view of
spark runs none of them. A web page ([http.pages](../networking/http.md)) is a `<View>`: its `OnLoaded` comes before the first HTML, `OnUnloaded` when the page has ended.

**Names.** The events are no members of the generated class, so a handler may be called like its event (`OnClosing="OnClosing"`), and an element and the root may share a method with the same
parameters. A name the class already uses is `E8043`. There is no attribute `OnTick`: `OnTick()` is a method of the window - override it. A window has no `OnDragOver` or `OnDragLeave` of its own (put
them on the outermost element) and a view no `OnClosing` (a view is taken out, not closed).

## The UI root of a window

The attributes `UIRoot.Name` of `<Window>` set a property of its `UI.Root` (the field `UIRoot`) right after it is made - the look of the whole window, without code
(the markup editor offers them with the other attributes of `<Window>`):

```xml
<Window Class="Main" Title="People" Width="520" Height="320" UIRoot.WindowBackdrop="Acrylic" UIRoot.Accent="0x8854D0">
```

| attribute | value | the same in code |
|---|---|---|
| `UIRoot.WindowBackdrop` | `None`, `Mica`, `Acrylic`, `Blur`, `Transparent` - the material of the desktop behind the window ([windows](windows.md)) | `window.UIRoot.WindowBackdrop = Backdrop.Acrylic` |
| `UIRoot.StartupPosition` | `Default`, `ParentCenter`, `ScreenCenter`, `Minimized`, `Maximized` - where the window opens ([windows](windows.md#where-a-window-opens)) | `window.UIRoot.StartupPosition = StartupPosition.ScreenCenter` |
| `UIRoot.WindowBackground` | a colour (`#RRGGBB`, `{Expr ...}` for a brush): what fills the window behind the interface | `window.UIRoot.WindowBackground = new SolidBrush(...)` |
| `UIRoot.AutoSize` | `true`/`false`: the window is as big as its content, follows it when it changes ([windows](windows.md#a-window-as-big-as-its-content)); the elements have the same `AutoSize` ([containers](containers.md#autosize)) | `window.UIRoot.AutoSize = true` |
| `UIRoot.Resizable` | `true`/`false`: may the user change the size of the window (no sizing border, no maximize button when `false`; `SetSize` and `AutoSize` still work) ([windows](windows.md#what-the-user-may-do-with-the-size-resizable-smallest-and-largest-size)) | `window.UIRoot.Resizable = false` |
| `UIRoot.MinWidth`, `UIRoot.MinHeight`, `UIRoot.MaxWidth`, `UIRoot.MaxHeight` | the smallest and the largest size of the window, logical pixels; 0: none (not the `MinWidth` of an element: that is the size of the element) | `window.UIRoot.MinWidth = 320` |
| `UIRoot.Dark` | `true`/`false`: the dark look, whatever the system says | `window.UIRoot.Dark = true` |
| `UIRoot.Accent` | the accent colour as a number (`0x8854D0`) | `window.UIRoot.Accent = 0x8854D0` |
| `UIRoot.Glass`, `UIRoot.Transparency` | `true`/`false`: glass behind menus, translucent surfaces and shadows | `window.UIRoot.Glass = false` |

`AutoSize`, `Resizable`, `MinWidth`, `MinHeight`, `MaxWidth` and `MaxHeight` can be written on `<Window>` without the prefix, like `Title`, `Width` and `Height`:
`<Window Class="Login" Title="Sign in" Resizable="false" AutoSize="true">` is `UIRoot.Resizable="false" UIRoot.AutoSize="true"`; `MinWidth` ... `MaxHeight` are
`UIRoot.MinWidth` ... `UIRoot.MaxHeight`. (On `<Window>` they are the settings of the window; the `MinWidth` of an element inside is the element's.)

The field is called `UIRoot`, not `UI`: `UI` is the namespace of the library, and a field of that name would hide it in the code of the class and of the code-behind
(`UI.Color.Rgb(...)` would mean the field).

## Where forge reads the elements from

The elements, their properties and events are not a table in forge: they are the annotated classes of the packages `windows`, `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` and `circuits.ui`
(`[Markup]`, [the generated reference](markup_reference.md) lists them), read from their **sources** when a markup file is translated. forge finds the sources in `FIRE_MARKUP_SOURCES`
(a folder with `ui/`, `ui.docking/`, ...; when it is set it is the only place), else in the `packages/` of the repository next to `native/`, else in `Source/` next to forge (`package-dist` and
the installers ship it), else in a `packages/` folder of the working directory. **Where none of them has the packages forge translates no markup**: every `.fxml` gives
`Name.fxml(1,1) E8090 The sources of the packages windows, ui, ... were not found: put them in Source/ next to forge, or set FIRE_MARKUP_SOURCES ...` ([errors](../tools/errors.md)) - in `forge ui`,
`forge generate`, the build of a project, `forge run`, the editor (the error list; nothing is offered then) and `forge markup-schema`. There is no older reader or table to fall back to. A program
without `.fxml` files is not affected.

## Elements and properties

Every element has the properties it shares with all others - `Left Top Width Height Visible Enabled HasFocus` (`HasFocus="true"`: the element has the keyboard focus when the window opens - the start focus; if several elements say so, the later one in the markup wins and only one has it; at run time `HasFocus` says whether it is focused and setting it moves the focus, [Focus and activation](windows.md#focus-and-activation)), `Margin` (`4`, `4,2` = horizontal, vertical, or `1,2,3,4` = left, top, right, bottom), `HorizontalAlign` and
`VerticalAlign` (`Fill Start Center End`; the earlier `Stretch Left Right Top Bottom` still work, see [containers](containers.md#alignment)), `Docked` (both `Fill`: [the element fills its container](containers.md#filling-a-panel-or-canvas)), `MinWidth MinHeight MaxWidth MaxHeight`, `Background` `Foreground` (colours), `Pen` (a pen: `#RRGGBB` or `#RRGGBB,3` with the width), `Font` (a font name for `Fonts.Get`, [Fonts: bitmap and TrueType text](../graphics/fonts.md); empty = that of the surrounding element) and `FontSize` (pixels), `ToolTip` (the text that appears when the pointer rests on the element), `Style`, `Template` (keys of
resources, see below), `Anchor` (the edges of a `Canvas`/`Panel` the element keeps its distance to: `Top, Left` (default), several of `Top Bottom Left Right`
separated by commas or `|`, or `None` - a flag enum takes several members this way) and `ZIndex` (the drawing order in any panel), see
[Absolute layout and anchors](containers.md#absolute-layout-and-anchors) - plus `Name`, and its own properties. The attached properties of the containers are written as in XAML: `Grid.Row`, `Grid.Column`, `Grid.RowSpan`, `Grid.ColumnSpan`, `DockPanel.Dock` (`Left Top Right Bottom`).
The attribute names are written in PascalCase (case does not matter when they are read). Each sets the field of the element with exactly the same name
(`Text` sets `button.Text`, `IsChecked` sets `IsChecked`, `OnClick` sets `OnClick`, `Left`/`Top` set `Left`/`Top`), so code and markup use the same names -
only the attached properties differ (`Grid.Row` sets `GridRow`, `DockPanel.Dock` sets `Dock`) and `Orientation` of a stack sets `Horizontal`.
The old names `x`, `y`, `halign`, ... are reported with the new one.

| element | properties | events |
|---|---|---|
| `Panel`, `Canvas` (container: children are positioned by `Left`/`Top`/`Width`/`Height` and kept by their `Anchor`) | `ShowBorder`, `Filled` | |
| `Stack` (container, one row or column) | `Orientation` (`Horizontal`/`Vertical`), `Horizontal`, `Spacing`, `Padding`, `ShowBorder`, `Filled` | |
| `StackPanel` (like `Stack`, but fits its content instead of 100 x 100) | the same | |
| `DockPanel` (container) | `LastChildFill`; the children say `DockPanel.Dock` | |
| `WrapPanel` (container) | `Vertical`, `ItemWidth`, `ItemHeight` | |
| `FlowPanel` (container: text with elements in it; the text between the elements is a `Run`) | `LineSpacing`, `ShowBorder`, `Filled` | |
| `Run` (a piece of text in a `FlowPanel`) | `Text`, `Color` (and `Font`, `FontSize`) | |
| `LineBreak` (a new line in a `FlowPanel`) | | |
| `Grid` (container) | `Rows`, `Columns` (`"60, *, auto"`); the children say `Grid.Row` and so on | |
| `Border` (one child) | `Padding`, `Thickness`, `CornerRadius` (rounded corners; half the height: a pill) | |
| `TitleBar` (container: a `DockPanel` - children at `DockPanel.Dock="Left"`/`Right`, the last one fills - with the buttons of the window at its right end; [windows](windows.md#a-title-bar-of-your-own)) | `ShowButtons`, `ShowMinimize`, `ShowMaximize`, `CanMinimize`, `CanMaximize`, `CanClose`, `ButtonRule`, `BarHeight`, `ButtonWidth`, `MakeFrameless`, `KeepDesktopFrame`, `ResizeBorder`, `LastChildFill`, `ShowBorder` | `OnClose` (instead of closing the window) |
| `ScrollViewer` (one child) | `VerticalScrollMode`, `HorizontalScrollMode` (`Disabled Auto Visible`) | |
| `ToolBar` (container: buttons and `Separator`s) | `ShowBorder`, `Filled` | |
| `Label` | `Text`, `Color` (the text brush), `WordWrap` | |
| `Button` | `Text`, `Icon` (a symbol of `UI.Icons` such as `Up`, or path data `M 8 1 L 15 8 L 1 8 Z`), `Image` (an image file, embedded), `IconSize`, `ContentAlign` (`Start Center End`), `WordWrap` | `OnClick` |
| `CheckBox` | `Text`, `IsChecked` | `OnChange` |
| `TextBox` | `Text`, `Hint`, `PasswordChar`, `MaxLength`, `ReadOnly`, `UndoLimit` | `OnChange`, `OnEnter` |
| `TextArea` (several lines) | `Text`, `MaxLength`, `ReadOnly`, `WordWrap`, `AcceptsReturn`, `AcceptsTab`, `TabSize`, `UndoLimit` | `OnChange` |
| `code:CodeEditor` (the code editor of [`ui.code`](code.md); `namespace:code="UI.Code"`) | `Text`, `Language` (`fire`, or none), `ReadOnly`, `ShowLineNumbers`, `ShowMarkers`, `ShowFolding`, `TabSize`, `InsertSpaces`, `AutoIndent`, `AutoComplete`, `HighlightCurrentLine`, `MatchBrackets`, `HoverDelay`, `WordWrap`, `WrapColumn`, `FindBar` (`{Expr this.find}`: a `FindBar` above it) (and `Font`, `FontSize` like every element) | `OnChange`, `OnCaret`, `OnCompletion(offset)`, `OnHover(offset, line, column)`, `OnSignatureHelp(offset)`, `OnCtrlClick(offset)` |
| `FindBar` (the find bar of [`ui.code`](code.md#the-find-bar)) | `Target` (`{Expr this.code}`: the editor, made before it), `MatchCase`, `WholeWord`, `UseRegex` | `OnClose` |
| `md:MarkdownView` (the document view of [`markdown`](markdown.md); `namespace:md="Markdown"`) | `Text` (the Markdown), `BasePath` (where relative images are), `Padding`, `HighlightCode`, `TaskMarks` | `OnLink(url)` |
| `host:HostView` (a program in another process, [`ui.host`](host.md); `namespace:host="UI.Host"`) | `Program` (a `.fire` file, a project or a `.fbc`), `Arguments`, `WorkingDirectory`, `AutoStart` | `OnMessage(line)`, `OnExited(code)` |
| `AutoSuggestBox` (`<Suggestion>text</Suggestion>`) | `Text`, `MaxLength`, `MaxSuggestions`, `DisplayMember` | `OnChange`, `OnEnter`, `OnChosen` |
| `ListBox` (`<Item>text</Item>`) | `DisplayMember`, `SelectedIndex` | `OnSelect`, `OnActivate` |
| `ComboBox` (`<Item>text</Item>`) | `DisplayMember`, `SelectedIndex`, `MaxDropDownItems`, `ItemsSource` | `OnSelect` |
| `ListView` (`<Column Header="Name" Member="Name" Width="100"/>`) | `DisplayMember`, `SelectedIndex` | `OnSelect`, `OnActivate` |
| `TreeView` (`<TreeNode Text="..." Expanded="true">`, nested) | `Indent`, `SelectionMode` (`Single Multiple`, [several nodes](lists.md#selecting-several-nodes)) | `OnSelect`, `OnActivate`, `OnSelectionChanged` |
| `RadioButtons` (`<Item>text</Item>`) | `Header`, `Horizontal`, `Spacing`, `SelectedIndex` | `OnChange` |
| `Slider` | `Minimum`, `Maximum`, `Value`, `Step`, `LargeStep` (numbers: `0.5`, `-10`, `100`), `ShowValue`, `Decimals` | `OnChange` |
| `Stepper` (`<Item>text</Item>`) | `DisplayMember`, `SelectedIndex`, `Wrap`, `ItemsSource` | `OnChange` |
| `MenuBar` (`<Menu Header="File">` with `<MenuItem Header="Open" Shortcut="Ctrl+O" Checkable="true" IsChecked="true" Enabled="false" ToolTip="Opens a file" OnClick="Open">`, nested items, `<MenuSeparator/>`) | | `OnClick` of the items |
| `ContextMenu` (in any element: `<MenuItem>`s and `<MenuSeparator/>` as in a `Menu`, [context menus](menus.md#context-menus)) | | `OnClick` of the items |
| `Separator` | | |
| `Image` | `Source` (a path: the file is embedded, see [Resources: files inside the program](../stdlib/resources.md)), `Stretch` (`None Fill Uniform UniformToFill`) | |
| `Rectangle`, `Ellipse` | `Fill` (colour), `Stroke` (pen) | |
| `Line` | `X1 Y1 X2 Y2`, `Stroke` | |
| `Path` | `Data` (`"M 0 0 L 40 0 L 20 30 Z"`, see [shapes](shapes.md#path-and-geometry)), `Fill`, `Stroke` | |
| `DrawingCanvas` | `Continuous` | `OnPaint(canvas)`, `OnMouseDown(x, y, button)`, `OnMouseMove(x, y)`, `OnMouseUp(x, y, button)` |
| `ProgressBar` | `Minimum`, `Maximum`, `Value` (numbers), `IsIndeterminate`, `ShowText`, `IndeterminateWidth`, `Speed` | |
| `SplitPanel` (two elements at most: the first and the second pane) | `Orientation` (`Horizontal`/`Vertical`), `Horizontal`, `MinFirst`, `MinSecond`, `Position`, `Ratio` (a number), `KeepRatio`, `SplitterSize` | `OnSplitterMoved` |
| `TabControl` (`<TabItem Header="..." CanClose="true" IsDirty="true" ToolTip="...">` with one element: the page) | `SelectedIndex`, `AllowReorder`, `Shortcuts`, `MostRecentOrder`, `ShowBorder`, `MaxTabWidth` | `OnSelect`, `OnClosing(tab)` -> `bool`, `OnClosed(tab)`, `OnReorder(from, to)` |
| `PropertyGrid` | `NameWidth`, `Categorized`, `SelectedObject` (`{Binding ...}` or `{Expr ...}`) | `OnChanged(item)` |
| `DataGrid` (`<DataGridColumn Header="Name" Member="Name" Width="120" Type="Integer" ReadOnly="true" Sortable="false" MinWidth="40"/>`; `Type`: `Auto Text Number Integer Bool`) | `SelectedIndex`, `RowHeight`, `ItemsSource` | `OnSelect`, `OnCellEdited(row, column)`, `OnCommit(row, column, value)` -> `bool`, `OnSort(column, descending)`, `OnContextMenu(row, holder)` (a right click on a row: it is selected, the program adds the rows of the menu to `holder`) |
| `dock:DockManager` (of [`ui.docking`](docking.md#in-markup); `namespace:dock="UI.Docking"`) | `LeftSize`, `TopSize`, `RightSize`, `BottomSize`, `SeparateWindows` | see [docking](docking.md#in-markup): `<dock:ToolWindow>`, `<dock:Documents>`, `<dock:ToolStrip>`, `<dock:StatusBar>` |

The table names the usual ones; the complete list - every element with all its properties and events, as the classes of the packages say it - is the generated page [markup reference](markup_reference.md) (`forge markup-schema --docs`).

**Handlers that give back a value:** `OnClosing` and `OnCommit` ask the program - the generated handler is `bool Closing(any sender, UI.TabItem tab) { return true }`,
an override gives back false to keep the page (or refuse the value). The elements of another package (`code:CodeEditor`, the docking) are written with the prefix of their namespace; the generated code imports the package.

Not in markup (set them in the code-behind): the items of a `PropertyGrid` (it shows `SelectedObject`;
`Add...` in code) - see the
[roadmap](../ROADMAP.md#14-ui-markup-fehlende-eigenschaften). The window's top element does not stretch to the window by itself: write `Docked`
([filling the window](containers.md#filling-the-window)).

### Switches

A `bool` property needs no value: its name alone is `true`, with a `!` in front `false`.

```xml
<Panel Docked>
  <CheckBox Text="Backup" IsChecked !Enabled/>
</Panel>
```

is the same as `<Panel Docked="true">` and `<CheckBox Text="Backup" IsChecked="true" Enabled="false"/>`. This works for every `bool` property: of the
elements, of the root (`<Window Resizable>`), of [your own classes](#members-of-your-own-classes-property-elements-converters-text). Everything else needs its value: `<Button Text/>`, `<Button OnClick/>` and
`<Button Name/>` are the error [E8052](../tools/errors.md). `!Enabled="true"` is an error (`E8005`), and so are `Docked Docked` and `Docked !Docked`: an attribute is there once (`E8006`).
The switches exist only in the start tag of an element in `.fxml`; the `Value` of a `Setter` is written out.

`<Button>OK</Button>` is `<Button Text="OK"/>`, `<Item>Alice</Item>` is `<Item Text="Alice"/>`. A `Stack`/`StackPanel`/`DockPanel`/`Grid`/`WrapPanel` lays out its children itself (their `Left`/`Top` are ignored), in a `Panel` or
`Canvas` they are positioned. A handler of an event with parameters gets them after `sender`: `OnMouseDown="Down"` calls `Down(sender, x, y, button)` - the generated method is
`undefined Down(any sender, int x, int y, int button)` (`OnPaint`: `UI.DrawingCanvas canvas`); an override may take them as `any` as well.

**Values** are read by the type of the property: a whole number (`12`, `-3`, `0x1F`), a number with a fraction (`0.5`, `-2`: `Slider`), `true`/`false`, a text, a colour (`#RRGGBB`, `#RGB` or the raw value, see `UI.Color`; colour properties are **brushes** - the generator wraps the value in `new SolidBrush(...)`),
`Horizontal`/`Vertical`, one of the names of an enum (`Left`), a margin, a pen. A value that does not fit is an error. In braces a value can be

- `{Enum Colors.Red}` (or `{Static Colors.Red}`): an enum member or constant of your script, used as it is - for every number or colour property;
- `{Expr some.expression()}`: any fire expression (for a colour property it is a ready-made `Brush`, e.g. `{Expr new SolidBrush(0x80FF0000)}`);
- `{Binding ...}`: a data binding (below); `{TemplateBinding ...}`: inside a control template (below);
- `{I18n domain:key}` (or `{I18n key}` for the domain `app`): a translated text of [i18n](../i18n/README.md#in-ui-and-the-markup) - only for text
  properties (`Text`, `Header`, `ToolTip`, `Hint`, ...); the generated code binds the property (`I18n.Bind`), so the text follows a change of `I18n.Culture`.

A text that starts with a brace is written `{}{like this}`.

**Values with a unit.** A number can carry a unit, as in code: `HoverDelay="700ms"`, `DragExpandDelay="1.5s"`, `Size="5cm"`. The generated code has the literal as it stands in the markup, so the
rules are those of the assignment in code ([units](../language/05-units.md)): the value is converted into the unit of the member, a member with a unit takes no number without one, a member without a unit
takes none with one. That goes for attributes, property elements, setters and triggers of styles and templates, and the arguments of `[Type ...]`; a [binding](#data-binding) hands over what
the property of the source has, with its unit. In a text property `5cm` is a text. A value that does not fit - another dimension, a unit that nobody declares - is the error `E8050` at its place in the file, in the
words of the compiler; a whole number that may lose its fraction (`50um` for an `int : mm`) is a warning.

| member | takes |
|---|---|
| `defined int Width` | `12` |
| `int Size : mm` | `5cm`, `12mm` (a whole number in front of the unit) |
| `float Span : m`, `float:any m Reach` | `2.5cm`, `10km` |
| `any Free` | any plain value: a number with or without a unit, `true`/`false`, a text (`'5'` in quotes: always a text), `{I18n ...}`, `[Type ...]` |
| `[MarkupUnit "ms"] any Delay` | `700ms`, `2s`, and plain numbers (`700`), which count in that unit |

`[MarkupUnit "ms"]` stands on a member of type `any` and says what the type does not: that it is a quantity of this dimension. The markup then refuses a text and other units, and spark offers the units
in the completion and shows them in the Properties panel. It checks and converts nothing when the program runs - what the property does with the value is its own business.

**Objects:** `[Type Arg1, Arg2]` assigns a new instance of `Type` - the arguments go to its constructor: `Background="[SolidBrush #336699]"`, `ItemsSource="[Names 'Ada', 'Bob']"`.
An argument is a number (also with a unit: `2.5mm`), a text in quotes (`'it''s'` - single quotes are easiest inside an attribute; two quotes stand for one), `#RRGGBB` (a colour number),
`true`/`false`/`undefined`, `{Enum ...}`/`{Static ...}`/`{Expr ...}` or another object (`[Pair 1, [Point 2, 3]]`). The value is used as it is: a colour property gets the brush itself, not a
`SolidBrush` around it. The design view makes objects of the libraries (`UI.*`, `SolidBrush`, `Pen`); objects of your own classes are left out there, like `{Expr ...}`. An element of a class of your code (`<local:Toolbar .../>`) runs in the design view too, **in a sandbox** ([below](#code-at-design-time-and-at-run-time)), when the class and the files it needs are plain declarations; where it cannot run - the class is `[RuntimeOnly]`, its file has statements outside of classes, or its code threw (a `SandboxException` for a file written, a connection opened, ...) - it is drawn as a **placeholder** with the reason in a second label: a panel with the tag (`‹local:Toolbar›`) in a label; the attributes the element has as a `UI.Element` (`Width`, `Height`, `Margin`, `Visible`, ...) are kept, so it takes its place in the layout, the others are dropped; its children are placed inside the panel.
A text that starts with `[` and a name is written `{}[like this]`.

**Handlers:** `OnClick="Ok"` calls the method `undefined Ok(any sender)` of the object. The generated base class defines it empty, so a derived class overrides it - and a handler you do not
override does nothing. Mark the handler `override` (`public override undefined Ok(any sender) { ... }`, SPEC 5.1 - without it the type checker warns, `TC014`). (The method has to be declared with exactly the parameters of the generated one: a different parameter list would be an overload, not an override - with `override` that is the error `TC015`. It is `TC015` as well when the markup no longer has the event: the message says so and names the markup.)

## Members of your own classes: property elements, converters, text

A class of your project (or of a package) with `[Markup]` is an element by its prefix (`<local:Chart>`), and its public fields and properties are attributes. Three things go beyond
a plain attribute.

**Property elements.** A member can be written as a child element `<Owner.Member>`, as in XAML - for a value that is too big for an attribute, or one that is an element itself:

```xml
<local:Chart Name="c">
  <local:Chart.Items>              <!-- List<Series>: every element of the content is added -->
    <local:Series Title="a"/>
    <local:Series Title="b"/>
  </local:Chart.Items>
  <local:Chart.Header>             <!-- one object (a field of type UI.Element, or a class): exactly one element -->
    <Label Text="head"/>
  </local:Chart.Header>
  <local:Chart.Level>high</local:Chart.Level>   <!-- text: the same as Level="high" -->
</local:Chart>
<Button><Button.Text>Click me</Button.Text></Button>
```

- `Owner` is the element itself or one of its base classes (`<Button.Text>` inside a `Button`); the prefix is the one of the owner. The tag has no attributes, and a member is given once
  (as an attribute or as a property element).
- A member of type `List<T>` takes any number of elements of `T` (each is added, `Add`); any other member that holds an object takes exactly one element of its class; a member that holds a
  text, a number, a colour and so on takes the text of the element (trimmed), read as the attribute would be.
- The generated code makes the objects with `take` (the objects of a property element are owned by the element, [ownership](../language/13-ownership.md)).
- The problems are `E8070` (the tag cannot be a property element: wrong owner, no such member, attributes, given twice) and `E8071` (the content does not fit the member: empty, text
  and elements together, more than one element, an element of the wrong class), each with line and column ([error codes](../tools/errors.md)).

**Converters.** A class that has `public static T Parse(string)` and/or `public static T TryParse(string)` is a value type of the markup: an attribute (or the text of a property element) of that type is converted by the call -
`Level="high"` generates `this.c.Level = Level.Parse("high")`. `Parse` throws for a text it cannot read, `TryParse` gives `undefined`; which of the two the markup calls is the **binding mode**
([below](#converters-lax-and-strict)). `Path.Data` is converted by `UI.Geometry.Parse` (it is no class of your own: always the same).

**Text content.** The text between the tags of an element goes to the member marked `[Content]` that is a text (`[Content] public string Caption`: `<local:Chart>hello</local:Chart>`), or, without one, to the
text property of the element (`<Button>OK</Button>` is `Text="OK"`).

**Defaults for the designer.** The Properties panel of spark's designer shows, for an attribute that the markup does not give, the value the element really starts
with, and takes the attribute away when it is set back to it (flags compare as sets). That value comes from a **fresh instance** of the class: the design view's program
makes each element class it runs - in its sandbox ([SANDBOX.md](../spec/SANDBOX.md)), after the picture, with the constructor the markup uses (`[MarkupCreate]`, else the
public one with the fewest arguments) - and reads its properties by reflection; a constructor that changes a value wins over the initializer (`Canvas` sets `Filled`
false, a `Stack` is made 100 x 100). Where the instance gives nothing - the value is `undefined` or cannot be read, the class is `[RuntimeOnly]`, throws in the sandbox or
is a placeholder for another reason - the panel takes `[Default v]` of the member, the default as markup text (`[Default "Top, Left"]` on `Anchor`, `[Default 0]` on
`ZIndex`); without one it shows none. Nothing else uses `[Default]`: give it to a member whose class cannot be made at design time, and keep it the same as the value the class sets.

Names that stay overlays and are no fields: `Orientation` of a stack (the field is `Horizontal`), `Rows` and `Columns` of a `Grid` (setter methods marked `[Markup "Rows"]`), the attached
properties `Grid.Row` and `DockPanel.Dock`. `Path.Data` is a real property (`Geometry`; `SetData("...")` is still there).

### Converters: lax and strict

The binding mode of the markup is `lax` or `strict` and says what happens to a text that the converter of a class cannot read (a typo in an attribute: `Level="hgih"`):

| mode | a class with `Parse` and `TryParse` | with only `Parse` | with only `TryParse` | a text it cannot read |
|---|---|---|---|---|
| `strict` | `Parse` | `Parse` | `TryParse`, an `undefined` is an `ArgumentException` (`'hgih' is not a Level`) | an **exception** when the window is made (`new Window()`) |
| `lax` | `TryParse` | `Parse`, what it throws is caught | `TryParse` | `undefined` is **not assigned**: the property keeps the value it had (its default) |

So a class that has both is read by the one that fits the mode, and one that has only one of them is used in both modes, with the other mode's rule for a text it cannot read: `strict` makes
a `TryParse` that gives nothing an exception, `lax` catches the exception of a `Parse` (every exception that the call throws) and goes on without the property. In `lax` the markup never throws
for a text of a converter - the program starts with the default, in `strict` it stops at the first mistake. (A style or trigger with `<Setter Property="Level" Value="hgih"/>` gets the `undefined` in `lax`:
the setter is made with it and the property is set to `undefined` when it applies.)

The text is read when the window is made, so the generator cannot know it is bad: there is no warning at translation time for a class of the program (the markup of the
built-in kinds - numbers, colours, enumerations - is checked when it is translated, in both modes: `E8050`).

**Where the mode comes from**, the first that is given:

1. `Binding="lax"` or `Binding="strict"` on the **root** of the markup file (`<Window Class="Main" Binding="strict">`; like `Class`, `Base` and `namespace` it is a name of the root, not a property of the element)
   - it decides for that file. Another word is `E8050`.
2. The project setting **`markupBinding`** (`"lax"` or `"strict"` in `settings` of the `.fireproj`, [projects](../tools/projects.md)) - for all the markup files of the project (and of a library, its own).
3. The **type checking** of the project: `--types strict` of the command line, else `typeChecking: "strict"`, gives `strict`; `lax` (the default of both) gives `lax`. So a project that is checked strictly
   is also strict about its markup without another setting.

`#strict` / `#lax` at the top of a code file apply to that file only (the code-behind); a markup file has `Binding` for the same purpose, because a converter is only found in a project (it is a class of the
project, `local:`), and a markup file included by a script without a project has none. (Such a file - `#include "X.fxml"` of a script that is no part of a project - looks the classes of
`local:` and of a [`DataType`](#a-declared-data-type) up in the text of the script that includes it.)

## Styles, triggers and templates

In `<Resources>` (next to the converters):

```xml
<Resources>
  <!-- without a key: the style of ALL buttons (labels, ...) of this interface -->
  <Style Target="Label"><Setter Property="Color" Value="#0000C8"/></Style>
  <!-- with a key: for the elements that say style="Primary" -->
  <Style Key="Primary" Target="Button" BasedOn="Base">
    <Setter Property="Background" Value="#3366AA"/>
    <Setter Property="Margin" Value="2,1"/>
    <Trigger Property="Hover" Value="true">                <!-- while the button is hovered -->
      <Setter Property="Background" Value="#4477BB"/>
    </Trigger>
  </Style>
  <ControlTemplate Key="Fancy" Target="Button">             <!-- the look of a control: ONE root element -->
    <Border Name="bd" Background="#33AA66" Padding="4">
      <Label Name="txt" Text="{TemplateBinding Text}"/>      <!-- follows the property of the control -->
    </Border>
    <Trigger Property="Pressed" Value="true">
      <Setter Target="bd" Property="Background" Value="#AA3333"/>   <!-- target: a part of the template -->
    </Trigger>
  </ControlTemplate>
</Resources>
<Button Text="Go" Style="Primary"/>
<Button Text="Go" Template="Fancy"/>
```

`Target` of a style or template is an element of this table (or `Element`: the shared properties). The properties of a setter are the ones of that element; a trigger tests one of them or `Hover`, `Pressed`, `Focused`, `Dark`
(more conditions with `<Condition Property="..." Value="..."/>`, in a template with `Source="partName"` to test a part). A property that a method sets (`Rows`, `Data`) cannot be set by a style. Event handlers are not available
inside a template (react to the control itself); `{TemplateBinding}` follows a property of the control, and `{Binding ..., RelativeSource=TemplatedParent}` or `{Binding ..., ElementName=...}` reads any member of it or an element of the view ([binding sources](#binding-sources-the-data-context-elementname-relativesource)). Everything is explained in [styles, templates and binding](styling.md); the generated script builds `UI.Style`, `UI.Trigger` and `UI.ControlTemplate` objects (`fxStyle_Key`, `fxTemplate_Key` are fields of the class).

## Lists with data: DataTemplate, CollectionView, ItemsSource

`ListBox` and `ListView` can take their rows from data instead of `<Item>` children:

```xml
<Resources>
  <DataTemplate Key="Person">                          <!-- one row: ONE root element; bindings go to the ITEM -->
    <StackPanel Horizontal="true" Spacing="6">
      <Label Text="{Binding Name, Converter=Upper}"/>
      <Label Text="{Binding Address.City}"/>
    </StackPanel>
  </DataTemplate>
  <DataTemplate Key="Plain"><Label Text="{Binding}"/></DataTemplate>      <!-- {Binding} without a path: the item itself -->
  <CollectionView Key="ByName" Source="{Binding People}" SortBy="Name" Descending="false" filter="{Expr func (p) on this => { return p.Age > 17 }}"/>
</Resources>
<ListBox View="ByName" ItemTemplate="Person" SelectedIndex="{Binding Selected, Mode=TwoWay}"/>
<ListBox ItemsSource="{Binding Names}" ItemTemplate="Plain"/>
```

- **`ItemsSource`** is a list: `{Binding path}` (a list of the data context - when the context replaces the list the control follows, when the list changes the rows change) or `{Expr ...}`. The control does not own the list.
- **`<CollectionView Key=...>`** is a sorted / filtered view of a list (`UI.CollectionView`): `Source` (`{Binding}` or `{Expr}`, read only), `SortBy` (a property of the items), `Descending`, `Filter` and `Comparer`
  (`{Expr ...}`: lambdas; write `&lt;` for `<` inside an attribute, as everywhere in XML). A list says `View="Key"`; give either `View` or `ItemsSource`. The view is a field of the class, `fxView_Key`, so the code-behind can change it (`fxView_ByName.SortBy("Age")`, `Invalidate()`).
- **`<DataTemplate Key=...>`** builds one set of elements per item (`UI.DataTemplate`, the field is `fxData_Key`). `{Binding Path, Mode=..., Converter=...}` inside it binds to the item (`Path` through objects, empty = the item
  itself, which is read only); `TwoWay` writes into the item. There are no names, handlers or `TemplateBinding` in a data template, and the rows only show data (they do not take input); `ElementName=` (a named element of the view) and `RelativeSource=` (`Self`, `Parent`, `Ancestor:ListBox`)
  reach what is outside the row ([binding sources](#binding-sources-the-data-context-elementname-relativesource)): `{Binding DataContext.Title, RelativeSource=Ancestor:ListBox}` reads the context of the list.
  A text property shows any value as its text. Without `ItemTemplate` a row shows the item as text (`DisplayMember` names the property).
- `SelectedIndex="{Binding Selected, Mode=TwoWay}"` ties the selection to the data context in both directions.
- The design view cannot run the data: a list with `ItemsSource` or `View` shows three empty rows, and the bound texts of the data template read `‹path›`.
- Keys of styles, templates, data templates and views share one namespace.

## Data binding

`{Binding Path, Mode=..., Converter=..., ElementName=..., RelativeSource=...}` ties a property of an element to a property of the **data context** - the object given to `SetDataContext(obj)` -
or, with `ElementName` or `RelativeSource`, to a property of another element ([binding sources](#binding-sources-the-data-context-elementname-relativesource)). It is built on `probe` (SPEC 8.14): nothing polls, the property changes when the source field is written.

- **Path**: `Name`, or a path through objects: `Player.Stats.Hp`. Every object on the way is watched, so if `Player` is replaced the binding connects to the new one. An `undefined` on the way (see *A broken path* below) makes the value `undefined`.
- **Fields and properties**: the last step of a path may be a field or a property with `get`/`set`. A write to either (also through the setter of a property) updates the target, and a `TwoWay` binding writes through the setter. A property that only computes its value from other
  members (`get` without `set`) follows its sources: when a field (or settable property) that its getter reads is written, the getter runs again and the target gets the new value
  (SPEC 8.14 - what the getter reads through other objects, `this.Player.Name`, is not followed).
- **Mode**: `OneWay` (default; the source changes the property), `TwoWay` (the property writes back to the source as well - a `TextBox` or `TextArea` as the user types, a `CheckBox` when it is toggled; a write
  that does not change the value stops there, so a converter that normalizes a value cannot make the two chase each other), `OneTime` (read once when the context is set).
- **Converter**: the key of a converter that sits between the two sides. A converter is a class with `any Convert(any value)` (source to property) and, for `TwoWay`, `any ConvertBack(any value)`;
  deriving from `UI.Converter` supplies the identity for the one you do not write. Declare them in `<Resources><Converter Key="Upper" Type="UpperConverter"/></Resources>`; these come with the library
  and need no declaration: `Not`, `IsEmpty`, `NotEmpty`, `Text` (`UI.NotConverter`, ...).
- `SetDataContext(obj)` disconnects the old context and connects the new one; `SetDataContext(undefined)` disconnects it, and the bound properties go back to their defaults (a broken path, below).
- **The data context belongs to the element** (every `UI.Element` has `DataContext` and `SetDataContext(obj)`, and a window or view the same): an element that was given no context of its own takes the one of its parent - when it
  is added to the parent, and again whenever the parent's context changes later (`Panel.Add`, `Border.SetChild`, `ScrollViewer.SetContent`, `SplitPanel` and `TabControl` pass it on; `OnDataContextChanged()` is called on every element
  that follows). So a control written in markup (`<Stack Class="Toolbar">`, bindings inside it) works with the context of the window it is put into, and a context of its own (`toolbar.SetDataContext(other)`) overrides it for the
  element and what is inside; `SetDataContext(undefined)` gives it up again. A window's or view's `this.DataContext` (read) is the context of its root panel; a view that is attached to a container follows the container's.
  **The `DataContext` attribute** of an inner element gives that element (and what is inside) another context: `<Stack DataContext="{Binding Selected}">`. It takes `{Binding path}` (the path starts at the
  context of the parent; `{Expr ...}` and `[Type ...]` give the object itself), no literal text, and it is one-way. The bindings inside follow it, also those of a custom element. A path that breaks gives back the
  context of the parent. The context reaches the containers of `ui.docking` (`DockManager`, tool windows, panes, floating windows, strips, document groups) and the rows of a list (`ListBox`, `ComboBox`, ...,
  the `Element`s of an `ItemsControl`). **The row of a list has its item as its context** (`ListBox`, `ListView`, `DataGrid`): `{Binding Name}` in a row follows the item, an undefined item gives an undefined context; the row without a template is text as before, `SelectedItem` is unchanged. A row reaches the context of the list with `RelativeSource=Ancestor:ListBox` ([binding sources](#binding-sources-the-data-context-elementname-relativesource)). The nodes of a `TreeView` are no elements and have none.
  A control template's elements follow the control, not the data context.
- **A broken path**: when a step of the path is `undefined` - no data context yet, `{Binding SelectedItem.Name, ElementName=list}` while nothing is selected (`Select(-1)`), a `Player`
  that is set to `undefined`, or a last step that is `undefined` itself - the value of the binding is `undefined`, and it is passed on, not skipped: the property does not keep the
  old value. The converter gets `undefined` (write it so that it copes: `return value?.ToUpper()`; the built-in ones do - `Not` passes it on, `IsEmpty` gives `true`, `NotEmpty`
  `false`, `Text` `""`), and what reaches the property is:

  | Property | gets for `undefined` |
  |---|---|
  | a text (`Text`, `ToolTip`, `Font`, ...) | `""` - an empty text |
  | any other (`IsChecked`, `Visible`, `Value`, `Width`, `SelectedIndex`, a colour, `ItemsSource`, ...) | its **default**: the value it had before the binding first wrote it, i.e. what the control starts with (`IsChecked` `false`, `Visible` `true`, `Width` `-1`, a colour or a list `undefined`) |

  The same holds for the bindings in a data template (`UI.Binding`, reconciled at every layout). `TwoWay` writes back only while the whole path of the source exists: typing into a
  `TextBox` whose path is broken changes the box, not the data - and nothing is created on the way. `OneTime` reads the value when the context is set, broken or not (in a data
  template it waits until the path exists). A step that names a member the object **does not have** (a typo) is something else: silent in the lax mode, an error in the strict mode ([broken bindings](#broken-bindings-what-happens)).

### Binding sources: the data context, ElementName, RelativeSource

A binding reads from one **source**; `Path` starts there. Without an option the source is the data context (in a data template: the item). Two options name another object, and a binding has one of them, never both (`E8051`):

| Source | Written | The path starts at |
|---|---|---|
| the data context (the item of a row) | `{Binding Name}` | the object given to `SetDataContext` / the item |
| a named element of the file | `{Binding Text, ElementName=head}` | that element; in a data template too (the row reads an element of the view around the list) |
| the element itself | `{Binding Width, RelativeSource=Self}` | the element that has the binding |
| its parent | `{Binding ToolTip, RelativeSource=Parent}` | `Parent` of the element (the row of a list: the list) |
| an ancestor of a type | `{Binding DataContext.Title, RelativeSource=Ancestor:ListBox}`, `Ancestor:Stack:2` | the nearest element of that type above, `:n` the n-th (1 is the default) |
| the control of a control template | `{Binding Text, RelativeSource=TemplatedParent}` | the control that the template is for (only inside a `ControlTemplate`: `E8054` elsewhere) |

The path starts **at the found element itself**, so what its data context is, is a step of the path: `DataContext.Title` of the list, `Width` of the list, `Items.Count`. `Ancestor:Type` takes the tag of an element (`ListBox`, `Panel`, `Stack`, also `ItemsControl`,
the base of the lists) or a class with its prefix (`Ancestor:local:Card`); a derived class is found as well (`Ancestor:Panel` finds a `Stack`). The wording `FindAncestor` of other systems is not used.

```xml
<Resources>
  <DataTemplate Key="Row">
    <StackPanel Horizontal="true">
      <Label Text="{Binding Name}"/>                                                  <!-- the item -->
      <Label Text="{Binding DataContext.Title, RelativeSource=Ancestor:ListBox}"/>    <!-- the context of the list -->
      <Label Text="{Binding Text, ElementName=filter}"/>                              <!-- an element of the view -->
    </StackPanel>
  </DataTemplate>
</Resources>
<TextBox Name="filter"/>
<ListBox ItemTemplate="Row" ItemsSource="{Binding People}"/>
<Label Text="{Binding ActualWidth, RelativeSource=Parent}"/>
```

- **Elements of the markup** (not in a template): the binding finds its source when the element is built, and again when the element is put into another container or a context above changes (`Remove` / `Add`): `Parent` and `Ancestor` follow the new place. Without such an element the binding is a broken path (below): `undefined`, no message.
- **Rows** (data template, control template) are polled with the list: the source is found at the first synchronisation, an `Ancestor` is searched again only when a tree changed (not at every layout; 400 rows with such a binding cost about the same as 400 with a binding to the item: about 0.7 s each in the test `BindingSourceTests`, including 20 cycles of the root).
- `ElementName` in a template names an element **of the file** (the data template does not have names of its own); an unknown name is `E8053` as everywhere. A named element that is not in the tree at that moment is a broken path.
- `{Binding RelativeSource=Self}` (without a path) gives the element itself as the value - for a converter, read only (`TwoWay` without a path is `E8054`).
- `TwoWay` works as with `ElementName`: the property writes into the member of the found element (`{Binding ToolTip, RelativeSource=Ancestor:Stack, Mode=TwoWay}`).
- From code: `element.Bind("Text", undefined, "DataContext.Title", false, undefined, false, UI.BindingSource.Ancestor, "ListBox", 1)` (`UI.BindingSource.Self`, `.Parent`, `.Ancestor`; the class key is the simple name of a class of the library, qualified for others), `element.FindAncestor("ListBox", 1)`, `element.IsKind("ListBox")`.
- **Checks at translation** (`forge ui`, the build): an unknown name in `Ancestor:Type` is `E8053` (`The binding names the type 'X', which is no element`), an unknown `RelativeSource` or level, and both options together are `E8051`. Two things are **warnings** that do not stop the build: the file is a window and there is no ancestor of that type anywhere in it
  (the element may be put into another tree later), and the first step of the path is no member of the class that is known there (`Self`, `ElementName`): in the strict mode (`Binding="strict"`, [below](#converters-lax-and-strict)) the second one is an error `E8053`. `Ancestor` never gives more than the warning: the ancestor may be a class that derives. Members that the class gets from `get_X` / `set_X`, from a base in another package or from a generated class are not reported.
  The warnings appear in the output of `forge ui`, in the output of a project build (`forge build`, `run`, `test`: `win.fxml(5,23): warning E8053: ...`, with the column; they do not stop the build, `--report json` has them as `"severity":"warning"` with `line` and `column`), in `markupModel` of the editor service (`severity: "warning"`) and so in the spark Error List and as a yellow squiggle in the markup editor.
- The rename of a member leaves a binding with `ElementName` or `RelativeSource` alone: its source is not the data context of the file (it stays a hint).

### Broken bindings: what happens

A binding that cannot read its source is either a **state that can happen** (nothing is there yet) or a **bug** (a name that is wrong). The binding mode (`Binding="lax|strict"` of the root, the project setting `markupBinding`, `--types`, the project's `typeChecking`, else lax; [converters](#converters-lax-and-strict)) says what the second one does. The same rule holds for every binding - an element of the markup, a row of a data template, a control template, `ElementName`, `RelativeSource`, the `DataContext` attribute, a path with a converter, a nested path:

| Case | `lax` (the default) | `strict` |
|---|---|---|
| a step is `undefined` (no context yet, nothing selected, a `Player` set to `undefined`, an element that is not there *yet*) | the value is `undefined`, the property gets its default (a text `""`); no message | the same |
| a step names a **member that the object does not have** (a typo: `Nmae`, `Inner.Nmae`, `Innre.Name`) | **silent**: no exception, no message, the binding shows nothing (as `undefined`); a `TwoWay` binding writes nowhere | an **error**: when translating where the class of the source is completely known (`Self`, `ElementName`: `E8053`), else a `MissingMemberException` at run time (when the context is set for an element, when a row is laid out) |
| an unknown name (`ElementName`, converter, style, template, `Ancestor:Type`) | `E8053` when translating | the same |
| a wrong syntax of the option (`RelativeSource=Fortune`, both sources together, a binding without a path) | `E8051` / `E8054` when translating | the same |
| a **wrong type** (a text into `Width` of type int) | an `ArgumentException` when the value arrives: `The binding 'Num' gives 'x', but 'Label.Width' takes a value of type 'int'.` ([what fits](#what-a-property-takes-from-a-binding)) | the same |
| the class of the source is not known to the translator (the data context: the code-behind sets it) | nothing is checked, the member is looked for at run time (as in the first two rows) | the member is looked for at run time: a typo is the `MissingMemberException` |
| the data context with a declared class (`DataType`, [below](#a-declared-data-type)) | a path that names no member of the class is a warning `E8056` when translating; at run time as above | an error `E8056` when translating |

The translator also **warns** in both modes (`E8053`, a warning: the build goes on): the first step of a path with `Self`, `ElementName` or `Ancestor:Type` that the class has no member for - in the strict mode an error for `Self` and `ElementName` (the class is exactly known), a warning for `Ancestor` in both modes (the ancestor may be a class that derives) -, and an `Ancestor:Type` that is nowhere above the element in a window file. In the lax mode a typo of the *data context* is completely silent (nothing is known about it while translating); a `Self`/`ElementName`/`Ancestor` typo gives that warning but no exception.
Where the warnings are shown: [binding sources](#binding-sources-the-data-context-elementname-relativesource) (output of `forge ui` and of a project build, Error List, squiggle in the editor).

How it is built: the generated code of an element reads and watches a path step by step; in lax mode it asks `Reflect.Has` before it registers the probe of a step and reads with `UI.M.Step` (`undefined` for a missing member), in strict mode it uses the probe and the member access directly (the probe says `'App.Item' has no member 'Titel' - no probe can be registered there.`, a `MissingMemberException`). Rows are `UI.Binding`s: `Element.Bind(..., strict)` / `Binding.Strict` make `UI.M.PathHas(item, path, strict)` throw `MissingMemberException` instead of answering `false`; the generator passes `true` in strict documents. The cost in lax mode is one `Reflect.Has` per step when a binding is connected and when it is read; strict mode adds nothing.
A project that wants the exception for a typo in a path sets `Binding="strict"`.

### What a property takes from a binding

The value of a binding has no declared type; the generated code tests it and casts it to the type of the property, so the type checker says nothing about it, also in a program with `#strict`:

| The property | takes |
|---|---|
| `string` | every value, as its text (`{Binding Count}` in a `Text`) |
| `int` | an int, an enum value (its number), a char - no `float`, whose fraction would be lost: use a [converter](#converters-lax-and-strict) |
| `float` | an int, a float, an enum value |
| `bool`, an enum, a class, `List<T>`, `generic List` | a value of that type (or of a class derived from it) |

`undefined` fits everywhere: the property gets its default (a text `""`). Another value is an `ArgumentException` that names the property, its type and the path of the binding.

### A declared data type

The data context is set by the code (`window.SetDataContext(model)`), so the markup normally knows nothing about its class and a typo in a binding path is only found when the program runs
(the exception of the strict mode, above). `DataType` on the **root** says which class the data context is:

```xml
<Window Class="Shop" namespace="App" Binding="strict" DataType="local:Cart" Title="Shop" Width="400" Height="300">
  <Resources>
    <DataTemplate Key="Line"><Label Text="{Binding Product.Name}"/></DataTemplate>         <!-- the item: the element type of Lines -->
    <DataTemplate Key="Tag" DataType="local:Tag"><Label Text="{Binding Title}"/></DataTemplate>   <!-- the item, declared -->
  </Resources>
  <Stack>
    <Label Text="{Binding Total}"/>
    <Label Text="{Binding Totl}"/>                       <!-- E8056: 'App.Cart' has no member 'Totl' -->
    <ListBox ItemTemplate="Line" ItemsSource="{Binding Lines}"/>
    <Stack DataContext="{Binding Customer}"><Label Text="{Binding Adress.City}"/></Stack>
  </Stack>
</Window>
```

`DataType` is `local:Name` (a class of the namespace of the markup), `m:Name` (a bound prefix) or a qualified name (`App.Models.Cart`, `UI.Label`; a class of `ui` can be written without `UI.`); the class (or interface) can be
in the project, in a library or in a package. It names a class, not a markup element: it needs no `[Markup]`. With it the translator knows, for every binding that reads the data context:

- **the paths** `Total`, `Customer.Adress.City`: each step is looked up in the members of the class (fields, properties, methods; the base classes and interfaces count) and the next step in the declared type of that member;
  a step that names no member is **`E8056`** - an *error* in the strict mode, a *warning* in the lax mode (the build goes on, the editor shows a yellow squiggle) - at the attribute that holds the binding. The check stops where it cannot be sure
  (no false alarms): a member of type `any`, a number, a text, a generic type other than a `List<T>`, a class that is not completely known (a base that the index does not know, a class made from markup), a path with `[0]` or a method call. An `undefined` on the way
  is a normal state, as before (the *run-time* value is not looked at).
- **the rows of a list**: a `DataTemplate` has `DataType="..."` for its items, or - without it - the element type of the `ItemsSource` of the list that uses it (`List<Line>` or `Line[]`, also through a `CollectionView`'s `Source`).
  A template that is used by several lists with different element types, by a list whose element type is not known, or by none, is not checked.
- **an inner `DataContext="{Binding Path}"`**: the elements below it follow the class that the path ends at; `{Expr}` and `[Type]` end the check below them.
- Not checked: the bindings of a control template, a style or a trigger, and the bindings with `ElementName` or `RelativeSource` (those have [their own checks](#binding-sources-the-data-context-elementname-relativesource)).

A `DataType` that names no class is **`E8055`** (also an enum, or a type name the project does not have). A document that is bound without the classes of a project (`forge ui X.fxml` of a file on its own) cannot look a
class of the project up: it says nothing and checks nothing - `DataType="UI.Label"` and the classes of `ui` are known everywhere, `#include "X.fxml"` of a script finds the classes in the script, and
`forge ui X.fxml --project <file.fireproj>` (also `forge generate`) binds the file against the sources of that project. `forge serve` does the same for the documents of a project it was given (the `project` message): `markupModel`,
`generate`, `checkProject` and the completion know the classes of the project, see [FORGE_SERVE.md](../spec/FORGE_SERVE.md). The `[Markup]` classes of the installed packages a project references (not the ui family, which is always known) are part of it, too.

In the **strict** mode the generated class checks the object that is given as the data context too: `SetDataContext(other)` with an object that is no `Cart` throws an `ArgumentException` ("The data context of 'Shop' is declared as
DataType="local:Cart" (App.Cart), not ...") - also when the window follows the context of its parent. An `undefined` is fine. In the lax mode any object is accepted, as without the declaration. Nothing else changes: the context is
assigned by the code as before, a document without `DataType` is bound and generated exactly as before.

## Code at design time and at run time

The design view of spark ([the editor](#the-editor)) draws the elements of your own classes. A class of the project has a constructor and initializers, and not every project keeps
productive code (a database, a file, a network call) apart from the code that draws. Three tools let you say what may run in the designer; the sandbox that keeps the rest
from doing harm is [docs/spec/SANDBOX.md](../spec/SANDBOX.md).

**`UI.Design.Active`** is `true` in the process of the design view (its script sets it before anything of the project runs) and `false` everywhere else. It is the query for a block in the middle
of a method:

```fire outline
construct() {
    this.Title = "Orders"
    if (UI.Design.Active) { this.Items = Order.Samples() } else { this.Load() }
}
```

**`[RuntimeOnly]`** before a class, a method or a constructor: not executed in the designer. A method returns `undefined` at once (`0`, `0.0`, `false`, `""` where its return type is
`defined`), a constructor ends at once, a class - or a class with such a constructor - is drawn as a placeholder. **`[DesignOnly]`** before a method: executed only in the designer (it fills a sample
list), at run time it does nothing - so it returns nothing (`undefined`):

```fire fragment
class OrderPage : UI.Stack {
    [RuntimeOnly]
    undefined Connect() { this.db = new Db("orders.sqlite") }

    [DesignOnly]
    undefined Sample() { this.Orders.Add(new Order("A-1", 12)) }
}
```

The compiler turns both into a first statement of the body, `if (UI.Design.Active) { return }` (`[DesignOnly]`: `if (!UI.Design.Active) { return }`), so they work in the VM and in native builds the same and
cost one test of a field; the attributes stay in the reflection tables (`Type.Attributes`, `Member.Attributes`; a constructor has them too - `[RuntimeOnly] construct(...)` - and
`Type.Constructors()` lists them), which is where the designer finds a `[RuntimeOnly]` class. The package `ui` has to be imported (the guard names `UI.Design`). Where the attributes may stand is checked: `[RuntimeOnly]` on a field or a
property is `E3169`, `[DesignOnly]` anywhere but before a method `E3170`, both on one member `E3171`, a `[DesignOnly]` method with a result `E3172` ([errors](../tools/errors.md)).

**`[DesignAllow "device", "audio"]`** before a class says which capabilities of the sandbox the designer lets the code of the project use (`E3173` to `E3176`):
the categories in [SANDBOX.md](../spec/SANDBOX.md#capability-categories). The circuit classes carry it for their devices and their sound.

## The editor

![The markup designer of spark](../images/spark-designer.png)

`.fxml` files open in a markup editor (File > New > Script... > FXML Window or FXML View): XML with colours, above it the **design view** - the picture of the interface drawn by the library `ui` itself (the same code that runs in your program, so sizes,
layout, styles and templates are exact; the markup is translated into a script that only draws and is run in the background in a **sandbox** (`UI.Design.Active` is set, natives with effects are denied: files cannot be written, nothing is sent, no process or thread starts; only the classes of your project that declare things are run, no handler), `{Enum ...}` and `{Expr ...}` values are left out and a bound text
is shown as `‹Path›`). A click on an element in the picture puts the caret into it; nothing else in it reacts to the mouse. The element at the caret is outlined and mistakes of the markup are listed under the picture and underlined in the text (the last good picture stays
while there are mistakes). Image files (`<Image Source="logo.png"/>`) are looked for next to the markup file. *Insert* adds a snippet at the caret, *Generated script* opens the script that the markup becomes.

The tool window **Properties** (View > Properties) lists the attributes the element at the caret can have - its own properties, the ones all elements share, the attached
properties of the containers and the events - with the ones it has in white. Changing a value writes the attribute into the text (one step of Undo; the rest of the
file stays as it is), choosing *(default)* or emptying a field removes it. Choices (`HorizontalAlign`, `true`/`false`, enums) are lists, a flag enum (`Anchor`) is a
check box for each member (none checked writes `None`), colours show a swatch.

In the spark written in fire the editor is the extension `spark.markup` (`tools/spark/ext/markup`): the text with completion and problems from
`forge serve` (`markupCompletion`, `markupModel`), the design view through the host display of `ui.host` (the script of the picture comes from
`markupModel` with `preview`; the program reports where its elements are, so a click finds the element), the attributes from `markupAttributes`
as rows of spark's Properties panel (`Spark.PropertySet`), *Text*, *Split* and *Design* (setting `markup.mode`), insert, refresh and the
generated script in the strip of the document. The design view draws the root in the `Width` and `Height` of the markup, with handles that change them
([spark](../tools/spark.md#the-markup-designer)); *Fit* (setting `markup.fit`, off by default) lays it out in the size of its pane (`markupModel` with `width` and
`height`): a pane of another size draws it again a moment later, as a window of the program is laid out when it is resized.
A class of your project that never returns (a loop, a wait for ever in a constructor) does not freeze the design view: the program of the picture is stopped after `markup.designSeconds` seconds (default 5, from the moment its script begins to run) and the class it was in is drawn as a placeholder with the reason *did not end*. The list of the classes that failed or did not end is emptied when the project's files change (a file saved, added, removed, a package installed), so a repaired class runs again ([SANDBOX.md](../spec/SANDBOX.md#a-class-that-never-returns)).
The problems that `markupModel` reports carry `line`, `column` (from 1: where the name of the element or attribute begins) and `code` (`E8001` to
`E8062`, [errors](../tools/errors.md)); the editor shows them: a **squiggle under the name** the problem is about (the attribute with its value for a mistake in a value,
`E8042`, `E8043`, `E8050` to `E8054`), not the whole line, the **hover** over it with the code and the message, the list under the text (`line 3, column 20: E8050 ...`) and the *Error List*
(its *Code* column; a click goes to the line **and the column**), and a choice in either list puts the caret on the name.
A problem without a column marks its line.
