# The list of equality: C# spark and spark in fire

**The C# spark is removed as of 22.12.2026** (`src/fire.Editor` with its libraries, `fire.sln`, `publish.cmd`, `setup-sharp.iss`; the owner's decision in
[DECISIONS.md](../DECISIONS.md), *Nachtrag 22.12.2026 (spark)*; [ROADMAP_IDE](../ROADMAP_IDE.md), phase F6). spark in fire is the only spark; this list stays as
the record of what the C# spark had and where spark in fire stood when it went. The column *C#* and the text below speak of the C# spark as it was.

The one list that says, for every function of the C# spark (`src/fire.Editor`), where spark in fire (`tools/spark`) stands: **erledigt** (done), **teilweise** (partly: what is
missing is named), **NotYet** (the menu item or window is there, or still missing, and does nothing yet). It is the list of the section "Übergang" of
[ROADMAP_IDE](../ROADMAP_IDE.md): the C# spark goes when it is green except for what the user strikes out, and spark in fire has run for one version in daily use.

How the list was made (13.12.2026): the menu rows come from `tools/spark/app/MainWindow.fxml` (an item with `OnClick="NotYet"` is NotYet, every other has a handler in `Commands.fire`);
the *Test* column names the test class (`tools/spark/app/testing`, headless against the real forge) whose source mentions the handler, the command text or its key - a search,
not a proof: `-` means no test names the item directly (it may be covered through another path, as every item of a group that has a test of the group). The rows below the
menus are written by hand from [spark.md](spark.md), the tests and the C# sources. The conformance runs of forge (`forge conformance spark`, `ide`) cover the processes underneath
(`tests/spark/*`, `tests/ide/*`). Windows and macOS are not checked at all (only Linux, headless).


## Menus

### File

21 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| New > Solution... |  | yes | erledigt | - |
| New > Project... |  | yes | erledigt | - |
| New > Script... | Ctrl+N | yes | erledigt | SparkTitleBarTests |
| New > Markdown | Ctrl+Shift+N | yes | erledigt | - |
| New > Raster Image |  | yes | erledigt | NewImageTests |
| New > Circuit |  | yes | erledigt | NewImageTests |
| New > Block Model |  | yes | erledigt | - |
| New > Mesh Model (CAD) |  | yes | erledigt | - |
| New > Data Model |  | yes | erledigt | NewImageTests |
| Open... | Ctrl+O | yes | erledigt | DialogCommandTests |
| Open With... |  | yes | erledigt | - |
| Open Project or Solution... | Ctrl+Shift+O | yes | erledigt | - |
| Templates > Open Template... |  | yes | erledigt | TemplatesTests |
| Templates > Copy Template to My Templates... |  | yes | erledigt | TemplatesTests |
| Templates > Open My Templates Folder |  | yes | erledigt | TemplatesTests |
| Close Solution / Project |  | yes | erledigt | - |
| Save | Ctrl+S | yes | erledigt | F1Tests, F1bTests, F5OverviewTests |
| Save As... |  | yes | erledigt | - |
| Save All | Ctrl+Shift+S | yes | erledigt | - |
| Close Document | Ctrl+W | yes | erledigt | - |
| Exit |  | yes | erledigt | - |

### Edit

