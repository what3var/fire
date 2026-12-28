# forge on the command line

`forge` (the compiler, a C program: `native/forge`, [FORGE_C.md](../spec/FORGE_C.md)) runs, builds and tests fire programs. spark runs it as a
process for everything it compiles - builds, runs, tests, its language services (`forge serve`); everything spark does can be done with `forge` and
`ember` (the [package manager](../packages/README.md), [its command line](ember.md)). The build of the repository calls
the program `forge-c` until it is put next to spark as `forge`.

## Calling forge in a terminal

* **Windows: the forge Command Prompt** in the start menu, and in the menu of Windows Terminal for a new tab (Terminal shows it after its next start). It is a normal `cmd` in which `forge` and the other programs of
  spark are found first. It starts in `%USERPROFILE%\spark`, where spark puts new projects, too, and makes the folder when it is missing. In a prompt that is open already,
  `"<folder of spark>\forge-prompt.cmd" [folder]` does the same.
* **In every terminal**: choose it in the installer (*Make forge available ...*; off by default, `--options path` with `--silent`). Windows gets the folder of spark in `PATH`, and terminals that are open already
  see it only after a new start; Linux gets a link in `~/.local/bin`, or in `/usr/local/bin` when spark is installed for everybody. To change it later, run the installer again.
* Otherwise call it with its path, or put the folder of spark into `PATH` yourself.

## Commands

