# script: fire scripts in your program

`#import "script"` lets a fire program compile and run **other fire programs** - scripts - while it runs: a plug-in language for your tool, a calculation the user writes, test
programs that are made on the fly. The script is translated by the compiler ([forge](forge.md)), runs to its end in this process, and what it did comes back as data: what it printed,
its exit code, and the exception nobody in it caught. The same in the VM and in a native build.

```fire
#import "script"

var script = Scripting.Script.FromSource("print(\"hello \" + Environment.Args[0])", "hello.fire")
var result = script.Run(["world"])
print(result.Output)                      // hello world
```

A script is an ordinary fire program (a file, with `#import`, classes, `terminate(code)`); `Environment.Args` is what you pass to `Run`. Two scripts side by side share nothing - no globals, no
classes, no objects of the host; what crosses is text and bytes.

## The interface

| Call or type | What it is |
| --- | --- |
| `Scripting.Script.FromSource(source, name = "script.fire", mode = Forge.Mode.Default)` | translates the text as the file `name` (its folder decides `#include` and resources); throws `Scripting.CompileException` when it has errors |
| `Scripting.Script.FromFile(path, mode = Forge.Mode.Default)` | the same for a `.fire` file or a project (`.fireproj`, `.firesln`: the project to run); a relative path is the host's working folder; the same `Scripting.CompileException` |
| `Scripting.Script.Available()`, `Scripting.Script.LoadError()` | whether **libfirevm** can be loaded (else `LoadError()` says why - the text of the `Scripting.ScriptHostException` that a run would throw; empty when it can) |
| `script.Run(args)` | runs the script to its end with `args` (a `string[]`; none: empty) as `Environment.Args`; throws `Scripting.ScriptException` when the script ends with an exception nothing caught, or with an error of the runtime |
| `script.Execute(args)` | the same, but nothing is thrown for what the script did - the result says how it ended (the host goes on) |
| `Scripting.ScriptResult` | `Status`, `ExitCode`, `Output` and `Errors` (what the script wrote to its standard and its error output), `ExceptionType`, `ExceptionMessage`, `StackTrace` (of an exception nothing caught), `Succeeded()` |
| `Scripting.Status` | `Ended`, `Exception`, `Error` (an error of the runtime), `Terminated` (`terminate(code)` was called), `NotLoaded` (the VM could not be loaded: a `Scripting.ScriptHostException`) |
| `Scripting.CompileException` | `Compilation` - the `Forge.Compilation` with `Errors` (each `Code`, `Line`, `Message`) and `Report()` ([forge](forge.md)) |
| `Scripting.ScriptException` | `Type`, `ScriptMessage`, `ScriptStackTrace`, and `Result` |

`ExitCode` is what the program `fire` would end with: 0, 1 for an exception or an error, the code of `terminate(code)`. `mode` is `Forge.Mode.Default`, `Debug`, `Release` or `Performance`, as `-m` of
forge. A script that was translated once can be run again and again with other arguments - nothing of an earlier run is left. Only **one script runs at a time** in a process; a second
`Run` (from another thread) waits.

```fire
var bad = Scripting.Script.FromSource("throw new ArgumentException(\"bad input\")\n")

var r = bad.Execute()                       // Exception 1 ArgumentException: bad input
print(r.Status + " " + r.ExitCode + " " + r.ExceptionType + ": " + r.ExceptionMessage)

try { bad.Run() } catch (Scripting.ScriptException e) { print(e.Type + " / " + e.ScriptMessage) }
                                            // ArgumentException / bad input

var t = Scripting.Script.FromSource("print(1)\nterminate(7)\n").Execute()
print(t.Status + " " + t.ExitCode + " " + t.Output.Trim())      // Terminated 7 1
```

A script that does not translate is the same kind of data: the first error of a script with an unknown import reads `'nothing' is not a known extension (installed packages: ...)`, with the
code (`E2000` here, `E4022` for an unknown name), line and message in `e.Compilation.Errors[i]`.

A script in a file, and a host that asks first whether it can run scripts at all (`hello_script.fire` is `print("hello " + Environment.Args[0])` and `terminate(3)`):

```fire
#import "script"

if (!Scripting.Script.Available()) {
    print("no scripts here: " + Scripting.Script.LoadError())
    terminate(1)
}
var script = Scripting.Script.FromFile("hello_script.fire")
var result = script.Execute(["world"])
print(result.Status + " " + result.ExitCode + " " + result.Output.Trim())      // Terminated 3 hello world
```

