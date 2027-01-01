# Building fire

fire is C (forge, the compiler: `native/forge`; the VM `fire`: `native/vm`; the runtime and the platforms: `native/`) and fire (spark, the editor:
`tools/spark`; ember, the package manager: `tools/ember`; the assistant: `tools/assistant`). Building it needs a C compiler and nothing else:

| Where | How | Needs |
| --- | --- | --- |
| Windows | `build.bat` in the folder of the repository | [w64devkit](https://github.com/skeeto/w64devkit) in `C:\Program Files\spark\Toolchains\w64devkit` (or `W64DEVKIT`) |
| Linux, macOS | `make` in the folder of the repository | `cc` (gcc or clang), `make`, `tar` |

Both make the same folder, `out/spark/` - spark built natively with everything it needs next to it ([what is in it](#the-output-folder)); it is what
`setup-fire.iss` packs ([the installer](#the-installer)).

## Building with build.bat

```
build.bat                     everything into out\spark\
build.bat --quick             spark built with --quick (-O0: quicker, for trying it out)
build.bat --setup             the installer as well (only from out\spark\)
build.bat --out D:\spark      another output folder (its work files go to D:\spark.build)
build.bat clean               out\spark and out\spark.build removed (with --out: that folder)
```

`build.bat` expects w64devkit in `C:\Program Files\spark\Toolchains\w64devkit` - the folder where an installed spark keeps its portable toolchains
(Tools > Toolchain Settings downloads w64devkit there) - or in the folder the variable `W64DEVKIT` names (`set "W64DEVKIT=C:\w64devkit"`). Without its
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
make setup                    everything, and the installer of it (only from out/spark/)
```

`make` builds a step again only when something it is made of changed: forge-c when a file of `native/forge` (or the tables, `native/base`, `native/abi`,
the deflater of `packages/compression`) changed, the folder of forge when forge-c, `native/`, `packages/`, `templates/` or `samples/` changed, ember when
`tools/ember` changed, spark when `tools/spark` changed or `QUICK` is another, the copied files when theirs changed. `make -j` runs ember, spark and the
copies side by side. forge finds its compilers for the VM, `Prebuilt/` and spark itself (gcc or clang on the `PATH`). `FIRE_BUILD_JOBS` (the parallel
compiles of a native build; else one per core, but no more than one per 1.5 GB of free memory) is passed through as it is. forge says what it builds
(`Building 5/40: ui.docking`); with `FIRE_BUILD_TIMES=1` it also writes the time of each phase and each compiler as `[build-times] what: N ms` - it shows which units of the long step 4 set the pace.

## The output folder

The steps of both scripts, and what they put into the output folder `<out>`:

| # | Step | What it does | Into `<out>` |
| --- | --- | --- | --- |
| 1 | forge-c | `native/forge/forge.c` (one C file) compiled with the C compiler | `<out>.build/forge-c[.exe]` (not into `<out>`) |
| 2 | dist | `forge-c package-dist <out>` | forge, `fire` and its five width variants, `native/`, `Source/` (the standard packages), `Templates/` (`templates/`), `Samples/` (`samples/`), `Prebuilt/` (the libraries of the standard packages for this machine), libforge/libfirevm, `Packages/` |
| 3 | ember | `forge build tools/ember/ember.fireproj` | `ember[.exe]` |
| 4 | spark | `forge build tools/spark/app/spark.fireproj --engine native [--quick]` | `spark[.exe]` |
| 5 | files | copies | `ext/` and `api/` (`tools/spark/ext`, `tools/spark/api` without `bin`, `obj`, `out`, `testing`: the extensions as sources - the plugins among them are built on the machine when they are first needed), `docs/` (without `ROADMAP*.md`: Help > Documentation), `Assistant/assistant.fire` (`tools/assistant`: Tools > Assistant) |

spark is built for the machine it is built on. Its native build is the long step - from minutes to most of an hour, by the machine and `FIRE_BUILD_JOBS`
(one job on a busy machine with 4 cores: about 55 minutes; `--quick`/`QUICK=1` is much quicker) -, step 2 takes about ten minutes (the six VMs and the
libraries of the standard packages).

## The installer

`make setup` and `build.bat --setup` pack `out/spark/` into one program, `tools/setup/pub/spark-<version>-<system>-setup[.exe]`; when `out/spark/` is there already, this does it alone:

```
out/spark/forge publish tools/setup/setup.firesln       (forge asks once whether the scripts may read out/spark)
```

It installs spark only for the user, or for everybody on the computer with the rights of an administrator, updates and repairs it, and brings the uninstaller; with `--silent` without a window
([the command line](packages/platform.md#the-command-line)). `Setup` and `Uninstall` in `tools/setup/` are the templates [Installer and Uninstaller](tools/templates.md#installer-and-uninstaller) with
a `Product.fire`, a build script, a license and pictures of their own. Everything else is a copy: change it in `templates/` and run `tools/setup/sync-templates.sh`.

* **The version** is the one in `tools/setup/setup.firesln`; `tests/ide/setup-fire` checks that spark shows the same (`AboutInfo.Version`). Before a build that others get,
  `forge run tools/version.fire -- next` sets the next one everywhere: `alpha-2612` is the first of December 2026, `alpha-2612.2` the second, `alpha-2701` the first of January. Without a new version the installer
  offers a repair in place of an update. `forge run tools/version.fire` says the version there is.
* **An update keeps** `Packages/` and `Toolchains/` (and the `Toolchain/` of older versions), which forge and spark fill, everything else that did not come with the installer, and the settings, which are in each
  user's profile. What the old version had and the new one has not is deleted. `Packages/` and `Toolchains/` of the build folder are never packed. Under Windows `packages/` stays out too, as it would be the same
  folder: two headers that only `forge build-embed` needs.
* **An installation of the InnoSetup installer** is taken over: its folder and its users stay, its files, its entry in the list of programs and its shortcuts are replaced. Only the names
  that `build.bat` puts at the top of the folder are touched (`Brought` in `Product.fire`; `tests/ide/setup-fire` compares them), everything else in there stays. What the new version does not have
  is kept in `.install/changed`, and so is a replaced file that was changed after the last run of the InnoSetup installer - by its time, so after an `update.cmd` that is nearly the whole old version. The folder can be
  deleted. The installer shows all of it before.
* **The older spark in C#** (up to alpha-2611, also the release alpha-2610) had the same folder. Its libraries are deleted, some 260 files and 250 MB: those `spark.deps.json`, `ember.deps.json` and `runtime.deps.json`
  list, also when a newer installer or a build was put over it. `Help/`, `PackageSource/` and `PackageTemplates/` go to `.install/changed` like the rest. The file types its installer registered go on working and belong to
  spark from then on. What stays is its `Toolchain/`, which forge still reads.
* **The forge Command Prompt** (Windows, always): a shortcut in the start menu and an entry in Windows Terminal, which shows it after its next start. Both run `cmd /k` with `tools/setup/forge-prompt.cmd`, which the
  build script packs with the version in it ([what it does](tools/forge.md#calling-forge-in-a-terminal)). It is one script for everybody: the folders are those of the user who opens it.
* **The option `path`** (default off; `--silent --options path`): Windows gets the folder of spark in `PATH`, Linux a link to `forge` in `~/.local/bin` or `/usr/local/bin`. An update keeps the choice; without it the
  entry goes away again.
* **File types** are not set up: spark asks at its first start. The uninstaller takes them back, for the user who runs it.
* **For development**, in place of `update.cmd`: `make setup` (`build.bat --setup`), then the installer with `--silent`. It only writes the files that changed.

### The one with InnoSetup

Until the new one has installed and updated spark on a real Windows, the old way stays: `setup-fire.iss` (Inno Setup, Windows) packs `out\spark\` as `build.bat` made it; `iscc /DSparkOut=<folder> setup-fire.iss` packs another folder. With
`iscc /DForgeDist=<folder> setup-fire.iss` forge, the VM and ember come from a folder of their own - made with `native/forge/package-dist.sh <folder>`, ember
built into it (`<folder>\forge.exe build tools\ember\ember.fireproj -o <folder>\ember.exe`).

`update.cmd` copies `out\spark\` over an installed spark in `C:\Program Files\spark` (its `Packages` and `Toolchains` stay).

The compilers that forge (or spark's setup) downloads for the users of an installed fire go to `Toolchains/` next to forge - shared by all users of the
machine; the setup gives users write access to `{app}\Toolchains`. The downloaded archives go to a per-user cache
(`%LOCALAPPDATA%\fire\downloads`, `~/.cache/fire/downloads`, `~/Library/Caches/fire/downloads`), the choice of the compilers to each user's
`toolchain.json` (`%APPDATA%\fire`, `~/.config/fire`). The `Toolchain/` of older versions is still read.

## forge-c alone

`native/forge/package-dist.sh <folder>` makes the folder of forge (step 2 of [the output folder](#the-output-folder)) with `cc` (or `CC=...`); forge-c alone is one command:

```
cc -O2 -fwrapv native/forge/forge.c -o forge-c -lm -lpthread               (Linux, macOS)
x86_64-w64-mingw32-gcc -O2 -fwrapv native/forge/forge.c -o forge-c.exe -static   (MinGW, w64devkit)
cl /nologo /O2 /std:c11 /utf-8 native\forge\forge.c /Fe:forge-c.exe        (MSVC, in a developer prompt)
```

`-fwrapv` belongs to every build of forge.c with gcc, clang or MinGW: forge's C (its hashes, some arithmetic) counts on signed overflow wrapping around.
Every place that builds it passes it - `build.bat`, the `Makefile`, `native/forge/package-dist.sh`, `tools/setup-retro.sh`, `tests/wine/forge-exe/steps`, `forge build-embed` (libforge as a shared library, `build/embedlib.c`)
and the units of packages (`native.units` - libforge.c of the package forge - in `build/builder.c` and `build/pkglib.c`). MSVC has no such switch and
needs none: it does not optimise on the assumption that signed overflow cannot happen, the way gcc and clang do at -O2.
