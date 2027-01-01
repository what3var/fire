# spark.services - the clients without a user interface

Status: **F1, track 5**, the debugger since **F2** of [ROADMAP_IDE.md](../ROADMAP_IDE.md) (decisions I2, I5, E9, E11). Code: `tools/spark/services` (library project
`services.fireproj`, import `spark.services`, namespace `Spark.Services`), tests: `tools/spark/services/testing`.

```
forge test tools/spark/services/services.fireproj                                   # VM
FIRE_FORGE=<dist>/forge forge test tools/spark/services/services.fireproj --engine native
```

Everything spark does through a process lives here, as plain fire classes with doc comments and without `ui`: the language services
(`forge serve`), the background check, the plan of a solution and the templates (`forge plan --json`, `forge templates --json`, `forge new`), the debugger (the debug protocol of the VM and of native debug builds),
build/run/test (`forge build|publish|bytecode --report json`, `fire run`, `forge test --report json`), the settings, the recent files, the
first-start check. `spark.api` (`IForge`, `ILanguage`) and the frame (`tools/spark/app`) wrap them; they never need a thread of their own.

## The model: pumped on the caller's thread

No client waits for a process. Each one implements `Spark.Services.IPumped` (`bool Pump()`): it reads what its child wrote (without
waiting), turns lines into answers and events and calls the handlers **from `Pump`**, on the thread that pumps. The frame adds the clients to one
`Dispatcher` and drains it from the loop of the window:

```fire fragment
var dispatcher = new Spark.Services.Dispatcher()
dispatcher.Add(serve)        // ServeClient
dispatcher.Add(check)        // BackgroundCheck
dispatcher.Add(plans)        // PlanClient
dispatcher.Add(run)          // RunClient (and BuildClient, TestClient, Job)
root.OnTick = func () on dispatcher => { Drain() }
```

`Dispatcher.Post(lambda)` runs an action at the next `Drain`; `RunUntil(condition, timeout)` drains until a condition holds (tests, a synchronous
caller). A handler is never called inside the call that sends a request: even a request to a server that does not run is answered at the next pump.

Rules for handlers (they follow from [ownership](../language/13-ownership.md) and [lambdas](../language/12-lambdas.md)):

* bind them with `on`: `serve.Hover(path, offset, func (Spark.Services.SymbolInfo h) on this => { ShowTip(h) })` - never `this` in a lambda without `on`.
* the answer object belongs to the call of the handler: copy what you need, or keep it with `take` (`value = take h`).
* the clients keep the handlers they are given (`take`); a lambda bound to an object must not outlive that object - remove a client from the
  dispatcher (and `Shutdown`/`Kill` it) before its owner ends.