| Command | What it does |
| --- | --- |
| `forge run <file>... [-- args]` | compiles the files into one program and runs it in the VM - `fire run <program.fbc> -- <args>`, the VM in C, with forge's console (as forge-c); what follows `--` is `Environment.Args`; `--sandbox=<spec>` runs it under a [sandbox policy](../spec/SANDBOX.md) (`fire run --sandbox=<spec>`; the environment variable `FIRE_SANDBOX` does the same for every run); `--frame=<file>` runs it in a [frame](../spec/SANDBOX.md#the-frame): only the folders, hosts, programs, variables and libraries of that file |
| `forge run <project.fireproj \| solution.firesln> [-p name]` | runs a project (of a solution: the startup project, or `-p`) |
| `forge build <file \| project \| solution> [-o out]` | a program: a self-contained VM program ([the VM in C with the program behind it](#programs-of-the-vm-build---engine-vm)), or with `--engine native` a native one; a library project: a package (`.fpk`) |
| `forge publish <project \| solution> [-p name] [--toolchain name] [--quick]` | builds the projects that have publishing on and copies each program with its files into its folders ([projects](projects.md#publish)) |
| `forge native <file>... [-o out.c]` | only translates to C (next to the runtime header), without building |
| `forge bytecode <file>... [-o out.fbc]` | compiles the files into one program and writes it as a program file (`.fbc`, the bytecode with everything a VM needs: [the format](../spec/BYTECODE.md#48-das-dateiformat-fbc)) |
| `forge dump <file>... \| <program.fbc> [-o file]` | a program as text - everything a program file holds, one thing per line, made to be compared (two builds, two compilers) |
| `forge build-vm <folder> [--variant v]... [--all]` | builds the VM in C (the program `fire`, [VM_C.md](../spec/VM_C.md#das-programm-fire-schritt-7)) for this machine into the folder - the build of forge does it next to forge; `--variant i32`, `f32`, `i32-f32`, `i16`, `i16-f32` (or `--all`): the VMs of `#intwidth`/`#floatwidth` |
| `forge tables <folder>` | writes the tables of the compiler - opcodes, error messages, the natives every program has, the prelude - as files (`native/tables` of the repository: what the compiler and the VM in C read); only the files that changed |
| `forge install-standard` | packs and installs the standard packages of `Source/` next to forge into the store (`Packages/`, or `FIRE_PACKAGES`): the ones not installed yet and the ones whose project folder changed since (`Packages/.source-stamps.json`: a hash of each folder - not the version, the standard packages all say `1.0.0`); a package that is there and unchanged is skipped. Then, when a package came or forge brings another runtime than the one the store was checked with (`Packages/.runtime-stamp`), every library of the store (`Packages/*/lib/<rid>/`) that was built for other C or another runtime is removed and replaced from `Prebuilt/` where that one fits ([packages](../packages/README.md): "After an update of fire") - the VM, which takes `Packages/` before `Prebuilt/`, never loads a stale one. spark runs it when it starts; `build`, `run`, `test` and `bytecode` do the same on the way. A package of the store that is older than the library using it (the `Source/` next to forge older than the checkout) shows as `E6003` ([errors](errors.md#the-link-check-e6003)): put the checkout's packages into `Source/`, run `install-standard` |
| `forge install <package.fpk \| project \| solution \| folder> [-p <library>] [-o <folder>]` | puts one package into the store (`Packages/`, or `FIRE_PACKAGES`) - what `forge build <library> -o <folder>` and `ember install <file>.fpk` did in two steps. A **package file** (`.fpk`) is installed as it is, in place of an installed package of the same name (an import that belongs to another package is an error), and the line `Installed Name 1.2.0 (imports: Name).` says so; nothing is built and no version is raised. A **library** - a project (`.fireproj`), a solution (`.firesln`, the library with `-p`; without it the start project, which has to be a library) or a folder with one project (else the one solution) - is checked, packed into a folder of its own and installed, as *Pack* in spark would do it; `-o <folder>` keeps the package file there, and says `<file> (package, import "Name")` as `build` does. A project with `versionAutoIncrement` ([the version](projects.md#the-version)) gets the next number written into its project file - comments and form stay, `Name: version 1.2.3.4 (versionAutoIncrement)` - **once the package is installed** (a failed install leaves it). The folder of a library project is then marked in `Packages/.source-stamps.json` (the hash `install-standard` uses, so spark can tell which libraries of a solution changed since); a package file that is installed over it takes the mark away. What the package needs and the store lacks is a `warning:` (forge does not fetch packages: `ember install <name>`); the libraries of the store are checked as after `install-standard`. One installation at a time per store (`Packages/.source-lock`). Exit code 0 installed, 1 not installed (the code does not compile, the file is no package, a program was named), 2 a wrong command line or a path that is not there ([errors](errors.md#messages-without-a-code)). spark's *Install Library*, *Install Package File* and *Install Changed Packages of the Solution* run it |
| `forge prepare-headers [--toolchain name] [-t target] [--no-quick] [file...]` | builds the [precompiled headers of the runtime](../spec/NATIVE_BACKEND.md#vorkompilierte-köpfe-der-laufzeit-pch) ahead, for the toolchain of the machine (or `--toolchain`, `-t`): small programs of the common shapes (the template Terminal, a program with classes and an exception - or the files given) are split and only the header of their units is compiled into the native cache, for a normal and a quick build (`--no-quick`: only the normal one). Prints `Preparing the precompiled headers: N% (...)` per program; one that is there is not built again. Nothing to do (`FIRE_PCH=0`, a toolchain without precompiled headers - TinyCC, Open Watcom -, no compiler): exit code 0. spark runs it at the end of its first start (the assistant's preparation); without it the first split build makes them |
| `forge prebuild-standard <Source> <Prebuilt>` | for the build of the solution: builds the libraries of the standard packages for this machine into `Prebuilt/<package>/<rid>/` (with the fingerprints of their C and of the runtime), so that a VM program needs no C compiler for them |
| `forge tokens <file>` / `forge ast <file>` | the tokens / the syntax tree of a source as text, with the diagnostics (`--list <files> --out <folder>` for many) - the measure of the frontend in C, [FORGE_C.md](../spec/FORGE_C.md) |
| `forge diagnostics <file>` | what `forge run` writes to the error output while it compiles the source, up to the type check (warnings, then the errors of the resolver and the type checker; `//# types: strict` at the end of the file: strict mode) - the measure of the frontend in C, [FORGE_C.md](../spec/FORGE_C.md) |
| `forge test [file \| project \| solution] [--filter A.B] [--report json] [--overlay src=file]` | runs the `[Test]` methods ([testing](testing.md)); exit code 0 when all passed. `--report json`: one JSON object per line as the run goes (`run`, `start`, `result` with status, message and output, `problem`, `error`, `done`, `end`; `start` and `result` also name where the test is: `file` - its full path - and `line`, the line of its method) - what spark's test explorer reads |
| `forge ui <file.fxml> [-o file] [--project <file.fireproj>]` | the script generated from a [markup](../ui/markup.md) file (to look at it; `#include` does it on the fly). Every markup file needs the sources of the packages the elements come from (`FIRE_MARKUP_SOURCES`, the `packages/` of the repository, `Source/` next to forge): where forge has none the file is the error `E8090` ([markup](../ui/markup.md#where-forge-reads-the-elements-from)); there is no fallback. `--project`: the file is bound against the sources of that project and its libraries, so `local:` classes and `DataType` are known (without it the file is bound alone). The problems of the file go to the error output with their code, line and column; its **warnings** (`E8053`: a binding path of `Self`, `ElementName` or `Ancestor` that names no member, an ancestor that is not in the file) too - `forge build`, `run` and `test` of a project print them as `win.fxml(5,23): warning E8053: ...` and put them in the report (`--report json`, `severity` `warning`, `line`, `column`), the build goes on ([errors](errors.md)) |
| `forge format <file.fire\|file.fxml\|project\|solution>... [--check]` | puts the indentation and the blanks in order; only white space changes. `--check` lists the files that would change and changes nothing ([formatter](formatter.md)) |
| `forge markup-schema [--sort] [--docs] [--problems] [files]` | the markup schema derived from the annotated code of the packages (`FIRE_MARKUP_SOURCES`, or `Source/` next to forge; without their sources it says `E8090` and exits with 2): a dump of elements, properties and events; `--docs` the page [markup reference](../ui/markup_reference.md) (generated; `tests/ide/markup-reference` checks that it is current), `--problems` what the derivation found wrong |
| `forge biscuit <file.biscuit> [-o file]` | the script generated from a [schematic](../circuits/README.md) |
| `forge fdata <file.fdata> [-o file]` | the code generated from a [data model](../data/designer.md) |
| `forge stats <before.stats.json> <after.stats.json>` | two native builds made with `--stats` side by side: the size, the code by origin, the data, the fire functions by module, the functions that changed most |
| `forge falstad <circuit.txt> [-o file.biscuit]` | converts a circuit of Paul Falstad's simulator into a schematic |
| `forge model <file.gltf \| file.glb> [-o file.f3d] [--fps n]` | converts a glTF model into the model file of the package [scene3d](../graphics/models.md) |
| `forge data status\|migrate\|diff\|import [program] --url <url>` | the migrations of a program on a database and its schema ([Data: migrations](../data/README.md#migrations)): which ran, run them (`--to N`), the missing one as fire code, the tables as classes |
| `forge plan --json <project \| solution> [--relative]` | the model of a project or solution as JSON: projects, references, files, build actions, settings, libraries with their import names, the build order, natives, generators and the start project - what spark reads instead of a project model of its own ([PLAN_JSON.md](../spec/PLAN_JSON.md)) |
| `forge migrate <project \| solution> [--check]` | brings the [build actions](projects.md#migrating-old-project-files) of old project files to the names of today, in place - comments and order stay, and so do the lists of what is compiled, copied and linked; `--check` only shows it (exit code 1: something to do) |
| `forge trust [<project \| solution>] [--show] [--hash <hash>] [--own] [--secret <name> [--encrypted]] [--cloned <address>] [--remove] [--json]` | what the [build and publish scripts](automation.md) of a project may do beyond their frame: shows it and confirms it; `--show`: only the hash of the scripts and what they need; `--own`: your own project, never asked; without a file the list ([Whose scripts are these?](automation.md#whose-scripts-are-these)) |
| `forge templates [--json] [--root <folder>]... [--no-user] [--no-packages]` | the templates for new files and projects: the ones of fire (`templates/`, `Templates/` next to forge), yours (`~/spark/templates`) and those of the installed packages ([templates](templates.md)) |
| `forge new <template> <folder> [--name <name>] [--project <name \| file.fireproj>] [--solution] [--json]` | makes files from a code template in the folder, a project `<folder>/<name>/` from a project template (with `--solution` also `<folder>/<name>.firesln`); `<template>` is a title (`"Fire Class"`, `Project/Library`, `fire-fsm:State Machine`) |
| `forge generate <file> [--overlay [<file>=]<text>] [--project <p>] [-o <out>] [--json]` | what the generator of a file makes of it - a built-in one (`.fxml`, `.biscuit`, `.fdata`, models) or one of a package; the diagnostics with the file's lines; `--overlay`: another text for the file (spark's unsaved buffer); a `.fxml` is bound against the sources of its project: `--project`, else **the nearest `.fireproj` above the file** (its folder, then the folders above it; the first by name when a folder has several) - a file with no project above it is bound alone (its warnings, `E8053`/`E8056`, are `warning` items; `forge ui` does not search, it takes `--project` or none); `--json`: `{"generator", "ok", "text"\|"base64", "items", "log"}` ([generators of packages](../packages/generators.md)) |
| `forge generators [<project \| solution>] [--json]` | the table of the generators: the built-in ones, the installed packages', and those of the libraries of the workspace |

forge runs on Linux, macOS and Windows. When a build needs a C compiler and there is none, it offers to download one on the command line (w64devkit on
Windows, Open Watcom for its targets; `Toolchains/` next to forge); `forge toolchain-setup w64devkit|watcom|tcc` does it directly - spark's setup runs that. (The portable Open Watcom it loads builds `dos16`, `dos32` and `win16`. `bios16` needs the
newer Open Watcom v2 of GitHub, release `Current-build`: unpack it and set `WATCOM` to its folder; with the portable one the build says so.)
The toolchains in `Toolchains/` are shared by the users of the machine (the setup of fire lets users write there; when the folder cannot be written,
`toolchain-setup` stops with a message that says so - nothing goes anywhere else). The archives are downloaded to the user's cache
(`%LOCALAPPDATA%\fire\downloads`; `~/Library/Caches/fire/downloads`; `$XDG_CACHE_HOME/fire/downloads` or `~/.cache/fire/downloads`). The choice of the
compilers (`toolchain.json`: `"build"`, `"publish"`, the custom ones) is the user's: `%APPDATA%\fire\toolchain.json`, else
`$XDG_CONFIG_HOME/fire/toolchain.json` or `~/.config/fire/toolchain.json`; forge reads it from there first, then `Toolchains/toolchain.json` next to forge
(a choice for every user of the machine, written by hand). `Toolchain/` - the folder of older versions - is still read: its toolchains and its
`toolchain.json` count after those of `Toolchains/`.
`forge serve` is the protocol of the language services ([FORGE_SERVE.md](../spec/FORGE_SERVE.md); `checkProject`: the diagnostics of all files of a
project in one request, `generate`: a generator's preview); `forge toolchaintest <name>` compiles and runs a
small program with a toolchain of fire.native.json (spark's "Test" of a toolchain).

Commands for fire itself (its tests, its distribution, fire embedded):

| Command | What it does |
| --- | --- |
| `forge-c conformance [<group>\|<group>/<case>...] [--filter t] [-j n] [--engine vm\|native\|all]` | runs the cases of `tests/cases` - in the VM in C, and the group native as native programs - and compares them with what they expect ([testing](testing.md#the-cases-as-files-testscases)); exit code 0 when all are right |
| `forge-c package-dist <folder> [--dry-run] [--no-embed]` | the forge/VM part of an installation: forge-c (as `forge`), the VM `fire` with its variants, `native/` (tables, runtime, the sources of the VM and of forge), `Source/` (the standard packages), `Prebuilt/` (their libraries for this machine) and libforge/libfirevm as shared libraries (`build-embed`) - what the build of spark puts next to it (`Makefile`, `build.bat`, with ember) and `setup-fire.iss` installs; `native/forge/package-dist.sh <folder>` builds forge-c with `cc` first |
| `forge-c build-embed <folder>` | libforge and libfirevm as shared libraries ([EMBED.md](../spec/EMBED.md)): for a C host, and libfirevm for the package `script` |
| `forge-c amalgamate <file.c> [--check]` | libforge as one C file - `native/forge/forge.c` with everything it includes. `packages/forge/native/libforge.c` is this file: the package [forge](../packages/forge.md) carries it and forge links it into a program that imports forge. `--check` says whether the file is current (exit 1 when not); run it after a change below `native/forge` |

**forge in fire** (`tools/forge.fire`): a small fire program that passes its command line to the package forge (`Forge.Compiler.Main`), which
runs the compiler in the program. forge builds it like any program - natively for any target it builds for, or for the VM - so fire builds itself for other
platforms:

```bash
forge build tools/forge.fire --engine native -o forge                                          # this machine
forge build tools/forge.fire --engine native -t windows --toolchain mingw -o forge.exe           # Windows from Linux: "mingw" a toolchain of fire.native.json
                                                                                               #   { "kind": "gcc", "compiler": "x86_64-w64-mingw32-g++", "cCompiler": "x86_64-w64-mingw32-gcc" }
forge build tools/forge.fire --engine vm -o forge                                              # the VM with the program behind it
```

The program built so is a forge: the same commands, the same output, byte for byte. It finds its folders as forge-c does (`FIRE_TABLES`, `FIRE_PACKAGES`,
`FIRE_NATIVE_ROOT`, else a distribution of `package-dist` around it).

forge-c finds its tables (the prelude) in `FIRE_TABLES`, else in `../tables` or `native/tables` next to it (the layout of `package-dist`), else in
`native/tables` of the working folder; the store of packages is `FIRE_PACKAGES`, else `Packages/` next to it.

```bash
forge run hello.fire
forge run greet.fire -- Ada
forge build App/App.fireproj --engine native -t linux -m RELEASE
forge test All.firesln --filter MathTests
```

## Options

| Option | Meaning |
| --- | --- |
| `-m DEBUG\|RELEASE\|PERFORMANCE` | execution mode (default: what the source says with `#debug`/`#performance`, else release) |
| `--engine vm\|native` | what `build` makes (default: `fire.native.json`, the project, else `vm`) |
| `-t <target>` | target of a native build: `windows`, `linux`, `macos`, `esp32`, `esp8266`, `freertos`, `wasm` or one of `fire.native.json` ([targets](../targets/README.md)) |
| `--toolchain <name>` | the C compiler (`gcc`, `clang`, `msvc`, `tcc`, ...); also for `publish`. Without it: the project's, else the machine's Build compiler (`build`, `test`) or Publish compiler (`publish`) - spark's *Tools > Toolchain Settings*, the user's `toolchain.json` |
| `--config <file>` | the native configuration (default: the nearest `fire.native.json`) |
| `-f 32\|64`, `-i 16\|32\|64` | width of `float` / `int` (default: `#floatwidth` / `#intwidth` in the source, else 64) |
| `--array-width native\|32\|64` | how many bits the length of an array, a buffer and a string has where `int` is narrower ([long arrays](../language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int)); default: the project's `arrayWidth`, `#arraywidth`, the target's, else `native`: those of `int` |
| `--types lax\|strict` | type conflicts are warnings (lax, default) or errors ([types](../language/02-types.md#the-type-checker-lax-and-strict)) |
| `--stripping 0-3`, `--keep-all` | how much a native build leaves out of what the program does not reach (3, all, is the default - a debug build too; `--keep-all` = 0, the full build). With `--linkage static` the libraries are stripped for the program at its level (2 and 3; each program its own variant in the cache), with `shared` and `plugin` they keep their whole interface (level 1) |
| `--optimize speed\|size` | the direction of a native build: compiler flags and what the runtime embeds (before the project and `fire.native.json`; default: the target's - size for the Open Watcom targets) |
| `--split auto\|on\|off` | the C of the program in several translation units, compiled side by side (`"split"` in `fire.native.json`; `FIRE_SPLIT=1/0` goes before both): `auto` (the default) splits a large program (2 MB of C) built with gcc, clang, msvc or Emscripten, `on` whenever the toolchain can, `off` one file ([NATIVE_SPLIT](../spec/NATIVE_SPLIT.md)) |
| (`"pch": false`) | in `fire.native.json`: no precompiled header of the runtime for the units of a split build (default on with gcc, clang, msvc; `FIRE_PCH=0/1` goes first). The build log says once per header whether it was built, reused or not used and why ([NATIVE_BACKEND](../spec/NATIVE_BACKEND.md#vorkompilierte-köpfe-der-laufzeit-pch)) |
| `--quick[=0\|1]` | `build`/`publish`: a **quick native build for tests**, not for releases (spark's hare): the C compiler without optimisation (`--quick`: -O0, `--quick=1`: -O1; msvc /Od, /O1) and the program in units built side by side where the toolchain splits (gcc, clang, MinGW, msvc, Emscripten - forced on, also for `publish`, which otherwise keeps one file). The mode (debug, release, performance) and the generated C stay; the natives of the packages in their own units keep the toolchain's optimisation, the libraries of the packages for the VM are not touched. TinyCC, Open Watcom, `files`, `custom` and the linkages static, shared and plugin build as without it (the log says so). The build log says "Quick build (-O0, split)"; `publish` writes it into its log, its summary and the `.firepublish` mark of each folder, and keeps the up-to-date state of a quick publish apart from a normal one; the program cache keeps them apart too ([NATIVE_SPLIT](../spec/NATIVE_SPLIT.md#schnellbuild)) |
| `--verbose` | `build`/`publish`: the log with the command line of every compiler, everything it says and the times of the build (`FIRE_BUILD_VERBOSE=1`: the same). Without it a native build writes one line per module on stderr (`Generating C 5/40: ui.docking`, `Building 5/40: ui.docking`, `Linking 40/40: spark`), and when the C does not compile the log has the errors without the warnings of the generated C |
| `--linkage source\|static\|shared\|plugin`, `--host <program>` | how libraries are linked; a plugin and the program it is for ([libraries](../libraries/README.md)) |
| `--stacktrace off\|calls\|lines` | what an exception shows of its stack: the functions with their lines (`lines`, the default in release), without lines (`calls`) or nothing (`off`, the default in performance); debug always shows lines ([stack traces](../spec/STACKTRACE.md)) |
| `--stack-guard on\|off\|auto` | whether a native build checks the stack at every call (`StackOverflowException`); off, a stack that runs out is a crash (exit code 70) and calls are about 12 % faster; `auto` (default) = off in `performance`, on otherwise; the project's `"stackGuard"` |
| `--memory-reserve <size>\|auto` | the memory a native program holds back for the catchable `OutOfMemoryException`: bytes, `4KB`, `1MB`; `0`: none - running out of memory ends the program; `auto` (default): 1 MB on Windows, Linux and macOS, 4 KB for `dos32` and `esp32`, 1 KB for `dos16` and `esp8266`, none elsewhere; the project's `"memoryReserve"`, or `"memoryReserve"` of the target in `fire.native.json` ([Memory and stack](../language/14-exceptions.md#running-out-of-memory-or-stack)) |
| `--global-jobs safepoints\|sleep\|sync` | when the main program runs `fire global` jobs ([threads](../language/15-threads-and-actors.md)) |
| `-D name`, `-D NAME=VALUE` | defines a symbol for `#if` (repeatable); with `=VALUE` (a number or a name) it is also a macro of the generated C of a native build, like the `defines` of a target in `fire.native.json` (`-D FIRE_DEBUG_COM=2`, `-D FIRE_DEBUG_WAIT_MS=60000`: [debug protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)) |
| `-o <file>` | the output |
| `--project-folders` | `build` of source files (no project): without `-o` the program goes where that of a project goes ([build folders](projects.md#build-folders)), beside the first file: `out/debug/<name>` in debug mode, else `out/<arch>/<name>` (spark builds a single file so) |
| `--keep` | keeps the generated C files (a project: in `out/natives-<arch>/c/`; with `-o`: `<output>.src/`) |
| `--stats` | a native build reports what it is made of: the code by origin from the linker's map (gcc, clang, MinGW, Open Watcom) or, with TinyCC, which writes no map, from the symbols of the program compiled once more to an object (`tcc -c`; the program's own C and what the headers put into it, not the C library it links) (the program, each module, the runtime, the C of each package, the C library; with `--linkage static` the code of each library module - its members, its helpers, its copy of the runtime), the data, the typing of the fire functions, the biggest functions; `<program>.stats.txt`/`.json` next to the program. The JSON says where the sizes come from (`"Sizes"`: `map`, `object` or `none`) and what they leave out (`"Note"`, null when nothing): a build with neither (MSVC; TinyCC with linkage `static`) still gets the typing of the generated functions; linkage `shared` writes no report. Works with `--report json` (the file is an `output` of kind `stats`) |
| `-p <project>` | the project of a solution |
| `--all` | `build` of a solution: every project in the order of its references - a library is compiled (for the target), a program built into `out/<arch>/` ([build folders](projects.md#build-folders); or its `output`); a project whose library failed is skipped (spark's *Build Solution*) |
| `--check` | `build` of a library project: only compiled (for the target of `-t` or the project), not packed |
| `--debug-info` | a native `build` for the debugger: without optimisation, with debug information, not stripped (spark's native *Debug*) |
| `--trust <hash>\|all`, `--no-scripts` | `build`, `publish`, `run`, `test`, `bytecode`: the [scripts](automation.md) of the project with this hash (or any) run without a question; none runs |
| `--debug-script [<script>=]<address>` | `build`, `publish`, `bytecode`: the scripts, or only this one, connect to a [debugger](automation.md#debugging-a-script) at `tcp:<host>:<port>;token=<token>` |
| `--overlay <source>=<file>` | `build`/`publish`: the text of `<source>` is read from `<file>` - an editor's unsaved text (repeatable; the source need not exist) |
| `--report json` | `build`/`publish`/`bytecode`: the [report for tools](#the-report-for-tools) on stdout instead of the text for people (`bytecode`: the outputs `program` - the `.fbc` -, `library` - each library of its packages, built now - and `vm` - the `fire` of its widths; spark's Run/Debug on the VM in C) |

The command line goes before the project's settings, which go before the directives in the source and `fire.native.json`.

## Programs of the VM (`build --engine vm`)

`forge build x.fire` (the engine `vm`, the default) writes **one executable**: the VM in C (`fire`, `native/vm`, [VM_C.md](../spec/VM_C.md)) with the
program behind it - the program file (`.fbc`, as `forge bytecode` writes it, without line tables) and the libraries of the natives of its packages
(`libfire_pkg_*`, `libfire_gfx` for graphics and windows). Nothing else is needed on the machine that runs it: no runtime to install, no files next to it.

```bash
forge build hello.fire -o hello && ./hello a b      # Environment.Args: a b - every argument is the program's
```

* **Its libraries**: written by the first start into a folder of the user's cache named by their checksums (`FIRE_VM_CACHE`, else
  `$XDG_CACHE_HOME/fire/native`, `~/.cache/fire/native`, `%LOCALAPPDATA%\fire\native`) and loaded from there; a later start takes them when their
  length and checksum are right (a damaged one is written again). Windows cannot load a library from memory - the same way for every system.
* **Exit code**: 0; 1 for an exception nothing caught (its text on stderr); the code of `terminate(code)`; 2 when the file is damaged.
* **`#intwidth`/`#floatwidth`**: the VM of the program's widths is packed (`fire-i32`, `fire-f32`, `fire-i32-f32`, `fire-i16`, `fire-i16-f32`).
* **Where forge gets `fire`**: `FIRE_VM_EXE` (a file; its variants next to it), else next to forge (the build of forge, spark and the tests compiles it
  there - `forge build-vm`, `forge package-dist` - and spark's output folder, which `setup-fire.iss` packs, carries it), else forge compiles it now with a
  C compiler of this machine (gcc, clang, tcc, cl - the one that builds the natives of packages) into `<LocalApplicationData>/fire/vm/<rid>/`, once per
  version of its sources. A `fire` next to forge counts when its stamp (`fire.key`) names the sources this forge carries.
* **`#noconsole`**, icon and version (Windows): set in the copy of `fire.exe` before the program goes behind it.
* The VM in C is the only engine of a packed program.
* A hello world: 748 KB (the VM 642 KB, the program file 107 KB; Linux x64, gcc -O2, stripped).

## The report for tools

`forge build ... --report json` and `forge publish ... --report json` write, instead of the text for people, **one JSON object per line** on stdout
(UTF-8, each line flushed as it is written) - what a tool that starts forge needs to show the build: spark reads it for its build log, build window,
status bar and error list ([spark](spark.md)). Nothing else gets onto stdout: what forge would print there becomes a `log` line, stderr is left for a
crash. Every object has a `type`; a reader ignores types and fields it does not know (the format only grows; `version` in `start` changes only when an
old reader would misread a new report) and shows a line that is no object as a line of the log.

| `type` | Fields | |
| --- | --- | --- |
| `start` | `version` (1), `command` (`build`, `publish`), `text`, `pid` | the build begins (after the standard packages are installed, see `background`) |
| `progress` | `phase`, `text`, `done`, `total` | where the build is: `phase` is `compile-fire`, `package-natives`, `generate-c`, `compile-c`, `link`, `flash`, `pack` or `script`; `total` 0 means no count |
| `script` | `state` (`start`, `end`), `project`, `file`, `ok` (at the end) | a [build or publish script](automation.md) runs. The objects between have the field `script`: its path in the solution |
| `consent` | `required`, `file`, `name`, `publisher` (`own`, `known`, `unknown`), `origin`, `from` (the publisher in it, `github.com/owner`), `hash`, `changed`, `scripts`, `needs` (`kind`, `name`, `project`, `why`, `path`, `risk`, `toolchain`, `text`) | `required`: the scripts do not run until somebody has confirmed `needs` (`forge trust <file>`, or the same command with `--trust <hash>`); the report ends with exit code 2. Not `required`: the publisher is unknown and nobody has been told yet - a tool shows it before it starts the program and says so with `forge trust <file> --hash "<hash>"`. `bytecode` and `build` (without `--all`) send this also for a project without scripts, with an empty `hash`; `forge test --report json` sends it too |
| `secret` | `file`, `name`, `variable`, `project`, `why`, `encrypted`, `script` | a script asked for a [secret](automation.md#secrets) that is nowhere; the build fails. `forge trust <file> --secret <name>` keeps it (the value on the standard input), then build again. `encrypted` is false where it would stand readable in a file: a tool says so before the user types it. With `--encrypted` forge then keeps nothing and ends with 4 |
| `background` | `text`, `done`, `total` | work without a build window (installing the standard packages, building the library of graphics and windows); without `text`: it is over. Without the report, `FIRE_PROGRESS_LINES=1` writes it to the error output as `##fire-progress <done> <total> <text>` |
| `log` | `text` | a line of the build log: a command, what a compiler said, what was built or copied |
| `diagnostic` | `severity` (`error`, `warning`), `code` (`E4022`, `W204`, [codes](errors.md)), `file` (a path, or null: the file of the build), `line`, `column` (0: unknown), `message`, `project` | an error or warning of the compiler |
| `output` | `kind` (`program`, `folder` - a toolchain that only writes files -, `stats` - the `<program>.stats.json` of a native build with `--stats` -, `package`, `publish` - a publish folder; `forge bytecode` also `library`, `vm` and `subsystem` - its `path` is `console` or `gui`, the subsystem of the program), `path`, `project` | what was written |
| `project` | `name`, `ok`, `skipped`, `upToDate`, `error` | one project of `--all` or of a publish |
| `end` | `ok`, `exitCode`, `cancelled`, `summary`, `error` | the last object: the exit code forge ends with, the summary (the program, "Projects: 2 succeeded, ..."), the first error |

```
{"type":"start","version":1,"command":"build","text":"bad.fire","pid":8867}
{"type":"progress","phase":"compile-fire","text":"Compiling fire: parsing 2 sources","done":0,"total":4}
{"type":"diagnostic","severity":"error","code":"E4022","file":null,"line":2,"column":0,"message":"Unknown identifier 'y'"}
{"type":"end","ok":false,"exitCode":1,"cancelled":false,"error":"error E4022: Unknown identifier 'y' (line 2)"}
```

**Cancelling:** the line `cancel` on forge's input (every system), or SIGTERM/SIGINT (Linux, macOS), cancels a build that reports: forge ends the tools it
runs with their process trees, the in-process steps stop at their next checkpoint, what was half written and the temporary folders (`fire-native-*`, ...)
are deleted, and the report ends with `"cancelled": true` and exit code 3. A forge that is killed outright (SIGKILL, a killed process tree on Windows)
cannot clean up: its temporary folder stays in the temp directory. spark therefore asks first and kills only after ten seconds.

**Unsaved text:** `--overlay <source>=<file>` gives forge the text of a source as the editor has it (`<file>` holds it; the source need not exist, so a
never saved script can be built under any name). It applies to the files given, to the sources of a project and its libraries, and to publish.

## Exit codes

`forge run` returns the program's exit code (`terminate(n)`, `Environment.Exit(n)`; 0 at a normal end, 1 for an unhandled exception); a program
that cannot be compiled ends with 1 as well. `build` and `publish` end with 0 (built), 1 (errors in the code, a failed build), 2 (a wrong command line, a
file or configuration that is not there, scripts that nobody has confirmed) or 3 (cancelled, with `--report json` or with [scripts](automation.md)). Errors are printed with their code and line (`error E4022: Unknown identifier 'x' (line 3)`, see
[error codes](errors.md)).

## Environment variables

| Variable | Meaning |
| --- | --- |
| `FIRE_DISPLAY` | which window system: `x11`, `wayland`, `win32`, `cocoa`, `web`, `headless` |
| `FIRE_SYSTEM_THEME=off` | do not ask the desktop for dark mode, accent, font and scaling |
| `FIRE_FONT_DIRS` | more folders with fonts (separated by `;`) |
| `FIRE_GFX_GPU=1` | draw every RGBA framebuffer on the GPU (Vulkan) |
| `FIRE_NATIVE_CACHE` | where the cache of native libraries is (`ember cache`) |
| `FIRE_OBJECT_STORE` | an absolute folder in which builds with different caches share what the C compiler made (the [suites of the tests](testing.md)); not set: none |
| `FIRE_PCH=0` | a native build compiles no [precompiled header of the runtime](../spec/NATIVE_BACKEND.md#vorkompilierte-köpfe-der-laufzeit-pch) for the units of a split program: each unit parses `fire_rt.h` as text (to compare; `"pch": false` in `fire.native.json` does the same for a project folder, `FIRE_PCH` goes first). On by default with gcc, clang and msvc |
| `FIRE_GENERATOR_CACHE` | where the programs of the generators of packages and the results without a project are kept (default `<LocalApplicationData>/fire/cache/generators`) |
| `FIRE_GENERATOR_TIMEOUT` | the time limit of one run of a generator of a package, in seconds (default 60) |
| `FIRE_GENERATORS=off` | forge runs no generators of packages (the built-in ones still run) |
| `FIRE_SCRIPTS=off` | forge runs no [build and publish scripts](automation.md) |
| `FIRE_SECRET_<NAME>` | the secret `<name>` for a script that lists it (`Script.Secret`) |
| `FIRE_MARKUP_SOURCES` | the folder with the sources of the packages `windows`, `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` and `circuits.ui` (it has `ui/00_core.fire`) that forge reads the elements of `.fxml` from. Not set: the `packages/` of the repository next to `native/`, else `Source/` next to forge. Set: the only place looked in. Where there are none, markup is the error `E8090` ([markup](../ui/markup.md#where-forge-reads-the-elements-from)) |
| `FIRE_TEMPLATES` | the folder of the templates that ship with fire (default: `Templates/` next to forge, else `templates/` of the repository) |
| `FIRE_STATS=1` | a native program built with `--stats` (linkage `source`) reports its heap when the main program ends, before its globals go: the objects (their Value slots: numbers, undefined, references; packed bytes), the arrays (Value elements, packed), the buffers, the lambdas, the strings, the C library's heap (glibc) - on the error output. `FIRE_STATS=classes` adds the 25 classes with the most live objects: what piles up in a long run (a field or an outer variable that is given `new X()` again and again keeps every old one, `=` never destroys - use `replace` or `delete`) |
| `IDF_PATH` | the ESP-IDF folder for the target `esp32`, the ESP8266_RTOS_SDK folder for `esp8266` |
