# Threads and actors

fire has **no shared memory** between threads, so there are no data races on ordinary objects. Threads communicate through **copies** that are
written back on request (`taking` and `sync`) and through **actors** that receive messages.

## Starting a thread: `fire`

```fire
#import "time"
fire {
    print("hello from a fire thread")
}
Sleep(100ms)
print("main goes on")
```

- `fire { ... }` runs the block in a new thread. It has no result and ends at the end of its block (or earlier with `leave`).
- Inside a class, `fire Method(args)` runs a method of `this` in a new thread. Its arguments are copied like `taking` - except a direct `new`
  (`fire Work(new Job())`), which is handed over to the thread without a copy.
- A `fire { ... }` block inside a method runs without `this`: the fields of the object are not reachable in it (a compile error) - it gets what it
  needs with `taking`, `handover` or `with`, and those names win over a field of the same name.
- The program waits at its end for all running threads - see [The end of the program](#the-end-of-the-program).
- A fire thread is a light task on a pool of system threads (one per core) in a native build: thousands of threads that wait cost no
  system thread each. `fire dedicated { ... }` (also
  `fire dedicated Work(x)`, with the same clauses) gives it a system thread of its own - for work that waits in natives for a long time. In the VM
  every fire thread is a system thread of its own, so start fewer of them there. `dedicated` is a word only right after `fire` or `await`.
- Which thread prints first is decided by the scheduler; the examples use `Sleep` from `#import "time"` to wait.

## Copies: `taking` and `sync`

A thread cannot simply use the objects of the main program. `taking x` gives the thread its own **deep copy** of `x`: everything reachable from `x`
through fields and elements (objects, arrays, buffers) is copied, whoever owns it - an object `x` only refers to, an array literal in a field and the
objects in it. The copies belong to the thread (a copied object that belonged to another copied one belongs to that one's copy).
Changes in the thread are invisible outside - until the thread writes the copy back with `sync x` (the last writer wins):

```fire
#import "time"
class Counter {
    public int Value
    construct() { this.Value = 10 }
}
var counter = new Counter()
fire taking counter {
    counter.Value = counter.Value + 5       // the thread's own copy
    sync counter                            // write it back to the original
}
Sleep(200ms)
print("main: " + counter.Value)             // main: 15
```

| Form | Meaning |
|---|---|
| `sync x` | writes the whole copy back; waits until it may. `True`, or `undefined` if the original is gone |
| `try sync x` | the same, but `False` - and nothing is written - when another thread is writing there or waits for it already |
| `sync flat x` / `try sync flat x` | writes back only the direct fields (array: the elements) |

- `taking` can be repeated: `fire taking a taking b { ... }`. Numbers and strings can be taken too (`taking i`). An array is copied as well (`taking arr`).
- The copy is made at the `fire`, before the thread starts. A lambda is copied with what it captured (see [Lambdas in threads](#lambdas-in-threads)).
  A raw pointer in a field or an element cannot be copied: the `fire` throws an `ArgumentException` ("'taking' rejected: raw pointers cannot be copied
  for a thread.") and the thread does not start.
- `taking` always copies - nothing is moved to the thread. An instance of a **`[NoCopy]`** class (a resource like `NativeHandle`) cannot be copied: when `x`
  (or a field or an element of it) is one, the `fire` throws an `ArgumentException` and the thread does not start. The same goes for an object that
  `fire global` would copy for its job (it is not queued) and for `sync`, when it would copy one back into the original (nothing is written back);
  `sync flat` keeping an object that is on both sides is fine. The table in [Ownership](13-ownership.md#copying-flat-and-copy) lists every form.
- `sync` returning `undefined` is a good moment for the thread to `leave`.
- "There" is the thread that owns the original, usually the main program: only one other thread at a time writes into it - with `sync`, with
  `sync global { }` or by writing a global. `try sync` does not queue behind such a thread. When nobody is ahead of it, it waits like `sync` for the next
  safe point of the owner (the jump back of a loop, a `Sleep`, a wait) and writes; an owner that computes is no reason for `False`. Of two threads that
  try at the same moment at least one writes.
- `sync` waits until the other thread has left its `sync global { }`: that thread sees the original unchanged from the start of its block to the end.
  Inside a `sync global { }` of its own a thread does not wait for itself. `terminate`, a cancelled token and a time limit (`fire ... until 2s`) end the
  wait, and nothing is written.
- Reading waits too: a thread that reads a global variable, a static field or an object of the globals while another thread is in its `sync global { }`
  goes on when that block is over ([Global variables](#global-variables)).

## Taking where it is used: `taking x`, `handover x` in the block

Instead of listing what a thread takes in front of the block, the block can say it where it uses the variable. The compiler collects these words before
the thread starts - the thread gets a copy of each `taking` variable (as with `fire taking x`) and takes over each `handover` variable (as with
`fire handover x`, the caller's variable is `undefined` afterwards):

```fire
#import "time"
class Item { public int V
    construct(int v) { this.V = v } }
class Work {
    public static undefined Run() {
        var list = [new Item(1), new Item(2)]
        var node = new Item(7)
        fire {
            (taking list)[0].V = 100                     // the thread's copy
            print(list[0].V + " " + (handover node).V)   // 100 7 - `list` is the copy everywhere in the block
        }
        Sleep(20ms)
        print(list[0].V + " " + node)                    // 1 undefined
    }
}
Work.Run()
```

- One word per variable is enough: every other use of it in the block means the same copy (or the moved object). `taking` and `handover` for the same
  variable in one block is an error.
- A local of the code around the block that the block uses **without** a word is copied too. When the copy costs memory - an object, an array, a string,
  a value of unknown type - the type checker says so: `TC023`, a warning in lax mode, an error in strict mode (a number is copied silently). The globals
  of the main program are no locals: the thread reads them directly (see [Global variables](#global-variables)).
- A name the block declares itself is its own from the declaration to the end of its `{ }`; before that and in other blocks it means the variable outside,
  which is copied into the thread. A `taking` or `handover` at a use of the own variable is an error.
- The same words work in a **lambda**: `() => (taking item).v` captures a copy of `item`, made when the lambda is made; `() => (handover item).v` moves
  the instance into the lambda like a handover to a thread - `item` is `undefined` afterwards and every other reference from before is dead (a
  `DestroyedException`). Without a word a lambda gets a copy, like `taking`, with the warning `TC023`. A `taking` copy is new in every call of the lambda;
  the `handover` instance belongs to the lambda and is lent to each call (see [Lambdas](12-lambdas.md#captured-values)).
- A lambda inside a `fire` block captures the block's own variables like locals (`fire { var n = 41; var f = () => n + 1 }`) - so `await [ ... ]`
  works in a `fire` block too.

## Handing over: `handover`

Some objects must not be copied - a connection, a `NativeHandle`, anything marked `[NoCopy]`. `fire handover x` gives `x` itself to the thread,
without a copy: from then on the thread owns it (its destructor runs in the thread, when the thread ends), and the sender's variable is `undefined`:

```fire
#import "time"
[NoCopy]
class Connection {
    public int Id
    construct(int id) { this.Id = id }
    destruct() { print("closed " + this.Id) }
}
var conn = new Connection(7)
fire handover conn {
    print("thread uses " + conn.Id)
}                                           // closed 7 - at the end of the thread
print(conn == undefined)                    // True - main no longer has it
Sleep(100ms)
```

- Everything reachable from `x` through fields and elements (and what the objects own) goes along, as it is - like `taking`, but moved instead of
  copied. A part whose owner goes along keeps it; every other part belongs to the thread now, whoever owned it before.
- **Every other reference to them is dead.** The objects belong to the thread now; any other reference that existed before the handover - another
  variable, a field, an element, in the sender or anywhere else (also one the thread itself reads from the main program's globals) - is treated like a
  reference to a destroyed object: using it throws a catchable `DestroyedException` with the message
  "Access to an object that was handed over to a thread ('fire handover')." (`an array` / `a buffer`), instead of a data race. Only the thread's own
  variable and the references among the moved objects themselves work. Once the thread has destroyed them, the message is the usual
  "Access to a destroyed object.". What counts as a use: reading or writing a field or an element, `Length`, calling a method, `is of` a class
  (an interface, an enum) and `x!Class`, `throw`, `take`, `foreach` (`copy`/`flat` refuse it like a destroyed object: a `DestroyedException`). Not a use (always answered, never an exception): `==`/`!=` - they compare the
  object, so a dead reference is equal to the one the thread got - `x == undefined` (`False`), `is of class`, and passing or storing the reference.
- This costs nothing outside the `fire`: the moved objects get a new identity at the handover (natively the next generation of their handle slot), so
  the checks that already find a destroyed object find these references too. In `#performance` nothing is checked (as for destroyed objects).
- What the thread later shares itself (an object it assigns to a global variable in `sync global { }`) is a new reference and works, like any
  object a thread shares; the main program then must not change it while the thread does.
- `handover` can be repeated and mixed with `taking`: `fire taking a handover b handover c { ... }`, also `fire Method(args) handover h`.
- A lambda moves with what it owns (see below). A raw pointer in a field or an element cannot go to another thread, and a thread cannot hand over what
  belongs to the main program's global variables: the `fire` throws an `ArgumentException` and nothing moves. A global variable of the main program named in a thread is a compile
  error. Actors and destroyed objects stay shared references. `fire global` has no `handover` (a job gets copies).

## Lambdas in threads

A lambda goes to a thread like any other value - as a `taking` copy, moved with `handover`, or in a field or an element of what the thread gets:

- **`taking`** gives the thread a copy of the lambda with copies of what it captured (its store, see [Lambdas](12-lambdas.md#captured-values)).
  **`handover`** moves the lambda with its store; the sender's variable is `undefined` afterwards.
- A lambda without `on` then simply runs in the thread, on its own copies.
- A lambda **bound with `on`** keeps its target. Its body always runs where the target lives: called in a thread with an object of the main
  program as its target, the call is a job of the main program (like `await on obj { ... }`). The arguments are copied for it, the thread waits -
  and yields meanwhile - until the result comes back; an exception the body does not catch is thrown at the call in the thread. So the lambda changes
  the original object, not a copy, and nothing of the main program is touched by two threads at once.
- In the main program the same lambda is called directly. The same holds for the other homes of a target:
  - **an object of a fire thread**: the call goes to that thread, which runs it at its safe points - the jump back of a loop - and while it waits
    itself (`Sleep`, `await`, a call of its own that runs elsewhere). Two threads that call each other's lambdas therefore do not block each other.
    Has the thread ended, its objects are gone: the call is an `ArgumentException` ("... a fire thread that has ended ...");
  - **an actor**: the call is a message in its mailbox, its home runs it at `process` (like `await actor.M()`); on the actor's home itself it runs
    at once.

```fire
class Counter { public int Count = 0 }
class Demo {
    public static undefined Run() {
        var c = new Counter()
        var add = func (int k) on c => { Count = Count + k; return Count }
        any sum = await taking add {
            return add(5) + add(2)          // both run in the main program, on c itself
        }
        print(sum + " " + c.Count)              // 12 7
    }
}
Demo.Run()
```

## Global variables

A thread can **read** the global variables of the main program. A **change** goes through the main program: the thread waits until the main program
lets it in, one writer at a time. `sync global { ... }` makes several changes one atomic step. A thread that reads a global variable meanwhile waits until
the block is over, so it sees all of the changes or none:

```fire
#import "time"
var total = 0
for (var i = 0; i < 3; i++) {
    fire taking i {
        sync global { total = total + i }
    }
}
Sleep(300ms)
print(total)                                // 3
```

What a thread writes into the globals - a global variable or static field, a field or an element of one of their objects or arrays - **belongs to
the main program** from then on, and a **method** of one of their objects runs **in the main program** (the thread waits for its result or exception,
like with `await on`; a `Sleep` in it does not hold up the main program). So an object of the thread goes there only with a word that says what
happens to it:

```fire
#import "time"
class Box { public int V; construct(int v) { this.V = v } }
class Store {
    public List<Box> Items = new List<Box>()
    public undefined Put(Box b) { this.Items.Add(take b) }
}
var store = new Store()
Box last = undefined
var done = false
fire {
    var mine = new Box(7)
    last = new Box(1)                           // fresh (`new`, the result of a call): it moves
    store.Put(copy mine)                        // a copy goes, `mine` stays the thread's
    store.Put(take mine)                        // `mine` moves - every other reference to it is dead, as after `handover`
    var other = new Box(3)
    try { store.Put(other) } catch (ArgumentException e) { print(e.Message) }   // (no word: refused)
    done = true
}
while (!done) { Sleep(1ms) }
print(last.V + " " + store.Items.Count)        // 1 2 - they outlive the thread
```

- Values (numbers, strings, ...) go as they are; so do objects of the main program itself, actors and destroyed objects.
- Without a word the store is the ArgumentException "... belongs to the main program: an object of this thread goes there only with a word - 'copy x'
  (a copy) or 'take x' (moved)" and nothing is stored; the call is the ArgumentException "'Put' runs in the main program ..." and does not run.
  Inside `sync global { ... }` the same - only a method called there runs in the thread (the section holds the main program anyway).
- What moves leaves the thread like `handover`: it is the main program's, also after the thread has ended.
- Reading stays direct: a thread sees the globals as they are, without a job. So does a method that only reads - its own body assigns nothing but its
  own locals and takes nothing (`table.Get(i)`, `list[i]`, `list.Count`, `dict.ContainsKey(k)`): it runs in the thread like the reads of the fields it
  makes. What it changes on the way (a method that writes, called from it) is a job or a section again.
- When the main program (or a section) destroys an object, an array, a list or a dictionary of the globals - `delete`, a reassignment that destroys
  the old value - while a thread reads it, the thread's next access is the `DestroyedException`; an access that already ran ends on the old value,
  and a string the thread read from it stays its own. Its memory is never freed under a thread that is between the check and the access (natively:
  a thread checks such a value under the read side of the lock of the globals, see THREADING_DESIGN 7.0).
- While the main program is in a native function of a package (a long `cam.Render()`, a compression) and gives it no object or array of the globals,
  it does not wait for the threads: a write of a thread gets its section at once, and a method call runs in the thread inside a section (as in
  `sync global`), one at a time. Back from the native, the main program waits for a section that runs - as after `Sleep`. A callback of the native
  into fire code brings it back first.

`fire global { ... }` does not start a thread: it queues a **job** that the main program runs with the real globals. When the main program lets the
waiting threads in and runs the jobs is a build setting, `#globaljobs` (the same in the VM and in a native build):

| `#globaljobs` | the main program processes its queue at |
|---|---|
| `safepoints` (default) | the jump back of every loop, `Sleep` (also `Sleep(0)`) and the wait functions, `sync globals`, the end of the program |
| `sleep` | `Sleep` and the wait functions, `sync globals`, the end of the program |
| `sync` | only `sync globals` and the end of the program (`#nosync` means the same) |

```fire
#globaljobs sleep
#import "time"
fire global { print("job") }
for (var i = 0; i < 2; i++) { print("loop " + i) }   // loop 0, loop 1 - a loop is no safe point in this mode
Sleep(1ms)                                           // job
print(sync globals)                                  // 0: nothing left
```

- A call and a native function (`print`) are never such a point; with `safepoints` the job above would run after `loop 0`.
- `sync globals` runs everything that is queued and returns how many entries that were.
- Inside a destructor, a running job and `catch threads` the queue waits; the next job never starts inside another one.
- The project setting `globalJobs` and `--global-jobs` on the command line go before the directive (Projects and solutions (`docs/tools/projects.md`)).

## Global buffers: shared memory

A **buffer** of the globals - `byte[]` or `word[]` in a global variable or static field, in a field of an object of the globals, or an element of one
of their arrays and lists - is the exception to the rule above: it is **shared memory**, like a block of memory that several threads of a C program
use. Every thread reads and writes its **elements** directly - no section, no job, no waiting for the main program, and no exception because the
thread does not own it:

```fire
#import "time"
byte frame[] = new byte[4]
var ready = 0
fire {
    frame[0] = 10                               // no section: written in place
    frame[1] = 20
    sync global { ready = 1 }                   // a synchronising operation: what was written before is seen after it
}
while (ready < 1) { Sleep(1ms) }
print(frame[0] + frame[1])                      // 30
```

What is **guaranteed** (in the VM and in a native build, with or without the GIL; not in `#performance`, which checks nothing):

- **Memory safety.** An access never reads or writes memory that is not the buffer's: the bounds are checked as always (`IndexOutOfBoundsException`),
  and the memory of a buffer is never freed or reused while a thread may still be in the middle of an access to it - also not when the main program
  destroys it at that moment.
- **Destroying is seen by everybody.** `delete buf`, an assignment that destroys the old buffer (`h.data = new byte[64]`) or the end of its owner
  destroys it for every thread at once: the next access anywhere is the `DestroyedException` ("Access to a destroyed buffer."). An access that was
  already under way ends normally (it reads or writes the old bytes, which nobody sees any more).
- A buffer that is not of the globals - the thread's own, one it got with `taking` (a copy) or `handover` (moved) - is the thread's alone, as before.

What is **not** guaranteed - the program synchronises itself where it needs it:

- **No ordering and no atomicity** between threads. When two threads write the same element, or one writes while another reads, the result is the old
  or the new value - for a `word` element it may even be a mixture of both (a torn value): the runtime does not promise that a `word` is written in
  one step (on the 64-bit desktop targets it is a single aligned store in practice, on a 16-bit target it is not). A `byte` element is one byte:
  it is either old or new. A sequence of writes (a whole frame, a header and its length) may be seen in any order and partly.
- **Visibility only after a synchronising operation.** What a thread wrote is certain to be seen by another one only after an operation that
  synchronises the two: a section (`sync global { ... }`) or a change of a global by the thread (it is a section) and the main program reading it
  afterwards, `sync globals`, a send and the receive of the same value on a channel, a message to an actor and its handling (and its reply), the
  completion of a `Completion` and the `Wait()` that sees it, the start of a thread (for what was written before `fire`) and its end (for `await`,
  the result of a task). Without one, a thread may go on seeing old bytes for a while.
- Natives of packages that get the buffer (`Compression.Deflate.Compress(frame)`, `IO.Utf8.GetString(frame, ...)`) read or write it while other threads
  may change it - they see the bytes as they are at that moment, like any other access.

So a buffer of the globals suits data that one side produces and the other picks up after a signal (a frame, samples of a device), or data where an
old value does no harm. For anything that has to be consistent, change it inside `sync global { ... }` (every thread that writes it must do so - the
section does not stop accesses outside of one), or send copies through a channel or to an actor.

## Waiting for a result: `await`

`fire` starts something and goes on; `await` waits for it and gets its result:

```fire
#import "time"
class Item { public int v = 0
    construct(int v) { this.v = v } }
class Stock {
    public static int Count(Item list[]) { Sleep(10ms); return list.Length }
}
var list = [new Item(1), new Item(2)]
var n = await Stock.Count(list)
any sum = await taking list { int s = 0; foreach (i in list) { s = s + i.v!int }; return s }
print(n + " " + sum)
```

- `await Call(args)` waits until the call is done and gives its return value. The caller is stopped meanwhile, so nobody else can reach its objects:
  the call gets them **lent**, without a copy. A copy only on request: `await Count(list) taking list` (or `handover list`: moved).
- `await taking x { ... return v }` runs a block that sees only what it takes (copies) and the globals, like the body of `fire`.
- An exception in the awaited code goes on at the `await`, with its type: `try { await Load(name) } catch (IoException e) { ... }`.
- While the awaited code waits (`Sleep`, the net, a section), the caller's task gives its worker to other tasks - on all cores, without a thread of its
  own per call. `await` is a word only in front of what it awaits; elsewhere `await` is an ordinary name.
- `await [f(a), g(b), taking x { return ... }]` runs several calls at once and waits for all; the result is an array of their results in the order of
  the brackets. When some fail, all are waited for and the first exception in that order is thrown. Each element is what a single `await` takes, clauses
  included (`await [Load(a), Merge(x, y) taking y]`). The calls get the caller's objects lent - its locals too, also in a thread (an actor or a
  Completion as an argument is the same one, a change of an object is seen after the `await`). They run side by side when no two of them reach the same local object
  (otherwise one after the other; an object of a global variable belongs to all, like in a `fire`: change it in a section). In a native build they use all
  cores; in the VM only one computes at a time, but what waits does not hold up the others: three calls that each wait a second take one second.
- `await actor.Method()` waits for the result of an actor's method (see [Actors](#actors)).
- `fire on window { ... }` runs a block in the main program - where its windows live - with `window` as the real object (and copies of what it takes with
  `taking`); the caller goes on. `await on window { return window.Title }` waits for the block's result. From a thread the object must be one of the main
  program (a global variable) or an actor. In the main program itself `await on` runs the block at once and `fire on` at its next safe point.
  `fire on window taking x with actorA, channelB { ... }` gives the block references as they are, like `fire with` (an actor; a channel as an end of
  its own - the block can answer through it).
- An event handler of a window is a task of the main program's group (natively and in the VM): when it waits (`Sleep`, `await`), the window goes on, and the
  handler continues later on the same thread. Only one handler runs at a time, and only where it waits does another one get its turn.
- While the main program waits (`Sleep`, `await`, the end of the program), its windows keep answering the system: they repaint and stay responsive;
  their events wait for the next `Pump`/`Tick` (natively and in the VM).
- `await dedicated Work(x)` (also `await dedicated taking x { ... }`, and as an element of `await [ ... ]`) is `await` for work that blocks in natives
  for a long time: in a native build the waiting task runs the call on a system thread of its own and goes back to the pool after it - the call still
  has the caller's objects lent, and an exception goes on at the `await` as usual. Elsewhere it is the same as `await`.

### Cancellation: `until`

```fire
#import "time"
class Work { public static int Slow() { Sleep(1s); return 1 } }
try { var r = await Work.Slow() until 50ms } catch (TimeoutException e) { print(e.Message) }   // The time limit ran out.
var source = new CancellationSource()
fire until source.Token {
    try { Sleep(10s) } catch (CancelledException e) { print("cancelled") }
}
Sleep(20ms)
source.Cancel()                                  // the thread's Sleep ends at once: cancelled
```

- `until` limits what it stands after: a token (`source.Token`), a source, or a time value (`5s` - then the exception is a `TimeoutException`, a kind of
  `CancelledException`). Several at once: `until source.Token, 10s`. It works with `await Call()`, `await [ ... ]` (all calls; one element:
  `await [Load(a) until 2s, Load(b)]`), `await until x { ... }`, `fire until x { ... }` and `fire Method(args) until x`.
- An awaited call follows its caller's token as well: cancelling the caller cancels it. A `fire` thread does not - only what its `until` names.
- A cancelled task notices it at its next wait - `Sleep`, `await actor.M()`, `await on`, the waits of the net package - which throws the exception, or with
  `CancellationToken.Current().ThrowIfCancelled()`. Code that never waits is not stopped.
- `new CancellationSource()` made inside a task follows the task's token; `CancellationSource.Detached()` follows nobody. `CancelAfter(5s)` cancels later.
  Sources and tokens are never copied (`[NoCopy]`): a thread gets one with `until`.

### A value that another task delivers: `Completion`

```fire
#import "time"
var c = new Completion()
var s = c.Share()                                // a second Completion on the same value, for the other task
fire handover s {
    Sleep(20ms)
    s.Set("ready")
}
print(c.Wait(2s))                                // ready - waits until the value is there (at most 2 s)
```

- `Set(value)` delivers the value; only the first `Set` (or `Fail`) counts, a later one returns `False`. The Completion keeps a **copy** of the value
  (objects, arrays and buffers deep, like `taking`), and every `Wait()` returns a copy of its own - the tasks never share it.
- `Fail(exception)` delivers an exception instead: `Wait()` throws (a copy of) it. `IsDone` asks without waiting.
- `Wait(limit)` waits like `Sleep` - the task gives its worker to others, the main program keeps serving its windows and its queue - until the value is
  there. It follows the task's token (`until`, a cancelled source: `CancelledException`), and after `limit` it throws a `TimeoutException`; without a
  limit it waits as long as it takes.
- A Completion is never copied (`[NoCopy]`): `Share()` gives another one on the same value, which goes to a thread with `handover`, as the argument of an
  actor's method (`reader.Expect(id, c.Share())`) or lent to an awaited call. The value lives as long as one of them does.

## Channels

A `Channel<T>` is a queue between threads: `Send(v)` puts a value in (it waits while the channel is full), `Receive()` takes the next one out (it
waits while it is empty). Waiting does not hold anything up: the scheduler runs other tasks meanwhile. A thread gets a channel with `fire with` - an
end of its own on the same queue:

```fire
#import "time"
class Job { public int Number; construct(int n) { this.Number = n } }
var jobs = new Channel<Job>(4)      // at most 4 waiting values (the default: 16)
var results = new Channel<int>()
fire with jobs, results {
    foreach (job in jobs) { results.Send(job.Number * job.Number) }   // until the channel is closed and empty
    results.Close()
}
for (int i = 1; i <= 3; i++) { jobs.Send(new Job(i)) }
jobs.Close()
int sum = 0
foreach (r in results) { sum = sum + r }
print(sum)                          // 14
```

- A value (a number, a text, a bool) goes as it is. An object or an array goes only fresh (`new Job(1)`, `new float[n]`, an array literal `[1, 2]`, the result of a call) or with a word:
  `Send(copy x)` (a copy) or `Send(take x)` (moved - like `handover`, every other reference to it is dead; a frozen object keeps its identity, because
  nobody can change it). Without one it is TC029 (an error, also in lax mode) where the type is known, else the ArgumentException.
  A moved array of numbers (`float[]`, `int[]`, also one in an object) costs nothing per element in a native build, like a byte buffer; an array of
  strings or objects is walked once (its elements move with it), `copy x` of a number array copies its memory in one block.
- A frozen object without a word is **lent**: `Send(r)` - the sender stays its owner, the receiver gets a reference and reads it in its own thread (fields,
  methods, `==`, `copy r` for one of its own; sending it on lends it again). Only the owner moves it: `take r` in the receiver is the
  AccessDeniedException. The lending lasts as long as the frozen object does: when the owner destroys it (its scope ends), the next use in any thread is
  the DestroyedException - a read that is under way at that moment still ends normally (natively the memory goes only once no reader can be looking at
  it any more). When the owner moves it on (`take r`, `handover`), the receivers' references end the same way:

```fire
frozen Note { public string Text; construct(string t) { this.Text = t } }
var notes = new Channel<Note>()
var read = new Channel<int>()
var gone = new Channel<int>()
fire with notes, read, gone {
    var n = notes.Receive()
    print(n.Text)                   // hello - lent, not copied
    read.Send(1)
    gone.Receive()
    try { print(n.Text) } catch (DestroyedException e) { print("gone with its owner") }
}
if (true) {
    var note = new Note("hello")
    notes.Send(note)                // lent: `note` is still this scope's
    read.Receive()
}                                   // the scope ends: the note dies - in the thread too
gone.Send(1)
```

- What travels belongs to the channel; after `Receive` it belongs to the receiver - when the receiving thread ends, it ends with it. What nobody
  received is destroyed with the channel.
- `Receive(limit)` waits at most `limit` (the TimeoutException); `TryReceive()` does not wait - undefined when nothing is there. A closed and empty
  channel gives undefined (`foreach` ends there) - also a `Channel<defined int>`: both are declared `undefined T`.
- `Send` gives False when the channel is closed (nothing moved). `Close()`, `IsClosed`, `Count`.
- The channel closes when the one that made it ends (the main program: see [The end of the program](#the-end-of-the-program)). It is never copied (`fire taking ch` is the ArgumentException) - it goes with `with`.
- Both directions: `Channel.Pair<A, B>()` gives an end that sends `A` and receives `B`; `.Other()` is the end that sends `B` and receives `A` (it goes to
  the thread with `fire with`). `Close()` ends the direction of the end it is called on:

```fire
#import "time"
var left = Channel.Pair<string, int>()
var right = left.Other()
fire with right {
    foreach (s in right) { right.Send(s.Length) }
}
left.Send("hello")
print(left.Receive())               // 5
left.Close()
```

- `IChannelEnd<A, B>` is what every channel offers - `Send` of A, `Receive`/`TryReceive`/`foreach` of B, `Close`, `IsClosed`, `Count`: an end of
  `Channel.Pair<A, B>` is one. `IChannel<T>` is an `IChannelEnd<T, T>`: `Channel<T>` and `Net.Channel<T>` implement it - a method that takes an
  `IChannel<int>` works with both, one that takes an `IChannelEnd<int, int>` also with an end of `Channel.Pair<int, int>`.
- Between programs: `Net.Channel<T>` (`#import "net.channel"`) is the same over a TCP connection - see Net.Channel (`docs/networking/net-channel.md`).

## Actors

An `actor` is declared like a class. A method call on an actor does not run the method: it puts a **message** into the actor's mailbox. The thread
that created the actor (its home thread) runs the messages with `process`:

```fire
actor Logger {
    public int Count
    construct() { this.Count = 0 }
    public undefined Log(string text) {
        this.Count++
        print("log: " + text)
    }
}
var logger = new Logger()
fire with logger {
    logger.Log("one")                       // only posts a message
    logger.Log("two")
}
process logger                              // waits for a message and runs it
process logger
print("messages: " + logger.Count)          // messages: 2
print(try process logger)                   // False - the mailbox is empty
```

- `process a` waits for the next message and runs it; `try process a` runs one if there is one and returns `True`/`False`.
- References to actors may be passed to threads with `fire with a` (several: `fire with a, b`; together with `taking`/`handover`) - the one
  controlled exception to "no shared memory". An actor that a thread reaches
  through a field or an element of what it takes (`taking`, an argument of `fire Method(...)`) is not copied either: its reference goes along, so a
  router or a service object that holds an actor can be taken to a thread and still talks to the one actor.
- A thread that needs an answer awaits it: `var n = await counter.Get()` posts the message and waits until the actor's home has run it at its
  `process`; the result comes back (an exception that nothing in the method caught is thrown at the `await`). What the method made (`return new Box()`)
  is handed over; what the actor keeps - a field, a global - comes back as a copy. On the actor's home thread `await a.M()` runs the method at once,
  like a call (waiting for its own `process` would never end). Threads themselves have no return values.
- The arguments of a message: a direct `new` (`logger.Log(new Entry())`) is handed over to the actor's home thread; another new value (`copy x`, a call
  result) belongs to the message and then to the method that runs it; a variable or a field is passed as a reference and stays with its owner.

### `ref` parameters of actors

A `ref` parameter writes into the variable of the caller. An actor runs the message later and in its own thread: by then the method that has the variable may have ended.
fire does not check this while the program runs; forge reports it:

```fire
actor Counter {
    #nowarn TC062
    public undefined Add(ref int n) { n = n + 1 }       // TC062 without the #nowarn
}
var counter = new Counter()
int i = 1
// counter.Add(i)                    // error TC061: nobody waits for the message
await counter.Add(i)                 // right: 'i' lives until the method is done
print(i)                             // 2
```

- **`TC061`, an error:** a call without `await` on another actor.
- **`TC062`, a warning:** the places where it can go wrong - a `ref` parameter of a **public** method of an actor; a reference to such a method (`counter.Add` as a value) and a lambda with `ref` that is bound to an
  actor with `on`; a call of the actor's own method without `await` (`Add(k)` or `this.Add(k)` - also a message to itself, `k` a local variable); `await counter.Add(i) until 1s`, which may stop waiting before the
  method is done; `fire Add(i)`, whose thread works on a copy of `i`. `#nowarn TC062` in the file switches it off.
- Private and protected methods get no warning at the declaration: only the actor itself calls them.
- A method that returns the new value is almost always the better way: `i = await counter.Next(i)`.

## Ending: `leave` and `terminate`

- `leave` ends the current thread at once; its `finally` blocks and destructors still run. In the main program, `leave` ends the main program (it still
  waits for the running threads).
- `terminate()` or `terminate(value)` ends **all** threads and the program, from anywhere. `value` becomes the exit code.
- `catch terminate(v) { ... }` in the main program is a last hook that sees the value; it cannot stop the end.

```fire norun
fire {
    print("before leave")
    leave
    print("never")
}
catch terminate(v) {
    print("terminating with " + v)
}
terminate(3)
print("never printed")
```

## The end of the program

When the main program's code ends, it waits for the threads that are still running before it destroys its globals. Two rules keep that from hanging:

- **Standstill**: when every thread that is left waits in a channel (`Receive`, `Send`, `foreach`), for a socket or in `process` (for a message to an
  actor of its own), nobody can go on - the channels the main program made are closed. When after that everything that is left stands still again
  (the threads the closing woke have sent what they still had to send) and no thread waits for a socket (it can still bring work from outside),
  a `process` that waits for a message ends its thread like `leave` (its
  `finally` blocks and destructors run; a message that is already there is still run). A `foreach` over a closed channel ends, a `Receive`
  gives undefined, a `Net.Channel` sends its end. So a home thread that loops over `process` (a pool, a directory of pages, the home of RPC calls) does
  not keep the program for the 60 seconds of the limit. Threads that wait for something else (a channel of their own, `Sleep`) are left alone.
- **Limit**: 60 seconds after the end of the main program the threads that are still there are ended like with `terminate` (at their next safe point
  or wait), with a line on stderr. `#endwait 5s` sets another limit, `#endwait undefined` none. While a window keeps the program open, the time does not
  count.

```fire
var numbers = new Channel<int>()
fire with numbers {
    int sum = 0
    foreach (n in numbers) { sum = sum + n }
    print(sum)                      // 6 - the channel closed at the end of the main program
}
numbers.Send(1)
numbers.Send(2)
numbers.Send(3)
```

## Errors in threads

An exception that a thread does not catch ends the thread and is delivered to the main program. `catch threads(Type e) { ... }` in the main program
handles it; `catch threads() { ... }` catches the rest. Without a handler, the program stops (as after an exception of its own that nothing caught: the exception is reported, the objects
are destroyed with their destructors, the exit code is 1). The exception keeps the stack trace of the thread; it
ends with the line of the thread, `in thread 'Fire #1', started at main.fire:4` ([Exceptions](14-exceptions.md#stack-traces)). The thread has ended - its objects are destroyed - before the handler runs; the
exception belongs to the scope of the handler and dies with it, unless the handler takes it out with `take`
([Exceptions in threads](14-exceptions.md#exceptions-in-threads)). When the program ends by `terminate`, the threads that are still running leave, and an exception that one throws on the way out is
delivered to the handler as well; once the program has failed, what the other threads still send is reported, not delivered.

```fire
#import "time"
catch threads(Exception e) {
    print("a thread failed: " + e.Message)
}
fire {
    throw new Exception("boom")
}
Sleep(200ms)
print("main is fine")
```

`resume` works only in the thread that threw the exception.

## Exercises

1. Start three threads that each print their number; run the program several times - is the order always the same?
2. Compute the sum of 1..1000 in two threads (1..500 and 501..1000) and add the parts with `sync global`.
3. Write an actor `Bank` with `Deposit(int)` and `Balance()`; let two threads deposit money and process the messages in the main program.
4. Write a thread that checks `sync` in a loop and `leave`s when the original object has been deleted.
5. Catch an exception of a thread with `catch threads(...)` and print which thread failed.
