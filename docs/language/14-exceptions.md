# Exceptions

An exception reports an error that the current code cannot handle itself. It is thrown with `throw`, travels up through the calls and is caught with
`catch`. Exceptions are ordinary objects of classes derived from `Exception`.

## Throwing and catching

```fire
class NotFound : Exception {
    public string Key
    construct(string key) : base("not found: " + key) { this.Key = key }
}

class Store {
    public static int Find(string key) {
        if (key == "a") { return 1 }
        throw new NotFound(key)
    }
}

try {
    print(Store.Find("a"))
    print(Store.Find("b"))
    print("not reached")
} catch (NotFound e) {
    print("caught " + e.Message + " / " + e.Key)
} catch (e) {
    print("something else: " + e.Message)
} finally {
    print("finally")
}
```

- `throw value` needs an object of a class derived from `Exception`. Its constructor takes the message (the parameter `message`, default `""`), which the property `Message` holds. Only an exception
  can be thrown: `throw x` where the type of `x` is known and is no exception (`throw new Dog()`, `throw "text"`, `throw 5`, a value of an interface that
  does not derive from `IException` - see [Exception interfaces](#exception-interfaces-iexception)) is the error `TC039`, also in lax mode. Through `any` the run time checks it: the `throw` then throws an `ArgumentException` instead ("throw on an
  object of class 'Dog', which is no Exception - ..."), which can be caught like any other.
- The `catch` blocks are checked in order. `catch (Type name)` catches that class and the classes derived from it (or, for an interface derived from
  `IException`, the classes that implement it); `catch (name)` catches everything. A `catch` of a known type that is no exception (`catch (Dog e)`, an
  interface that does not derive from `IException`) would never catch anything: the error `TC040`.
  Since only exceptions are thrown, the `e` of `catch (e)` is an `Exception`: `e.Message` is checked, `e.Mesage` is the error `TC008`. A member of a
  derived class needs a typed `catch` (`catch (NotFound e) { e.Key }`) or a cast (`(e!NotFound).Key`).
- `finally` runs **always** when the `try` is left: normally, after a `catch`, when an exception passes on, on `return`, `break`, `continue`, `leave`
  and `terminate`.
- An exception that nobody catches stops the program with its message (in the editor a dialog shows it and offers to go on). On the command line
  the program ends with the exit code `1` and writes `Unhandled exception of type 'NotFound': not found: b` to stderr, followed by its
  [stack trace](#stack-traces) - the same text in the VM and in a native build (the first line), for the exceptions of the runtime (`UnitMismatchException`,
  `IndexOutOfBoundsException`, `ArgumentException`, `DestroyedException`, `DivideByZeroException`, ...), for own classes and for an exception of a
  thread that no `catch threads` handles. (A native build writes the first line; its traces follow, docs/spec/STACKTRACE.md.)

## The message: the property `Message`

`Message` is a property of `Exception` (`public string Message { get; set; }` - over a protected field `message`), not a field: it implements the
property `Message` of `IException` - only a property implements an interface property, a field does not (`E4065`). A class derived from `Exception` sets it in its
constructor, or passes it to the base constructor:

```fire
class Timeout : Exception {
    public int Seconds
    construct(int seconds) { this.Message = "no answer after " + seconds + "s"; this.Seconds = seconds }
}
class Refused : Exception {
    construct(string host) : base("refused by " + host) { }
}
try { throw new Timeout(5) } catch (e) { print(e.Message) }   // no answer after 5s
```

`print(e)` and the text of an exception nobody catches show `Class: Message`. Before December 2026 the message was the public field `message`:
`e.message` is now the error `TC012` (the field is protected) - write `e.Message`. A derived class may still write `this.message = ...` in its
constructor, and needs no field `message` of its own (several declared one, to "redeclare" the field of `Exception`); one that still does shares the
field of `Exception`, so nothing changes for it at run time. The other public members of the exceptions of
the prelude are PascalCase as well: `IndexOutOfBoundsException.Index` and `.Length`, `UnitMismatchException.ExpectedUnit` and `.ActualUnit`, and
`StackFrame.Function`, `.File`, `.Line` (the [style of public members](08-classes.md#naming)).

## Exception interfaces: `IException`

`Exception` implements the interface `IException` of the prelude: `Message`, `StackTrace`, `Frames`, `CanResume` - and `resume`, built in as on `Exception`. An
interface of exceptions derives from it; such an interface can be thrown and caught like an exception class:

```fire
interface INotFound : IException { string Key { get; } }

class FileMissing : Exception, INotFound {
    string path
    construct(string path) : base("missing: " + path) { this.path = path }
    public string Key { get { return this.path } }
}

class Files {
    public static INotFound Missing(string path) { return new FileMissing(path) }
}

try {
    throw Files.Missing("a.txt")
} catch (INotFound e) {
    print(e.Message + " / " + e.Key)     // missing: a.txt / a.txt
}
```

- A class that implements `IException` - directly or through an interface derived from it - must derive from `Exception` (`TC049` otherwise). So
  everything that is thrown is an `Exception`, and the `e` of an untyped `catch (e)` stays an `Exception` with all of its members.
- An interface that does not derive from `IException` cannot be thrown (`TC039`) or caught (`TC040`), whatever object it holds: derive it from `IException`, or
  cast the value to its exception class (`throw x!MyError`).
- `catch (IException e)` catches every exception, like `catch (Exception e)`; the VM and a native build match a `catch` - also `catch threads(...)` -
  by the interface.

## `finally` and `return`

```fire
class T {
    public static int Run() {
        try {
            return 1
        } finally {
            print("cleanup")        // (runs before the method returns)
        }
    }
}
print(T.Run())                      // cleanup, then 1
```

The value of a `return` in the `try` is fixed before `finally` runs. A `return` in `finally` replaces it, a `throw` in `finally` replaces the exception.
`break` and `continue` cannot leave a `finally` block.

## `finally` and `break 2`

`break`, `continue`, `break 2` and `continue 2` run every `finally` they leave on their way to the target loop, the innermost first - also from a
`catch` block. A `throw` in one of them ends the jump: the exception passes on, through the outer `finally` blocks.

```fire
foreach (file in ["a", "b"]) {
    try {
        foreach (line in [1, 2, 3]) {
            try {
                if (line == 2) { continue 2 }   // to the next file
                print(file + line)
            } finally {
                print("close line " + line)
            }
        }
    } finally {
        print("close " + file)
    }
}
// a1, close line 1, close line 2, close a, b1, close line 1, close line 2, close b
```

## `catch` without `try`

A `catch` can stand alone in a block: it protects everything that follows it **up to the end of the block**.

```fire
{
    print("start")
    catch (e) {
        print("block catch: " + e.Message)
    }
    throw new Exception("boom")     // caught by the catch above
    print("not reached")
}
print("after block")
```

## `catch` in front of an expression

`catch expression` gives the value of the expression, or `undefined` when it throws. With `??` behind it this is the short form for "if it does not work, take this":

```fire
class IOException : Exception { construct(string m) : base(m) { } }

class Config {
    public static int Port(string text) {
        if (text == "") { throw new IOException("no port") }
        return int.Parse(text)
    }
}

defined int port = catch Config.Port("") ?? 8080
print(port)                                             // 8080
print(catch Config.Port("81"))                          // 81
print(catch Config.Port("x") ?? 1)                      // 1
print(catch 10 / (port - 8080) ?? 0)                    // 0: the division by zero is caught, too
```

- **With a type** only this exception is caught, any other passes: `catch IOException Config.Port(text) ?? 8080` still throws when the text is no number.
- `catch` covers the whole calculation behind it, up to a `??` or `?`: `catch a + b / c ?? 0` is `(catch (a + b / c)) ?? 0`.
- **As a statement** it tries the statement: `catch Save()`, `catch count = Config.Port(text)`, `catch delete file`. The variable of an assignment keeps its old value when it throws;
  `count = catch Config.Port(text)` makes it `undefined`.
- The result may be undefined, so a `defined` variable needs a `??` (warning `TC022` otherwise).
- A `{` behind the parentheses makes it a handler: `catch (e) { ... }` as above.

**When `try` is better.** `undefined` does not say what went wrong, and it does not tell a failure from a function that returned `undefined`. Use `try`/`catch (e)` when the reason matters (a message, a log, another reaction for each
kind), when several statements belong together, or when something must be put back. Prefer the form with a type: `catch F()` also swallows the mistakes in your own program, such as a call on `undefined`.

## Going on after an error: `resume`

A handler can call `e.resume()`: the program goes on **directly behind the `throw`**, as if there had been no exception. What the handler has to say goes into a
field of the exception - after the `resume` it belongs again to the code that threw it.

```fire
class NoPort : Exception {
    public int Port = 80
    construct() : base("no port") { }
}
class Settings {
    public static int ReadPort() {
        var e = new NoPort()
        throw e
        return e.Port
    }
}
try {
    print(Settings.ReadPort())      // 8080
} catch (NoPort e) {
    e.Port = 8080
    e.resume()
}
```

`resume` takes no argument: `e.resume(8080)` is the error `TC002`. It is a method of `Exception` (and of every `IException`); on a value whose type is known and is
no exception (`"text".resume()`) it is the error `TC008`, through `any` it is looked up at run time. A handler can also pass `e` to another method that resumes.

**An error of the runtime** - a division by zero, an index that is out of range, a member of `undefined`, a cast that fails - **leaves the whole statement**. The
program goes on behind it, and nothing of it is half done:

```fire
int numbers[] = [1, 2, 3]
int zero = 0
int x = 4
try {
    // prints nothing
    print("the ninth: " + numbers[9])
    x = 10 + numbers[9]
    print(x)                                // 4: an assignment that failed stores nothing
    if (10 / zero > 3) { print("then") } else { print("else") }     // neither
    while (numbers[x] > 0) { x++ }          // the loop ends
    print("done")                           // done
} catch (Exception e) {
    e.resume()
}
```

| Statement | After the `resume` |
|---|---|
| `print(b.N)`, any call | is not run |
| `x = b.N`, `x += b.N`, `b.N = f()` | the old value stays; a property that does not take a value: its setter does not run |
| `var x = b.N` | `x` is `undefined`, or the first value of its type where it is `defined`: `0`, `""`, `false`, the first name of an enum |
| `return b.N`, `() => b.N` | gives `undefined`, or that first value |
| `if`, `switch`, `with` | no branch runs, nothing of the block |
| `while`, `do`, `for`, `foreach` | the loop ends; the step of a `for` is a statement of its own |

The caller of a method whose `return` failed is not left: it goes on with the `undefined` it got. **`throw` as an expression** goes on behind itself like every `throw`:
it gives `undefined`, and the statement runs on.

A class has no first value. A place that needs an object (`defined Box b = x`, the `return` of a `defined Box`) therefore throws the same exception again, and **that second one cannot be
resumed**: `e.CanResume` is `false`, and `e.resume()` throws a `ResumeException` out of the handler. So a handler that always resumes never runs for ever.

```fire
class Box { public int size = 1 }
class Shelf {
    public static defined Box Need(Box b) { return b }
}
try {
    try {
        Box b = Shelf.Need(undefined)
        print("not reached")
    } catch (Exception e) {
        print(e.CanResume)          // True, then False
        e.resume()
    }
} catch (ResumeException e) {
    print("needs a box")            // needs a box
}
```

`CanResume` is also `false` when the handler is over, or when a `finally` ran on the way to it (the end of a `sync` section is one). A `catch` of another type on the
way is no obstacle: the handler runs before anything is left, and after the `resume` that `catch` is active again.

```fire
class NoName : Exception { construct() : base("no name") { } }
class Reader {
    public static undefined Read() {
        try {
            throw new NoName()
            print("goes on")
            int n = "no number"!any!int
        } catch (ArgumentException e) {
            print("not a number")
        }
    }
}
try {
    Reader.Read()                   // goes on, not a number
} catch (NoName e) {
    e.resume()
}
```

A `throw` in a `catch` block can be resumed too. The program goes on in that block, and the block may resume the exception it has, one level deeper:

```fire
try {
    try {
        throw new Exception("one")
        print("3")
    } catch (Exception e) {
        throw e
        print("2")
        e.resume()
    }
} catch (Exception e) {
    print("1")
    e.resume()
}
// 1, 2, 3
```

Code that throws nothing costs the same with and without a handler that resumes.

## Errors of the runtime

The runtime reports its errors as exceptions of the standard library:

| Class | When |
|---|---|
| `IndexOutOfBoundsException` | an index outside an array, list, buffer or string |
| `DivideByZeroException` | `int` division or `%` by zero (floats give infinity/NaN) |
| `ArgumentException` | `throw` of a value that is no exception (through `any`), wrong number of arguments, a value that cannot be converted (`"42"!int`), a condition that is not a `bool`, a value that does not fit its declaration (`Parameter 'a' is an int, not String.`, `undefined` where `defined` is declared); a format specifier that is not one (`$"{x:Q9}"`, `{x:X4Z}`: the message names the part that is wrong); through `any` a value of the wrong kind: an index or an array size that is not an int, `*p` of something that is no pointer, the target of `TakeTo` that is no object, a member of something that is no object; a violation of the ownership rules: `TakeUpwards` with no scope above, a `TakeTo` or `take` that would make a value an owner of itself, a mode that is no `Takes` value (see [Ownership](13-ownership.md#a-reference-does-not-keep-anything-alive)) |
| `MissingMemberException` | a method or field that the object does not have - reading or writing it (the fields of a class are fixed) |
| `AccessDeniedException` | a `private`/`protected` member used from outside |
| `DestroyedException` | using (also printing) an object, array, buffer or lambda that was destroyed, or one that was handed over to a thread; `Take...`, `copy` and `flat` of a destroyed one |
| `UnitMismatchException` | units of different dimensions (`5mm + 2kg`) |
| `OverflowException` | a number does not fit: the result of `+=`, `-=`, `*=`, `/=`, `^=`, `++`, `--` in its target, `x!byte`, `x!int[16]` and a store that is checked at run time, a number converted into its declared unit; `++` behind the last member of an enum |
| `ResumeException` | `e.resume()` where the program cannot go on behind the `throw` (`e.CanResume` is `false`) - see [`resume`](#going-on-after-an-error-resume) |
| `OutOfMemoryException` | the memory ran out (an array, a string, a list that grows); a size above 281474976710655 (2147483647 with `#intwidth 32` and on a system with 32 bits): an array or a byte buffer of more elements, a string of more characters (a concatenation, `Replace`, `PadLeft`, `Join`), a list that is full - see [Memory and stack](#running-out-of-memory-or-stack) |
| `StackOverflowException` | the calls are nested too deeply (a recursion without end) - see [Memory and stack](#running-out-of-memory-or-stack) |
| `CancelledException`, `TimeoutException` | a cancelled task at its next wait; a time limit ran out (`until 2s`, `Wait(limit)`; a `TimeoutException` is a `CancelledException`) - see [Threads and actors](15-threads-and-actors.md#cancellation-until) |
| `Assertion` | a check of a test did not hold (`Testing.Assert`, Testing: forge test (`docs/tools/testing.md`)) - thrown by tests, never by the runtime |

All derive from `Exception` and can be caught:

```fire
try {
    print(1 / 0)
} catch (DivideByZeroException e) {
    print("div: " + e.Message)
}
try {
    var a = [1]
    print(a[3])
} catch (IndexOutOfBoundsException e) {
    print("index: " + e.Message)
}
```

## Stack traces

An exception remembers where it was thrown: the functions on the stack at its **first** `throw`, the innermost first, each with its file and line.

```fire
class NotFound : Exception { construct(string key) : base("not found: " + key) { } }
class Store {
    public static int Find(string key) { throw new NotFound(key) }
    public static int Lookup(string key) { return Store.Find(key) }
}
try {
    Store.Lookup("b")
} catch (NotFound e) {
    print(e)                       // NotFound: not found: b
    print(e.StackTrace)            //    at Store.Find (main.fire:3)
                                   //    at Store.Lookup (main.fire:4)
                                   //    at <main> (main.fire:7)
    foreach (f in e.Frames) {      // StackFrame: Function, File, Line
        print(f.Function + " " + f.File + ":" + f.Line)
    }
}
```

An exception that nobody catches writes the same lines below its message:

```
Unhandled exception of type 'NotFound': not found: b
   at Store.Find (main.fire:3)
   at Store.Lookup (main.fire:4)
   at <main> (main.fire:7)
```

| Member | What |
|---|---|
| `e.StackTrace` | the trace as text: a line `   at Function (file:line)` per frame (without a line feed at the end); `""` for an exception that was never thrown or a program without traces |
| `e.Frames` | the same frames as frozen `StackFrame` objects: `Function`, `File` (`""` for the prelude), `Line` (`0`: not known, or `#stacktrace calls`) |
| `e.ToString()`, `print(e)`, `"" + e` | `Class: message` - without the trace (a class with a `ToString()` of its own keeps it) |

- **The function**: `Class.Method` (a getter or setter by its method, `Class.get_Name`), `Class.construct`, `Class.destruct`, `Class.<init>` (the
  initializer of a field, the default value of a parameter), `<main>` (the code at the top level), `<lambda>`, `<fire>` (the body of a `fire` block); a
  generic class without its type arguments (`List.Add`).
- **The file** is relative to the folder of the program's first file (`main.fire`, `lib/util.fire`); a source without a file is `fire:source/0`; the code
  of the prelude shows `(prelude)` without a line.
- **The first throw counts**: `catch (e) { ...; throw e }` keeps the original trace, so does an exception that passes a `finally` and one that is
  `resume`d and thrown again; a `throw` inside a `catch` block shows the stack from the function the `catch` belongs to. Whoever wants a new trace
  throws a new exception.
- **Deep stacks** show at most 64 frames: the 48 innermost, a line `   ... 1234 more frames ...`, the 16 outermost.
- **Threads**: the trace of an exception of a `fire` thread ends with the thread's line, `   in thread 'Fire #1', started at main.fire:40` (the threads
  are counted in the order they start). An exception of a task that is thrown again where it is awaited (`Completion.Wait()`, `await actor.M()`, `await on`)
  gets a second part: `   --- awaited at ---` and the stack of the one that waited.
- **The setting** `#stacktrace off | calls | lines` ([Directives](17-preprocessor.md)), `"stackTrace"` in the project, `--stacktrace` on the command line,
  `"stackTrace"` of a target in fire.native.json: `lines` (the default in **release**) shows functions and lines, `calls` only the functions
  (`   at Store.Find (main.fire)`), `off` (the default in **performance**) nothing - `e.StackTrace` is `""`. A debug build always shows lines. The VMs
  record every throw, but show what the setting says; the design and its costs: docs/spec/STACKTRACE.md.
- `StackTrace` and `Frames` are not fields: reflection, JSON and `==` do not see them, a copy of the exception (`taking`, the end of a thread, a
  `Completion`) has the same trace.

## Running out of memory or stack

Memory that runs out and calls that are nested too deeply are exceptions like the others - in the VM and in a native program alike:

```fire
class R {
    public static int Deep(int n) { return R.Deep(n + 1) + 1 }
}
try {
    R.Deep(0)
} catch (StackOverflowException e) {
    print(e.Message)               // Stack overflow: the calls are nested too deeply.
}
var size = 300000000000000              // (written into the brackets it is an error of the compiler: TC071)
try {
    var big = new int[size]
} catch (OutOfMemoryException e) {
    print(e.Message)               // An array of 300000000000000 elements is larger than one can be (at most 281474976710655).
}
```

- **`OutOfMemoryException`** ("Out of memory."): the runtime keeps a reserve of memory (1 MB). When an allocation fails, it gives the reserve back
  in parts and tries again, so that the program can still throw, catch and handle the exception; once a `catch` block has ended, the reserve is taken again.
  So it can be caught again and again, also when the memory is full of small objects, strings, dictionaries, arrays or lambdas, and in several threads.
  An allocation of the program's own size (`new int[n]`, a buffer, a string of `n` characters) throws at once, and so does every size above 281474976710655
  (`"ab".PadLeft(300000000000000)`: "A string of 300000000000000 characters is longer than one can be (at most 281474976710655)."); memory that runs out somewhere else
  in the runtime throws at the next call of a function or the next safe point (the jump back of a loop). When even the reserve does not suffice, the
  program ends like a crash (below).
  **Small targets** have a small reserve: 4 KB for `dos32` and `esp32`, 1 KB for `dos16` and `esp8266`; the other small targets and wasm have none -
  there running out of memory ends the program. A program that catches neither `OutOfMemoryException` nor `Exception` contains nothing of it.
  Functions do not check at their entry there: memory that runs out in the runtime throws at the jump back of a loop that allocates, at a `return` out
  of a `try` block, at the end of a `try` block, and - when none of these came - at the end of the program or of the thread, as an exception nothing
  catches. So it is never lost, but code without a loop goes on until then; when the reserve is used up before, the program ends with "fire runtime
  error: Out of memory." (exit code 1). The exception belongs to the thread whose allocation failed.
  `--memory-reserve <size>` or the project's `"memoryReserve"` (`4096`, `"4 KB"`, `"1 MB"`; `0`: none) sets the size of a native program on every
  target; the VM always has 1 MB. On a PC less than about 256 KB may not suffice: its allocator takes memory in large blocks.
- **`StackOverflowException`**: the VM counts its frames and its operand stack; a native program checks at the entry of each function whether the
  stack of its thread is nearly used up (the last eighth, at least 32 KB, at most 256 KB). Its trace shows the 48 innermost and the 16 outermost frames.
  The `catch` block runs on top of the deep stack - with a smaller reserve for its own calls; once it has ended, the full limit is back. A stack that
  runs out while a `StackOverflowException` is being handled ends the program like a crash.
  The check of a native program is the **stack guard**: it costs a little at every call (fib(38) 158 instead of 141 ms), so a native build can leave it
  out - `--stack-guard on|off|auto`, the project's `"stackGuard"`; `auto`, the default, is off in `performance` and on in `debug` and `release`. Without
  it, a stack that runs out is a crash ("Fatal error: Stack overflow: the calls are nested too deeply (SIGSEGV on the stack)", exit code 70), not an
  exception. The VM always counts its frames.
- Both are `Exception`s: `catch (Exception e)` catches them too. A program that wants to go on after one should not do much in the `catch` block itself.

## Crashes

A fault that is no exception of the language - a segmentation fault in a library of C (`extern`, a package's native), an illegal instruction, a
division of the hardware, the end of the reserves above - ends the program. Before it ends, its last-resort handler writes on the error output what
happened and the stack of fire functions where it happened (raw addresses of the machine when the fire stack cannot be read), and ends the process with
the **exit code 70**:

```
Fatal error: Segmentation fault (SIGSEGV) at address 0x10
   at Crash.Now (main.fire:7)
   at Crash.Via (main.fire:10)
   at <main> (main.fire:12)
```

The output the program wrote before goes out first. The exit code 70 is the same in the VM and in a native program (Linux, macOS, the BSDs, Windows);
spark reports such an end as a crash with its reason and the innermost frame. A crash cannot be caught. `terminate(70)` ends a program with the same
code, but without the line `Fatal error:`. **The line `Fatal error:` on the error output and the exit code 70 together are the contract** by which
a tool (spark, a test runner, a script) recognises a crash - neither alone. The environment variable `FIRE_NO_CRASH_HANDLER=1` leaves the faults to the system (for a debugger of C or a
core dump). Details: docs/spec/STACKTRACE.md ("Die Wächter").

**A program with a window** (`#noconsole`) has no console where the error output could be read. When it ends with an unhandled exception, an error
of the runtime or a crash, the error output is written as always, and then a message shows what happened (the first line, e.g.
`Unhandled exception of type 'DestroyedException': ...`) and asks whether to save the crash report. The report is the file
`crash-2026-12-09_14-03-22.txt` - the program's name and path, the time, the build of Fire, then the same text as on the error output (with the stack
trace) - in the program's folder if it can be written there, else in Documents, on the Desktop or in the temporary folder; the message (and the error
output) says where. On Windows it is a message box; on Linux `zenity` or `kdialog` (when the error output is no terminal and there is a display - else
the file is written and the error output says where); on macOS `osascript`. The environment variable `FIRE_CRASH_DIALOG` changes it: `0` - no message
and no file (as a console program), `save` - the file without asking; `FIRE_CRASH_DIR` is the folder to try first. `forge test`, `forge conformance` and
spark turn the message off for the programs they run. Details: docs/spec/STACKTRACE.md section 15.

## Exceptions and ownership

When an exception leaves a block or a method, the objects of that scope are destroyed as usual (destructors run). With `resume` nothing is left, so
nothing is destroyed. See [Ownership](13-ownership.md).

**An exception belongs to its handler.** Every `catch` block has a scope of its own, and the exception it catches belongs to that scope: it is destroyed -
destructor, message, stack trace and everything it holds - when the handler is left, after the objects of the code that threw it. A loop that throws and
catches does not grow:

```fire
class Boom : Exception {
    public string Tag
    construct(string tag) : base("boom " + tag) { this.Tag = tag }
    destruct() { print("destroyed " + this.Tag) }
}
for (var i = 0; i < 2; i++) {
    try { throw new Boom("#" + i) } catch (Boom e) { print("caught " + e.Tag) }
    print("after the handler")
}
// caught #0, destroyed #0, after the handler, caught #1, destroyed #1, after the handler
```

- **Rethrow:** `throw e` inside a handler hands the exception on, like `return` does: it belongs to the next handler that catches it and dies with that
  one - not with the first. A `catch (Type e)` that does not match never owns it; it goes on, and nothing is destroyed on the way except the scopes that the
  unwinding leaves. A **new** exception thrown in a handler is another object; it can hold the old one (`new Wrapper("...", take e)`).
- **Taking it out of the handler** works like for every object (see [Ownership](13-ownership.md)): `return e` gives it to the caller, `saved = e` with a
  variable of a block around the `try` moves it there, `box.last = take e` gives it to an object. `box.last = e` alone only refers to it: the exception dies
  with the handler and using it later is a `DestroyedException`. (Before December 2026 every thrown exception lived until the program ended, which is a
  leak for errors that are handled in a loop.)
- **`resume()`** ends the handler at once - what the handler made dies first - and goes on behind the `throw`. The exception **belongs again to whoever threw it**: `var e = new NoPort(); throw e`
  can read it afterwards, the exception of `throw new X()` dies at the end of that statement. An object that the handler made goes along when the exception takes it:

  ```fire
  class Res { public string Name; construct(string name) { this.Name = name } }
  class Ask : Exception { public Res Answer; construct(string what) : base("need " + what) { } }
  try {
      var e = new Ask("res")
      throw e
      print(e.Answer.Name)                       // made in the handler
  } catch (Ask e) {
      var local = new Res("made in the handler")
      e.Answer = take local                      // without `take` it would die with the handler
      e.resume()
  }
  ```

  A handler that gave the exception away (`saved = take e`) may still resume; the exception stays where it was put. When the handler is over, `saved.resume()` is a `ResumeException`.
- **Nobody catches it:** the message and the stack trace go to the error output, then the program ends like at its normal end, with the exit code 1: the open
  scopes of the throw site are left (innermost first, `finally` blocks run on the way), then the globals are destroyed in the usual order, with their
  destructors. The exception itself dies last. **What is thrown while the program is torn down is swallowed**: an exception that a destructor throws while the globals are destroyed at the normal end of
  the program, or that anything throws during this destruction after the first exception (a destructor, a `finally` on the way), cannot be caught any more - the `try` blocks of the
  program's functions are gone, `catch threads` is for the threads, and the language has no global handler - and the code that runs at that time is not safe. It is **dropped without
  a message** (it is destroyed at once, with its destructor and what it owns) and the destruction goes on: the other destructors still run. In a **Debug** build (the VM in the mode Debug,
  a native `-m debug`) one line on the error output says what was dropped: `(dropped while the program ends: Unhandled exception of type 'Boom': text)`. The **exit code** is what it
  would have been without it: 0 at a normal end, 1 after an exception that nothing caught, the number of `terminate(n)`. Only the **first** exception that nothing catches in the main program is
  reported in every mode. A destructor that catches its own exception, or whose caller does, is not affected. A crash
  (a segfault, a stack overflow, running out of memory) runs nothing. A callback that a native calls back and that nobody waits for (an event handler) writes the
  message on the error output, and the exception is destroyed after that. The exception of a `fire` thread or of a job goes to `catch threads` of the main program
  ([Exceptions in threads](#exceptions-in-threads)).
- `finally`: the code of the `finally` runs as usual while an exception passes through it. A `finally` that is left by its own `throw` or `return` drops the
  exception it was carrying, and the dropped exception is **destroyed** (destructor, stack trace and everything it holds), not leaked. It dies with the scope
  of the `finally` block as that scope's oldest object, so before the objects the `finally` itself made. With a `throw` the new exception wins: the dropped
  one dies while the new one unwinds, after the `catch` body of the new one has run and before its handler scope ends. The same holds for an object that a
  `return` carries through the `finally` and that the `finally`'s own `return` replaces. (`break` and `continue` cannot leave a `finally`.)

  ```fire
  try {
      try { throw new Boom("first") }
      finally { var d = new Boom("d"); throw new Boom("second") }
  } catch (Boom e) { print("caught " + e.Tag) }
  // (with the class Boom above) caught second, destroyed first, destroyed d, destroyed second:
  // `first` is the oldest object of the finally scope, so it dies before `d`; `second` dies with its handler
  ```

## Exceptions in threads

An exception that is not caught in a `fire` thread - or in a job of `fire global` or a `fire on` block, which run in the main program - ends that thread (or job) and is delivered to the main program. There, `catch threads(Type e) { ... }`
catches it (by its class, or an interface derived from `IException`; the type is written as in `catch (Type e)`, also qualified:
`catch threads(Net.TimeoutException e)`, `catch threads(Shop.Orders.Refused e)`), `catch threads(e) { ... }` - a name without a type, `e` is an `Exception` as in
`catch (e)` - and `catch threads() { ... }` catch every one. Without a handler that matches, the main program is stopped like by an exception that it did not catch itself: the exception is
reported (its trace ends with the line of the thread, `in thread 'Fire #1', started at main.fire:2`), the open scopes and the globals are destroyed with their destructors, the exit code is 1. Once the program has failed like this - or when
a handler threw - no handler is called any more: the other threads are told to leave, and what they still send (an exception thrown on the way out, in a `finally`) is **reported** the same way and destroyed with its
destructor. The same holds for an exception that is still waiting when the program ends by `terminate` or `leave` and that no handler took: it is reported, destroyed, and the exit code is 1. See
[Threads and actors](15-threads-and-actors.md#errors-in-threads).

**Who owns the exception.** On its way to the main program it belongs to nobody, like a returned value. The thread has ended completely before the main program gets it: its scopes and its global scope are
destroyed and the destructors run - also those of the objects that a `fire handover` gave it. Then the handler is called like a `catch` block: **the exception belongs to the scope of the handler** and dies when the
handler is left, with its destructor and what it owns. `kept = take e` takes it out as in any handler; `kept = e` without `take` leaves a reference to a dead object (a `DestroyedException` where it is used; the Debug
mode of the VM warns, as for a `catch` of the program's own). What the exception holds goes with it - the objects it owns, and its strings as copies for the main program, so `e.Message` can be read when
the thread is long gone. A reference of the exception to an object that belongs to the thread (a local of the thread that was given to it without `take`) is dead in the handler: the object went with the thread
(`DestroyedException`). When the main program ends while threads are still running, its end waits for them and their exceptions go to the handlers first - also when it ends by `terminate`: the threads leave, their `finally` blocks run, and what they throw on the way
out is delivered to the handler, which is not interrupted by the `terminate`.

## Exceptions in callbacks

A lambda that a native function calls back - an event handler of a window during `win.Tick()`, a lambda handed to a package - may throw. The exception
does not jump through the native function: the native finishes, its other callbacks do not run, and then **the call of the native throws the
exception** (the same object). So `try { win.Tick() } catch (e) { ... }` catches what a handler threw. A callback that runs where nobody waits for it (at a
safe point, from another thread) has its exception printed on the error output, and the program goes on. Details: SPEC 8.1.4 (docs/spec/SPEC.md).

A callback bound with `on` to an object that is destroyed in the meantime (a handler of a row that was closed) is **skipped**: it does not run, nothing
is thrown, and the native or the probe gets `undefined` as its result. Called from the program itself, the same lambda throws the `DestroyedException`
(SPEC 4.2).

## Exercises

1. Write `static float Divide(float a, float b)` that throws an `ArgumentException` for `b == 0`, and catch it.
2. Define your own exception `ValidationException` with a field `field` and throw it from a method that checks a form.
3. Show with `print` that `finally` runs after `return`, after `break` and after an exception.
4. Print `a / b` with `catch` and `??`, so that a division by zero gives `0`.
5. Use `resume` and a field of the exception to replace a missing configuration value by a default.
6. What is printed, and in which order, when a destructor and a `finally` are both involved? Write a small program to find out.
