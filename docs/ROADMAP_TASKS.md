# Tasks, `await` and multicore - roadmap

> **State 22.12.2026:** the C# implementation is removed from the repository (`src/`, `fire.sln`: the C# VM at M1, the C# forge with `fire.Native` and the C#
> ember at M3, last the C# spark with `fire.Testing` and `fire.Benchmarks`). forge is C (`native/forge`), the VM is C (`native/vm`), spark and ember are fire
> (`tools/spark`, `tools/ember`). "VM (C#)", `fire.Runtime...` and other C# names below are the state of their date; the VM is `fire`, the VM in C, which
> runs on the same C runtime as a native program.

Status: **steps 1-7 built** (see the details of each step below). fire was meant to be a nicer counterpart to async/await; it had `fire`
(a thread, no result) but no way to wait for a result. This plan adds `await`, a scheduler with a pool of workers in the C runtime, and removes the global
lock so that fire code runs on all cores.
It is the base of the HTTP server (docs/ROADMAP_HTTP.md). Open points are marked **open**.

## 1. Where we are

* **VM (C#):** every fire thread is a real .NET thread with its own VM instance - already parallel, no global lock. The globals of the main program
  are protected by a reader/writer lock (`ThreadShareLock` in `GlobalsBroker`): threads read them directly, changes go through sections that the main
  program grants. The model "no shared memory" works on several cores there.
* **Native (C runtime, `native/runtime/fire_rt.h`):** every fire thread is a real thread, but all fire code runs under one **global lock (GIL)**, a fair
  ticket lock that is handed on at safe points (loop back edges, function entry, every 4096 stations, waits). Only one core works.

## 2. Multicore: removing the GIL from the C runtime

What the GIL protects today, and what replaces it:

| What | Without the GIL | Replacement |
|---|---|---|
| state of a strand (`g_unwind`, pool, handlers, ...) | fine, already `thread_local` (later: per task, section 4) | - |
| objects, owner lists | fine, every object belongs to exactly one thread | - |
| **globals of the main program** (threads read them directly) | torn values, use after free | reader/writer lock as in the VM; the objects of the global scope are already marked (flag 64, `domainLink`) |
| **reference counts** of strings (`rc++`, not atomic) | strings cross threads (globals, `taking`, results) | **a string belongs to one thread**: its counts stay plain; where it crosses a thread boundary (`taking`, `fire` arguments, `sync`, messages, results, exceptions of a thread) it is **copied** like the objects. Only the global scope is shared: a string stored there (a global, a field of an object of the global scope, flag 64) once the first `fire` ran is marked *shared* and counts atomically. A lock alone is not enough there, because a count taken under the lock is let go after it; literals stay immortal |
| slot table of generations (`g_slots`) | `realloc` while others read, one free list | segments that never move, free slots cached per thread, generations read and written atomically |
| global maps: probes, mailboxes, `originOf`/`copiesOf`, run-time units, host services, thread list | changed at the same time | one small mutex each (rarely used); probes may move to the object later |
| natives of packages (today under the library's lock) | not written for parallel calls | one lock per package by default; a package that declares itself thread safe in the ABI runs without it |
| `terminate`, the debugger | need every thread to stop | through the existing safe points (`g_attn`) |

Check: the thread tests of the suite on several cores, plus a run under ThreadSanitizer.

### Step 1 in detail: what the GIL protects in `fire_rt.h` today (inventory)

The state of a thread is already `thread_local` (`FIRE_THREAD_VARS`: unwinding, pool, handlers, global scope, sections, ...). What is shared:

| State | Changes at run time? | Plan |
|---|---|---|
| `g_enums`, `g_unitTo/From`, `g_textUnits`, `g_classDescs`, `g_resources`, `g_argc/argv`, `g_enumerateItems`, `g_defaultTimeoutTicks`, `g_terminateFn`, `g_globalJobs` | no - set before `fire_main` (`fire_init`, unit init) | nothing (read-only); an assertion in debug builds that they are not written after the first thread started |
| `g_slots` (generations, free list, `born`/`freed`) | yes - every object, array, buffer | 1c: segments that never move (a table of segment pointers), free slots cached per thread and refilled in batches under a mutex, generations as atomics |
| reference counts (`retain`/`release`, `rc++`) | yes - strings cross threads (globals, `taking`, results, messages) | 1b: strings are copied at the thread boundary (like objects); strings of the global scope are marked shared and count atomically (`retain`: one branch on the bit) |
| `g_ud`, `g_udCount` (units made at run time) | yes, rarely | 1d: a mutex for adding; readers see a published count (release/acquire) |
| `g_fieldPtrs`, `g_targsHead`, `g_probeNodes`/`g_probeNextId`, `g_pluginRf`, `g_hostServices`, `g_threadsCatches` | yes, rarely | 1d: one small mutex each |
| `g_mailboxes`, `g_originOf`/`g_copiesOf` (actors, copies across threads) | yes | 1d: one mutex each (the maps are only touched at copies and messages) |
| `g_threadList`, `g_threadsLive`, `g_pendingExc`, `g_reqs` (sections), `g_terminate` | yes | 1d: under the existing event mutex (`g_evM`) where they are already signalled; sections keep their protocol |
| globals of the main program and the objects of the global scope (`g_domainOn`, `g_domainRoot`, flag 64) | yes - threads read them, sections write them | 1e: a reader/writer lock as in the VM (`ThreadShareLock`): reads by threads under the read lock, sections and the main program's writes under the write lock |
| natives of packages | they assume one caller at a time | 1f: the GIL becomes the lock of the package (`fire_pkgLock` exists for libraries already); a package can declare itself thread safe |
| the debugger (`g_dbgArmed`, its threads), `terminate` | stop the world | through the safe points (`g_attn`) as now - the GIL hand-over points stay the safe points |

Order, each step with the GIL still on (no change of behaviour, the suite stays green), the last one switches it off:

1. **1a** a build switch `FIRE_NO_GIL` and the test setup: the thread tests of the native group also with `FIRE_NO_GIL` and under ThreadSanitizer (`-fsanitize=thread`), on 4 cores.
   *Begun:* `FIRE_NO_GIL` makes `gilAcquire`/`gilRelease` empty. With the GIL a program with two fire threads, `taking` and `sync global` is clean under
   ThreadSanitizer (gcc, 4 cores); without it ThreadSanitizer reports 9 races, all where the inventory expects them: the queue of section requests
   (`reqPush`/`reqPop`/`drainQueue`/`sectionAcquire`/`sectionRelease`, 1d) and the slot table (`slotAcquire`, `allocArr`, 1c).
   *Done:* the test "ThreadSanitizer: die Thread-Faelle laufen ohne Data Race (mit GIL)" of the native group builds all thread cases (`Threads:`) with
   `-fsanitize=thread` and fails on any report; `FIRE_TEST_NO_GIL=1` builds the same cases without the GIL - the work list of 1b-1f. Before 1c/1d that run
   had races in 42 of the 52 cases (the first of each: the section queue, the slot table, the thread list and count, mailboxes, `terminate`, the globals).
2. **1b** strings per thread: copied at the thread boundary, shared (atomic) only in the global scope. *First part done* (`FIRE_STR_CROSS`, with
   `FIRE_NO_GIL`): `strCross` copies a string where it would cross - `taking` (the copier's `cross`), `sync` (case A and every string that goes back),
   `handover` (the strings in the moved parts), the arguments of `fire global` and of actor messages, the value of `terminate`. The bit `R_SHARED` in the type
   byte of a string or lambda makes its counts atomic (`retain`/`release` look at it first: one byte, a branch that is never taken in a program without
   threads); the lambda of a `fire global` job carries it (made in the thread, let go of by the main program). `sync` writes into its original inside a
   section, `originOf`/`copiesOf` have `g_originM`. *Second part done (with 1e):* a string or lambda gets `R_SHARED` when it goes into the shared domain -
   a store into a global or static field (`FIRE_DOM_SHARE`), a field or an element of an object or array of the domain (`FIRE_DOM_STORE` in `setFieldAt`,
   `arraySet` and the generated setters), and at the first `fire` everything the domain holds already (`markOwnedShared`, the program's
   `fire_shareGlobals`). Whoever writes the domain holds its write side, so nobody counts the string at that moment. An original of another fire thread (not the main program) - `fire taking a { ... sync a }` inside a
   thread: rare, but allowed fire and correct in the VM (a lock per tree) and with the GIL, so without the GIL it was a regression (a race, a use after
   free when the owner destroys the original) - is now a section of its owner: `taking` notes the owner's `ThreadRec` beside the original, `sync` asks it
   (`threadRecAsk`), the owner grants it at its next safe point (`ATTN_PEER`) or while it waits (`blockUntil` serves it) and waits until the sync is done; an
   owner that ends destroys its originals first (`sync` says undefined) and then grants what is still asked. A sample where the owner reads the original
   while a child syncs into it: 14 races before, none after. In step 4 this becomes the mailbox of a task.
3. **1c** the slot table in segments. *Done* (only with `FIRE_NO_GIL`; the GIL build keeps the one array): `FIRE_SLOT_SEGMENTS` - a directory of 2^14
   segments of 2^14 slots that never move (the same two loads as before), the free slots cached per thread (64, exchanged half by half with the shared
   stack under `g_slotM`, given back when a thread ends), generations read and written atomically (relaxed: plain moves on x86 and arm).
4. **1d** the maps and lists with their mutexes. *Done for the threads' own tables:* `g_reqM` (the queue of sections and jobs; a section request
   counts its two holders atomically and is handed over with release/acquire), `g_mailboxM` (actors), `g_thrM` (the thread list, their exceptions, the
   value of `terminate`; `terminate` requested and the live count are atomic). The platform layer got `fire_atomic_loadAcquire`,
   `fire_atomic_storeRelease`, `fire_atomic_addAcqRel`. Still open: probes, `originOf`/`copiesOf`, run-time units, host services.
5. **1e** the reader/writer lock of the globals. *Done* (`DomLock`, with `FIRE_NO_GIL` it takes the place of the GIL): the main program holds the write
   side while it runs and lets go of it where it let go of the GIL (waits, blocking natives) and, when threads wait to read, at its safe points; a fire
   thread takes the read side when it first touches the shared domain - `FIRE_DOM_TOUCH` in `leafOf` (one test of flag 64 in the header; every access to
   an object, array or buffer goes through it), `FIRE_DOM_READ` before a thread reads a global or a static field - and lets go of it at its next safe point
   or wait; threads read side by side, a thread that never touches the domain never waits. A section holds the write side alone. A program with two
   threads reading global strings and fields of a global object while the main program rewrites them is clean under ThreadSanitizer without the GIL.
6. **1f** a lock per package instead of the GIL around natives. *Done:* in a program with fire threads every call of a package's native is between
   `FIRE_PKG_ENTER`/`FIRE_PKG_LEAVE` of that package's lock (`fire_pkgM`, nothing with the GIL; a typed native in C then goes through its Value). The lock is
   given back where the GIL was (`gilRelease` in a native that waits, the safe points of a callback). `"threadSafe": true` in the manifest: no lock
   (`time`, `compression`, `hash` of the standard packages).
   *A thread in a long native holds nobody up* (`fire_natBegin`/`fire_natEnd` around every call of a package's native, outside the package's lock): a
   thread holds the read side of the globals for a native only when an argument is of the shared domain or may lead into it (`fire_natArg`: an object, an
   array of anything but numbers, a pointer, a buffer or array the global scope owns); for any other native it does
   not take the read side, and lets go of it when it holds it (what it read from the domain is its own, see "a thread takes what it reads" below). Before, every native of a package without `threadSafe` took the read
   side for the order of the locks and held it for the whole native, and a thread kept the read side for the 4096 safe points of its tick - the main
   program stood at its next safe point or back from its own native. A reader is now also asked to let go at its next safe point (a jump back of a loop, the entry of a
   function) when someone waits for the readers (`ATTN_DOM`). The order of the locks stays the globals' first, then a package's: a strand that holds a package's lock without
   the globals' gives it back before it waits for the globals' (`domReadTake` in a callback of the native, `domWriterEnter`, `gilYield`,
   `strandAcquire`), so the main program, waiting for a package's lock with the write side in the hand, waits for a native that ends without the
   globals. With the GIL on real threads (a debug build) the threads that wait get the GIL right after a native that took long; during the native they
   wait. Open: two packages whose natives call back into fire code that calls the other one (the locks of packages have no order among themselves).
   *A thread takes what it reads* (the rule of the loads): a string or lambda that a fire thread reads out of the shared domain - a global, a static
   field, a field of an object or an element of an array of the domain - gets a count of the thread's own at the read, under the read side
   (`FIRE_DOM_LOAD`, `FIRE_DOM_TAKE`; atomic - everything the domain holds has `R_SHARED`; with the GIL the plain count), held by the thread's
   temporary pool until its scope ends. Like `taking` without the copy: a string never changes. Before, the temporary only borrowed the value and the
   main program could replace and free it as soon as the thread let go of the read side between the read and the use (`U.Pair(G.name, U.Slow())`: the
   safe point at the entry of `Slow`, then `retain` of the parameter in `Pair` - a use after free, also with the GIL). With it the limits of the
   natives went: a native lets go of the read side whatever the thread read before, a string or lambda of the domain as an argument does not hold it,
   and `ATTN_DOM` is served at every safe point. Open: the main program still borrows (`U.Pair(G.name, U.Change())` where `Change` replaces
   `G.name` - a use after free without any thread; the same when a section replaces the global at a safe point of the main program); pointers to
   fields (`ptrRead`); the modules (`fget`).
   *Global buffers are shared memory* (docs/language/15-threads-and-actors.md "Global buffers: shared memory", THREADING_DESIGN 7.1): the elements
   of a buffer of the shared domain - a global one, one in a field of an object or an element of an array of the globals - are read and written by
   every thread without the read side and without sections (`bufOf` does not touch the flag; no aset path or `sharedValue` makes a section of
   them); a race gives old, new or (a `word`) mixed bytes, visibility only after a synchronising operation. What is protected is their lifetime:
   before, the main program freed a buffer (`delete`, a reassignment that destroys the old one) while a thread was between the check of the
   generation and the access - a use after free under AddressSanitizer. Now such a buffer, destroyed while fire threads run, is dead at once and its
   memory a grave of the epochs of the lent records (`bufRetire`, `lentReclaim`; every fire strand is a reader from `threadRecBegin` on), freed
   when every strand has passed a safe point or waits; a native with such a buffer holds the read side (the buffers of the domain carry flag 64
   now, `fire_natArg`), and a callback or wait in it announces no epoch (`g_natDom`). Under ThreadSanitizer the element accesses are relaxed
   atomics (`FIRE_BUF_LD`/`FIRE_BUF_ST`), so the intended race is not reported.
   *Arrays and objects of the domain: no memory is freed while a thread may use it* (THREADING_DESIGN 7 "Objekte und Arrays des Bereichs:
   Lebensdauer"). Before, a thread checked the generation of an array or object of the domain (`leafAlive`), then `leafOf` waited for the read side
   while the main program freed it (an `int[]` replaced and deleted in a loop while a thread sums it: heap-use-after-free in `typeArray` under ASan;
   the same with the fields of an object, `list[i]`, `dict[key]`). No graves: the order is turned around. The slot table - never freed - carries the
   mark of the domain (`SlotEntry.dom`, set with flag 64, cleared when the slot gets a new value or the value moves into a thread), and `leafAlive`
   takes the read side for a marked slot *before* it compares the generation. Sound because nobody frees what is of the domain while a thread holds
   the read side: the main program destroys with the write side in the hand (it holds it while it runs), a section holds it alone; a thread's own
   values are its own. So a value a thread saw alive stays alive - memory and elements - until its next safe point; what it read before (a string, a
   lambda of an array of Values) is counted by the thread (`FIRE_DOM_TAKE`). What the generated code knew alive across a safe point is checked again:
   the C helpers of a typed array in a loop (`v_dom`, after `pollLoop` when the domain may have changed - `FIRE_DOM_STALE`: a thread that let go of the
   read side, the main program after a section or jobs it ran, `g_domChanges`), `self` of a method after the safe point of its entry
   (`FIRE_SELF_LOST`), `Flow.SelfAlive` after a jump back; `sharedValue` checks liveness before it reads the flags. Cost: programs without threads
   compile to the same machine code (sieve, objects, hashmap with `-m PERFORMANCE` and RELEASE: identical assembly). With threads `leafAlive` loads one
   more byte of the same entry (+7 % instructions in a loop that is nothing but generic array stores, about +10-15 % time there; a thread summing an
   array of the domain in a known-array loop: 0.50 s -> 0.55-0.6 s). Open: the runtime's own loops that call fire code while they hold an array
   (a callback of `Sort`, a native that calls back) - the read side goes at the safe points of the callback; pointers to fields (`ref o.f`) of an
   object of the domain have no generation check; `#performance` (no slots) checks nothing anyway.
7. **1g** `FIRE_NO_GIL` by default: `gilAcquire`/`gilRelease` only mark safe points; ThreadSanitizer clean on the thread tests. *Done:* the default where
   the platform's threads are real (`FIRE_PLAT_PARALLEL` from the posix and windows layers) and the compiler has atomics; the targets with a scheduler of
   fire itself (dos, win16, wasm) and FreeRTOS keep the GIL (debug builds no longer: a stopped thread answers the debugger's reads itself, fire_debug.h); `FIRE_GIL` keeps it anywhere. The modules (linkage static/shared, `FIRE_MODULES`, plugins) run without it since: the lock of a package
   is the runtime's by its import key (`FIRE_PKG_NAMED`, a module keeps the number in a word of its own), the program's `fire_shareGlobals` names the
   static fields of every module, TinyCC uses the slots of `FIRE_TLS_EMULATED` (the key once, `FIRE_ONCE`). The ThreadSanitizer test builds the default
   (`FIRE_TEST_GIL=1`: with the GIL). The DLLs of Windows (`FIRE_DLL`) run without it too, with tasks: the scheduler's data is the runtime DLL's and the
   pointers per system thread (the running task, the worker, its coroutine) are slots of the runtime DLL's block (`FIRE_TLS_DLL`, `fire_dllSlots`).

### Step 2 in detail - state per task

*Done:* `FIRE_TASK_STATE` (the default without the GIL; `FIRE_TLS_VARS` keeps the thread-local variables). The state of a strand - the list
`FIRE_THREAD_VARS` in `fire_rt.h`: `g_unwind`, the temporary pool, the handlers, the slot cache, the reader flags, ... - is one structure (`ThreadLocals`);
a worker holds only a pointer to the running one (`fire_curTask`, thread-local). A pointer read before a switch is still the task's after it - unlike the
address of a thread-local variable, which a compiler may keep across a call and which names the old worker's after a move. Every access is
`fire_curTask->name`, read without a test: every strand gets its structure before it runs fire code (the main program in `fire_threadsInit`, a fire thread
in `threadEntry`; a thread of a package that calls into the runtime: `fire_strandAttach()`/`fire_strandDetach()` - the threads of the packages today
(audio, circuits, scene3d, the window pump) do not). Measured with four strands on four cores (objects, methods, strings; the best of 7 runs): 383 ms with
thread-local variables, 399 ms with the structure (a test for a missing structure on every access cost 12 % - it is gone), 487 ms with the GIL; the code is
as big. Left per worker on purpose: two caches of unit factors and the last error text of circuits (pure caches, or read right after the call that set them -
no switch in between). FreeRTOS, TinyCC and the scheduler of fire itself (`FIRE_TLS_STRUCT`) and the modules (`FIRE_DLL`) had a structure already; the
switch of a task (step 3) sets `fire_curTask`.

### Step 3 in detail - the scheduler

*Done so far* (`FIRE_TASKS`: without the GIL, with the task state, where the platform has coroutines - posix, windows; `FIRE_NO_TASKS` keeps a system
thread per fire thread):

* **3a coroutines** (`platform/std/fire_coro.h`): the switch in assembler on x86-64 (System V; 15 ns a switch), fibers on Windows, ucontext elsewhere
  (arm64 and riscv in assembler are left for later); stacks reserved with a guard page below them (8 MB like a system thread, committed on use), a cache of
  64 stacks of ended tasks for the next ones; every switch is told to AddressSanitizer and ThreadSanitizer. A coroutine stopped on one worker goes on on
  another.
* **3b/3c the scheduler** (`fire_rt.h`, before `notifyEvent`): `fire` starts a task (`taskSpawn`). Workers - system threads, one per core to begin with -
  take the ready tasks from a queue; a task switches back to its worker to give its turn away, and the worker then requeues, parks or frees it (a task is
  never in a queue while its stack is in use; a wake while it is parking is put right by the worker, `TS_WOKEN`). `blockUntil` parks a task instead of
  blocking its worker: until an event, its time (the heap of the sleepers - `Sleep`), or one thing it waits for (`notifyKey`: a section granted or done, a
  message for an actor - waking every waiting task at every grant was quadratic). The safe points give the turn away at the end of a time slice when tasks
  wait for a worker or a sleeper is due. A native that waits (`gilRelease`) counts its worker as blocked: while tasks wait, another worker starts; an idle
  worker ends after 10 s (never the last). The task pointer (`fire_curTask`) is read through a function that is never inlined - ThreadSanitizer showed a
  compiler keeping the address of the thread-local slot across a switch, which is the old worker's after a move.
* Measured (4 cores): 20000 `fire` that do nothing: 82 ms with tasks, 531 ms with system threads; 10000 `fire` with a section each: 567 ms against 855 ms;
  four strands computing (objects, methods, strings): the same (about 230 ms). A program without `fire` is not touched.
* Fixed on the way: `blockUntil` read the count of events after looking at its condition - an event between the two was lost (the waits of the threads
  hid it by looking again every 5 ms).

* **3d work stealing:** every worker has a queue of its own (under a small lock of its own): a task that gives its turn away, a task started or woken by
  a task go there, without the shared lock; a worker takes from its own queue first, then from the shared one (the main program's and the timers' tasks),
  then it steals the oldest task of another worker. 32 tasks that give their turn away 20000 times each (`Sleep(0)`): 2.26 s with one shared queue,
  0.46 s with the queues of the workers; the other measurements are the same within the noise.
* The thread cases of the suite (287 checks with ThreadSanitizer) pass with tasks.

## 3. The language: `fire` and `await`

```
fire Log(text)                                  // fire and forget: starts at once, no result, nothing to wait for
fire taking list { Save(list) }

var n = await Count(list)                        // runs as a task; the caller yields until it is done and gets the return value
var s = await taking list { return list.Sum() }  // a block with return
var r = await [Load("a.json"), Load("b.json")]   // several at once, waiting for all: the results as an array
```

* **`fire`** stays fire and forget and returns nothing (no future). Arguments are copied by default (`copy`); `flat` or `handover` on request.
* **`await`** does the same as `fire` but waits: the calling task gives up control (yield) until the awaited one is done, then gets its return value,
  if there is one. The result is **handed over**, not copied (like `return new ...` goes to the caller). An exception in the awaited task is
  **thrown again at the `await`**, with its type; `catch threads` stays for `fire`.
* **Lending:** while a direct `await` waits, the caller is stopped and nobody else can reach its objects (no shared memory) - also on several cores.
  So the awaited call may use `this` and the arguments **without a copy**; a copy only on request (`taking`, `flat`). Objects of the global scope keep
  their lock. With several calls at once lending is only allowed when they share no objects; otherwise they get copies. Strings lent to several calls running at once are copied for all but one (their counts are plain, section 2).
* **Several at once:** `await [f(), g()]`, written like an array literal, starts all calls, waits for all and returns an array of the results in the
  order of the brackets. Its element type is the common type of the results (as for an array literal), `any` when they have nothing close in common.
  When several fail, all are waited for and the first exception in the order of the brackets is thrown.
  **What each call gets** is written with the call, inside the brackets, with the clauses of `fire` (`taking`, `handover`, `flat`, `copy`):
  `await [Load(a) taking a, Merge(x, y) handover y, taking list { return list.Sum() }]`. Lending applies per call (section above): what a call names
  in no clause and shares with none of the others is lent; what two calls share is copied for all but one, unless a clause says otherwise.
* **Pooled is the default.** A task runs on a shared worker; a real thread of its own with **`dedicated`** (`fire dedicated { }`,
  `await dedicated Work()`) for work that blocks in natives for a long time.
* **Actors get their way back:** a method call on an actor already posts a message; with `await` it returns the result:
  `var count = await counter.Get()`. The home of an actor processes its mailbox as a task in the pool. This closes the open point of the single
  instances in docs/ROADMAP_HTTP.md.

### Step 4 in detail - `await`

* **4a done:** `await Call(args)` and `await [taking x | handover x] { ... return v }` (the parser: `await` is a word only in front of what it awaits,
  like `trust`; the editor knows it). A single `await` runs the awaited code **on the caller's strand**: the caller waits anyway, so this is exactly
  lending - no copy, no switch; the result and an exception are those of a call. While the awaited code waits, the caller's task is parked and its worker
  runs others (step 3). Clauses after the call copy (`taking x` -> `copy x`) or move (`handover x` -> `take x`) the argument or receiver they name; the
  block form is a function of its own that sees only what it takes and the globals, called at once. Fixed on the way: `f(copy x)` on a lambda did not copy
  in a native build (the prefix CopyArgs was only read by calls of methods).
* **4b done:** `await [ ... ]`. The parser makes every element (a call with its clauses, or a block) a lambda that sees the caller's variables (lent)
  and keeps its result or exception: `(__res, __fails, __i) => { try { __res[__i] = call } catch (Exception __e) { __fails[__i] = __e } }`; the
  prelude's `__Await.All` runs them with the native `__await_run` and throws the first exception in the order of the brackets, or gives the results
  (the results belong to the array: the first slot claims them, SPEC 2.1). The VM runs them one after the other. A native build (`awaitRun`) runs them as
  tasks side by side - the last one on the caller's strand - when no two of them reach the same object (else one after the other: lending to two at once
  is not safe); the strings they reach count atomically from then on; every task has its own arrays of one element for its result and exception and a
  global scope of its own, which the caller takes over when all are done. The main program's globals are not lent (the calls read them directly): the
  global scope becomes shared as at the first `fire` - the tasks read it under the lock of the globals and change it in sections that the waiting caller
  grants; so calls that change the same global object run safely, in an order that is not fixed (as threads). A program with `await [ ... ]` uses the scheduler of tasks. Four calls that
  sleep 100 ms: about 100 ms natively; ThreadSanitizer and AddressSanitizer clean. The element type of the result is `any` for now (the common type of
  the results, as for an array literal, is left for later).
* **4c done:** `await actor.Method()`. The parser marks a method call after `await` (CallExpr.Awaited); the compiler puts the prefix
  `OpCode.AwaitReply` in front of it. On an actor the message then gets a way back (VM: ActorReply with an event; native: `g_awaitReplyTo`, which the
  actor's dispatcher compares with its receiver - with the generation, so a stale value never hits a later object - and `actorAwait`). The home of the
  actor runs the message at its `process` under a catch of its own: an exception that nothing in the method caught goes back and is thrown at the `await`,
  not to the handlers around `process`. The result goes over like a handover when the call made it, as a deep copy when the actor keeps it (a field, a
  global); the strings in it are copied for the other thread. The caller waits with its section given back (the home may be the main program, which
  waits for sections) - a task is parked, keyed to its reply; the main program serves its queue meanwhile. On the actor's home `await` runs the method
  at once, like a call. `terminate` ends the wait; an actor that dies with waiting messages answers them with undefined. Fixed on the way: the waits of
  `await [ ... ]` (4b) were not keyed - a task looked again only every 5 ms; keyed, a round trip of `await actor.M()` takes about 30 us natively
  (2000 in 62 ms; before the fix 5 ms each). ThreadSanitizer and AddressSanitizer clean with four threads awaiting one actor.
* **4d done:** `dedicated`. `fire dedicated { }` (and the call form) sets bit 1 of the `with` byte of OpCode.Fire; a native build starts a system
  thread of its own for it (`fireThreadDedicated`) instead of a task. `await dedicated X` (a call, a block, an element of `await [ ... ]`) puts
  OpCode.Dedicate/Undedicate around the call; natively the running task switches out with TA_DEDICATE, its worker starts a system thread that switches
  into the task's coroutine (a FireWorker with `dedicated`: taskRunning is false there, so the task waits, sleeps and blocks like a thread and never
  parks), and Undedicate switches out with TA_REQUEUE - that thread puts the task back into the pool and ends. It is the same strand, so lending stays as
  it is. An exception that leaves the call skips Undedicate: throwValueR, when the catch it found was there before the `await dedicated`
  (g_dedHandlers), takes the task back first. Nested: counted (an exception out of an inner one that the outer one catches keeps the task on its thread
  until the outer one ends). The VM ignores both (its threads are system threads). Twenty tasks in `await dedicated` sleeping at once: 25 system
  threads (20 of their own and the pool), 5 without `dedicated`; ThreadSanitizer and AddressSanitizer clean.
* Fixed later (with the capture of locals): a lambda inside a `fire` body could not use the variables of the body's top level (they are in the thread's
  own global scope - natively variables of the body's function); the lambda captures them now like locals, by value (Resolver.DefineCaptures).

### Taking at the use: `taking x` / `handover x` in a block or a lambda

* **Done:** in the body of a `fire` block or a lambda, `taking x` / `handover x` is an operand: the parser notes the variable with its way (a body inside
  a body passes its words on: the `fire` block around a lambda needs the variable first) and the block captures it like the clause (`fire taking x`,
  copies first, the moved ones last; `handover` resets the caller's variable as before); the lambda's capture is loaded as `copy x` / `take x` when it is
  made (ResolvedRef.LambdaCaptures.Loads). A local of the code around a `fire` block that the body uses without a word (Resolver: the names it uses that
  are locals there and that the body does not declare itself) is captured as a copy marked Implicit - `TC023` of the type checker (lax a warning, strict
  an error) - only when the copy costs memory (an object, an array, a string, an unknown value; a number is copied silently). A lambda without words
  captures as before: the instance is shared, nothing is copied, no warning. Tests: native == VM (copy, move, implicit copy, lambdas, a lambda and
  `await [ ... ]` in a `fire` body), TC023 lax/strict.
* **`handover x` in a lambda - done as far as the definition goes:** the instance (and what it reaches) moves into the lambda like a handover to a
  thread: the caller's variable is `undefined` afterwards and every other reference from before is dead (the next generation of the moved parts -
  VM: ObjectHandover.MoveAll, native: handOverAll via `__lambda_handover`; natively this needs the thread runtime).
  **Open (to be decided):** who owns the moved instance while the lambda holds it, and when it is destroyed. For now it belongs to the global scope of
  the program (it lives until the program ends) - a lambda owns nothing in either backend yet (natively a lambda is counted and could destroy what it
  owns at its end; the VM's lambdas are not counted). Also open: what a lambda that is called after its instance was destroyed or taken out sees.

## 4. The scheduler in C

All of it is a small part of the C runtime: native programs use it directly, the VM through the package ABI. Lean and fast.

* **A task is a coroutine with a stack of its own** (stackful): `Yield` and `Sleep` work anywhere, deep in calls - no "async" functions that spread
  through the code; every function can be awaited. Stacks are reserved and committed on use, with a guard page; small fixed stacks on the ESP32.
* **Context switch:** a few lines of assembler per architecture (x64, arm64, xtensa, riscv), fibers on Windows; wasm cannot switch stacks - there a
  task falls back to the behaviour of a thread where threads exist.
* **Workers:** one work-stealing deque each; a timer heap for the sleepers.
* **`Yield`** gives up control for an unknown time; the task goes to the end of the ready queue.
  **`Sleep(t)`** gives it up too and notes the wish to come back at `t`; from then on its urgency is highest: at every switch the overdue sleepers come
  first (by due time), then the ready queue.
* **Switch points** are today's safe points: where the GIL is handed on now, the scheduler checks whether the time slice is over or a stop is wanted
  (quasi preemptive, an endless loop does not block a worker). Waiting in the net package (it sleeps 1 to 10 ms between polls in fire code) becomes a
  switch by itself; later a poller (epoll, IOCP, kqueue) wakes tasks when a socket is ready.
* **The pool grows with the load:** at least one worker, normally up to the number of cores. A watcher starts another worker when one hangs in a
  blocking native while work is waiting (natives report enter/leave of a blocking call through the wrapper); idle workers end after a while.
* **State per task, not per thread:** a task can move to another worker, so its state must not be in `thread_local` (a compiler may keep the address
  of a TLS variable across a switch). `FIRE_TLS_STRUCT` (made for FreeRTOS) becomes the general way: the state is a struct on the task, the worker
  only holds "current task".
* **VM:** the CLR cannot switch stacks. The VM uses the queues, timers and pool rules of the C side but suspends a task itself by keeping its frames
  on the heap. Where a native calls back into fire (`call_lambda`) the task cannot be suspended: it counts as blocking and the pool adds a worker.

## 5. The UI loop

* The UI loop runs on **a pooled task of its own that is pinned** to the worker that is the main thread of the process (Win32 delivers the messages of a
  window to the thread that made it; AppKit must run on the main thread). Pinned is not exclusive: while the UI task waits for events, its worker runs
  other tasks.
* **The idle wait of this worker is the system's event wait** together with the wake signal of the scheduler: `MsgWaitForMultipleObjects` (Win32),
  `poll` on the display fd plus an eventfd/pipe (X11, Wayland), the run loop with a source of its own (macOS), the browser's event loop (web). The
  display backends already have such waits (the "wake" of the HAL).
* **Event handlers run as tasks of their own**, so an `await` in a handler stops only that handler and the window stays responsive.
* The UI task and its handlers form a **task group**: it runs only on the UI worker and switches between its members only at `await`, `Yield` and
  `Sleep` - not at the time slice points, so a handler is undisturbed between two awaits (the rule known from WPF and the browser). Tasks outside the
  group may take the worker at any safe point; they cannot see the UI objects.
* Other tasks do not touch the UI directly. A handler fetches results itself (`var data = await Load(...)`, then sets them). For code from outside
  (progress, a push from the server) a window has a **dispatcher**: it is the mailbox of its UI group, and a reference to a window may go to other tasks
  like an actor reference (`with window`). The language form:

  ```
  fire on window { window.status.Text = text }       // runs in the UI group, the caller goes on
  var name = await on window { return window.nameBox.Text }   // runs there and returns the result (the way back)
  ```

  The block is compiled like the body of a `fire`: what it takes from the caller is copied (`taking`, numbers and strings by default); inside the block
  `window` is the real object. `on` names *where* the code runs (a window, later any pinned group or an actor); `pinned` stays the word of the
  scheduler for "this task does not move". A library form `window.Dispatcher.Post(...)` is not possible as a plain lambda, because lambdas cannot go to
  another thread.
* The window thread of the windows package that presents the frames (GPU blit, DirectComposition) stays separate from drawing: a pinned task or a
  thread of its own, since presenting may block (vsync).
* **The main program is the UI task:** it always starts as a pinned task on the main thread, and `Run()` makes it the UI group - the most compatible
  way, nothing changes for existing programs.

### Step 5 in detail - pinned, the group, the UI loop

* **5a done - the main program is pinned, not alone:** it is no coroutine (its stack is the thread's, it never moves), but while it waits (blockUntil:
  `Sleep`, `process`, `await`, a section, the end of the program) its thread is a worker of the pool (`g_homeWorker`, `homeHelp`): it runs one task that
  waits for a worker, then looks again at what it waits for. A task that borrows the thread yields at its next safe point once an event came
  (`fire_homeWanted`: the count of the events `g_evTick` against what the main program had seen); one that enters a blocking native there
  (`gilRelease`) goes to a thread of its own for the wait (like `dedicated`) and back to the pool after it, so the main program never waits for it.
  Later fix (a `Sleep(300ms)` that never came back while a task looped over `TryReceive` and a compressing native): the thread takes a task only
  when it really waits for a worker - none is idle and the pool cannot grow (`homeHelp`); before, it took a fresh task the pool's new worker was about
  to take, and kept it. A task on it has `ATTN_HOME` in its mask (`taskHomeMask`, only it): every safe point - a loop's jump back, a function's
  entry - looks at the events, every 32nd at the clock too (`fire_homePoll`), and after every native (`fire_natEnd`) the clock; it gives the thread
  back at the main program's deadline, at the latest after `FIRE_HOME_LEND_MS` (10 ms, `g_homeUntil`). What remains: a single native call that
  runs long holds it until it returns. The green threads tried on a PC (ucontext) end their slice by the clock now, too (every 16th safe point, 10 ms).
  Found on the way: a task of `await [ ... ]` read its group after counting it down - the caller may have freed it by then (ThreadSanitizer, now that the
  main program finishes such waits sooner).
* **5b done - the wait of the UI loop is a wait of the main program:** the pacing of the frames (VSync of X11, Win32, Cocoa) and the wait for a
  window manager's cycle go through `fire_waitHelping` / `fire_frameWait` (`FIRE_RT_HELPING_WAIT`; the display backends are built without the runtime
  too): on the main program with tasks the thread runs tasks meanwhile, else the old sleep.
* **5b+ done - the waits of the main program serve its windows:** every wait of the main program (`Sleep`, `await`, a section, a reply, the end of the
  program; with and without threads) reads at each turn what the system has for the windows it pumps itself (`fire_setIdleHooks`, registered by the
  windows package when the first window opens on the main program's thread): the events go into the window's inbox for its next `Pump`/`Tick` (no fire
  code runs in the wait), but the window answers the system at once - it repaints after an Expose, it answers pings, Windows does not call it "not
  responding". The wait itself is the system's together with the scheduler's wake signal (`notifyEvent` & co. call `fire_idleWake`): `poll` on the X
  server's connection and a pipe (posix), `MsgWaitForMultipleObjects` with an event (Win32); elsewhere (Wayland, Cocoa, DOS) the runtime's own wait, and
  the pump at each of its turns. Not in a wait inside the display (the pacing of a frame: the next Tick pumps anyway), never a window of another thread
  (a token of the thread that opened it). The VM: the same through `fire_pkg_idle` of the C library at each turn of its waits (`VmGroup.WaitTurn`,
  `TaskHooks.IdlePump`; the C# window manager does it for its own windows). Test: while the program sleeps, its window is unmapped and mapped again
  under Xvfb - it shows its frame again at once (native and VM; before: black until the next Tick).
* **5c done - event handlers are members of the main program's group:** a callback of a window (`fire_winb_dispatch` -> `fire_groupCall`) is a task with
  the main program's role (its globals, the writer of the shared domain), pinned to its thread (a queue of its own that no other worker takes; never a
  time slice there, never `dedicated`, never handed off). It starts at once and runs until it ends or waits; then the window goes on, and the handler
  goes on at the next wait of the main program or at the next `Tick` (`fire_groupRun`, the switch point of the UI loop). Only one member runs at a time
  (one thread), so they share the main program's objects like one thread; the end of the program waits for them. A program that registers callbacks of
  windows uses the scheduler (posix, windows). A member that runs a loop of its own (a modal window) calls the callbacks of that loop itself. `Pump`
  is a switch point too, like `Tick`.
* **5c in the VM too:** a window's callback from the host (`RuntimeSession.CallLambda` -> `FireRuntime.RunCallback(asTask)`) is a task of the group
  of the VM's main program (`VmGroup`): a VM of its own that shares the main program's globals and owner broker (`MakeGroupMember`), pinned to the
  thread of the main program and without time slices. It runs until it ends or waits (`Sleep`, `await`, a section, a reply); then the window goes on,
  and it goes on at the switch points (`Tick`/`Pump` of the window bridge, the waits of the main program: `Sleep`, waiting for a reply, holds of
  the host, the end of the program). Not a member: a callback of a fire thread's VM or of a member itself (a nested loop calls it directly).
* **5d done - `fire on window { }` and `await on window { return ... }`:** a job of the main program (like `fire global`, OpCode.PostGlobal with bit 7:
  the first argument is the object itself, not a copy; bit 6: the result comes back) - it runs in the main program's group at its next safe point; from a
  thread the object must be one of the main program (its globals) or an actor, else ArgumentException. `await on` from a thread waits for the result
  (the way back of 4c: what the block made goes over, anything else is copied; an exception is thrown at the `await`); the main program itself runs the
  block at once. The block's parameters get the types of the arguments, so `await on` has the type of the block's result. `on` is the keyword of bound
  lambdas; there is no `on` for actors yet (an actor has its methods).
* Tests: a handler that sleeps while the loop goes on (native, headless and Wayland; VM: the window manager's `HandlerTasks`), `fire on` / `await on` (native == VM); ThreadSanitizer and
  AddressSanitizer clean.

## 6. Cancellation

**Cancellation tokens**, as in .NET. In C a token is a small object with an atomic flag, its parent and a list of waiters: `Sleep`, `await` and the
waits of `net` wake **at once** when it is cancelled, nobody polls the flag. In code `token.ThrowIfCancelled()` checks by hand; `CurrentToken` is the
token of the running task.

* **Every task has a token.** An awaited call gets a **new token linked to the caller's**: cancelling the caller cancels the child (and everything below
  it), cancelling the child's own token does not reach the caller. So a task can end its children without ending itself or its caller.
* **A source is born linked:** a `new CancellationSource()` made inside a task is implicitly a child of the task's token (`CurrentToken`). A task that makes
  its own source for its own tasks therefore stays reachable from above: cancelling the caller cancels the task, its source and everything started with
  `until source.Token` - also `fire` tasks. Cancelling the source reaches only what hangs below it. A source that must not follow its creator is made
  explicitly: `CancellationSource.Detached()` (e.g. for work that is meant to outlive the task).
* In C the tokens are the nodes of a tree with reference counts, apart from the fire objects: the end of a `CancellationSource` (its owner's scope) only
  lets go of its node; tokens handed to tasks keep it alive and keep the link to the parent. A node that is cancelled cancels its subtree at once.
* **`await` inherits** (the callee is a child the caller waits for). **`fire` does not inherit** - a fire and forget task lives on independently - but it can
  be cancelled like any task with `until`.
* **`until`** - a keyword like the other clauses (`taking`, `with`, `handover`) - gives a task its token: the token of the task is then linked to the
  given one (with `await` to the caller's token as well). A time value is a time limit (a token that is cancelled when the time runs out):

  ```
  var source = new CancellationSource()
  fire until source.Token { Watch() }                  // cancellable fire and forget
  fire Poll(url) until source.Token
  var data = await Download(url) until 5s              // time limit: TimeoutException
  var r = await [Load("a"), Load("b")] until source.Token, 10s
  await until source.Token { ... }
  source.Cancel()
  ```

* **`TimeoutException`** (a subclass of `CancelledException`) is what a time limit of `until` throws: the reason is visible, and one
  `catch (CancelledException e)` still catches both. The own time limits of the net package (`ReadTimeout`, `Accept(timeout)`) keep throwing
  `Net.TimeoutException` (a `Net.NetException`); a limit given with `until` around net calls throws `TimeoutException`.
* What a cancelled task sees: the next wait (`Sleep`, `await`, net) or `ThrowIfCancelled()` throws a `CancelledException`; it runs through `finally`
  and destructors as usual. An `await` of a cancelled task throws it at the caller. Code that never waits and never checks is not stopped (no hard abort).

### Step 6 in detail - cancellation

* **Done:** the prelude has `CancellationSource` (`Cancel()`, `CancelAfter(t)`, `Token`, `IsCancelled`, `CancellationSource.Detached()`),
  `CancellationToken` (`IsCancelled`, `ThrowIfCancelled()`, `CancellationToken.Current()` - the running task's) and `CancelledException` /
  `TimeoutException`. Both classes are `[NoCopy]` (a token goes to a task with `until`, never as a copy): they keep an int handle of a node of the
  runtime (natives `__cancel_*`; the VM: fire.Runtime.Cancellation, a table of handles; native: fire_rt.h, the node's address) and let go of it in
  their destructor. A node is cancelled itself, by its time limit or by one of its parents (it knows its parents, a check walks up); `Cancel` wakes
  every wait (notifyEventAll / the VM's wake), and each looks at its token again.
* **`until`** is a clause like `taking`: `await Call() until token, 5s`, `await [ ... ] until token` (an element of the brackets takes one limit of its
  own: `await [Load(a) until 2s, Load(b)]`), `await until token { ... }`, `fire until token { }`, `fire Poll(url) until token`. Each limit becomes
  `__Cancel.Limit(x)` (a token, a source or a time value as a handle); `await ... until` is UntilExpr: OpCode.CancelPush (a node that follows the
  caller's token and the limits - a frame of the task) around the call and OpCode.CancelPop after it. An exception that leaves the call skips the pop:
  the catch that takes it outside leaves the frame (VM: the number of handlers when the frame began; native: throwValueR, like `dedicated`). `fire ...
  until` sets bit 7: the node is the token of the next thread (a thread never follows its caller). The tasks of `await [ ... ]` follow the caller's
  token; a source made inside a task follows the task's token (`new CancellationSource()`), a detached one nobody.
* **What a cancelled task sees:** `Sleep` waits no longer than the time limit of its token and throws `CancelledException` (`TimeoutException` for a time
  limit) - at once when the token is cancelled while it sleeps; the waits of `await actor.M()` and `await on` stop waiting the same way (the reply is
  given up: who finishes last - the caller or the home - frees it). The net package waits with `Sleep` between its polls, so its waits end as well.
  `ThrowIfCancelled()` checks by hand. Code that never waits is not stopped. `process` does not look at the token yet.
* Tests (native == VM): time limit, done before the limit, `fire until` woken at once, `ThrowIfCancelled`, a catch inside the frame, `await [ ... ] until`,
  a source that follows its task, `CancelAfter`, `await actor.M() until`, `Detached`; ThreadSanitizer and AddressSanitizer clean (the given-up replies
  were a leak before the claim of who frees them).

### Completion (built, for the HTTP server)

A value that another task delivers - the counterpart of .NET's `TaskCompletionSource`, needed where an answer arrives later over another path (a JS call of
an FXML page whose result comes back over the WebSocket, an answer of a device): `new Completion()`, `Set(value)` / `Fail(exception)` (the first counts),
`IsDone`, `Wait(limit)` (follows the task's token, `TimeoutException` after the limit), `Share()` (a second Completion on the same value; `[NoCopy]` like
the sources). The value is copied in at `Set` (strings as copies for another thread) and copied out for every `Wait`. Prelude class over natives
(`__completion_*`): VM `fire.Runtime.Completions` (a node table like the cancellation's, the wait like `Sleep`), native `fire_rt.h` `fire_completion_*`
(a counted node, `blockUntil` with the token, `deepCopy` with `cross`). Test: natCase "Completion: ..." (VM == native).

### Step 7 in detail - the VM on the scheduler

* **Done (fire.Runtime/VmScheduler.cs, VM.Tasks.cs):** a fire thread of the VM is a task of a pool of system threads (as many as the machine has cores,
  more while some are blocked), not a system thread of its own. The CLR cannot switch stacks, but the VM keeps its frames on the heap: a wait of a task
  on its own level - not inside a callback, a getter or a section - leaves the VM's loop: `Suspend` swaps the running chunk for one that only halts
  (nothing is checked in the hot loop: the halt of that chunk is the way out) and notes what the task waits for; the worker takes the next task, and the
  task goes on - on any worker - when its condition holds or its time comes (a queue of times; the conditions are looked at again after a wake: a reply,
  a cancel, a section granted, a message, a signal). The next slice puts the chunk back and runs the resume of the wait, which looks at its condition again
  (a signal may wake it early) - so `Sleep` sleeps the rest of its time, a section waits until it is granted.
* Waits that leave the loop: `Sleep` (and its time limit and cancel of step 6), `await actor.M()` / `await on` (the reply), `sync global { }` (the
  section is asked for, the task waits until the main program grants it), `process` with an empty mailbox. Any other wait - inside a callback or a getter,
  a section asked for in the middle of an instruction (a write to a global), a native that waits - blocks its worker and counts as blocked: the pool starts
  another worker for the tasks that are ready.
* The main program stays on its own thread (pinned, like the native build); the debugger's thread hook (ThreadBodyInterceptor) keeps a system thread per
  fire thread, and FIRE_VM_THREADS=1 does so for every program.
* Found on the way: a task that waited again before its old entry of the waiting list was gone stood in it twice and ran on two workers at once - every
  wait has a number now, an entry of an earlier one is skipped.
* Measured: 2000 fire threads that sleep 50 ms and then write in a section: 1.3 s on 4 workers (1.5 s with 2000 system threads); actors with `process`
  in threads that start threads as fast as before. Tests (native == VM): 600 threads that sleep and write in sections, `process` in threads.

### Step 8 - captures only with a word, globals by `taking`, `on` runs on its target (next; decided by the user)

The rules that make a lambda the same kind of thing as a `fire` body - everything it holds is its own, or it runs where its target lives:

* **Captures only with `taking` / `handover`.** A local that a lambda uses without a word is copied like `taking` (lax: with the warning `TC023`,
  strict: an error) - no longer shared. This replaces "a lambda without words captures as before: the instance is shared" (section 3 above,
  docs/language/12-lambdas.md "Objects are copied as references", 15-threads-and-actors.md).
* **Globals are captured the same way, but only by `taking`:** `(taking counter)` copies the global into the lambda when it is made; `handover` of a
  global is a compile error (a global belongs to the program, it cannot move into a lambda).
* **`on` runs the lambda on its target, always:** `func () on obj => ...` called from anywhere runs on the home of `obj` (the main program's group for
  its objects and windows, the actor for an actor), like `await on obj { ... }`; the caller waits for the result and meanwhile yields/sleeps (its own
  queue, its group and its windows are served while it waits - no deadlock when the home waits for the caller). Called on the home itself: directly.
* Tests: VM == native for each rule (implicit copy with TC023 lax/strict, `taking` of a global, `handover` of a global as an error, an `on` lambda called
  from a thread and from an actor runs on the main program / the actor, the result and an exception come back, the caller's group goes on meanwhile).

**Decided (the user):**

1. **Every implicit copy is said** - a number too: `TC023` (lax a warning, strict an error) for each variable that a lambda or a `fire` body uses
   without a word. The point is no longer the memory: the user must know that he may be working with a copy without knowing it.
2. **Globals are copied implicitly too** (in a lambda: a global without a word is a copy like a local). **Copies can be changed:** a captured copy
   (of a local or a global) is a variable of the lambda - assigning to it is allowed (today an error) and changes only the copy. That is why the
   warning matters.
3. **Any object can be the target of `on`.** Its home is the thread that owns it (the main program, a fire thread, an actor). A call of the lambda
   from elsewhere is asynchronous on that thread; the caller waits and yields meanwhile. Inside, calls on the target (`this`) run normally - the body
   runs where the object lives. (A fire thread then serves such calls at its safe points and waits, like an actor its mailbox.)
4. **Lambdas may go to other threads** (an argument of `fire`, a field of what a thread takes): the lambda goes with its captures (copied or moved
   like the rest of what the thread gets); a bound lambda keeps its target, and its calls go to the target's home.
5. **What `handover` moves into a lambda belongs to the lambda's scope** and its thread (or the thread of its `on` target): it dies when that scope
   ends, and can be passed on with `take` before.

6. **A `take` into an implicit copy is said too:** when a `take` goes to a variable that was captured implicitly (with `TC023`) - assigned to it
   (`copy = take node`) or handed to it as the owner (`copy.Add(take node)`) - the type checker warns once more (a code of its own: ownership given
   to an implicit copy - it dies with the copy, not with the variable of the code around it).

7. **The captures belong to the scope that the lambda makes, not to the scope that declares it** (the user): a copy (`taking`, implicit) and what
   `handover` moves in are owned by the lambda's own scope and live and die with it.

**Found on the way:** natively a `taking` copy in a lambda dies after the first call (`var t = () => (taking b).v; t(); t()` - the second call throws
`DestroyedException`; the VM keeps it): the copy is owned by the temporaries of the statement that makes the lambda. Fixed by rule 7.

8. **The lambda's store, one copy per call** (the user): when the lambda is made, its captures go into a store that belongs to the lambda - the
   `taking`/implicit copies copied in once, the `handover` instances moved in. Each call gets a fresh copy of each `taking`/implicit capture (it
   belongs to the call's scope and dies with the call: a change does not last, every call starts the same) and the same `handover` instance from
   the store (lent: a change lasts; `take` passes it on, then the store has none). A copy that the body only reads (field reads, comparisons,
   passing it as a value to print/conversion) is lent from the store instead of copied - the same behaviour without the cost; `TC023` still says
   every implicit copy (also so the user knows when a big list is copied).
9. **Lambdas are part of the owner structure** (the user), like objects: a new lambda belongs to the scope that makes it and dies with it (its
   store with it, `destruct()` included); assigned fresh to a field or handed to a method that keeps it, the holder claims it (like `obj.f = new X()`);
   `take` passes it on; a `return` takes it with its store; a call of a dead lambda is a `DestroyedException`.

Order of the work: (a) lambdas in the owner structure, VM and native; (b) the store, the copy per call, the lent `handover` and the read-only
lending; (c) the compiler part (implicit copies, TC023/TC024, globals); (d) the preludes (Linq, `Library.Get`), tests and docs; (e) `on` on the
owner's thread, lambdas to other threads.

10. **Globals stay accessible** (the user, replaces rule 2 for globals): a global without a word is not captured - a lambda (and a thread) reads the
    original; a write and a method call from another thread run as a task on the global's own thread (the main program). `(taking g)` gives a copy;
    `handover g` is a compile error.

**Rule 10, the plan** (the last part of step 8): today a fire thread reads the globals of the main program directly (natively under the read
lock of the globals' domain, in the VM through the broker), and a change waits until the main program lets the thread in - the thread then runs the
write, or a method of a global object, itself with exclusive access (a section). With rule 10 the body runs where the global lives, like the calls
of a bound lambda in (e):

* **Reads stay direct**: a global variable, a field of an object of the globals' domain - the original, as today.
* **A write** to a global variable or to a field of an object of the globals' domain, from a fire thread (outside `sync global`): a job of the main
  program; the thread waits (and serves its own calls meanwhile) until it ran. An object that is written there needs a word, as for a channel:
  `g = copy x` or `g = handover x`; a fresh value (`new X()`, a call's result) means `handover` without one (the user): it moves.
* **A method call** on an object of the globals' domain from a fire thread: runs in the main program (like a lambda bound to it); its arguments
  follow the same rule (values as they are, an object with `copy` or `handover`, a fresh one moves); the result comes back as a copy (what the
  method made: moved). An exception that the method does not catch is thrown at the call in the thread.
* **`sync global { ... }`** stays the way to make several reads and writes one atomic step (a section, as today).
* **When** the main program runs these jobs is `#globaljobs`, as for `fire global` (safe points, `Sleep`, `sync globals`); the queue is the same.
* What changes for programs: a method of a global object that sleeps or waits now does it in the main program (the main program waits, not the
  thread) - the test "Sleep in a method of a global object gives the section free" turns into "... runs in the main program". The VM and the
  native runtime the same; tests for the write, the method call (result, exception), the word for objects, a write while the main program waits.

**Rule 10, done** (VM and natively the same): the word for an object is `take` (`g = take x`, `store.Put(take x)`) - `handover x` is the capture
syntax of a fire body. A write (global variable, static field, field or element of an object or array of the globals' domain) moves a fresh, copied
(`copy x`) or taken object into the main program like `handover` (every reference from before is dead) and into the globals' domain; another object of
the thread is the ArgumentException and nothing is stored. Values, objects of the main program (also lambdas and buffers it owns), actors and
destroyed objects go as they are. A write itself still runs in the thread inside a section (only the ownership moves) - a method call is the job of
the main program: VM `CallGlobalsMethodAtHome` (GlobalsBroker.PostMethodJob, `RunGlobalsMethodJob`), natively the dispatcher calls `globalsCall` (a
`JobReq` with the method's `msg_` function; what moved travels in the job's list as the argument list of the call, `MYARGS`), the result and an
exception come back like `await on`. Inside `sync global { ... }` the method runs in the thread (the section holds the main program); the word is
needed there too. Natively the generated code marks a take or claim for a global (`noteGlobalTake`, `noteGlobalClaim`, `noteHolderClaim`, takeToHolder
on a shared holder) and the store moves it (`toMainGlobals`, `toMainHolder`); a call in a thread program sets `g_argIn` (the argument list, or NULL)
so that the dispatcher sees what travels. Tests: "Threads: Regel 10 - ..." (two cases), the handover case now uses `back = take c.other`.
Since: a method that only reads (`FunctionProto.ReadsOnly`) runs in the thread, not as a job; and while the main program is in a native of a package
that gets nothing of the shared domain, threads take their sections themselves and a method call runs in the thread in a section (docs/spec/
THREADING_DESIGN.md section 7) - found with a scene3d program whose loader thread stood still while `cam.Render()` ran. Test: "Threads und Natives: ...".

**Status:** (a)-(d) are done in the VM and natively. Natively a lambda stays counted (the memory, also for natives that keep a callback) and carries an
owner header and a store (`Lam.o`, `Lam.store`, okind `O_Lambda`): destroyed with its owner, freed with its last count; the generated lambda body gets
`lamCaptureCopy` (a copy in its function scope) or `lamCaptureLent` per capture. (e), first part: lambdas go to threads - `taking` copies one with its store
(its captures copied for the thread), `handover` moves it with its store, a lambda in a field or an element of what a thread gets is copied/moved with
it; a lambda bound with `on` keeps its target and records its home (`LambdaValue.Home`, natively `Lam.home`): called in a fire thread with an object of
the main program as its target, the call is a job of the main program like `await on` (arguments copied, the thread waits and yields, the result or
the exception comes back). Second part: a target in a fire thread - the call goes to that thread (VM: HomeInbox, natively the calls of its ThreadRec), which runs it at the
jump back of a loop and while it waits (a reply, `Sleep`); once the thread has ended the call is an ArgumentException. A target that is an actor: a
message that its home runs at `process`. Natively, with the GIL (debug builds), a call for a fire thread runs where it is called (one thread runs at a
time). Found on the way: the values a native fire thread got (`taking` copies, strings) kept a count at its end - released now. `is of lambda` is new (the collections of the prelude take lambdas like
objects - `List.Add(() => ...)` keeps them). (e) and rule 10 are done (see above).
Found on the way: `List<int[]>.Add([1, 2])` - an array handed to a collection died with the statement (the prelude took only objects). Decided (the
user): `x is from local` (x has an owner, and it is a scope of the running call) and `x is from global` instead of a type test for arrays; `Take...`
on a value type stays an error, and the conditional access decides instead: `a?.b` (only when a is not undefined) and `a??.b` (also only when a has
the member - checked at run time only where the type checker cannot prove it; a type that proves it absent, also in its derived classes, is TC025). The
collections take with `try x??.TakeTo(this)` whatever belongs to the call (objects, arrays, buffers, lambdas) and skip a number; `Owns.Values` still
takes an object or a lambda of someone else as before, an array only when it belongs to the call.

### Step 9 - records, `with`, channels (decided by the user)

The threads share nothing that can change - and get ways to pass what does not change, or what moves, without a lock:

* **Records** (`record Order { string id; int qty }`): written only in the constructor (or by a start value), unchangeable after it - a write is a
  compile error where the type is known, through `any` the class decides at run time (natively a kind of value of its own, `K_Record`: no flag in
  the object). Fields hold only what does not change either: numbers, texts, enums, records, lambdas without captures. `==` compares the content
  (a record can be a key). Methods and properties only read.
* **Records have an owner** like objects, and a count like strings and lambdas: the owner decides the lifetime (when it ends the record is dead -
  every reference to it, in any thread, gets the DestroyedException), the count only keeps the memory while somebody can still read it (a read on
  another thread while the owner ends is safe). Since nobody can write, a transfer does not kill the other references (unlike `handover`): the
  sender may go on reading as long as the record lives.
* **`with`**: `copy r with { .x = 1, .y = 2 }` - a copy with the named fields changed; for records also `r with { ... }`. For objects as a
  convenience too (`copy obj with { ... }`, `flat obj with { ... }`): the copy, then the assignments in their order with the rules of an ordinary
  assignment (setters, visibility, `take`). The constructor does not run (as in C#). (`copy x` / `flat x` work as expressions already.)
* **`Channel<T>`**: a bounded queue between threads - `Send`, `Receive`, `TryReceive`, `Close`, `foreach`; sending waits when it is full,
  receiving when it is empty (waiting serves, no lock). `Channel.Pair<A, B>()` for both directions. Later `Net.Channel<T>`: the same over a
  socket, the values as JSON.
  - A record **with ownership** (`Send(take r)`): like a parcel - while it travels it belongs to the channel, after `Receive` to the receiver; when
    the receiver ends, the record is dead (the sender's references get the DestroyedException). Undelivered (the channel is closed, the other side
    has ended): destroyed - had the receiver taken it, it would be gone now too. `try channel.Send(take r)`: False when the channel is closed or
    the other side has ended - then nothing moved.
  - A record **without ownership** (`Send(r)`): lent - the sender stays the owner, the receiver has a reference; it dies with the sender.
  - An object needs a word (the user): `Send(copy obj)` or `Send(handover obj)` - without one it is a compile error (lax and strict alike: the
    definition must be clear). A fresh value (`Send(new Job(...))`) needs none: it moves.
* **Status records** (VM and natively the same, tests "Records: ..." and the type tests): `record Name { ... }` (`record` is a word only in front of a
  class head); written only while it is constructed - its constructor (with what it calls), field initializers, a copy, `Json.Deserialize`,
  `Reflect.New`; TC026 for a write outside where the type is known (lax too), else the AccessDeniedException at run time (also `Reflect.Set`); TC027 for
  a field that can change, a field `any` checked at the end of the outermost constructor (the ArgumentException); a record derives only from a record;
  `==` and the hash of a key by content. Natively no own kind of value: the class descriptor carries the record (`recEq`, `recHash`, `recCheck`,
  generated per record class), the writes go through the field helpers (no direct store), which ask the chain of the records being constructed
  (`g_recInit`, set around the constructor call of `new`) - an object needs no flag. Open with the channels: the count that keeps the memory of a
  record that another thread reads, and the transfer that does not kill the other references.
* **Status `with`** (VM and natively): `r with { .x = 1 }` for records, `copy/flat obj with { ... }` for objects - the copy, then the assignments with
  the rules of an ordinary one (setters, `take`, claims), OpCode.InitNext lets each store write the copy (also a record's field), OpCode.RecordCheck
  checks a record at the end; without a word on a class TC028 / the ArgumentException.
* **Status channels** (VM and natively, tests "Channel<T>: ..." and "Threads: fire on x ... with"): `Channel<T>` in the prelude ([NoCopy], a counted
  node: fire.Runtime.Channels / fire_rt.h fire_chan_*), `Send` (waits while full, False when closed - instead of `try Send`), `Receive(limit)`,
  `TryReceive`, `Close`, `IsClosed`, `Count`, `foreach`. A thread gets it with `fire with ch` (also several: `fire with a, ch`, and `fire on x taking y
  with a, ch` for a job of the main program) - an end of its own on the same queue; the channel closes when the one that made it ends. Objects,
  arrays and records go only fresh, copied or taken (the parcel: it belongs to the channel, then to the receiver, and dies with it; undelivered it
  dies with the channel; a record keeps its identity); TC029 / the ArgumentException without a word. Done: `Channel.Pair<A, B>()` - a ChannelEnd<A, B>
  that sends A and receives B, `.Other()` the end that sends B and receives A. Done: a record without a word is lent (`Send(r)`, tests "Channel<T>: ein
  Record ohne Wort wird geliehen ..." and "... unter Last"): the sender stays the owner, receivers read it; only the owner moves it (`take` elsewhere:
  AccessDeniedException); when the owner destroys it, the next use anywhere is the DestroyedException - strictly: a read under way ends, the next one
  fails. Natively (the user: "möglichst streng") the lent records are in a table (g_lentOwner: record -> the owner's strand) and a destroyed one
  becomes a grave: dead at once (its generation), its memory goes when every strand that reads lent records (it joined on its first receive) has
  passed a safe point or waits - epochs announced at gilYield and around the waits (lentAnnounce/lentQuiet); its strings are counted atomically from
  the lending on. With the GIL nothing waits. ownedOf hides a lent record from every strand but its owner (nothing moves it, even while it has no owner
  for a moment); a move by the owner retires the readers' references. Done: `Net.Channel<T>` (package net.channel, docs/networking/net-channel.md; the
  user: "identisch zum normalen Channel") - the same over TCP, one JSON line per message (`v` moved, `l <id>` lent, `g <id>` the lending ended, `c`
  closed): objects only fresh/copied/taken (they belong to the other side alone), a record without a word is lent - the reader thread of the other
  side owns its copy and lends it into the queue; `__chan_watch` (VM: ObjectInstance.LentEnd, natively g_lentWatch) puts the `g` line into the queue
  of what is to be sent when the record dies or its owner moves it, so its end arrives in the order of the connection.
* **No shared objects** (the user): with records and channels everything is covered - an object stays where it lives; other threads reach it only
  through calls of lambdas bound to it, jobs, `await on` and actors.

## Steps

1. Remove the GIL from the C runtime: lock for the globals, biased counting, slot table, maps, a lock per package. Thread tests on several cores,
   ThreadSanitizer.
2. State per task instead of `thread_local` (`FIRE_TLS_STRUCT` everywhere).
3. Scheduler: coroutines, workers with work stealing, timer heap, `Yield`/`Sleep`, a pool that grows and shrinks, blocking natives.
4. `await` in the language (lending, result, exceptions, several calls at once) and the way back of actors.
5. Pinned tasks, task groups and the UI loop on the scheduler (event waits of the display backends).
6. Cancellation tokens and `until`.
7. The VM on the scheduler.
8. Captures only with a word, globals by `taking`, `on` runs on its target (see "Step 8" above) - done, rule 10 included.
9. Records, `with`, `Channel<T>` (see "Step 9" above).

## Open

Step 9: records, `with`, `Channel<T>`, `Channel.Pair`, lent records over a channel and `Net.Channel<T>` are done (see "Step 9" above).
The end of the program (the user: "Stillstand + Zeitlimit", 60 s without a directive): when every fire thread that is left waits in a channel or for a
socket, the channels the main program made close (VM: ChannelHandles.CloseMainMade from FireRuntime.WaitForAllFireThreads, natively chanCloseMainMade
from mainFinish); `#endwait value` (default 60 s, `undefined`: none) ends the threads that are still there like `terminate`. A thread that waits in
`process` for a message counts as standing still too (the user: "ein Warten in process zählt wie ein Warten in einem Kanal"): when, after the channels
closed, everything stands still again (at least 100 ms later - the woken threads may still send messages) and no thread waits for a socket (g_fdWaiters
/ FireRuntime._socketWaiting: the network can still bring work), its wait ends the thread like `leave` (found
with the pages of http.pages: a circuit ended before the directory sent it its Stop - natively a read of the freed actor, now also guarded in the
dispatcher) (VM: FireRuntime.Standstill, WaitInProcess / SuspendForProcess; native: g_standstill, fire_actorReadyOrStill in processMsg).
In the VM a standstill also needs no pending request of the main program (a thread that starts a thread asks it to - until then the new one is not
counted). Found with it: the elements of `await [ ... ]` copied the caller's locals in a thread (a lambda's capture without a word) instead of lending
them - an actor as an argument was an ArgumentException in the VM, a Completion a copy that nobody set (natively the awaited calls then waited forever);
they are lent now (LambdaExpr.LendCaptures), natively awaitRun runs them side by side only when no two reach the same object. `IChannelEnd<A, B>` (prelude):
the ends of Channel.Pair; `IChannel<T>` (an IChannelEnd<T, T>): Channel<T> and Net.Channel<T>.
