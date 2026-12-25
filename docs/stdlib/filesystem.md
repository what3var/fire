# Files, directories and paths (`#import "filesystem"`)

The standard library `filesystem` (package `fire-filesystem`, project `packages/filesystem`) is the file system of fire. Its classes are named and shaped like
`System.IO` in .NET and live in the namespace `IO`, next to the streams of `io` (which it imports): `IO.File`, `IO.Directory`, `IO.Path` and `IO.FileStream`.
`io` alone has the streams (`IO.Stream`, `IO.MemoryStream`, `IO.TextReader`, `IO.TextWriter`, `IO.Utf8`, `IO.Stdio`) and no file access.

```fire
#import "filesystem"

var folder = IO.Path.Combine(IO.Path.GetTempPath(), "notes")
IO.Directory.CreateDirectory(folder)
var file = IO.Path.Combine(folder, "today.txt")
IO.File.WriteAllText(file, "first line\n")
IO.File.AppendAllLines(file, ["second line"])
foreach (line in IO.File.ReadAllLines(file)) { print(line) }
print(IO.Path.GetFileNameWithoutExtension(file) + " - " + IO.File.Size(file) + " bytes, " + IO.File.GetLastWriteTime(file))
foreach (path in IO.Directory.GetFiles(folder, "*.txt", IO.SearchOption.AllDirectories)) { print(path) }
IO.Directory.Delete(folder, true)
```

The natives are those of the IO bridge (`packages/io/native/fire_bridge_io.h`, C): a `FileStream` is a handle in the same table as every other stream. Every access
goes through the host's `IoPolicy` ([fire – Language Specification (v0.1)](../spec/SPEC.md) 8.11): a denied access is an `IO.PermissionException`.

## `IO.Path`

Text only - nothing is read from the disk (except `GetFullPath`, which uses the current directory). On Windows both `\` and `/` separate.

| Member | |
|---|---|
| `Combine(a, b[, c[, d]])` | joins the parts; an absolute part discards everything before it |
| `GetFileName(path)`, `GetFileNameWithoutExtension(path)`, `GetExtension(path)` | `"a/b.txt"` → `"b.txt"`, `"b"`, `".txt"` |
| `GetDirectoryName(path)` | `"a/b/c.txt"` → `"a/b"` (`""` for a bare name or a root) |
| `HasExtension(path)`, `ChangeExtension(path, extension)` | `ChangeExtension("a.txt", ".md")` → `"a.md"`; `undefined` or `""` removes it |
| `GetFullPath(path)` | absolute and normalised (`.` and `..` resolved) |
| `GetRelativePath(relativeTo, path)` | `GetRelativePath("/a/b", "/a/c/d.txt")` → `"../c/d.txt"` |
| `GetPathRoot(path)`, `IsPathRooted(path)`, `IsPathFullyQualified(path)` | `"/"` or `"C:\"` |
| `GetTempPath()`, `GetTempFileName()` | the folder for temporary files; a new empty file in it |
| `DirectorySeparatorChar`, `AltDirectorySeparatorChar` | `"/"` or `"\"` |

## `IO.File`

`Exists`, `Size` (bytes), `GetLastWriteTime` / `GetLastWriteTimeUtc` (a `DateTime` of `time`), `Delete` (a missing file is not an error), `Copy(source, target,
overwrite = false)`, `Move(source, target, overwrite = false)`; whole files: `ReadAllText`, `WriteAllText`, `AppendAllText`, `ReadAllLines` (a `List<string>`), `WriteAllLines`,
`AppendAllLines` (a `List` or an array), `ReadAllBytes`, `WriteAllBytes`, `AppendAllBytes`; streams: `Open(path, mode, access)`, `OpenRead`, `OpenWrite`, `Create`
(an `IO.FileStream`), `OpenText` (an `IO.TextReader`), `CreateText`, `AppendText` (an `IO.TextWriter`). Text is UTF-8.

