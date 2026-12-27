# First Steps

Welcome to **spark**, the editor for the **fire** programming language. This page gets you from an empty tab to a running, tested and debugged program in a few
minutes, and then shows the same things on the command line with **forge**. It is open in spark with **Help > First Steps** (`F1`); `Ctrl+F1` opens the
whole [documentation](../README.md).

- [The editor at a glance](#the-editor-at-a-glance)
- [Your first program](#your-first-program)
- [Variables, types and units](#variables-types-and-units)
- [Control flow and functions](#control-flow-and-functions)
- [Classes](#classes)
- [Ownership in depth](#ownership-in-depth)
- [Errors and exceptions](#errors-and-exceptions)
- [Threads](#threads)
- [More than one file: projects, tests and the command line](#more-than-one-file-projects-tests-and-the-command-line)
- [Debugging](#debugging)
- [Builds that take a while](#builds-that-take-a-while)
- [The setup wizard: additional targets](#the-setup-wizard)
- [Other targets: the ESP32](#other-targets-the-esp32)
- [Talking to devices](#talking-to-devices)
- [Documenting your code](#documenting-your-code)
- [Writing documentation](#writing-documentation)
- [Where to go next](#where-to-go-next)

## The editor at a glance

Every file you open gets its own tab. Scripts (`.fire`) open in the code editor, Markdown files (`.md`, like this one) in the Markdown editor (the text, the
preview or both - the selector in its tool bar), and there are editors of their own for UI markup (`.fxml`), schematics, block and mesh models, data models,
pictures, hex and device packet recordings (`.fplog`).

The windows around the editor are **panels**; the **View** menu lists them. The ones you meet first:

| Panel | What it is for |
| --- | --- |
| **Solution Explorer** | The files of the open project or solution. Right-click for what you can do with a node (new file, rename, build, set as startup project). |
| **Output** | Everything your program prints. The line below it is the input of the program. |
| **Build Log** | What a build said: forge's report, the compiler commands and the errors and warnings. It starts again with every build. |
| **Error List** | The errors, warnings and messages, each with a code (`E4022`, `TC012`, `W204`; see [error codes](errors.md)). The buttons on top show or hide each kind; *Current document* limits the list to the active file; a click on a row goes to the place. Before the first build it shows what is found while you type. |
| **Test Explorer** | The tests of the solution, run, results ([testing](testing.md)). |
| **Threads, Scope, Stack, Watch, Exceptions, Breakpoints** | The debugger. They show the paused program: all threads, the variables of the selected frame, the call stack, your watch expressions. |
| **Outline, References, Properties** | The members of the file, the places that use a symbol, and the properties of what is selected in an editor (an element of a UI markup file, a part of a schematic). |
| **Git** | The changes of the repository, commit, pull, push ([git](git.md)). |
| **Todo** | The task list of the project ([notes](notes.md)). |
| **Runtime** | CPU and memory of the running program. |
| **Devices** | The serial ports and other devices: connect one, watch what it sends, trace its packets, choose the default device. Programs reach their devices with the `devices` library ([below](#talking-to-devices)). |

All panels can be dragged to any side of the window, stacked as tabs, floated as separate windows or auto-hidden. **View > Reset Layout** brings the original
arrangement back; **View > Small Mode (one document)** shrinks spark to a window with one document, an output and the run buttons, and the theme
(*As the System*, *Dark*, *Light*) is under **View > Theme**. **Tools > Language** switches the language of spark itself (English, German, French,
Spanish, Polish, Russian).

The tool bars are *tool strips*: drag one by its grip (the dots at its start) to another place in its row, to another edge of the window, or out of the
window to let it float; **View > Toolbars** shows hidden ones again. The **Run** strip has the mode (*Debug*, *Release*, *Performance*), the **target**, the start
and step buttons, *Build*, *Publish* and the quick build (the hare). The target box says where the program runs and what *Build* builds for: *This computer - VM*,
*This computer - Native* and the targets forge knows (`windows`, `linux`, `macos`, `esp32`, `freertos`, `wasm` for the browser, and your own from
`fire.native.json`; [targets](../targets/README.md)).

Handy shortcuts in the code editor:

| Shortcut | Action |
| --- | --- |
| `Ctrl+Space` | Show code completion (it also pops up while you type). |
| `F12` or `Ctrl+Click` | Go to the definition of the symbol under the cursor, even into the libraries. |
| `Shift+F12` | Find the references of the symbol. |
| `F2` | Rename the symbol everywhere it is used. |
| `Ctrl+Shift+C` | Comment or uncomment the selected lines. |
| `Shift+Alt+F` | Format the document: indentation and blanks. |
| `Ctrl+G` | Go to a line. |
| `Ctrl+F`, `F3`, `Shift+F3` | Find, find next, find previous. |

## Your first program

Create a new script with **File > New > Script...** (`Ctrl+N`), type

```fire
print("Hello, fire!")
```

and press `F5`. The text appears in the **Output** panel. (**Help > Samples...** copies ready-made sample projects into a folder of yours and opens them.)

Statements are separated by a line break **or** a semicolon, so both of these are fine:

```fire
var a = 1
var b = 2; var c = 3
```

Comments start with `//`, or are wrapped in `/* ... */`.

## Variables, types and units

`var` lets the language pick the type from the value. You can also name the type in front of the variable:

```fire
var name = "fire"
int count = 3
float ratio = 2.5
bool ready = true
print($"{name}: {count} x {ratio} (ready: {ready})")      // fire: 3 x 2.5 (ready: True)
```

The line with `$"..."` is a *format string*: whatever is in `{curly braces}` is evaluated and inserted.

Numbers can carry a **unit**. Units of the same kind are converted for you - integers stay integers and use the finer unit, unless that would overflow. A
trailing `:unit` converts a value explicitly, and units that cannot be converted into each other are an error instead of a silently wrong number:

```fire
var length = 500mm
var distance = 2m
print(length + distance)    // 2500mm - the distance is converted to millimeters
print(distance:cm)          // 200cm
```

Adding `5kg` to a length stops the program with a `UnitMismatchException`. More in [Types](../language/02-types.md) and [Units](../language/05-units.md).

## Control flow and functions

```fire
var square = (int n) => n * n

for (var i = 1; i <= 3; i++) {
    print(square(i))
}

var names = ["Ada", "Grace", "Linus"]
foreach (n in names) {
    if (n == "Grace") {
        print("found " + n)
    }
}
```

`while`, `switch`, `break` and `continue` work as you would expect. Small functions are **lambdas** (`x => x * 2`, `(a, b) => a + b`); their parameters
may have types and default values. Functions with a name are methods of a class, which is the next section.

## Classes

```fire
class Animal {
    public string name

    construct(string name) {
        this.name = name
    }

    public undefined Speak() {
        print(this.name + " makes a sound")
    }
}

class Dog : Animal {
    construct(string name) : base(name) { }

    public override undefined Speak() {
        print(this.name + " barks")
    }
}

var d = new Dog("Rex")
d.Speak()                   // Rex barks
Animal a = d
a.Speak()                   // Rex barks - the override is called through the base class too
```

A method that a derived class replaces must be `override` there (and `public` or `protected` in the base class); without it the compiler warns
(`TC014`). Members are private unless you say `public` ([access](../language/08-classes.md#access-public-private-protected)).

fire has no garbage collector. Instead every object has exactly **one owner** (the scope that created it, unless you hand it to someone else) and is
destroyed together with its owner. A destructor runs when that happens ([more on ownership below](#ownership-in-depth)):

```fire
class Door {
    construct() { print("opened") }
    destruct() { print("closed") }
}

{
    var r = new Door()
}                       // the block ends, so r is destroyed here
print("after")          // prints: opened, closed, after
```

## Ownership in depth

The ownership model is the heart of fire, so it is worth a closer look. The rules are short:

- Every object has **exactly one owner**: a *scope* (a block, a function call, the whole program) or *another object*.
- When the owner goes away - the block ends, the function returns, the owning object is destroyed - everything it owns is destroyed with it: an object's
  `destruct()` runs, then what *it* owns is destroyed, and so on down the tree.
- Arrays and byte buffers have an owner, too. Numbers, `bool`, `char` and strings are plain values and have none.

**Who owns a new object?** An object that you assign **directly to a field** belongs to the object that has the field. Everywhere else - a local variable,
an argument, a return value - it belongs to the **current scope**:

```fire
class Engine {
    destruct() { print("engine destroyed") }
}

class Car {
    Engine engine

    construct() {
        this.engine = new Engine()      // assigned to a field: the car owns it
    }

    destruct() { print("car destroyed") }
}

{
    var car = new Car()
    print("driving")
}                                       // the block ends: the car, then its engine, are destroyed
print("done")                           // prints: driving, car destroyed, engine destroyed, done
```

**Returning an object hands it to the caller.** A value that is returned does not die with the function that made it; it (and what hangs on it) passes to
the scope that called the function. Everything else the function created is destroyed when it returns:

```fire
class Part {
    public string name
    construct(string name) { this.name = name }
    destruct() { print(this.name + " destroyed") }
}

var make = (string name) => {
    var scratch = new Part("scratch")   // stays inside: destroyed at the return
    var result = new Part(name)
    return result                       // leaves the function: now owned by the caller
}

var part = make("gear")
print("got " + part.name)               // prints: scratch destroyed, got gear (and gear destroyed at the end)
```

**Handing ownership over.** A *reference* never keeps an object alive - `this.part = p` only remembers where `p` is. If the object has to outlive the scope
it belongs to, move it to an owner that lives on:

| Call | The new owner is |
| --- | --- |
| `obj.TakeLocal()` | the current scope |
| `obj.TakeUpwards()` | the scope around the current owner |
| `obj.TakeGlobal()` | the global scope of the main program |
| `obj.TakeTo(other)` | the object `other` |
| `take obj` | whoever receives it: an argument `f(take obj)` belongs to the call, `field = take obj` to the object, `var a = take obj` to the current scope |

```fire
class Part {
    public string name
    construct(string name) { this.name = name }
    destruct() { print(this.name + " destroyed") }
}

class Holder {
    public Part part

    public undefined Keep(Part p) {
        p.TakeTo(this)          // the holder owns p from now on
        this.part = p
    }

    destruct() { print("holder destroyed") }
}

var holder = new Holder()
{
    var p = new Part("p")
    holder.Keep(p)
}                               // p's block ends, but p now belongs to the holder
print("p is alive: " + holder.part.name)
```

At the end of the program it prints `holder destroyed` and then `p destroyed`. Moving an object below itself (`a.TakeTo(b)` where `b` already belongs to `a`) is an error instead of a cycle.

By default only the object itself moves (what it owns goes along anyway). A second argument, the enum `Takes`, widens that: `TakeTo(other, Takes.Children)`
also takes everything the object points to directly (for a list: its items), `Takes.Locals` everything reachable that belongs to the running call,
`Takes.All` everything reachable. And `try obj.TakeTo(this)` moves the object **only if the caller is its owner** - so a library can keep what was just
handed to it without stealing from somebody else.

**Destroying on purpose.** `delete obj` destroys an object, array or buffer right away, exactly as if its owner had gone away: the destructor runs and
everything it owns is destroyed. Using a destroyed object afterwards is a catchable error:

```fire
class Note {
    public string text
    construct(string text) { this.text = text }
}

var note = new Note("hi")
delete note
try {
    print(note.text)
} catch (e) {
    print("caught: " + e.Message)       // caught: Access to a destroyed object.
}
```

**Copies.** `flat x` makes a shallow copy (the object and its fields; objects it points to are shared), `copy x` a deep one (every reachable object once).
The copy is a new object with an owner of its own, chosen by the same rules as for `new`:

```fire
class Item {
    public int value
    construct(int value) { this.value = value }
}
class Box {
    public Item item
    construct(int v) { this.item = new Item(v) }
}

var a = new Box(1)
var shallow = flat a        // a new Box, but the same Item
var deep = copy a           // a new Box and a new Item
a.item.value = 99
print(shallow.item.value)   // 99 - shared
print(deep.item.value)      // 1  - independent
```

Careful with objects that hold something outside the program, like an open file: a copy shares the handle, and both close it when they are destroyed. A
class that stands for such a thing is marked `[NoCopy]` and cannot be copied at all. The full rules are on the page [Ownership](../language/13-ownership.md).

## Errors and exceptions

```fire
var items = [1, 2, 3]

try {
    print(items[10])
} catch (e) {
    print("Something went wrong: " + e.Message)     // Something went wrong: Array index 10 out of range (length 3).
}
```

Errors are objects that you can catch with `catch`. Unlike in most languages, a handler can also **resume**: the program goes on behind the operation that failed
([exceptions](../language/14-exceptions.md)).

`Exception` is the base class of all errors. It has a `Message`, you can throw it as it is, and you derive your own kinds of errors from it. A typed `catch`
only takes the errors of that class (and its subclasses):

```fire
class NotFound : Exception {
    construct(string what) : base(what + " not found") { }
}

try {
    throw new NotFound("key")
} catch (NotFound e) {
    print(e.Message)                    // key not found
}

try {
    throw new Exception("something else")
} catch (NotFound e) {
    print("not reached")
} catch (e) {
    print("any other error: " + e.Message)
}
```

An error that nobody catches ends the program with `Unhandled exception of type 'NotFound': key not found`, followed by the stack trace; in spark the
**Output** panel shows it and the program counts as crashed.

## Threads

fire has no shared memory between threads, so there are no data races on ordinary objects. Threads talk through **copies** that are synchronised on request,
and through **actors** that receive messages.

**`fire`** starts a new thread. It has no return value and ends at the end of its block (or earlier with `leave`). The program itself waits at its end for
all running threads:

```fire
fire {
    print("hello from a fire thread")
}
print("main goes on")           // (which line comes first is up to the scheduler)
```

**`taking`** gives the thread a private **deep copy** of an object (and everything that object owns). Changes made in the thread are invisible to the rest
of the program - until the thread says `sync`, which writes the copy back to the original (the last writer wins). **`handover`** gives the object itself to
the thread instead of a copy; the caller's variable is `undefined` afterwards:

```fire
#import "time"

class Counter {
    public int value
    construct() { this.value = 10 }
}

var counter = new Counter()
fire taking counter {
    counter.value = counter.value + 5       // changes the thread's own copy
    print("thread: " + counter.value)       // thread: 15
    sync counter                            // write the copy back to the original
}
Sleep(200ms)
print("main: " + counter.value)             // main: 15 (without the sync it would stay 10)
```

`sync` is an expression: `true` when it worked, `undefined` if the original no longer exists (a good moment for the thread to `leave`). `try sync counter`
gives `false` instead of queueing behind another thread that is writing there, and `sync flat counter` writes back only the direct fields instead of the whole tree. A copy must
not point to objects outside its own ownership tree - `taking` refuses with an error rather than silently sharing memory.

**Actors** are the other way to communicate. An `actor` is declared like a class, but a method call on it is not run directly: it becomes a **message** in
the actor's mailbox. The thread that created the actor (its *home thread*) runs the messages with `process`:

```fire
actor Logger {
    public int count

    construct() { this.count = 0 }

    public undefined log(string text) {
        this.count++
        print("log: " + text)
    }
}

var logger = new Logger()
fire with logger {
    logger.log("one")                       // only posts a message
    logger.log("two")
}
process logger                              // waits for a message and runs it
process logger
print("messages: " + logger.count)          // messages: 2
```

References to an actor can be passed around freely (`fire with logger`) - that is the one controlled exception to "no shared memory". `try process logger`
does not wait: it gives `true` if it ran a message and `false` if the mailbox was empty, so the home thread can mix its own work with answering messages.

**Global variables** belong to the main program. A thread can *read* them directly, but a *change* has to go through the main program: a thread that
assigns a global waits until the main program lets it in, one writer at a time. A `sync global { ... }` block groups several changes into one atomic step:

```fire
#import "time"

var total = 0
for (var i = 0; i < 3; i++) {
    fire taking i {
        sync global { total = total + i }   // read-modify-write as one step
    }
}
Sleep(300ms)
print(total)                                // 3
```

The main program serves the waiting threads by itself at safe points: at the jump back of a loop and while it waits in `Sleep`. If you want to decide where
globals may change, write `#globaljobs sleep` (only at `Sleep`) or `#globaljobs sync` (the same as `#nosync`) at the top of the program; with `sync` only an
explicit `sync globals` (and the end of the program) lets the threads in. `fire global { ... }` is the non-waiting variant: the thread queues a job that the
main program runs at its next safe point.

**Ending threads.** `leave` ends the thread that executes it (its `finally` blocks and destructors still run); `terminate()` or `terminate(42)` ends **all**
threads and the program, from anywhere. An exception that nobody catches in a thread does not vanish: it is delivered to the main program, where you can catch
it with `catch threads(...)` (without it the program stops):

```fire
#import "time"

catch threads(Exception e)
{
    print("a thread failed: " + e.Message)
}

fire {
    throw new Exception("boom")
}
Sleep(200ms)
print("main is fine")
```

The main program also has `catch terminate(v) { ... }`, a last hook that sees the value given to `terminate` and cannot stop the shutdown. The details are on
the page [Threads and actors](../language/15-threads-and-actors.md) and in the [threading design](../spec/THREADING_DESIGN.md).

## More than one file: projects, tests and the command line

A single file runs on its own, but a program that grows gets a **project** (`Name.fireproj`: the files, the libraries and packages it uses, the build
settings) and, with several projects, a **solution** (`Name.firesln`: which projects, and which one runs). Both are small JSON files; every fire file below the
project's folder belongs to it, and the files see each other without `#include` ([projects and solutions](projects.md)).

In spark: **File > New > Solution...** or **Project...** asks for a template (*Terminal*, *Library*, *Native Library*, *Empty* ...) and a folder;
**File > Open Project or Solution...** (`Ctrl+Shift+O`) opens one. **F5** then runs the **start project** of the solution, which you choose with
*Set as Startup Project* in the context menu of a project. A project can have a folder `testing/`: classes there with `[Test]` methods are
compiled only for tests, and the **Test Explorer** (**Test > Run All Tests**, `Ctrl+R`) runs them ([testing](testing.md)):

```fire
#import "testing"

class GreetingTests {
    [Test "adds up"]
    undefined Adds() {
        Testing.Assert.AreEqual(4, 2 + 2)
    }
}
```

Everything spark does it does by running **forge**, and you can do the same in a terminal ([forge](forge.md)):

```
forge run hello.fire                     compile and run a script in the virtual machine
forge run Hello.firesln                  run the start project of a solution (-p Name: another project)
forge test Hello.firesln                 run the tests of a solution
forge build Hello.firesln -o hello       a self-contained program that carries the virtual machine
forge build hello.fire --engine native -o hello       a native program for this machine (needs a C compiler)
forge build hello.fire --engine native -t esp32 -o hello      for another target ([targets](../targets/README.md))
forge new Project/Terminal demo --name Hello --solution      a new solution with a project from a template
```

Libraries come as **packages**, which the package manager **ember** installs (**Tools > Package Manager (ember)...** in spark, or `ember find`,
`ember install Name`, `ember list`, `ember remove Name` in a terminal): after that `#import "name"` finds the library ([packages](../packages/README.md),
[ember](ember.md)). The libraries that come with fire (`io`, `time`, `ui`, `graphics`, `json` ...) are packages too.

## Debugging

| Shortcut | Action |
| --- | --- |
| `F5` | Start, or continue to the next breakpoint. |
| `Ctrl+F5` | Start without debugging (breakpoints are ignored). |
| `Ctrl+Shift+F5` | Recompile and start again. |
| `Ctrl+Shift+B` | Build Solution (every project, natively). |
| `Shift+F5` | Stop (also cancels a running build). |
| `F9` | Toggle a breakpoint on the current line (or click in the margin next to the line number). |
| `F10` | Step over. |
| `Ctrl+F10` | Run to the line of the cursor (starts the program when none runs). |
| `F11` | Step into. |
| `Shift+F11` | Step out. |

The highlighted line is where the program is paused. While paused, the **Threads**, **Scope**, **Stack** and **Watch** panels show what is going on.
Right-click a variable, a field or an element in the **Scope** panel and choose **Change value...** to change it (a number, `true`/`false`, `undefined` or a
text); a field is set like an assignment in the program, so its setter and probes run. A breakpoint can have a condition or just write a line (a
tracepoint): **View > Breakpoints**.

The **Run** menu switches between the *Debug*, *Release* and *Performance* modes and, under *Run Engine*, between the *Virtual Machine* (the default) and
*Native*. *Build* makes a native program for the target chosen in the Run strip, *Build virtual...* one that carries the virtual machine; *Publish* builds and copies
a project with the files it needs into its publish folders. In a solution, Start runs the *start project* (bold in the Solution Explorer).

The **engine** chooses what runs the program: the *VM* - the virtual machine in C, started by spark as a process of its own, so a crash of your program does not
take spark down - or *Native*: spark builds the program for this machine and runs it. In *Debug* mode a native program is built without optimisation and
debugged just like the VM (breakpoints, stepping, threads, the Scope panel). In *Release* and *Performance* it simply runs and its output appears in the
**Output** panel. A project keeps its engine in its settings. A *console program* gets a console window of its own when a project is open (as in Visual Studio)
and writes into the Output panel when it is a single script; the button *Output in spark* in the Run strip switches that for the current program.

## Builds that take a while

Every build spark starts - `F5` when the program is compiled for the VM, a native build or a native run and debug session, running on a board, **Build**, packing
a library - is `forge` as a child process, and what spark shows is what forge reports: the **Build Log** has every compiler command and what it said as it
runs, the **Error List** the errors and warnings, and the **status bar** the phase and a progress bar (*Building: compile C 3/9*). The phases are *compile fire*
(parsing, names, types, bytecode), the *natives of packages* (a program that uses a package or library with natives in C or C++ builds their shared library
once), *generate C*, *compile C* (the modules that are not in the cache yet are compiled side by side), *link*, and for an ESP32 the steps of ESP-IDF and the
flashing.

**Cancel** a build with **Run > Cancel Build**, the Cancel button of the Build Log or `Shift+F5`: forge ends its compilers with everything they started and
deletes what it had begun - neither a half-linked program nor a half-built library stays in the cache. The Build Log says *The build was cancelled.* Only
one build runs at a time: while one runs, `F5` and the build commands say so in the status bar.

The text of the editor is built as it is - spark does not save before a build, changed documents go to forge as they are in the editor (the Build Log says
*N unsaved file(s) are built as they are in the editor*). The **quick build** (the hare in the Run strip, also *Run > Quick Build*) is for tests, not for
releases: the C compiler works without optimisation and the program is compiled in several parts side by side, which builds much faster.

## The setup wizard

The first time spark starts (and after an update) its **setup wizard** asks for a few things on pages of their own - the language, the look, git, the compilers for
Build and Publish, additional targets, the assistant and, on Windows and Linux, the file types spark opens - and prepares the standard packages for this machine when you press **Finish**. Its page **Additional targets** is where you
choose what fire builds for besides programs for this computer (four boxes, none ticked at first):

| Box | What is installed | Size |
| --- | --- | --- |
| **Old systems: DOS, Windows 3.1, Windows 9x, BIOS** | Open Watcom (the targets `dos16`, `dos32`, `win16`, [Old PCs](../targets/dos.md); `bios16` needs the [newer one of GitHub](../targets/dos.md)) | about 90 MB |
| **ESP32 boards** | the newest stable ESP-IDF that Espressif's installer EIM offers (the card shows the version; v6.1.1 where the list cannot be read) with its tools for the common chips `esp32`, `esp32s2`, `esp32s3`, `esp32c3`, `esp32c6` ([ESP32](../targets/esp32.md)) | about 3 GB, a long download |
| **Further ESP32 chips** | the rarer chips of that ESP-IDF - `esp32c2`, `esp32h2`, `esp32p4` and whatever else EIM offers as stable (not the preview chips `esp32s31`, `esp32c5`, `esp32c61`). They need **no tools of their own**: they use the RISC-V compiler that `esp32c3` and `esp32c6` bring (it is one `riscv32-esp-elf` toolchain for all of them), so the card says *no extra download*. Ticked **alone** with no ESP-IDF on the machine, it installs ESP-IDF for all the chips (the SDK is needed anyway; the sum shows the 3 GB of ESP32). With an ESP-IDF that is **there already** it is installed as soon as that RISC-V compiler is found (an ESP-IDF that spark installed has it); if the compiler is missing (an ESP-IDF made for `esp32` and `esp32s3` only) the card offers to add it (about 450 MB, on Windows about 1 GB: `riscv32-esp-elf` and its debugger) with the same EIM command - it needs the layout `<folder>/<version>/esp-idf` EIM makes ([ESP32](../targets/esp32.md#further-chips)) | none, or about 450 MB (Windows 1 GB) for an ESP-IDF without the RISC-V compiler |
| **ESP8266 boards** | ESP8266_RTOS_SDK v3.4 with its tools and Python environment ([ESP8266](../targets/esp8266.md)); needs git (the page *Git* installs it) and Python 3 - on Windows a step *Python 3.11* installs it first when there is none; Linux and macOS: your package manager | about 0.7 GB (Windows: and about 30 MB of Python) |

Tick what you want and press **Finish**: the downloads run side by side with the standard packages, each with a progress bar of its own, and can be cancelled and
started again where they stopped. A target that is there already is shown as installed and not downloaded again. The targets go into the folder `Toolchains`
next to spark; where that cannot be written, into your own folders (the box says which), and spark and forge find them there - also when you copy the
`Toolchains` folder to another place or machine (nothing is stored as an absolute path). The tools of Espressif (compilers, OpenOCD, Python environments) stay where Espressif
keeps them (`~/.espressif`, `%USERPROFILE%\.espressif`, EIM's own folder). **The ESP SDKs do not go into a path with a space or a parenthesis** (ESP8266_RTOS_SDK and ESP-IDF before 5.0 do not run
from one - and fire is usually installed under `C:\Program Files`): they go into `Toolchains/esp` only when that path is clean, else into `C:\Espressif` (Windows) or `~/esp`, which the box
names; when neither can be written the page asks for a folder without spaces. Not now? **Tools > Install
Additional Targets...** shows only this page whenever you want it ([the details](spark.md)).

## Other targets: the ESP32

With the target `esp32` (the target box of the Run strip), spark turns the program into an ESP-IDF project, builds and flashes it with `idf.py` and then talks to the board over
its serial port: choose the **Interface** (a serial port) and its baud rate in the **Remote** strip, which appears with such a target, and press **Start** (`F5`) - the program then runs
on the board and is debugged like a program on this machine (breakpoints, stepping, Scope, Stack). Three things must be set before:

| Setting | Where | What it is |
| --- | --- | --- |
| **ESP-IDF folder** | **Tools > Options > Boards > ESP-IDF folder** | Usually nothing to do (the [setup wizard](#the-setup-wizard) installs it, too): spark finds ESP-IDF by itself - `IDF_PATH`, the installations of Espressif's installer EIM (`eim_idf.json`), `C:\esp\<version>\esp-idf`, `~/esp/esp-idf` and the other usual folders, the highest version - and runs `idf.py` with ESP-IDF's environment (no export, no `PATH`). Set the folder with `tools/idf.py` here only when it is somewhere else ([how spark finds ESP-IDF](../targets/esp32.md#how-spark-finds-esp-idf)). |
| **ESP8266_RTOS_SDK folder** | **Tools > Options > Boards > ESP8266_RTOS_SDK folder** | Only for an **ESP8266** board (target `esp8266`): it needs ESP8266_RTOS_SDK, never ESP-IDF. spark finds `C:\esp\ESP8266_RTOS_SDK`, `~/esp/ESP8266_RTOS_SDK` and the other usual folders by itself; with only ESP-IDF installed the run stops before the build and says so ([setup of the SDK](../targets/esp8266.md#setup)). |
| **Serial port** | the box *Interface* of the **Remote** strip, or **Project > Project Properties... > Native & Toolchain > Serial port of the board** | `COM7`, `/dev/ttyUSB1`; what the strip says goes first. |
| **Baud rate** | the **Remote** strip, or **Baud rate of its console** on the same page | The speed of the board's console; empty: 115200. |

The details, the other boards and the old PCs (DOS) are in [ESP32](../targets/esp32.md), [ESP8266](../targets/esp8266.md), [FreeRTOS](../targets/freertos.md) and [Old PCs](../targets/dos.md).

## Talking to devices

Programs reach hardware through the `devices` library: a *device* has a name (`serial:COM3`, `gpio:gpioa`, `i2c:i2c-1/0x48`), `Read()`/`Write()`, `Connect()` and
`WaitFor(...)`. Every platform also has **simulated** devices, so a program can be written on the PC without the hardware:

```fire
#import "devices"
#import "i2c"

DeviceManager.AddDriver(new I2cDriver())            // the I2C buses: i2c:i2c-1, ... and the simulated bus i2c:sim

I2c.Sim.Add(0x48)                                   // a simulated sensor at the address 0x48
I2c.Sim.SetRegister(0x48, 0, 21)                    // its register 0 holds 21

var sensor = DeviceManager.Get("i2c:sim/0x48")!I2c.Target
print(sensor.ReadRegister(0))                       // 21
```

On a board the same program reads `i2c:i2c-1/0x48`. The serial ports of the machine come with `new SerialDriver()`; for a text line protocol use
`WriteString` and `WaitForString`. The **Devices** panel of spark lists the devices and traces their packets. See [Devices](../devices/README.md),
[GPIO](../devices/gpio.md), [I2C](../devices/i2c.md), [SPI](../devices/spi.md) and [USB](../devices/usb.md).

## Documenting your code

Put `///` lines directly above a class, field, property or method to document it:

```fire
/// A circle with a radius.
class Circle {
    /// The radius, in millimeters.
    public float radius = 5

    /// <summary>Scales the circle.</summary>
    /// <param name="factor">What the radius is multiplied by.</param>
    /// <returns>The new radius.</returns>
    public float Scale(float factor) {
        this.radius = this.radius * factor
        return this.radius
    }
}

var c = new Circle()
print(c.Scale(2))           // 10
```

The text appears as a tooltip when you select the symbol in the completion list, when the caret rests on its name, and when you hover over it with the mouse.

`warn 204: "text"` in your code is a warning for yourself: the error list shows it as `W204` when you build, but nothing is compiled for it and it does not stop
the build. Inside a class, a method or a property it marks that part as obsolete (or as a trap): the warning appears only where the class or the member is
used ([directives and warnings](../language/17-preprocessor.md#warnings-in-the-code-warn)).

## Writing documentation

Markdown documents are first-class citizens in spark: **File > New > Markdown** (`Ctrl+Shift+N`) creates one, and the selector in its tool bar shows the text,
the text with the live preview, or only the preview (`Ctrl+Shift+V` toggles between text and preview). The documentation of fire opens in the preview (this page
too): a link to another local Markdown file loads in the same tab, and the **Back** and **Forward** buttons of the tool bar go through the pages you have seen.

Fenced code blocks marked with ` ```fire ` are coloured just like in the code editor. The tool bar of the Markdown editor has the usual format buttons, and
`.md` files can also become a *canvas* (rename to `.xmd`) with containers, shapes and notes on a surface ([notes](notes.md)).

## Where to go next

- [**The documentation**](../README.md) (`Ctrl+F1`): the start page with every area.
- [The fire language](../language/README.md) (**Help > The fire Language**): one page per topic, every example runs as it is.
- [User interfaces](../ui/README.md): windows and controls in fire, with the markup `.fxml`.
- [spark](spark.md): what is where in the editor; [forge](forge.md): every command; [error codes](errors.md): what `E4022` and `TC012` mean.
- **Help > Welcome...** opens the start window with your recent projects; **Help > Setup Wizard...** repeats the first start (compilers, additional targets, the standard packages,
  the assistant); **Tools > Install Additional Targets...** brings back only its page for the old systems, ESP32 (with the further chips) and ESP8266 ([above](#the-setup-wizard)).
