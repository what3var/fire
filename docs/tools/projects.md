# Projects and solutions

A **project** (`name.fireproj`) says which files make up a program or a library, which libraries and packages it uses and which build settings apply to it. A **solution**
(`name.firesln`) holds several projects, says which one runs and can give settings to all of them. Both are optional: a single file without any project still works exactly as
before, in the editor and on the command line - and next to a loaded solution (see "The active document").

Both files are JSON (like `package.json` and `fire.native.json`), read by forge (`native/forge/project`: the model in `projectmodel.c`, the files of a project in `projectfiles.c`, the plan in `plan.c`) and used by the
compiler (`forge run|build x.fireproj`), by the editor (spark, which asks forge for the plan: `forge plan --json`, [PLAN_JSON](../spec/PLAN_JSON.md)) and by the tests.
The names in round brackets below (`FireSolution`, `ProjectFolderMap`, `FileBuildActions`, ...) are the parts of that code in forge; its comments name them.

## The files

```json
// App/App.fireproj
{
  "name": "App",
  "type": "exe",                               // "exe" (default) or "library"
  "files": ["helper.fire", "src/**/*.fire"],   // optional: paths and patterns, in this order; default: every fire file below this folder
  "entry": "main.fire",                      // optional: runs last (default: the last file)
  "references": [
    { "project": "../Core/Core.fireproj" },    // a library of the solution
    { "package": "fire-http", "version": "1.0" }   // an installed package (ember)
  ],
  "settings": { "floatWidth": 32, "mode": "release", "defines": ["PRJ"], "engine": "native", "target": "esp32" },
  "buildActions": { "data/": "asset", "old/": "ignore" },   // optional: what builds do with files and folders, where it differs (see "Build actions")
  "publish": { "enabled": true, "targets": ["dist/App"] }        // optional: see "Publish"
}
```

```json
// All.firesln
{ "name": "All", "projects": ["Core/Core.fireproj", "App/App.fireproj"], "startup": "App", "settings": { "author": "me" } }
```

