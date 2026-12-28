# The package `platform`

`#import "platform"` gives the namespace `Platform`: the folders of the system, shortcuts, file types, the list of installed programs, PATH, the programs that run - and `Platform.Installation`, which
installs, updates, repairs and removes a program with them. It opens no window and needs no graphics, so a silent installer can use it too.

> **State:** the parts that change the system work on Windows and Linux; on macOS they throw a `PlatformException`. `Installation` works in test mode; `Start` with a payload still throws one.

## An installer in a few lines

```fire
#import "platform"
#import "time"

var product = new Platform.Product("com.example.shop", "Shop", "1.4.0")
product.Program = "Shop"                               // relative to the folder, without .exe
product.KeepExisting.Add("settings.ini")
product.Offer("desktop", true)
product.Register = (Platform.Installation i) => {
    var shortcut = new Platform.Shortcut("Shop", i.ProgramPath)
    shortcut.Create(Platform.Place.Menu, i.Scope)
    if (i.Has("desktop")) { shortcut.Create(Platform.Place.Desktop, i.Scope) }
}

var installation = new Platform.Installation(product)  // no payload: test mode
installation.TestDuration = 300ms
installation.Start()
while (installation.Work()) { Sleep(20ms) }            // a window calls Work from a timer
print(installation.Result)                             // Done
```

With `Platform.Payload.FromFolder(folder)` as the second argument it installs the files of that folder. Everything runs on the thread that calls `Work`; a call takes about as long as its budget (20 ms).

## `Installation`

| Before the start | |
|---|---|
| `TestMode`, `Scenario` | without a payload; what is played: `New`, `Update`, `Repair`, `Older`, `RunningProgram`, `Error`. Setting a scenario puts everything back to the beginning, also after a run |
| `Operation`, `Found` | `New`, `Update`, `Repair`, `Older`, `Remove`, and the installed version (`undefined`: none) |
| `Scope`, `Folder`, `ProgramPath` | for the user or the machine, and where to. An installed version keeps both: setting them then does nothing |
| `Options`, `Has(id)`, `Choose(id, chosen)` | what the user chose of `Product.Options` |
| `AllowOlder`, `ClosePrograms`, `RemoveSettings` | also over a newer version; ask programs that use the files to close; removal: also `Product.KeepExisting` |
| `CheckFolder()`, `NeededSpace`, `FreeSpace`, `NeedsElevation` | whether it can work. `FolderProblem.ForeignFiles` is only a hint; `FreeSpace` -1: not known |
| `ProgramsInUse()` | the programs that use the files now; each has `Name`, `IsRunning`, `RequestClose()` |
| `Installation.ToRemove(product, folder)` | the removal; without a manifest in `folder`: test mode |

| Work | |
|---|---|
| `Start()`, `Work(budget)`, `Run()` | begin, a slice (`true`: there is more), all at once |
| `State` | `Ready`, `Running`, `RollingBack`, then `Done`, `Failed` or `Cancelled` |
| `Progress` | one object that changes: `Step`, `File`, `Done` of `Total` in this step, `Fraction` from 0 to 1 (back to 0 while it rolls back) |
| `Cancel()`, `CanCancel` | takes back what was done; not possible in the last step |
| `Result`, `Error` | how it ended (the number of `Result` is the exit code) and the reason in English |
| `LeftOver` | removal: what stayed |
| `LogText`, `LogFile`, `OnLog`, `Log(text)` | the log |
| `StartProgram()` | starts what was installed |

`Result`: `Done` 0, `Failed` 1, `Usage` 2, `Cancelled` 3, `RestartNeeded` 4, `NoRights` 5, `ProgramRunning` 6.

### The command line

`CommandLine.Parse(Environment.Args)` reads `--silent --scope user|machine --folder <path> --options a,b --close-apps --older --remove-settings --log <file> --from <folder>`; anything else is its
`Error`. `installation.Use(line)` takes the values over and gives a text when one does not fit, `installation.RunSilent(line)` does both and runs. In test mode that ends with `Usage`, so an installer that
has no content does not pass for a good one. When `line.IsApply` is true, another process of this installer asks for the part that needs the rights of an administrator: call `installation.Apply(line)` and
open no window.

### Test mode

Without a payload **nothing on the system changes**: no folder, no shortcut, no question for rights. The steps come in the same order as in a real run, with an invented list of files, for `TestDuration`
(6 s; `0ms`: one step with each `Work`). The log says what would happen. `Product.Register` really runs; the classes of this package only log while it does. So use nothing else in it.

## `Product`

| Member | |
|---|---|
| `Id`, `Name`, `Version` | the id never changes: a new version finds the old one by it |
| `Program`, `Uninstaller` | the programs, relative to the folder and without `.exe` |
| `Shared` | folders in which an update adds and replaces but never deletes |
| `KeepExisting` | files that are only created when they do not exist |
| `Folders` | empty folders to create |
| `Options`, `Offer(id, default)` | what the user can choose |
| `Register` | shortcuts, file types, PATH. The entry in the list of installed programs comes by itself |

