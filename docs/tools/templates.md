# Templates

A **template** is a folder with the files that a new file or a new project is made of. The editor (spark) shows all templates in one flat list - the ones that ship with fire, your own and
those that packages bring, side by side - with an icon, a title, a short description and where it comes from (`Local` or `From PackageName 1.2.3`), and a search bar above.

```
File > New > Solution...      a solution with a project after a template (the open solution is closed first)
File > New > Project...       a project after a template, added to the open solution
File > New > Script...        a file after a code template (Script, Fire Class, FXML Window, FXML View, Circuit, Markdown, and yours)
File > New > Markdown         a new Markdown document
File > New > Raster Image     a new picture

right click on a solution     Add > New Project...
right click on a project or   Add > Add new file...      the list of code templates
a folder of it                    Add class / Add view / Add window / Add biscuit / Add simulation / Add markdown    only the name is asked
```

The name is typed in a box, and the extension of the template is shown behind it and added automatically (`Greeter` + `.fire`; a typed `.fire` is not doubled). **FXML Window** and
**FXML View** make two files: the markup `Name.fxml` and its code-behind `Name.fxml.fire` (`[Markup] class Name : NameBase { ... }`; the attribute `[Markup]` is in it from the start, [E8032](errors.md) otherwise when markup uses the class; [UI markup (.fxml)](../ui/markup.md)); the markup opens in the editor. A project or a solution also
asks for the folder. **Markdown** makes `Name.md` with a heading; spark's *Add markdown* (context menu of a project or folder in the Solution Explorer) uses `Code/Markdown`, as *Add class*, *Add view* and *Add biscuit* use `Code/Fire Class`, `Code/FXML View` and `Code/Circuit`.

## Where templates are

| folder | what |
|---|---|
| `Templates/` next to the program | what ships with fire (`Code/` and `Project/`): the folder `templates/` of the repository - the build of spark copies it there, `forge package-dist` puts it next to forge |
| `~/spark/templates/` | your own, the same layout |
| `Templates/Package/Name_1.2.3.4/` (and the same below `~/spark/templates/`) | templates of a package, laid out by hand: `Code/` and `Project/` (or `Projekt/`) below it |
| `templates/` in an installed package | what a package brings itself (below) |

Below each of these, `Code/Title/` is a **code template** (files for a project that exists) and `Project/Title/` a **project template** (a whole project). The names of the folders are found
without regard to case. Every folder directly below `Code` or `Project` is one template; its name is the title.

## On the command line: `forge templates`, `forge new`

forge reads the same folders, so spark and the command line have the same templates:

```
forge templates [--json]                       the list: scope, title, where it comes from, description (--json: every field of the template, its folder and files)
forge new "Fire Class" src --name Greeter      a code template: its files in the folder (the project's name for $project$: the project file of the folder)
forge new Terminal . --name Hello              a project template: ./Hello/Hello.fireproj and the template's files
forge new Library . --name mathkit --solution  a solution ./mathkit.firesln with the project ./mathkit/ (Empty: the solution alone)
forge new fire-fsm:"State Machine" . --name door   the template of a package (`<package>:<title>`; `Code/` or `Project/` before the title when it is ambiguous)
```

`--root <folder>` reads that folder instead of the one of fire (`FIRE_TEMPLATES` does the same), `--no-user` leaves out `~/spark/templates`, `--no-packages` the
installed packages. A file that exists is never overwritten (`'...' exists already.`, nothing written), as in spark. The code: `native/forge/tools/templates.c` - spark's dialogs take their list from `forge templates --json` and make files, projects and solutions with `forge new` (`tools/spark/services/45_templates.fire`). Without forge spark has no templates.

## A template folder

```
Templates/Code/Fire Class/
    $name$.fire
    template.json            (optional)
```

```
class $class$ {
}
```

The files are copied to where the file or project is made. **Placeholders** in the names of files and folders and in the text are replaced:

| placeholder | value for the name `my-thing` |
|---|---|
| `$name$` | `my-thing` (as typed) |
| `$ident$` | `my_thing` (letters, digits and `_`; a name that does not start with a letter gets an `L`) |
| `$class$` | `My_thing` (the identifier with a capital first letter) |
| `$identlower$` | `my_thing` |
| `$project$`, `$projectident$` | the name of the project that a code template is added to (the project itself for a project template), and as an identifier |
| `$year$`, `$date$` | `2026`, `2026-10-09` |
| `$namespace$` | the namespace of the project that a code template is added to ([The default namespace](projects.md#the-default-namespace): `settings.defaultNamespace`, else its name); empty outside of a project |
| `$namespaceAttr$` | ` namespace="Name"` for the root element of a markup file (a leading space), nothing outside of a project |

**A namespace around the code.** The two lines `$namespaceBegin$` and `$namespaceEnd$` (each alone on its line; also `__namespaceBegin__`/`__namespaceEnd__`) wrap what is between them: in a project the first
becomes `namespace Name {`, the lines between are indented by four spaces, and the second becomes `}` - the style of the files of the repository; outside of a project (no namespace) the two lines just go and the text stays as it is.
*Fire Class*, *Test Class*, *FXML Window* and *FXML View* use it (the markup file of the last two says `namespace="$namespace$"` through `$namespaceAttr$`, and its code-behind class stands in the same namespace); *Script*
has no namespace (top-level code). Project templates do not use it: `$namespace$` there is the name of the new project as a namespace name.

Every placeholder can also be written `__name__` (`__ident__`, ...) for a file system or a tool that dislikes `$` in names. Anything else between the signs stays as it is (`__init__`). Binary files
(a file with a zero byte) are copied unchanged. A file that exists already is never overwritten: nothing is written then, and the editor says which one it is. A name that would leave the
folder is refused.

**`template.json`** is optional - a folder without it is a template with the folder name as its title, no description and a default icon. All fields are optional:

```json
{
  "title": "Fire Class",
  "description": "A script with an empty class that is named like the file.",
  "icon": "class",
  "defaultName": "MyClass",
  "extension": ".fire",
  "open": [ "$name$.fire" ],
  "order": 20,
  "hidden": false
}
```

| field | meaning |
|---|---|
| `title`, `description` | what the list shows |
| `icon` | a picture in the folder (`icon.png` and `template.png` are found without naming them) or the key of a built-in symbol: `file script class window view project console desktop library native empty markdown image package` |
| `defaultName` | the name that is proposed (default: the title without spaces) |
| `extension` | the extension that is shown behind the name (default: the one of the first file with `$name$` in its name) |
| `open` | the files that the editor opens afterwards (default: the first file of a code template, the first script of a project) |
| `beside`, `folder` | the files have their place: `"beside": "project"` (or `"solution"`) puts them into that `folder` beside the nearest project (solution) file, wherever they were asked for (`Build Script`: `automation/build.fire`) |
| `order` | sorting in the list (smaller first, default 100), then by title |
| `hidden` | the template does not show up |
| `empty` | a project template that makes no project (the "Empty" solution) |
| `type` | `exe` or `library`, for a project template without a project file of its own |
| `references` | packages that the project made from it references |
| `addPackageReference` | `false`: a project made from the template of a package does not reference that package (it does by default) |

## Project templates

A project template makes the folder `{location}/{name}` and puts its files there. It should bring a project file, usually `$name$.fireproj`:

```json
{
  "format": 1,
  "name": "$name$",
  "type": "exe"
}
```

Without one, a project file `{name}.fireproj` is made (`"type": "library"` in `template.json` makes a library). A project made from the template **of a package** gets a reference to that
package (`Package` and `Version`), so that what the template uses is there - a desktop template that comes with a UI package builds at once.

### Installer and Uninstaller

Two project templates make the programs that bring yours onto a computer and remove it again. Both are assistants: every page and the window are `.fxml` files with a short code-behind,
the work is done by the package [platform](../packages/platform.md).

| File | What it is for |
|---|---|
| `Product.fire` | what is installed: id, name, the choices offered, shortcuts and file types - usually the only file to change |
| `license.txt` | the license; empty means no license page |
| `images/icon.png`, `images/icon.ico` | the picture at the top and the symbol of the window; the symbol of the program under Windows, and of its window there |
| `i18n/setup.<language>.json` | the texts in en, de, fr, es, pl and ru; `{name}` and `{version}` are those of the product, `{command}` the program of the option `path` (`product.Command`). Another language is another file, and a line in `Texts.fire` |
| `SetupWindow.fxml` | the frame of all pages, and the styles: colours, sizes, for the light and the dark look |
| `pages/*.fxml` | a file for each page. `IsShown()` says whether it comes, `CanGoNext()` whether *Next* works, `IsStep()` whether it counts in "Step 2 of 6" |
| `SetupState.fire` | what the pages share |
| `Prepared.fire`, `PreparingWindow.fxml` | what has to be known before the first page: what is installed, and whether it runs. A thread finds it out; when that takes longer than a quarter of a second, a small window with a running bar is shown until the assistant opens. Later the window asks in a thread as well (`LookForPrograms`). After the click that starts the work the buttons are out of use and the pointer is busy until the programs are closed and the rights are given; then the progress page comes |
| `automation/build.fire` | packs the published files into the installer and tells it the version |
| `testing/pages_tests.fire` | walks through all pages without a window (`forge test`) |
| `testing/real_tests.fire`, `testing/own_home.fire` | installs and removes real files, shortcuts and entries, but in a home folder of the test's own; nothing of the user is touched (Linux) |

**Try it with F5.** Without files to install the program runs in *test mode*: a strip on every page says so, nothing on the system changes, and the first page has a list of what to play - a new
installation, an update, a repair, a newer version, a program that is running, an error in the middle (and the version of another installer, when `Product.fire` names one). `Setup --from <folder>` takes the files of a folder instead.

**Put your program into it:** one solution with your program, `Setup` and `Uninstall`; `"publish": { "enabled": true }` in the project file of the program; its name and id in `Product.fire`. Then
*Publish* (`forge publish Shop.firesln`) builds the program, the uninstaller and at last the installer, and [the script](automation.md) `automation/build.fire` packs the publish folder into it as
`payload.tar.gz`. The result is one file beside the folder: `pub/Shop-1.0.0-linux-x64-setup`. As long as there is no program to pack, the installer is built in test mode, and the log says what is missing.

**The version** stands in one place, the solution: `"settings": { "version": "1.0.0" }` in `Shop.firesln` (without one, the installer's own project). `automation/build.fire` hands it to the installer as the
[resource](../stdlib/resources.md) `version`; the uninstaller reads it from the manifest of the installation.

**Another installer** (InnoSetup, NSIS, ...) **brought your program before?** Name its key in the registry in `Product.fire` with `p.Predecessor`, and the first installation takes it over: the same folder, the same
users, and nothing of it twice in the menu or the list of programs. Name in `p.Predecessor.Brought` what it put into the folder: only that makes way for the new version, everything
else in there stays. A page of its own shows before which files are kept aside, because the new version does not have them or the user may have changed them ([platform](../packages/platform.md#from-another-installer)).

**When it does not work** the last page says why in the user's language (`Reason`, the texts `reason.*`) and names the file (`FailedFile`), then whether everything has been taken back; the English
message is only in the log. An installation that was cut off - no power, a crash - is put right by the next start; the first page says so. Programs that use the files have their page: one with a window
can still ask to save, one without ends at once (Windows cannot close it at all), and the page says which before *Close programs* is pressed.

`Setup --silent` works without a window ([the command line](../packages/platform.md#the-command-line)); the exit code is 0 done, 1 error (everything taken back), 2 wrong call or nothing to install,
3 cancelled, 4 done but a restart is needed, 5 rights are missing, 6 a program is still running.

**A page of your own:** add `pages/MyPage.fxml` with `<local:SetupPage Class="MyPage" ...>` and its code-behind, and put `<local:MyPage Visible="false"/>` where it belongs into the grid `pages` of
`SetupWindow.fxml`. The order there is the order of the steps.

The id in the `Product.fire` of the uninstaller must be the one of the installer. The tags `installer` and `uninstaller` in their project files say when *Publish* builds them
([tags](projects.md#tags-uninstaller-and-installer)).

## Templates in a package

A package brings templates with a folder **`templates/`** (with `Code/` and `Project/` below it), next to the forge file of `ember forge` - like `native/` next to the project of a library:

```
mathkit/
    package.json
    mathkit.fire
    templates/
        Code/Vector Class/$name$.fire
        Project/Math Demo/$name$.fireproj
        Project/Math Demo/main.fire
```

* `ember forge` puts the folder into the package (`templates/...`; the `templates` field of `package.json` can name another folder instead).
* A library **project** that has a folder `templates/` packs it: *Pack Library as Package* takes it along. The folder is not code of the project (the default file patterns leave it out), but it shows up in the
  solution explorer as content.
* `ember install` unpacks the package, and its templates are in the lists of the editor from then on, marked `From mathkit 1.0.0`. They are removed with the package.

## Editing templates

spark's *New Project* and *New File* dialogs show every template with its title and, in a second line, its `description`; a new solution or project goes to
`~/spark/<Name>` unless another folder is written ([spark](spark.md), *New Project / New Solution*).

*File > Templates* in the editor:

* **Open Template...** - the flat list of all templates (code and project, the program's, yours and those of packages); the files of the chosen one (and its `template.json`) open in the **plain text
  editor**. It is tied to no project and does no checks, so `$name$` is no error; the colours follow the extension (fire for `.fire`, markup for `.fxml`, C++ for headers and sources; a placeholder
  counts as a name). A template of the program folder or of a package is not yours to change in place (the folder may be read-only, and an update would overwrite it), so the editor offers a copy first.
* **Copy Template to My Templates...** - copies the folder of any template to `~/spark/templates/Code/{title}` or `.../Project/{title}`, with ` (copy)` added to the title so that both can be told
  apart in the list, and opens the copy. Change the title in the `template.json` when you are done.
* **Open My Templates Folder** - the folder `~/spark/templates` in the file manager (made, with `Code` and `Project`, when it is not there yet). A template that you make there by hand shows up the
  next time a list is opened - there is nothing to register.

## Samples (Help > Samples...)

The sample projects that ship with fire live in `samples/<Category>/<Name>/` of the repository (shipped as `Samples/` next to forge by `forge package-dist`; spark looks in `FIRE_SAMPLES`, then in `Samples/` next to forge and next to itself, then in `samples/` of a checkout above it): an ordinary project folder (`<Name>.fireproj`, the scripts) plus an optional `sample.json`
(`title`, `description`, `open` = the files to open afterwards, `order`). **Help > Samples...** lists them by category; *Copy and Open* copies the chosen sample (without `sample.json`) into a folder of your choice - proposed:
`~/spark/samples/<Name>`, which must not exist or be empty - and opens the copy as a project, so the shipped files stay untouched (`tools/spark/services/48_samples.fire`).
To add a sample, add a folder with a project file; a folder without one is a category that holds samples. The categories: *Language*, *Threads and Actors*, *Network and Devices*, *Sound*, *Circuits*, *Graphics and UI*.
