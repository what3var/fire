# Tasks, `await` and multicore - roadmap

**Steps 1 to 6, 8 and 9 are built** in the runtime (`native/runtime/fire_rt.h`), the compiler and the prelude; step 7, the VM on the scheduler, is open. The
language is described in [Threads and actors](language/15-threads-and-actors.md) and [Lambdas](language/12-lambdas.md), the mechanism in
[THREADING_DESIGN.md](spec/THREADING_DESIGN.md). This page keeps, step by step, what was built, the decisions behind it, what was measured and what is open.
Comments in the code name its steps and sections.

## 1. Multicore: the runtime without a global lock

fire threads share no memory that can change except the globals of the main program, so a native program runs fire code on all cores. The global lock (GIL) is
off wherever the threads of the platform are real and the compiler has atomics (`FIRE_NO_GIL`, the default on Linux, macOS and Windows, also with modules, plugins
and DLLs). DOS, Win16, wasm and FreeRTOS keep it, and so does the VM; `FIRE_GIL` keeps it anywhere.

| Step | What replaces the lock |
|---|---|
| 1a | the build switches and the thread cases of the suite under ThreadSanitizer |
| 1b | **a string belongs to one thread**: its counts are plain; it is copied where it crosses to another thread, and a string or lambda of the shared domain counts atomically (`R_SHARED`) |
| 1c | the slot table in segments that never move, free slots cached per thread, generations read and written atomically |
| 1d | one small lock each for the queues of sections and jobs, the mailboxes, the thread list |
| 1e | a reader/writer lock for the globals (`DomLock`): the main program holds the write side while it runs, a thread takes the read side at its first touch and lets go at its next safe point; a section holds the write side alone |
| 1f | a lock per package around its natives (`"threadSafe": true` in the manifest: none) |
| 1g | all of it by default |

What holds on top of it (THREADING_DESIGN section 7 has the details):

* **A thread takes what it reads:** a string or lambda read out of the shared domain gets a count of the thread's own.
* **A thread in a long native holds nobody up:** it holds the read side only when an argument is of the shared domain or may lead into it.
* **The order of the locks:** the globals' first, then a package's. Who holds a package's lock without the globals' gives it back before it waits for the globals'.
* **Global buffers are shared memory:** their elements are read and written without a section; what is protected is their lifetime.
* **Arrays and objects of the domain:** no memory is freed while a thread may use it. The slot table carries the mark of the domain, and the read side is taken *before*
  the generation is compared. A program without threads compiles to the same machine code; with threads a thread summing an array of the domain takes 0.55-0.6 s
  instead of 0.50 s.

## 2. The state of a strand

The state of a strand (`FIRE_THREAD_VARS`: unwinding, the pool of temporaries, handlers, the slot cache, ...) is one structure; a worker holds only a pointer to the
running one (`fire_curTask`). It must not be in `thread_local` variables: a compiler may keep the address of one across a switch, and after a move it names the
old worker's. For the same reason the pointer is read through a function that is never inlined. A thread of a package that calls into the runtime attaches itself
(`fire_strandAttach`). Measured with four strands on four cores: 383 ms with thread-local variables, 399 ms with the structure, 487 ms with the GIL.

## 3. The scheduler, `fire` and `await`

* **A fire thread is a task**: a coroutine with a stack of its own (`platform/std/fire_coro.h`: assembler on x86-64, 15 ns a switch, fibers on Windows, ucontext
  elsewhere), 8 MB reserved and committed on use, with a guard page. So `Sleep` and every wait work deep in calls, and no "async" spreads through the code.
* **Workers** are system threads, one per core to begin with, each with a queue of its own and work stealing; the sleepers are in a heap. A worker in a native that
  waits counts as blocked, and another one starts; an idle one ends after 10 s. Safe points give the turn away at the end of a time slice.
* Measured on 4 cores: 20000 `fire` that do nothing: 82 ms with tasks, 531 ms with system threads. 32 tasks that give their turn away 20000 times each: 2.26 s with one
  shared queue, 0.46 s with the queues of the workers.
* **`fire`** starts and forgets, and returns nothing (no future). **`await`** waits: the result is handed over, an exception is thrown again at the `await` with its type.
* **Lending:** while a direct `await` waits, the caller is stopped and nobody else reaches its objects. So the awaited code uses them without a copy, on the strand of
  the caller.
* **`await [f(), g()]`** starts all calls, waits for all and gives the results in the order of the brackets; the first exception in that order is thrown. Natively the
  calls run side by side when no two of them reach the same object (else one after the other: lending to two at once is not safe).
* **`await actor.Method()`** is the way back of an actor: natively about 30 us for a round trip.
* **`dedicated`** gives a system thread of its own, for work that blocks in natives for a long time.
* **`taking x` / `handover x` at the use**, inside a block or a lambda, is the same as the clause.

## 5. The UI loop

* **5a** The main program is pinned, not alone: while it waits, its thread is a worker of the pool - but it takes a task only when that task really waits for a worker, and the
  task gives the thread back at the main program's deadline, at the latest after 10 ms (`FIRE_HOME_LEND_MS`). A single native call that runs long holds it until it
  returns.
