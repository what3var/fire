# Build and publish scripts

A project can bring two fire scripts: `automation/build.fire` runs when it is built, `automation/publish.fire` when it is published. Without them forge does what it always does; with them
the script decides, and forge still does the work. The classes a script uses are in the package [`automation`](../packages/automation.md).

```fire
// automation/build.fire
#import "automation"

var project = Automation.Script.Project
Automation.Script.WriteText("Version.fire", "class Version { public static readonly string Text = \"" + project.Version + "\" }\n")
project.Build(Automation.Script.Options)
```

`forge new "Build Script" <folder of the project>` makes the standard script (in spark: *Add > Add new file...*), `"Publish Script"` the other one, `"Solution Build Script"` and
`"Solution Publish Script"` those of a solution, whose `automation/` lies beside the `.firesln`. The standard scripts do exactly what a build without them does. (When a project lies in the
folder of its solution, that `automation/` belongs to the project.)

## The entry in the project file

Nothing has to be written there while the files have these names. A project or a solution can say more:

```json
"automation": {
  "build": "automation/build.fire",
  "publish": "automation/release.fire",
  "references": [ { "project": "../Tools/Helpers.fireproj" }, { "package": "fire-hash" } ],
  "needs": { "run": [ { "name": "signtool", "why": "signs Shop.exe" } ], "secrets": [ "signing" ] }
}
```

