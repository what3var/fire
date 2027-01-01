# The package `automation`

`#import "automation"` gives the [build and publish scripts](../tools/automation.md) of a project the namespace `Automation`. A program that uses it does nothing on its own: forge starts it and does
what it asks for. Only the main thread of a script may call the package, and the standard input belongs to it.

## `Script`

| Member | |
|---|---|
| `Project`, `Solution` | the project whose script runs (`undefined` in a script of the solution) and the solution (without a `.firesln`: one with just this project) |
| `Step` | why it runs: `Step.Build` or `Step.Publish`. A build script also runs in a publish |
| `Options`, `PublishOptions` | what the caller wants: target, mode, compiler; for a publish also folders and `Clean`. A new object each time |
| `Log(text)`, `Warn(text)`, `Fail(text)` | a line of the log, a warning of the build, the end of the script with an error |
| `Progress(text, done, total)` | what the script is doing |
| `Run(program, args, directory, timeout)` | runs a program to its end, its output in the log; an exit code other than 0 throws. Needs `"run"` |
| `Secret(name, required)` | `FIRE_SECRET_<NAME>` of forge. Needs `"secrets"` |
| `WriteText(path, text)` | writes a file only when its text changes; `true`: written. Relative to the project |
| `Pack(folder, archive, level = 6, filter)` | packs a folder, or the content of several (`List<string>`), into `.zip`, `.tar.gz`, `.tgz` or `.tar` and gives the full path of the archive ([below](#packing)). Both relative to the project |

## `Project` and `Solution`

| Member of `Project` | |
|---|---|
| `Name`, `Tag`, `Type`, `Version`, `Description`, `Author` | from the project file |
| `Setting(name, otherwise)` | any other setting as text, also one only your script knows; nested ones with a dot: `"signing.certificate"` |
| `File`, `Directory`, `BuildDirectory`, `PublishDirectory`, `WorkDirectory` | the paths, for the target of the caller; `WorkDirectory` is for what the script keeps |
| `Build(options)`, `Publish(options)` | a `BuildResult` / `PublishResult`; without options: those of the caller. It says `Target`, `Arch`, `Mode`, `Version`, `Program`, `FileName`, `Folder`, `UpToDate`, `Warnings`, `Duration`; after a publish also `PublishFolder`, `Folders`, `Files` |
| `Files(source)` | what a copy of `Source.Program`, `Libraries`, `AllBinaries`, `Assets` or `Everything` takes |
| `Copy(source, to, recursive, pattern, filter)` | copies that, or a file or folder (relative to the project) |
| `Delete(path, recursive, pattern, filter)` | deletes a file or folder of the output |
| `Clean(CleanTarget.Build)`, `Clean(CleanTarget.Publish)` | empties `out/` or the publish folder |

`Solution` has `Projects` (in build order), `Current`, `Find(name)`, `Tagged(tag)`, `Name`, `Version`, `File`, `Directory`, `PublishDirectory`, `Build`, `Publish` (lists of results), `Copy`, `Delete`
and `Clean`.

**Paths.** The target of `Copy` and the path of `Delete` are relative to the folder of the step: `out/<arch>` in a build script, `pub/<arch>` in a publish script. `"."` is that folder.
`Copy`, `Delete` and `Clean` give the number of files.

**What is copied.** `pattern` picks by name (`"*.pdf"`, `"*.{png,svg}"`), `filter` by anything a `ProjectFile` knows: `Path`, `RelativePath`, `Name`, `Extension`, `Size`, `Modified`, `Action`,
`Hidden`, `ReadOnly`.

**Options of a build.** `Target`, `Mode`, `Engine`, `Toolchain`, `Output`, `Defines`, `Rebuild` and `Resources`: name -> file, more [resources](../stdlib/resources.md) for the program (the file relative to
the project). The program finds one with `Resource.Find("name")`, which gives `undefined` when it was built without it. They may be large. When a file changes, the program is built again. A library cannot
take them, and neither can `Solution.Build` or `Solution.Publish`: say it for one project.

**What is never deleted:** sources and assets of a project, a folder with a project or a repository, a drive, the home folder.

## Packing

`Script.Pack` gives **the same bytes for the same files**, on every machine and on every day: the names are sorted, every time is 1980-01-01, a file is a program (`rwxr-xr-x`) or not (`rw-r--r--`). It is a
program when it may be started here, or when it begins like one (ELF, Mach-O, `#!`) - Windows knows no such right. An archive that would not change is not written again, so what is built with it stays up to
date. Empty folders are kept, the `.firepublish` of a publish folder is left out, a link to a file becomes the file. A link to a folder is an error, and so is an archive inside the folder it packs.

With a `List<string>` of folders their content lies side by side in the archive; a file that two of them have is an error. `filter` gets each name in the archive (`docs/a.md`; a folder ends with `/`) and says
whether it comes along: `Pack(folder, "out/a.zip", 6, (string name) => { return !name.EndsWith(".pdb") })`. So files that are elsewhere are packed without copying them first.

The sizes and the SHA-256 of the files are in the archive too: a `.zip` has them in its directory, a `.tar.gz` in a list at its very start (in empty gzip members, which `tar`, `gunzip` and Python skip), a
`.tar` has none. `Platform.ArchivePayload` of the package [`platform`](platform.md#payload) reads them.

An installer gets its files this way:

```fire
// automation/build.fire of the project with the tag "installer"
#import "automation"
#import "filesystem"

var project = Automation.Script.Project
var options = Automation.Script.Options
if (Automation.Script.Step == Automation.Step.Publish) {
    // forge has published the other projects already
    options.Resources["payload"] = Automation.Script.Pack(Automation.Script.Solution.PublishDirectory, IO.Path.Combine(project.WorkDirectory, "payload.tar.gz"))
}
project.Build(options)
```

## Examples

Two systems, each in its folder, with the manuals:

```fire
// automation/publish.fire
#import "automation"
#import "filesystem"

var project = Automation.Script.Project

foreach (target in ["windows", "linux"]) {
    var options = new Automation.PublishOptions()
    options.Target = target
    options.Clean = true                        // nothing left over from the last time
    var result = project.Publish(options)
    project.Copy("docs", IO.Path.Combine(result.PublishFolder, "docs"), pattern: "*.pdf",
                 filter: (Automation.ProjectFile file) => !file.Name.StartsWith("draft-"))
}
```

Signing; the project says `"needs": { "run": [ "signtool" ], "secrets": [ "signing" ] }`:

```fire
// automation/publish.fire
#import "automation"
#import "filesystem"

var project = Automation.Script.Project
var result = project.Build(Automation.Script.Options)
project.Copy(Automation.Source.Everything, ".")

if (result.Target == "windows") {
    // the copy is signed: the file in the build folder stays as forge built it, and up to date
    var program = IO.Path.Combine(project.PublishDirectory, result.FileName)
    Automation.Script.Run("signtool", ["sign", "/fd", "SHA256", "/f", project.Setting("signing.certificate"),
                                       "/p", Automation.Script.Secret("signing"), program], timeout: 2min)
}
```
