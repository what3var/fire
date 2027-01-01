# Generators in a package

A **generator** is fire code that turns a file of a project into something the program needs: a **source generator** makes fire source from a text file (`colors.names` becomes a class),
a **resource converter** makes the bytes a program carries for a resource (`new Resource("note.rev")`). A library or package declares its generators in its project file;
forge finds them - in the solution or in the store - and runs them wherever it reads the file: in the build, in `#include`, for resources, in the analysis of the editor and in
`forge generate`. spark never generates anything itself; it asks forge, so the preview shows what the build will use.

This page is for the author of a package. The design, the protocol and the limits are in [GENERATORS.md](../spec/GENERATORS.md) (German); the commands in [forge](../tools/forge.md).

| Kind | The class implements | Input | Output |
| --- | --- | --- | --- |
| Source generator | `Forge.ISourceGenerator`: `string Generate(string path, string text, Forge.GeneratorContext ctx)` | the text of the file | fire source, in the place of the file |
| Resource converter | `Forge.IResourceConverter`: `byte[] Convert(string path, byte data[], Forge.GeneratorContext ctx)` | the bytes of the file | the bytes of the resource |

## A generator step by step

**1. The library.** A library project that references the package `fire-generator` (which brings `Forge.IGenerator`) and declares what its generators take:

```json
// Names/Names.fireproj
{
  "format": 1,
  "name": "Names",
  "type": "library",
  "references": [ { "package": "fire-generator" } ],
  "settings": { "version": "1.0.0", "description": "Lists of names as classes (a .names file)" },
  "generators": [
    { "files": ["*.names"], "output": "source", "class": "Names.Generator", "title": "List of names", "options": { "suffix": "Names" } },
    { "files": ["*.rev"], "output": "resource", "class": "Names.Reverse", "title": "Reversed bytes", "limits": { "timeout": 10 } }
  ]
}
```

**2. The classes.**

```fire
// Names/names.fire
#import "generator"

namespace Names {
    // colors.names: one name per line ("#" starts a comment) -> class ColorsNames { static string[] All() ... }
    class Generator : Forge.ISourceGenerator {
        public string[] Files() { return ["*.names"] }

        public string Generate(string path, string text, Forge.GeneratorContext ctx) {
            var names = new List<string>()
            int number = 0
            foreach (raw in text.Split("\n")) {
                number++
                string line = raw.Trim()
                if (line.Length == 0 || line.StartsWith("#")) { continue }
                if (line.Contains(" ")) { ctx.Error(number, raw.IndexOf(" ") + 1, "a name has no spaces: '" + line + "'") }
                else if (names.Contains(line)) { ctx.Warning(number, "'" + line + "' is there twice") }
                else { names.Add(line) }
            }
            if (names.Count == 0) { throw new Forge.GeneratorException("the file has no names") }
            string cls = ctx.Name.Substring(0, 1).ToUpper() + ctx.Name.Substring(1) + ctx.Option("suffix", "Names")
            var b = new StringBuilder()
            b.AppendLine("// made from " + ctx.FileName + " by Names.Generator")
            b.AppendLine("class " + cls + " {")
            b.AppendLine("    public static string[] All() { return [\"" + "\", \"".Join(names) + "\"] }")
            b.AppendLine("}")
            return b.ToString()
        }
    }

    // note.rev -> the bytes of the file, reversed: a resource converter
    class Reverse : Forge.IResourceConverter {
        public string[] Files() { return ["*.rev"] }

        public byte[] Convert(string path, byte data[], Forge.GeneratorContext ctx) {
            if (data.length == 0) { throw new Forge.GeneratorException("the file is empty") }
            var bytes = new byte[data.length]
            for (int i = 0; i < data.length; i++) { bytes[i] = data[data.length - 1 - i] }
            return bytes
        }
    }
}
```

**3. Use it.** A project that references the library gets the generator; its `colors.names` is a source file of the project like a `.fire` file (a project without `"files"` takes the
patterns of the generators of its libraries; one that lists its `files` has to list `colors.names` too):

```
App/App.fireproj     { "format": 1, "name": "App", "references": [ { "project": "../Names/Names.fireproj" } ] }
App/colors.names     red / green / # the last one / blue
App/note.rev         abc
App/main.fire
```

```fire fragment
foreach (c in ColorsNames.All()) { print(c) }       // red green blue
print(new Resource("note.rev").Text())                // cba
```

```
$ forge run App/App.fireproj
red
green
blue
cba
```

**4. Look at it.** `forge generators` lists the table - the built-in generators, those of installed packages, and those of the libraries of the project - and `forge generate` shows what one file becomes (a
resource goes to standard output as bytes, or with `-o file`; `--json` gives text or `base64` with the diagnostics):

