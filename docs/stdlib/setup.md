# Setting up: `#import "setup"`

The standard library `setup` holds what a **first-start assistant** needs (spark's, [ROADMAP_IDE E9](../ROADMAP_IDE.md#offene-entscheidungen)): did an
update replace the program since the last start, is a tool such as git there and in which version, and how does this system install it. It installs
nothing on its own: `Setup.Tools.Install` runs a plan that the user has seen and agreed to.

## Run again after an update: `Setup.ProgramStamp`

```fire fragment
#import "setup"

var previous = Setup.ProgramStamp.Parse(settings.Get("programStamp"))   // undefined at the first start
var now = Setup.ProgramStamp.Current("1.4.0")                           // the version of this program
if (now.Changed(previous)) {
    RunAssistant()                                                      // (the user may skip it)
    settings.Set("programStamp", now.ToString())
}
```

| `Setup.ProgramStamp` | |
|---|---|
| `Current(version)` | the stamp of `Environment.ProgramPath` (the executable; when the VM runs a program from its source, the main source file) |
| `Of(path, version)` | the stamp of any file |
| `Version`, `Modified`, `Created`, `CreatedFrom` | the version that was passed (fire keeps no version in a program, so the program gives its own), the times in ticks (100 ns, UTC), where `Created` comes from |
| `ModifiedUtc`, `CreatedUtc` | the times as `DateTime` |
| `Changed(previous)` | whether the version, the modification or the creation time differ; `undefined` (the first start) counts as changed |
| `ToString()` | the stable text for the settings: `1\|<version>\|<modified ticks>\|<created ticks>` - one line, the version with `%`, `\|`, CR, LF as `%25`, `%7C`, `%0D`, `%0A` |
| `Parse(text)` | the stamp back; `undefined` for anything else (an empty setting, a later format), which the assistant takes for a first start |

The times come from `IO.File.GetTimes` ([filesystem](filesystem.md)): the creation time is Windows' `CreationTime`, the birth time on macOS and FreeBSD and
on Linux where `statx` gives it (ext4, btrfs, xfs, tmpfs, ...). Elsewhere it is the last change of the status (`ctime`), which also moves when the rights or
the owner of the file change - the assistant then comes once more, which does no harm. An update that writes the file anew changes the modification time
anyway; one that keeps the time (a copy that preserves it) still changes the creation time where the system has one, and a new version number in any case.

## The program's file types: `Setup.FileType`

```fire
foreach (t in Setup.FileType.Declared()) { print(t.Id + " " + t.ExtensionText() + " " + t.ProgId + " " + t.IconId) }
```

`Declared()` is the list `fileTypes` of the project the program was built from ([projects](../tools/projects.md#file-types)): forge puts it into the
program as the resource `fire:fileTypes` - in the VM, a packed file and a native build alike. Each `Setup.FileType` has `Id`, `Extensions` (a `List<string>`
with the dots), `MimeType`, `Name`, `ProgId`, `IconId` (the icon group in the program on Windows, `program.exe,-<IconId>`; 0: none), `Group`, `SubClassOf`,
`OpenWithOnly` and `ExtensionText()` (".fire, .script"); the defaults of the declaration are filled in. A program without them (no project, none declared)
gets an empty list. `Parse(text)` reads the text of the resource (`ResourceName()`). `Platform.FileTypes.Register` registers them ([platform](../packages/platform.md)); spark lets the user choose them one by one.

## Find a tool: `Setup.Tools.Find`

```fire
var git = Setup.Tools.Find("git")
if (git == undefined) { print("git is not installed") }
else { print(git.Path + " " + git.Version) }             // /usr/bin/git 2.43.0
```

`Find(name, host)` works like `which` / `where`: the program of the tool in `PATH` (on Windows with the extensions of `PATHEXT`; an empty entry, the current
folder, is skipped), then its typical places outside `PATH` (`Places(name, host)`: for git on Windows `%ProgramFiles%\Git\cmd\git.exe`,
`%ProgramW6432%\...`, `%ProgramFiles(x86)%\...`, `%LOCALAPPDATA%\Programs\Git\cmd\git.exe`; on macOS `/opt/homebrew/bin`, `/usr/local/bin`, `/usr/bin`).
Then it runs the program with its version arguments (`git --version`, at most 15 s): a `FoundTool` with `Path`, `InPath`, `VersionText` (the first line it
printed, from the error output when the standard output was empty) and `Version` (the first number with a dot in it: `2.43.0` of
`git version 2.43.0.windows.1`). A program that does not answer with exit code 0 counts as not there - `/usr/bin/git` of a Mac without the command line
tools only offers to install them.

## Plan and run the installation: `Setup.Tools.InstallPlan`, `Install`

```fire fragment
var plan = Setup.Tools.InstallPlan("git")
print(plan.CommandLine)                                  // /usr/bin/apt-get install -y git
if (plan.CanRun && UserAgrees(plan)) {
    var r = Setup.Tools.Install(plan)                    // Process.RunElevated: the system asks for the password
    print(r.ExitCode)
} else if (plan.Manager == "download") {
    OpenInBrowser(plan.DownloadUrl)                      // Windows without winget
}
```

`InstallPlan(name, host)` takes the package managers of the platform in the order of `/etc/os-release` (`ID`, then the words of `ID_LIKE`: Linux Mint
is `linuxmint ubuntu debian`), then the other ones of the platform, and chooses the first that has a package of the tool and whose program is in `PATH`.
Without one in `PATH` the plan is that of os-release with `Found = false` (`CanRun` false, `Note` says why).

| System | Plan for git | Elevated |
|---|---|---|
| Windows | `winget install --id Git.Git --exact --source winget --accept-package-agreements --accept-source-agreements --silent` | no (winget asks itself) |
| Windows without winget | `Manager` `"download"`, `DownloadUrl` `https://git-scm.com/download/win` - data only, nothing is downloaded | - |
| Debian, Ubuntu, Mint, ... | `apt-get install -y git` | yes |
| Fedora, RHEL, Rocky, Alma, ... | `dnf install -y git` | yes |
| Arch, Manjaro, EndeavourOS, ... | `pacman -S --needed --noconfirm git` | yes |
| openSUSE, SLES | `zypper --non-interactive install git` | yes |
| Alpine | `apk add git` | yes |
| FreeBSD | `pkg install -y git` | yes |
| macOS with Homebrew | `brew install git` | no (brew refuses root) |
| macOS without Homebrew | `xcode-select --install` (the command line tools, git among them; the system shows its own dialog) | no |

`Install(plan, timeout)` runs it with `Process.RunElevated` when `NeedsElevation` ([process](process.md#elevated-as-root-or-administrator): pkexec,
`sudo -A`, the dialog of macOS, UAC), else with `Process.Run`, and gives the `ProcessResult`. A plan that cannot run is a `Setup.SetupException`; a declined
question is the `ProcessException` with `ElevationDenied`, no way to ask one with `ElevationUnavailable` (then the assistant shows `CommandLine` for a
terminal).

## The tables are data

The tools and the package managers are two lists, `Setup.Tools.Catalog()` (a `List<Setup.ToolDefinition>`) and `Setup.Tools.Managers()` (a `List<Setup.PackageManager>`). The assistant adds more without new code:

```fire
Setup.Tools.Define(new Setup.ToolDefinition("cc", "gcc")
    .At("windows", "%ProgramFiles%\\mingw64\\bin\\gcc.exe")
    .Package("apt", "build-essential").Package("dnf", "gcc").Package("pacman", "base-devel").Package("brew", "gcc").Package("xcode", "")
    .Package("winget", "BrechtSanders.WinLibs.POSIX.UCRT"))
Setup.Tools.DefineManager(new Setup.PackageManager("nix", "linux", "nix-env", false).Installs(["-iA", "{package}"]).For(["nixos"]))
```

`ToolDefinition(name, program)`: `VersionBy(args)` (default `--version`), `At(platform, path)` (a typical place; `"any"` for every platform but Windows;
`%VARIABLES%` expanded, any case of the name), `Package(manager, package)` (`""` for a manager whose command needs no package, like `xcode-select`),
`Download(url)`. `PackageManager(name, platform, program, needsElevation)`: `Installs(args)` (`{package}` stands for the package), `For(ids)` (the ids of
os-release). `Define` replaces a tool of the same name; `DefineManager` puts a new manager before those fire knows.

`Setup.HostInfo` is the system a plan is made for: `Platform`, `Path`, `OsRelease` (the fields of os-release), `Variables`; `HostInfo.Current()` is this
machine, `new Setup.HostInfo("linux", "/usr/bin:/bin", "ID=fedora\n")` a made-up one - which is how the tests check the plans of every system on one
machine, with empty fake programs in a temporary `PATH` (`forge test packages/setup/setup.fireproj`, also `--engine native`).

## Where it lives

`packages/setup/setup.fire`, fire only (no natives): it builds on `process` (`Process.Which`, `Run`, `RunElevated`) and `filesystem` (`IO.File.GetTimes`,
os-release). The creation time is a general property of a file and belongs to `filesystem`; the elevation is a general way to start a process and belongs
to `process`; what only a setup needs - the stamp, the tables, the plans - is this package, so neither of the two gains a dependency it does not need.