| Field | Meaning |
|---|---|
| `build`, `publish` | the script, relative to the project; `""`: none, although the file is there. A named script that is missing is an error |
| `references` | libraries for the scripts alone |
| `needs` | what goes [beyond the frame](#what-a-script-may-do) |

In spark the two names are in *Project > Project Properties...*: the build script on the page *Build*, the publish script on *Publish*, those of the solution on *Solution*. Empty is the script of the usual
name when it is there, `none` writes `""`.

To the program of a script belong all fire sources and markup files with the build action [`automation`](projects.md#build-actions) and the references. Only the script itself has statements at the
top level. The classes of the project are not in it - the project may be written for a microcontroller; what both need goes into a library. A script always runs on the machine that builds, in the
VM, with 64-bit `int` and `float`; `#if AUTOMATION` is set.

## When which script runs

| Command | Scripts |
|---|---|
| `forge build App.fireproj` | `build.fire` of the projects it refers to (in build order, each once - they may write source), then its own |
| `forge run`, `forge test`, `forge bytecode` (F5) | the same; the program itself is compiled after the script, `Build()` only says where it will be |
| `forge build All.firesln --all` | `build.fire` of the solution, else those of its projects |
| `forge publish All.firesln` | `publish.fire` of the solution, in it those of the projects |
| `forge publish All.firesln -p App` | that of App alone |
| opening a project, analysis, `forge plan`, `forge build --check`, a package that is installed | none |

`Build()` on the script's own project is the build forge has, not the script again; so is `Publish()` in a publish script. `Build()` in `publish.fire` goes through `build.fire`, and another project
always goes through its own script. When scripts wait for each other, the build ends with the chain: `App (build.fire) -> Tool (build.fire) -> App`. A script runs at every build: forge cannot know
what it reads. Its steps are as thrifty as ever - nothing is compiled or copied twice.

After `publish.fire` forge does what belongs to every publish: what the script copied into the first folder of `publish.targets` also goes into the others, and the folder gets its mark
`.firepublish`. Files a script writes itself stay in the first folder.

## Errors, cancelling, output

What a script prints is the log. When a step fails, its method throws an `AutomationException`; uncaught, the script and the build end with it, with exit code 1 and the place:
`error: automation/build.fire:12: ...`. `Script.Fail(text)` ends the build with your own message, any other exception and `terminate(n)` with a code other than 0 do as well. A script that is missing,
a wrong entry and a missing confirmation end with 2, before anything runs.

When the build is cancelled, the step that runs is stopped and the next call of the script throws a `CancelledException`, so `finally` runs. After five seconds forge ends the script with everything
it started.

## What a script may do

Every script runs in a frame, your own too:

| | Without a question | With an entry in `needs` |
|---|---|---|
| write, delete | the folder of the solution (without one: of the project), a folder for temporary files | `"write": ["../shared", "~/Desktop"]` |
| read | the same, fire itself, the installed packages | `"read": ["~/certs/shop.pfx"]` |
| network | nothing | `"network": ["api.example.com:443"]` |
| programs | none (the compilers are started by forge) | `"run": ["git"]` |
| environment | `PATH`, `HOME`, the language, `FIRE_*` without secrets | `"environment": ["CI_COMMIT"]` |
| secrets | none | `"secrets": ["signing"]` - the variable `FIRE_SECRET_SIGNING`; the log shows `***`. Two names for one variable (`a-b`, `a_b`) are an error |
| native libraries | those of `io`, `filesystem`, `net`, `tls`, `process`, `console`, `time`, `compression`, `hash` | `"native": ["sensorkit"]` |

Paths are relative to the project; `~/` is the home folder. An entry can say why: `{ "name": "git", "why": "reads the commit" }`. Inside the solution `.git/`, `automation/`, project and solution
files and `fire.native.json` are protected: only an entry in `write` for exactly that path opens one. What a script asks forge to do - copy, delete, the output of a build, the folders of a publish -
is held to the same rules. While forge works for a script, the script stands still.

A program that `run` allows can do all that you can: the frame ends there. What the frame holds and what not is in [Sandbox](../spec/SANDBOX.md#the-frame).

### Programs of the project itself

`"run": ["./tools/sign.sh"]` names a file of the solution. What it does was confirmed with it, so its content belongs to the hash of the scripts: when it changes, forge asks again, and
no script of the build changes it - not by itself and not by a copy, a deletion or a build that forge does for it. The same goes for a library file in `native` and for the files of the solution that
a toolchain command of `fire.native.json` names. forge sees the file that is named, not what it starts or reads in turn: list a script, not `sh` with a script as its argument.

A program that the build makes itself can therefore not be listed: put what it does into a library under `references`.

**Never as an administrator.** When forge itself runs as root or elevated, it starts no script; a container can allow exactly the scripts it knows with [`--trust <hash>`](#on-a-server).

## Whose scripts are these?

fire cannot check who wrote a project. So it remembers what you have said about it, in `trust.json` beside your `toolchain.json`:

| | Which | What forge asks |
|---|---|---|
| **own** | made with `forge new` or spark on this machine, or `forge trust <file> --own` | nothing |
| **known** | cloned from a publisher that you know (`forge trust --publisher github.com/owner`) | what goes beyond the frame |
| **unknown** | everything else | the same, and one warning at the first build |

On the command line forge asks in the terminal; without one it ends with exit code 2 and says what to do. After a change it asks for what is new in `needs`; when the scripts themselves, a library of
theirs or a program of the solution they start have changed, it asks again for all that was confirmed - the same permission may do something else now. Scripts without `needs` get a line in the log. A
copy in another folder is asked for again. When a script of a build changes what another script of the same build uses, that one does not run.

| Command | |
|---|---|
| `forge trust <solution \| project>` | shows what its scripts need and confirms it |
| `forge trust <...> --show` | the hash of the scripts and what they need, confirms nothing |
| `forge trust <...> --own`, `--remove` | it is your own; forget it, and the [secrets](#secrets) kept for it |
| `forge trust <...> --secret <name> [--remove]` | keeps a [secret](#secrets) for its scripts, or forgets it |
| `forge trust <...> --hash <hash>` | for a tool that has shown the question: confirms the scripts only when they still have this hash; an empty one says only that the user knows that the publisher is unknown |
| `forge trust --publisher <host/owner> [--remove]` | a publisher you know |
| `forge trust <... \| folder> --cloned <address>` | where it was cloned from: a project, or a folder with everything in it (a tool that clones says it, spark does) |
| `forge trust [--json]` | the list |

Commands in a `fire.native.json` of the solution (a custom toolchain, `buildCommand`) are in the same question once the solution has scripts, and so are the `args` and `libs` of a toolchain: a compiler
can be told to start other programs (`-B`, `-fplugin`). The files they name in the solution belong to the hash and are protected.

The folder with `trust.json` is hidden from every script, whatever its `needs` say.

### In spark

A build that needs an answer opens the question in spark: what the scripts want, each with the program or folder it means and the reason the project gives. *Allow* confirms exactly these
scripts and builds again, *Without Scripts* builds once without them, *Show Scripts* opens them. Two boxes say that the project is your own, or that you know the publisher it was cloned from. Unsaved
changes of the scripts are saved with the answer.

The first start (F5) of a project whose publisher is not known asks too, also without scripts: its program runs with all your rights. *Tools > Options > Trust* shows the projects, cloned folders and
publishers and takes them back. In a project of your own, spark offers to add what the frame refused to `needs`.

In the build log the lines of a script stand indented below its name.

## Secrets

`Script.Secret("signing")` reads the environment variable `FIRE_SECRET_SIGNING`. Without it, the secret comes from a store in your user account:

```sh
forge trust Shop.firesln --secret signing       # asks for it without showing it; a pipe works too
```

The store is the key ring of the desktop on Linux (Secret Service, `secret-tool`), the keychain on macOS and a file encrypted for your account (DPAPI) on Windows. A Linux machine without a key ring gets
`secrets.json` beside `trust.json`, readable by you alone and *not* encrypted; forge and spark say so before you type the secret. A secret is kept for one solution at its place: another project that asks for the same name does not get it. When
nothing is there, forge asks in the terminal and spark in a dialog. On a server set the variable.

## Debugging a script

*Debug Script* in the menu of `automation/build.fire` or `automation/publish.fire` in the explorer of spark builds or publishes with this script under the debugger: breakpoints, steps and variables as
in a program. `forge build <project> --debug-script [<script>=]tcp:<host>:<port>;token=<token>` does it for another debugger ([protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)). The debugger waits for as long as you
do; the frame holds as ever.

## The compiled scripts

forge keeps compiled scripts in `fire/cache/automation` of your local application data and compiles again when a script, a library of it or fire changes. Of the old ones the 40 used last stay, for 30
days at most.

### On a server

`forge publish Shop.firesln --trust <hash>` runs exactly the scripts with this hash (`forge trust --show` prints it; it covers the scripts, their libraries, `needs` and
[what these start in the solution](#programs-of-the-project-itself), and is the same on every machine). `--trust all` is for a server that builds only your own projects; it does not work as root. `--no-scripts` or `FIRE_SCRIPTS=off` builds without scripts.
