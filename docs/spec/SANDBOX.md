# The sandbox: code that must not have effects

Status (14.12.2026): **design** (step 0 of [ROADMAP_FXML.md, phase 9](../ROADMAP_FXML.md#phase-9-code-at-design-time-and-at-run-time)). What is built is listed
under "Stand" at the end; everything above it is the decided design.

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
| `library` | loading native libraries and plugins at run time | core `__LibCall` (`Library.Load`) | at the call |
| `thread` | starting a fire thread, task or actor thread | the runtime (`fireThreadStart`) | at the start |
| `sleep` | blocking the program for a time: `Sleep` | `time` `Sleep` (a host native) | by native |
| `console` | reading the keyboard or stdin and steering the cursor and colours of a console | `console` 13, `__IOStdReadLine`, `__IOStdReadAll` | by native |
| `clipboard` | the clipboard and dragging data out of the program | bridge `__GRPHWinClipboard*` (9), `__GRPHWinStartDrag` | by native |
| `window` | creating a window; a policy may allow a **number** of them (`window=1`: the preview's own) | bridge `__GRPHWinCreate` | by native, counted |
| `device` | the hardware of the machine: serial devices, GPIO, I2C, SPI, USB, raw machine access | `devices` 25, `gpio` 18, `i2c` 17, `spi` 18, `usb` 14, `machine` 14, `x86` 7, `xms` 5, `dos` 3 | by native |
| `audio` | sound output and input | `audio` 23 | by native |
| `ai` | loading and running language models | `ai` 19 | by native |
| `unknown` | a native of a package that declares no category | third-party packages | by native |

The categories of the standard packages are in the manifests (below), the table is generated from them (`forge sandbox --list`). What has **no** category:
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
the program loads (`VmNative.cap`). The natives of the bridges (graphics, windows, reflection) and the core are classified in the VM's own tables
(`vm_natives.c`), where it binds them.

`io_allow` and `net_allow` stay what they are - the host decides per path and per host and port. The sandbox **is** such a host decision for `file-read`,
`file-write` and `network`: the VM's `io_allow` refuses write and delete bits while `file-write` is denied, `net_allow` refuses everything while `network`
is denied, and the refusal reaches the program as a `SandboxException` (the VM records "the sandbox said no" and raises that instead of the IOException the
library would give). A path policy of the host (a folder tree: "reads only below the project") is the open question at the end.

## The policy

A policy is a 32-bit mask of denied categories and a window limit. Text form (a **spec**), read left to right, starting from "nothing denied":

| item | meaning |
|---|---|
| `all` | every category denied (also `file-read`, `window`, `unknown`) |
| `none` | nothing denied |
| `design` | what the designer runs with: `all`, then `+file-read`, `+window` with `window=1` |
| `-category` | deny it (also `-window`: no window at all) |
| `+category` | allow it |
| `window=N` | allow N windows (N >= 0), the rest is denied |

`--sandbox=design,+device,+audio` is the designer with devices and sound. A name that is no category or preset is an error of the command line (exit 2). The
policy can only be set **before** the program starts and cannot be changed by it: the program has no native to read or relax it (it reads its own policy
with `Sandbox.Denies("file-write")`, a read only query of the prelude).

### How a host sets it

* `fire --sandbox=<spec> program.fbc` and `fire run --sandbox=<spec>`; the bare `--sandbox` of the generators ([GENERATORS.md](GENERATORS.md)) stays as it is: it
  loads **no** native library at all and adds `all`.
* The environment variable **`FIRE_SANDBOX=<spec>`**: read by the VM at start; `forge run`/`forge test` pass it on to the VM they start, `forge run --sandbox=<spec>`
  sets it for that run. A child process of the program inherits it (a sandboxed program that may not start processes does not get that far).
* libfirevm ([EMBED.md](EMBED.md)): `fire_vm_set_sandbox(spec)` before `fire_vm_run`.
* `UI.Host.HostView` has `Sandbox` (a spec, default ""): the environment of the program it starts. spark's design view sets it from the answer of serve.

### Presets and what a class asks for

The designer's policy is `design` plus what the classes it runs ask for with **`[DesignAllow "device", "audio"]`** before a class (the names are categories,
checked: an unknown name is `E4121`). Serve collects the attribute of the classes of the document and of the project (and the packages it uses) and sends the
spec back with the preview (`previewSandbox`). The circuit classes carry `[DesignAllow "device", "audio"]` (`Circuits.Circuit`, `UI.CircuitView`), so a circuit
view in a designer keeps its devices and its sound. A project setting is not needed for this and is not built.

## The exception

```fire
class SandboxException : Exception {
    public string Capability     // "file-write"
    public string Native         // "__IOFileDelete", "Sleep", "thread", or "" where the library refused a path
    construct(string message, string capability = "", string native = "") { ... }
}
```

The message names both: `The sandbox denies 'file-write' (native __IOFileDelete).` It is a plain `Exception` (not `AccessDeniedException`, which means a private member), so
`catch (Exception e)` of the program catches it - the program's own code can survive it - and a host that wants to know catches `SandboxException`. An exception that
nothing catches ends the program with the usual report; the designer sees that, and shows the class as a placeholder with `e.Message`.

## What it costs

The check is on the call path of imported natives (`vmCallImported`): `if (FIRE_UNLIKELY(g_vmDeny & e->capBit)) deny(e)` - the load of one global and a test with a bit
that is stored in the native's record; with no policy the global is 0. For the thread start and the library call the same test. The measurement (step 2) is in
"Stand".

## The native backend

A native build has no VM: its generated code calls the natives of the packages directly. The same policy can be built in (`FIRE_SANDBOX` read at start,
`fireThreadStart`, the library call and the host natives test the mask - all in `fire_rt.h`, shared with the VM), and the generator can emit the test before a native
call when the program is built with `--sandbox` (no cost without it). What is built is in "Stand".

## Open questions

* A **path policy** for `file-read` (the designer reads only below the project folder and the system's font and resource folders): the category allows all reads now, because
  the fonts, images and resources of a preview come from many folders; recommendation: leave it, the reads have no effect.
* **Hangs**: a constructor that waits on a channel or a task forever blocks the preview process although `sleep` is denied. The design view should stop the process after a time
  (spark: a limit of a few seconds for the preview, then the placeholder "did not end"); the sandbox has no clock of its own.