`Available()` loads libfirevm on its first call (the first run would do it anyway) and translates nothing, so it says nothing about the compiler - that is `Forge.Compiler.Available()` ([forge](forge.md)). `LoadError()` is the empty text when the library can be used.

## What a script can import

A script is translated by the same compiler as any program, so **`#import` finds what the compiler finds**: the libraries that come with fire (`io`, `time`, `json`, ...), the packages
installed in the store (`Packages/` next to forge, or `FIRE_PACKAGES`), and nothing else - there is no search path in the script. The libraries that packages with natives need for the VM
are those of the store; the translation hands their folders to the VM that runs the script (`Compilation.PackagePath`). So a script can use a package of your own as well as a standard one:

```fire
var shapes = Scripting.Script.FromSource("#import \"Shapes\"\nprint(new Shapes.Square(3.0).Area())\n")
print(shapes.Run().Output)                  // 9    (Shapes: from a library project, see building a package)
var calc = Scripting.Script.FromSource("#import \"Calc\"\nprint(Calc.M.Add(40, 2))\n")
print(calc.Run().Output)                    // 42   (Calc: a package with a native function in C)
```

What it does **not** see is what the host imported: a script has its own program and its own `#import`s. An import that is not installed is a compile error of the script (above); for a standard
library whose package is missing from the store the message says so - `The standard package 'fire-testing' for #import "testing" is not installed (start ember or spark once, or ember install
fire-testing)`. Installing packages: [building a package](building.md), [Packages and ember](README.md).

## What is behind it

`script` is a small package of fire code on top of [forge](forge.md) (`Forge.Compiler` translates) and a native bridge that loads **libfirevm** - the VM in C (`native/vm`) as a shared library with a
runtime of its own, hidden symbols and a clean state after every run ([EMBED.md](../spec/EMBED.md): `fire_vm_run` of `native/abi/fire_embed.h`). Because the VM is a library with its own runtime,
the same program works in the VM and in a native build, and a script never shares memory with the host. The host's output and the script's do not mix: the script's `print` goes into `Output`.

* **libfirevm** is built by forge for the machine (`forge build-embed <folder>`, or on its own for a program that imports `script`: about 75 seconds the first time, then cached) and found next to forge, in
  `FIRE_EMBED_PATH`, in the folders of `FIRE_PKG_PATH`, in the folder of the package library or next to the running program. A packed VM program that imports `script` carries it. A **native**
  program finds it only on the machine forge built it for ([EMBED.md](../spec/EMBED.md): "Offen"); `script` for another target needs libfirevm for that target.
* **The compiler** inside the program finds its tables (`native/tables`), the store and `native/` as forge does: `FIRE_TABLES`, `FIRE_PACKAGES`, `FIRE_NATIVE_ROOT`, else next to the program (a
  distribution of `forge package-dist`: `native/tables`, `Packages/`, `native/`).
* **A child process instead?** A script could run as a child `fire` instead; the package runs it in the process because the exception arrives as data (class, message, stack trace) and because it checks
  the embedding interface itself. The price: a script that never ends or crashes holds the host - there is **no abort and no time limit**, and no standard input for the script. A child process
  is the way for those (the generators of packages run that way: [generators](generators.md)).

## What was checked, and what was not

Run for this page, with the forge of this repository on Linux x64 (`packages/script/testing`, and the programs above as a host in the VM): the seven tests of `script` pass (`forge test packages/script/script.fireproj`,
with `FIRE_TABLES` and `FIRE_NATIVE_ROOT` set as above - without them the embedded compiler says `cannot read the prelude './prelude.fire'`, because the library lives in the store, not next to forge), `Run`
and `Execute` with arguments, an exception, `terminate(7)`, a runtime error (`Array index 5 out of range`), a script with a syntax or import error, and scripts that import a package from a project
(`Shapes`) and one with a C native (`Calc`). The C host program of EMBED.md and the claims about threads, `exit`, shared state and the sizes are that document's.

The same host program built **native** (`forge build host.fire --engine native -o host`, gcc, the compile of libforge into it took about 2.5 minutes) printed the same lines; started by hand it needed
`FIRE_EMBED_PATH` (the folder with `libfirevm.so`, here the one next to forge) - `forge run` sets that for the program, a program you start yourself does not have it, and says `libfirevm.so was not found
(FIRE_EMBED_PATH, ...)`.

Not checked: Windows and macOS (EMBED.md lists them as unchecked: the capture of the script's output uses `fopencookie` on Linux), a packed VM program that imports `script` (EMBED.md says it carries
libfirevm), the time of the first libfirevm build.