19 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Undo | Ctrl+Z | yes | erledigt | ExtTests, F1Tests, F4BlocksTests |
| Redo | Ctrl+Y | yes | erledigt | ExtTests, F1Tests, F4BlocksTests |
| Cut | Ctrl+X | yes | erledigt | F1bTests |
| Copy | Ctrl+C | yes | erledigt | DialogCommandTests, F3Tests, F4GeneratorTests |
| Paste | Ctrl+V | yes | erledigt | F4DataTests |
| Delete | Delete | yes | erledigt | DialogCommandTests, ExplorerMenuTests, F1Tests |
| Select All | Ctrl+A | yes | erledigt | - |
| Find... | Ctrl+F | yes | erledigt | ExplorerMenuTests, ExtTests, F1Tests |
| Find Next | F3 | yes | erledigt | F4CircuitTests |
| Find Previous | Shift+F3 | yes | erledigt | - |
| Go to Line... | Ctrl+G | yes | erledigt | - |
| Go to Definition (Ctrl+Click) | F12 | yes | erledigt | - |
| Find References | Shift+F12 | yes | erledigt | - |
| Rename Symbol... | F2 | yes | erledigt | F1Tests, F1bTests, RefactorUiTests |
| Refactor > Rename Symbol... | F2 | yes | erledigt | F1Tests, F1bTests, RefactorUiTests |
| Refactor > Move to Namespace... |  | yes | erledigt | - |
| Refactor > Undo Refactoring |  | yes | erledigt | - |
| Refactor > Split into Class Files... |  | yes | erledigt | SplitAppTests |
| Toggle Comment | Ctrl+Shift+C | yes | erledigt | - |
| Format Document | Shift+Alt+F | no (new in spark in fire) | erledigt | FormatTests |
| Format Selection | Ctrl+Shift+Alt+F | no (new in spark in fire) | erledigt | FormatTests |

### Project

18 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Add New > Script... |  | yes | erledigt | ExplorerMenuTests |
| Add New > Fire Class |  | yes | erledigt | ExplorerMenuTests |
| Add New > FXML Window |  | yes | erledigt | ExplorerMenuTests |
| Add New > FXML View |  | yes | erledigt | ExplorerMenuTests |
| Add New > Markdown Document... |  | yes | erledigt | ExplorerMenuTests |
| Add New > Raster Image... |  | yes | erledigt | NewImageTests |
| Add New > Other File... |  | yes | erledigt | ExplorerMenuTests |
| Add Existing File... |  | yes | erledigt | ExplorerMenuTests |
| Add Reference... |  | yes | erledigt | ExplorerMenuTests |
| New Project in Solution... |  | yes | erledigt | - |
| Add Existing Project to Solution... |  | yes | erledigt | ExplorerMenuTests |
| Set as Start Project |  | yes | erledigt | ExplorerMenuTests, F1bTests |
| Pack Library as Package (.fpk)... |  | yes | erledigt | F2Tests |
| Install Library (pack and install) |  | yes | erledigt | InstallTests, MenuTipTests |
| Reload Project (read the folder again) |  | yes | erledigt | - |
| Todo List |  | yes | erledigt | F5NotesTests, F5TodoTests |
| Overview |  | yes | erledigt | F5NotesTests |
| Project Properties... |  | yes | erledigt | F2Tests, SplitAppTests |

### Git

15 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Create Repository... |  | yes | erledigt | GitPanelTests, GitTests |
| Clone Repository... |  | yes | erledigt | CloneTests, GitCloneTests |
| Commit... |  | yes | erledigt | GitPanelTests, GitTests |
| Pull |  | yes | erledigt | GitPanelTests, GitTests |
| Push |  | yes | erledigt | GitPanelTests, GitTests |
| Fetch |  | yes | erledigt | GitPanelTests, GitTests |
| Server Address... |  | yes | erledigt | GitPanelTests, GitTests |
| Repository (Branches, Graph, Rebase, Reset) |  | yes | erledigt | GitRepoTests |
| History... |  | yes | erledigt | GitPanelTests, GitTests |
| History of This File... |  | yes | erledigt | GitPanelTests |
| Show Changes of This File |  | yes | erledigt | GitPanelTests |
| Discard Changes of This File... |  | yes | erledigt | GitPanelTests |
| Branches... |  | yes | erledigt | GitPanelTests, GitTests |
| Show Git Panel |  | yes | erledigt | GitPanelTests |
| Refresh |  | yes | erledigt | GitPanelTests |

### Run

