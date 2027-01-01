# fire documentation

**fire** is a programming language with its own tools: a compiler that runs programs in a virtual machine or builds them natively for desktops, browsers and
boards, an editor with debugger and designers, and a package manager. This is the start page of the documentation. In spark, `Ctrl+F1` (*Help > Documentation*) opens this page, `F1` the tutorial.

| Tool | What it is |
| --- | --- |
| **fire** | the language, and the program `fire` that runs compiled programs |
| **forge** | the compiler and runner on the command line: `forge run`, `forge build`, `forge test` ([forge](tools/forge.md)) |
| **spark** | the editor (IDE) with debugger, test explorer, designers and the device panel ([spark](tools/spark.md)) |
| **ember** | the package manager: `ember find`, `ember install` ([ember](tools/ember.md)) |

## Where to begin

- **New to fire?** [First Steps](tools/first-steps.md) installs it and runs a program (`F1` in spark); then [the language](language/README.md), one page per topic with exercises.
- **Looking for something?** The contents list every page by subject; *I want to ...* goes by what you have in mind. In spark they stay at the left while you read; on
  GitHub they are the [list below](#contents).
- **Something fails?** The *Build Log* and the *Error List* of spark, or the output of `forge build`, name an error code: [error codes](tools/errors.md) explains it. A
  missing C compiler is offered by forge and by *Help > Setup Wizard...* in spark; stale packages are repaired by `forge install-standard` ([forge](tools/forge.md)).
- **How does it work inside?** *Inside fire* has the specification and how the compiler, the VM and the native backend work. Where these pages and the code disagree, the
  code is right. Some are written in German; some are the record of a decision.

[tree]: <dock=left w=290 target=content> "Contents"

## Contents

- [Start](README.md)
- I want to ...
  - [run my first program](tools/first-steps.md)
  - [learn the language](language/README.md)
  - [find my way around the editor](tools/spark.md)
  - [build a window or a form](ui/README.md)
  - [draw, animate, make a game](graphics/README.md)
  - [play sound or music](audio/README.md)
  - [read and write files](stdlib/filesystem.md)
  - [store data in a database](data/README.md)
  - [call or serve HTTP](networking/http.md)
  - [talk to hardware](devices/README.md)
  - [run it in the browser](targets/wasm.md)
  - [run it on an ESP32](targets/esp32.md)
  - [run it on an old PC](targets/dos.md)
  - [make a native program](targets/README.md)
  - [publish a program](tools/projects.md#publish)
  - [write tests](tools/testing.md)
  - [share my own code](packages/building.md)
  - [translate my program](i18n/README.md)
  - [understand an error](tools/errors.md)
- [The language](language/README.md)
  - [Basics](language/01-basics.md)
  - [Types](language/02-types.md)
  - [Operators](language/03-operators.md)
  - [Control flow](language/04-control-flow.md)
  - [Units](language/05-units.md)
  - [Strings and characters](language/06-strings.md)
  - [Arrays and lists](language/07-arrays-and-lists.md)
  - [Classes](language/08-classes.md)
  - [Interfaces and generics](language/09-interfaces-and-generics.md)
  - [Enums and namespaces](language/10-enums-and-namespaces.md)
  - [Extensions](language/11-extensions.md)
  - [Lambdas](language/12-lambdas.md)
  - [Ownership](language/13-ownership.md)
  - [Exceptions](language/14-exceptions.md)
  - [Threads and actors](language/15-threads-and-actors.md)
  - [Probes and reflection](language/16-probes-and-reflection.md)
  - [Directives and warnings](language/17-preprocessor.md)
  - [Native code](language/18-native-code.md)
  - [Time](language/20-time.md)
- [Standard library](language/19-standard-library.md)
  - [Files and folders](stdlib/filesystem.md)
  - [Streams and text](stdlib/io.md)
  - [Console](stdlib/console.md)
  - [JSON](stdlib/json.md)
  - [Regular expressions](stdlib/regex.md)
  - [Hashes](stdlib/hash.md)
  - [Compression](stdlib/compression.md)
  - [Processes](stdlib/process.md)
  - [Resources](stdlib/resources.md)
  - [Random numbers, queries](stdlib/more.md)
  - [Setting up a program](stdlib/setup.md)
  - [The hardware of the PC](stdlib/machine.md)
  - [DOS and XMS](stdlib/dos.md)
  - [Modes of the x86](stdlib/x86.md)
- [User interfaces](ui/README.md)
  - [Windows and appearance](ui/windows.md)
  - [Layout and containers](ui/containers.md)
  - [Controls](ui/controls.md)
  - [Lists and trees](ui/lists.md)
  - [Menus and tool bars](ui/menus.md)
  - [Dialogs](ui/dialogs.md)
  - [Input](ui/input.md)
  - [Styles and binding](ui/styling.md)
  - [Shapes and images](ui/shapes.md)
  - [Markup (`.fxml`)](ui/markup.md)
  - [Markup reference](ui/markup_reference.md)
  - [Docking](ui/docking.md)
  - [Workbench controls](ui/workbench.md)
  - [Code editor](ui/code.md)
  - [Markdown](ui/markdown.md)
  - [Programs in a view](ui/host.md)
- [Graphics](graphics/README.md)
  - [Fonts](graphics/fonts.md)
  - [3D scenes](graphics/3d.md)
  - [Models and animations](graphics/models.md)
  - [Terrains](graphics/terrain.md)
  - [Particles and effects](graphics/effects.md)
  - [Physics](graphics/physics.md)
- [Audio](audio/README.md)
  - [Tracker modules](audio/tracker.md)
- [Networking](networking/README.md)
  - [HTTP](networking/http.md)
  - [TLS](networking/tls.md)
  - [Channels over TCP](networking/net-channel.md)
  - [MCP](networking/mcp.md)
  - [WiFi](networking/wifi.md)
- [Databases](data/README.md)
  - [Data models (`.fdata`)](data/designer.md)
- [Devices](devices/README.md)
  - [GPIO](devices/gpio.md)
  - [I2C](devices/i2c.md)
  - [SPI](devices/spi.md)
  - [USB](devices/usb.md)
- [Circuits](circuits/README.md)
- [Translations](i18n/README.md)
- [AI](ai/README.md)
  - [An agent with tools](ai/agent.md)
  - [The assistant of spark](ai/assistant.md)
  - [The models](ai/models.md)
- [Packages and ember](packages/README.md)
  - [Building a package](packages/building.md)
  - [Natives of a package](packages/natives.md)
  - [Generators](packages/generators.md)
  - [Build scripts: `automation`](packages/automation.md)
  - [The system and installations: `platform`](packages/platform.md)
  - [forge in your program](packages/forge.md)
  - [fire scripts in your program](packages/script.md)
- [Libraries and plugins](libraries/README.md)
  - [Building a library](libraries/building.md)
  - [Libraries with natives](libraries/natives.md)
- [Targets](targets/README.md)
  - [Windows](targets/windows.md)
  - [Linux](targets/linux.md)
  - [macOS](targets/macos.md)
  - [Browser](targets/wasm.md)
  - [ESP32](targets/esp32.md)
  - [ESP8266](targets/esp8266.md)
  - [FreeRTOS](targets/freertos.md)
  - [DOS and old PCs](targets/dos.md)
- Tools
  - [First steps](tools/first-steps.md)
  - [spark, the editor](tools/spark.md)
  - [Projects and solutions](tools/projects.md)
  - [Build and publish scripts](tools/automation.md)
  - [Templates](tools/templates.md)
  - [Git](tools/git.md)
  - [Notes and pages](tools/notes.md)
  - [spark as an MCP server](tools/spark-mcp.md)
  - [forge](tools/forge.md)
  - [ember](tools/ember.md)
  - [Testing](tools/testing.md)
  - [Errors and warnings](tools/errors.md)
  - [Switching warnings off](tools/warnings.md)
  - [Formatting code](tools/formatter.md)
- Inside fire
  - [Building fire](BUILDING.md)
  - [Benchmarks](BENCHMARKS.md)
  - Language
    - [Specification](spec/SPEC.md)
    - [Typing: what fits where](spec/TYPING.md)
    - [Exceptions of the type relation](spec/TYPE_RELATION_EXCEPTIONS.md)
    - [The type checker](spec/TYPES.md)
    - [Conditions of type parameters](spec/CONSTRAINTS.md)
    - [Overloads by element type](spec/ARRAY_OVERLOADS.md)
    - [Array extensions](spec/ARRAY_EXTENSIONS.md)
    - [The width of arrays (German)](spec/ARRAY_WIDTH.md)
    - [Unchangeable arrays (proposal)](spec/IMMUTABLE_ARRAYS.md)
    - [Defined literals](spec/DEFINED_LITERALS.md)
    - [`defined` in type arguments](spec/DEFINED_TYPE_ARGUMENTS.md)
    - [`is temporary`](spec/IS_TEMPORARY.md)
    - [Threads (German)](spec/THREADING_DESIGN.md)
    - [Stack traces (German)](spec/STACKTRACE.md)
  - Compiler and VM
    - [forge in C (German)](spec/FORGE_C.md)
    - [The VM in C (German)](spec/VM_C.md)
    - [Bytecode (German)](spec/BYTECODE.md)
    - [`forge serve` (German)](spec/FORGE_SERVE.md)
    - [`forge plan --json` (German)](spec/PLAN_JSON.md)
    - [Automation: build actions, scripts, installer (built step by step, German)](spec/AUTOMATION.md)
    - [Embedding fire (German)](spec/EMBED.md)
    - [The sandbox](spec/SANDBOX.md)
  - Native backend
    - [fire to C (German)](spec/NATIVE_BACKEND.md)
    - [Splitting the C (German)](spec/NATIVE_SPLIT.md)
    - [Types in the code (German)](spec/TYPED_CODEGEN.md)
    - [Debug protocol (German)](spec/NATIVE_DEBUG_PROTOCOL.md)
  - Platform
    - [Graphics layer (German)](spec/GRAPHICS_LAYER.md)
    - [Display and effects (German)](spec/UI_PLATFORM.md)
    - [Software PWM](spec/GPIO_PWM.md)
    - [The panel "Simulation" (draft, German)](spec/SIM_OUTPUT.md)
  - Extending spark
    - [spark.api](spark/API.md)
    - [spark.services](spark/SERVICES.md)
    - [Generators (German)](spec/GENERATORS.md)
    - [The scope of a plugin (German)](spec/PLUGINS.md)
- Plans and decisions
  - [Main roadmap](ROADMAP.md)
  - [Language](language/roadmap.md)
  - [spark (German)](ROADMAP_IDE.md)
  - [From .NET to C (German)](ROADMAP_C_PORT.md)
  - [Markup](ROADMAP_FXML.md)
  - [Tasks and multicore](ROADMAP_TASKS.md)
  - [Databases](ROADMAP_DATA.md)
  - [Expression trees](ROADMAP_EXPRESSIONS.md)
  - [HTTP serving](ROADMAP_HTTP.md)
  - [Decisions (German)](DECISIONS.md)

[/tree]: <>

## About these pages

A code block on the pages of the language and the libraries is a program that you can copy into a new file in spark and run with `F5`, or run with
`forge run file.fire`; some go on from the blocks before them on the page, a few are only a piece or show what the compiler refuses. `// 42` after a statement shows what it prints. Words in `this style` are code. The pictures are made from the examples of the pages
themselves ([how](images/README.md)). The pages are plain Markdown: spark shows them in the preview, and GitHub shows them as they are.

**The links are checked.** Every relative link of these pages (and of `README.MD`) goes to a file that is there and, when it names a heading, to a heading that is there:
`python3 tools/docs/linkcheck.py` prints each broken link as `file:line: missing file|anchor target` and the count (`157 files, 0 broken`; the exit code is 1 when one is broken;
`--root <folder>` and paths narrow it). The conformance case `tests/ide/docs-links` (`forge conformance ide --filter docs-links`) runs it, so a renamed page or heading that a link
still names fails the test suite. The anchor of a heading is the GitHub one - lower case, punctuation removed, spaces to `-`, the second heading of the same text gets `-1`. The preview of spark makes the same anchors (without the `-1`) and scrolls to them for a link inside a page (`[..](#anchor)`); a link to another page (`page.md#anchor`) opens that page at its top. A heading is not renamed without looking for its links (`grep -rn "#the-anchor" docs`).

**The examples are compiled.** `python3 tools/docs/examples.py --forge <forge-c>` gives every `fire` block of these pages (not of `docs/spec`, the roadmaps and the decisions) to `forge diagnostics`,
alone or after the blocks before it, with the packages of the repository. An error or a warning is printed as `file:line: message`, at the end stands the count (`495 examples, 0 wrong`; the exit code
is 1 when one is wrong). `--store <folder>` keeps the installed packages for the next run, `--list` prints every block, paths narrow it. The conformance case `tests/ide/docs-examples` runs it. A block that is
no program says so behind the word `fire`, where a reader does not see it:

| The first line of the block | What it is |
| --- | --- |
| ```` ```fire ```` | a program: no error, no warning |
| ```` ```fire norun ```` | a program that `--run` (below) leaves out: it needs a file, a device or an argument, ends with an exit code of its own or does not end |
| ```` ```fire fragment ```` | a piece of a program: names, files or libraries from elsewhere may be missing, everything else is checked (a fragment that is a program after all is reported) |
| ```` ```fire outline ```` | signatures, or a sketch with `...`: not compiled |
| ```` ```fire error E4027 TC012 ```` | it shows what the compiler says: exactly these errors and warnings must occur |

**What the examples print is compared.** With `--run` (about two minutes, not part of the test suite) the programs that use no window, network, file, device or other program run in the VM. A
program that ends with an exception is wrong, unless the comment of the line that throws names it, and so is a `print(...)  // comment` whose comment is not what was printed. Behind the
text a remark may follow (`// 42 - why`, `// 42 (why)`), `...` stands for the rest of a text, a comment in brackets is only a remark (`// (any order)`), and a print in a loop has all its texts
(`// 3, 2, 1`).