The times of a file: `GetLastWriteTime(Utc)` is in whole seconds; `GetTimes(path)` gives an `IO.FileTimes` as precise as the system keeps them (100 ns):
`Modified` (the last change of the content), `Created` and `CreatedFrom` - `GetCreationTime` / `GetCreationTimeUtc` is the same `Created`:

| System | `Created` | `CreatedFrom` |
|---|---|---|
| Windows | `CreationTime` | `"creation"` |
| macOS, FreeBSD | the birth time (`st_birthtime`) | `"creation"` |
| Linux | the birth time of `statx` (`STATX_BTIME`: ext4, btrfs, xfs, tmpfs since 5.x, ...) | `"creation"` |
| Linux on a file system without a birth time, other POSIX systems | the last change of the status (`ctime`: the content, but also the rights, the owner, the links) | `"change"` |
| a file system that only keeps the time of the last change (a board, DOS) | the modification time, in whole seconds | `"modification"` |

`Setup.ProgramStamp` ([setup](setup.md)) uses them to notice that an update replaced the program file.

## `IO.Directory`

`Exists`, `CreateDirectory` (also the folders in between), `Delete(path, recursive = false)`, `Move(source, target)`; lists of full paths, sorted:
`GetFiles(path, pattern = "*", searchOption)`, `GetDirectories(...)`, `GetFileSystemEntries(...)` (folders first) - `pattern` with `*` and `?`,
`searchOption` `IO.SearchOption.TopDirectoryOnly` (default) or `IO.SearchOption.AllDirectories` (or `true`); `GetParent(path)` (undefined for a root),
`GetDirectoryRoot`, `GetLogicalDrives()` (`C:\`, `D:\`, ... on Windows, `/` elsewhere), `GetLastWriteTime`, `GetCurrentDirectory`, `SetCurrentDirectory`,
`GetHomeDirectory()` (the user's folder: `USERPROFILE` / `HOME`).

## `IO.FileStream`

`new IO.FileStream(path, mode = IO.FileMode.Open, access)`: an `IO.Stream` on a file (`Read`, `Write`, `ReadByte`, `Seek`, `Position`, `Length`, `Flush`, `Close`, ...;
[fire – Language Specification (v0.1)](../spec/SPEC.md) 8.11). `IO.FileMode`: `Open`, `Create`, `CreateNew`, `OpenOrCreate`, `Append`; `IO.FileAccess`: `Read`, `Write`, `ReadWrite` (without one: `Open` reads,
`Append` writes, the rest does both). Its destructor closes it.

## Watching a folder: `IO.FileWatcher`

`new IO.FileWatcher(folder, filter = "*", includeSubdirectories = true)` reports what is created, changed, deleted and renamed in a folder. `Start()` begins
(an `IO.DirectoryNotFoundException` when the folder is not there), `Stop()` ends it (so does its destructor).

```fire
#import "filesystem"

var w = new IO.FileWatcher("docs", "*.md")
w.OnChanged = (e) => print("changed: " + e.Name)
w.OnRenamed = (e) => print(e.OldName + " is now " + e.Name)
w.Start()
```

| Member | Meaning |
|---|---|
| `Filters` | name patterns (`*`, `?`) on the name of the file without its folder; empty or `"*"` is everything; a rename counts when one of its names fits |
| `IncludeSubdirectories` | the subfolders too (a folder that is created is watched at once; what was put into it before is reported as created) |
| `Delay` (100 ms) | how long a file must be quiet before its change is reported |
| `OnCreated`, `OnChanged`, `OnDeleted`, `OnRenamed`, `OnEvent` | handlers with an `IO.FileSystemEvent`: `Change` (`IO.WatcherChange.Created`, `Changed`, `Deleted`, `Renamed`), `Name` (relative to the folder), `FullPath`, `OldName`, `OldFullPath` |
| `Poll(all = false)` | takes what came, calls the handlers with the changes that are quiet now and gives them back (`all`: also the others) |
| `WaitForChanges(timeout = 2000)` | `Poll` in a loop until something came (for scripts and tests) |
| `IsNative`, `Kind`, `Listening` | whether the system tells (`Kind`: `inotify`, `kqueue`, `scan`, `ReadDirectoryChangesW`, or `polling`); whether the handlers run by themselves |
| `Skip` | names and paths whose subtrees are not watched: a name without a separator (`"bin"`, `"node_modules"`) is such a folder at any depth, an entry with one is a path relative to the watched folder (an absolute path below it works too). The folder itself is still told when it comes or goes, what is in it is not. Set before `Start()` |
| `UsePolling`, `PollInterval` (500 ms) | compare listings instead (also `FIRE_FSWATCH_POLL=1`) |

**Skipping subtrees.** `Skip` is for a tree with folders that are huge or of no interest (`node_modules`, `.git`, build output): one recursive watcher on the root with a
skip list instead of a watcher per interesting folder. On Linux (inotify) a skipped folder gets no watch and is not listed, with kqueue and the comparison of listings
it is not listed; on Windows `ReadDirectoryChangesW` tells everything below the root, so the natives drop what is in a skipped folder (it costs the events, no
watches). The native is `__FSWatchOpen(folder, recursive, delayMs, skip)` with `skip` a `string[]` (or `undefined`).

**Merged and calmed.** Changes of one path in a row become one: written three times is one `Changed`, created and then written is `Created`, created and
deleted before it was reported is nothing, deleted and created again is `Changed`, renamed and renamed again is one rename from the first name.

**Where the changes come from.** The natives of the package (`packages/filesystem/native/fire_fswatch_*.h`, C): inotify on Linux (one watch per folder, a
move inside the tree is a rename by its cookie), kqueue on macOS and the BSDs (an event per folder, then the tree is listed again and compared - a path that
went and one that came with the same inode are a rename; files are compared at least once a second), a comparison of listings every 500 ms on other POSIX
systems, `ReadDirectoryChangesW` on Windows. Where the system has nothing (boards, the browser, DOS) and when the natives cannot be loaded, the watcher
compares listings itself in `Poll()` - a rename is then a delete and a create.

**On the program's thread.** With threads - the VM, a native build with fire threads - each watcher has a thread that waits for the system; once the folder
was quiet for `Delay` it asks the program for its turn (`hostRequest`, the service of the package), and the handlers run on the program's thread at its next
safe point (SPEC `#globaljobs`): in a UI program between two cycles of the window, in a script at the jump back of a loop and while it waits (`Sleep`,
`WaitForChanges`, a wait for a socket) - not inside a call of a native such as `IO.File.Exists`. Without threads (`Listening` false) the program calls
`Poll()` itself, for example from `Root.onTick`.