```
$ forge generators App.fireproj
*.fxml                       source   built in (Markup (FXML))
*.biscuit                    source   built in (Schematic)
*.fdata                      source   built in (Data model)
*.gltf *.glb *.fblocks *.fmesh resource built in (Model)
*.names                      source   Names.Generator of Names (project)
$ forge generate colors.names
// made from colors.names by Names.Generator
class ColorsNames {
    public static string[] All() { return ["red", "green", "blue"] }
}
```

**5. Mistakes in the input** are diagnostics at a line (and column) of the input file - `GEN` with the file, in the error list of spark with a double click that opens the file - not a crash of the
generator. With `green blue` on line 2 and `red` twice:

```
$ forge generate colors.names
.../colors.names(2,6): error GEN: a name has no spaces: 'green blue'
.../colors.names(3): warning GEN: 'red' is there twice
.../colors.names(4): warning GEN: 'red' is there twice
$ forge run App/App.fireproj
.../colors.names(3): warning GEN: 'red' is there twice
colors.names: line 2: a name has no spaces: 'green blue' (column 6)
```

An error stops the build (exit code 2: a problem of the project) with the lines of the input; a warning goes on. `ctx.Error` and `ctx.Warning` report and let the generator go on, `throw new
Forge.GeneratorException(message, line, column)` ends it at once.

**6. Pack it, install it.** `forge install Names/Names.fireproj` (or `forge build`, then `ember install`) puts the package into the store ([building a package](building.md)); `generators` goes
into its `package.json` unchanged, and every project and script on the machine can use it - also a **single file** without a project, with `#include`:

```
$ forge install Names/Names.fireproj
Installed Names 1.0.0 (imports: Names).
$ cat main.fire
#include "colors.names"
print(ColorsNames.All().Length)
$ forge run main.fire
3
```

`ember list --json` shows `generators` (and `spark`) for each package, `forge generators --json` the table with `"installed": true` and `"package": "Names"`. `forge new` offers the templates a package brings in its
`templates/` folder ([templates](../tools/templates.md)): a package with a generator usually brings a template for its file type.

## The interface (`#import "generator"`)

```fire outline
namespace Forge {
    interface IGenerator { string[] Files() }                       // the patterns of the file names it takes
    interface ISourceGenerator : IGenerator { string Generate(string path, string text, GeneratorContext ctx) }
    interface IResourceConverter : IGenerator { byte[] Convert(string path, byte data[], GeneratorContext ctx) }
    class GeneratorContext { Path, FileName, Name, Project, Output, Options; Error/Warning(line[, column], message); Option(name, otherwise); HasErrors }
    class GeneratorException : Exception { Line, Column }           // a mistake of the input at a line
}
```

`ctx.Path` is the full path of the input, `ctx.FileName` its name (`colors.names`), `ctx.Name` without the extension (`colors`), `ctx.Project` the name of the project the file belongs to (the nearest `.fireproj`
above it, empty when there is none), `ctx.Output` is `"source"` or `"resource"`. `ctx.Option(name, otherwise)` reads an entry of `options`, always as a text. A generator that is given a file it does not take
reports it. `Files()` must agree with the `files` of the declaration: forge reads the declaration without running any code, the generator checks the file against its own patterns.

**The output must depend on the input alone** - the text or bytes, `ctx.Path`, the project and the options: forge keeps the result under the hash of them (below), so a generator that reads the clock or
a random number would get the old result back.

## The declaration

`generators` is a list at the top level of the project file of a **library** (a program project has none) and of the `package.json`:

| Field | Needed | Rule |
| --- | --- | --- |
| `class` | yes | the class as it is written from outside (`Names.Generator`) |
| `files` | yes | patterns of file names (`*`, `?`, no `/`, case does not matter); a pattern once per package |
| `output` | no | `source` (the default) or `resource` |
| `extension` | no | what the output is (`.f3d`), with the dot - for `forge generate -o` and spark |
| `title` | no | for lists |
| `import` | no | the import of the package that has the class (default: the first of the package; a project: its own) |
| `options` | no | an object of texts, numbers and true/false; the generator gets them as texts |
| `limits` | no | `{"timeout": seconds, "memory": MB, "output": MB}`, whole numbers from 1 up to 3600, 65536 and 4096 |

