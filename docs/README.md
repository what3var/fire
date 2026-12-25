# fire documentation

**fire** is a programming language with its own tools: a compiler that runs programs in a virtual machine or builds them natively for desktops, browsers and
boards, an editor with debugger and designers, and a package manager. This is the start page of the documentation: what you want to do, where each subject
lives, and the lists to look things up. In spark, `Ctrl+F1` (*Help > Documentation*) opens this page, `F1` the tutorial.

| Tool | What it is |
| --- | --- |
| **fire** | the language, and the program `fire` that runs compiled programs |
| **forge** | the compiler and runner on the command line: `forge run`, `forge build`, `forge test` ([forge](tools/forge.md)) |
| **spark** | the editor (IDE) with debugger, test explorer, designers and the device panel ([spark](tools/spark.md)) |
| **ember** | the package manager: `ember find`, `ember install` ([ember](tools/ember.md)) |

## I want to ...

| I want to ... | Start here |
| --- | --- |
| install fire and run my first program | [First Steps](tools/first-steps.md) (`F1` in spark) · [building fire from the sources](BUILDING.md) · [Help > Samples in spark](tools/spark.md) |
| learn the language | [The language reference](language/README.md): one page per topic, examples that run as they are, exercises |
| find my way around the editor | [spark, the editor](tools/spark.md) · [projects and solutions](tools/projects.md) · [templates](tools/templates.md) · [git](tools/git.md) · [notes and todo lists](tools/notes.md) |
| build a window, a form or a tool with a user interface | [User interfaces](ui/README.md) · [controls](ui/controls.md) · [markup (`.fxml`)](ui/markup.md) |
| draw, animate, make a 3D scene or a game | [Graphics 2D](graphics/README.md) · [3D scenes](graphics/3d.md) · [physics](graphics/physics.md) · [input](ui/input.md) |
| play sound or music | [Audio](audio/README.md) · [tracker modules](audio/tracker.md) |
| read and write files, text, JSON, ZIP | [Files](stdlib/filesystem.md) · [streams](stdlib/io.md) · [JSON](stdlib/json.md) · [compression](stdlib/compression.md) |
| store data in a database | [Data: databases](data/README.md) · [data models (`.fdata`)](data/designer.md) |
| talk over the network, call or serve HTTP | [Networking](networking/README.md) · [HTTP](networking/http.md) · [TLS](networking/tls.md) |
| talk to hardware: serial ports, GPIO, I2C, SPI, USB | [Devices](devices/README.md) · [GPIO](devices/gpio.md) · [I2C](devices/i2c.md) · [SPI](devices/spi.md) · [USB](devices/usb.md) |
| run a program in the browser, on an ESP32, or on an old PC | [Targets](targets/README.md) · [Browser](targets/wasm.md) · [ESP32](targets/esp32.md) · [DOS and old PCs](targets/dos.md) |
| make a native program or publish one | [Targets: native builds](targets/README.md) · [forge build](tools/forge.md) · [projects: publish](tools/projects.md) |
| write tests | [Testing](tools/testing.md) (`[Test]`, `forge test`, the Test Explorer) |
| use a package or share my own code | [Packages and ember](packages/README.md) · [libraries and plugins](libraries/README.md) · [a library in fire only](libraries/building.md) · [building a package](packages/building.md) |
| translate my program | [Translations, plurals, number and date formats](i18n/README.md) |
| run a small language model or an agent | [AI](ai/README.md) · [an agent with tools](ai/agent.md) · [the assistant of spark](ai/assistant.md) |
| make circuits and simulate them | [Circuits](circuits/README.md) |
| understand an error or a warning | [Error codes and warnings](tools/errors.md) |
| extend spark or embed fire in a C program | [spark.api](spark/API.md) · [generators in a package](packages/generators.md) · [embedding](spec/EMBED.md) · [fire scripts in your program](packages/script.md) |
| see what is planned | [Roadmaps and decisions](#roadmaps-and-decisions) |

There is no separate page for troubleshooting yet. For a build that fails, the *Build Log* and the *Error List* of spark (or the output of `forge build`)
name an error code that [errors.md](tools/errors.md) explains; a missing C compiler is offered by forge and by spark's *Help > Setup Wizard...*; stale packages
are repaired by `forge install-standard` ([forge](tools/forge.md)).

## The areas

### Language and libraries

| Area | What is in it | Start |
| --- | --- | --- |
| **The language** | 20 chapters: basics, types, units, classes, ownership, exceptions, threads and actors, probes, directives, native code | [language/README.md](language/README.md) |
| **Standard library** | files, streams, console, processes, JSON, hashes, compression, regular expressions, resources, random numbers, queries, the PC hardware | [language/19-standard-library.md](language/19-standard-library.md) |
| **User interfaces** | windows, layout, controls, lists, menus, styles and binding, docking, dialogs, the markup `.fxml` and its designer | [ui/README.md](ui/README.md) |
| **Graphics** | 2D framebuffers, fonts, 3D scenes, models, terrains, particles, physics | [graphics/README.md](graphics/README.md) |
| **Audio** | sound output and input, tracker modules | [audio/README.md](audio/README.md) |
| **Networking** | TCP, UDP, HTTP client and server, TLS, MCP, WiFi | [networking/README.md](networking/README.md) |
| **Data** | databases (SQLite, MySQL, PostgreSQL, SQL Server, memory), the ORM, migrations | [data/README.md](data/README.md) |
| **AI** | a language model on the CPU, an agent with tools, the assistant of spark | [ai/README.md](ai/README.md) |
| **Devices** | the device framework, GPIO, I2C, SPI, USB | [devices/README.md](devices/README.md) |
| **Circuits** | simulation, schematics, the circuit editor | [circuits/README.md](circuits/README.md) |
| **Translations** | `i18n`: texts, plurals, number and date formats | [i18n/README.md](i18n/README.md) |

### Building and sharing code

| Area | What is in it | Start |
| --- | --- | --- |
| **Packages** | using packages with ember, building a package, packages with natives in C | [packages/README.md](packages/README.md) |
| **Libraries** | libraries and plugins, building one, libraries with natives | [libraries/README.md](libraries/README.md) |
| **Targets** | Windows, Linux, macOS, the browser (wasm), ESP32, ESP8266, FreeRTOS, DOS and old PCs | [targets/README.md](targets/README.md) |

### Tools

| Area | What is in it | Start |
| --- | --- | --- |
| **spark** | the editor, the debugger, the Test Explorer, the designers; as an MCP server; what is done in spark in fire | [spark.md](tools/spark.md) · [MCP](tools/spark-mcp.md) · [parity list](tools/spark-parity.md) |
| **forge** | every command of the compiler and runner, the report for tools | [forge.md](tools/forge.md) |
| **Projects** | `.fireproj` and `.firesln`: files, references, settings, build actions, publish | [projects.md](tools/projects.md) |
| **Testing** | `[Test]` methods, `forge test`, the Test Explorer | [testing.md](tools/testing.md) |
| **Errors** | the codes `E`, `TC`, `W` and what to do; switching warnings off | [errors.md](tools/errors.md) · [warnings](tools/warnings.md) |
| **Formatting** | `forge format`, *Edit > Format Document*: the rules | [formatter.md](tools/formatter.md) |
| **Notes, git, templates** | todo lists and overviews, git in the editor, templates for new files and projects | [notes](tools/notes.md) · [git](tools/git.md) · [templates](tools/templates.md) |

### Inside fire

For contributors and the curious: how the compiler, the VM and the native backend work. These pages describe the implementation; where they and the code
disagree, the code is right. Several are written in German. Some are the record of a decision: the proposal, the answers, and what was built.

| Subject | Pages |
| --- | --- |
| **The language** | [specification](spec/SPEC.md) · [what fits where](spec/TYPING.md) · [the type checker](spec/TYPES.md) · [threading design](spec/THREADING_DESIGN.md) · [stack traces](spec/STACKTRACE.md) · decisions: [conditions of type parameters](spec/CONSTRAINTS.md), [overloads by element type](spec/ARRAY_OVERLOADS.md), [array extensions](spec/ARRAY_EXTENSIONS.md), [defined literals](spec/DEFINED_LITERALS.md), [`defined` in type arguments](spec/DEFINED_TYPE_ARGUMENTS.md), [`is temporary`](spec/IS_TEMPORARY.md) |
| **Compiler and VM** | [forge in C](spec/FORGE_C.md) · [the VM in C](spec/VM_C.md) · [bytecode](spec/BYTECODE.md) · [`forge serve`](spec/FORGE_SERVE.md) · [`forge plan --json`](spec/PLAN_JSON.md) · [embedding](spec/EMBED.md) · [the sandbox](spec/SANDBOX.md) |
| **Native backend** | [fire to C](spec/NATIVE_BACKEND.md) · [debug protocol](spec/NATIVE_DEBUG_PROTOCOL.md) · [splitting the C](spec/NATIVE_SPLIT.md) · [types of the checker in the code](spec/TYPED_CODEGEN.md) (proposal) |
| **Graphics and UI platform** | [graphics layer](spec/GRAPHICS_LAYER.md) · [display layer and effects](spec/UI_PLATFORM.md) |
| **Extensions and generators** | [generators in a package](packages/generators.md) · [their design](spec/GENERATORS.md) · [the scope of a plugin](spec/PLUGINS.md) · [spark.api](spark/API.md) · [spark.services](spark/SERVICES.md) |

## Reference lists

| List | Where |
| --- | --- |
| **Language** | the [chapters](language/README.md) · [specification](spec/SPEC.md) · [types](spec/TYPES.md) · [directives and warnings](language/17-preprocessor.md) |
| **Standard library** | [files](stdlib/filesystem.md) · [streams](stdlib/io.md) · [console](stdlib/console.md) · [machine](stdlib/machine.md) · [DOS and XMS](stdlib/dos.md) · [x86](stdlib/x86.md) · [JSON](stdlib/json.md) · [hashes](stdlib/hash.md) · [compression](stdlib/compression.md) · [regular expressions](stdlib/regex.md) · [processes](stdlib/process.md) · [resources](stdlib/resources.md) · [random, Guid, LINQ](stdlib/more.md) · [setup and program stamp](stdlib/setup.md) |
| **Packages** | [ember and the sources](packages/README.md) · [building a package](packages/building.md) · [forge as a package](packages/forge.md) · [script](packages/script.md) · [natives](packages/natives.md) · [generators](packages/generators.md) · [time](language/20-time.md) |
| **User interface** | [controls](ui/controls.md) · [markup reference](ui/markup_reference.md) (generated from the code) · [code editor](ui/code.md) · [Markdown view](ui/markdown.md) · [workbench controls](ui/workbench.md) · [programs in a view](ui/host.md) |
| **Tools** | [forge commands](tools/forge.md) · [ember commands](tools/ember.md) · [project files](tools/projects.md) · [error codes](tools/errors.md) · [switching warnings off](tools/warnings.md) · [formatting code](tools/formatter.md) |
| **Specifications** | [Inside fire](#inside-fire) |

## Roadmaps and decisions

What is planned, and what has been decided. Several pages are written in German.

| Page | What it is |
| --- | --- |
| [ROADMAP.md](ROADMAP.md) | the main roadmap: fire in fire, the language and the libraries |
| [language/roadmap.md](language/roadmap.md) | what is planned for the language and its tools |
| [DECISIONS.md](DECISIONS.md) | open and settled questions about the language and the runtime |
| [ROADMAP_IDE.md](ROADMAP_IDE.md) | spark from C# to fire: phases, state and the open points (done: the C# spark is removed) |
| [ROADMAP_C_PORT.md](ROADMAP_C_PORT.md) | the VM and the compiler from .NET to C (done: nothing of .NET is left) |
| [ROADMAP_FXML.md](ROADMAP_FXML.md) | the markup `.fxml` and its designer |
| [ROADMAP_TASKS.md](ROADMAP_TASKS.md) | tasks, `await` and multicore |
| [ROADMAP_DATA.md](ROADMAP_DATA.md) | databases and the ORM |
| [ROADMAP_EXPRESSIONS.md](ROADMAP_EXPRESSIONS.md) | expression trees |
| [ROADMAP_HTTP.md](ROADMAP_HTTP.md) | HTTP serving |
| [BENCHMARKS.md](BENCHMARKS.md) | fire (VM and native) against C, Rust, Java, C#, Node, Python, Ruby and PHP |

## About these pages

A code block on the pages of the language and the libraries is a program that you can copy into a new file in spark and run with `F5`, or run with
`forge run file.fire`; some go on from the blocks before them on the page, a few are only a piece or show what the compiler refuses. `// 42` after a statement shows what it prints. Words in `this style` are code. The pictures are made from the examples of the pages
themselves ([how](images/README.md)). The pages are plain Markdown: spark shows them in the preview, and GitHub shows them as they are.

**The links are checked.** Every relative link of these pages (and of `README.MD`) goes to a file that is there and, when it names a heading, to a heading that is there:
`python3 tools/docs/linkcheck.py` prints each broken link as `file:line: missing file|anchor target` and the count (`146 files, 0 broken`; the exit code is 1 when one is broken;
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