The solution format is read and written by forge (`FireSolution` in `native/forge/project/projectmodel.c`): `format`, `name`, `projects` (the project files relative to the solution file, in
the order they are shown), `folders` (empty folders of the solution), `startup`, `settings`, `buildActions` ([files beside the projects](#files-beside-the-projects-of-a-solution)) and `notes`; what is empty is not written. **`startup`** is the name of the **start
project** - what Start in spark, `forge run All.firesln` and `forge build All.firesln` take. It is optional: a solution without it (also every file written before spark could choose
it) starts its first program, and a name that is no project of the solution any more does the same; spark writes it when the start project is chosen (*Set as Startup
Project* of a project) and takes it out when that project is removed from the solution. The name is matched without regard to case.

**Files.** `files` are paths and patterns relative to the project file (`*` any characters but `/`, `**` any folders, `?`, `{a,b}`); a pattern matches in name order, a path
keeps its place. Without `files` the project takes every fire file (`*.fire`, `*.script`, `*.fi`, `*.fic`) every UI markup file (`*.fxml`) and every schematic of a circuit (`*.biscuit`, [Circuits](../circuits/README.md)) below its folder - except `bin`, `obj`, `out`, `pub`, hidden
folders, `native/` (C and C++) and `automation/` (scripts and the pages of [the simulation](spark.md#the-simulation), see [Build actions](#build-actions)), the folder `templates/` (what the project offers as templates), the folder `testing/` (its tests: only `forge test` and the Test Explorer of spark compile them, see [Testing: forge test](testing.md)) and the
folders of *other* projects. A program runs its files one after the other as one program (top-level code in the order of the files), so the **entry file is put
last**: what the other files declare is known by then.

**The code of a project is included on its own** - for the build and for the editor (colours of classes, completion, tooltips, "go to definition", the errors that are underlined). No
`#include` is needed to use what another file of the project declares. A **markup file** (`.fxml`, [UI markup (.fxml)](../ui/markup.md)) or a **schematic** (`.biscuit`, [Circuits](../circuits/README.md)) of the project counts as the script that is generated from it
(markup files come first, so that their classes are there before the scripts use them). An `#include` of a file that is part of the project adds nothing (it is there anyway), so nothing
is declared twice. Files that are not code - pictures, data, C++ sources - are the **content** of the project: they live in its folder (shown by the editor, not compiled), see below.

**Content.** Everything else in the project folder is content: resources, the C++ of the natives, notes (the folder `notes/` holds the todo list and the overview of the project, [Notes: todo lists and project overviews](notes.md); `"notes"` in the project or solution file puts it elsewhere). `new Resource("images/logo.png")` takes a file of the folder into the program when
it is compiled ([Resources: files inside the program](../stdlib/resources.md): the path is relative to the file that writes it); spark copies a file in with *Add > Import existing...* of a folder.

**Natives.** A project with `"native": {}` has C++ natives in its folder `native/` ([Writing the natives of a package (C or C++) and connecting them to the prelude](../packages/natives.md)): every `inline Value name(Value a, ...)` in a file there is the fire function
`__name`; with `"native": { "language": "c" }` they are C (C99, the recommended choice - the template *Native Library (C)*), and every `static inline Value name(Value a, ...)` is one (a last parameter `OwnList* list` says that the function allocates its result and returns it). A library project wraps them in classes; programs that reference the library use
them (in the virtual machine a shared library is built from the C++ for the machine; a native build compiles the C++ with the program), and the package that is packed carries the C++.
`native` can also name `sources` (files and patterns, default: every file with the [build action](#build-actions) `native`, that is the C and C++ files in `native/`; the folder `native/out` is [build output](#which-folders-are-read) and is never taken by a pattern), `platformSources`, `platforms`, `linkLibraries`, `exceptions`, `reset` and `functions` (to say more about a function,
like `returnsReference`) - the same as in a package. An entry of `sources`/`platformSources` can have a **build order**, `{ "file": "native/x.h", "order": -10 }` (for a pattern: each of its files):
the sources are put into one file sorted by it (smaller first; without one 0, equal ones in list order, the platform sources first), and a source that `#include`s a later source of the project
is an error with file and line ([Writing the natives of a package (C or C++) and connecting them to the prelude](../packages/natives.md), "Build order"). `"discover": false` takes only the named `functions` (no search for `inline Value` functions in the files). `"standard": true` (top
level of the project) is for the standard libraries of `Source/Packages.firesln` ([Packages and ember](../packages/README.md)): their import names are those of the compiler. `"serializable": false` (top level
of a library) excludes all classes of the library from JSON, like `[NotSerializable]` on each ([JSON](../stdlib/json.md); the package carries it in `package.json`, the standard library `ui` has it).
`"generators"` (top level of a library) declares the source generators and resource converters of its classes - forge runs them for the projects that use the
library (a project without `files` then also takes the files of their patterns, `**/*.fsm`) - and `"spark"` what the library adds to the editor
([Generators in a package](../packages/generators.md)); both go into the package.

**Tag.** `"tag": "installer"` (top level) says what a project is for: free text, compared without regard to case. *Publish* knows two, `installer` and `uninstaller` ([Tags](#tags-uninstaller-and-installer)).

**Settings** (all optional): `subsystem` (`console`/`gui`), `mode` (`debug`/`release`/`performance`), `floatWidth` (32/64), `arrayWidth` (`"native"`/32/64, default `native`: the length of an array has the bits of `int`; 32 or 64 allow longer arrays where `int` is narrow - it goes before `#arraywidth` in the source, `--array-width` before both: [long arrays](../language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int)), `intWidth` (16/32/64, default 64; the width of `word` is not a setting of the project - it is the target's, `wordWidth` of a target in `fire.native.json`, SPEC 8.10a), `name`, `codename`, `description`, `author`, `license`
(a library that is packed), `comments`, `icon`, `version`, `fileVersion` (the assembly information), `defaultNamespace` (the namespace of new code files: [The default namespace](#the-default-namespace)), `versionAutoIncrement` (`build` or `patch`: publish and pack raise that number of `version` - [The version](#the-version)), `defines` (symbols for `#if`), `noWarn` (the codes of the warnings that are switched off: [Switching warnings off](warnings.md)), `engine` (`vm`/`native`), `target`, `toolchain`, `linkage` (`source`, the default, `static`: every library and package of a native build becomes a static library in the user-wide cache and is built only once, or `shared` on Linux, macOS and Windows (MinGW): the same as shared libraries (DLLs) next to the program - such a program can load fire plugins -, or `plugin`: the project's own classes become a fire plugin that a program with `shared` loads with `Library.Load` (`<output>.so`/`.dll` and `<output>.fireplugin` for the VM; `--host <program>` names the program it is built for) - docs/spec/NATIVE_BACKEND.md "Getrennte Übersetzung" and "Plugins"; `--linkage` on the command line wins), `stripping` (how much a native build leaves out of what the program does not reach: `0`-`3` or `none`, `protected`, `methods`, `all` - the default 3, a debug build too (`none` is the full build); with `linkage` `static` the libraries are stripped for the program at its level, with `shared`/`plugin` they keep their whole interface; a number or a name, docs/spec/NATIVE_BACKEND.md "Größe des Programms"; `--stripping` and `--keep-all` on the command line win, the project wins over `fire.native.json`), `optimize` (`speed` or `size`: the direction of a native build - the flags of the C compiler and what the runtime embeds; default the target's, size for the Open Watcom targets; `--optimize` on the command line wins, the project wins over `fire.native.json`), `globalJobs` (when the main program runs the `fire global` jobs and lets in the sections of its threads by itself: `safepoints`, the default, `sleep` or `sync` - docs/spec/THREADING_DESIGN.md section 7, the same in the VM and a native build; `--global-jobs` on the command line wins, the project wins over `#globaljobs`/`#nosync` in the source and over `"globalJobs"` in `fire.native.json`), `stackGuard` (`auto`, the default, `on` or `off`: whether a native build checks the stack at the entry of every function - with it a stack that runs out is the catchable `StackOverflowException`, without it a crash ("Fatal error: Stack overflow ...", exit code 70) and the calls are about 12 % faster; `auto` is off in `performance`, on in `debug` and `release`; `--stack-guard` on the command line wins; the VM always counts its frames - docs/spec/NATIVE_BACKEND.md "Der Stack-Wächter"; in spark *Project > Properties*, page *Native & Toolchain*: *auto* takes the setting out of the file), `memoryReserve` (a number of bytes or a text like `"4 KB"`, `"1 MB"`; `0`: none: the memory a native program holds back so that running out of memory is the catchable `OutOfMemoryException`; without it the target's: 1 MB on a PC, 4 KB for `dos32` and `esp32`, 1 KB for `dos16` and `esp8266`, none elsewhere; `--memory-reserve` on the command line wins; the VM always has 1 MB - [Memory and stack](../language/14-exceptions.md#running-out-of-memory-or-stack)), `output`, `arguments` (what a run of the program gets as
`Environment.Args`, e.g. `["input.txt", "--verbose"]`; `forge run app.fireproj -- a b` replaces them), `windowClass` (`shared`, the default, or
`instance`: the class of the program's windows - `Window.DefaultClass` - is the program's name, or the name and two random numbers so that the windows of
two running instances are not grouped; with `instance` the desktop of Linux no longer matches the windows to the desktop entry and its icon - the
program sets its icon itself; [windows](../ui/windows.md#the-class-and-the-handle-of-a-window); in spark *Project Properties > Run*, [spark](spark.md)), `markupBinding` (`lax` or `strict`: what a converter of a class does with a text of a markup attribute that it cannot read - [Converters](../ui/markup.md#converters-lax-and-strict); not set: the type checking of the project, `strict` where `typeChecking` is `strict` (or `--types strict` is given), else `lax`; a `Binding="lax|strict"` on the root of a markup file wins for that file), `typeChecking` (`lax`/`strict`, [types](../language/02-types.md#the-type-checker-lax-and-strict); `--types` wins), `defaultDevice` (the default device of the project in spark - `Device.Default` of the programs spark runs -, written by spark's *Devices > Set as Default for this Project*; forge does not use it, [spark](spark.md#devices-spark-in-fire)), `port` and `baud` (the serial port of a board and the baud rate of its
console: Run and Debug on an ESP32 in spark, see [Natives Backend (AOT): fire -> C](../spec/NATIVE_BACKEND.md); default: the only USB serial port, 115200; in spark: *Project Properties > Native & Toolchain*,
*Serial port of the board* and *Baud rate of its console*, empty writes no key). In spark the interface and baud box of the *Remote* strip (shown for a remote target) win over them; they are only the default while nothing was chosen there ([spark, "Debugging on a remote target"](spark.md)). Paths are relative to the
file that holds them.

### The default namespace

**`"defaultNamespace"`** is the namespace that a new code file of the project gets (`namespace Name { ... }` around its class: the templates *Fire Class*, *Test Class*, *FXML Window*, *FXML View*
of [templates](templates.md), `forge new`, *New File* in spark). **Not set**, it is the **name of the project** made into a namespace name:

| The name of the project | The namespace |
| --- | --- |
| `Shop` | `Shop` |
| `Shop.Core` | `Shop.Core` (the dots stay: nested namespaces) |
| `my-shop v2` | `my_shop_v2` (a character that is no letter, digit or `_` becomes `_`) |
| `3d demo` | `_3d_demo` (a part that starts with a digit gets a `_` in front; so does a part that is a keyword, `class` -> `_class`) |
| `a..b`, `.a` | `a.b`, `a` (empty parts go) |

A value that is set is used as it is written (trimmed) and must be a namespace name - names of letters, digits and `_` that are not keywords, joined by dots - or the project has a problem
(`settings.defaultNamespace '...' is not a namespace`). Only the project's own value counts (a solution does not give one to its projects). A file outside of a project, and a script, get no namespace.
The rule is one function of forge (`pjDefaultNamespace`): `forge new` uses it, and `forge plan --json` writes its result as `defaultNamespace` of every project (not of a standard library), which spark takes
- spark does not repeat the rule. In spark: *Project > Project Properties...*, page *General*, the field shows *(project name)* while it is empty.

### The version

`settings.version` is `major.minor.patch` or `major.minor.patch.build`. A package takes the first three (`Name-1.2.3.fpk`, the version ember compares), the version
information of a program for Windows (`FILEVERSION`/`PRODUCTVERSION`, the `.rc` of a native build) all four - a shorter version gets zeros for the missing numbers (`1.2.3` is
`1.2.3.0` there; `fileVersion`, when it is set, for the file version). The standard packages are all `1.0.0`; what tells an installed one from a newer one is the content of its sources
(`forge install-standard`, [forge](forge.md)), not the number.

**`"versionAutoIncrement"`** raises a number of the version by itself:

| Value | Raises | Example |
| --- | --- | --- |
| `"build"` | the fourth number (a missing one becomes 1); the package version stays | `1.2.3` -> `1.2.3.1` -> `1.2.3.2` |
| `"patch"` | the third number (a fourth goes back to 0); the package gets a new version | `1.2.3` -> `1.2.4`, `1.2.3.5` -> `1.2.4.0` |

- **When:** when forge **publishes** the project (`forge publish`, *Publish* in spark) and builds something - a publish that is up to date takes no number - and when it
  **packs** a library (`forge build lib.fireproj`) or **installs** it (`forge install lib.fireproj`, spark's *Install Library*: the number is written once the package is
  in the store - a failed install takes none; a package file installed with `forge install x.fpk` raises nothing). Not on `build`/`run`/`test` of a program, not on a debug run: those happen many times a day and would change the
  project file with every one.
- **Where the number lives:** in the project file. forge writes the new version into the project's own `settings.version` **in place** (comments, order, spaces and
  line ends stay) once the build has succeeded; a failed build takes no number. The project needs its own `settings.version` (an error says so); the setting itself may
  come from the solution.
- **Why in the project file:** the version of a published program or package is then part of the committed source - the release commit carries it, and a build of that
  commit gives the same number. A counter in `obj/` would be lost with *Clean* and differ between machines; a number from the date or from git would not be what the
  project says. The price is a change of the project file per release (not per build), which is what a release changes anyway.
- **In spark:** *Project > Project Properties...*, page *General*, under the version: *none* (the setting is taken out of the file), *build* or *patch*.

```json
"settings": { "version": "1.4.0.17", "versionAutoIncrement": "build" }
```

### Precedence

**Project, then solution, then the tags in the source (`#debug`, `#name "..."`, `#floatwidth 32`, `#noconsole`, ...), then the built-in defaults.** What a project says is not
overridden by a tag in one of its files; the symbols (`defines`) and the warnings that are switched off (`noWarn`, `#nowarn`) of all levels are added up. Options of the command line (`-m`, `-f`, `--engine`, `-t`, `-D`, `-o`) go before all of
it, and the mode chosen in the editor's toolbar is a setting of the run (you need Debug to debug) and goes before the project's mode. *Project Properties* in spark
writes into the project; a single file says its settings in its tags.

**The compiler of a native build:** `--toolchain` on the command line, then the project's `toolchain` (the solution's), the toolchain of the target, `"toolchain"` in
`fire.native.json` - and only when none of them names one, the compiler chosen for this machine in spark's *Tools > Toolchain Settings* (the user's `toolchain.json`): the
**Build** one for Build, Run, Debug, Build Solution, `forge build` and `forge test`, the **Publish** one for Publish and `forge publish` (there `publish.toolchain` goes
before the project's). *Automatic* is TinyCC for Build and GCC for Publish when they are there, else the best compiler there. The build mode (Debug, Release,
Performance) does not choose the compiler.

## Build and run: the active document decides

The editor keeps asking *which project does the active document belong to?*

* the file is in a project of the loaded solution (or in a library that such a project references): **the project is built/run**, not the single file - all its files, with the
  unsaved text of the open documents, the project's settings, its libraries;
* a file that two projects hold counts for the startup project;
* a file that no project holds (opened next to the solution, like in Visual Studio) is compiled alone, as always;
* a solution-wide command (Build Solution, Clean Solution) works regardless of the active document.

**Start** (F5) is different: from every file that belongs to the solution - a file of any of its projects, a project file, the solution file, notes - it runs the **start
project** (`startup`, see above; without a solution the project itself), as in Visual Studio. Only a script that belongs to no project runs alone.

The status bar and the title say what will be built (`App (project)` or `file.fire (single file)`) and, when it is another project, what Start runs (`Start: Tool`).

### Build folders

Everything a build writes for a **project** goes into three folders, one sub-folder per target in each:

| Folder | What is in it |
|---|---|
| `out/debug/` | the program of a debug build (`-m debug`; what F5 starts in spark, with or without the debugger), its shared libraries, its [assets](#build-actions) |
| `out/<arch>/` | the same for every other mode: the **latest** build for that target (`App/out/linux-x64/App`), and the package of a library directly in `out/` |
| `out/natives-debug/`, `out/natives-<arch>/` | the natives of the project built for the virtual machine, the C a native build keeps with `--keep` (in `c/`), the ESP-IDF project spark makes for a board (`esp32/idf/`) |
| `obj/debug/`, `obj/<arch>/` | object files and finished programs, a sub-folder per kind of build |
| `pub/<arch>/` | [Publish](#publish), next to the solution (without one: in the project folder) |

`<arch>` is target and processor: `linux-x64`, `windows-x64`, `windows-x86`, `macos-arm64`; the processor is that of the compiler. A board, `wasm` and a target of your own from
`fire.native.json` have their name alone (`esp32`). A program with the virtual machine is for this machine, so it has its folder. `debug`, `packages`, `generated` and names that start with
`natives` cannot be the name of a target. `-o` or the setting `output` name another place for the program and go before all this. Neither *Build virtual*, *Build* nor
*Build Solution* of a project asks where to put it. A **single file** (no project) that spark builds goes into the
same folders beside the file: `out/debug/<name>` or `out/<arch>/<name>` (`forge build x.fire --project-folders` does the same; without the option and `-o` forge writes `out.exe` into the current folder, as always).
It has no `obj/`: its objects are in the user's cache. F5 of a single file still runs it from the temporary folder.

**Changing between kinds of build compiles nothing twice.** `out/<arch>/` holds one program, but `obj/<arch>/` keeps `release/`, `performance/`, `quick/` and `vm/` apart (`obj/debug/`: `native/` and `vm/`),
each with the objects of its last build and what [Publish](#publish) knows about it. An object nothing needs any more goes with the next build of that kind, so the folder does not grow.

**Clean** (spark: *Run > Clean*, *Clean Solution*, the context menus) removes `out/` and `obj/` of each project, all kinds of build at once, and what an older fire built in `bin/` and `native/out/`.
It leaves `pub/`, the place an `output` setting names elsewhere, and a build folder that holds a fire source, a test or a project or solution file (it says so). A build folder that is a link
loses the link, not its target. The settings of a board made with `menuconfig` are yours, not a result: *Clean* saves them as `native/<target>/sdkconfig`, and
from then on spark puts that file into the project of the board before each build and takes over what `menuconfig` changes. Add it to git; you can also put one there yourself.

**No sources in these folders.** `out/`, `obj/` and `pub/` at the top of a project are never read. A project that had sources of its own in a folder `out/` or `pub/` gets a note in every build
and in spark: `'out/tools/x.fire' is not compiled: the folder 'out' is for what forge builds, never for sources (rename the folder).`

**From an older fire:** nothing is moved. `bin/<target>-<mode>/`, `obj/native/`, `native/out/` and `publish/` are not used any more. *Clean* takes the first three, after it has saved an `sdkconfig` from there;
`publish/` stays, it may have been handed out.

*Build Solution* builds the projects natively in the order of their references (a library before whoever references it, otherwise the order of the solution
file); a library is compiled for the target (its code goes into the programs that import it), a project whose library failed is skipped.

### Which folders are read

Every folder below the project file belongs to the project, without an entry. What is done with the files in it says its [build action](#build-actions); a folder that is left out is
`"old/": "ignore"` there. These folders are **never** read (`PjFolderMap`, `native/forge/project/projectfiles.c`): `bin`, `obj`, `out`, `pub` and `native/out` (build output), `.git`, `.vs`,
`node_modules`, a name that starts with a dot, the folders of other projects, and what a `.gitignore` ignores (only with *Sync .gitignore*, below). They are not entered at all (a `node_modules`
with 100 000 files costs nothing), and spark's file watcher passes over them.

**The two lists of before** are read on: `excludedDirectories` (paths relative to the project file, or patterns: `gen`, `**/generated`) leaves folders out like `"gen/": "ignore"`, but
stricter - nothing in them counts, also not a file with an entry of its own. `includedDirectories` has no effect any more. spark writes neither: *Exclude from Project* writes `"gen/": "ignore"`.

**Build output.** `out/`, `pub/` and `native/out` (where an older fire kept the project of a board) are excluded by themselves (reason `BuildOutput` in `forge plan --json`; no entry
takes that back): they are not entered, and a pattern of `native.sources` / `native.platformSources` (also the default `native/**`) never takes a file from them. A C file that is named there by its
exact path (`"native/out/x.c"`) is still taken, as that is said explicitly. Another folder for generated files is `ignore`. spark shows `out/` pale with "Build output" behind its name even when excluded folders are
hidden, and writes `/out/`, `/obj/` and `/pub/` into the `.gitignore` with the first build of a project in a git repository (with *Sync .gitignore* on, and only lines that are missing; the comment is
`# spark: build output of <project>`; *Remove Exclusion* does not touch it).

forge only *reads* the project file and the `.gitignore`; changing them (*Build Action*, *Exclude from Project*, *Remove Exclusion*, the `.gitignore` lines) is [spark's](spark.md#build-actions-in-the-explorer). `exclude` (patterns of files that are not compiled) is read on too; new files say it with `ignore`.

**Sync .gitignore** (`"syncGitignore": false` turns it off; on by default - *Project Properties > Folders* in spark): excluding a folder in spark also writes it into
the `.gitignore` nearest to the project - the project folder's, else the first one on the way up to the top of the repository; with none there a new one at the top of the
repository (without a repository: in the project folder). The line is the folder relative to that file with `/` at both ends (`/App/assets/raw/`), with the comment
`# spark: excluded from App.fireproj` above it. A line that says the same already is not added again. *Remove Exclusion* (and any other build action) takes the line out again
- only a line with spark's comment above it; a line someone else wrote stays (spark says so, and the folder stays ignored). With sync on, folders that a `.gitignore` ignores
count as excluded (the `.gitignore` files from the top of the repository down to the project folder and those in its folders; `!` lines, `/` at the start or the end, `*`,
`**`, `?` and `[...]` as in git; not read: `.git/info/exclude` and git's global excludes). spark shows their reason ("ignored by .gitignore") and does not change them: that
is the `.gitignore`'s business.

### Build actions

Every file and every folder of a project has exactly **one build action**. It says what builds and Publish do with it:

| action | file types that can have it | what happens |
|---|---|---|
| `build` | fire sources, `.fxml`, `.biscuit`, `.fdata`, the files of the generators of the referenced libraries, `.rc`, `.res` | compiled; a `.rc` or `.res` goes into a program for Windows ([below](#win32-resources)) |
| `asset` | any | copied next to the program with its path, not compiled |
| `ignore` | any | neither compiled nor copied |
| `automation` | fire sources, `.fxml`, `.fdata`, the files of the generators, `.biscuit`, `.fsim` | belongs to the scripts and the simulation of the project, never to the program |
| `native` | `.c .cc .cpp .cxx .h .hh .hpp` | the natives of the project (when it has `"native"`) |

Mostly nothing has to be written: the action follows from the folder and the file type. `buildActions` in the project file names only what differs. The key is a file, a folder (with `/`
at the end) or a pattern, relative to the project file:

```json
"buildActions": {
  "data/": "asset",                                        // a folder with everything in it: copied next to the program (and into the publish folders)
  "data/cache/": "ignore",                                 // the deepest folder decides
  "**/*.ini": "asset",                                     // a pattern goes before folders; the last one that matches decides
  "settings.ini": { "action": "asset", "always": true },   // copied on every build, not only when it is newer than the copy
  "legacy/old.fire": "ignore",                             // a file's own entry goes before everything: a source that is not compiled
  "scripts/plugin.fire": "asset"                           // a source that is not compiled but shipped next to the program (to be loaded at run time)
}
```

The first line that fits decides:

| | rule | example |
|---|---|---|
| 1 | the entry of the file | `"docs/help.txt": "asset"` |
| 2 | the last pattern that matches | `"**/*.ini": "asset"` |
| 3 | the entry of the nearest folder above | `"data/": "asset"` |
| 4 | the fixed folders | `native/` is `native`, `automation/` is `automation`, `templates/` is `ignore` |
| 5 | everything else | `build` |

Then the file type counts: an action that cannot take it is `ignore` - a picture in `src/`, a `README.md` in `native/`. (`.rc` and `.res` are `build` in `native/` too. An entry of a single file with
`automation` or `native` that does not fit its type is an error of the project.) A folder with `ignore` is only entered for files in it that have an entry of their own. With `"files"` only the files named there are
sources, and `buildActions` alone decides about copies and Win32 resources. `testing/` is built, but only for the [tests](testing.md).

`forge plan --json` lists every file with its action and why it has it ([PLAN_JSON](../spec/PLAN_JSON.md), `items`). A build names the fire sources that lie in `native/` or `automation/` and are not compiled
there (`App: note: 'native/odd.fire' is not compiled: ...`) until an entry says what they are; `automation/` with a script in it is meant that way.

A copied file keeps its path below the project: `data/levels/one.txt` lands as `<program folder>/data/levels/one.txt` (the copy gets the time of the original).
*Build*, *Build Solution*, *Build virtual* and the native runs in spark and `forge build` copy them next to the program when they are newer (or of another size) than the copy there; the *asset* files of the libraries a
program references are copied with it (the program's own win when the paths are the same). The
action does not change resources: `new Resource("data/logo.png")` embeds the file whatever its action is - the code asks for it (a resource with *asset* is then
in the program and next to it), and Publish builds again when an embedded file changed. In spark the actions are chosen in the [explorer and the Properties panel](spark.md#build-actions-in-the-explorer); the
page *Build actions* of the project properties shows them as text (read in `native/forge/project/projectmodel.c`, applied in `projectfiles.c`).

#### Files beside the projects of a solution

A solution can have `buildActions` too, for the files in its folder that belong to none of its projects:

```json
// Shop.firesln
"buildActions": { "LICENSE": "asset", "docs/": "asset", "docs/draft.txt": "ignore" }
```

`asset` puts the file into the folder the programs of the solution [publish](#publish) to, with its path below the solution (`docs/manual.pdf` as `docs/manual.pdf`). When a program publishes another file of that name there, that
is an error that names it. Nothing beside the projects is compiled: `build` and `native` do nothing there, and an entry of a single file with one of them is reported in the plan. forge enters only the
folders that the entries name, and `automation/`: the folder of a solution may hold anything. In spark the [explorer](spark.md#the-solution-explorer-spark-in-fire) shows everything in it and chooses the actions,
as in a project; the page *Solution* of the project properties has the entries as text.

#### Migrating old project files

The names of before are read on, so an old project file builds as it is: `copy` is `asset`, `copyAlways` is `asset` with `"always": true`, `win32Resource` is `build`, `exclude` and
`excludedDirectories` are `ignore`. Without an entry something changes only for a few files: a `.rc` or `.res` is now linked into the program, fire sources in `automation/`, `native/`, `out/` and `pub/` are not compiled.

`forge migrate App.fireproj` (or a solution: all its projects) writes the names of today into the file, in place - comments and order stay. It compares what is compiled, copied, linked
and native by the rules of before and of now, and writes an entry where it would change (`"res/old.rc": "ignore"`). When it cannot keep the lists the same - a source in `out/`, say - it names
the files and does not write. `forge migrate App.fireproj --check` only shows what it would do (exit code 1 when there is something).

#### Win32 resources

The `.rc` and `.res` files of a project are built like its sources, without an entry. They give a program for Windows resources of its own: icons with fixed IDs (the icons of file
types, `program.exe,-101`), version info, string tables, a manifest. `"res/old.rc": "ignore"` leaves one out, and the log of the build names each one that is linked without an entry. Two are not linked
on their own: a `.rc` that another one of the project includes (`#include "strings.rc"`; names made by macros and `<...>` are not recognised - they need `ignore`), and an `app.res` next to an `app.rc`
(it would be every resource twice; an entry `build` of its own links it all the same). A native build for a Windows target (`-t windows`, MinGW, msvc, clang) compiles each
`.rc` with the resource compiler of the toolchain and links the result into the program; a `.res` is linked as it is:

| toolchain | a `.rc` | a `.res` |
|---|---|---|
| msvc | `rc.exe /nologo /I <folder of the .rc> /FO <build>/fire_res<n>_<name>.res`, the `.res` after `/link` | linked as it is (a copy in the build folder) |
| gcc (MinGW) | `windres` next to the C compiler with its prefix (`x86_64-w64-mingw32-windres`) to a COFF object | through `windres --input-format=res` to a COFF object |
| clang | `llvm-rc` next to clang (else `windres`) | linked as it is |

Files and icons a `.rc` names are found next to it (`/I`, `-I` of its folder). The resource compiler not found is an error of the build; the outputs lie in the
build folder (the program cache covers them: a changed `.rc` or `.res` builds the program again - the object cache of the units does not look at them). Only the
resources of the project that is the program are linked, not those of the libraries it references (a line in the log says so). Any other target (Linux, macOS, a board) leaves them out
with a line in the log (`Win32 resources (1): not for the target 'linux' - left out.`), no error; so do toolchains that cannot link them (tcc, Open Watcom,
`custom`).

**The icon and version info of the settings** (`icon`, `version`, `fileVersion`, `name`, `codename`, `description`, `author`, `comments` - or `#icon`,
`#version`, ... of a single file) go the same way: for every program for Windows forge writes them as `fire_project.rc` into the build folder - the icon as
group 1 (the icon of the program: Explorer shows the group with the lowest ID, the window class loads 1), a `VERSIONINFO` with the same values as before
(CompanyName from `author`, FileDescription from `description`, InternalName from `codename`, ProductName from `name`, FileVersion/ProductVersion, Comments) - and
compiles it with the same resource compiler, after the files of the project (`fire_project.res` after `/link` for msvc, `fire_project.o` for MinGW, a `.res`
for clang; `forge buildplan` shows the command). So a program cross-built on Linux with MinGW or clang has its icon and version info too. Strings are
escaped for the resource compiler (`\` as `\\`, `"` as `""`; UTF-8 with `#pragma code_page(65001)`, llvm-rc with `/C 65001`). The icons are not in the `.rc`:
forge writes them itself as `fire_project_icons.res` (the images as `RT_ICON` resources with the IDs 32001 and up - a resource compiler numbers the images of
each `.rc` from 1, so a `.rc` of the project with icons of its own would collide with an `ICON` statement - and their groups; rc.exe does not take such raw
icon resources from a `.rc`, error RC2169). link.exe and lld take the `.res` as it is, MinGW's windres turns it into COFF (`fire_project_icons.o`). The
generated files are part of the key of the program cache (a changed icon or version builds the program again).

**A program of the virtual machine** (`engine` `vm`) for Windows gets the icon and the version info as well: forge writes them into the copy of the VM that it packs, by itself and on any
system. Resources of the project's own (`.rc`, `.res`) and the icons of file types need a native build.

**What the project's own `.rc`/`.res` say wins.** forge looks at them before it compiles anything: a `.res` by its resource headers, a `.rc` lightly (not
preprocessed) - the word `VERSIONINFO`, and an `ICON` statement whose ID is `1` (the number, or a name that a `#define` in the `.rc` or in a file it
`#include`s with quotes, like `resource.h`, makes 1; comments and strings do not count). If they have version info, the generated `.rc` has none; if they
have an icon group 1, it has no icon (a line in the log for each); the other icons of the resources (`101`, `102`, ...) stay as they are.

**The icons of the file types** the project declares ([File types](#file-types), below) go into the same `fire_project_icons.res`: each type with an icon becomes
an icon group with the ID of the type (`iconId`, else 101 + its index in `fileTypes`) - what the registry names as `program.exe,-<ID>`. Of the type's icons
Windows takes the `.ico` (all its images), else the `.png`, wrapped as the one image of an icon group (an ICO may hold PNG images; 256 pixels and more are
written as 0 in the directory, as Windows expects). Their images follow those of the program's icon (RT_ICON 32001 and up). An ID that the project's own
resources give an `ICON` (by number or `#define`d name, as above) keeps theirs: the type's icon is left out, with a line in the log. Without a resource
compiler the icons of the file types are not written (`UpdateResource` after the link writes only the icon and the version info). spark itself works this
way: the `fileTypes` of `tools/spark/app/spark.fireproj` bring the icons of fire's file types (`spark.exe,-103` ... `-111`),
`Assets/filetypes/fileicons.rc` only the two icons no type has (`101`, `102`), `Assets/spark.ico` (the setting `icon`) the icon of the program.

Only when no resource compiler is there (msvc without `rc.exe`, MinGW without `windres`, clang without `llvm-rc`/`windres`, tcc, Open Watcom) the log says
`No resource compiler for '<toolchain>' ...` and the icon and version info are written into the program after the link with the resource API of Windows
(`UpdateResource`, `build/peres.c`) - on Windows only, as before, with the same rules for the program's own resources.

### Desktop entry and file types (Linux)

A program with a window (`"subsystem": "gui"`) built for a Linux target gets next to it what a Linux desktop needs to show it in its menus and to open
files with it (`<name>` is the file name of the program):

| file | what |
|---|---|
| `<name>.desktop` | the freedesktop desktop entry: `Type=Application`, `Name` (the setting `name`, else `<name>`), `Comment` (`description`), `Exec` and `TryExec` (the program), `Icon`, `Terminal=false`, `Categories`, `StartupWMClass=<name>`, `MimeType` (the declared file types) |
| `<name>.png`, `icons/hicolor/<w>x<h>/apps/<name>.png` | the icon of the setting `icon`: a `.png` as it is; of an `.ico` every image as a PNG (PNG images as they are, BMP images converted), the largest as `<name>.png` |
| `icons/hicolor/<w>x<h>/mimetypes/<type>.png` | the icon of each declared file type, named after its MIME type (`text/x-fire`: `text-x-fire.png`) |
| `<name>-mime.xml` | the shared-mime-info description of the declared file types: their name, their glob patterns (`*.fire`), `sub-class-of`, the icon |

**Exec, TryExec and Icon are absolute paths of where the program was built** (a desktop entry has no relative paths; `Exec` is quoted and escaped as the
specification says, `%f` behind it when there are file types). The output can be copied as it is to try it (`cp app.desktop ~/.local/share/applications/`).
Whatever installs the program elsewhere writes these three keys anew: `Exec`/`TryExec` the installed program, `Icon` the bare name `<name>` once the
`icons/hicolor` folder is copied into `~/.local/share/icons` (or `/usr/share/icons`), and the `-mime.xml` goes to `mime/packages/` followed by
`update-mime-database`. spark does exactly this for itself (*Tools > Options*, the assistant of the first start; [spark](spark.md)).
`StartupWMClass` is `<name>` because the window class (X11 `WM_CLASS`) and the `app_id` (Wayland) of fire's windows are the file name of the program: the
desktop matches a running window to its entry and shows the right icon. (Not with the setting `"windowClass": "instance"` or a `Window.WindowClass` the
program sets: then the windows have a class of their own.)

The file types come from the declaration `fileTypes` ([File types](#file-types)); a type with `openWithOnly` is only listed in `MimeType=` (not declared
in the `-mime.xml`, no icon, never made the program's default). Of a type's icons Linux takes the `.png`, else the images of the `.ico`.

**`desktopEntry`** (top level): `false` writes nothing; `{ "categories": [ "Development", "IDE" ] }` sets `Categories` (default `Utility`). Console
programs, single files (no project), other targets and dry runs write nothing.

### File types

**`fileTypes`** (top level of the project) declares the file types of the program - one list for every system:

```json
"fileTypes": [
  { "id": "script", "group": "code", "extensions": [ ".fire", ".script" ], "mimeType": "text/x-fire", "name": "fire script", "subClassOf": "text/plain",
    "icon": [ "Assets/filetypes/firescript.png", "Assets/filetypes/firescript.ico" ], "progId": "firescript.fire", "iconId": 104 },
  { "extension": ".md", "mimeType": "text/markdown", "openWithOnly": true }
]
```

| field | |
|---|---|
| `extension` / `extensions` | the extension(s) of the type (the dot may be left out) - required |
| `mimeType` | its MIME type - required |
| `name` | the description of the type (Linux: the comment of the MIME type) |
| `icon` | a `.png` or `.ico` relative to the project file, or a list of them: Linux takes the first `.png` (else the `.ico`), Windows the first `.ico` (else the `.png`) |
| `subClassOf` | the MIME type it is a kind of (`text/plain` lets text editors open it) |
| `openWithOnly` | a type the system already knows: the program is only offered for it ("Open with"), never made its program, the type is not declared anew |
| `id` | the key of the type for the program (default: the first extension without the dot); unique |
| `progId` | the ProgID on Windows (default `<project name>.<id>`; at most 39 characters, no blanks or slashes) |
| `iconId` | the ID of the type's icon group in the program on Windows, `program.exe,-<iconId>` (2 to 32767; default 101 + the index of the type, when it has an icon); unique |
| `group` | where the program shows the type (free text; spark: the caption in its choice of file types) |

forge uses the declaration three ways: for Linux it writes the desktop entry, the icons and the `-mime.xml` next to the program ([above](#desktop-entry-and-file-types-linux));
for Windows it writes the icons into the program ([Win32 resources](#win32-resources)); and **it puts the list into every program it builds from the project**
- the virtual machine (`forge run`, `forge test`, spark's *Run*), a packed file and a native build for any target alike - as a resource named
`fire:fileTypes` after those of the sources. The program reads it with `Setup.FileType.Declared()` (`#import "setup"`, [setup](../stdlib/setup.md)): a
`Setup.FileType` per type in the order of the file, with `Id`, `Extensions`, `MimeType`, `Name`, `ProgId`, `IconId` (0: no icon), `Group`, `SubClassOf`,
`OpenWithOnly` - the defaults filled in. A program that was not built from a project, or whose project declares none, gets an empty list. The resource is
text (UTF-8): the line `fire fileTypes 1`, then a line per type of tab-separated `name=value` fields (`id`, `extensions` blank-separated, `mimeType`, `name`,
`progId`, `iconId`, `group`, `subClassOf`, `openWithOnly`; `\\`, `\t`, `\n`, `\r` in a value) - `Setup.FileType.Parse(text)` reads it. Why a resource:
it is there wherever the program runs (also in the VM, where there is no `.exe` with icons and no `.desktop` next to it), needs no new part of the language
or the runtime (`Resource` is the existing table of embedded files), and is the same data on every system.

What the program does with the list is its own: forge registers nothing. The package [platform](../packages/platform.md) does (`FileTypes`, `FileTypeSet`); spark registers with it
the types the user chooses (*Tools > Options*, the assistant of the first start) - on Windows in `HKEY_CURRENT_USER\Software\Classes`: per type the ProgID `progId` with the text of the type,
`DefaultIcon` `spark.exe,-<iconId>`, `shell\open\command`, each extension's `OpenWithProgids` and - unless `openWithOnly`, and only where no other program has
it - its default; on Linux it installs what forge wrote next to it for the chosen MIME types. The keys of its choice are the `id`s, its groups the `group`s.
`forge projectplan` shows the types (`fileType <mime> <extensions> ...`, `fileTypeId <id> <progId> <iconId> <Windows icon> group=<group>`).

### Publish

`publish` makes a project something to hand out: *Publish* (spark: *Run > Publish*, *Publish Solution*, the *Run* tool strip; `forge
publish All.firesln`) builds every project that has it on and copies the result into folders of your choice.

```json
"publish": {
  "enabled": true,                             // Publish Solution takes only the projects that have it on (default: off; on with the tag installer or uninstaller)
  "targets": ["dist/App", "/srv/share/App"],   // absolute or relative to the solution file (no solution: the project file); default: pub/<arch> next to the solution
  "engine": "native",                          // vm or native; default: the project's engine, else native
  "mode": "release",                           // default: release
  "target": "linux",                           // the target of a native build; default: the project's, else this machine
  "toolchain": "gcc",                          // default: the project's, else the Publish compiler of this machine (spark: Tools > Toolchain Settings)
  "clean": false                               // empty each folder first (default: off)
}
```

* **Order and failures.** The projects go in the order of Build Solution: a library before whoever references it; a project whose
  library failed to publish is skipped.
* **One folder per target.** Without `targets` every program goes to `pub/<arch>/` next to the solution (`pub/linux-x64/`, also with `mode` `debug`), a **library** as its package
  (`Lib-1.2.0.fpk`, as *Pack* makes it) to `pub/packages/`; without a solution they are in the project's folder. So the programs of a solution lie together, as they are handed out. Two projects
  that bring a file of the same name with **different** content there are an error that names both; `targets` gives one of them a folder of its own (`"targets": ["pub/tool"]`).
* **The assets of the solution** ([files beside the projects](#files-beside-the-projects-of-a-solution)) go into the same folder, after the programs.
* **Only what is outdated is built.** The publish build goes to the usual place (`out/<arch>/`, or `output`); `obj/<arch>/<kind of build>/publish.json`
  remembers from which inputs: the text of every source of the project and its libraries (also unsaved text open in spark), the size and time of their other
  files (resources, natives), the settings, the engine, mode, target and toolchain, `fire.native.json` and the compiler itself. When all of that is the same and
  the program is untouched, it is not built again ("up to date" in the log). Clean removes the record with `obj/`. A `--quick` build in between is never published by mistake: it is another kind of build. A native build that does run still takes
  the program cache ([NATIVE_BACKEND](../spec/NATIVE_BACKEND.md)) when the C is the same. The *Copy* files are not part of the record - they are copied anyway.
  Installed packages are not part of it either: after updating a package, publish once with a Clean before.
* **What is copied** into every folder: the program; the files of the same name next to it (`App.wasm` and `App.js` of a browser build, `App.firehost`), not the
  statistics or the C sources; with linkage `shared` the shared libraries next to the program; the whole folder of a toolchain that only writes files (ESP-IDF);
  the *Copy* files of the project and its libraries. A file whose copy in the folder has the same size and is not older is left as it is (`copyAlways` files are
  always copied). A VM program carries the virtual machine and everything it imports, so it is the only file it needs.
* **Other files in a folder stay.** Publish never deletes what it did not write - unless `clean` is on: then the folder is emptied first (once per run, and only when
  every project that publishes into it is part of the run), but never a drive's root,
  the home folder, a folder that holds the solution or a project of the workspace, a project or solution file or a git repository (the log says why it is kept).
  Each folder gets a small file `.firepublish`: a folder that has it is never part of a project's files, so a publish folder inside a project folder does not
  feed the copies back into the project.
* The log says per project whether it was built or up to date and how many files went where, and ends with the summary (`2 projects published to /x/dist/App,
  /x/out/packages (1 up to date, not built again).`); errors and warnings go into spark's error list. Cancel stops it after the step that runs.

forge does it (`native/forge/project`; spark runs `forge publish --report json`).

#### Build and publish scripts

`automation/build.fire` and `automation/publish.fire` of a project, and those beside a solution, take part in its builds and publishes; `"automation"` at the top level names other scripts, their
libraries and what they need beyond their frame: [Build and publish scripts](automation.md).

#### Tags: uninstaller and installer

A program with one of these tags is part of the publish of its solution without `publish.enabled`; `"enabled": false` takes it out.

1. All other projects are published, then those with the tag **`uninstaller`** into the same folder, then the assets of the solution.
2. A project with the tag **`installer`** comes last: the folder is complete, and its sources can take it in (`new Resource("../pub/linux-x64/App")`). Its program lies **beside** the folder, under the name
   of the solution: `pub/Shop-1.4.0-windows-x64-setup.exe`. The version is that of the solution's settings, else that of the installer; without one it is left out.

It is one file: other files of the installer's build (its assets, shared libraries) are not published with it, the log names them. When a project or an asset of the solution did not publish, no installer is
built. `forge publish All.firesln -p Setup` publishes first what the installer packs. With `targets` of its own a project goes there, under its own name; a project without a solution publishes as every other.

## References: libraries without an entry point

A project of `"type": "library"` has no entry point: classes, interfaces, enums, functions, namespaces and extensions only. A statement at the top level is an error with file and
line (`util.fire:12: a library has no entry point ...`). A library is what other projects **reference**:

```json
"references": [ { "project": "../Core/Core.fireproj" } ]
```

The reference makes the library **available**; `#import "Core"` (the import name is `import`, default: the project name - a character a name cannot have becomes `_`, the dots stay: `Raser.Core` is imported as `#import "Raser.Core"`; an unknown name in an `#import` names the import names of the referenced libraries) **turns it on** - exactly as with an installed package, so
the same source compiles whether `Core` is a project of the solution or a package from `ember`. Libraries can reference libraries (transitively, no cycles, the ones that others
need come first); only a library can be referenced.

**Names of libraries.** What a library declares outside of every `namespace` belongs to a namespace with its import name: `class Parser` of the library `LibA` is
`LibA.Parser`. So two libraries can both have a `Parser` (or a `Json`, a `Value`) and a program can use both:

```fire fragment
#import "LibA"
#import "LibB"
print(LibA.Parser.Name() + LibB.Parser.Name())   // the full names keep them apart
```

A file that imports the library finds its names by the short name too (`Parser`, `new Parser()`, `Mode.Fast`), as does the library itself; a short name that two
imported libraries have is ambiguous (`E4075` in an expression, `E4062` as a type) - write the full name. A `namespace` block of a library keeps its name (`namespace
Raser { ... }` in the library `Raser.Core` is `Raser`), and the standard libraries keep their names global (`Framebuffer`, `DateTime`). The same holds for a library
installed as a package (one that is not a standard one).

How it works (and why this is the answer to "references to other fire assemblies"):

* **Source-level references.** fire compiles whole programs from sources (one parse, one resolve, one bytecode or one C program - the native backend needs the whole program). So a
  library project is not a binary to link against but *source that comes along*: the files of the imported libraries are processed like the prelude of a package, before the files of the
  project. It works unchanged for the VM and for native builds (also for ESP32), debugging steps into library files, namespaces keep names apart, and nothing has to be kept
  compatible between builds.
* **Packages are the binary form.** `forge build Core.fireproj` (or *Project > Pack Library as Package (.fpk)...* in spark) checks the library and writes `Core-1.2.0.fpk` - an ordinary package of `ember` with the
  library's files as its prelude (an `#include` is inlined), the import name, the version of the settings, and the libraries and packages it references as `dependencies` and
  `requires`. Installed (`ember install`), any program `#import "Core"`s it - without the project. A solution project and its package are interchangeable. What the library's files
  `#import` (`time`, another package) becomes a requirement of the package too; the `#import` lines are not part of its prelude. **Install Library** (project menu)
  packs the library and installs it at once with `forge install <project>` (an installed package of the same name is replaced); *Tools > Install Package File (.fpk)...* installs an `.fpk` (`forge install <file>.fpk`).
* **The package takes its metadata from the project**: name (the project's), import name (`import`, default the name), version (`settings.version`, three numbers), description, author, license
  (`settings.*`, the solution's go behind the project's), the libraries and packages it references (as dependencies and `requires`). *Pack Library as Package (.fpk)...* (project menu) asks for
  the version, which it writes into the project, and the folder. The file is `Name-1.2.3.fpk`; a version that exists is replaced.
* **Packages as references.** `{ "package": "fire-http" }` names a package that has to be installed; the build says so if it is not (`ember install fire-http`) and a packed library
  lists it as a dependency.

Not (yet) there, and how it would fit: a *precompiled* library (bytecode with the signatures of its public classes, so the consumer needs no source) would be a second artifact in
the same `.fpk`; C++ natives in a library project would use the existing `native` part of the package manifest; versions of project references (a solution always builds the sources it
has).

## Command line

```
forge run   App/App.fireproj            # a project
forge run   All.firesln                 # a solution: the startup project
forge run   All.firesln -p Tool         # a project of the solution by name
forge build All.firesln                 # a program: App/out/<arch>/App (linux-x64, ...; out/debug with -m debug; or the "output" setting, or -o), the engine of the settings
forge build Core/Core.fireproj          # a library: out/Core-1.2.0.fpk (-o names the folder)
forge publish All.firesln               # every project with publish.enabled, built when outdated, copied into its folders
forge publish All.firesln -p App        # one project (also when its publishing is off; an installer: with what it packs); a .fireproj alone: that project
```

## New solutions and projects

*File > New > Solution...* asks for a **name**, a **folder** and a **template** (a searchable list, see [TEMPLATES.md](templates.md)); the solution that is open is closed before the new one is loaded. A solution lives in a folder of its own - proposed: `$HOME/spark/{name}` - and a template other than
*Empty* makes a project of the same name in a folder of its own below it (the same dialog can add a project to the open solution or make one without a solution, [spark](spark.md)):

```
$HOME/spark/Demo/Demo.firesln
$HOME/spark/Demo/Demo/Demo.fireproj
$HOME/spark/Demo/Demo/main.fire
```

The templates that ship with fire (folders in `Templates/Project`; yours and those of packages are in the same list):

| template | makes |
|---|---|
| Empty | the solution only |
| Terminal | a program for the console: prints `Hello, World!` |
| Library | a library with a class `Greeter` in `namespace {Name}`; no entry point; a first test in `testing/` (`forge test`) |
| Native Library (C) | a library with C natives (C99, `"language": "c"`): `native/{name}.h` with an example function, wrapped by a class; a native build needs only a C compiler (also TinyCC) |
| Native Library (C++) | a library with C++ natives: `native/{name}.hpp` with an example function, wrapped by a class |

The package **fire-windows** (the standard bridge `windows`, installed with fire) brings one more, in the same list marked `From fire-windows ...`:

| template | makes |
|---|---|
| Desktop | a program with a window (`subsystem: gui`): a label and a button with `#import "ui"` |

*File > New > Project...* (and *New Project...* in the context menu of the solution) asks for the same, with the **location** instead of a solution folder: the project gets a folder `{location}/{name}`. The location is
proposed as the solution folder; a folder of the solution (*New Folder* on the solution or on a folder; folders that hold projects are shown, empty ones are kept in the solution file as
`folders`) puts the project into a subfolder of it. Without a solution a project is made on its own (proposed location `$HOME/spark`).

## In spark

What spark does with projects and solutions is described on its own page: the [Solution Explorer](spark.md#the-solution-explorer-spark-in-fire) with its context menus, the *Project* menu,
*New Project* and *New Solution*, [the documents of a solution](spark.md#closing-a-solution-or-a-project-closes-its-documents), [the tests](spark.md#tests), [Git](git.md) and
[the notes](notes.md).

*Project > Project Properties...* (*Properties...* in the context menu of a project) edits the project file. Its pages: *General* (tag, version, author, description, license, default namespace), *Build*
(configuration, precision of `float` and width of `int`, symbols for `#if`, warnings switched off, output folder), *Native & Toolchain* (VM or native, target, C compiler, linkage, memory, the serial port and baud rate of a
board), *Run* (the kind of the application, the window class, the arguments), *Icon & Info*, *References*, *Publish*, *Folders*, *Build actions*, *Notes*, with an open solution *Solution* (the start project, what
holds for all projects, the build actions of the files beside them) and *Toolchains* (`fire.native.json`). A list is written with commas between its entries, the references one per line. What is empty is not in the file: the default or the
value of the solution holds.

Live errors of a file are found in the context of its project: the other files of the project, its libraries and its symbols for `#if` are known, and only the errors of the open file are shown.

## Open points

* Solution configurations (Debug/Release sets of settings), project templates in `ember create`.