* **5b** The wait of the UI loop is a wait of the main program, and every wait of the main program serves its windows: the events go into their inbox, the window answers the
  system at once (it repaints, it answers pings), and no fire code runs in the wait. The wait is the system's together with the wake signal of the scheduler: `poll` on the
  X connection and a pipe, `MsgWaitForMultipleObjects` on Win32; elsewhere (Wayland, Cocoa, DOS) the runtime's own wait, with the pump at each of its turns.
* **5c** Event handlers are members of the main program's group: a handler that waits stops only itself, and it is undisturbed between two waits.
* **5d** `fire on window { }` and `await on window { return ... }` run a block in the main program.

## 6. Cancellation

* Every task has a token; the token of an awaited call is linked to the caller's, `fire` inherits none. `new CancellationSource()` made inside a task follows the token of
  the task; `CancellationSource.Detached()` follows nobody. **`until`** gives a task a token or a time limit (`TimeoutException`, a `CancelledException`).
* The nodes of the tokens are a tree in the runtime, apart from the fire objects. `Cancel` wakes every wait at once; nobody polls.
* A cancelled task is not stopped hard: the next wait or `ThrowIfCancelled()` throws, `finally` and destructors run.
* **`Completion`**: a value that another task delivers (`Set`, `Fail`, `Wait`, `Share`), for an answer that arrives over another path.

### Step 8 - captures only with a word, globals by taking, `on` runs on its target

Decided by the user; built, rule 10 included:

1. **Every implicit copy is said** - a number too: `TC023` for each variable that a lambda or a `fire` body uses without a word.
2. A captured copy is a variable of the lambda: assigning to it is allowed and changes only the copy.
3. **Any object can be the target of `on`.** Its home is the thread that owns it; a call from elsewhere runs there, the caller waits and serves its own calls meanwhile.
4. **Lambdas may go to other threads**, with their captures; a bound lambda keeps its target.
5. **What `handover` moves into a lambda belongs to the lambda's scope.**
6. A `take` into an implicit copy is said too (`TC024`).
7. The captures belong to the scope that the lambda makes, not to the scope that declares it.
8. **The lambda has a store, and each call gets a fresh copy** of each `taking` or implicit capture (lent from the store where the body only reads it) and the same
   `handover` instance.
9. **Lambdas are part of the owner structure**, like objects; a call of a dead lambda is a `DestroyedException`.
10. **Globals stay accessible:** a global without a word is not captured, the original is read. From another thread a write moves the value into the main program (an object needs
    `copy` or `take`, a fresh one none), and a method call on a global object runs in the main program - unless the method only reads. `(taking g)` gives a copy,
    `handover g` is a compile error. `sync global { }` makes several steps one.

### Step 9 - records, `with`, channels

Decided by the user; built:

* **Records** never change after their construction, `==` compares the content; they have an owner like objects. A transfer does not kill the other references: the sender may
  go on reading as long as the record lives.
* **`with`**: `copy r with { .x = 1 }`, for records also `r with { ... }`, for objects with `copy` or `flat`. The constructor does not run.
* **`Channel<T>`**, `Channel.Pair<A, B>()` and `Net.Channel<T>`: an object goes only fresh, copied or taken; a record without a word is lent. A destroyed lent record is dead at
  once, and its memory goes when every strand that reads lent records has passed a safe point (the user: "möglichst streng").
* **No shared objects** (the user): an object stays where it lives; other threads reach it only through calls of lambdas bound to it, jobs, `await on` and actors.
* **The end of the program** (the user: "Stillstand + Zeitlimit"): when every thread that is left waits in a channel or for a socket, the channels the main program made
  close; `#endwait` (60 s without a directive) ends the threads that are still there. "Ein Warten in process zählt wie ein Warten in einem Kanal."

## Open

* **Step 7 - the VM on the scheduler.** The VM has one system thread per fire thread and holds the GIL while it runs fire code (`native/vm/vm_threads.c`), and it runs the calls
  of `await [ ... ]` one after the other. The interpreter keeps its frames on the heap, so a wait on the level of the loop could suspend the task without a switch of the
  stack; a wait inside a callback, a getter or a native would count as blocked.
* **The main program borrows what it reads:** `U.Pair(G.name, U.Change())` where `Change` replaces `G.name` is a use after free without any thread; the same when a section
  replaces the global at a safe point of the main program.
* **Pointers to fields** (`ref o.f`) of an object of the domain have no generation check.
* **Loops of the runtime that call fire code while they hold an array** (a callback of `Sort`, a native that calls back): the read side goes at the safe points of the callback.
* **Two packages whose natives call back into fire code that calls the other one:** the locks of packages have no order among themselves.
* **`await [ ... ]` gives `any`** elements; the common type of the results, as for an array literal, is not derived yet.
* **`process` does not look at the token of its task.**
* **Coroutines in assembler** for arm64 and riscv (ucontext today); FreeRTOS and wasm have no pool of tasks.