The built-in generators come first: a package cannot take over `.fxml`. The declaration is checked when the project is loaded (a problem of the project - the build stops), when it is packed and by
`ember forge` and `ember install`, with the same messages (`generators[0]: 'class' must name the class of the generator ('Fsm.Generator').`; the cases `tests/ide/manifest-check`). The entry **`spark`**
of the same file (editors, commands, new-file templates, settings) is read and checked the same way and used by spark only: [spark.api](../spark/API.md#the-description-of-an-extension).

## Where generators run, and what is kept

| Where | What |
| --- | --- |
| `#include "x.names"` | the generated source in place of the line; the lines after it are those of the file ([FORGE_C.md](../spec/FORGE_C.md#zeilen-nach-include-29112026)); an error of the input names **the input file** and its line |
| the files of a project | a `.names` file is a source like `.fxml`; the errors are those of the plan |
| `new Resource("x.rev")` | the bytes the converter makes, not the file |
| `forge serve` (spark) | the same ways in the analysis; `forge generate` with the unsaved text for the preview, 400 ms after the last change |
| `forge generate <file>` | for one file - the built-in ones too; exit code 1 for an error |

For each generator forge writes a small program into a cache (`FIRE_GENERATOR_CACHE`, default `<LocalApplicationData>/fire/cache/generators`), translates it **once** to bytecode - it changes with the
sources of the library, the declaration and the installed packages - and starts it as a process, `fire --sandbox`, per file that is not in the cache. The **result** (ok, the diagnostics, the bytes) is
kept by the hash of program, request and input in `obj/generated/<hash>.gen` of the project of the file (without a project in `results/` of the cache): the second build, an undo, the editor after the build - no
process. `FIRE_GENERATORS=off` runs none of the generators of packages (the built-in ones still run; an `#include "x.names"` is then read as plain fire source, which is an error).

## What a generator may not do

A generator computes; it has its input, its context and nothing else. forge refuses it at translation when it imports a package with natives (`io`, `net`, `process`, ...), uses graphics, or embeds files
(`new Resource` of a file of the machine) - the message names the reason (`the generator EvilIo.Peek of 'evilio' cannot be used: it imports 'io', a package with natives of its own`). The process runs with an
empty environment in an empty folder, `Library.Load` fails, files cannot grow, and on Linux there is no network (`PR_SET_NO_NEW_PRIVS`, a namespace without interfaces where the kernel allows it); on Windows a
job object limits memory, processes and CPU time. There are limits of **time** (60 s), **memory** (1024 MB) and **output** (64 MB), set by `limits` in the declaration and, above it, `FIRE_GENERATOR_TIMEOUT`,
`FIRE_GENERATOR_MEMORY`, `FIRE_GENERATOR_OUTPUT` (never more than 3600 s, 65536 MB, 4096 MB); a limit that is hit is a diagnostic naming the generator, the limit and how to change it
(`the generator Evil.Loop (evil) did not end within 5 s - the limit 'limits.timeout' of its declaration or FIRE_GENERATOR_TIMEOUT`). Details and the open points (Windows without an AppContainer, seccomp):
[GENERATORS.md](../spec/GENERATORS.md#die-sandbox).

## The built-in generators

| Files | Make | See |
| --- | --- | --- |
| `*.fxml` | the classes of a window or a view, `Name` + `NameBase` ([markup](../ui/markup.md)) | `forge ui`, `forge generate` |
| `*.biscuit` | the script of a schematic ([circuits](../circuits/README.md)) | `forge biscuit` |
| `*.fdata` | the code of a data model ([data designer](../data/designer.md)) | `forge fdata` |
| `*.gltf *.glb *.fblocks *.fmesh` | a model for a resource, `.f3d` | `new Resource("x.gltf")` |

The markup generator knows the elements from the classes marked `[Markup]`: the ones of the `ui` packages, and, in a project that references the package, those of **your** package - a `[Markup]` class in the prelude
of one of its imports is an element of the project's markup (`<g:Gauge/>` with a prefix for its namespace; `tests/ide/markup-package-classes`, [markup](../ui/markup.md)). That makes a package a source of elements without a
generator of its own; a generator is for file types that are not markup.

## What was checked, and what was not

The sample of this page - the library `Names`, `colors.names`, `note.rev`, the program `App`, `forge generators`, `forge generate` (text, `--json`, a resource), the errors and warnings with their lines, `forge install`
and a loose script with `#include`, `FIRE_GENERATORS=off`, a project that lists its `files` - was run with the forge of this repository on Linux x64. The conformance cases `generator-build`, `generator-installed`,
`generator-sandbox` and `manifest-check` (which run the same things with the sample package `tests/ide/fsm`, the sandbox with its limits, and ember's check of the declaration) passed there; the sandbox messages quoted above
are from `generator-sandbox`. Not confirmed: the `[Markup]` elements of a package in markup (`tests/ide/markup-package-classes` did not pass in the test distribution used here - its store of links could not install the standard
packages; the text follows [ROADMAP_FXML.md](../ROADMAP_FXML.md#stand-phase-7b-installed-packages-in-the-markup-context-13122026) and was not run); the sandbox on Windows and macOS; the preview in spark; `ember install` of a package with a generator
from a registry.
