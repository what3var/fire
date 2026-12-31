# Processes: `#import "process"`

The standard library `process` starts other programs, talks to them through their standard input, output and error, waits for them and reads their exit code. It
works the same in the virtual machine and in native programs (Linux, macOS, Windows); a board (ESP32, FreeRTOS) and the browser cannot start processes
(`Process.IsSupported` is `False`, `Start` throws a `ProcessException` with `ProcessCodes.NotSupported`).

## Run a program and take its output

```fire
#import "process"

var r = Process.Run("git", ["status", "--short"])
print("exit code " + r.ExitCode)
print(r.Output)
if (r.Error != "") { print("errors: " + r.Error) }
```

`Process.Run(file, args, options, timeout)` starts the program, gives it an empty standard input, collects everything it writes and returns a `ProcessResult`
(`ExitCode`, `Output`, `Error`, as text from UTF-8). With a `timeout` ([a time limit](../language/20-time.md#time-limits): `20s`, a `TimeSpan` or milliseconds) a program that runs longer is ended and a
`ProcessException` is thrown.

The program is a path or a name that is looked up in `PATH` (on Windows also with `.exe`). **Every argument reaches the program as it is** - there is no
shell in between, so blanks and quotes need no escaping. A shell command line is run by starting the shell: `Process.Run("sh", ["-c", "ls | wc -l"])`,
`Process.Run("cmd", ["/c", "dir"])`.

The arguments are a `string[]` or a `List<string>` (`Process.Run` and `Process.Start` alike; any other array or `IEnumerable` too - its elements as their
text); `undefined` is none. One string (`Process.Run("sh", "-c ls")`), a value of another kind or an `undefined` element is an `ArgumentException` that
says so.

## Start, talk, wait

```fire
#import "process"
#import "io"

var options = new ProcessOptions()
options.RedirectInput = true
options.RedirectOutput = true
var p = Process.Start("sort", [], options)

var input = new IO.TextWriter(p.StandardInput)
input.WriteLine("pear")
input.WriteLine("apple")
input.Close()                         // the end of the input: sort writes its result

var output = new IO.TextReader(p.StandardOutput)
foreach (line in output) { print(line) }   // apple, pear
p.WaitForExit()
print(p.ExitCode)
p.Close()
```

| `ProcessOptions` | |
|---|---|
| `WorkingDirectory` | the folder the program starts in (default: the current one) |
| `Environment` | its environment variables as a `Dictionary<string, string>` (default: those of this program, `Environment.Variables`, with what it `Set`) |
| `RedirectInput`, `RedirectOutput`, `RedirectError` | the pipe becomes a stream of this program (otherwise the process uses the console of this program) |
| `MergeError` | the standard error goes into the standard output: one stream, in the order it was written |
| `Hidden` | starts it without a window - a helper (a compiler, git, a server on stdio). Windows: a console program gets no console window (`CREATE_NO_WINDOW`), a program with a window is told to start hidden (`SW_HIDE`); the streams that are not redirected are this program's. POSIX: no effect |
| `NewConsole` | Windows: a console program gets a console window of its own (`CREATE_NEW_CONSOLE`), also when this program has a console it could share; `Hidden` wins. POSIX: no effect (no terminal window is opened) |

| `Process` | |
|---|---|
| `Process.Start(file, args, options)` | starts it and returns at once |
| `StandardInput`, `StandardOutput`, `StandardError` | `ProcessStream`s (IO streams) of the redirected pipes; `new IO.TextReader(...)` / `new IO.TextWriter(...)` read and write text |
| `WaitForExit()`, `WaitForExit(timeout)` | waits until it has ended (`True`), or until the time is up (`False`; `5s`, a `TimeSpan` or milliseconds) |
| `HasExited`, `ExitCode`, `Id` | whether it has ended, its exit code (a process ended by a signal: 128 + its number), its process id |
| `Kill` | ends it at once |
| `OnOutput`, `OnError`, `OnExit`, `Pump()` | the lines it writes as events (below) |
| `Close` | releases the pipes; the process itself goes on if it still runs (the destructor closes too) |

Reading from a pipe waits until the process writes something or closes the pipe; `ProcessStream.ReadAvailable(buffer, offset, count)` takes only what is
there (`-1`: nothing yet). Writing waits until the pipe has taken everything.

### Console windows on Windows

A console program started by a program that has no console window of its own (a program with a window, an IDE) would get a new console window from
Windows - for a helper whose streams are all redirected that is an empty window that pops up and goes. `Process.WindowMode(options)` says what happens:

| `WindowMode` | when | on Windows |
|---|---|---|
| `"hidden"` | `Hidden` | no console window, `SW_HIDE` |
| `"console"` | `NewConsole` | a console window of its own |
| `"hiddenWithoutConsole"` | neither, but input, output and error are all redirected (`MergeError` counts for the error) - always so for `Process.Run` | no console window when this program has none; otherwise it shares this program's console (as before). The windows a program opens itself are shown (`Hidden` hides the first one: a helper with a window of its own is started this way instead) |
| `"inherit"` | the rest | it shares this program's console, or gets a new window when there is none (the default of Windows) |

So `Process.Run` never opens a console window from a program with a window, and a console program that shares a console with its caller (a password
prompt of git in a terminal) still works there. POSIX processes have no windows: the options change nothing there.

## The lines as events

A program that shows what another program writes while it runs - a build log in an editor, a progress display - sets `OnOutput` (and `OnError`); each
complete line comes without its line break:

```fire
#import "process"

var options = new ProcessOptions()
options.MergeError = true             // errors and output in one stream, in their order
var build = Process.Start("make", ["all"], options)
build.OnOutput = (string line) => print("make: " + line)
build.OnExit = (int code) => print("make ended with " + code)
build.WaitForExit()
```

The events never interrupt the program: they are delivered by `Pump()`, which reads what is there **without waiting**, and by `WaitForExit()` and
`HasExited`, which call it. A user interface calls `Pump()` in its loop (`root.OnTick`), so the window stays responsive while the process runs. `OnExit`
comes once, after the last line. The output must be redirected (`RedirectOutput` or `MergeError`, `RedirectError` for `OnError`); do not read the same
stream yourself then.

## Waiting does not block the other threads

The natives of the library only ask - is there output, has the process ended - and never wait themselves; the waiting is done in fire with short `Sleep`s (1
ms at first, up to 10 ms). A fire thread that waits for a process does not hold the library: the other threads, `terminate` and the main program go on.

## Elevated: as root or administrator

A program that has to change the system - install git, write to `Program Files` or `/usr` - starts that one step **elevated**: the system asks the user
(the UAC dialog on Windows, the polkit dialog of `pkexec` on Linux and the BSDs, the authorization dialog of macOS), and only the started process runs with
the rights; this program stays as it is.

```fire
#import "process"

if (Process.ElevationMethod == undefined) { print("this system cannot ask for root here") }
try {
    var r = Process.RunElevated("apt-get", ["install", "-y", "git"])
    print("exit code " + r.ExitCode)
    print(r.Output)
} catch (ProcessException e) {
    if (e.Code == ProcessCodes.ElevationDenied) { print("the user said no") }
    else { print(e.Message) }
}
```

| `Process` | |
|---|---|
| `Process.IsElevated` | whether this program runs elevated already: root (effective user 0), or an elevated administrator on Windows |
| `Process.ElevationMethod` | how the system is asked here: `"elevated"` (already elevated: an ordinary start, no question), `"runas"` (Windows), `"pkexec"`, `"sudo"`, `"osascript"` (macOS); `undefined`: no way |
| `Process.RunElevated(file, args, options, timeout)` | runs it elevated to its end: a `ProcessResult` (below what each way can give) |
| `Process.StartElevated(file, args, options)` | starts it elevated and returns its `Process` (waiting, `ExitCode`, `Kill`, the redirected pipes as with `Start`) |
| `Process.RunElevatedWith(method, ...)`, `StartElevatedWith(method, ...)` | the same with a given way (the tool - `pkexec`, `sudo`, `osascript` - is looked up in `PATH`) |
| `Process.ElevationMethodOf(platform, elevated, path, askpass)` | the choice of `ElevationMethod` for a given system (for tests and for a first-start assistant that explains it) |
| `Process.ElevatedCommand(method, tool, file, args, workingDirectory)` | the words that would run, without running them (to show the user, and for the tests of the quoting) |
| `Process.CpuTimeOf(pid)` | the CPU time (user + system, ms) of any process this program may look at - Windows `GetProcessTimes`, macOS `proc_pidinfo`, Linux `/proc` (run on Linux only so far; Windows compiled with MinGW, macOS not compiled yet); `-1`: not known |
| `Process.MemoryOf(pid)` | its memory now (bytes: the resident set, on Windows the working set); `-1`: not known |
| `Process.Which(name, path)` | the path of a program as `which` / `where` find it (`path` undefined: `PATH`; on Windows with `PATHEXT`); `undefined` when there is none |

How each way runs the program - **every argument is passed as a word of its own, never through a shell line made from the text of the arguments**:

| Way | What runs | Output | Declined |
|---|---|---|---|
| `pkexec` (Linux, BSD; first choice) | `pkexec /full/path args...`; with a `WorkingDirectory`: `pkexec /bin/sh -c 'cd "$1" \|\| exit 1; shift; exec "$@"' sh <folder> /full/path args...` (a fixed script, the folder and the arguments as its parameters) | `Output`, `Error` (or merged) | exit code 126 (dismissed, not authorized) or 127 (no agent that can ask): `ElevationDenied` |
| `sudo` (only when `SUDO_ASKPASS` is set) | `sudo -A -- /full/path args...` (the folder as with pkexec) | `Output`, `Error` | sudo's own exit code 1 - it cannot be told from the program's |
| `osascript` (macOS) | `osascript -e 'do shell script "…" with administrator privileges without altering line endings'`: each argument quoted for `sh` (`'…'`, a `'` as `'\''`), that line as an AppleScript string (`\` and `"` escaped) | `Output` with the error in it; the exit code of the program comes back (RunElevated appends `printf '\nfire-exit:%d' "$?"` and takes it off) | error -128: `ElevationDenied` |
| `runas` (Windows) | `ShellExecuteExW` with the verb `runas`, `SEE_MASK_NOCLOSEPROCESS`: the arguments quoted by the rules of the C runtime; the exit code from the handle of the process | **none**: an elevated process cannot write into the pipes of a process that is not - `Output`/`Error` are `undefined`, the program gets a console of its own | UAC declined (`ERROR_CANCELLED`): `ElevationDenied` |

A program without a `/` is looked up in `PATH` first (pkexec, sudo and macOS give the elevated program a `PATH` of their own; an empty entry of `PATH`,
the current folder, is skipped). `ProcessOptions.Environment` is not passed on: the elevated process gets the environment that pkexec, sudo, macOS or
Windows give it. The standard input is that of this program (pkexec and sudo may ask for the password in its terminal when there is no dialog). Without
a way at all (no pkexec, `sudo` without `SUDO_ASKPASS`, a board) `RunElevated` and `StartElevated` throw `ElevationUnavailable` - the program tells the
user to run the step in a terminal with `sudo` then. With `ElevationMethod` `"elevated"` everything is an ordinary `Run`/`Start`, output included.

The tests run without asking anybody: they put fake `pkexec`, `sudo` and `osascript` scripts first in `PATH` (the fake `osascript` reads the AppleScript
back and runs the line with `sh`) and pass arguments with blanks, quotes, `$`, backticks, `;`, `*`, `&`, `|`, `>` and backslashes through every way;
the line of `runas` is compared with what the C runtime splits back. The real `ShellExecuteEx` path is compiled with MinGW but cannot run here.

## Owned processes

A process started with `ProcessOptions.Owned = true` belongs to this program - the way an IDE owns the programs it runs (spark does so with everything it starts,
[spark.md, Process ownership](../tools/spark.md#process-ownership)):

```fire
var options = new ProcessOptions()
options.Owned = true
var p = Process.Start("forge", ["run", "app.fire"], options)
Sleep(1s)
print(p.TreeIds)    // the processes it started that were recorded: here the VM forge started
p.KillTree()        // forge, the VM and what the program started - by their recorded ids
Process.KillOwned() // at the end of this program: every owned process that still runs, with its tree
```

* **It ends with this program**, also when this program crashes or is killed: the process gets `FIRE_OWNER_PID` (the id of this program, `Process.CurrentId`), and forge and
  the VM `fire` - also those it starts in turn, they inherit the variable - wait for the end of that process in a thread of their own and then end (exit code 143): Windows
  `OpenProcess` + `WaitForSingleObject`, Linux `pidfd_open` + `poll`, macOS and the BSDs `kqueue` (`EVFILT_PROC`, `NOTE_EXIT`), elsewhere `kill(pid, 0)` every 250 ms - a thread that
  sleeps, the program itself does not pay for it. Without the variable (a program not started so) nothing of this happens. Programs that are no fire programs do not watch the
  variable: they end with the tree (below) when the owner ends normally, and when a fire process of the tree notices that the owner is gone it ends what the tree recorded.
* **Its tree is recorded**: the process gets `FIRE_PROCESS_REPORT`, a file of this library in the temporary folder (in front of the reports this program belongs to itself,
  separated by `;` on Windows and `:` elsewhere). Every VM writes `<pid> <start time>` of itself into each of them when it starts - the VM that `forge run` or `forge test` started
  too -, and this library the line of every process a fire program starts. `KillTree` ends the recorded processes, the innermost first, then the process itself; a recorded
  process whose start time is no longer that of the id (the system gave the id to another process) is left alone. On Linux `KillTree` also ends what `/proc` names as
  children of the process and theirs: what a tool that is no fire program started (a shell script its tools, a compiler driver its compiler) is in no record, and a child that
  stayed would keep the pipes of the process open - a reader would wait for their end for ever. `Close` removes the record: close the handle when the process
  has ended (or after `KillTree`).
* `Process.IsAlive(pid)` says whether a process runs (one that has ended and waits for its parent - a zombie - does not).

The rules are in `native/base/fire_lifeline.h` (forge and the VM) and in `fire_bridge_process.h` (this library).

## Errors

Everything that goes wrong is a `ProcessException` with `Code`, a value of the enum `ProcessCodes` (printed it shows its name, `e.Code!int` is the number
of the bridge):

| `ProcessCodes` | |
|---|---|
| `FileNotFound` | the program was not found |
| `Permission` | it may not be run |
| `DirectoryNotFound` | the working directory cannot be used |
| `NotSupported` | this platform has no processes |
| `NotExited` | `ExitCode` of a process that still runs |
| `InvalidHandle` | the process was closed |
| `ElevationUnavailable` | there is no way to start a process elevated here (`RunElevated`, `StartElevated`) |
| `ElevationDenied` | the user declined the question of the system (UAC, pkexec, macOS) |
| `InvalidArgument`, `Other` | a wrong argument; any other error of the operating system (with its message) |

Writing to `StandardInput` of a process that has ended or closed its input is a `ProcessException` (`Other`, "The process does not read its input any
more.") - not the end of this program: a fire program ignores SIGPIPE (POSIX). The processes it starts get SIGPIPE back at its default before
their `exec`, so `head`, `git` or `yes | head` behave as when a shell starts them.

## How it works

`packages/process/native/fire_bridge_process.h` (C99, also with TinyCC) is the one implementation (in the VM a shared library built from it, natively part of the program). POSIX:
`fork` and `execvp` (an error of `exec` comes back through a pipe, so `Start` reports "not found" at once; the child sets SIGPIPE back to `SIG_DFL` first), pipes that do not block. Windows: `CreateProcessW`
with anonymous pipes (the ends of this program do not wait), the command line quoted by the rules of the C runtime (each argument arrives as it was given),
a Unicode environment block. Elevated: `pkexec`/`sudo -A`/`osascript` are started like any process (the words built in C, `fire_proc_elevatedArgv`), Windows uses `ShellExecuteExW` "runas" and waits on the handle of the process. The tests: `forge test packages/process/process.fireproj` (also with `--engine native`).