29 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Start / Continue (to next breakpoint) | F5 | yes | erledigt | F1Tests, F2Tests, ServicesTests |
| Start Without Debugging | Ctrl+F5 | yes | erledigt | - |
| Recompile and Start | Ctrl+Shift+F5 | yes | erledigt | - |
| Build |  | yes | erledigt | ServicesTests, ToolbarTests |
| Build Solution | Ctrl+Shift+B | yes | erledigt | - |
| Build virtual... |  | yes | erledigt | F2Tests, ToolbarTests |
| Clean |  | yes | erledigt | F2Tests |
| Clean Solution |  | yes | erledigt | - |
| Publish |  | yes | erledigt | - |
| Publish Solution |  | yes | erledigt | - |
| Cancel Build | Ctrl+Pause | yes | erledigt | - |
| Quick Build (for tests: -O0, split) |  | yes | erledigt | ToolbarTests |
| Step Over | F10 | yes | erledigt | - |
| Step Into | F11 | yes | erledigt | - |
| Step Out | Shift+F11 | yes | erledigt | - |
| Continue (like F5) | F8 | yes | erledigt | F2Tests |
| Break All |  | yes | erledigt | - |
| Run to Cursor (new, not in the C# spark) | Ctrl+F10 | no | erledigt | F2DebugTests |
| Run to End (ignore breakpoints) |  | yes | erledigt | - |
| Ignore Error and Continue | Shift+F8 | yes | erledigt | F2Tests |
| Stop | Shift+F5 | yes | erledigt | F2DebugTests |
| Debug |  | yes | erledigt | ToolbarTests |
| Release |  | yes | erledigt | ToolbarTests |
| Performance |  | yes | erledigt | ToolbarTests |
| Run Engine > Virtual Machine |  | yes | erledigt | - |
| Run Engine > Native (build and run the program) |  | yes | erledigt | - |
| Program Arguments... |  | yes | erledigt | F1Tests |
| Run with Profiler |  | yes | erledigt | F2Tests |
| Save Profile |  | yes | erledigt | F2Tests |
| Toggle Breakpoint (current line) | F9 | yes | erledigt | F2DebugTests, F2Tests |

### Test

9 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Test Explorer |  | yes | erledigt | F1Tests, TestExplorerTests |
| Run All Tests (of the Explorer's scope) | Ctrl+R | yes | erledigt | F1Tests, ServicesTests |
| Debug the Selected Test |  | yes | erledigt | - |
| Run Tests of This File |  | yes | erledigt | TestScopeTests |
| Run Failed Tests |  | yes | erledigt | TestScopeTests |
| Stop Test Run |  | yes | erledigt | - |
| Scope: Solution |  | yes | erledigt | TestScopeTests |
| Scope: Project |  | yes | erledigt | TestScopeTests |
| Scope: Current File |  | yes | erledigt | TestScopeTests |

### Devices

10 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Search for Devices |  | yes | erledigt | DevicesTests |
| Connect |  | yes | erledigt | DevicesTests |
| Disconnect |  | yes | erledigt | DevicesTests |
| Set as Default Device |  | yes | erledigt | DevicesTests |
| Clear Default Device |  | yes | erledigt | DevicesTests |
| Open Packet Trace |  | yes | erledigt | DevicesTests |
| Show Simulated Loopback Device |  | yes | erledigt | DevicesTests |
| Set as Default for this Project |  | no | erledigt (new: the C# spark had one global default device; kept in the project file, `settings.defaultDevice`) | DevicesTests |
| Clear Project Default |  | no | erledigt (new) | DevicesTests |
| Reload Package Drivers |  | yes | erledigt (C# in the device panel; here also in the menu) | DevicesTests; services: DevicesServiceTests |

### Tools

17 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Package Manager (ember)... |  | yes | erledigt | PackageManagerTests |
| Install Package File (.fpk)... |  | yes | erledigt | InstallTests |
| Open the Package Sources Folder |  | yes | erledigt | - |
| Install Changed Package Sources |  | yes | erledigt | F2Tests |
| Install Changed Packages of the Solution... |  | yes | erledigt | DialogCommandTests |
| Toolchain Settings... |  | yes | erledigt | F2Tests, PrepareTests |
| Extensions |  | yes | erledigt | F3Tests |
| Language > As the System |  | yes | erledigt | - |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Language >  |  | yes | erledigt | ExplorerMenuTests, ExtTests |
| Options... |  | yes | erledigt | F1Tests, F3Tests, FrameTests |
| Assistant > Enabled | Ctrl+^ | yes | erledigt | AssistantTests, MenuTipTests |
| Assistant > *character* (Sparky, Flint, Wick) |  | fire only (C#: the assistant's own menu) | erledigt | AssistantTests |
| Assistant > Model (the models there; Download Models...) |  | fire only | erledigt | AssistantTests |
| Assistant > Settings... |  | fire only | erledigt | AssistantTests, MenuTipTests |
| MCP Server (for AI Tools) |  | yes | erledigt | McpTests |

### View

28 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Output |  | yes | erledigt | - |
| Build Log |  | yes | erledigt | - |
| Error List |  | yes | erledigt | - |
| Threads |  | yes | erledigt | - |
| Scope |  | yes | erledigt | F4CircuitTests |
| Stack |  | yes | erledigt | - |
| Watch |  | yes | erledigt | - |
| Exceptions |  | yes | erledigt | - |
| Breakpoints |  | yes | erledigt | F2DebugTests |
| Profile |  | yes | erledigt | - |
| Extensions |  | yes | erledigt | F3Tests |
| Devices |  | yes | erledigt | - |
| Solution Explorer |  | yes | erledigt | - |
| Git |  | yes | erledigt | GitPanelTests |
| Test Explorer |  | yes | erledigt | F1Tests, TestExplorerTests |
| References |  | yes | erledigt | - |
| Outline |  | yes | erledigt | - |
| Generated Output |  | yes | erledigt | - |
| Todo |  | yes | erledigt | F5TodoTests |
| Properties |  | yes | erledigt | - |
| Runtime |  | yes | erledigt | - |
| Toolbars |  | yes | erledigt | - |
| Toggle Markdown / Design Preview | Ctrl+Shift+V | yes | erledigt (Markdown: Text/Split <-> Vorschau, Leinwand beendet das Bearbeiten eines Containers; Markup-Editor: die Entwurfsansicht aus und wieder ein wie *Design view* des C# spark - Text und Entwurf bzw. Entwurf allein <-> Text) | HelpMenuTests |
| Small Mode (one document) |  | yes | erledigt | - |
| Theme > As the System |  | yes | erledigt | - |
| Theme > Dark |  | yes | erledigt | - |
| Theme > Light |  | yes | erledigt | - |
| Reset Layout |  | yes | erledigt | - |

### ?

7 erledigt, 0 NotYet.

| Menu item | Keys | C# | spark in fire | Test |
|---|---|---|---|---|
| Welcome... |  | yes | erledigt (no key: Ctrl+F1 of the C# spark now opens the documentation) | F4CircuitTests, F5SamplesTests, SparkTitleBarTests |
| Setup Wizard... |  | yes | erledigt | - |
| First Steps | F1 | yes | erledigt (`docs/tools/first-steps.md` in der Vorschau; Ordner wie bei The fire Language) | HelpMenuTests |
| Documentation (the command `markdown.help` of `spark.markdown`) | Ctrl+F1 | no (new in spark in fire: the extension command of the Markdown editor; the C# spark has no row for it) | erledigt (`docs/README.md` in der Vorschau; the row stands below First Steps; F1 and Ctrl+F1 also in the small mode) | HelpMenuTests, ExtTests |
| The fire Language |  | yes | erledigt (`docs/language/README.md` in der Vorschau; Ordner wie bei Help > Documentation: FIRE_DOCS, `docs/` neben spark oder darueber) | HelpMenuTests |
| Samples... |  | yes | erledigt | F5SamplesTests |
| About spark... |  | yes | erledigt | AboutTests |

## Panels and windows

| Function (C# spark) | spark in fire | Test |
|---|---|---|
| Solution Explorer: tree from the plan, symbols, context menu by node, filter, drag and drop, tool bar, *Show All Files* | erledigt | ExplorerMenuTests, F1Tests; services: ExplorerTests |
| Solution Explorer: the notes row (C#: the Notes folder) | erledigt (F5) | F5NotesTests; services: ExplorerTests |
| Output panel with the input line | erledigt | ServicesTests |
| Build log, Error List (symbol column for error / warning / message, filters, a click opens the place) | erledigt | F1Tests, ServicesTests |
| Test Explorer (tree of tests, run, results) | erledigt (F5): the tests are listed before a run (forge serve `tests`; the lines of the file where forge does not run), project > class > test with a state symbol (not run, running, passed, failed), Run all / selected project, class or test / failed, Debug, Stop, Go to test also for a test that never ran, a saved test file is read again; one row per parameter set, the text of unsaved documents (the editor's text, also while typing), a details area below the tree (message, output, place, call stack with clickable frames), the state per project and class (14.12.2026) | TestExplorerTests, F1Tests, F1bTests, ServicesTests, TestScopeTests; services: TestCatalogTests, TestScanTests; conformance: tests/ide/serve-tests |
| Debugger panels: Threads, Call Stack, Scope, Watch, Exceptions, Breakpoints | erledigt | F2Tests, F2DebugTests |
| Profile panel | erledigt | F2Tests |
| Runtime panel (CPU, memory, events) | erledigt | FrameTests |
| Devices panel | erledigt (F5: the drivers with their devices - state, description, the star of the default device -, Search / Connect / Disconnect / Check Availability / Packet Trace / Terminal, the default device as a selector of the strip, a context menu; new: the second line of a simulated device with its last message or the levels of its pins, of a real device while it is connected; the drivers of the installed packages through a driver agent - *Reload Package Drivers*, C# `PackageDriverAgent`; the default device of a project with the question Overwrite / Ignore / Cancel) | DevicesTests; services: DevicesServiceTests |
| Device host for the programs spark runs (`FIRE_DEVICE_HOST`, C# `DeviceHostServer`) | erledigt (F5: a program in the VM - Ctrl+F5 and F5 - uses spark's devices, `Device.Default` is spark's default device; a native program or one without host opens the same devices itself - `FIRE_DEVICES`, `FIRE_DEFAULT_DEVICE` -; the host passes on serial and loopback devices, not those of the driver agent; 22.12.2026: a program reports what happens on the devices that live in it - the levels of its simulated GPIO chip show at `gpio:sim` of the list, every change in the packet trace) | DevicesTests; services: DevicesServiceTests |
| Properties panel (file, element, schematic, model) | erledigt | F1Tests, F4Tests, F4CircuitTests |
| References panel, Outline | erledigt | F1bTests, ServicesTests |
| Git panel, diff, branches, Repository view | erledigt (F5): the panel (View > Git) with the branch line (ahead / behind), the message (Ctrl+Enter commits) and Commit / Commit & Push, the lists Staged / Changes / Untracked / Stashes with the letters and colours of the rows and the buttons of a row (stage, unstage, discard), Stage / Unstage / Discard / Ignore / Open, Fetch / Pull / Push, Stash / Apply / Pop / Drop, the diff of a file as a coloured read-only document, the branch dialog (switch, create, delete), the history dialog, the Commit Identity dialog (`git config`, opens when a commit lacks an identity); the Repository view (a window of its own - the owner's choice, 22.12.2026: he finds it better in a window than as a tab -, with a tool strip of symbols for Fetch / Pull / Push / Stash / Refresh and the filter, a text beside the symbol only for Fetch and Stash, a tooltip on each: the graph of all branches with lanes, branches, servers' branches, tags, stashes, the files and changes of a commit, filters by text / author / path; check out, branch and tag here, cherry-pick, revert, merge, rebase, reset soft / mixed / hard with the loss named in the question, delete, push and delete a tag; the banner with Continue / Skip / Abort for a merge, rebase, cherry-pick or revert that stopped); the letters of the files and a `*` on folders in the Explorer (*Git > File States in the Explorer*), the branch with its distance in the status bar; system `git` as a job. Struck by the owner, 22.12.2026: staging single lines ("Zeilen bereitstellen brauchen wir erstmal nicht") | GitPanelTests, GitExtrasTests, GitRepoTests; services: GitTests |
| Todo panel | erledigt (F5: the Todo window, active project / chosen project / solution, four states, edit in place, context menu, writes back only the changed line) | F5TodoTests, F5NotesTests; services: NotesTests |
| Extensions panel (new in spark in fire) | erledigt | F3Tests |
| Generated Output (the code of a generator) | erledigt | F4GeneratorTests |
| Small mode (one document), full mode, themes, layouts, reset layout | erledigt | FrameTests |
| Tool strips (Run, Build, target box, hare) | erledigt | ToolbarTests |
| Busy pointer and the progress popup | erledigt | FrameTests, SplitTests |

## Dialogs

| Dialog (C#) | spark in fire | Test |
|---|---|---|
| Welcome window (new project, open, recent; with a tile for the samples in spark in fire) | erledigt | FrameTests, WelcomeTests, F5SamplesTests |
| Setup wizard (first start, compilers, models) | erledigt: language, compilers, the preparation after *Finish*; the model catalog of the C# wizard (`ModelCatalog`: read from the source of `ai.models`, size, license, memory, what fits the machine - `MachineInfo`, a model too big cannot be chosen) and `ModelDownload` (a step of the preparation: progress, Cancel, Retry from the `.part`, attempts, SHA-256) plus the native build of the assistant as a step (fire only: C# built it at the assistant's start) | FirstStartModelTests, PrepareTests, TargetSetupTests, ServicesTests; services: ModelCatalogTests |
| Splash window | erledigt | FrameTests |
| Options (General, Editors, extension pages, file types, language) | erledigt | F1Tests, F3Tests, FrameTests |
| Project properties and the native build options (compiler, targets, defines) | erledigt | F2Tests, SplitTests |
| New project / template dialog, *Copy Template*, *My Templates* | erledigt | ServicesTests, TemplatesTests; services: UserTemplatesTests |
| Samples dialog | erledigt (F5) | F5SamplesTests; services: SamplesTests |
| Pack dialog (*Publish*) | erledigt | F2Tests |
| Package manager dialog | erledigt (F5: search, table, install/update/remove, from file, GitHub spec; not ported: the question before replacing the same version) | PackageManagerTests; services: EmberTests |
| Git dialogs (commit, clone, push, server) | erledigt, in another form: clone is the dialog, commit / push / server are the panel and a one-line dialog (the C# commit dialog with check boxes is the panel's lists) | CloneTests, GitPanelTests |
| New image dialog | erledigt (name, size 1-4096, background; PNG only: the pixel editor writes PNG, the C# dialog also had BMP and went to 8192) | NewImageTests |
| Circuit dialog and circuit find | erledigt (as questions of spark and the editor's own find) | F4CircuitTests |
| Breakpoint conditions and tracepoints | erledigt | F2DebugTests |
| Reference dialog, Open With, deleted-file question, input and confirm dialogs | erledigt | F1Tests, F3Tests, F1bTests, ServicesTests |
| Refactoring dialog (rename, move to namespace, split into class files) | erledigt | RefactorTests, SplitTests |
| Device terminal window | erledigt (F5: a floating tool window per device - state, Connect, ASCII / hex dump, Show sent, Follow, Clear, a line in text with `\r \n \t \xNN` or in hex, the line ending) | DevicesTests; services: DevicesServiceTests |
| About window | erledigt (F5: version, credits, license texts, Copy Info; the addresses are text, not links) | AboutTests |
| Build progress window | erledigt (the progress popup and the Build Log) | SplitTests |

## Editors

| Editor (C#) | spark in fire | Test |
|---|---|---|
| Code editor (colours, folding, completion, hover, live errors, go to definition, find references) | erledigt | FrameTests, ServicesTests, F1Tests |
| Markdown (text, preview, both; help view) and the canvas (notes/overview.xmd) | erledigt (F5): `spark.markdown` has the views Text / Text and Preview / Preview / Surface for every document; the canvas (`canvas.fire`): surface, select/move/size, tools Container/Rect/Ellipse/Arrow/Pen/Text/Connect/Embed/Color/Fill, text edited in place with the format tools, lines selected and coloured, Markdown rendered in containers, `src=` containers (page, picture, link), Delete, zoom, Fit, undo, the question that makes a `.md` a canvas (rename to `.xmd`, Save As suggests `.xmd`), the editor of a new container opening at once after the Container tool (Undo on the empty field takes the container back), what is in a container (or, for the text of the overview, the whole surface) at half opacity while its text is edited, ticking off the tasks of the text of a container or of the overview (a click on the box: open, in progress, done, open; one undo step, one line; also in Preview), a nested read-only surface for `src=*.xmd` (cycles shown as the file's name), the Ctrl+Shift+V toggle (Split/Text <-> Preview, Surface: ends the editing of a text); ticking off a todo list that a container shows with `src=*.md` (22.12.2026: a click on a box writes that file - only the mark of its line, the line endings stay; through spark, `IEditorHost.WriteFile` of spark.api 1.11: an open document of the file follows at once, one with unsaved changes is in the way and the status bar says so; a file that changed meanwhile is read again instead; also in Preview; no undo step in the canvas - the change is in the other file) | ExtTests, F5OverviewTests, MarkdownFormatTests; services: OverviewTests |
| Todo list in the Markdown preview (boxes of the four marks) | erledigt (`Markdown.MarkdownView.TaskMarks`: the boxes of `[ ]`, `[/]`, `[x]`, `[#]`; a list that has none of them stays as it is) | packages/markdown ViewTests, F5TodoTests |
| Circuit editor (`.biscuit`) | erledigt | F4CircuitTests |
| Block editor (`.fblocks`) | erledigt | F4BlocksTests |
| CAD editor (`.fmesh`) | erledigt | F4MeshTests |
| Markup designer (`.fxml`) | erledigt | F4Tests |
| Data model designer (`.fdata`, database) | erledigt | F4DataTests |
| Hex editor, image viewer, pixel editor | erledigt | ExtTests |
| Build statistics viewer, profile viewer, packet recordings | erledigt (F5: a packet recording also live from the Devices panel, with Record and Clear) | ExtTests, F2Tests, DevicesTests |
| File viewer window | erledigt (F5: `FileViewer.fire` - Go to Definition of a name of a prelude (the standard library, a package) shows it read only in a window that floats over spark, at the declaration (the caret line marked) instead of a tab; one per prelude, a further jump moves it, closed it comes back; Ctrl+click in it jumps on (in the text, another prelude, a file in a viewer of its own); a file that cannot be read shows why) | FileViewerTests |

## What the processes underneath have

| Function | C# | spark in fire | Test |
|---|---|---|---|
| Notes folder, todo list, canvas format (headless) | `fire.Project/Notes` | erledigt (`Spark.Services`) | NotesTests, OverviewTests (services) |
| Sample catalog and `forge package-dist` ships `Samples/` | `SampleCatalog` | erledigt | SamplesTests (services), `tests/ide` |
| MCP server (`Mcp.Server`, `Mcp.HttpHost`; the same tools, resources, events and connection file, [spark-mcp.md](spark-mcp.md)) | yes | erledigt | McpTests; McpTests (`packages/mcp`) |
| Assistant (builds and starts `packages/assistant`: natively into `assistant-native/` with its key, else in the VM; one for all sparks, `assistant.pid`; the MCP server while it is on; Ctrl+^; the first start writes `assistant.json`) | yes | erledigt (Windows and macOS not checked) | AssistantTests, ServicesTests |
| Settings of the C# spark read at the first start | - | not planned (the user, 14.12.2026: the settings of the old spark need not be migrated - spark in fire starts with its own) | - |
| Windows and macOS | yes | not checked | - |