## Errors

`IO.FileNotFoundException`, `IO.DirectoryNotFoundException`, `IO.FileExistsException`, `IO.PermissionException` (the system or the host's policy), otherwise
`IO.IOException` - they come from `io`.

## From `io` to `filesystem`

`io` alone has no file classes. A program that uses files adds `#import "filesystem"` (it brings `io` along); a program written for the older names of `io` changes them so:

| older name in `io` | in `filesystem` |
|---|---|
| `IO.Path.FileName`, `Stem`, `Extension`, `Parent`, `FullPath` | `GetFileName`, `GetFileNameWithoutExtension`, `GetExtension`, `GetDirectoryName`, `GetFullPath` |
| `IO.Path.Temp()`, `Separator()`, `IsRooted` | `GetTempPath()`, `DirectorySeparatorChar`, `IsPathRooted` |
| `IO.Directory.Create`, `Current()`; `GetFiles(path, pattern, recursive)` | `CreateDirectory`, `GetCurrentDirectory()`; `recursive` is still accepted (or `IO.SearchOption.AllDirectories`) |
| `IO.File.ModifiedTime(p)` (seconds with unit `s`) | `GetLastWriteTime(p)` (a `DateTime`) |
| `new IO.TextReader(path)`, `new IO.TextWriter(path[, append])` | `IO.File.OpenText(path)`, `IO.File.CreateText(path)` / `AppendText(path)` - the readers and writers take streams |

Tests: `packages/filesystem/testing` (`forge test packages/filesystem/filesystem.fireproj`, also with `--engine native`).
