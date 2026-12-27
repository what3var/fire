# Building a package

A **package** is a zip file, `Name-1.2.3.fpk`: a `package.json` (name, version, the imports the package brings, what they need) and the fire files - and C or C++
for natives - of those imports. Anyone who installs it can `#import` what it brings ([Packages and ember](README.md)). There are two ways to make one:

| Way | For | Command |
| --- | --- | --- |
| **A library project** (`"type": "library"`) | code in fire - the usual way; also with [natives in C](natives.md) in the project's `native/` folder | `forge build Lib.fireproj` |
| **A description** (`package.json`) | files that are not a project, several imports in one package, sources somewhere else | `ember forge package.json` |

A library project is the better start: the same code is a project of your solution while you work on it and a package when you hand it out, and the compiler checks
it before it is packed ([a library step by step](../libraries/building.md)).

## From a library project

```json
// Shapes/Shapes.fireproj
{
  "format": 1,
  "name": "Shapes",
  "type": "library",
  "settings": { "version": "1.0.0", "description": "Areas of simple shapes", "author": "me", "license": "MIT" }
}
```

`forge build` on a library project does not make a program but the package. The compiler checks the library first (a library has no entry point; an error
stops the pack), then writes the package file into the folder `out/` of the project:

```
$ forge build Shapes/Shapes.fireproj
.../Shapes/out/Shapes-1.0.0.fpk (package, import "Shapes")
$ forge build Shapes/Shapes.fireproj -o dist          # -o is the folder for the package file
.../dist/Shapes-1.0.0.fpk (package, import "Shapes")
```

`out/json/Shapes-1.0.0.json` is the description the package was made from, with the absolute paths of this machine (its prelude is a file of the build's `obj` folder, which is
cleaned up, so it is something to read, not something to build from again). A library of a solution is built with `forge build All.firesln -p Shapes` (`forge install` takes `-p`
too); without `-p` the start project is built (a program for `build`, and `forge install` refuses it: `'App' is a program: only a library is installed`).

**What goes in.** `package.json` is made from the project:

* the **name** is the project's name; the **import** is the setting `import` (default the name; a character a name cannot have is changed, dots stay);
* the **version** is `settings.version` (its first three numbers); `description`, `author` and `license` are the settings of the project, else those of the solution;
* the files of the project become the *prelude* of the import - one file, `Shapes/Shapes.fire`: the files in order, the `#include`s inlined, the `#import` lines taken out;
* what `native` lists (sources, headers, link libraries, `units`) goes in as it is;
* the folder `templates/` goes in as well, and `forge new` offers it ([templates](../tools/templates.md));
* **not** in the package: the folder `testing/` (the tests of the library: `forge test Shapes/Shapes.fireproj`, [testing](../tools/testing.md)), `out/`, `obj/` and `pub/`.

The entries of the file above, `unzip -l dist/Shapes-1.0.0.fpk`:

```
  package.json
  Shapes/Shapes.fire
```

and its `package.json`:

```json
{
  "format": 1,
  "name": "Shapes",
  "version": "1.0.0",
  "author": "me",
  "description": "Areas of simple shapes",
  "license": "MIT",
  "homepage": "",
  "dependencies": [],
  "imports": [
    { "name": "Shapes", "standard": false, "prelude": "Shapes/Shapes.fire", "requires": [] }
  ]
}
```

**What it needs.** An `#import` in the library's files and a `references` entry (`{ "package": ... }` or `{ "project": ... }`) become requirements of the package: a library that
`#import`s `Base` (a package) and `time` has `"requires": ["Base", "time"]` in its import and `"dependencies": ["Base", "fire-time"]` - the names of the packages,
which `ember install` fetches along with it. `forge install` fetches nothing (below). An `#import` that is neither a standard import, nor brought by an installed package, nor by a referenced project is an
error of the pack (`E2000: 'nothing' is not a known extension (installed packages: ...)`).

**A package with natives or generators** carries them too: `native` in the project file is copied into the import (the C or C++ sources and the settings, [natives](natives.md)),
`generators` and `spark` go into the top level of `package.json` ([generators](generators.md)). The libraries that the VM loads for the natives are built on the machine of the
user on first use and kept in the store: for a library `Calc` with the C native file `calc.h`, `Packages/Calc/lib/linux-x64/libfire_pkg_calc_calc.so` (with a `.runtime` file next to it).
The package file carries the sources (`Calc/calc.h` beside `Calc/Calc.fire`), not the library.

