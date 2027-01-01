# spark.api - what spark and its extensions say to each other

Status: **version 1.19** - 1.0 frozen in F3 of [ROADMAP_IDE.md](../ROADMAP_IDE.md) (drafted in F1, track 6; decisions E1, E7, E14, the toolbar rule and
the small mode), revisions 1 to 3 added in F4 (`Spark.PropertySet`, [The Properties panel](#the-properties-panel); `IForge.RunWith`; the
[dialogs](#dialogs) and the `when` of a panel). What "frozen" means is in
[Versions and stability](#versions-and-stability).
Code: `tools/spark/api` (library project `spark.api.fireproj`, import `spark.api`, namespace `Spark`), tests `tools/spark/api/testing`
(`forge test tools/spark/api/spark.api.fireproj`). The frame that implements spark's side is `tools/spark/app` ([below](#the-frame)).

```fire fragment
#import "spark.api"

class PixelFactory : Spark.IEditorFactory {
    public Spark.IEditor Create(Spark.IDocument doc, Spark.IEditorHost host) { return new PixelEditor(doc, host) }
}

class PixelEditor : Spark.EditorBase {
    UI.DrawingCanvas view
    construct(Spark.IDocument doc, Spark.IEditorHost host) : base(doc, host) {
        this.view = new UI.DrawingCanvas(0, 0, -1, -1)
        this.tools = new Spark.Toolbar()
        this.tools.AddSelector("pixel.zoom", "Zoom", "100 %|200 %|400 %", 0, func (int i) on this => { this.Zoom(i) })
        this.tools.AddCommand("pixel.grid", "Grid", "M 0 5 L 16 5 M 0 11 L 16 11 M 5 0 L 5 16 M 11 0 L 11 16", "Show the grid", func () on this => { this.Grid() })
    }
    public override UI.Element View() { return this.view }
    public override bool Save(Spark.IDocument doc) { doc.SetBytes(this.Encode()); return true }
    ...
}
```

## The rules

* **One user-interface thread.** spark calls into an extension only on the thread of the main window's root; an extension touches elements only there.
  Long work runs in a `fire` thread (`handover` what it needs), the result comes back with `host.Post(func () on this => { ... })`.
* **Every call into an extension is guarded.** An exception closes the editor or panel that threw - the document stays, with its content, and spark
  opens it in the text editor; the failure goes to the status bar and the Output panel. After **three** failures the extension is switched off for the
  session (its editors close, its files open as text).
* **Lambdas are bound** (`func (...) on this => ...`): a lambda without `on` must not use `this` (soon a compile error), and a lambda captures copies of
  the locals around it.
* **No state in static fields** except caches. Editors, panels and their models are objects spark gets from the factory and owns (closing a tab
  destroys the editor after `Dispose`).
* **Versions.** `"api": "1"` in the description is the main version; the rules are [below](#versions-and-stability).

## Versions and stability

spark.api has a **version**: `Spark.Api.Version()` (the main version, `1`), `Spark.Api.Revision()` (what was added within it, `17`) and
`Spark.Api.Text()` (`"1.19"`). The `"api"` of a description says what the extension is written against: `"1"` (any 1.x) or `"1.19"` (it needs
revision 18). `Spark.Api.Check(api)` gives the reason an extension does not fit this spark, and spark lists it with that reason instead of loading it:

| `"api"` | spark.api 1.19 says |
|---|---|
| `"1"`, `"1.0"`, `"1.1"`, `"1.2"`, `"1.3"`, `"1.4"`, `"1.5"`, `"1.6"`, `"1.7"`, `"1.8"`, `"1.9"`, `"1.10"`, `"1.11"`, `"1.12"`, `"1.13"`, `"1.14"`, `"1.15"`, `"1.16"`, `"1.17"`, `"1.18"`, `"1.19"` | fits |
| `"1.20"` | `spark.api 1.20 needs revision 20 of spark.api 1; this spark has 1.19.` |
| `"2"` | `spark.api 2 is newer than this spark (1.19): it needs a newer spark.` |
| `"0"` | `spark.api 0 is an older main version than this spark's (1.19): the extension has to be ported to spark.api 1.` |
| missing, `"one"` | `spark.api is missing ...` / `spark.api is 'one' (a main version ...)` |

**The rules of a main version** (what may change without a new main version):

* Only additions: a new interface, a new class, a new method of a **base class** (`EditorBase`, `PanelBase`, `ExtensionBase`, `LexerLanguage`) with a
  default, a new public member of a data class (`ToolItem`, `Diagnostic`, the `...Info` classes), a new list or field of the description, a new id of
  `CommandIds`. Each addition counts up `Revision()`.
* Nothing that an extension uses changes or goes: no member of an interface is renamed, removed or gets other parameters, no new member is added to an
  interface an extension **implements** (`IEditor`, `IEditorFactory`, `ICommand`, `IPanel`, `ISettingsPage`, `ILanguage`, `IUndoStep`, `IExtension`) -
  a new one goes into the base class, which spark checks for. Interfaces spark implements (`IDocument`, `IUndoStack`, `IEditorHost`, `ISettings`,
  `IForge`, `IRegistry`) may get members.
* What breaks one of these is a new main version: spark then refuses the older extensions with the message above.

**The revisions of 1:** 1.0 (F3, frozen); **1.1** (F4): `Spark.PropertySet` and `Spark.Property`, which `IEditorHost.ShowProperties` shows as rows
([The Properties panel](#the-properties-panel)). An extension that uses them says `"api": "1.1"`; forge and ember accept a revision in `"api"`
(`"1.1"`) since then as well. **1.2** (F4): `IForge.RunWith(arguments, variables, line, done)` - a command of forge with environment variables of its
own on top of spark's (a password for `forge data` in `FIRE_DATA_PASSWORD` instead of on the command line, where every process of the machine can
read it) -, the kinds `slider` (with `Property.Minimum` and `Maximum`) and `button` (held while it is pressed: `"true"`, let go: `"false"`) of a
property row, and View lists the panels of the descriptions (it loads their extension and shows a panel that was closed). **1.3** (F4):
`IEditorHost.Confirm`, `Ask`, `Input`, `Message` - spark's own dialogs for an extension ([Dialogs](#dialogs)); `"when"` of a panel
(`"editor == circuit"`: spark shows it while such an editor is the active one and hides it when none is) with `Spark.Description.WhenHolds`;
and spark now calls `IPanel.Shown()` and `Hidden()` (they were in 1.0, but never called). **1.4** (F5): `IEditorHost.RenameDocument` - a Markdown document that becomes a canvas is renamed from `.md` to `.xmd` (the open document follows). **1.5** (F5): `IEditorHost.ChooseFile(title, filter, folder, reply)` (spark's file dialog; the answer comes later, `""` when cancelled) and `IEditorHost.SuggestSave(doc, extension, hint)` (a document that was never saved is proposed that extension in its first Save As, with `hint` as the title of the dialog - a Markdown document that became a canvas is saved as `.xmd`); `ToolItem.Visible` and `Toolbar.SetVisible(id, visible)` - a tool that has no meaning in the present view of an editor is not shown at all (not even in the overflow menu), instead of being grayed out; spark leaves out the separators that would stand first, last or twice in a row then (the Markdown editor shows the format tools only in the views with text and the canvas tools only where they work). **1.6** (phase 9): `IEditorHost.ProjectChanges` - a number that grows when the files of the project change (a document saved, a file changed in the folder of an open document, a new plan of the Solution Explorer, a package installed or removed): an editor that keeps something derived from the files compares it with the one it saw (the markup designer empties its list of the classes that failed to run in the sandbox). **1.7** (phase 9): `IEditorHost.OpenAt(path, location)` and `IEditor.Reveal(location)` - a place in another document named by text: spark opens the file (or brings its open tab forward) and hands the place to the editor of that file, which shows it (`true`) or does not know it (`false`; `EditorBase`: no named places). The Markdown editor reveals the heading with that anchor (`page.md#anchor`, Help at a section); an extension keeps no list of its editors to find the one of a file - spark owns the editors, and a closed one is gone ([the rules](#versions-and-stability), no state in static fields). **1.8** (F4, the designer with the mouse): `IEditorHost.ShowPanel(id)` - one of spark's panels to the front with the focus (`"properties"`: the Properties panel, which an editor's *Properties* command shows; else a panel of an extension by its id); `false`: no such panel. **1.9** (the pair of a markup and its code-behind): `IEditor.TextCode()` - the `UI.Code.CodeEditor` that holds the text of an editor whose document is a text shown as code (the markup editor; `EditorBase`: `undefined`): spark's refactorings change an open document there, as one undo step and unsaved, instead of writing the file under the editor; `IEditorHost.RenameMarkupClass(doc, oldName, newName)` - the `Class` of a markup file gets another name (the designer's Properties panel): spark renames the class of the code-behind, the generated `<Class>Base` and their places in the project together with the `Class` of the markup, one *Undo Refactoring* ([spark.md](../tools/spark.md#rename-and-move)); `false`: nothing to rename with it, the editor sets the attribute itself. **1.10** (the classes and members of a code file): `ToolItem.Levels` - a selector with a level per choice is shown as a tree box, as the box of the build target (each choice indented by its level; the code editor's box of the classes and their members, [spark.md](../tools/spark.md#classes-and-members-in-the-strip-of-the-code-editor)); `ToolItem.Width` - the width of such a box in pixels (0: spark's default). A spark before 1.10 shows such a selector as a plain list. **1.11** (22.12.2026, the todo list a container of the canvas shows): `IEditorHost.WriteFile(path, text)` - an editor writes a file that is not its document through spark (`""` when it is written, else why not): an open document of that file follows at once, and spark refuses while that document has unsaved changes or is read only. **1.12** (22.12.2026, the Markdown tools of the small mode): `ToolItem.Place` - `"editor"` puts a tool into a strip at the top of the editor in the small mode (the tools one edits with) instead of into the title bar; the full mode shows every tool in the editor's strip as before. `ToolItem.ChoiceIcons` - a selector with a symbol per choice is shown as a row of symbol buttons, the chosen one pressed (the tools of the canvas; in the small mode with the commands at the right of the title bar, not in the pill). `ToolItem.IconOnly` - a selector that shows only its symbol, in `IconColor` (Color and Fill of the canvas: the outline of a rectangle and a filled one in the chosen colour); its value is in the tooltip and the menu. A spark before 1.12 shows all of them as it did: commands in the title bar, drop-downs with their text. **1.13**: `Spark.CodeFormat` - forge's formatter for the text of a code editor -, and the commands `formatDocument` and `formatSelection` of `IEditor.CanEdit`/`Edit` (*Edit > Format Document*, *Format Selection*). **1.14** (26.12.2026, the context menu of the designer): `IEditorHost.Icon(name)` - one of spark's symbols for a menu of an extension; `IEditorHost.OpenHandler(doc, handler, reply)` - the method of an event of a markup in its code-behind: spark opens the bound one or makes it (a `Spark.MarkupHandler`: `Name`, `Bound`, `Parameters`, `Returns`, `Result`), asks before it makes a code-behind, and `reply` gets the name the markup is to bind. **1.15** (26.12.2026, the events of a window): `IEditorHost.HandlersChanged(doc, before, after, set)` - the designer changed the events of a markup, or the undo of such a change did: a method of the code-behind that no event names any more goes when it is empty and else loses `override`, one that is named again gets it back. **1.16** (27.12.2026, the simulation): `IEditorHost.ShowBeside(doc)` - the tab of a document moves into a group of its own next to the others, so that it is seen together with them; `false` when it is alone in its group already. **1.17** (27.12.2026, the simulation): `IEditorHost.Devices` (`IDevices`, `DeviceState`, `PinState`), `IsUsedForDebugging`/`UseForDebugging`, and `"bringToFront": "debugging"` at an editor of a description: a document of it comes to the front once when a program of its project starts under the debugger; the menu of its tab switches that off. **1.18** (27.12.2026, the way back): `IDevices.Send` (records for the program under the debugger) and `SetLinks` (what the pins are connected to: the Devices panel underlines them), `PinState.Floating`, `IEditorHost.IsOpen(path)`. **1.19** (1.1.2027): `ILanguageOverloads` (the hover and the signature help with all the overloads of a method).

**Binary compatibility** is a second, separate check: a plugin is built on the machine from its sources against the spark.api of the running spark
(see [Loading](#loading-extensions)). `Library.Load` compares the hashes of the interfaces of every module the plugin was built against with the
program's and refuses another one (`The plugin 'X' cannot be loaded: it was built against another interface of the module 'spark.api'`). spark
answers that with a new build, not with compatibility across builds: the key of the cache contains the sources of spark.api and the program of
spark itself, and the stamp of a built plugin keeps `Spark.Api.Text()` - a plugin built for another version is built again before it is loaded.

## The interfaces

| Interface / class | Side | What |
|---|---|---|
| `IEditorFactory` | extension | `IEditor Create(IDocument doc, IEditorHost host)` |
| `IEditor` (`EditorBase`) | extension | `View()` (the element in the tab), `Tools()` (its toolbar **as data**), `Activate`/`Deactivate`, `Save(doc)` (the model into the document), `Reload(doc)`, `OwnUndo` + `CanUndo`/`CanRedo`/`Undo`/`Redo` (an editor without its own undo uses the document's stack), `CanEdit(cmd)`/`Edit(cmd)` (`cut copy paste delete selectAll find replace findNext findPrevious goToLine toggleComment goToDefinition`, and `togglePreview`: View > Toggle Markdown / Design Preview, Ctrl+Shift+V - an editor with a text and a view of it switches between them; the Markdown editor has it, the markup editor's design view is where its own goes), `SelectedText()`, `Position()` (status bar), `GoTo(line, column)`, since 1.7 `Reveal(location)` (a place named by text - the anchor of a Markdown heading; `false`: no such place), since 1.9 `TextCode()` (the code editor of a text shown as code, for spark's refactorings; `undefined`: none), `Dispose()` |
| `IDocument` | spark | `Path`, `Title`, `Kind` (`Text`/`Bytes`), `Version`, `IsDirty`, `ReadOnly`, `Text()`, `Bytes()`, `SetText`, `SetBytes`, `MarkChanged()` (an editor with its own model), `Undo` (an `IUndoStack`), `Watch(handler)`/`Unwatch` (`"changed"`, `"dirty"`, `"saved"`, `"path"`, `"disk"`) - **owned by spark**: when an editor dies, the content stays |
| `IUndoStack`, `IUndoStep` | spark / extension | `Push(step)`, `BeginGroup(title)`/`EndGroup()` (nested groups are one step), `Undo`/`Redo`, `CanUndo`/`CanRedo`, `UndoTitle`/`RedoTitle`, `MarkSaved()`/`AtSaved` (the dirty mark follows it), `Clear`, `Count`; a step has `Title`, `Undo()`, `Redo()` |
| `IEditorHost` | spark | `Post(work)`, `Publish(path, source, diagnostics)` (error list, squiggles), `Status(text)`, `Output(text)`, `Open(path, line, column)`, `ShowProperties(object)` (the Properties panel: a `PropertySet` as its rows, any other object with its public fields; `undefined` empties it), `Settings(extension)` (an `ISettings`), `Forge` (an `IForge`), `LanguageFor(path)`, `ToolsChanged()`; since 1.3 `Confirm`, `Ask`, `Input`, `Message` ([Dialogs](#dialogs)); since 1.4 `RenameDocument(doc, newPath)` (the file of an open document gets another name; the document, the explorer's project files and the debugger follow; `""` when done, else why not); since 1.6 `ProjectChanges` (a counter of the changes of the project's files); since 1.7 `OpenAt(path, location)` (open or activate the file and let its editor `Reveal` the place; `false` when it did not open or the editor does not know the place); since 1.8 `ShowPanel(id)` (a panel to the front with the focus: `"properties"` or the id of an extension's panel); since 1.9 `RenameMarkupClass(doc, oldName, newName)` (the class of a markup and its code-behind renamed as one refactoring; `false`: nothing to rename with it); since 1.5 `ChooseFile(title, filter, folder, reply)` (spark's file dialog; the answer follows in the next cycle, `""` when cancelled) and `SuggestSave(doc, extension, hint)` (Save As of a document without a file proposes the extension and shows the hint), `WriteFile(path, text)` (1.11: writes another file than the document - `""`, or why it was not written; an open document of the file follows, one with unsaved changes is in the way), `Icon(name)` and `OpenHandler(doc, handler, reply)` (1.14: a symbol of spark; the method of an event in the code-behind, opened or made), `HandlersChanged(doc, before, after, set)` (1.15: the editor changed which methods the events of a markup name: the code-behind follows), `ShowBeside(doc)` (1.16: the tab of the document into a group of its own next to the others), `Devices` (1.17: an `IDevices` - spark's devices, and the pins of the program under the debugger), `IsUsedForDebugging(doc)` and `UseForDebugging(doc)` (1.17: of several documents that come to the front when debugging starts, the one that works for the project), `IsOpen(path)` (1.18: is the file open as a document) |
| `IDevices` | spark | `Names()`, `Find(identifier)` (a `DeviceState`: title, driver, connected, the pins of a GPIO port, the last messages), `Version` (grows with every change), `IsLinked`, `IsStanding`, `Runs`, `PerSecond`, `Pin(line)` (a `PinState`: what the program does with a line of `gpio:sim`), `Watch(handler)`/`Unwatch(id)` (the records of the pins as they come, for `Circuits.PinLink.Feed`) - only a program in the VM, only while it is debugged ([SIM_OUTPUT.md](../spec/SIM_OUTPUT.md)) |
| `PropertySet`, `Property` (1.1) | data | what the Properties panel shows for a selection that is no object with fields - [below](#the-properties-panel) |
| `ISettings` | spark | `Get(key, fallback)`, `Set(key, value)`, `Bool`/`Int`/`Text`, `Watch(key, handler)`/`Unwatch` - JSON in spark's settings, one section per extension |
| `ICommand` (`LambdaCommand`) | extension | `CanRun(host, editor)`, `Run(host)` - a menu row and a key from the description |
| `IPanel` (`PanelBase`) | extension | `View()`, `Tools()` (data, shown in the panel's own strip), `Shown`/`Hidden` (since 1.3 called: `Shown` when the panel can be seen - it is in the layout and the tab of its pane -, `Hidden` when it no longer can; a hidden panel should not work in the background), `Dispose` |
| `ISettingsPage` | extension | `View(settings)`, `Apply(settings)` (false keeps the dialog open on that page) - only when the declared settings (bool, int, float, string, choice; spark shows them on a page per `page`) are not enough. Until extensions are loaded (F3) the frame registers a page with `Workbench.RegisterSettingsPage(extension, id, page)` |
| `ILanguage` (`LexerLanguage`) | extension | for the code editor: `Lexer()` (a `UI.Code.ILexer`, line by line, never waits), `Opened`/`Changed`/`Closed`, and asynchronously with a reply lambda: `Complete`, `Hover`, `Signature`, `Definition`, `References`, `Folding`, `Inactive`, `Symbols`; diagnostics come through `host.Publish` |
| `ILanguageOverloads` (since 1.19) | extension | optional, besides `ILanguage`: `Hovers(doc, offset, reply)` and `Signatures(doc, offset, reply)` answer with all the overloads of a method (`List<UI.Code.SignatureItem>`), among which the boxes of the editor switch; without it the editor asks `Hover` and `Signature` |
| `IForge` | spark | `Available`, `Serve(method, paramsJson, reply)`, `Run(arguments, line, done)` (build, bytecode, test, ... with `--report json`), `RunWith(arguments, variables, line, done)` (1.2: with environment variables, e.g. `FIRE_DATA_PASSWORD`), `Plan(path, reply)`, `Generate(path, text, reply)`, `Cancel(id)` - JSON text in and out (the protocols of FORGE_SERVE.md and PLAN_JSON.md), so an extension never starts forge itself |
| `IExtension` (`ExtensionBase`), `IRegistry` | extension / spark | [Registration](#registration): `Register(registry)`; the registry takes `Editor(id, factory)`, `Command(id, command)`, `Panel(id, panel)`, `SettingsPage(id, page)`, `Language(id, language)`, `Texts(culture, json)` and gives `Extension` (the name), `Host`, `Folder` |
| `Api` | data | `Version()`, `Revision()`, `Text()`, `Check(api)` - [Versions and stability](#versions-and-stability) |
| `Diagnostic`, `Location`, `Symbol` | data | lines and columns from 1 |
| `Toolbar`, `ToolItem`, `ToolKind`, `CommandIds` | data | below |

### Toolbars are data

The rule of the toolbars (ROADMAP_IDE "Symbolleisten"): the main window has only File, Edit, Run/Debug and Build; what belongs to an editor or a panel
comes **with** it. And since the small mode (ROADMAP_IDE "Kleiner Modus") puts the tools of the active document into the title bar, an editor describes
its tools as data and spark places them:

* in the **full mode** in a strip at the top of the editor's tab (a panel's: in the panel);
* in the **small mode** the **selectors** go into the pill next to the file name (a script: configuration and engine; a circuit: the speed; an
  image: the zoom) and the **commands** right of it, before the buttons of the window. What does not fit goes into the overflow menu `»` of the strip
  (`Priority`: higher stays longer).

`Spark.Toolbar`: `AddCommand(id, text, icon, toolTip, onRun)`, `AddSparkCommand(command, text, icon, toolTip)` (a command of spark - Start, Stop, the
steps of the debugger; ids in `Spark.CommandIds`: `Start`, `Restart`, `Stop`, `StepOver`, `StepInto`, `StepOut`, `Breakpoint`, `Continue`,
`Build`, `Find`, `Save` - all public since F2), `AddSelector(id, toolTip, choices, selected, onSelect)` (`"Debug|Release"` or a list), `AddSeparator`,
`Find(id)`, `SetEnabled`, `SetChecked`, `SetVisible` (1.5), `Commands()`, `Selectors()`, and `Version` - call `Changed()` after changing an item; spark shows it anew in its
next cycle. A `ToolItem` has `Kind`, `Id`, `Text`, `ToolTip`, `Icon` (the name of one of spark's symbols - the Material Design Icons of
`tools/spark/app/Assets/spark-icons.ttf`, `SparkApp.Icons.Order`: `Save`, `Play`, `Folder`, `FlipHorizontal`, `Fit`, `Export`, ... -, or path data
with M L H V C Q A Z on a box of 16 x 16; a name spark does not know shows the text; a selector's symbol stands before its value), `IconColor` (Start is
green), `ShowText`, `Enabled`, `Visible` (1.5; false: not shown at all), `Checkable`/`IsChecked`, `Priority`, `OnRun` or `Command`, and for a selector `Choices`, `Selected`, `OnSelect(index)` - since 1.10 also `Levels` (a level per choice: a tree box) and `Width`.

### The Properties panel

`host.ShowProperties(target)` shows a target in spark's Properties panel (the property grid of `ui`, with categories). An object of a class is shown
with its public fields, as before. What an editor selects is often no such object - the attributes of a markup element, the values of a part of a
circuit, a field of a data model - so revision 1.1 adds **`Spark.PropertySet`**: a `Title`, a `Note` (a hint when there is nothing to edit) or an
`Error` (shown in the colour of an error), and `Items`, the rows. `set.Add(name, kind, value, category)` adds a **`Spark.Property`** and gives it back:

| Member | |
|---|---|
| `Name`, `Category`, `Description` | the row, its group, the text under the grid when it is selected |
| `Kind` | the editor of the value: `text`, `bool`, `integer`, `number`, `color` (`#RRGGBB`), `choice` (one of `Choices`); since 1.2 `slider` (a number between `Minimum` and `Maximum`, every move a value) and `button` (`"true"` while it is held, `"false"` when it is let go; the circuit's push buttons) |
| `Value`, `IsSet` | the value as text; `IsSet` false shows the default in grey (an attribute that is not written) |
| `ReadOnly` | shown, not edited |
| `OnSet` | `lambda<string>`: what the user chose, as text (`""` for an emptied field) - the editor applies it to its model (with its own undo) |

The set belongs to the editor; the panel keeps a reference while it shows it. So an editor keeps the set it shows until the panel shows the next one
(the built-in designers keep them in a `List<Spark.PropertySet>(Owns.Values)` and drop the older ones after `ShowProperties` of the newer), and
calls `ShowProperties(undefined)` in `Deactivate` and `Dispose`.

```fire fragment
var set = new Spark.PropertySet("Button ok")
var row = set.Add("Content", "text", "OK", "Common")
row.IsSet = true
row.OnSet = func (string v) on this => { this.SetAttribute("Content", v) }
this.sets.Add(take set)
this.Host.ShowProperties(this.sets[this.sets.Count - 1])
```

### Dialogs

Revision 1.3 gives an extension spark's own dialogs (the `ui` controls, modal for the window, the same in the small and the full mode and headless):

| `IEditorHost` | the dialog | the answer, `Devices` (1.17: an `IDevices` - spark's devices, and the pins of the program under the debugger), `IsUsedForDebugging(doc)` and `UseForDebugging(doc)` (1.17: of several documents that come to the front when debugging starts, the one that works for the project), `IsOpen(path)` (1.18: is the file open as a document) |
| `IDevices` | spark | `Names()`, `Find(identifier)` (a `DeviceState`: title, driver, connected, the pins of a GPIO port, the last messages), `Version` (grows with every change), `IsLinked`, `IsStanding`, `Runs`, `PerSecond`, `Pin(line)` (a `PinState`: what the program does with a line of `gpio:sim`), `Watch(handler)`/`Unwatch(id)` (the records of the pins as they come, for `Circuits.PinLink.Feed`) - only a program in the VM, only while it is debugged ([SIM_OUTPUT.md](../spec/SIM_OUTPUT.md)) |
|---|---|---|
| `Confirm(title, text, reply)` | Yes / No (Enter: No) | `reply(true)` for Yes, `false` for No, Escape or a cancel |
| `Ask(title, text, buttons, reply)` | the buttons of the extension (Enter: the first) | `reply(index)`, `-1` when it was cancelled |
| `Input(title, prompt, value, reply, check)` | a text field, OK / Cancel | `reply(text, true)` for OK, `reply(text, false)` when cancelled; `check(text)` (optional) is asked before OK closes: `""` accepts, any other text is shown under the field and keeps the dialog open |
| `Message(title, text)` | OK | none |

Each call returns at once; the answer comes later on the user interface thread - when the dialog closes, also when it is cancelled (Escape, a new
dialog: there is one at a time, a new one cancels the open one). The text breaks into lines (`UI.Label.WordWrap`). What the reply throws goes to the
Output panel; spark goes on. The circuit editor asks with `Ask` before an example or an import replaces a drawn circuit:

```fire norun
var buttons = new string[2]
buttons[0] = "Replace"
buttons[1] = "Cancel"
this.Host.Ask("Samples", "The circuit that is drawn will be replaced (Undo brings it back). Replace it?", buttons,
    func (int answer) on this => { this.Replace(answer == 0) })
```

## The description of an extension

The entry `spark` of the project file of an extension (and of its `package.json` once it is packed), read **without loading code** - menus, keys, file
types and settings pages are there at once; the code is loaded when it is needed. ember and forge check the same entry with the same messages
(`tools/ember/manifest.fire`, `native/forge/project/generators.c`); `Spark.Description.FromProject(json)` reads it for spark.

```json
{ "name": "fire-spark-pixel", "type": "library", "import": "spark.pixel",
  "spark": { "api": "1",
    "editors":   [ { "id": "pixel", "class": "Pixel.EditorFactory", "files": ["*.png", "*.bmp", "*.gif"], "priority": "default", "title": "Pixel Editor" } ],
    "commands":  [ { "id": "pixel.resize", "title": "Resize Image...", "class": "Pixel.Resize", "menu": "Image", "keys": "Ctrl+Alt+R", "when": "editor == pixel" } ],
    "panels":    [ { "id": "pixel.palette", "class": "Pixel.PalettePanel", "title": "Palette", "side": "right", "group": "", "icon": "Image" } ],
    "languages": [ { "id": "c", "class": "Lang.CLanguage", "files": ["*.c", "*.h"], "lexer": "plain" } ],
    "newFiles":  [ { "title": "Image", "template": "templates/image.png", "folderMenu": true } ],
    "settings":  [ { "id": "pixel.grid", "type": "bool", "default": true, "title": "Show the pixel grid", "page": "Editors/Pixel" } ],
    "settingsPages": [ { "id": "pixel", "class": "Pixel.SettingsPage", "title": "Pixel", "page": "Editors/Pixel" } ] } }
```

Besides the lists, `"entry"` names the class that registers the objects ([Registration](#registration)) and `"title"` what the Extensions panel calls
the extension (else its name); the version and the description shown are those of the project (`"version"`/`"settings.version"`,
`"description"`/`"settings.description"`). A title may be `"@key"`: a text of the extension's i18n domain, which is its name.

| List | Required | Meaning |
|---|---|---|
| `editors` | `id`, `class` (an `IEditorFactory`), `files` | `priority`: `default` opens the files, `option` only in *Open With...*; `title`; `bringToFront`: `"debugging"` (1.17) |
| `commands` | `id`, `title` | `class` (an `ICommand`), `menu` (`Edit`, `Image`, `Tools/Extensions`), `keys`, `when` (`editor == <id>`), `icon` |
| `panels` (new in this draft) | `id`, `class` (an `IPanel`), `title` | `side` (`left right top bottom`), `group` (panels of one group are tabs of one pane), `icon`, `when` (1.3: `"editor == <id>"`, several with `\|\|`, or `"editor != <id>"` - spark shows the panel when the condition begins to hold for the active editor and hides it when it stops; closed by the user while it holds, it stays closed until the next change; View shows it at any time) |
| `languages` (new) | `id`, `class` (an `ILanguage`) or `lexer` | `files`; with only `lexer` (`fire`, `plain`) the language has colours and nothing else |
| `newFiles` | `title`, `template` | `folderMenu` |
| `settings` | `id`, `type` (`bool int float string choice`), `title` | `default`, `page`, `choices` |
| `settingsPages` (new) | `id`, `class` (an `ISettingsPage`) | `title`, `page` |

`panels`, `languages` and `settingsPages` are new; ember and forge do not check them yet (they pass through). Generators are **not** here: they are
`generators` at the top level of the manifest (forge runs them, E8).

## Registration

An extension's code says what it has through **one class**, the description's `"entry"`, a `Spark.IExtension`:

```fire fragment
namespace Hex {
    class Extension : Spark.IExtension {
        construct() { }
        public undefined Register(Spark.IRegistry registry) {
            registry.Editor("hex", new Hex.Factory())        // the id of an entry of "editors"
            registry.Command("hex.find", new Hex.FindCommand())
        }
    }
}
```

spark makes it once, when the extension is first needed - with `Reflect.New(entry)` after `Library.Load` for a plugin, with `new` for one built into
spark - and calls `Register`. What is registered belongs to spark (it takes the objects); the ids are those of the description. An id that
`Register` leaves out is made from its `"class"` by name when it is needed, so a plugin may do without an entry class (`ExtensionBase` registers
nothing). `registry.Texts(culture, json)` adds texts to the extension's i18n domain; a plugin's texts are also read by spark from its folder,
`i18n/<anything>.<culture>.json` - before the code is loaded, for the titles of its description (a plugin carries no resources).

## Loading extensions

Code: `tools/spark/app/Extensions.fire` (`Extensions`, `Extension`, `Registry`), `ExtensionsUi.fire` (`PendingEditor`, `OpenWithDialog`),
`BuiltIns.fire`. Tests: `tools/spark/app/testing/f3_tests.fire`, `ext_tests.fire`, `forge conformance spark/extensions`.

* **Where.** At the start spark reads the descriptions of the extensions built into it (`BuiltIns.All()`: the project file each library embeds)
  and of every folder in `FIRE_SPARK_EXTENSIONS` (paths separated by `:`, on Windows `;` - an extension's folder or a folder of them),
  `<spark's folder>/extensions` and `ext/` next to spark or `tools/spark/ext` of a checkout above it. A name comes once (built in first). Nothing is
  loaded: menus (`commands` with their `menu` and `keys`), file types, declared settings and settings pages are there at once; the Extensions
  panel lists every extension with its kind, version, state and message.
* **When.** An extension is loaded when one of its file types opens (or *Open With...* chooses one of its editors), one of its commands runs, a
  language of it is asked for, or the settings dialog shows one of its pages.
* **Built in (static).** Every extension of `tools/spark/ext` - `markdown`, `stats`, `profile`, `packets`, `pixel`, `markup`, `datamodel`,
  `circuit`, `blocks`, `mesh`, `hex`, `image` - is a library project that spark references (`tools/spark/app/spark.fireproj`, `BuiltIns.All()`):
  one program, no `Library.Load`, the same `Register`. Their texts are embedded and added at the start. Their folder, found again under
  `tools/spark/ext`, adds nothing (the name comes once).
* **Built in or a plugin.** `hex` and `image` were plugins (`"linkage": "plugin"`); they are built in since a spark built on Windows with MSVC
  cannot build or load a plugin: linkage `"shared"` is only made by gcc/clang (Linux, macOS) and MinGW, with MSVC spark is linked `"static"`
  (no DLLs of its modules, no `spark.firehost`), and `--linkage plugin` refuses MSVC (`A fire plugin is a shared library: ... Windows with
  MinGW`) - docs/spec/NATIVE_BACKEND.md "Plugins". On such a spark the plugins of others fail to build with that message in the Extensions panel.
* **Plugins.** Every extension of a folder spark does not have built in. spark builds the folder's project
  with `forge build <project> --engine native --linkage plugin [--host <spark>] -o <cache>/<name>/<name>` (a library with linkage `plugin` is built
  as a plugin, not packed): the shared library for a native spark - built for the running spark with `--host` when `<spark>.firehost` lies next to
  it (spark is linked `"shared"`) - and the bytecode (`.fireplugin`) for the VM, from one build. spark loads `<name>.fireplugin`: the VM takes the
  bytecode, a native spark the library next to it. The cache is `<spark's folder>/extensions-cache/<name>` with `stamp.json` (the key, the
  version of spark.api it was built for - `Spark.Api.Text()` -, whether it worked and why not) and `build.log`.
* **The key** of a build is a hash of the version of spark.api, the files of the extension's folder (not `bin/`, `obj/`, `out/`, `pub/`, `testing/`), the sources of
  the spark.api its project references and the program of spark (path, size, time). A changed source, another spark.api or another spark: built
  again before it is loaded. A build that failed is not repeated for the same key (the panel shows why; *Rebuild* builds again).
* **The version check.** The `"api"` of the description against `Spark.Api.Check` (a newer or older main version, a revision this spark lacks:
  the extension is listed as *does not fit* with the reason, never loaded - its files open as text); the stamp's `api` against `Spark.Api.Text()`
  (else built again); `Library.Load` compares the interface hashes of every module the plugin was built against with the program's - a plugin
  built against another interface of spark.api (`it was built against another interface of the module 'spark.api'`) is built once more and loaded.
* **While it builds** the document of its file type shows a `PendingEditor` ("its editor is being built"); when the build is done the workbench
  puts the extension's editor in (`ExtensionReady`), when it failed the text editor.
* **Failures never take spark down.** An exception while loading (`Library.Load`, the entry, `Register`, a class that is no factory) switches the
  extension off at once with the message (status bar, Output, the panel; its files open as text). An exception in a handler - a call of spark
  into the editor (`Activate`, `Tools`, `Position`, a tool of its toolbar, ...) or anything its elements do while the root hands out an event or
  paints (`UI.Root.OnFault`: the root goes on with the next event) - closes that editor: its document gets the text editor, the content stays.
  After three failures the extension is off for the session.
* **Disable / Enable** (the panel): disabled, its editors close (their documents get the text editor), what it registered goes, a plugin is
  unloaded (`Library.Unload`: its static fields go; its code stays in the process); the settings keep it off (`spark.extensions.disabled`). Enabled,
  it is loaded again when it is needed - a plugin from the same build (`Library.Load` of it again). A plugin rebuilt after it was linked into the
  process cannot replace its classes: the panel says that the new build is active after the next start of spark.
* **Open With...** (File, the explorer's context menu): the text editor and every editor of a usable extension whose patterns match, of both
  priorities; *Always use it for .x files* remembers the choice for the type (`spark.openWith`), otherwise it is for this opening only.
* **VM and native are the same path.** In the VM (spark run with `forge run`/`fire spark.fbc`, the tests, `tests/spark`) the built-in extensions
  are linked into the program like in the native spark, and plugins are built with the same forge command and loaded in the same process with
  `Library.Load` - the VM loads their `.fireplugin`. Only the `--host` differs: a VM has none (the bytecode of a plugin is checked against the
  interfaces of the program's modules when it is loaded), a native spark builds its plugins for itself.

## The extensions of spark

| Extension | Kind | Files | What |
|---|---|---|---|
| `spark.markdown` | built in | `*.md`, `*.markdown`, `*.mdown`, `*.xmd` | text, preview, both or the **surface** of a canvas (selector; [docs/tools/notes.md](../tools/notes.md): containers, drawings and lines on a surface, the tools in its tool bar, a Markdown document becomes a canvas after a question and is renamed to `.xmd`), links followed in the preview with back/forward; the help: *Help > Documentation* (F1) opens `docs/README.md` (`FIRE_DOCS`, or `docs/` next to spark) in the preview |
| `spark.stats` | built in | `*.stats.json` | the statistics of a native build (`--stats`) as a report: size, code and data by origin, typing by module, the biggest functions, no C interface, helpers; reload, copy |
| `spark.profile` | built in | `*.fireprofile` | a profiled run: the lines that cost the most, every file's lines with code (never ran marked), a line opens its file; *Run > Save Profile* writes one from the Profile panel |
| `spark.packets` | built in | `*.fplog` | a packet recording: time, direction, device, length, hex, text; filtered by direction, copied |
| `spark.pixel` | built in | `*.png`, `*.bmp`, `*.gif` (option) | pencil, eraser, fill, picker, palette, zoom, grid, its own undo; saved as PNG |
| `spark.hex` | built in | binaries (`*.bin`, `*.fbc`, `*.so`, ...); any file (option) | offset, hex, text; a hex digit types over a nibble, undo, find bytes or `"text"`, go to an offset (Go to Line), 8/16/32 a row |
| `spark.image` | built in | `*.png`, `*.bmp`, `*.gif` | fitted or zoomed over a checkerboard, its size |
| `spark.markup` | built in (F4) | `*.fxml` | the markup designer: the text (colours, completion and problems from `forge serve`), next to it or alone the design view - the interface drawn by `ui` in a program of its own through the host display; a click in it puts the caret into the element's tag -, the attributes of the element at the caret as a `PropertySet`; the generated script ([docs/ui/markup.md](../ui/markup.md)) |
| `spark.datamodel` | built in (F4) | `*.fdata` | the data model designer: the diagram (entities, enums, types, relations; drag, two-click relations, diagrams), the properties of the selection as a `PropertySet`, the problems and the generated code or the DDL of a database from forge, import, create and migration through `forge data`; a text view ([docs/data/designer.md](../data/designer.md)) |
| `spark.blocks` | built in (F4) | `*.fblocks` | the block editor: the model in 3D (pencil, paint, fill, erase; right click erases, right drag turns) and a layer from above, mirror x, the size, parts (parent, pivot) and animations with their keys in the Properties panel, the pose of the animation chosen in the 3D view, the colour palette under the editor; the preview - the model file forge makes of the unsaved text (`IForge.Generate`) drawn by `scene3d` in spark's process, an animation playing -, the export of the `.f3d`, the problems of forge in the error list ([docs/graphics/models.md](../graphics/models.md)) |
| `spark.mesh` | built in (F4) | `*.fmesh` | the CAD editor: faces chosen in a turned view (click, shift), box/cylinder/sphere/plane added, the faces chosen extruded, moved, scaled, turned (spark's dialogs), mirrored, flipped, coloured, deleted; their middle in the Properties panel; parts and animations, the palette, the preview and the export as in `spark.blocks` (whose `ModelEditor` it shares) |
| `spark.circuit` | built in (F4) | `*.biscuit` | the circuit editor: the schematic in a `UI.CircuitView` of `circuits.ui` in spark's process, simulated live; the palette with the pictures of the parts in the panel Toolbox (shown while a circuit is the active document: `"when": "editor == circuit"`), the examples (after a question when a circuit is drawn), run/reset/speed, rotate, mirror, inputs and outputs, the element or the circuit (positions, ports) as a `PropertySet`, find and replace, the problems and the script from forge, the import of a circuit of Falstad's simulator ([docs/circuits/README.md](../circuits/README.md)) |
| `spark.simulation` | built in | `*.fsim` | the simulation: the parts of circuits as they look (`UI.CircuitFace`), arranged on a page and operated while the circuits run in spark's process; the modes Operate and Edit, the dialog Add, the object chosen as a `PropertySet`, steps of undo of its own on the document's `IUndoStack` ([docs/tools/spark.md](../tools/spark.md#the-simulation)) |

Each brings its toolbar as data and its texts in de, en, fr, es, pl and ru (`ExtTests.TextsComplete` compares the keys).

## A template

`ember create --template spark-extension <Folder> [--api path/to/spark.api.fireproj]` (`tools/ember/spark_template.fire`; spark.api by default
from `FIRE_SPARK_API` or the checkout ember runs from) writes a solution to start from: `<name>/` the extension (a library with linkage
`plugin`, an editor of `.fsm` state machines with its toolbar as data - Check publishes diagnostics, Add State -, a command, a setting, texts in
six languages), `<name>.generator/` the generator forge runs for `.fsm` files (`generators`: a machine becomes a class) and `demo/`, a program
whose `lights.fsm` becomes `LightsMachine`. `forge run <Folder>/<name>.firesln` runs the demo; with `<Folder>/<name>` in `FIRE_SPARK_EXTENSIONS`
spark builds and loads the editor (`tests/spark/extensions`). The generator is a library of its own: the editor's plugin must not import what
spark does not have (`generator`).

## The frame

`tools/spark/app` (project `spark.fireproj`, solution `tools/spark/spark.firesln`) is spark's side: the main window in markup
(`MainWindow.fxml`: title bar of the small mode, menus, the four main strips, the DockManager with Solution Explorer, Runtime | Devices, Properties,
Output | Build Log | Error List | References | Tests | Threads | Call Stack | Scope | Watch | Exceptions | Profile | Breakpoints | Extensions, the documents, the status bar), `Workbench.fire` (documents, the guard, the placing of toolbars,
modes, theme, culture, recent files, welcome dialog), `Commands.fire` (the handlers of the markup), `Documents.fire` (`IDocument`, `IUndoStack`),
`TextEditor.fire` (the built-in editor of text and code: the first editor written against spark.api), `Host.fire` (`IEditorHost`),
`Extensions.fire`, `ExtensionsUi.fire`, `BuiltIns.fire` (F3: the extensions - [Loading extensions](#loading-extensions)), `Services.fire` (the clients of spark.services on one `Dispatcher`, drained by the cycle of the window), `Language.fire` (`FireLanguage`, the
`ILanguage` of fire on `ServeClient` + `BackgroundCheck`), `Forge.fire` (`IForge` on the clients), `Explorer.fire` + `ExplorerMenu.fire` (the Solution Explorer - symbols, pale folders, context menu - from the
plan), `Runner.fire` (run, build, test: Build, Build virtual, Build Solution, Clean, Publish, Pack, the overlays of the unsaved texts, the build
window - the Build Log, also floating as a window of its own), `Debugger.fire` (F2: the debugger in the frame - breakpoints of the gutter, also conditional ones, hit counts and tracepoints through the gutter's
context menu and `BreakpointDialog`, the line of the debugger, the panels Threads, Call Stack, Scope, Watch - expressions the program evaluates
at every stop, a changed value highlighted -, Exceptions, Profile, Breakpoints; the hover of a value while paused; the breakpoints and watches
saved per workspace in the settings, `spark.debugState`, at most 20 workspaces; a test under the debugger, also native; the frame chosen in the Call
Stack for Scope, Watch, the hover - its line marked with `CodeEditor.SetDebugFrameLine`; the breakpoints follow an edit at once; F10 in the full
mode: Step Over with a debug session, the menus without one), `Setup.fire` (Project > Properties - also icon, references, publish, folders, notes, the solution and the tool definitions of
`fire.native.json` -, Tools > Toolchains, forge install-standard /
toolchain-setup / toolchaintest), `Dialogs.fire` (spark's own dialogs: settings, first start, names, questions, templates, pack, the settings of a breakpoint), `Play.fire`
(`spark --play <script>`, the end-to-end cases of `tests/spark`), `Settings.fire` (`settings.json` in spark's folder through
`Spark.Services.Settings`: `FIRE_SPARK_HOME`, else `%APPDATA%\fire\spark` or `$XDG_CONFIG_HOME/fire/spark`, `~/.config/fire/spark`; watched on
the disk; the recent files and solutions, the dock layout, the debugger's breakpoints and watches by workspace), `Icons.fire`, the texts in `i18n/spark.<culture>.json` (en and de complete, fr and es
the menus and tools). Tests: `tools/spark/app/testing` (`forge test tools/spark/app/spark.fireproj`; the tests set `FIRE_DISPLAY=headless` and
`FIRE_SYSTEM_THEME=off` themselves when they are missing), and `forge conformance spark` (tests/spark: `solution`, `f1`, `debugger`).

Started with a file, spark is in the **small mode** (E4): its own title bar (app, menu ☰ with New, Open, Build, Settings, Full Mode, Exit; Save, Undo,
Redo | the pill with the selectors and the file name | the document's tools and the window buttons; dragging the empty bar moves the window, a double
click maximizes, the edges resize it), the editor, the output group, Runtime | Devices and Properties. Without a file, or with a project or a
solution, it starts in the **full mode** with the welcome dialog; *View > Small Mode* and *☰ > Full Mode* switch.

The main window lies on **Mica** (Windows 11; `UI.SparkTheme.ApplyMaterial(root, dark, Backdrop.Mica)` in `Workbench.ApplyTheme`): its title bar (both
modes), the menu bar, the tool strips and the band of the document tabs are open on it, the panel of the tool strips and the status bar a light layer,
panels and editors opaque ([the look of spark](../ui/styling.md#the-look-of-spark)). Windows 10 gives acrylic instead; Linux and macOS an opaque window in the
same colours. The windows of the dialogs (`DialogHost`: welcome, first start) keep the desktop's frame and acrylic, menus and popups their acrylic surfaces.
`FrameTests.MicaBars` checks the bars; `FIRE_SPARK_MICA=<folder>` writes the window with its alpha (`spark-mica-<full|small>-<dark|light>.png`) to lay
over a picture of Mica.

## Not yet

* The frame since F1, track 9: a fault of a handler shows in *Output* with its trace; F2, Shift+F12 and the highlighting of the name at the caret
  (`CodeEditor.SetSymbolHighlights`) work for locals, parameters and lambda parameters, F2 and Shift+F12 follow overrides and implementations;
  project and solution files keep their comments (`Spark.Services.JsonText`); the Test Explorer goes to a test (double click, *Go to test*); a
  deleted file of an open document asks (keep it unsaved, or close it); the layout keeps floating groups and windows of their own
  (`spark.separateWindows` in the settings: floating panels in windows of their own).
* (spark.services is wired in since F1, track 7 of ROADMAP_IDE: `IForge` sits on `ServeClient.Send`, jobs of forge and `generate`; the language
  fire is `SparkApp.FireLanguage`.) What F-M1 still lacks is listed there.
* Extensions (F3): `panels` of an extension become tool windows when it is loaded, but they are not in the layout spark saves; `languages`
  with a class are loaded for `LanguageFor`, not yet for the outline and the language services of the frame; `newFiles` are not in the menus;
  `when` of a command is not evaluated (only `CanRun`). A kind C extension (its own process) does not exist yet.
* Generators of packages are not an
  extension point of spark: a file one of them takes is generated by forge while it is typed (View > Generated Output; [GENERATORS.md](../spec/GENERATORS.md)).
