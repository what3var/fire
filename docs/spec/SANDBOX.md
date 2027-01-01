# The sandbox: code that must not have effects

A program normally does what it says. Some hosts run code that nobody asked to have effects: the **design view** of spark runs the constructors and
initializers of the classes of a project to draw them, and the project does not always keep productive code (a database, a file, a network call in a
constructor) apart from design code. The **sandbox** is the mechanism that lets such a host run the code anyway: the natives that have side effects
are *denied*, a denied call throws a dedicated exception, and the host decides what to do with it (the designer draws a placeholder with the reason).
It is a general mechanism, not a part of the designer: a **policy** (a set of denied capability categories) that a host sets for a run of the VM.

Three layers use it ([phase 9](../ROADMAP_FXML.md#phase-9-code-at-design-time-and-at-run-time)):

1. the sandbox itself (this page): what a run may not do;
2. the attributes `[RuntimeOnly]`, `[DesignOnly]` and the query `UI.Design.Active` ([ui/markup.md](../ui/markup.md#code-at-design-time-and-at-run-time)): what
   the author says about the code;
3. the consumer: the designer, which runs the classes of the project inside the sandbox.

## Capability categories

Every native function belongs to **one category** or to none. None means: no effect on the world outside the process (memory, text, math, drawing into a
framebuffer, hashes, the simulation of a circuit, the 3D renderer). A policy is a set of **denied** categories; the default policy denies nothing, so a
program that does not ask for a sandbox runs as before.

| category | what it covers | natives (of 583 in packages, 38 core, 169 bridge) | enforced |
|---|---|---|---|
| `file-read` | reading, listing and looking at files and folders (also the images, fonts and models of the graphics and AI packages, the file watcher, `Process.Which`) | the `io` package asks the host for every path (`io_allow`, access bits 1 read, 8 list), likewise `data.sqlite`, `graphics` (`FbLoadFile`, fonts), `ai` (models); `filesystem` 7 + `__ProcWhich` | `io_allow` of the host (VM), by native for the rest |
| `file-write` | writing, creating, deleting, moving, copying files and folders | `io` (access bits 2 write, 4 delete) and the same asks as above | `io_allow` of the host |
| `network` | connect, listen, resolve, send, receive; the WiFi interfaces | `net` 25 (`net_allow` of the host asks per host/port), `wifi` 29 | `net_allow` and by native |
| `database` | opening and using a database | `data.sqlite` 18 (the server databases `data.mysql`, `data.postgres`, `data.sqlserver` go through `net`: `network`) | by native |
| `process` | starting, killing and talking to other programs; running fire code of another program | `process` 9 (start, read, write, kill), `script` 1, `forge` 5 (compile and run), `ui.host` 8 (the display of another program) | by native |
| `shell` | elevation and the shell of the system | `__ProcStartElevated`, `__ProcElevatedCommand` | by native |
| `library` | loading native libraries and plugins at run time; the functions of a C library (`#extern` and `extern`) | core `__LibCall` (`Library.Load`), the call of an `extern` function | at the call |
| `thread` | starting a fire thread, task or actor thread | the runtime (`fireThreadStart`) | at the start |
| `sleep` | blocking the program for a time: `Sleep` | `time` `Sleep` (a host native) | by native |
| `console` | reading the keyboard or stdin and steering the cursor and colours of a console | `console` 13, `__IOStdReadLine`, `__IOStdReadAll` | by native |
| `clipboard` | the clipboard and dragging data out of the program | bridge `__GRPHWinClipboard*` (9), `__GRPHWinStartDrag` | by native |
| `window` | creating a window; a policy may allow a **number** of them (`window=1`: the preview's own) | bridge `__GRPHWinCreate` | by native, counted |
| `device` | the hardware of the machine: serial devices, GPIO, I2C, SPI, USB, raw machine access | `devices` 25, `gpio` 18, `i2c` 17, `spi` 18, `usb` 14, `machine` 14, `x86` 7, `xms` 5, `dos` 3 | by native |
| `audio` | sound output and input | `audio` 23 | by native |
| `ai` | loading and running language models | `ai` 19 | by native |
| `unknown` | a native of a package that declares no category | third-party packages | by native |

The categories of the standard packages are in their manifests (below). What has **no** category:
the other 299 natives of the packages (`circuits` 77 - the simulation kernel -, `scene3d` 77 - the GPU renderer -, `compression`, `hash`, `time` without
`Sleep`, `tracker`, the helpers of `io`: paths, memory streams, text), the 95 graphics and the other windows bridge natives (drawing, fonts, events), reflection
and the core natives (strings, math, `print`, threads' internals).

### Declared in the manifest

A package that has natives names the category of each in its project file (`native`), and `forge pack` carries it into `package.json`:

```json
"native": {
  "capability": "device",                       // the default of all functions of this package ("none": no effect)
  "functions": [
    { "name": "__GpioOpen", "returns": "int", "arguments": 1, "c": "fire_gpio_Open" },
    { "name": "__GpioVersion", "returns": "string", "arguments": 0, "c": "fire_gpio_Version", "capability": "none" }
  ]
}
```

A function without `capability` takes that of the package; a package that says nothing is `unknown` (denied by `design` and `all`). The linker writes the
category of every native next to its name into the program file (the flag `16` of the header: a list parallel to `packageNatives`); the VM binds it when
the program loads (`VmNative.cap`, `vm_natives.c`). The natives of the bridges (graphics, windows, reflection) and the core are classified in the VM's own tables
(`vm_natives.c`), where it binds them.

`io_allow` and `net_allow` stay what they are - the host decides per path and per host and port. The sandbox **is** such a host decision for the files: the `io`
package declares `none` for its natives (it also has memory streams and paths), and the VM's `io_allow` refuses write and delete bits while `file-write` is denied and
read and list bits while `file-read` is denied. The refusal reaches the program as a `SandboxException`: the VM notes that the sandbox said no (per thread), and when the
native is back it throws the exception instead of the IOException the library made. `network` needs no such hook: the natives of `net` are `network` themselves. A list of folders, hosts and programs is [the frame](#the-frame).

## The policy

A policy is a 32-bit mask of denied categories and a window limit. Text form (a **spec**), read left to right, starting from "nothing denied":

| item | meaning |
|---|---|
| `all` | every category denied (also `file-read`, `window`, `unknown`) |
| `none` | nothing denied |
| `design` | what the designer runs with: `all`, then `+file-read`, and `window=1` (one window, the rest of `window` counted) |
| `-category` | deny it (also `-window`: no window at all) |
| `+category` | allow it |
| `window=N` | allow N windows (N >= 0), the rest is denied |

`--sandbox=design,+device,+audio` is the designer with devices and sound. A name that is no category or preset is an error of the command line (exit 2). The
policy can only be set **before** the program starts and cannot be changed by it: the program has no native to read or relax it.

### How a host sets it

* `fire --sandbox=<spec> program.fbc` and `fire run --sandbox=<spec>`; the bare `--sandbox` of the generators ([GENERATORS.md](GENERATORS.md)) stays as it is: it
  loads **no** native library at all and adds `all`.
* The environment variable **`FIRE_SANDBOX=<spec>`**: read by the VM at start (a wrong spec: exit 2); `forge run` and `forge test` give their environment to the VM they
  start, `forge run <file> --sandbox=<spec>` hands the option to it. A child process of the program inherits the variable (a sandboxed program that may not start
  processes does not get that far).
* `UI.Host.HostView.Sandbox` (a spec, default "") is the variable `FIRE_SANDBOX` of the program the view starts; the design view of spark sets it from the answer of serve.
  (libfirevm, [EMBED.md](EMBED.md), has no entry for it: an embedding host sets `FIRE_SANDBOX` before it starts the VM.)

### Presets and what a class asks for

The designer's policy is `design` plus what the classes it runs ask for with **`[DesignAllow "device", "audio"]`** before a class (the names are categories,
checked: an unknown name is `E3176`). Serve collects the attribute of the classes of the document and of the project (and the packages it uses) and sends the
spec back with the preview (`previewSandbox`). The circuit classes carry `[DesignAllow "device", "audio"]` (`Circuits.Circuit`, `UI.CircuitView`), so a circuit
view in a designer keeps its devices and its sound. A project setting is not needed for this and is not built.

## The exception

```fire outline
class SandboxException : Exception {
    public string Capability     // "file-write"
    public string Native         // "__IOFileOpen", "Sleep", "fire", ...
    construct(string message, string capability = "", string native = "") { ... }
}
```

The message names both: `The sandbox does not allow 'Sleep' (capability 'sleep') in this run.` (for a file: `... in this run: '/tmp/x.txt'`). `Native` is the name of the
native (`__GRPHWinCreate`), `fire` for the start of a thread, `Library.Load`/`Library.Get`/`Library.Call` for the libraries. It is a plain `Exception` (not `AccessDeniedException`, which means a private member), so
`catch (Exception e)` of the program catches it - the program's own code can survive it - and a host that wants to know catches `SandboxException`. An exception that
nothing catches ends the program with the usual report; the designer sees that, and shows the class as a placeholder with `e.Message`.

## What it costs

The check is on the call path of imported natives (`vmCallImported`): `if (FIRE_UNLIKELY(g_fireDeny & FIRE_CAP_BIT(e->cap))) ...` - the load of one global and a test with a
bit built from the byte in the native's record; with no policy the global is 0 and the test never branches. The thread start (`fire`) and the library call do the same
test. Measured: see "Stand".

## The native backend

A native build has no VM: its generated code calls the natives of the packages directly. The policy (`fireSandboxSet`, `fireSandboxAllows`, the category names) lives in
`fire_rt.h`, shared with the VM; a native build could read `FIRE_SANDBOX` at start and the generator could emit the test before a native call when the program is built
with `--sandbox` (no cost without it). **This is not built** ("Stand"): a native program ignores the policy.

## The frame

A policy says *which kinds* of effects a run may have. The **frame** says *which* files, hosts, programs, variables and libraries - it is for the scripts that build and publish a project
([AUTOMATION.md](AUTOMATION.md#4-der-rahmen)), which must write files, but only where they belong. Both can be set together; what one of them denies is denied.

`fire run --frame=<file> program.fbc` runs a program in a frame; `forge run --frame=<file>` does the same and adds the native libraries of the standard packages and a folder for temporary
files of its own (in the folder it makes for the run). The file is lines of a word and a value; the first line is `fire-frame 1`:

| line | what it allows |
|---|---|
| `solution <folder>` | read, write and delete below it, but for what is protected by its name: `.git`, `.hg`, `.svn`, `*.fireproj`, `*.firesln`, `fire.native.json` (at any depth, in any case) |
| `temp <folder>` | the same with nothing protected; `TMPDIR`, `TEMP` and `TMP` of the program are this folder |
| `protect <path>` | (denies) not to be written, although it is in a solution: `automation/` |
| `hide <path>` | (denies) neither read nor written, listed or deleted, whatever other line holds it: the folder where fire keeps what the user has allowed, and their secrets |
| `write <path>` | a file, or a folder and what is below it: write, delete, read. A protected path only when the entry itself is protected - *exactly this path*: `write` for the whole solution opens no project file |
| `read <path>` | read and list |
| `network <host>:<port>` | connect to it. Listening and sockets for datagrams are never allowed |
| `run <file>` | start this program (its full path); the program names it by the path or by its name |
| `env <name>` | see this variable, besides `PATH`, `HOME`, `TMPDIR`/`TEMP`/`TMP`, `LANG`, `LANGUAGE`, `LC_*`, `TZ`, `TERM`, the variables Windows itself needs, and `FIRE_*` without the ones whose name says it is a secret (`SECRET`, `TOKEN`, `PASSWORD`, `KEY`, ...) or a way into the process (`FIRE_DEBUG`) |
| `native <file>` | a library with the natives of a package (its full path) |

Everything else is denied. A denied call throws the [`SandboxException`](#the-exception); its message names the entry that is missing, as a script writes it in `needs`. `Capability` is the category of the
table above, or `environment`. An unknown word, a relative path, a file that cannot be read: the program does not run (exit 2) - never without its frame. The program has no way to read or widen it, and
the file lies where the program cannot write.

How it decides (`native/vm/vm_frame.c`; the file for a program: `native/forge/project/frame.c`):

* **Paths** are resolved part by part before they are compared: `.`, `..`, every link on the way, also a link into nothing (a file made through it would be made where it points). What cannot be resolved is denied.
  Deleting a link takes the link away and not what it points to, so there the last part is not followed. Writing asks for both, what the link leads to and its own place: a move puts the file there. A folder with something protected in it is neither deleted nor moved, and none
  comes to a place where something in it would be protected (made elsewhere, it would bring a hook or a project along). What lies behind a link with a protected name (`.git` -> `gitdir/`) is protected, and `.git`, `.hg`, `.svn` and `fire.native.json` of the solution's folder that are links protect what they lead to. A protected entry is
  recognised by the file itself, not only by its name (a file system that ignores the case, a second mount), a protected name also with the letters HFS+ ignores in it or that are another one without the case (`ſ`).
* **Between the question and the use** nothing the program does can change the folders: under a frame the natives that look a path up run one at a time, also with threads; beside them run only those that take no path (the network, the console, an open file).
* **Hosts** are compared as the program writes them, at every connection: a redirect is a new connection and is asked again. An address does not stand for the name nor the name for an address.
* **Programs:** the file that was listed starts, whatever `PATH` says. It must be asked for by its own name (one file can be many programs by its name, as busybox is). `sudo`, `su`, `doas`, `pkexec`,
  `run0`, `runas`, `osascript` and their like never start, listed or not, nor a link to them; `Process.StartElevated` is denied. The listed programs and libraries cannot be overwritten.
* **Natives:** a library that is not listed is not loaded. The category a package declares does **not** count here - a package of a third party could say `none`. forge lists only the libraries of
  `io`, `filesystem`, `net`, `tls`, `process`, `console`, `time`, `compression` and `hash`, whose natives ask the VM or touch nothing, and only when the installed package is the one of `Source/` next to forge (by
  the hash of its project, not by its name). Every other one, `data.sqlite`, `graphics` and `windows` too, needs an entry. `Library.Load` and `extern` functions work only with a listed file.
* **The environment** of the process is cleaned before the program starts. Reading a variable that was taken away throws; changing one is denied, because the libraries in the process read it, too
  (`OPENSSL_CONF` names a library to load). A program that is started gets its variables with `ProcessOptions.Environment`;
  `LD_*`, `DYLD_*` and `GCONV_PATH` are refused there, because every program would load a library the script wrote.

### What the frame holds, and what it does not

It holds against a **script** and the fire code it uses, not against native code: it is a part of the VM's process, not a jail of the system.

| | Linux | Windows |
|---|---|---|
| writing, deleting, reading outside; `..`; links | held | held for symbolic links and junctions, short names (`AUTOMA~1`), other case, streams (`file:name`), `\\?\` and `\\.\` paths, names with a dot or a blank at the end; a path of another computer (`\\server\...`) is refused before it is opened, also as the target of a link in the path - **not** when that link leads to a second link that points there |
| rights of an administrator | held, also for the children of a listed program: `PR_SET_NO_NEW_PRIVS` makes setuid files run without their rights. **Not** held: a listed program that asks a service for them (polkit over D-Bus) | the script cannot ask. **Not** held: a listed program can show the question of UAC |
| a script that already runs as root or elevated | **not** taken away: the script has the rights of its user. forge must not start it then ([AUTOMATION.md](AUTOMATION.md#herausgeber-und-bestätigung)) | the same |
| libraries that the system looks up | the environment is cleaned first (`LD_*` counts only when a process starts) | the current folder and `PATH` are left out of the search |
| tested | `tests/ide/frame-files`, `frame-net`, `frame-run`, `frame-natives`, `frame-race` | `tests/wine/frame`, under Wine; symbolic links and junctions of Windows **not** (there are none here), only those of the system below Wine |

Not held on any system:

* **A listed program** (`run`) can do all its user can: other files, the network, more programs. The script chooses its arguments and its environment (but for `LD_*`; many programs have variables of their own that name a file to run: `BASH_ENV`, `GIT_SSH_COMMAND`, `PYTHONSTARTUP`), so `git`, `python` or `sh` in the list is everything.
* **A listed native** (`native`) runs in the process of the VM and can do anything, also switch the frame off.
* **A hard link** in the solution to a file outside: it is that file, nothing tells it apart. The script has no way to make one; it would have to be there before.
* **Other programs** that change the folders while the script runs: a link that is put in place between the question and the use.
* **What the script leaves in the solution:** source files, resources, the program in `out/`. Whoever builds and starts that runs it with all rights. Not protected either: files other tools run from
  a project folder (`.vscode/`, `Makefile`, `package.json`, ...).
* **What it may read, it may pass on:** into the output, and to a listed host. A listed host is held by its name; to which address the name leads is the matter of the name service, and what
  a listed proxy forwards to is not seen.
* **Knowing, not reading:** `Process.Which` tells whether a program exists, `Process.IsAlive`, `CpuTimeOf` and `MemoryOf` look at any process, `Environment.ProgramPath` and the home folder are text.
* **Using up** time, memory and disk space: there is no limit; forge can end the script.
* **Mistakes** in the VM or in the natives of the listed standard packages.

Wine: a link of the system below it that leads into nothing is not seen as a link, a file written through it is made where it points.

macOS: written as for Linux, without `NO_NEW_PRIVS`; neither compiled nor run here.

## Open questions

* A **path policy** for `file-read` (the designer reads only below the project folder and the system's font and resource folders): **decided: leave it** (owner, 14.12.2026). The category allows
  all reads now, because the fonts, images and resources of a preview come from many folders, and a read has no effect; a project that must hide a file from the designer does not put it
  where a class of the project reads it at design time (`[RuntimeOnly]`, `UI.Design.Active`). (The frame has one, for the scripts of a build.)
* **Native enforcement** (a policy in a native build): **later** (owner, 14.12.2026), see "The native backend".

## A class that never returns

The sandbox has no clock of its own: a constructor that waits on a channel or a task for ever, or loops, blocks the program although `sleep` is denied. The **host** limits the time. spark's
design view runs the script of the preview as a process of its own and stops it after a **time limit**:

* the script prints **`@start`** when it begins to run (after forge compiled it and the VM started: the first start of a program can take long - the native libraries of the packages are built
  once - and does not count) and **`@cur <class>`** before it makes each class of the project;
* the limit is the setting **`markup.designSeconds`** (Settings > Editors > Markup; default **5** seconds, `MarkupEditor.DefaultSeconds`), counted from `@start`; until `@start` came, the
  program has 60 seconds (`MarkupEditor.StartupSeconds`) - a script that does not even begin is a mistake of forge or the machine, not of a class;
* at the limit spark ends the process **it started and everything that one started** (`HostView.Stop` of a view with `Owned`: the window is closed, then `Process.KillTree` ends the VM that
  `forge run` started - it recorded its pid in `FIRE_PROCESS_REPORT` - and forge, on every system; on Linux the VM also ends with forge through `PR_SET_PDEATHSIG`; see
  [spark.md, Process ownership](../tools/spark.md#process-ownership)), and treats the script like a failed one: the class named by the last `@cur` becomes a **placeholder with the reason** "did not end (stopped after N s)"
  (translated: `design.hung` in `spark.markup.*.json`), the next script is asked for with that class in `skip`, as for a `@fail`; the retries of an edit stay at most 8;
* **which class hung** is the same heuristic as for a failure: **the class made last**. A class that hangs in a property setter or in the layout after its children were made is named by the
  last child; a script that hangs before it made any class of the project (a static initializer) has no class: spark asks once for the plain placeholders (`real: false`), and when that hangs
  too the note under the picture says "did not end within N s and was stopped";
* the limit is checked in the tick of the editor (the `Poll` of its view): a design view whose tab is not polled (not shown) is stopped when it is polled again.

Measured on the development machine (4 cores, VM): compile and start of the script of a design view with three classes, 0.5 s unloaded, 0.9 to 2.1 s with six busy loops on the
four cores (load 4 to 5); from `@start` to the end of the program 14 ms unloaded and 50 to 70 ms loaded - 5 s is some 70 times that. The first run in a fresh store took 16 s before
`@start` (the native libraries of `graphics`, `io`, `filesystem`, `time` were built); that is what the 60 seconds are for.

The VM of a class that never returns does not outlive the stop on any system: spark ends it by its recorded pid (`HostView.EndedIds` lists what was ended; `F4SandboxTests.HangEndsTheVm`),
and it ends by itself when spark is gone (the lifeline `FIRE_OWNER_PID`, [spark.md, Process ownership](../tools/spark.md#process-ownership)). Verified on Linux; the Windows and macOS
branches are compiled, not run in this environment.

## Stand

Built, in the VM:

* the categories, the policy text (`fireSandboxSet` in `fire_rt.h`) and the check on the call path of the natives of packages, of the window bridge (`__GRPHWinCreate` counted
  against `window=N`, the clipboard bridges), of the host's `Sleep`, of `fire` (threads) and of `Library.Load`/`Get`/`Call`; files through `io_allow` (`vm_pkg.c`);
* `SandboxException` in the prelude, `fire --sandbox=<spec>`, `FIRE_SANDBOX`, `forge run <file> --sandbox=<spec>`;
* the `capability` of the manifests of the 28 standard packages with natives, carried through `package.json` into the program file (header flag `16`);
* [the frame](#the-frame): `fire run --frame=<file>`, `forge run --frame=<file>`;
* the conformance directive `//# sandbox: <spec>` and the cases `tests/cases/sandbox`;
* the designer (phase 9 step 3, [ROADMAP_FXML.md](../ROADMAP_FXML.md#stand-phase-9-14122026)): `markupModel` `real`/`skip` and `previewSandbox`, `HostView.Sandbox`, `[DesignAllow]` on `Circuits.Circuit` and `UI.CircuitView`; test `tests/ide/serve-design-sandbox`;
* the limits of the designer: the time limit for a class that never returns and the skip list that starts anew with the files of the project (`F4SandboxTests`);
* the stop of a class that never returns ends the VM too, on every system (spark owns the processes it starts: `Process.KillTree` by the recorded pids, the lifeline `FIRE_OWNER_PID`;
  `F4SandboxTests.HangEndsTheVm`, `tests/ide/lifeline-owner`).

Cost of the check, measured with callgrind on a loop of 300000 calls of `IO.Path.GetTempPath()` (a cheap native of a package): 7 instructions more per call (2.1 million
over the program's 1377 million, 0.15 %); the run times of the two VMs are within the noise of the machine (0.13 s). The calls that are not imported natives (core natives,
opcodes) have no check.

Not built:

* a **native build** has no check (the generator would emit it, see above); `forge run --engine native` and a program built to an executable run without a policy;
* a policy that is **changed** while the program runs, libfirevm entry for the policy;
* a **path policy** for `file-read`: deliberately open, decided to leave it (open questions);
* **native enforcement**: deliberately open, later (above).

Checked and **not a gap**:

* *Threads through other routes than `fire`.* The VM starts a thread in one place, the `fire` statement (`vmFire`), and it is checked there. `fire global` and `await on` do not start a
  thread: they queue a job that the main program runs ([threads](../language/15-threads-and-actors.md)); `await [a(), b()]` runs the calls in tasks of the runtime's pool, but the caller waits
  for all of them before it goes on, so nothing outlives the call, and what the calls do goes through the natives, which are checked; an actor has no thread of its own (its home is the
  strand that made it, which `fire` started). Natives that start a thread of their own (a server, the file watcher) have their category (`network`, `file-read`).
* *`__EnvCall`* (arguments, environment variables, the program path; also the exception trace, the platform name): no category, as the table says - a read of the process's own
  state; `Environment.Set` changes the environment of this process, which only a child process would see, and `process` is denied.

**The skip list** (the classes of the project shown as placeholders because they threw or did not end, and the fallback to the plain placeholders) stays while the files of the project are
as they were, also over edits of the markup, and is emptied at the next refresh after `Workbench.ProjectChanges` counted a change: a document saved (any), a file of the disk changed in the
folder of an open document (the watcher of the open documents: also a file of another program), a new plan of the Solution Explorer (a file added, removed or renamed in the project; a
project file changed), the Package Manager closed after it installed or removed a package, a restart of serve. **Not covered:** a change of a file that nobody has open, in a folder
without an open document, that is no project file and does not add or remove a file (another program writes `items.fire` and the user has no document in that folder open): the list
stays until one of the above happens - saving anything, or closing and opening the designer, starts it anew; `forge install` on the command line while spark runs is seen only through the
restart of serve or a save.