## `Payload`

`Files()` lists the files (`Path` with `/`, `Size`, `Executable`, `Sha256`), `Open(file)` gives the stream of one. The files are opened in the order of the list, one at a time, so an archive that can only be
read from front to back works too. Derive your own class from it, or use `Payload.FromFolder` or `ArchivePayload`.

`ArchivePayload.FromResource(name = "payload")` takes the archive in a [resource](../stdlib/resources.md) of the program, `ArchivePayload.FromFile(path)` one on the disk: `.tar.gz`, `.tgz`, `.tar` or
`.zip`, best from [`Script.Pack`](automation.md#packing) - then every file has its SHA-256. The archive is not unpacked anywhere and not read into memory. The list is there without reading the archive; only a
`.tar.gz` of another tool is read once for it. A name that leads out of the folder, or that is a device on Windows, makes `Files()` fail. Links are left out.

```fire
#import "platform"

Platform.Payload payload = undefined                                    // none: test mode
if (Resource.Find("payload") != undefined) { payload = Platform.ArchivePayload.FromResource("payload") }
```

## The parts

| Class | |
|---|---|
| `Folders` | `Get(place, scope)` for `Programs`, `Data`, `Settings`, `Cache`, `Desktop`, `Menu`, `Autostart`, `Commands` (`undefined`: the system has none), `ForProgram(name, scope)`, `FreeSpace`, `SetExecutable`, `IsExecutable`, `AllowUsersWrite`, `DeleteAtRestart` |
| `Shortcut` | `Create(place, scope)` in the menu, on the desktop, in the autostart |
| `FileTypes` | `Register(program, types, scope)` with the `fileTypes` of the project ([`Setup.FileType.Declared()`](../stdlib/setup.md)) |
| `InstalledProgram` | `Find(id)`, `Register()`: "Installed apps" of Windows, a list of our own on Linux |
| `SearchPath` | `Add(program, scope)`: callable by its name in a terminal |
| `RunningProgram` | `Using(folder)`, `RequestClose()` |
| `Change` | what every changing method gives: `Undo()`, `ToString()` (one line) and `Change.Parse(line)` |

### What they do on each system

| | Windows | Linux |
|---|---|---|
| `Folders` | where the shell has them, also when OneDrive or the user moved them | the `XDG_*` variables, `user-dirs.dirs` for the desktop |
| `AllowUsersWrite` | the group *Users* may change everything in the folder | everybody may create files, only the owner of one deletes it (as in `/tmp`) |
| `Shortcut` | a `.lnk` file | a `.desktop` file with `X-Fire-Program=` as its mark; the icon is the largest one [forge wrote next to the program](../tools/projects.md) |
| `FileTypes` | ProgIDs in `Software\Classes` | the desktop entry, icons and MIME types forge wrote next to the program, in the data folder; the entry (`<program>-files.desktop`) is hidden from the menu, which gets its own from a `Shortcut` |
| `InstalledProgram` | the key `Uninstall\<id>`; entries of other installers are found too | a text file `fire/installed/<id>` in the data folder |
| `SearchPath` | the folder of the program at the end of `Path` in the registry | a link in `~/.local/bin` or `/usr/local/bin` |
| `RunningProgram.Using` | Restart Manager, else the list of processes | `/proc`: programs that run out of the folder or have a file of it open |
| `RequestClose` | closes the windows, as a click on the cross; `false` when there is none | `SIGTERM`: a program that does not handle it ends **without asking to save** |

`Undo` takes away only what is still ours: a shortcut that starts another program now, a link that points elsewhere, an entry that names another folder stay. Nothing is taken over either: a file type that
belongs to another program keeps it, and a command of the same name in `bin` is left alone (`Contains` is `false` then).

`FileTypeSet` registers file types one by one, as spark does with the choice of the user: `new Platform.FileTypeSet(owner, program, types)`, `Registered()` gives the ids, `Apply(ids)` registers these and
takes out the others; the answer is a `FileTypeProblem`.

The names of a type become keys of the registry and names of files, so they are checked before anything is written, also when a `Change` is read from a manifest: `Check()` says what is wrong, `Register`
and `Undo` throw. An owner and a ProgID are not empty, do not begin with `.` and have no `\`, `/`, `;`, `|`, `*`, `?`, `:`, `"`, `<`, `>` or control character; an extension begins with `.`; a MIME type is two words with
a `/`. A ProgID that exists and was not registered by this owner - for the user also one of the machine - is left alone, and so is an extension the machine gives to another program.

## Errors and places

Whatever does not work throws a `PlatformException`. Paths and folders for the user and for everybody are listed in [AUTOMATION](../spec/AUTOMATION.md#für-mich-oder-für-alle).