## The version

`settings.version` is `major.minor.patch` (a fourth number, the build, is allowed; the package takes the first three: `Name-1.2.3.fpk`). It is what `ember` compares. Raising it
by hand before every release is easy to forget, so a project can do it: **`"versionAutoIncrement": "patch"`** (or `"build"`) in `settings` raises the number when the project is packed
or installed, and writes it into the project file - comments and layout of the file stay ([The version](../tools/projects.md#the-version) has the rules). A run, shown with `patch`
and a project at `1.0.0`:

```
$ forge build Shapes/Shapes.fireproj
.../Shapes/out/Shapes-1.0.1.fpk (package, import "Shapes")
Shapes: version 1.0.1 (versionAutoIncrement)
$ forge build Shapes/Shapes.fireproj
.../Shapes/out/Shapes-1.0.2.fpk (package, import "Shapes")
```

With `patch` the package carries the **new** number, and the project file says the same; with `build` the package keeps its version and only the fourth number of the project grows. A pack
that fails changes nothing. `forge install x.fpk` of a finished package file raises nothing.

## Installing: `forge install`

```
$ forge install Shapes/Shapes.fireproj          # a library project (or a solution with -p, or a folder with one project)
Installed Shapes 1.0.0 (imports: Shapes).
$ forge install dist/Shapes-1.0.0.fpk           # a package file, as it is
```

A library is checked, packed into a folder of its own and put into the store as one step - what `forge build <library> -o <folder>` and `ember install <file>.fpk` were in two;
`-o <folder>` keeps the package file there. A package file that is already installed is replaced. What the package needs and the store lacks is a `warning:` (forge fetches no
packages; `ember install <name>` does). The exit code is 0 for installed, 1 for not installed (the code does not compile, the file is no package, a program was named), 2 for a wrong
command line or a path that is not there. All options and messages: [forge](../tools/forge.md) ("forge install"), [errors](../tools/errors.md#messages-without-a-code).

A program now uses it, without the project:

```fire fragment
#import "Shapes"
print(new Shapes.Square(3.0).Area())     // 9
```

Packed or not, the same source compiles: a project of the solution and its installed package are interchangeable ([projects](../tools/projects.md): "References").
spark does the same with *Project > Install Library*, *Tools > Install Package File (.fpk)...* and *Install Changed Packages of the Solution*.

## The package store

Installed packages live **for the machine**, in the folder `Packages/` next to forge (and `ember`) - `FIRE_PACKAGES` names another one; every build, run and test uses the store it finds
([forge](../tools/forge.md#environment-variables)).

```
Packages/
  Shapes/                    one folder per package, named like the package
    package.json
    Shapes/Shapes.fire       the prelude of each import
    lib/linux-x64/           libraries built for the VM (a package with natives), by platform
  fire-time/ ...             the standard packages: fire-<name>
  .source-stamps.json        the fingerprint of every package that came from a project folder
  .runtime-stamp             the runtime the libraries of the store were checked with
  .source-files              what the files of the standard packages looked like when they were hashed last
  .source-lock               one install at a time
```

* `.source-stamps.json` maps a package name to a hash of the folder of its project when it was installed from one (`forge install <project>`, `install-standard`). Compared with the folder
  later, it tells **which libraries of a solution changed since they were installed** - spark's *Install Changed Packages*. Installing a package file takes the mark away, because
  the store now has what the file says, not what the folder says.
* `.source-files` saves forge the hashing of every standard package at every start: a project whose files all have the same path, size, times and inode as when they were hashed takes its
  hash from there. A file changed within the last seconds before that hashing, or with a time in the future, is always hashed again, and on Windows every project is (a file's times do not
  prove there that it is the same). The file can be deleted at any time.
* `.runtime-stamp` remembers the runtime (`fire_rt.h`, the ABI, the platform package) the libraries in `lib/` were built against. When forge brings another runtime, it removes the libraries
  that do not fit (`Removed the outdated library ...`) and uses the prebuilt ones where they fit ([packages](README.md): "After an update of fire").
* Packages that do not come from a library project (`ember install name`, from a source or from GitHub) have a `package.json` and files only; `ember-lock.json` records the ones from GitHub.

### The standard packages

`graphics`, `io`, `time`, `ui` and the other libraries that come with fire are library projects too - `packages/` in the repository, `Source/` next to forge in an installation. **`forge install-standard`**
packs and installs every project of `Source/Packages.firesln` that is not in the store or whose folder changed (the ones another one imports first). forge, `ember` and spark run it on
their way, so a normal user never types it; a developer of the standard libraries does, after a change ([Packages and ember](README.md): "Changing a standard library"). On an empty store:

```
$ forge install-standard
Installing the standard package fire-graphics 1.0.0 from graphics...
Installing the standard package fire-windows 1.0.0 from windows...
...
```

and a second run, with nothing changed, prints nothing: the stamps say that everything is there. The standard packages are told apart by the content of their sources, not by the number
(most of them say `1.0.0`).

## A package that is older than the code using it: `E6003`

A program is checked together with everything it uses, but a library or package that was built earlier is not checked again. When an installed package is older than the library that
uses it, the library calls a member the installed one does not have, and the build ends with **`E6003`** instead of a crash at run time ([the link check](../tools/errors.md#the-link-check-e6003)).
An example - `Base` installed without a member `Weight`, `Kit` (a library project of the solution) uses it:

```
$ forge run App/App.fireproj
Kit/kit.fire(2): error E6003: 'Kit' uses the field or property 'Weight' of 'Base.Thing' (module Base), which this version of Base does not have - the installed package is probably older than the source it was built against: run 'forge install <folder>' with the current package
```

The way out is in the message: install the package that matches the source - `forge install Base/Base.fireproj` for a library you have, `forge install-standard` for a standard package (the
message then says that the `Source/` folder next to forge can be older than your checkout). After that the same program runs.

## From a description: `ember forge`

The other way starts from a `package.json` you write (or `ember create` writes): the fire files, the C++ sources and the libraries are named in it, with absolute paths or relative to the
file. `ember` is a fire program (`tools/ember`) that is put next to forge:

```
ember create pkg.json            a description with example values, and the example files (mathkit: a class in fire and a C++ native)
ember blank pkg.json             the same with every field empty
ember forge pkg.json -o out      builds out/mathkit-1.0.0.fpk; the description with absolute paths is kept in out/json/
ember install out/mathkit-1.0.0.fpk
```

`ember forge` checks the description with the same rules as forge does for a project - the `generators` and `spark` entries, the names, the natives, the build order of the sources
([generators](generators.md); `tests/ide/manifest-check` runs both and compares the messages). It stops with `The package description has problems:` and a line for each, for example a prelude
that does not exist.

## Publishing

The `.fpk` is what you hand out: as a release of a repository (`ember install github:owner/repo`), in a folder with an `index.json` (`ember index`) or in the registry of the website
([Packages and ember](README.md): "Publishing"). Put a `README.md` and the licence next to the project file or the description (`LICENSE`, `NOTICE`) - they go into the root of the package.
A package needs a `license` that allows passing it on; names that start with `fire-` and the names of the standard imports are reserved.

## What was checked, and what was not

Every command and output on this page was run with the forge of this repository (a distribution without `Source/`, a store of its own, `FIRE_PACKAGES`): `forge build` of a library
(with and without `-o`, from a project and from a solution with `-p`, with `versionAutoIncrement: "patch"`, a library with a C native, an `#import` of nothing), `forge install` of a project, `forge test`, `forge install-standard` on an empty store (62 packages), the use of the
installed package by a program, the `E6003` example, the contents of the `.fpk` and its `package.json`, and `ember create`, `ember forge`, `ember install` and `ember list` (ember run as
`forge run tools/ember/ember.fireproj`, not built as a program). The conformance cases `install-package` and `manifest-check` (`forge conformance ide`) passed there and cover the same ground.
Not run for this page: the installs from the web and from GitHub (described in [Packages and ember](README.md)), the spark menu items named above, packages for Windows and macOS, and a package
whose libraries are built from C on first use (see [natives](natives.md)).
