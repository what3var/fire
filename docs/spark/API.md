# spark.api - what spark and its extensions say to each other

Status: **version 1.0, frozen** (F3 of [ROADMAP_IDE.md](../ROADMAP_IDE.md); drafted in F1, track 6; decisions E1, E7, E14, the toolbar rule and the small
mode). What "frozen" means is in [Versions and stability](#versions-and-stability).
Code: `tools/spark/api` (library project `spark.api.fireproj`, import `spark.api`, namespace `Spark`), tests `tools/spark/api/testing`
(`forge test tools/spark/api/spark.api.fireproj`). The frame that implements spark's side is `tools/spark/app` ([below](#the-frame)).

```fire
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

spark.api has a **version**: `Spark.Api.Version()` (the main version, `1`), `Spark.Api.Revision()` (what was added within it, `0`) and
`Spark.Api.Text()` (`"1.0"`). The `"api"` of a description says what the extension is written against: `"1"` (any 1.x) or `"1.2"` (it needs
revision 2). `Spark.Api.Check(api)` gives the reason an extension does not fit this spark, and spark lists it with that reason instead of loading it:

| `"api"` | spark.api 1.0 says |
|---|---|
| `"1"`, `"1.0"` | fits |
| `"1.3"` | `spark.api 1.3 needs revision 3 of spark.api 1; this spark has 1.0.` |
| `"2"` | `spark.api 2 is newer than this spark (1.0): it needs a newer spark.` |
| `"0"` | `spark.api 0 is an older main version than this spark's (1.0): the extension has to be ported to spark.api 1.` |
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

**Binary compatibility** is a second, separate check: a plugin is built on the machine from its sources against the spark.api of the running spark
(see [Loading](#loading-extensions)). `Library.Load` compares the hashes of the interfaces of every module the plugin was built against with the
program's and refuses another one (`The plugin 'X' cannot be loaded: it was built against another interface of the module 'spark.api'`). spark
answers that with a new build, not with compatibility across builds: the key of the cache contains the sources of spark.api and the program of
spark itself, and the stamp of a built plugin keeps `Spark.Api.Text()` - a plugin built for another version is built again before it is loaded.

## The interfaces

| Interface / class | Side | What |
|---|---|---|
| `IEditorFactory` | extension | `IEditor Create(IDocument doc, IEditorHost host)` |
| `IEditor` (`EditorBase`) | extension | `View()` (the element in the tab), `Tools()` (its toolbar **as data**), `Activate`/`Deactivate`, `Save(doc)` (the model into the document), `Reload(doc)`, `OwnUndo` + `CanUndo`/`CanRedo`/`Undo`/`Redo` (an editor without its own undo uses the document's stack), `CanEdit(cmd)`/`Edit(cmd)` (`cut copy paste delete selectAll find replace findNext findPrevious goToLine toggleComment goToDefinition`), `SelectedText()`, `Position()` (status bar), `GoTo(line, column)`, `Dispose()` |
| `IDocument` | spark | `Path`, `Title`, `Kind` (`Text`/`Bytes`), `Version`, `IsDirty`, `ReadOnly`, `Text()`, `Bytes()`, `SetText`, `SetBytes`, `MarkChanged()` (an editor with its own model), `Undo` (an `IUndoStack`), `Watch(handler)`/`Unwatch` (`"changed"`, `"dirty"`, `"saved"`, `"path"`, `"disk"`) - **owned by spark**: when an editor dies, the content stays |
| `IUndoStack`, `IUndoStep` | spark / extension | `Push(step)`, `BeginGroup(title)`/`EndGroup()` (nested groups are one step), `Undo`/`Redo`, `CanUndo`/`CanRedo`, `UndoTitle`/`RedoTitle`, `MarkSaved()`/`AtSaved` (the dirty mark follows it), `Clear`, `Count`; a step has `Title`, `Undo()`, `Redo()` |
| `IEditorHost` | spark | `Post(work)`, `Publish(path, source, diagnostics)` (error list, squiggles), `Status(text)`, `Output(text)`, `Open(path, line, column)`, `ShowProperties(object)` (the Properties panel), `Settings(extension)` (an `ISettings`), `Forge` (an `IForge`), `LanguageFor(path)`, `ToolsChanged()` |
| `ISettings` | spark | `Get(key, fallback)`, `Set(key, value)`, `Bool`/`Int`/`Text`, `Watch(key, handler)`/`Unwatch` - JSON in spark's settings, one section per extension |
| `ICommand` (`LambdaCommand`) | extension | `CanRun(host, editor)`, `Run(host)` - a menu row and a key from the description |
| `IPanel` (`PanelBase`) | extension | `View()`, `Tools()` (data, shown in the panel's own strip), `Shown`/`Hidden`, `Dispose` |
| `ISettingsPage` | extension | `View(settings)`, `Apply(settings)` (false keeps the dialog open on that page) - only when the declared settings (bool, int, float, string, choice; spark shows them on a page per `page`) are not enough. Until extensions are loaded (F3) the frame registers a page with `Workbench.RegisterSettingsPage(extension, id, page)` |
| `ILanguage` (`LexerLanguage`) | extension | for the code editor: `Lexer()` (a `UI.Code.ILexer`, line by line, never waits), `Opened`/`Changed`/`Closed`, and asynchronously with a reply lambda: `Complete`, `Hover`, `Signature`, `Definition`, `References`, `Folding`, `Inactive`, `Symbols`; diagnostics come through `host.Publish` |
| `IForge` | spark | `Available`, `Serve(method, paramsJson, reply)`, `Run(arguments, line, done)` (build, bytecode, test, ... with `--report json`), `Plan(path, reply)`, `Generate(path, text, reply)`, `Cancel(id)` - JSON text in and out (the protocols of FORGE_SERVE.md and PLAN_JSON.md), so an extension never starts forge itself |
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
`Find(id)`, `SetEnabled`, `SetChecked`, `Commands()`, `Selectors()`, and `Version` - call `Changed()` after changing an item; spark shows it anew in its
next cycle. A `ToolItem` has `Kind`, `Id`, `Text`, `ToolTip`, `Icon` (a name - `Save`, `Play`, `Folder`, ... - or path data), `IconColor` (Start is
green), `ShowText`, `Enabled`, `Checkable`/`IsChecked`, `Priority`, `OnRun` or `Command`, and for a selector `Choices`, `Selected`, `OnSelect(index)`.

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

| List | Required | Meaning |
|---|---|---|
| `editors` | `id`, `class` (an `IEditorFactory`), `files` | `priority`: `default` opens the files, `option` only in *Open With...*; `title` |
| `commands` | `id`, `title` | `class` (an `ICommand`), `menu` (`Edit`, `Image`, `Tools/Extensions`), `keys`, `when` (`editor == <id>`), `icon` |
| `panels` (new in this draft) | `id`, `class` (an `IPanel`), `title` | `side` (`left right top bottom`), `group` (panels of one group are tabs of one pane), `icon` |
| `languages` (new) | `id`, `class` (an `ILanguage`) or `lexer` | `files`; with only `lexer` (`fire`, `plain`) the language has colours and nothing else |
| `newFiles` | `title`, `template` | `folderMenu` |
| `settings` | `id`, `type` (`bool int float string choice`), `title` | `default`, `page`, `choices` |
| `settingsPages` (new) | `id`, `class` (an `ISettingsPage`) | `title`, `page` |

`panels`, `languages` and `settingsPages` are new; ember and forge do not check them yet (they pass through). Generators are **not** here: they are
`generators` at the top level of the manifest (forge runs them, E8).

## The frame

`tools/spark/app` (project `spark.fireproj`, solution `tools/spark/spark.firesln`) is spark's side: the main window in markup
(`MainWindow.fxml`: title bar of the small mode, menus, the four main strips, the DockManager with Solution Explorer, Runtime | Devices, Properties,
Output | Build Log | Error List | References | Tests | Threads | Call Stack | Scope | Watch | Exceptions | Profile | Breakpoints, the documents, the status bar), `Workbench.fire` (documents, the guard, the placing of toolbars,
modes, theme, culture, recent files, welcome page), `Commands.fire` (the handlers of the markup), `Documents.fire` (`IDocument`, `IUndoStack`),
`TextEditor.fire` (the built-in editor of text and code: the first editor written against spark.api), `Host.fire` (`IEditorHost`),
`Services.fire` (the clients of spark.services on one `Dispatcher`, drained by the cycle of the window), `Language.fire` (`FireLanguage`, the
`ILanguage` of fire on `ServeClient` + `BackgroundCheck`), `Forge.fire` (`IForge` on the clients), `Explorer.fire` (the Solution Explorer from the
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
solution, it starts in the **full mode** with the welcome page; *View > Small Mode* and *☰ > Full Mode* switch.

## Not yet

* The frame since F1, track 9: a fault of a handler shows in *Output* with its trace; F2, Shift+F12 and the highlighting of the name at the caret
  (`CodeEditor.SetSymbolHighlights`) work for locals, parameters and lambda parameters, F2 and Shift+F12 follow overrides and implementations;
  project and solution files keep their comments (`Spark.Services.JsonText`); the Test Explorer goes to a test (double click, *Go to test*); a
  deleted file of an open document asks (keep it unsaved, or close it); the layout keeps floating groups and windows of their own
  (`spark.separateWindows` in the settings: floating panels in windows of their own).
* (spark.services is wired in since F1, track 7 of ROADMAP_IDE: `IForge` sits on `ServeClient.Send`, jobs of forge and `generate`; the language
  fire is `SparkApp.FireLanguage`.) What F-M1 still lacks is listed there.
* Loading extensions as plugins (F3): the descriptions are read, the factories are registered by spark itself (statically built in).
