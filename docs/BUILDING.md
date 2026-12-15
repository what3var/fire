# Building fire

fire is C (forge, the compiler: `native/forge`; the VM `fire`: `native/vm`; the runtime and the platforms: `native/`) and fire (spark, the editor:
`tools/spark`; ember, the package manager: `tools/ember`; the assistant: `tools/assistant`). Building it needs a C compiler and nothing else - no .NET:

| Where | How | Needs |
| --- | --- | --- |
| Windows | `build.bat` in the folder of the repository | [w64devkit](https://github.com/skeeto/w64devkit) in `C:\Program Files\spark\Toolchains\w64devkit` (or `W64DEVKIT`) |
| Linux, macOS | `make` in the folder of the repository | `cc` (gcc or clang), `make`, `tar` |

Both make the same folder, `out/spark/` - spark built natively with everything it needs next to it ([what is in it](#the-output-folder)); it is what
`setup-fire.iss` packs. The C# solution `fire.sln` (the C# spark) still builds the way it did ([below](#the-c-solution-firesln)).

## Building with build.bat

```
build.bat                     everything into out\spark\
build.bat --quick             spark built with --quick (-O0: quicker, for trying it out)
build.bat --out D:\spark      another output folder (its work files go to D:\spark.build)
build.bat clean               out\spark and out\spark.build removed (with --out: that folder)
```

`build.bat` expects w64devkit in `C:\Program Files\spark\Toolchains\w64devkit` - the folder where an installed spark keeps its portable toolchains
(Tools > Options > Toolchains downloads w64devkit there) - or in the folder the variable `W64DEVKIT` names (`set "W64DEVKIT=C:\w64devkit"`). Without its
`gcc.exe` it stops and says so. It puts w64devkit's `bin` first on the `PATH`, so forge-c is compiled with its gcc (`-O2 -fwrapv -static`) and forge finds
the same gcc (and windres) when it builds the VM, `Prebuilt/` and spark; spark is built with `--toolchain gcc`. (forge looks in the well-known folders
`C:\w64devkit`, `%USERPROFILE%\w64devkit` and MSYS2 before the `PATH`, and a compiler chosen in a user's `toolchain.json` (`%APPDATA%\fire`) comes first -
on a machine with another of these, the VM and `Prebuilt/` may be built with that one.) Every run makes the output folder fresh and builds everything again;
the standard packages forge installs on the way are kept in `<out>.build\Packages` between runs. Each step stops the script with `step <n> failed`.

## Building with make

```
make                          everything into out/spark/
make QUICK=1                  spark built with --quick (-O0)
make OUT=/tmp/spark           another output folder (its work files go to /tmp/spark.build; BUILD=<folder> names another)
make CC=clang                 the C compiler of forge-c
make forge-c | dist | ember | spark | files | clean
```

`make` builds a step again only when something it is made of changed: forge-c when a file of `native/forge` (or the tables, `native/base`, `native/abi`,
the deflater of `packages/compression`) changed, the folder of forge when forge-c, `native/`, `packages/`, `templates/` or `samples/` changed, ember when
`tools/ember` changed, spark when `tools/spark` changed or `QUICK` is another, the copied files when theirs changed. `make -j` runs ember, spark and the
copies side by side. forge finds its compilers for the VM, `Prebuilt/` and spark itself (gcc or clang on the `PATH`). `FIRE_BUILD_JOBS` (the parallel
compiles of a native build) is passed through as it is. `FIRE_BUILD_TIMES` is `1` in both scripts unless it is set: forge writes the time of each phase and
each compiler as `[build-times] what: N ms` (`FIRE_BUILD_TIMES=0` turns it off) - it shows which units of the long step 4 set the pace.

## The output folder

The steps of both scripts, and what they put into the output folder `<out>`:

| # | Step | What it does | Into `<out>` |
| --- | --- | --- | --- |
| 1 | forge-c | `native/forge/forge.c` (one C file) compiled with the C compiler | `<out>.build/forge-c[.exe]` (not into `<out>`) |
| 2 | dist | `forge-c package-dist <out>` | forge, `fire` and its five width variants, `native/`, `Source/` (the standard packages), `Templates/` (`templates/`), `Samples/` (`samples/`), `Prebuilt/` (the libraries of the standard packages for this machine), libforge/libfirevm, `Packages/` |
| 3 | ember | `forge build tools/ember/ember.fireproj` | `ember[.exe]` |
| 4 | spark | `forge build tools/spark/app/spark.fireproj --engine native [--quick]` | `spark[.exe]` |
| 5 | files | copies | `ext/` and `api/` (`tools/spark/ext`, `tools/spark/api` without `bin`, `obj`, `testing`: the extensions as sources - the plugins among them are built on the machine when they are first needed), `docs/` (without `ROADMAP*.md`: Help > Documentation), `Assistant/assistant.fire` (`tools/assistant`: Tools > Assistant) |

spark is built for the machine it is built on. Its native build is the long step - from minutes to most of an hour, by the machine and `FIRE_BUILD_JOBS`
(one job on a busy machine with 4 cores: about 55 minutes; `--quick`/`QUICK=1` is much quicker) -, step 2 takes about ten minutes (the six VMs and the
libraries of the standard packages). The folder is the same one `dotnet publish` of the C# spark made as `spark-fire/` ([Publishing](#publishing)).

## The C# solution (fire.sln)

The C# spark (`src/fire.Editor`) and its tests (`src/fire.Testing`) are built by the solution `fire.sln`, in this order:

| # | Project | What it builds | Into |
| --- | --- | --- | --- |
| 1 | `src/forge-c` | forge-c from `native/forge/forge.c` (one C file) with the C compiler of the machine | `src/forge-c/bin/forge-c[.exe]` |
| 2 | `src/ember` | `forge-c package-dist`: forge, `fire` and its five width variants, `native/`, `Source/` (the standard packages), `Prebuilt/` (their libraries for this machine), libforge/libfirevm; then ember (`forge build tools/ember/ember.fireproj`) | `src/ember/bin/dist/` |
| 3 | spark (`src/fire.Editor`), `src/fire.Testing`, the other C# projects | spark, which copies the folder of step 2 next to itself (`src/ForgeDist.targets`) | `src/fire.Editor/bin/<config>/net10.0/` |

spark depends on `src/ember` (a `ProjectReference` without an assembly), `src/ember` on `src/forge-c`, so the order holds for a build of the solution, of
spark alone and in Visual Studio. Steps 1 and 2 are incremental: forge-c is compiled again only when a source of `native/forge` (or the tables, `native/base`,
`native/abi`) changed, the folder of step 2 only when forge-c, `native/`, `packages/` or `tools/ember` changed - a second build skips both. The first build of
step 2 takes a few minutes (it compiles the six VMs and the libraries of the standard packages). The icons and images of the C# spark are in
`images/old-icons` (its project links them in under their old names).

### Publishing

`dotnet publish src/fire.Editor/fire.Editor.csproj -p:PublishProfile=FolderProfile` (Visual Studio: fire.Editor > Publish > FolderProfile; `publish.cmd`) makes two folders
side by side in the publish folder (`src/fire.Editor/bin/publish/`, or the `PublishDir` given), `src/SparkFire.targets`:

| Folder | What it holds |
| --- | --- |
| `spark-sharp/` | the C# spark as before: spark self-contained with forge, `fire`, ember, `native/`, `Source/`, `Prebuilt/`, Help and Assistant - what `setup-sharp.iss` packs |
| `spark-fire/` | the same as `out/spark/` of `build.bat` and `make` ([The output folder](#the-output-folder)); `setup-fire.iss` packs `out\spark\` (`iscc /DSparkOut=<folder>`: another) |

The fire spark is built for the machine that publishes: a publish for another system (`-r` of another OS or architecture) leaves `spark-fire/` out with a
warning. Its native build takes a few minutes; `-p:SparkFireQuick=true` builds it with `--quick` (-O0) to try the publish quickly.

### Building on Windows with Visual Studio

Prerequisites:

- **Visual Studio 2022 or later** with the workloads **".NET desktop development"** (spark, .NET 10) and **"Desktop development with C++"** (MSVC, for forge-c,
  the VM and the libraries of the packages);
- or, instead of the C++ workload, **[w64devkit](https://github.com/skeeto/w64devkit)** (gcc of MinGW) unpacked to `C:\w64devkit` (or `%USERPROFILE%\w64devkit`,
  or with its `bin` on the `PATH`); MSYS2 (`C:\msys64\ucrt64`, `C:\msys64\mingw64`) works too.

Open `fire.sln` and press *Build* (or run `msbuild fire.sln` / `dotnet build fire.sln`). Nothing else is needed: there is no developer prompt to open and no
compiler to name. The compiler of forge-c is, in this order:

1. `FireCC` when it is given (`-p:FireCC=C:\path\to\gcc.exe`; `cl`/`clang-cl` get the options of MSVC, anything else those of gcc);
2. MSVC of a developer prompt (`VCToolsInstallDir` and `INCLUDE` set);
3. the newest Visual Studio with the C++ tools, found with `vswhere` (in the folder of the Visual Studio Installer); the build runs its `vcvars64.bat` before `cl`;
4. `gcc` or `clang` on the `PATH`;
5. w64devkit or MSYS2 where they are usually unpacked.

Without any of them the build of `src/forge-c` **fails** with a message that says what to install - spark is not built without forge. forge itself finds MSVC
the same way when it builds the VM, the libraries of the packages and native programs (`vswhere`, then the environment of `vcvars64.bat` for the compilers it
runs), so the whole folder of step 2 is built with MSVC on a machine that has only Visual Studio.

The compilers that forge (or spark's setup) downloads for the users of an installed fire go to `Toolchains/` next to forge - shared by all users of the
machine; both setups (`setup-fire.iss`, `setup-sharp.iss`) give users write access to `{app}\Toolchains`. The downloaded archives go to a per-user cache
(`%LOCALAPPDATA%\fire\downloads`, `~/.cache/fire/downloads`, `~/Library/Caches/fire/downloads`), the choice of the compilers to each user's
`toolchain.json` (`%APPDATA%\fire`, `~/.config/fire`). The `Toolchain/` of older versions is still read.

On Linux and macOS the same solution builds with `dotnet build fire.sln`: forge-c with `cc`, `gcc` or `clang` (the first one on the `PATH`).

### Properties

| Property | Effect |
| --- | --- |
| `BuildForgeDist=false` | Only the C# part: no forge-c, no folder of step 2, nothing copied next to spark. spark then builds forge-c from the sources of the repository when it first needs it (`src/fire.Tooling/Forge.cs`, with gcc or clang). |
| `FireCC=<compiler>` | The C compiler of forge-c (a path or a name on the `PATH`; a name that is not found fails the build). |
| `PrebuildStandard=false` | No `Prebuilt/`: the VM builds the libraries of a package when it first loads it (a quicker first build). |
| `BuildEmber=false` | No ember in the folder. |
| `SparkPublishLayout=false` | The old layout of a publish: the C# spark directly in the publish folder, no `spark-fire/`. |
| `PublishSparkFire=false` | A publish without `spark-fire/` (only `spark-sharp/`). |
| `SparkFireQuick=true` | `spark-fire` built with `--quick` (-O0). |
| `PublishForge=false` | A publish of spark alone (forge, the VM and ember from a folder made with `native/forge/package-dist.sh`: `iscc /DForgeDist=<folder> setup-sharp.iss` or `setup-fire.iss`). |

Pass them on the command line (`dotnet build fire.sln -p:BuildForgeDist=false`), or, for Visual Studio, as environment variables before it starts
(`set BuildForgeDist=false`) - MSBuild reads them as properties.

## forge-c alone

`native/forge/package-dist.sh <folder>` makes the folder of forge (step 2 of [the output folder](#the-output-folder)) with `cc` (or `CC=...`); forge-c alone is one command:

```
cc -O2 -fwrapv native/forge/forge.c -o forge-c -lm -lpthread               (Linux, macOS)
x86_64-w64-mingw32-gcc -O2 -fwrapv native/forge/forge.c -o forge-c.exe -static   (MinGW, w64devkit)
cl /nologo /O2 /std:c11 /utf-8 native\forge\forge.c /Fe:forge-c.exe        (MSVC, in a developer prompt)
```

`-fwrapv` belongs to every build of forge.c with gcc, clang or MinGW: forge's C (its hashes, some arithmetic) counts on signed overflow wrapping around.
Every place that builds it passes it - `build.bat`, the `Makefile`, `native/forge/package-dist.sh`, `src/forge-c/forge-c.csproj` (the build of `fire.sln`, `src/ForgeDist.targets`),
`src/fire.Tooling/Forge.cs`, `tools/setup-retro.sh`, `tests/wine/forge-exe/steps`, `forge build-embed` (libforge as a shared library, `build/embedlib.c`)
and the units of packages (`native.units` - libforge.c of the package forge - in `build/builder.c` and `build/pkglib.c`). MSVC has no such switch and
needs none: it does not optimise on the assumption that signed overflow cannot happen, the way gcc and clang do at -O2.