**Faults of handlers** do not vanish and do not end a client: an exception of a handler goes to a `HandlerFault` (`Source` - "serve: hover",
"dispatcher: pump", "dispatcher: post" -, `Error` as `Class: message`, `Message`, `StackTrace`, `Text()`), handed to `OnFault` of the
`ServeClient` (the handler of an answer, `OnDiagnostics`, `OnReady`, `OnEnded` - a throwing `OnEnded` does not stop the restart) or of the
`Dispatcher` (whatever a `Pump` of any client or a posted action throws; `Faults` counts them); the next answer, client and action still run.
Without an `OnFault` the text goes to the output of the program. spark shows it in *Output* with the trace and a hint in the status bar.
(`Message` is public since F3: spark's root hands what an element of an extension threw - `UI.Root.OnFault` - to the same `HandlerFault`.)

Synchronous forms exist for tests and for code that may block (a command line tool): `ServeClient.StartAndWait`, `Request`, `Answer(id)`,
`Wait(id)`, `Job.Wait`, `BuildClient.Wait`, `RunClient.Wait`, `PlanClient.LoadNow`/`WaitIdle`, `Templates.List`/`New`.

## ServeClient (`20_serve.fire`, answers in `10_serve_types.fire`)

`forge serve` as a child, one JSON line per message ([FORGE_SERVE.md](../spec/FORGE_SERVE.md)).

| Group | API |
|---|---|
| configuration | `ForgePath` (default `Tools.Forge()`), `Packages` (`--packages`), `Debounce` (initialize), `LogFile` (`--log`), `ClientName`, `AutoRestart`, `MaxRestarts`/`RestartWindow` (5 within 60 s), `RequestTimeout` (0: none), `CheckTimeout` (checkProject, 300 s), `Environment`, `Command`/`CommandArguments` (another program: the fake of the tests), `Time` (a `Clock`) |
| life | `Start()` (initialize is sent at once; the documents and projects the client keeps follow without waiting - the server takes messages in order), `StartAndWait(ms)`, `Shutdown(ms)` (shutdown - it waits for earlier checkProjects -, exit, kill after the time), `Kill()`, `IsRunning`, `IsReady`, `Capabilities`, `Has(name)`, `ServerName`, `Starts`, `LastError`, `ErrorOutput` (stderr, 64 KB), `ProcessId`, `PendingCount` |
| events | `OnReady(int start)` (initialized: 1 the first, 2.. after a restart), `OnEnded(int code, string why)` (`why`: the `fatal:` line of exit code 70, the last stderr line, or `EOF`), `OnDiagnostics(DocumentDiagnostics)` (the pushes of the server: only for open documents and not newer than the client's version; older than it: `Stale`), `OnLog(string)` (stderr lines, a handler that threw) |
| documents | `Open(path, text, kind?, project?, baseFolder?, includes?)` -> version (1, or one more), `Change(path, text)` -> version (one edit: the changed middle), `Edit(path, offset, removed, inserted)` -> version (an edit the editor knows; UTF-16 offsets = fire string indexes), `SetContext(path, project, includes?)`, `Close(path)`, `IsOpen`, `VersionOf`, `TextOf`, `OpenDocuments()`; a `resync` of the server is answered with the whole text (a new version) by the client itself |
| projects | `Project(key, paramsJson)` (kept, sent again after a restart; `PlanProject.ServeParams(key)` makes it), `DropProject(key)`, `Invalidate()` |
| requests (each returns the id; the handler gets the typed answer) | `Diagnose(path)` -> `DocumentDiagnostics`, `CheckProject(file, done, name?)` / `CheckProjectKey(key)` -> `ProjectCheck`, `Completion(path, offset)` / `MarkupCompletion` -> `CompletionList`, `Hover` -> `SymbolInfo`, `Signature` -> `SignatureInfo`, `Definition` -> `DefinitionInfo`, `References` -> `ReferenceList`, `ProjectReferences` (`scope` `project`: the other files of the project too; without the capability `referencesProject` the document's) -> `ReferenceList`, `Rename(path, offset, newName)` -> `RenamePlan` (`Found`, `Name`, `NewName`, `Path`, `Line`, `Edits`, `Files()`; the server changes nothing), `Symbols` -> `Outline`, `Folding` / `Inactive(path, done, target?, defines?)` -> `LineRanges`, `PreludeSource(name)` -> `PreludeText`, `Tests(path, done, text?)` -> `TestList`, `Generate(path, done, text?)` -> `GenerateResult`; raw: `Send(method, paramsJson, lambda<ServeReply>)`, `Notify(method, paramsJson)` |
| control | `Cancel(id)` (`cancel` to the server: a waiting request is answered `cancelled`, a checkProject stops at its next safe point; the handler gets that answer - or the result when it was too late), `Forget(id)` (cancel and drop the handler), `Wait(id, ms)`, `Answer(id, ms)` (the typed answer of a request sent without handler, owned by the caller), `Request(method, params, ms)` (raw, synchronous) |

Every answer derives from `ServeAnswer`: `Id`, `Method`, `Ok`, `ErrorCode`, `ErrorMessage`, `Cancelled`. Error codes are the server's (`parse`,
`method`, `params`, `document`, `cancelled`, `internal`) and the client's: `ended` (the server ended before it answered, or did not run),
`timeout` (`RequestTimeout`, or the time of `Answer`; the request is cancelled on the server too). After an error the answer has its defaults
(`Found` false, empty lists).

**Restart:** when the server ends without `Shutdown` (exit code 70, a crash, EOF, killed), every waiting request gets `ended`, `OnEnded` comes, and
the client starts it again (`AutoRestart`) - `initialize`, then every project and every open document with its current text and version; `OnReady(n)`
says it is back (the frame resubscribes nothing; the diagnostics come again from the server). After `MaxRestarts` ends within `RestartWindow` it
stays down (`LastError`: "... not started again").

## BackgroundCheck (`30_check.fire`)

The planning of the analyses while the user types: `Changed(path)` (after `serve.Change`) or `Type(path,
text)` (both), `Forget(path)`, `Delay` (300 ms of calm), `Active` (its document first; otherwise the one changed last), `OnResult(DocumentDiagnostics)`
(`Stale` when the text changed meanwhile; an older result never follows a newer one; `DeliverSuperseded = false` drops a stale one),
`OnFailed(DocumentDiagnostics)` (an analysis that failed, with `ErrorCode` and `ErrorMessage` - nothing of it is a result),
`ProjectFile`/`ProjectNames`/`ProjectDelay` (1.5 s) and `OnProject(ProjectCheck)` for the check of the whole project - with `ProjectNames` every
named project of the solution `ProjectFile`, one after the other (`OnProjectRound` before the first of a round). One analysis at a time: the active document, then the other documents (the one changed last first), then the projects - a check of a project waits while an
analysis of a document is due or on its way; `Waiting` counts what waits for its turn. A change while an analysis is on its way **cancels it on
the server** (`Cancels` counts), a change during a project check cancels that and plans the round anew - with `ProjectOnChange = false` only
`ProjectChanged()` does, which the frame calls when a declaration changed, a document was opened or closed, or `PlanClient.OnSource` named a
file that another program wrote. `Time` takes a `FakeClock` (the tests move
the time themselves).
The server pushes diagnostics on its own as well (`ServeClient.OnDiagnostics`, after its `Debounce`): the frame uses one of the two ways per document
(`OnDiagnostics` costs nothing extra).

## EditLog, DeclarationShape (`31_editlog.fire`, `32_shape.fire`)

`EditLog` keeps the changes of a document since some version, to carry places of an older text into the current one: `Add(TextEdit.Of(oldText,
offset, removed, inserted))` at every change, `Version`, `CanMap(version)`, `MapOffset(offset, version)` and `MapPlace(line, column, version)` (a
`TextPlace`; lines and columns from 1, without the text - `TextEdit.Of` knows the lines of the change). A place inside removed text goes to where
the removal was, text inserted exactly at a place comes after it; `Touch()` is a version without a change, `Reset()` forgets everything (the text
was replaced as a whole: older places cannot be carried), only the last `Capacity` (4096) changes are kept. `EditLog.ShiftInPlace(starts, lengths,
edit)` and `Shift` move sorted ranges through one change. The frame carries the findings of a `Stale` result with it (`Language.fire`).

`DeclarationShape.Of(text)` is what the other files of a program can see of a file: its tokens (`Tokens(text)`: no comments, no blanks) without the
bodies of its functions - a block right after the `)` of a parameter list or of a statement's condition, not after `new()`. A change inside a body
or a comment leaves the shape; a declaration, a signature, a field, an `#import` changes it; `undefined` when the text cannot be read as tokens
right now (an open string; the caller keeps the shape it knew). The frame asks for it once per pause, when the result of the text as it is
arrives, and plans the check of the projects only when it changed (`BackgroundCheck.ProjectOnChange = false`): typing in the body of a function
cannot change the findings of the files that are not open.

## PlanClient, SolutionPlan, Templates (`40_plan.fire`, `45_templates.fire`)

* `SolutionPlan.Parse(json)` - `Workspace`, `SolutionPath`/`SolutionName`/`SolutionFolders`, `Startup` (`StartupProject`), `BuildOrder`,
  `Projects` (`PlanProject`: `Name`, `Path`, `Directory`, `Type` (`IsProgram`, `IsLibrary`), `Import`, `Namespace`, `Standard`, `InSolution`,
  `Entry`, `Problems`, `References` (`PlanReference`), `Files`, `TestFiles`, `ContentFiles`, `IgnoredFiles`, `CopyFiles`, `BuildActions`, `Folders`,
  `OutputFolder`, `Program`, and of the plan `Errors`, `Sources` (`PlanSource` with `Generator`), `Packages`, `LibraryOrder`, `SettingsJson`,
  `TypeChecking`, `LibrariesJson`), `Generators`; `Project(name)`, `ProjectOf(path)`, `AllProblems()`.
* `PlanProject.ServeParams(key)` - the message `project` of serve: the files and test files, the libraries, the type checking, its own import for a
  library, the project file. The libraries of the plan go to serve as they are (`LibrariesJson`): serve takes their `files` as the plain paths the
  plan writes (beside `{"path","text"?}`; tests/ide/serve-project-plain-paths).
* `PlanClient`: `Open(file)` (loads in the background, then watches the folder with `IO.FileWatcher`), `Close()`, `Refresh()`, `OnPlan(SolutionPlan)`
  (`Current` belongs to the client), `OnError(string)`, `RefreshDelay` (300 ms), `Watch`, `Loads`, `IsBusy`, `LastError`, `LoadNow(file)`,
  `WaitIdle()`. A change of a `.fireproj`/`.firesln`, and a file or folder that is created, deleted or renamed (not below the build folders and `.git/`), plans
  again; a changed source alone does not (`PlanClient.Matters`). One load at a time, a change during a load brings one more.
* `Templates`: `List()` -> `TemplateList` (`Items` of `TemplateInfo`: `Scope`, `Id`, `Title`, `Description`, `IconKey`, `DefaultName`, `Extension`,
  `Type`, `Files`, ...; `Find(id)`, `OfScope("project"|"code")`), `New(template, folder, name?, project?, solution?)` -> `NewResult` (`Project`,
  `Solution`, `Made`, `OpenFiles`); `Roots`, `User`, `Packages`. These two wait for forge (well under a second).

## PackageSources (`68_packages.fire`): Tools > Install Changed Packages of the Solution

The libraries of a plan against a package store - which are not installed, changed since or have another version. `new PackageSources(forge?, store?)`:
`StoreRoot` (FIRE_PACKAGES, else `Packages` next to forge - the store forge and ember use), `Scan(plan)` -> the `PackageSource`s of the library projects in the
order of the build (`Name`, `Path`, `Directory`, `Version`, `InstalledVersion` - undefined when it is not installed -, `Hash`, `State`, `IsDue`), `Installed()`
(name -> version of the store). `State` is `new` (not installed), `changed` (the folder hashes to another value than its mark), `version` (another
version than the installed one and no mark), `unknown` (the same version and no mark: nothing tells), `same` (the folder is what was installed); `IsDue` is
new, changed or version.

`HashOf(folder)` is **the hash `forge install-standard` makes** (native/forge/project/standard.c): SHA-256 over the files of the folder - not `testing/` on top,
`bin/`, `obj/`, `out/`, `pub/` - in the order of their paths (ordinal, with `/`), each as the path, a newline and its bytes. The marks of the store are `.source-stamps.json`:
forge writes it - `install-standard` for the standard packages, `forge install <library>` for the folder of a library it installed (after the version of
`versionAutoIncrement` was written back); spark only reads it. A package is `same` when its folder hashes to its mark; a package file installed over it
(`forge install <file>.fpk`) takes the mark away. `Tools.Ember(forge?)` finds ember (`FIRE_EMBER`, next to forge, PATH) for the Package Manager.

The way a library gets into the store is `forge install` (docs/tools/forge.md): it checks, packs and installs it, raises the version of a project with
`versionAutoIncrement` once the package is in, and marks the folder. The frame (`SetupActions.InstallSources(names)`, `InstallFile(path)`) runs it as the steps of a
`SetupRun` - one `forge install <solution> -p <library>` (or `<project>`) per library, `forge install <file>.fpk` for a package file - (progress popup with Cancel,
lines into the Build Log); `Project > Install Library` and `Tools > Install Package File...` start the same run for one library / one file, with
`Runner.InstallCandidate(plan)` choosing the library (the Solution Explorer's selection, else the project of the active document, else the only library).

## ClassSplitter (`66_split.fire`): Refactor > Split into class files

`ClassSplitter.Plan(text, scan, SplitOptions(mergeEnums, mergeUnits), existingNames, fileName)` is a pure function: from the text of a code file, the answer of `forge serve` to `declarations` (`ServeClient.DeclarationsOf`, `ClassSplitter.ScanText`: where
the declarations stand, read on the tokens) and the names of the files in the folder it makes a `SplitPlan`: `Files` (`SplitFile`: `Name`, `Text`, `Declarations`, `Exists`), `Rest` (the text of the original afterwards), `RestEmpty`, `Collisions`, `Moved`; `Ok` false with a `Reason`
(`none`, `single`, `stay`, `conditional`) when there is nothing to do. `SplitOptions.ReplaceNamespace`/`Namespace` put ONE namespace block (or none) into the new files instead of the blocks they stood in; `ExistingNamespace(scan)` (`""`, the dotted name or `"*"`) and `Suggest(serve, projectNamespace, folders)` (names by forge: `ServeClient.NamespaceNameOf`) make the suggestion of the dialog. It changes no character of the text (except for a replaced namespace): slices of it are moved, the line breaks and a byte order mark stay. Details: [the refactoring in spark](../tools/spark.md#refactor-split-into-class-files).

## The other files

| File | What |
|---|---|
| `01_trace.fire` | `SparkTrace`: the trace of spark ([spark.md](../tools/spark.md)) |
| `33_diagnosticmerge.fire` | one row per finding in the Error List, though forge serve and a build both report it |
| `41_projectfiles.fire` | what belongs to a project, a solution or a folder |
| `42_explorertree.fire`, `43_filemanager.fire` | the filter, the way to a row and *Show All Files* of the Solution Explorer; the command lines that open a folder in the file manager |
| `47_targets.fire` | the targets of forge, asked from forge itself |
| `49_search.fire` | Find in Files |
| `51_testscan.fire`, `73_testcatalog.fire` | the tests of a text and of a solution before any run (Test Explorer) |
| `52_startclean.fire` | what Start runs from the active file, and Clean |
| `57_remote.fire` | the serial lines and boards the debugger can use |
| `58_devices.fire`, `58_packagedrivers.fire`, `59_devicehost.fire` | the device manager of spark, the drivers of the installed packages, the devices of spark for a program it runs |
| `67_markuppair.fire`, `67_refactor.fire` | a markup file and its code-behind as a pair; applying a rename or a move across files |
| `69_ember.fire` | `EmberClient`: the Package Manager through the command line of ember |
| `70_about.fire`, `75_models.fire` | the credits of *Help > About*; the models of the assistant |
| `71_gitclone.fire`, `72_git.fire`, `72_textdiff.fire` | Git through the git program of the system; a unified diff of two texts |
| `74_knowledge.fire` | the search in the documentation and the samples for the [MCP server](../tools/spark-mcp.md) |

## Job, BuildClient, RunClient, TestClient (`35_job.fire`, `50_run.fire`)

* `Job` - any child: `Program`, `Arguments`, `WorkingDirectory`, `Variables` (on top of the environment), `MergeError`, `KeepOutput`, `CancelLine`
  + `CancelGrace`; `OnOutput`, `OnError`, `OnExit`; `Start()`, `WriteLine`, `CloseInput`, `Cancel()` (the cancel line, kill after the grace; else
  kill), `Kill()`, `Pump()`, `Wait()`, `IsRunning`, `Finished`, `ExitCode`, `Cancelled`, `Output`, `Error`, `StartError`, `ProcessId` (while it runs). Git, ember and the MCP tools
  can run through it as well. Since F3 the builds of spark's plugins run through it (`IForge.Run` -> the frame's `ForgeJob`: `forge build <extension>
  --engine native --linkage plugin [--host <spark>] -o <cache>`, pumped by the dispatcher like every job; API.md "Loading extensions").
* `BuildClient.Start(command, args)` - `forge build|publish|bytecode ... --report json`; `OnEvent(ForgeEvent)` (every line: `start`, `progress`,
  `background`, `log`, `diagnostic`, `output`, `project`, `end`, and `text` for a line that is none), `OnDiagnostic`, `OnEnd(BuildResult)`
  (`Succeeded`, `ExitCode` 0/1/2/3, `WasCancelled`, `Summary`, `Error`, `Diagnostics`, `Outputs`, `OutputsOf(kind)`, `Output(kind)`, `Log`); `Cancel()`
  writes `cancel` to forge (exit code 3; killed after ten seconds).
* `RunClient.Start(target, args)` - `forge bytecode <target> -o <tmp.fbc> --report json` (`Project` -p, `BuildArguments`), then the VM the report
  names (output `vm`: the `fire` of the program's widths) with `run x.fbc -- args`, `FIRE_STDOUT_LINES=1`, `FIRE_PKG_PATH` with the folders of the
  `library` outputs. `OnBuild`, `OnDiagnostic`, `OnOutput`, `OnError`, `OnExit(code)` (-1: did not build or start - `Failure`), `OnState`
  (`building`, `running`, `ended`, `failed`); `WriteLine` (the input line), `CloseInput`, `Stop()` (cancels the build or kills the program;
  `Stopped`), `Unhandled` (the line "Unhandled exception of type ..."), `Diagnostics`, `StartProgram(fbc, args, vm?)` (no build), `ProcessId` (the VM
  that runs the program).
* `ProcessStats.Sample(pid)` - CPU (percent of one core since the sample before) and resident memory of a process, with `CpuHistory`/`MemoryHistory`
  (`Keep` samples); from `/proc` on Linux, on Windows and macOS from `Process.CpuTimeOf`/`MemoryOf` of the package `process`
  (`GetProcessTimes`/`K32GetProcessMemoryInfo`, `proc_pidinfo`); `SampleWithNatives(pid)` takes that way on any platform (the tests: on Linux the
  same natives read `/proc`). Only run on Linux: the Windows code is compiled and linked with MinGW but has not run; the macOS code is neither compiled nor run here.
  `ProcessStats.Bytes(n)` as text. The runtime panel of spark.
* `TestClient.Start(target)` - `forge test ... --report json` with `Engine`, `Filter`, `Arguments`; `OnStart(TestCase)`, `OnResult(TestCase)`
  (`Status` passed/failed/error, `Message`, `Output`, `File` and `Line` - where the test is), `OnLog`, `OnEnd(TestRun)` (`Cases`, `Find(class, method)`, `Passed`, `Failed`, `ErrorCount`,
  `Problems`, `Errors`, `Seconds`, `ExitCode`, `Succeeded`); `Cancel()` kills.
* `ForgeEvent.Parse(line)`, `DiagnosticText.Parse(line)` (the text forge prints without a report: `error E4022: ... (line 3)`,
  `lib: a.fire(96): error E3046: ...`).

## DebugClient, DebugFraming, DebugRun (`55_debug.fire`, F2), DebugUart, DebugEsp32 (`56_uart.fire`)

The debugger without a user interface: a pumped client of the
[debug protocol](../spec/NATIVE_DEBUG_PROTOCOL.md) that the VM in C (`fire run x.fbc` with `FIRE_DEBUG`, its hello says `"engine": "vm"`) and a
native debug build (`forge build --engine native -m DEBUG --debug-info`) both speak. Nothing blocks: every answer and event comes to a handler from
`Pump`.

* `DebugClient` - `Listen()` (tcp on 127.0.0.1, a free port: the value of `FIRE_DEBUG`, `tcp:127.0.0.1:PORT;token=T`; a connection whose hello has
  another token is dropped) or `UseFramed(write)` (stdio: the caller hands every line of the program's stdout to `Feed(line)` - false: the console -,
  the client writes its frames with `write`; the value `stdio;token=T`; the first command goes out at once, the program waits only 3 s for it;
  `UseFramed(write, true)`: a board - its hello has no token).
  `State` (`idle`, `listening`, `connected`, `ended`), `ConnectTimedOut`; what hello said: `Engine`, `Transport`, `Pid`, `Target`, `Mode`,
  `SourceFiles`/`SourceHashes` (by source index; undefined: the prelude, a library), `FirstUserSource`, `MainThread`; `Threads` (`DebugThread`: `Id`,
  `Name`, `IsMain`, `State` running/paused/ended, `Reason` entry/breakpoint/step/pause/unhandled/thrown, `Source`, `Line`, `File`, `Depth`,
  `ExceptionClass`/`ExceptionMessage`, `Unhandled`, `Thrown`, `ConditionError` - a breakpoint whose condition failed), `Thread(id)`, `Main`, `Paused`; `FileOf(source)`, `SourceOf(file)`,
  `SourcesNotMatching(texts)` (by the SHA-256 of hello: the files spark has changed since the build). Breakpoints by file: `SetBreakpoints(file,
  lines)` (ints or `DebugBreakpoint`: `Line`, `Condition`, `HitCount` with `HitOp` `eq`/`ge`/`mod`, `Log` - a tracepoint -, `Enabled` - a disabled
  one is not sent; `IsConditional`, `IsLog`, `Copy()`, `OptionsJson()`), `ClearBreakpoints()` (both with `send` false: nothing goes out yet -
  `FlushBreakpoints()` sends all files in one command, the program keeps the hit counts of those that stayed), `BreakpointsJson()` (`[source, line]`, with options
  `[source, line, {"condition", "hitCount", "hitOp", "log"}]`) - sent when the program connects, when they change, and at once when a plugin brings
  sources (`sources`: the program waits for them). Commands: `Continue(thread?, breakpoints?)`, `Step(thread, "line"|"into"|"out", done?)` (out at
  the top level: refused without a request), `Pause(thread?)`, `ThreadsNow`, `Trace` (`DebugReply.Frames()`: `DebugFrame` function, source,
  line), `Scopes(thread, done, frame?)` (`Scopes()`: `DebugScope` depth, functionTop, `Variables`; `frame` 1, 2, ...: a caller's, as in `Trace`),
  `Globals` (`Values("variables")`), `This(thread, done, frame?)` (`Value()`), `Expand(ref)`
  (`Values("children")`), `Evaluate(thread, expression, done, frame?)` (the protocol's `evaluate`: `Value()` named by the expression, expandable
  like a variable; refused - calls, assignments, `new` - and failed ones: `Ok` false with the reason; the program changes nothing), `Set(thread, ref, literal)` (`DebugValue.Literal(kind, text)`: a string gets its quotes), `Resume(thread)`, `Terminate`,
  `StartProfile` (`Profile`: `DebugProfileLine` source, line, hits, micros, file - with the end), `Detach`, `SetBreakOnThrown(bool)`/`BreakOnThrown`
  (the command `exceptions`, an addition to protocol 1). `Request(cmd, fields, done)` for anything else. A command without an answer within
  `RequestTimeout` gets `ErrorCode` `timeout`; when the connection ends, the waiting ones get `ended`. Handlers: `OnConnected`, `OnStopped`,
  `OnRunning`, `OnThread`, `OnThreadExited`, `OnSourcesAdded`, `OnLog` (`DebugLogLine`: `Thread`, `Source`, `Line`, `File`, `Text` - a
  tracepoint passed, the event `log`), `OnExited(code)`, `OnFault`. `DebugValue`: `Name`, `Kind`, `Class`, `Display`, `Ref`,
  `Expandable`, `Length`, `Truncated`, `Text()`, `CanSet`.
* `DebugFraming` - `Crc16` (CRC-16/CCITT-FALSE), `Frame(json)` (pure ASCII, `\u` escapes), `Unframe(line)` (undefined: no frame or a wrong CRC), `RS()`.
* `DebugRun` - the program from the source to the connection: `Engine` `vm` (`forge bytecode <target> -m DEBUG -o x.fbc --report json`, then the VM
  forge names with `run x.fbc -- args`, `FIRE_PKG_PATH`, `FIRE_STDOUT_LINES=1`) or `native` (`forge build <target> --engine native -m DEBUG
  --debug-info -o prog --report json`, then the program); `Transport` `tcp` or `stdio`; `Project`, `BuildArguments` (the overlays), `WorkingDirectory`,
  `Variables`, `RunAtEntry` (default: the main thread runs on from its entry at once; false: it stays there - spark's F10 before a run). `Client`
  (its `OnStopped` is the run's: use `DebugRun.OnStopped`), `OnBuild`, `OnDiagnostic`, `OnOutput`, `OnError` (stdio: the console between the frames),
  `OnState` (`building`, `starting`, `debugging`, `ended`, `failed`), `OnExit(code)` (-1: `Failure`); `Start(target, args)`, `WriteLine` (stdio: a
  line that starts with `\x1E` loses it), `CloseInput`, `Stop()` (cancels the build, or `terminate` and a kill after a second), `ProcessId`,
  `Output` (the file the build wrote), `Wait`, `Until`. `Attach()`: only the connection, for a program someone else starts (the VM of `forge test
  -m DEBUG` inherits `FIRE_DEBUG`; with the engine native `forge test --engine native -m DEBUG --debug-info`), `EndAttached()`.
* `ISerialLink` - a serial line to a board (`Open`, `Close`, `Write(text)`, `Read()` - what came, Latin1 -, `Reset()` - the chip restarts; false: the
  line cannot); `SerialLink(port)` is `Devices.SerialPort` (`serial:/dev/ttyUSB0`, `COM3`; 115200 8N1; Reset false: the package has no control of
  RTS/DTR yet).
* `DebugUart` - the framed protocol over an `ISerialLink`: `Begin(link)` (opens it, `UseFramed` as a board, `Reset`), `Take(text)` (the bytes that
  came, in pieces of any size: whole lines to the client or, not a frame, to `OnOutput` - also the log of ESP-IDF before a frame on the same line),
  `Pump`, `WriteLine` (the program's stdin), `Close`, `Until`; `State` `connecting`, `connected`, `ended`, `failed` (`Failure`: no hello within
  `Client.ConnectTimeout`), `Client`.
* `DebugEsp32` - an ESP32 program under the debugger: `IdfProject` (an ESP-IDF project; forge's output is its `main/`), `Port`, `IdfPy` (as it is;
  undefined: `EspIdf.Flash` with `Idf`, the lookup - undefined: `EspIdfLookup.ForMachine(IdfPath, ForgePath)`), `IdfPath`, `Idf`,
  `BuildArguments`, `Link` (default `SerialLink(Port)`); `Start(target)`: `forge build <target> -t esp32 -m DEBUG --debug-info -o <IdfProject>/main`,
  then `Flash()` - a build action of its own: `idf.py -p <Port> flash` in the project, its log to `OnBuildLine` - then `DebugUart` on the port;
  `State` `building`, `flashing`, `connecting`, `debugging`, `ended`, `failed`; `BuildCommand(target)`, `FlashCommand()`, `FlashPlan()`, `Stop()`. Not tested on a
  board (none here): the tests run the transport against a fake serial pair. `RemoteSession` has the same `IdfPy`, `IdfPath`, `Idf8266Path`, `Idf` for
  `DebugRun`. Both set the lookup's `Target` to their target and stop **before the build** when `FlashPlan().Mismatch` (only the other kind of SDK);
  `DebugRun.Esp32Project(name)` / `WriteEsp32Project(folder, name)`: the `CMakeLists.txt` of an esp32 run (stops when `IDF_PATH` is an ESP8266_RTOS_SDK;
  written when missing or when it is the unchanged file of an earlier spark).

## ESP-IDF without the PATH (`56_espidf.fire`)

Two kinds of SDK: ESP-IDF (the ESP32 family) and ESP8266_RTOS_SDK (the target `esp8266`; a folder with `components/esp8266`, its version from
`components/esp8266/include/esp_idf_version.h`). The lookup takes only the kind of its `Target`.

* `EspIdfLookup` - where ESP-IDF is (all of it fields, so the tests give folders of their own and build Windows command lines on Linux): `Os`, `Target`
  (`esp32`; `esp8266` wants ESP8266_RTOS_SDK - `Wanted()`), `Configured` (spark's `idfPath`), `Configured8266` (`idf8266Path`; `ConfiguredRoot()` the
  one of the target's kind), `Mismatch` (an SDK of the other kind the last `Find` saw when there was none of the wanted one), `IdfPathVariable`, `IdfToolsVariable`, `PathVariable`, `Home`, `ProgramFolders` (spark's and forge's and the per-user `fire` folder, `EspIdfLookup.UserFolder`: `Toolchains/esp-idf`,
  `Toolchains/esp/*/esp-idf` - where the setup wizard of the frame puts ESP-IDF, `TargetSetup` in `tools/spark/app/Targets.fire`; the folder of the user, `~/esp/<version>/esp-idf`, is one of the usual
  patterns), `EimFiles` and `Patterns` (undefined: `EimFilesOf()`, `PatternsOf()` of the platform and the target - `PatternsOfIdf()`, `PatternsOf8266()`);
  `ForMachine(configured, forge, target, configured8266)`; `Exported()` (IDF_PATH set, not of the other kind, and `idf.py` - Windows `idf.py.exe` - on the PATH); `Find()` - the setting, IDF_PATH, `eim_idf.json` (the selected
  installation, else the highest version), the usual folders (the highest version); a folder counts with `tools/idf.py`, its `tools` folder is taken as
  its parent; a portable tools folder next to the found SDK (`EspIdf.ToolsNear`: `<version>/.espressif`, `<version>/tools` with `python_env`/`dist`, `esp/.espressif`) becomes
  `EspIdfInstall.ToolsPath` - only without EIM's activation script and without an `IDF_TOOLS_PATH` of the machine - and `Command` sets `IDF_TOOLS_PATH` to it first, else Espressif's usual
  `~/.espressif` stays; `EspIdf.PythonNear` is the Python the setup wizard put into `Toolchains/python` next to an SDK in `Toolchains` (Windows ESP8266 command), `EspIdfInstall.Python` the one of `<ProgramFolder>/Toolchains/python` of spark, forge or the user for an SDK elsewhere (`C:\Espressif`; Windows only); a folder of the other kind is passed over and noted in `Mismatch`; the activation script of EIM goes with a folder EIM lists, and `EspIdfInstall.EimTools` is the `idfToolsPath` of its record (the tools are `<folder>/<tool>/<version>`; the setup wizard looks there for the RISC-V compiler the further ESP32 chips need, `TargetSetup.RiscvThere`) -; `Looked`,
  `NotFound()` (`EspIdf.MismatchText` when only the other kind is there, else *ESP-IDF not found: ...* / *ESP8266_RTOS_SDK not found: ...* with where it looked).
* Paths with a space (ESP8266_RTOS_SDK v3.4 and ESP-IDF before 5.0 do not run from one): `EspIdf.SafeRoot(os, home)` (`C:\Espressif`, else `~/esp`), `PathKind(os, path)` (`space`, `parenthesis`, on
  Windows `length` - more than `MaxPathLength` = 90 characters; "" none), `SpaceKind`/`SpaceProblem`, `PathWarning(os, install)` (*Warning: the ... path contains a space: ...* - the strict text for
  ESP8266_RTOS_SDK, ESP-IDF before 5.0 and an unknown version, the soft *Espressif recommends ...* for 5.0 and later; "" for a clean path) and `FlashHint(install)` (` - the SDK path contains a space: <path>`).
  `EspIdf.Resolve`/`Flash` carry them as `EspIdfCommand.Warning` and `.Hint` (also for an exported SDK); `DebugEsp32` (Start, Flash: through `OnBuildLine`) and `DebugRun` (remote run of a board: through
  `OnOutput`) say the warning before the build and add the hint to *the flash failed (idf.py exit code N)*; nothing is stopped by it.
* `EspIdf` - `Idf`, `Rtos` (the kinds), `KindFor(target)`, `KindOf(root)`, `InstallOf(root, source)`, `MismatchText(target, other)` (*The target
  esp8266 needs ESP8266_RTOS_SDK; found only ESP-IDF v6.1.1 (ESP32 family) at ...*), `RootOf(folder)`, `Expand(pattern)`, `ParseVersion`, `VersionOfRoot` (`tools/cmake/version.cmake`, else the folder name), `Compare`
  (numbers: 6.1.1 > 5.5, 5.10 > 5.9), `Command(os, install, args)` (Windows: `powershell.exe ... -Command` that dot-sources EIM's `.ps1` or `export.ps1`,
  calls `idf.py` and exits with its code - only single-quoted PowerShell literals; ESP-IDF before 4.0: `cmd.exe /d /c call export.bat >nul && idf.py`;
  elsewhere `bash -c ... fire-idf <export.sh or activate_idf_*.sh> <args>`; ESP8266_RTOS_SDK - no export.ps1/.bat - `IDF_PATH` set to the SDK, the
  toolchain next to it on the PATH, Windows `idf_tools.py export --format key-value` through the Python of `python_env\rtos*_env` and its variables set,
  Linux `bash -c ... fire-idf <export.sh> <SDK> <args>`, then `tools/idf.py` through the environment's Python), `Resolve(lookup, idfPy, args)` and
  `Flash(lookup, idfPy, port)` - an `EspIdfCommand` (`Command`, `Failure`, `Install`, `Mismatch`; without an SDK the flash fails with `Failure` before
  anything starts). Tests:
  `testing/espidf_tests.fire`.

## Settings, RecentList, FirstStart (`60_settings.fire`)

* `Settings.Open(path?)` - `DefaultPath()`: `FIRE_SPARK_SETTINGS`, else `settings.json` in the folder of the program (spark's folder). Dotted keys
  (`editor.fontSize` is `{"editor":{"fontSize":..}}`), `GetString`/`GetInt`/`GetFloat`/`GetBool`/`GetStrings` with a default (also for a member of
  another kind), `GetJson`/`SetJson` (a value of its own shape: the dock layout), `Set(key, value)` (string, int, float, bool, list of strings;
  undefined removes), `Remove`, `Has`, `Keys(key)`; `OnChanged(key)` only when the value changed (`""` after `Reload()`), `AutoSave` (default on),
  `Save()` (indented, through a temporary file), `LoadError`/`SaveError`, `IsDirty`. Read with comments and trailing commas allowed; unknown members and
  their order stay; a broken file gives empty settings and is kept as `settings.json.broken` when it is saved over. `Language` (`ui.language`),
  `ApplyLanguage()` (I18n.Use, the system's culture without a setting).
* `RecentList(settings, key, max)` - `Items()` (the newest first), `Add`, `Remove`, `Prune()` (paths that are gone), `Clear()`; spark uses
  `recent.files` and `recent.solutions`.
* `FirstStart(settings, version, program?)` - `ShouldRun` (no stamp yet, or `Setup.ProgramStamp.Changed`: another version, modification or creation
  time of the program file - an update), `HadStamp`, `Stamp`, `Git` (`Setup.Tools.Find("git")`, once; undefined: offer `Setup.Tools.InstallPlan`),
  `Done()` (the stamp goes to `setup.stamp`).

## JsonText (`65_jsontext.fire`)

A project or solution file changed in place: `new JsonText(text)`, `Member(name)` (the value as JSON text), `SetMember(name, json)` (replaced where
it is; a new member after the last one, with the indentation of its line), `AppendTo(name, json)` (an element after the last one of an array,
the array made when missing), `ReplaceInArray(name, old, new)` (strings of an array), `ReplaceInObjects(name, key, old, new)` (a member of the
objects of an array: the references of a project), `RemoveMember(name)` (with its comma; a line that held only it goes too, the comments of the
others stay - spark's project properties); `Text` is the result. Comments (`//`, `/* */`), trailing commas, the order, spaces and line breaks
stay; a comment behind the last member stays on its line (the comma goes before it). spark writes `startup`, `references`, `entry` and the
`projects` of a solution this way.

## TextFormat (`46_format.fire`)

Markdown formatting as pure text operations, for any text field: every operation takes `(text, selectionStart, selectionEnd)` (UTF-16 offsets) and gives a
`FormatResult` - **one** replacement (`Start`, `Removed`, `Inserted`) and the new selection (`SelStart`, `SelEnd`); `Changed` is false when nothing is to be
done, `Apply(text)` gives the new text. Line ends (`\r\n`) are kept. The operations: `Bold`, `Italic`, `Strike`, `Code` (toggle on the selection or the
word at the caret; a partial toggle splits a span; `*`, `_`, `~~` and backticks are recognized the CommonMark way), `Heading(t, s, e, level)`
(0 = paragraph), `Bullets`, `Numbers`, `Tasks`, `Quote` (toggle per line), `Indent`, `Outdent` (nested lists by the marker width, a tab when the file uses
tabs; numbers renumbered), `Enter` (continues a list or quote; an empty marker ends it), `CodeBlock`, `Link`, `Rule`. `InList(t, s, e)` says whether Tab is
for the list; `State(t, s, e)` gives a `FormatState` (`Bold`, `Italic`, `Strike`, `Code`, `Link`, `Quote`, `Heading` 0-6, `List` 0-3, `InCodeBlock`) for the
pressed look of the tools. Fenced code blocks are left alone. Tests: `FormatTests` (19); the editor side is `tools/spark/ext/markdown/format.fire`
(`FormatBar` on an `IFormatTarget`, tests `MarkdownFormatTests`).

## Tools (`00_core.fire`)

`Tools.Forge()` (`FIRE_FORGE`, next to the running program, PATH) and `Tools.Vm(forge?)` (`FIRE_VM`, next to forge, the program itself when it is
`fire`, PATH). A native program outside the distribution folder (a native test) needs `FIRE_FORGE`. `JsonWriter` (compact JSON, `Value` writes a
parsed value back), `J` (reading what `Json.Parse` gives without checks at each step), `Clock`/`FakeClock`.

## Tests

| File | What |
|---|---|
| `core_tests.fire` | JsonWriter, the dispatcher (also the faults of a Pump and of a posted action), the tools are found |
| `jsontext_tests.fire` | JsonText: members and array elements with comments, trailing commas, on one line and on many |
| `serve_tests.fire` | the real `forge serve`: initialize, every request of F1, edits, pushed diagnostics, errors of the server, handlers through Pump in order, checkProject of a solution with an open document, a killed server is restarted and has the documents again |
| `fake_serve_tests.fire` | a fake server (`testing/fake/fake_serve.fire.txt`, rules per test, compiled by forge, run by fire; it logs what the client sent): exit code 70 and the restart with the documents, giving up after `MaxRestarts`, cancel and timeout, a slow answer after a later one, a handler that throws (OnFault with its trace), resync, a line that is no JSON, pushes of a closed document; the background check with a fake clock (debounce, latest wins, cancel of an outdated analysis, the project check) |
| `plan_tests.fire` | templates (list, new, an unknown one), the plan of a solution with a library (projects, files, references, build order, libraries), the plan as the context of serve, a refresh when a file comes |
| `run_tests.fire` | a hello program in the VM (lines, exit code, arguments), input and Stop, a program that does not build, an unhandled exception, the startup project of a solution, a native build (program, report, errors, cancel), `forge test` with a filter and the places of the tests, `ProcessStats` (from `/proc` and from the natives), the readers |
| `packages_tests.fire` | PackageSources: the states against a store of the test (new, same, changed, version, unknown; a program is no package), Mark, the hash of a folder is the mark forge made for each of the 62 standard packages of `Source/` next to forge, ember next to forge |
| `settings_tests.fire` | the round trip, a broken file, the recent list, the first start |
| `notes_tests.fire`, `overview_tests.fire`, `samples_tests.fire` | the notes folder and the todo list (the four marks, writing back only a line, line endings, a stale line is refused), the overview parser (containers, sketches, lines, problems, the rules that keep a canvas invisible elsewhere) and the line-wise changes (move, size, insert, remove, own text), the sample catalog (categories, order, copy, a folder that is not empty) |
| `debug_tests.fire` | the framing (CRC, frames, a garbled one); a fake agent in the test's own process (a TCP connection that plays the program: a wrong token, hello, the breakpoints by file, continue, stopped, scopes, expand, trace, set refused, a request nobody answers, a plugin's sources, the connection that breaks); the real VM over tcp and framed over stdio and a native debug build: breakpoint, the hashes of hello, scopes, call stack, globals, step over/out/into, continue, the end; pause and Stop, a program that does not build; break on a caught throw (VM and native) |

## Notes, overview and samples (`44_notes.fire`, `46_overview.fire`, `47_overview_source.fire`, `48_samples.fire`)

Without a window, tested without one (`testing/notes_tests.fire`, `overview_tests.fire`, `samples_tests.fire`; the explorer's notes row in `explorer_tests.fire`) - the formats are
described in [notes](../tools/notes.md):

* `ProjectNotes` finds the folder `notes/` of a project or a solution (next to the `.fireproj`/`.firesln`, or the `"notes"` setting) and the files in it (`todo.md`,
  `overview.xmd`). `TodoList.Parse/Load/Save` read and write the task list of `todo.md`; its changes go **by line and text**: `ItemAt(line)`, `SetStateAt(line, text, state)`,
  `SetTextAt(line, oldText, text)`, `RemoveAt(line, text)` (with the lines indented below it) and `Add(text, group, state)` check that the line still holds the task (the file may have changed meanwhile) and change
  only that line; the line endings of the file stay as they are, even mixed ones. `TodoState` has the four marks `[ ] [/] [#] [x]`.
* `OverviewParser.Parse(markdown)` reads a canvas into an `OverviewDocument`: the text of the overview, `OvContainer`s (text, nested elements, `src`), `OvSketch`es with `OvShape`s
  (`rect`, `ellipse`, `path`, `text`), `OvLine`s between containers and the `Problems` (each with its line) - everything that is not a definition stays Markdown.
  `OvAttributes` reads and `OvNumber` writes the numbers of the attributes (at most two decimals).
* `OverviewSource` changes **lines**: `SetAttributes` (a moved or resized container, only its line), `Insert` and `AddShape` (a new container, sketch, shape or line at the end of a
  container or of the overview), `Remove`/`RemoveShape` (a container or shape with what belongs to it), `MoveShape`, `ResizeShape`, `ReplaceOwnText`, `UniqueName`; the result of
  a change is an `OvChange` (first line, count, new lines) that `Apply` carries out. The canvas of the Markdown editor of spark (`tools/spark/ext/markdown/canvas.fire`) is built on these.
* `SampleCatalog` finds the samples of fire (`FIRE_SAMPLES`, `Samples/` next to forge, `samples/` of a checkout), reads their `sample.json`
  (`title`, `description`, `open`, `order`), sorts them by `order` and title, and `CopyTo(sample, folder)` copies one without `sample.json` (a folder that is not empty is refused,
  `ProposeTarget` proposes `~/spark/samples/<Name>`).

## Open points

* The debug client is there (F2, above); the uart transport of an ESP32 is not (`DebugFraming` has the frames, a serial port is missing in fire's
  packages here); ember and the MCP tools are F5; `Job` is their base.
* The messages of the clients (`LastError`, `Failure`) are English and meant for a log; the frame shows its own texts (i18n) by `ErrorCode`/`State`.

## The explorer's logic (`42_explorer.fire`)

`SolutionFiles` (`42_besides.fire`, `testing/besides_tests.fire`) reads what lies beside the projects of a solution: `Open` says which folders are open, `Toward(path)` reads the way to a file, `Search(text)`
that to the matches of the filter, `Load(row, folder)` a folder that opens (`ExplorerRow.Lazy`); `Watched()`/`Skipped()` are what `PlanClient.WatchBeside` watches. `SolutionPlan.Beside` is what forge says about these files.

Without a window, tested without one (`testing/explorer_tests.fire`): `ExplorerModel.Build(plan, showExcluded, solutionText, referencesText, buildOutputText, designerText, includedText, beside)` makes the rows of the
Solution Explorer (`ExplorerRow`: kind, text, value, symbol name, pale (what the action `ignore` of an entry, a pattern or a folder leaves out), heavy, state/reason of a folder; folders before files; the files of the plan plus those on the
disk in the folders that are not excluded; no project or solution files); `ExplorerIcons`; `ProjectFolderLists` (reads `excludedDirectories`,
`syncGitignore`); `FolderEditor` (`Exclude` (`"dir/": "ignore"` in `buildActions`), `RemoveExclusion`, `PrepareBuildOutput` (the folder `out/natives-debug/<sub>` and the `.gitignore` lines of the build folders) - the project file by `JsonText`, `RemoveFromArray`, and the `.gitignore`);
`ExplorerMenus.For(ExplorerContext)` (the entries of a context menu as `MenuEntry`: id, symbol, shortcut, enabled, checked, submenu); `WatchPlan.Of(plan, file)` (what
`PlanClient` watches: the trees - the folder of the solution, a project folder outside it - and the skip list for `IO.FileWatcher.Skip`: the folders the plan excludes or does
not know, `bin`, `obj`, `.git`, `node_modules`). `PlanClient.Watched` says how many watchers run (one per tree). `PlanFolder.Entry` and `PlanProject.SyncGitignore` are what forge
says in the plan (`entry` of a folder, `syncGitignore` of the project - docs/spec/PLAN_JSON.md): `FolderEditor.Exclude/RemoveExclusion` take the project's plan as an optional last argument and
read `syncGitignore` from it, the explorer's menu context (`ExplorerContext.ExcludedExactly`, `Action`, `Actions`) comes from the entry instead of reading the project file again (an older forge
that does not say it: the file is read, `HasEntry`/`SyncGitignoreKnown` false). `ExplorerMenus.Allows(context, id)`: whether the entry is there and enabled (F2/Del use it).

### Build actions (`42_actions.fire`)

`PlanProject.Items` (`PlanItem`: path, action, by, entry, always, includedBy) and `PlanFolder.Action/By/ActionEntry` are what forge decided. `BuildActions` is what spark does with it, tested in
`testing/actions_tests.fire`: `Of(project, path, isFolder)` (an `ActionState`: the action, where it comes from, whether an entry of its own says so, whether it can be changed), `Takes(plan, path, action)` (by
the file type), `Set(plan, paths, action, always)` (writes or removes entries; `""`: like the folder), `Follow(plan, from, to, copied)` and `Forget(plan, path)` (the entries go with the files), `Orphans(project)` and
`Settle(project, key, to)` (an entry that names nothing: deleted, or given to another file). The file is changed in place by `JsonText`: `KeysOf`, `ValueIn`, `LineIn`, `SetIn` (sorted in), `RemoveIn`, `RenameIn` work on an object that is a member of
the top one. The app's side is `ExplorerActions` (`tools/spark/app/Actions.fire`).
