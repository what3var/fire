# The package `platform`

`#import "platform"` gives the namespace `Platform`: the folders of the system, shortcuts, file types, the list of installed programs, PATH, the programs that run - and `Platform.Installation`, which
installs, updates, repairs and removes a program with them. It opens no window and needs no graphics, so a silent installer can use it too.

> **State:** the parts that change the system work on Windows and Linux; on macOS they throw a `PlatformException`. Under Windows they were
> tested with Wine, not yet by hand on a real one.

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
| `TestMode`, `Scenario` | without a payload; what is played: `New`, `Update`, `Repair`, `Older`, `RunningProgram`, `Error`, `Predecessor`. Setting a scenario puts everything back to the beginning, also after a run |
| `Operation`, `Found` | `New`, `Update`, `Repair`, `Older`, `Remove`, and the installed version (`undefined`: none) |
| `TakesOver`, `Obsolete()`, `SetAside()` | the installed version came from [another installer](#from-another-installer); the files that will be deleted, and those that will be kept in `.install/changed` |
| `Scope`, `Folder`, `ProgramPath` | for the user or the machine, and where to. An installed version keeps both: setting them then does nothing |
| `Options`, `Has(id)`, `Choose(id, chosen)` | what the user chose of `Product.Options` |
| `AllowOlder`, `ClosePrograms`, `RemoveSettings` | also over a newer version; ask programs that use the files to close; removal: also `Product.KeepExisting` |
| `CheckFolder()`, `NeededSpace`, `FreeSpace`, `NeedsElevation` | whether it can work. `FolderProblem.ForeignFiles` is only a hint; `FreeSpace` -1: not known |
| `ProgramsInUse()` | the programs that use files of the installed or the new version now (not others in the same folder); each has `Name`, `IsRunning`, `HasWindow`, `RequestClose()`. It asks the system anew each time, which can take a moment |
| `TryProgramsInUse()` | the same for a window, which must not stand still: `undefined` while a thread asks the system, then the answer, once. Call it in every cycle until it is there |
| `Installation.ToRemove(product, folder)` | the removal; without a manifest in `folder`: test mode |

| Work | |
|---|---|
| `Start()`, `Work(budget)`, `Run()` | begin, a slice (`true`: there is more), all at once |
| `Starting` | after `Start()`: it still looks whether programs use the files, or the system asks the user for the rights of an administrator. Nothing has been changed yet; a window stays on its page and shows that it is busy |
| `State` | `Ready`, `Running`, `RollingBack`, then `Done`, `Failed` or `Cancelled` |
| `Progress` | one object that changes: `Step`, `File`, `Done` of `Total` in this step, `Fraction` from 0 to 1 (back to 0 while it rolls back) |
| `Cancel()`, `CanCancel` | takes back what was done; not possible in the last step |
| `Result`, `Error` | how it ended (the number of `Result` is the exit code) and what went wrong, in English |
| `Reason`, `FailedFile` | why it failed and at which file, for a page that explains it (below) |
| `LeftOver` | removal: what stayed |
| `LogText`, `LogFile`, `OnLog`, `Log(text)` | the log. `LogFile` is in the folder for temporary files while it works and after an error, then `.install/log.txt`; after a removal and after `Cancel` it is gone (`""`). With `--log` it is that file from the first line on, and stays |
| `Interrupted`, `Recover()` | an earlier run was cut off; `Start` puts that right first by itself, `Recover` does only that |
| `StartProgram()` | starts what was installed |

`Result`: `Done` 0, `Failed` 1, `Usage` 2, `Cancelled` 3, `RestartNeeded` 4, `NoRights` 5, `ProgramRunning` 6.

| `Reason` | |
|---|---|
| `NoSpace` | the disk is full |
| `NotWritable` | a file or a folder cannot be written |
| `FileInUse` | a program uses the files or holds one |
| `PayloadDamaged` | what is to be installed is not whole, or names files that cannot be |
| `SystemChange` | a shortcut, a file type, PATH or the entry in the list of programs |
| `WeakRights` | for everybody, but others than an administrator can change the folder |
| `AnotherInstallation` | a second one is at work in the folder |
| `Other`, `None` | none of these; it did not fail |

`FailedFile` is relative to `Folder` as `Progress.File` is, a full path for a file elsewhere, `HKCU\...` for a value of the registry, `""` when it is not known. In test mode the scenario `Error` gives
`NotWritable`.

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
| `Id`, `Name`, `Version` | the id never changes: a new version finds the old one by it. An uninstaller gives no version, it takes the installed one. Versions are compared number by number; one that begins with a word (`alpha-2611`) comes before all others |
| `Publisher`, `Url` | for the list of installed programs |
| `Program`, `Uninstaller` | the programs, relative to the folder and without `.exe` |
| `Command` | the program a terminal finds with the option `path`, for the text of that option in the template (empty: `Program`); `Register` makes it so, with `SearchPath` |
| `Shared` | folders in which an update adds and replaces but never deletes |
| `KeepExisting` | files that are only created when they do not exist |
| `Folders` | empty folders to create |
| `OpenFolders` | the same; when the program is installed for everybody, everybody may write into them (`Folders.AllowUsersWrite`, when they are created). Nothing can be installed into them then |
| `Predecessor` | the same program from [another installer](#from-another-installer) |
| `Options`, `Offer(id, default)` | what the user can choose |
| `Register` | shortcuts, file types, PATH. The entry in the list of installed programs comes by itself. The removal also takes back the file types the program registered itself (`FileTypeSet`), for the user who runs it |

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

The list is read first. A file that is in the folder already with the same `Sha256` is not opened at all, so `Open` must cope with files that are left out. A path is relative and has no `..`, `\` or control
character; two paths that differ only in upper and lower case are the same.

## What an installation does

Beside the files lies `.install`: `manifest.json` (every file with its SHA-256, the options, every change of the system) and `log.txt`.

| File | on an update | on a removal |
|---|---|---|
| of the program | replaced; deleted when the new version does not have it | deleted |
| in a `Shared` folder | replaced and added, never deleted | deleted when the manifest names it |
| `KeepExisting` | only created when it is missing | stays, unless `RemoveSettings` |
| not from the installation | never touched | stays, and is in `LeftOver`; so does its folder |

A file of the program that somebody changed is replaced; the changed one is kept in `.install/changed` (another one of the same name later beside it, as `<name>.2`). Nothing deletes that folder, the removal neither.

**There is always a way back.** The new files are unpacked to `.install/new` and checked, then programs are closed, then the old files move to `.install/old` and the new ones to their places, then the system is
changed, then the manifest is written. Each step is in `.install/journal` before it happens. After an error or `Cancel` the journal is gone through backwards. After a crash or a power cut the next start does it, or
finishes when the new version was complete already. What somebody else has changed since then (PATH, a shortcut) stays as it is now.

**Links are never followed.** When a folder of the installation has been replaced by a link, nothing is written or deleted behind it: the installation fails and changes nothing.

### From another installer

```fire
product.Predecessor = new Platform.Predecessor("{6D4B3DC7-04D7-47A4-B766-EE0DD166DBAE}_is1")   // InnoSetup: the AppId with _is1
product.Predecessor.Brought.Add("samples")         // what it put into the folder
product.Predecessor.Brought.Add("old.dll")
product.Predecessor.Keep.Add("samples/plugins")    // inside of that: stays
product.Predecessor.DotNet.Add("Shop")             // it was a .NET program: Shop.deps.json lists its libraries
product.Predecessor.Discard.Add("helper.exe")      // useless without the old version, by its exact name
product.Predecessor.FileTypes["shop.order"] = 104  // Windows: a ProgID it registered, and its icon in the new program
```

When the program itself is not installed but this entry is in the list of installed programs, the installation is an update of it (`TakesOver`): the same folder, for the same users. The entry, the shortcuts in the
menu that start something of it, and the one on the desktop with the name of the program are replaced; an option `desktop` is chosen when that one was there. Nothing of the other installer runs.

The folder may hold anything, a whole drive with the work of the user in it, and no list says what the old installer brought. So **only this is touched**:

| In the folder | |
|---|---|
| files the new version has under the same name | replaced |
| files and folders that `Brought` names, without what is in `Keep` | what the new version does not have goes to `.install/changed` |
| files `Discard` names, and those of the .NET programs in `DotNet`: `<name>.deps.json`, `<name>.runtimeconfig.json` and every library the first one lists | deleted when the new version does not have them - one that was written or made after the last run of the old installer goes to `.install/changed` |
| the uninstaller of InnoSetup, `unins000.exe`, `.dat` and `.msg` (the number its entry names) | deleted |
| everything else, and whatever lies behind a link | stays; the log says how many files and folders directly in the folder that are |

**Nothing of the user is deleted or overwritten for good.** What makes way for the new version is kept in `.install/changed`: every file it does not have, whoever made it and whenever, and every replaced file the user may
have written - except the uninstaller and the libraries of `Discard` and `DotNet`, which only the old version had a use for and which would be hundreds of megabytes. Those are named one by one, never by a pattern
such as `*.dll`, and one that changed since is kept like the others; a folder of them goes when nothing else is in it. Only for the replaced ones that `Brought` names it goes by time: one that was written, or made (a copy keeps its old time), after the last run of the old installer - the time of its `unins000.dat` - is
kept, an older one is that of the old version. Without that file every one that differs is kept.

**File types.** What an installer writes into the registry itself lacks the mark by which `FileTypeSet` knows its own (`RegisteredBy`): the program could not change such a type, and no removal would take it out.
A ProgID in `FileTypes` that still starts the program gets that mark and the icon of the new program; one that starts something else is left alone.

`Obsolete()` tells what will be deleted (the old uninstaller, `Discard`, `DotNet`), `SetAside()` what will be kept there; the template shows both before the start, and the log names each file. All of it is in the journal: after an error or `Cancel` the old
installation is whole again. When the program itself is not in the folder any more, nothing is deleted there. When somebody starts the old installer once more later, the next installation takes its entry away again.

### For everybody

The window stays without rights: `Start` writes a plan and starts the same program with the rights of an administrator (the system asks), `--apply <plan> --hash <SHA-256 of the plan>`. The other process only takes the
plan with this hash, and compares the files with the ones the user agreed to. It reports to a folder only it can write.

Nobody else may be able to exchange the programs that others start. So a folder that is there already must be one that only administrators can change, as in `Program Files` and `/opt`. A new one gets
such rights by itself, nothing from the folder above: `D:\Shop` works, too, although everybody may put files into `D:\`. The folders above must not be ones that others can rename, delete or exchange.
Otherwise `CheckFolder` says `WeakRights` and nothing is installed or removed; there is no way around it.

### The uninstaller

`Installation.RunAside(Environment.Args)` is its first call: Windows holds the file of a program that runs, so it copies itself to the folder for temporary files, starts the copy with `--folder` and
returns `true` - then end. A program cannot delete
its own file while it runs, so the copy stays for a while (`fire-uninstall-...`): Windows deletes it at its next start when the uninstaller was started as an administrator (the copy is in
`Windows\Temp` then), otherwise the next installation or removal of the same product takes it away. Linux needs no copy. "Installed apps" gets the command for a silent removal too.

```fire fragment
if (Platform.Installation.RunAside(Environment.Args)) { terminate(0) }
var line = Platform.CommandLine.Parse(Environment.Args)
var installation = Platform.Installation.ToRemove(product, line.Folder != "" ? line.Folder : IO.Path.GetDirectoryName(Environment.ProgramPath))
```

## The parts

| Class | |
|---|---|
| `Folders` | `Get(place, scope)` for `Programs`, `Data`, `Settings`, `Cache`, `Desktop`, `Menu`, `Autostart`, `Commands` (`undefined`: the system has none), `ForProgram(name, scope)`, `FreeSpace`, `SetExecutable`, `IsExecutable`, `AllowUsersWrite`, `DeleteAtRestart` |
| `Shortcut` | `Create(place, scope)` in the menu, on the desktop, in the autostart. `Arguments` are quoted as Windows programs read them; `RawArguments` go in as they are, for `cmd.exe`, which has rules of its own |
| `TerminalProfile` | `Create(scope)`: an entry in the menu of Windows Terminal for a new tab |
| `FileTypes` | `Register(program, types, scope)` with the `fileTypes` of the project ([`Setup.FileType.Declared()`](../stdlib/setup.md)) |
| `InstalledProgram` | `Find(id)`, `Register()`: "Installed apps" of Windows, a list of our own on Linux |
| `SearchPath` | `Add(program, scope)`: callable by its name in a terminal |
| `RunningProgram` | `Using(folder)`, `HasWindow`, `RequestClose()` |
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
| `TerminalProfile` | a [JSON fragment](https://learn.microsoft.com/en-us/windows/terminal/json-fragment-extensions) in `Microsoft\Windows Terminal\Fragments\<app>` of the data folder | nothing: the change is of the kind `nothing` |
| `RunningProgram.Using` | the list of processes, and the Restart Manager for the programs and libraries among the files and for every other file that is open and cannot be replaced (it is slow with thousands of files) | `/proc`: programs that run out of the folder or have a file of it open |
| `RequestClose` | closes the windows, as a click on the cross; `false` when there is none | under X11 closes the windows, as a click on the cross. Without such a window - also under Wayland - `SIGTERM`: a program that does not handle it ends **without asking to save** |

`HasWindow` says which of the two it will be: when it is `false` on Linux, tell the user before the button is pressed that the program ends without a question.

`Undo` takes away only what is still ours: a shortcut that starts another program now, a link that points elsewhere, an entry that names another folder stay. Nothing is taken over either: a file type that
belongs to another program keeps it, and a command of the same name in `bin` is left alone (`Contains` is `false` then).

Windows Terminal reads the fragment at its next start; the fragment is written also when Terminal is not installed yet. The `settings.json` of the user is not touched, and what the user sets there for the entry
counts. `StartingDirectory` is `%USERPROFILE%`: Terminal does not start a profile whose folder is missing, so a program that wants another folder makes it and changes into it. A fragment that was changed stays
when it is taken back.

`FileTypeSet` registers file types one by one, as spark does with the choice of the user: `new Platform.FileTypeSet(owner, program, types)`, `Registered()` gives the ids, `Apply(ids)` registers these and
takes out the others; the answer is a `FileTypeProblem`.

The names of a type become keys of the registry and names of files, so they are checked before anything is written, also when a `Change` is read from a manifest: `Check()` says what is wrong, `Register`
and `Undo` throw. An owner and a ProgID are not empty, do not begin with `.` and have no `\`, `/`, `;`, `|`, `*`, `?`, `:`, `"`, `<`, `>` or control character; an extension begins with `.`; a MIME type is two words with
a `/`. A ProgID that exists and was not registered by this owner - for the user also one of the machine - is left alone, and so is an extension the machine gives to another program.

## Errors and places

Whatever does not work throws a `PlatformException`; its `Reason` and `File` say more where they are known. Paths and folders for the user and for everybody are listed in [AUTOMATION](../spec/AUTOMATION.md#für-mich-oder-für-alle).
