# Benchmarks: fire against other languages

Nine micro-benchmarks (the programs of `tests/bench`), written the same way in C, Rust, Java, C#, JavaScript, Python, Ruby, PHP and fire (VM and native).
Sources, method and limits: [tests/bench/compare/README.md](../tests/bench/compare/README.md); re-run with `tests/bench/compare/run.sh`.

**These numbers were measured under load.** Two other agents ran builds on the same machine during the whole measurement (load average 2.8 before, 3.0 after,
on 4 vCPUs). Every cell is the **minimum of 5 runs** (3 for Python, Ruby, PHP and the fire VM) of the **CPU time** (user+sys, all threads) - the
wall clock is not used for the first table. One run, one machine: read the factors as orders of magnitude, a difference of 10-20 % between two neighbours is noise.

| | |
| --- | --- |
| Date | 2026-12-12, fire at `9d28821d` (branch `clippy`), dist built with `native/forge/package-dist.sh` |
| Machine | Intel Xeon @ 2.10 GHz, 4 vCPU (virtual machine), 16 GB, Linux 6.18 |
| Toolchains | gcc 13.3 `-O2`, rustc 1.97 `-O`, OpenJDK 21.0.13, .NET 10.0.15 (Release), Node 22.23, Python 3.13.18, Ruby 3.3.6, PHP 8.3.6 (no JIT) |
| fire | VM: `forge bytecode -m RELEASE` + `fire x.fbc`; native: `forge build --engine native -m RELEASE` (gcc 13 `-O2` by forge) |
| Sizes | `tests/bench/compare/sizes.conf`: C needs 0.1-0.35 s per benchmark (fib(40), 2e8 loop iterations, 4e7 float steps, 2000 x 1e5 array elements, 80 x 1e6 list adds, 3e7 objects, 1e8 method calls, 1e8 lambda calls, 2e7 string steps + 20000 concatenations) |
| Checksums | all 90 programs printed the checksum of C (no `WRONG`) |

The tables under Results and the section behind them are the state of 12 December 2026. The newest numbers of all nine programs stand in
[Run times after Teil 10 and the typing rules](#run-times-after-teil-10-and-the-typing-rules-26-dec-2026); those of the VM in
[Teil 11](#teil-11-26-dec-2026-the-vm) and [Teil 12](#teil-12-26-dec-2026-blocks-that-own-nothing-in-the-vm).

## Results

### Total CPU time (user+sys) incl. start-up, ms, minimum of the runs (factor relative to C)

| Benchmark | c | rs | java | cs | node | py | rb | php | fire-vm | fire-native |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| fib | 188 (1.0×) | 266 (1.4×) | 497 (2.6×) | 494 (2.6×) | 1225 (6.5×) | 12212 (65.0×) | 9774 (52.0×) | 4997 (26.6×) | 29120 (154.9×) | 725 (3.9×) |
| loop | 176 (1.0×) | 227 (1.3×) | 300 (1.7×) | 234 (1.3×) | 367 (2.1×) | 9481 (53.9×) | 6795 (38.6×) | 1736 (9.9×) | 13144 (74.7×) | 197 (1.1×) |
| float | 223 (1.0×) | 243 (1.1×) | 373 (1.7×) | 328 (1.5×) | 285 (1.3×) | 2356 (10.6×) | 2260 (10.1×) | 621 (2.8×) | 2654 (11.9×) | 316 (1.4×) |
| array | 112 (1.0×) | 64 (0.6×) | 249 (2.2×) | 230 (2.1×) | 384 (3.4×) | 17424 (155.6×) | 15295 (136.6×) | 4060 (36.2×) | 25833 (230.7×) | 4859 (43.4×) |
| list | 96 (1.0×) | 143 (1.5×) | 9812 (102.2×) | 1128 (11.8×) | 2490 (25.9×) | 5662 (59.0×) | 7067 (73.6×) | 2557 (26.6×) | 80044 (833.8×) | 9901 (103.1×) |
| alloc | 271 (1.0×) | 350 (1.3×) | 107 (0.4×) | 318 (1.2×) | 75 (0.3×) | 4513 (16.7×) | 5527 (20.4×) | 1768 (6.5×) | 13310 (49.1×) | 902 (3.3×) |
| method | 209 (1.0×) | 204 (1.0×) | 320 (1.5×) | 276 (1.3×) | 200 (1.0×) | 4890 (23.4×) | 4816 (23.0×) | 2555 (12.2×) | 24012 (114.9×) | 272 (1.3×) |
| lambda | 130 (1.0×) | 142 (1.1×) | 125 (1.0×) | 83 (0.6×) | 98 (0.8×) | 4352 (33.5×) | 5899 (45.4×) | 3171 (24.4×) | 13010 (100.1×) | 2630 (20.2×) |
| string | 351 (1.0×) | 372 (1.1×) | 397 (1.1×) | 530 (1.5×) | 59 (0.2×) | 2008 (5.7×) | 3766 (10.7×) | 1005 (2.9×) | 6315 (18.0×) | 1361 (3.9×) |

### Core loop, measured inside the program (wall clock), ms (factor relative to C)

| Benchmark | c | rs | java | cs | node | py | rb | php | fire-vm | fire-native |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| fib | 186 (1.0×) | 264 (1.4×) | 408 (2.2×) | 457 (2.5×) | 1187 (6.4×) | 12470 (67.0×) | 9793 (52.6×) | 4981 (26.7×) | 29335 (157.5×) | 720 (3.9×) |
| loop | 174 (1.0×) | 226 (1.3×) | 210 (1.2×) | 215 (1.2×) | 345 (2.0×) | 10350 (59.5×) | 6769 (38.9×) | 1725 (9.9×) | 13918 (80.0×) | 192 (1.1×) |
| float | 225 (1.0×) | 242 (1.1×) | 279 (1.2×) | 298 (1.3×) | 255 (1.1×) | 2687 (11.9×) | 2202 (9.8×) | 660 (2.9×) | 2676 (11.9×) | 311 (1.4×) |
| array | 109 (1.0×) | 61 (0.6×) | 139 (1.3×) | 199 (1.8×) | 349 (3.2×) | 21555 (197.9×) | 15264 (140.1×) | 4177 (38.3×) | 26117 (239.8×) | 4886 (44.9×) |
| list | 96 (1.0×) | 139 (1.4×) | 4456 (46.4×) | 1094 (11.4×) | 2426 (25.2×) | 5899 (61.4×) | 7077 (73.7×) | 2522 (26.2×) | 82255 (856.1×) | 9965 (103.7×) |
| alloc | 278 (1.0×) | 346 (1.2×) | 27 (0.1×) | 292 (1.0×) | 51 (0.2×) | 4513 (16.2×) | 5529 (19.9×) | 1761 (6.3×) | 13875 (49.9×) | 901 (3.2×) |
| method | 208 (1.0×) | 200 (1.0×) | 236 (1.1×) | 242 (1.2×) | 195 (0.9×) | 4949 (23.8×) | 4752 (22.8×) | 2538 (12.2×) | 24118 (115.9×) | 271 (1.3×) |
| lambda | 128 (1.0×) | 137 (1.1×) | 47 (0.4×) | 41 (0.3×) | 70 (0.5×) | 4352 (34.0×) | 5808 (45.4×) | 3187 (24.9×) | 13178 (103.1×) | 2632 (20.6×) |
| string | 355 (1.0×) | 372 (1.0×) | 266 (0.7×) | 478 (1.3×) | 29 (0.1×) | 1998 (5.6×) | 3708 (10.5×) | 976 (2.8×) | 6350 (17.9×) | 1358 (3.8×) |

### Start-up: empty program (print 0), CPU ms

| c | rs | java | cs | node | py | rb | php | fire-vm | fire-native |
|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 3 | 3 | 63 | 32 | 34 | 17 | 63 | 36 | 7 | 4 |

Reading: `fire-vm` = the fire VM, `fire-native` = `--engine native`. A factor below 1 (e.g. `alloc` in Java/Node) means the JIT removed work that C does (escape analysis
makes the allocation disappear; see the limits in the README), not that allocation is faster there. The second table is the wall clock inside the program
around the work: it needs no start-up, but under load it can be larger than the CPU time (Python `array`: 21.6 s wall against 17.4 s CPU), so the first
table is the one to trust; the start-up table gives the fixed cost per language (JVM 63 ms, Ruby 63 ms, Node 34 ms; fire VM 7 ms, fire native 4 ms).

## What the numbers say about fire

**fire native** (`fire-native`, total CPU):

* *Where types are known, it is near C:* `loop` 1.1x, `float` 1.4x, `method` 1.3x (a class with `int` fields and a call per iteration). That is on par with Rust/Java/C#
  and (on `loop`) faster than Node; 7-50x faster than Python/Ruby on these three.
* *Where they are not, it is slow:* `array` 43x, `list` 103x, `lambda` 20x, and 3-4x for `fib`, `alloc`, `string`. On `array` and `list` native fire is behind PHP (1.2x and 3.9x slower),
  on `array` still 3.6x faster than CPython. Summary: native fire is competitive with the mainstream JIT languages on typed scalar loops and the field/method path, and clearly
  behind on arrays, the prelude `List`, lambdas and allocation.
* *Start-up is the best of all* (4 ms, like C).

**fire VM**: 11x (`float`) to 834x (`list`) behind C, slower than CPython in every benchmark (1.1x `float`, 1.4x `loop`, 1.5x `array`, 2.4x `fib`, 3x `alloc`/`lambda`/`string`,
4.9x `method`, 14x `list`), also slower than Ruby in every one, and PHP (no JIT) is 4-31x faster than the fire VM. Its start-up is the smallest of the interpreters (7 ms).

### After the first runtime fixes (13 Dec 2026): before / after, measured under load

The causes below were profiled with `valgrind --tool=callgrind` (instructions, `-O2`, the benchmarks at 1/100 of their size) and the generated C was read. Findings and the first fixes
(commit "Native runtime: generic array access and ownership helpers without calls for plain values"). **Measured under load** (load average 2.7-3.9 on 4 vCPUs, two other agents building):
CPU time, minimum of 5 runs, `fire-native` only, the *before* and the *after* built and run one after the other in the same session (before = the runtime of `f85557d5` with its generator, after = the
commit; `c` is measured too and did not move: 124/106/143/186/267/378 ms). Differences of 5-10 % between two cells are noise on this machine (a second pass of `loop`, `float`,
`method`, `alloc` gave 168-201 / 285-304 / 240-264 / 753-790 ms before and 173-185 / 291-292 / 241-257 / 797-861 ms after).

| Benchmark | C | fire-native before | fire-native after | instructions per element/call before -> after (callgrind) |
|---|---:|---:|---:|---|
| array | 124 | 4211 (34x) | **1834 (15x)** | 297 -> 157 per `a[i] = ...` + `total + a[i]` |
| list | 106 | 9099 (86x) | 7913 (75x) | 1240 -> 982 per `Add` + `foreach` step |
| lambda | 143 | 2458 (17x) | 2018 (14x) | 309 -> 276 per call of `add(acc, i)` |
| fib | 186 | 581 (3.1x) | 549 (3.0x) | unchanged (13.5 M for fib(27)) |
| alloc | 267 | 775 (2.9x) | 860 (3.2x) | not changed on purpose; +3 % in the minimum of 6 runs (0.776 -> 0.801 s), within the noise |
| string, method, loop, float | | 1054, 241, 173, 279 | 1067, 261, 198, 303 | within the noise (see above) |

(The factors against C differ a little from the first table: another load, another day.) Debug builds are not slower (array at 1/5 size, `-m DEBUG`: 0.47 -> 0.41 s, same output).

**What the profile shows** (the numbers of the *before*, in instructions of one iteration):

* **`array`** (`var a = new int[n]` at the top level): `a` is an *open* array - an untyped array of `Value`s that only remembers it was made as `int[]` (`arrMarkOpen`), so the element type is not a static
  fact (`a[i] = "x"` is allowed and works); `total` is untyped for the same reason (`total + a[i]`). The generated code is therefore generic - but it called `arraySet`/`arrayGet`, `retain`/`release`,
  `claimToList`, `hoistFrom` x2 and `adopt` out of line for every element, each of them to find out that an `int` needs nothing: 25-70 instructions each; removing the calls took 140 of the 297. Now the test
  ("a string or a lambda?", "an object, array, buffer or lambda?") and the common case of the array access (alive array, `int` index in range) sit at the call site and the function is called only
  for the rest, which is the same code as before. What is left (157): `ov__x002B` (the class switch of `+`, because `DateTime`/`TimeSpan` of the prelude overload it; 35), the handle check of the
  array (`leafAlive`), the scope bookkeeping of the loop body (`poolMark`, three `leave`), the store into the global with its retain/release.
  Taking the array element type from the initializer would need the proof that nothing else is ever stored into `a` (no alias, no `any` parameter, no generic call receives it) - see the proposals.
* **`list`**: 1240 instructions per element of `Add` + `foreach`: `Add` (the prelude's generic one, `new List<any>()` is a list of `any`, so not the `Add<int>` specialisation) 410 (type-argument
  test `fitsTArgLive`, `value is of float/int/bool`, three scopes, a stack-trace frame, `retain`/`release` of the parameter, `aset_g` into `items`), the `foreach` step about 500 (`MoveNext`
  and `GetCurrent` through the dispatchers, `GetCurrent` reads `this.list[this.index]` through `any`: `aget_g` -> `call_GetIndex_1` -> `List.operator[]`), the rest is the loop of `main` (`adopt`,
  `claimToList`, `hoistFrom` x6 for `total + v`). The new helpers took about 20 % of this. A fast path for `List` needs changes in the prelude or in the semantics of `foreach` (see the proposals).
* **`lambda`**: 309 instructions per call, spread thin: the call (`holdTemp`, argument array, `callLamU`: destroyed-lambda and `on` checks, `f10_t` thunk), the body (a scope pair, the stack-trace frame
  `FIRE_TF_ENTER/LEAVE`, `retain`/`release` of both parameters, `transferTree` of the result, `ov__x002B` again), and `leaveSlow` (34), which runs on every call because `holdTemp` put the lambda into the
  temporary pool and the pool is released at the end of the statement. No single cause is above 12 %.
* **`fib`**: the generated function is already typed and frameless (`FireInt f10_c(FireInt)`, no scope, no stack-trace frame); what is left against C (3.0x) are the stack guard at the entry and the
  `FIRE_UW` test of `g_unwind.active` after each of the two recursive calls: with the two tests cut out by hand `fib(38)` took 93 instead of 192 ms (under load, same session). They cannot just be dropped:
  the stack guard throws the catchable `StackOverflowException` through exactly these calls, and a caller that does not look would go on calling (a double recursion would not end).

### Teil 2 (13 Dec 2026): types from the initialiser, globals of `<main>` in C variables, `List` enumerator, calls of global lambdas

Commits "Native Performance Teil 2, Punkt 1/2/3" and the peephole commit after them. **Measured under load** (loadavg 5-11 on 4 vCPUs, other agents building and testing): CPU time
(user+sys) of `fire-native`, minimum of 5 runs, the *before* (`b759c5f9`, the runtime and generator of the branch point) and the *after* built and run one after the other in the same session
(`tests/bench/compare/src/fire/<b>.fire` with the sizes of `sizes.conf`, `forge build --engine native -m RELEASE`); the instructions are `valgrind --tool=callgrind` of the same build at 1/100 to
1/1000 of the size (deterministic: use them, not the times). `tests/bench/compare/results/` is not touched.

| Benchmark | CPU ms before | CPU ms after | load | instructions before -> after (callgrind) |
|---|---:|---:|---|---|
| array (`var a = new int[n]`, `var total`) | 2249 | **812** (2.8x faster; the control with typed locals in a static method: 0.92 s) | 11.2 | 162 -> 59 per element (write + read) |
| list (`new List<any>()`, `Add` + `foreach`, 1 M x 80) | 8617 | 9030 (fast enumerator) / 8861 (`-D listgeneric`) | 7-8 | 981 -> 862 per element (fast) / 984 (generic: the old path) |
| lambda (`add(acc, i)`, untyped `func (a, b)`) | 2179 | 2493 | 11.3 | 277 -> 228 per call |
| method (`c.Inc()`) | 263 | 223 | 10.5 | 18 -> 13 per call |
| fib (38) | 572 | 606 | 10.8 | unchanged (13.5 M for `fib(27)`) |

* **array**: the `var a = new int[n]` of the benchmark is now a typed array (SPEC 3.1, 8.4.2), and the globals that only `<main>` uses (`a`, `n`, `total`, the loop counters) are variables of
  the generated `fire_main` (`BG1..BG5`: `FireInt` registers, the array with its pointer, length and data cached like a local's) instead of the program's `Value` globals. Typing alone did not help
  (a typed top-level `int a[]` took the same 2.2 s: the globals were the cost); promotion without typing does not help either (the array stays open, every access generic).
* **list**: 12 % fewer instructions for `List<any>` (`new List<any>()`: the enumerator reads the array of the list itself instead of calling `this.list[this.index]` through `any`; typed `List<int>`: 443 -> 372 M
  for 100000 x 8) - but the time does not move: with 1 M elements per round the 80 rounds are bound by allocating and copying the arrays (`Grow`) and the cache, not by the instructions. `-D listgeneric`
  selects the old enumerator (prelude `#if`): the same numbers as before. (The fast enumerator is for an object whose class is exactly `List`; a class derived from it - it may override `operator[]` - is enumerated through `operator[]` as `list[i]` is: `__EnvCall(14, ...)`, tests/cases/native/5352.) The number path for `Add` that was asked for brought nothing: the 210 instructions of `Add` sit in the *head* of the
  generic function (frame, six scope lists, `retainP`, the check of the type argument), not in the chain `value is of float || int || bool`; an early `return` for numbers measured 775 M against
  767 M. `List<int>` and `List<float>` have the specialisations `Add<int>` and `Add<float>` already; `List<any>` cannot (SPEC 5.8.1: at least one type argument must be fixed).
* **lambda**: `holdTemp` of the callee is gone (the global is written by the main program only: no `leaveSlow` per call) and `callLamU` is inline in the common case; with the promotion of `add`/`acc`/`i`
  that is 49 of 277 instructions per call. **The time did not follow**: 2179 -> 2493 ms in the first pass, 2223/2254 -> 2474/2459 in two more passes, yet the very same C compiled by hand,
  with the old `callLamU` instead of the new one, and the same C twice with different alignment flags, differ by +-30 % from run to run (0.64-1.0 s for 30 M calls). Branch and cache simulation
  (`cachegrind --branch-sim`) show 20 % fewer branches and no more mispredictions or misses. So: fewer instructions, the time of this loop is code-layout noise on this machine.
* **method**: 5 fewer instructions of 18 per call (`c` is a variable of `fire_main` now, no `holdTemp`/`leaveSlow` around `c.Inc()`); 263 -> 223 ms.
* **fib**: not changed (see the proposals: the two `FIRE_UW` tests); 572 vs 606 ms is the noise of two identical programs.

**Not built, with the reason.**

* *Direct call of a lambda that is assigned once.* After the two changes above the indirect call is about 12 of 228 instructions (the load of `l->fn`, the test of the kind and the flags); a direct call
  needs the proof that the variable keeps its lambda (flow-sensitive, per variable) and must keep the destroyed-lambda and `on` checks anyway. Not worth the risk for 5 %.
* *`fib`: the `g_unwind` test merged into the stack guard.* By hand (`fib(38)`, same session) the two `FIRE_UW(U1)` tests cost 236 ms against 91 ms without them; the stack guard alone is within the noise (91-94 ms with it, 72-98 ms without both). They
  cannot just go: the guard throws the catchable `StackOverflowException` *through exactly these calls* (the exception is `g_unwind.active` + a returned 0), and after the guard has tripped the limit is
  lowered to the hard one, so a double recursion that does not look at `g_unwind` calls on and ends the program with `fire_crash`. The clean way is a sticky state: after a trip in a frameless function
  `g_stackLimit = UINTPTR_MAX` and a flag that makes every further entry of a frameless function return at once, reset by every caller that is not frameless (`FIRE_UWF`) and by the wrapper
  `f10(Value)`. That changes what the code between two calls does after the error (side effects of the caller after the failed call, loops that wait for the result, a `finally` that calls a function
  while the state is on) - exactly the thing the exception exists to stop - and could only be allowed for functions without stores and loops (a pure recursion like `fib`), with all call sites of
  frameless functions found. Left out, as asked for when semantics are touched.

**Tests (both engines unless noted).** `tests/cases/native`: 5320 (typed `var` arrays), 5321 (globals of `<main>` with exceptions, lambdas, pointers, `delete`), 5330 (List and `foreach` while the
list changes; run with and without `-D listgeneric`), 5340 (calls of global lambdas: reassigned by the main program or by a function, replacing itself, throwing, destroyed, in fields and arrays, from a thread).
`forge conformance ... -D <symbol>` passes the symbol to every case (docs/tools/testing.md).

**Peephole `sN = X; sN = fM(sN);` -> `sN = fM(X);`** (generator, on the text of a function). Measured on three programs (`5340`, `5330`, `fib`): the generated C is 39, 39 and 117 bytes shorter (0.05-0.15 %),
`gcc -O0` and `-O2` need the same time (1.2 / 1.2 s and 6.1 / 5.8 s for the first, within +-15 % of noise), the binaries have the same size, the run time is the same. It only matters for the three
`sN = Undef(); sN = fM(sN);` of the static initialisers and a few calls with a constant argument; the C compiler folded them before. Output of the conformance runs unchanged.

**Line numbers** (`TF.line`): analysis in docs/spec/NATIVE_BACKEND.md "Zeilennummern: Kosten und Alternativen" - 0-4.5 % of the instructions, 1 store per executed line; external maps are possible
only where there is an unwinder and not for tcc, Open Watcom, wasm and the ESP targets.

### Teil 3 (18 Dec 2026): `list`, `array`, `lambda` - operators and element access inline, fewer calls per number, lists of blocks where the block starts

Commits from "bench: run.sh builds fire-native with --toolchain gcc" to "Native generator: the lists of a block outside a loop are made where the block starts".
**Measured on a quiet machine** (load average 0.8-1.0 for the baseline, 1.0-1.9 for the before/after pass; 4 vCPUs): CPU time (user+sys incl. start-up), minimum of 5 runs,
`tests/bench/compare/run.sh` with the sizes of `sizes.conf`, *before* = the dist of the branch point `1028b15d`, *after* = the end of this round, built and run one after the other in
the same session. Instructions: `valgrind --tool=callgrind` at small sizes (fib 27, loop 2e6, float 4e5, array 1e5 x 20, list 1e6/10 x 8, alloc 3e5, method/lambda 1e6,
string 2e5/2000) - deterministic, use them before the times. `tests/bench/compare/results/` is not touched (it holds the last run of all languages); the numbers of this
section are also in [tests/baseline/benchmarks.txt](../tests/baseline/benchmarks.txt).

**First finding: the benchmark measured TinyCC.** `forge build` takes TinyCC when it is installed (it is the recommended toolchain for builds), so `run.sh` measured the
tcc build on machines with tcc - `loop` 587 ms instead of 141, `list` 39 s instead of 7. `run.sh` now passes `--toolchain gcc` (`FIRE_BENCH_TOOLCHAIN` selects another),
and two columns measure the same C with other compilers (below).

| Benchmark | C (gcc -O2) | fire-native before | fire-native after | instructions before -> after (callgrind) |
|---|---:|---:|---:|---|
| fib | 136 | 392 (2.9x) | 395 (2.9x) | 13.5 M, unchanged |
| loop | 140 | 141 (1.0x) | 139 (1.0x) | 29.5 M, unchanged |
| float | 181 | 184 (1.0x) | 180 (1.0x) | 5.9 M, unchanged |
| array | 89 | 575 (6.5x) | **306 (3.4x)** | 119.9 -> 81.9 M (60 -> 41 per element, write + read) |
| list | 77 | 7100 (92x) | **5604 (76x)** | 704.2 -> 534.5 M (880 -> 668 per element, `Add` + `foreach`) |
| alloc | 206 | 589 (2.9x) | 607 (2.9x) | 125.1 -> 125.7 M (+0.5 %) |
| method | 162 | 164 (1.0x) | 166 (1.0x) | 14.5 M, unchanged |
| lambda | 107 | 1475 (13.8x) | **1111 (10.4x)** | 227.5 -> 211.5 M (227 -> 211 per call) |
| string | 282 | 811 (2.9x) | **705 (2.5x)** | 160.8 -> 158.6 M |
| *listint* (`List<int>`, top level) | | 2626 | **2160** | 473.7 -> 371.3 M |
| *listfn* (`List<int>` in a static method) | | 2578 | **2192** | 472.9 -> 356.9 M |
| *arrayfn* (`int a[]` and `int` locals in a static method) | | 489 | **376** | 103.9 -> 75.9 M |
| *lambdafn* (typed lambda in a method) | | 1024 | 1024 | 130.5 M, unchanged |

(C and the *before* column: the baseline of the morning; the second pass gave the same within 5 % - `list` 6403 before, C 61-74. The four rows in italics are fire only - the
sources are in `tests/bench/compare/src/fire`, `run.sh -b "listint listfn arrayfn lambdafn" -l fire-native` - and are not in the tables above.) Debug builds are not slower:
`-m DEBUG` at the small sizes, list 3060 -> 2841 M (the inline element access and operators apply there too), array 1072.6 -> 1072.6 M; the lists made at the block start
and the known-array store are release only.

**fire native by C compiler.** The same generated C of the *after* state, compiled by gcc `-O2` (forge's gcc toolchain), by gcc `-O0` (a toolchain of its own in
`tests/bench/compare/gcc-O0.native.json`: `{"extends": "gcc", "optimization": "-O0"}`, passed with `--config`; nothing else changes - no `--quick`, which would also split the
program into units) and by TinyCC 0.9.27 (`--toolchain tcc`). CPU ms, minimum of 5, factor against C with gcc -O2; in brackets the *before* state. Every program printed the checksum of C.

| Benchmark | C gcc -O2 | fire-native gcc -O2 | fire-native gcc -O0 | fire-native tcc |
|---|---:|---:|---:|---:|
| fib | 137 | 395 (2.9x) | 1012 (7.4x) [1018] | 974 (7.1x) [1011] |
| loop | 140 | 139 (1.0x) | 575 (4.1x) [586] | 565 (4.0x) [538] |
| float | 180 | 180 (1.0x) | 405 (2.3x) [413] | 410 (2.3x) [410] |
| array | 89 | 306 (3.4x) | 1988 (22x) [2498] | 7467 (84x) [8602] |
| list | 74 | 5604 (76x) | 16309 (220x) [18016] | 32319 (437x) [37111] |
| alloc | 212 | 607 (2.9x) | 2239 (11x) [2192] | 4014 (19x) [4040] |
| method | 162 | 166 (1.0x) | 1292 (8.0x) [1287] | 2709 (17x) [2717] |
| lambda | 107 | 1111 (10x) | 3442 (32x) [3395] | 7633 (71x) [7599] |
| string | 284 | 705 (2.5x) | 2852 (10x) [2808] | 5829 (21x) [5856] |

* gcc `-O0` costs 2-8x against `-O2` on the scalar benchmarks, 3x on `list`, 6.5x on `array`: the runtime relies on inlining (`static inline` helpers, the `Value` passed by
  value), which `-O0` does not do. TinyCC is like `-O0` on scalar code (`loop`, `float`, `fib`) and 2-4x slower than `-O0` on `array`, `list`, `alloc`, `method`, `lambda`,
  `string`: it inlines nothing and has no `__builtin_expect` (the `FIRE_LIKELY` fallback), so the helpers of the generic element access and the ownership calls are real calls
  there, each copying the 16-byte `Value` (not profiled further). None of the benchmarks failed with tcc.
* The changes of this round help `-O0` and tcc a little on `array` and `list` (fewer calls per element), not on the rest.

**What the profile showed (before).**

* **list** (880 instructions per element): `Add` about 240 itself (the generic function: frame, six scope lists, `retain`/`release` of the parameter, the type-argument test),
  `aset_g` 64, `Grow` 98 per element (`__array_copy` with a `retain` call per number, filling with `Undef`, `delete` of the old array with a `release` call per number);
  the `foreach` step about 340 with `MoveNext`/`GetCurrent` inlined (six scope lists in `GetCurrent`), `aget_g` 49, the class switch of `+` 37;
  `GetEnumerator` - `transferTree` -> `moveReachable` walked the whole array of the list per call. The scope lists of the blocks were set up at the start of every
  function call, also for blocks that do not run (about 6 stores per list).
* **array**: `aget_g`/`aset_g` were real calls (gcc did not inline the `static inline` ones), plus the class switch of `+` for the untyped `total`.
* **lambda**: diffuse (scope lists 12, leaves 20, `+` 37 per call ...). **alloc**: 419 per object spread over `newObjectR`, `destroyList`, `batchEnd`, `leaveSlow`, `runDestructors`.
* **listfn**: `total` stays a `Value` and `+` goes through the operator, because the generator takes the element of `foreach` over `GetCurrent` as `any` (see the proposals).

**Built** (each with before/after in callgrind; output unchanged in all conformance runs):

1. *Runtime: no call per number when arrays are copied, freed or walked* (`fire_rt.h`): `fire_arrayCopy`/`fire_arrayMove`, the freeing of an array and the end of a batch use the
   inline `retainQ`/`releaseQ` (the test for a reference sits at the call site); `moveReachable` tests the kind of every element with one mask before calling `fire_moveChild`.
   list 704.2 -> 664.9 M.
2. *Generator: the common cases of operators and element access inline*: the operator wrappers (`ov_+` ...) are a `static inline` test "is the left operand an object?"
   with the class switch in a function of its own (`ov_X_c`); `aget_g`/`aset_g` are `FIRE_ALWAYS_INLINE` for the common case (alive array, `int` index in range, plain or typed
   elements) and call the old bodies (`aget_gs`/`aset_gs`) for the rest; the typed fast paths call the out-of-line bodies directly (their slow way is cold).
   list 664.9 -> 566.5, array 119.9 -> 105.9, lambda 227.5 -> 211.5, string 160.8 -> 158.6, alloc +0.5 %.
3. *Generator: a store into a typed array of the function's knowledge without its tests*: `a[i] = x` into an `int[]`/`float[]` whose pointer, length and data the function
   already caches (`P0_ok`, `P0_len`, `P0_d`) is one store after a range test; the slot alias of the array is kept over `ClaimToArray`. array 105.9 -> 81.9, arrayfn 103.9 -> 75.9.
   (Case 4740 now expects `((Real*)P0_d)[` - the store through the cached data.)
4. *Generator: the lists of a block outside a loop are made where the block starts* (`O12 = scopeList(poolMark())` at the block's `EnterScope` instead of a full
   initialisation at the function start; inside a loop it stays `.mark = poolMark()`, which is cheaper per round): release builds, functions without exception handlers.
   list 566.5 -> 534.5, listint 390.5 -> 371.3, listfn 374.5 -> 356.9; the others equal. Case 5547: blocks not entered, return, an exception the caller catches, break,
   a store past the end of a typed array (VM, gcc, tcc, ASan).

**Not built, with the reason.**

* *A peephole for `leave(&X); leave(&X)`* - did not occur in the generated code of the benchmarks; reverted.
* *The lists of blocks inside loops made at the block start too* - measured: lambda 211.5 -> 222.5 M, alloc 125.7 -> 129.3 (a full list per round costs more than its
  mark); hence the rule "outside loops only" (a jump back marks a loop).
* *`alloc`*: the 419 instructions per object are spread over five functions with no part above 12 %; nothing local to change without touching the object model.
* *A store into a typed array that `forge build` does not cache*: in 4740 `forge native` emits the store through `P0_d`, `forge build` of the same file the generic test
  (still correct, only slower) - open question below.

**Proposals (larger, or they touch semantics), with the expected gain.**

1. *The element type of `foreach` over a `List<T>`*: take `T` of the list for the loop variable instead of `any` (`GetCurrent` is generic). `listfn` would keep `total` as a C
   number and add without the operator: about 40 of 446 instructions per element (~10 %). Needs the generator to see the type argument of the enumerator; no change of
   semantics for `List<int>`, but a decision for derived classes that override `GetCurrent`.
2. *`List<any>.Add` without the generic head*: the frame and the six scope lists of `Add` are 1/4 of the `list` benchmark; a variant for `any` without the type-argument test
   needs SPEC 5.8.1 (a specialisation needs one fixed type argument) to allow `Add<any>`. Expected: list -20 %.
3. *`fib`*: the `FIRE_UW` tests after the two recursive calls (Teil 2: 2x of the gap to C) - unchanged; needs the sticky unwind state described there.
4. *tcc*: macro variants of the hottest helpers (`retainQ`/`releaseQ`, the element access) for compilers that do not inline would help tcc and `-O0` (estimated 1.5-2x on
   `array`/`list` with tcc, not measured) but double that code - only if tcc builds are meant to be fast, not only quick to build. No semantic change.

**Tests.** The results of all runs are in [tests/baseline](../tests/baseline/README.md) (new in this round): conformance in the VM (1471 cases), vm-life, the native group with
gcc and with tcc (700 cases each), before (`1028b15d`) and after. `tools/tests/baseline.py compare` before -> after: no case newly wrong, no case newly right, one new case
(5547) right everywhere; the three database cases need a server and are skipped in both. Two runs in between showed load effects, not changes: 5494 (VM, "did not end in 20 s")
failed with the old *and* the new forge under a load of 4-5 and passed alone; 4740 [cgen] had to be updated (above).

### Teil 4 (18 Dec 2026): `foreach` over a `List<T>` the function made, macros for TinyCC and gcc -O0, case 4740

Commits "Native generator: int + int-or-undefined is an int of the program" to "tools/tests/baseline.py: a wrong case of the VM keeps its name without the colon".
Proposals 1 and 4 of Teil 3, then the open question about case 4740. **Measured on a quiet machine** (load average 0.0-1.0, the benchmark the only job; 4 vCPUs): CPU time
(user+sys incl. start-up), minimum of 5 runs, `run.sh -l "c fire-native fire-native-O0 fire-native-tcc"` with the sizes of `sizes.conf`, *before* = the dist of `f1d30bb6`
(the end of Teil 3), *after* = the end of this round, one after the other in the same session. Instructions: callgrind at the small sizes of Teil 3, each column with its own C
compiler. The numbers of the *after* state are in [tests/baseline/benchmarks.txt](../tests/baseline/benchmarks.txt).

**What was built.**

1. *`foreach` over a `List<int>`/`<float>`/`<bool>` the function made* (proposal 1, the part without a question of the spec): when the function creates the list itself
   (`new List<int>()`, the `List` of the prelude, not a derived class), the type of the slot keeps its type arguments; `GetEnumerator` gives an equally exact enumerator
   and `GetCurrent` a number that may be `undefined` (`RemoveAt` leaves `undefined` behind) - an `int` that stays a C number in `total + v`. Nothing is checked or converted:
   the behaviour is the VM's (cases 5548, 5549 with the VM output; 5550 checks the C). listint -18.5 %, listfn -10 % instructions with gcc -O2.
2. *Macro forms of the hottest helpers for TinyCC and gcc `-O0`* (proposal 4): under `FIRE_UNOPT_MACROS` (TinyCC, gcc/clang with `__NO_INLINE__`) the reference-count
   tests `retainQ`/`releaseQ` and their pointer forms, `adoptP`, `hoistFromP`, `claimToListP`, `truthyP`, `lnot` (the bool case), `lamOf`/`lamOn`, `objTArgs`, `poolMark`
   and `arrPackedAt` (the `int64` case) are macros; each test has one source that the function uses too. Two functions keep their old bodies (`truthyP`, `lnot`): with the
   test in front, gcc -O2 inlined differently (list +5 %, listint +1 %). gcc -O2 is the same to the instruction on every benchmark.
3. *`--optimize size` with TinyCC* (found on the way): the name of the profile, "size", went to tcc as an input file and the build failed; tcc now gets its usual flag
   (case 5551).

**Instructions (callgrind, millions), before -> after.**

| Benchmark | gcc -O2 | gcc -O0 | TinyCC |
|---|---|---|---|
| array | 81.9, unchanged | 432.6 -> 378.6 (-12.5 %) | 587.4 -> 529.4 (-9.9 %) |
| list | 534.5 -> 517.7 (-3.1 %) | 2305.4 -> 1875.5 (-18.6 %) | 3538.6 -> 2983.7 (-15.7 %) |
| alloc | 125.7 -> 123.6 (-1.7 %) | 397.2 -> 390.6 (-1.7 %) | 551.5 -> 533.8 (-3.2 %) |
| lambda | 211.5, unchanged | 718.5 -> 589.5 (-18.0 %) | 1058.6 -> 841.6 (-20.5 %) |
| string | 158.6, unchanged | 564.8 -> 544.9 (-3.5 %) | 702.2 -> 663.0 (-5.6 %) |
| *listint* | 371.3 -> 302.5 (-18.5 %) | 1510.7 -> 970.7 (-35.7 %) | 2202.8 -> 1506.8 (-31.6 %) |
| *listfn* | 356.9 -> 320.9 (-10.1 %) | 1507.5 -> 967.5 (-35.8 %) | 2199.6 -> 1503.6 (-31.6 %) |
| *arrayfn* | 75.9, unchanged | 424.6 -> 370.6 (-12.7 %) | 579.4 -> 521.4 (-10.0 %) |
| *lambdafn* | 130.5, unchanged | 487.5 -> 390.5 (-19.9 %) | 744.6 -> 605.6 (-18.7 %) |

fib, loop, float and method are unchanged in all three columns (scalar code: nothing of the runtime on the way).

**Times (CPU ms, minimum of 5), before -> after; C with gcc -O2 85-88 / 72-88 / 101-103 for array / list / lambda (the noise of a 0.1 s program).**

| Benchmark | fire-native gcc -O2 | fire-native gcc -O0 | fire-native tcc |
|---|---:|---:|---:|
| fib | 377 -> 378 | 964 -> 950 | 939 -> 923 |
| loop | 133 -> 133 | 536 -> 541 | 540 -> 513 |
| float | 173 -> 176 | 388 -> 391 | 399 -> 391 |
| array | 290 -> 296 | 1812 -> **1600** | 7096 -> **6191** |
| list | 4771 -> **4470** | 14049 -> **11410** | 29983 -> **26284** |
| alloc | 560 -> 538 | 2124 -> 1972 | 3750 -> 3798 |
| method | 158 -> 156 | 1226 -> 1220 | 2591 -> 2585 |
| lambda | 1071 -> 1038 | 3251 -> **2810** | 7238 -> **5880** |
| string | 668 -> 663 | 2747 -> 2562 | 5583 -> 5313 |
| *listint* | 1993 -> **1881** | 7799 -> **5189** | 18422 -> **13795** |
| *listfn* | 2012 -> **1876** | 7710 -> **5115** | 18338 -> **13635** |
| *arrayfn* | 361 -> 352 | 1778 -> **1532** | 7029 -> **6069** |
| *lambdafn* | 963 -> 963 | 2626 -> **2308** | 4704 -> **3952** |

Every program printed the checksum of C. The extra rows (italics) are now measured with all three compilers (`run.sh -b "listint listfn arrayfn lambdafn"
-l "fire-native fire-native-O0 fire-native-tcc"`).

**Case 4740 (Teil 3: "`forge build` does not cache the store").** Not a difference between the two commands: at every commit since the store was built (`aedfdcd9`),
`forge native` and `forge build` of the case write the same C, with the store through `P0_d` (checked with forge-c of `26d2b7a9`, `aedfdcd9`, `6cc54287` and the end
state, with 1 and 4 build jobs, with gcc and tcc, split and not split, `-m PERFORMANCE`, `-f 32`, `-i 32`). The C that Teil 3 compared came from two forges: its
`forge build` output was that of the forge before the round (it lacks even the inline `aget_g` of step 2). Two settings do leave out the store, by design: `-m DEBUG`
(no C-number variant of a function) and `--stripping 0` (everything stays reachable by reflection, so `A.Fill` may be called with anything and has no `_c` variant).

**Not built, with the reason.**

* *The element type of `foreach` for lists from parameters, fields and return values* - a question of the spec (below).
* *TinyCC's struct copies*: tcc 0.9.27 copies every 16-byte `Value` (assignment, argument, return) with a call of `memmove` - 12-25 % of its instructions, and more of its
  time (array: tcc 1.4x the instructions of `-O0`, but 3.9x its time). Only a different C for copies of values in the generator would help; not tried.
* *`arrPackedAt` for the other element types, `targOf_*`, `aset_g`/`aget_g` as macros*: the benchmarks use `int64` arrays only; the rest of the tcc profile is `memmove`
  and the generated functions themselves - not done.

**Open question of the spec: the loop variable of `foreach` over a `List<T>` that the function did not make.** A raw `List` fits a parameter `List<int>`; then the
loop variable can hold a string, and the VM gives `total + v` = `"1b"`. Options: (a) check like a typed declaration `T v = element` in VM *and* native - the
error "Variable 'v' is an int, not String." in both, and every `List<T>` from anywhere gives C numbers (expected like listfn here: about -10 % instructions with gcc -O2, a third with tcc and -O0); (b) a hinted check
natively only, like `l[i]` today (SPEC 5.8.1) - the same gain, but VM and native differ for raw lists; (c) as built: only lists the function made. The same question for
derived lists (an overridden `GetCurrent`) and other `IEnumerable<T>`.

**Tests.** [tests/baseline](../tests/baseline/README.md) holds the runs of the end state: VM 1472 right, 3 skip, 1 wrong; vm-life 18 right; native gcc and native tcc
702 right, 3 skip each. `baseline.py compare` against Teil 3: nothing newly wrong in the native runs; new cases 5548-5551 right everywhere. In the VM, 5541
("no growth with the dialogs", grew by 4076 KB in 300 dialogs) is wrong - the dist of `f1d30bb6` gives the same 4076 KB on this machine, so it is the machine (the run of
Teil 3 had it right), not this round; natively it is right with gcc and tcc. Package tests: ui 243/243, ui.docking 36/36, spark `FrameTests`, `TargetSetupTests`,
`AssistantTests` 45/45 (there is no package `collections`). `baseline.py` now keeps the name of a wrong VM case without the colon (it showed such a case as gone and new).

### Teil 5 (19 Dec 2026): the loop variable of `foreach` over a `List<T>` is a `T` (decision of the owner, option (a))

Commits "VM: new X<T> in inherited code takes the type argument the derived class gives its base" to "tests/bench: listparam; docs, tests/baseline: Teil 5".
The open question of Teil 4 is decided ([DECISIONS.md](DECISIONS.md), 19.12.2026): over an expression whose static type gives its elements a type `T` other
than `any` - `List<T>`, `IEnumerable<T>`, a derived list, a class of its own - from a parameter, a field, a return value or a local, every element goes into the loop
variable as in `T v = element`: the same check in the VM and natively, the same exception and message ("Variable 'v' is an int, not String."). A raw `List` or `any` stays
dynamic, arrays are unchanged. The rules in detail are in [SPEC.md](spec/SPEC.md) 5.8 and [TYPES.md](spec/TYPES.md); the native side in
[NATIVE_BACKEND.md](spec/NATIVE_BACKEND.md) ("Nachtrag 19.12.2026"). **Measured** like Teil 4 (4 vCPUs, the benchmark the only job, load average 1.0): *before* = the
dist of the end of Teil 4, *after* = the end of this round, one after the other in the same session; instructions with callgrind at the small sizes, each column with its
own C compiler. The numbers of the *after* state are in [tests/baseline/benchmarks.txt](../tests/baseline/benchmarks.txt).

**What was built.**

1. *The check of the loop variable* (typechecker `GuardForeachVariable`, compiler `EmitForeachGuard`): after `GetCurrent` a `GuardTop` with the unit demand of the type
   argument (`int`/`float` without a unit like a parameter `int x`; `undefined` passes exactly when `T` can hold it) or a `GuardTopType` for a class, an interface, an enum,
   a type parameter. It is in the bytecode, so the VM and the generator do the same. A destroyed object passes (enumerating gives dead elements without an exception,
   SPEC 2.5): the class check carries a mark in front of its spec. For the generator, a value after the check of a nullable unitless `int`/`float` is such a number or
   `undefined`, no longer unknown - `total + v` stays a C number.
2. *A new benchmark `listparam`* (fire only, [src/fire/listparam.fire](../tests/bench/compare/src/fire/listparam.fire)): the sum by `foreach` in a static method that gets
   the `List<int>` as a parameter - the case the decision is about (before: a `Value` and `ov__x002B` per element, after: one test of the kind and a C addition).
3. *`guardSlotV`* (found by the measurement): the first build was 8 % fewer instructions on listparam with gcc -O2 but half again the **time** (2.2 s -> 3.3 s, the
   same in two more runs). The cold path of the check, `guardSlot(&s1, ...)`, takes the address of the stack slot; gcc then keeps `s1` in memory, and every round reads the
   result of `GetCurrent` back through it (cachegrind showed the same misses and branches - it is the store and load on the dependency chain). The generator now writes
   `s1 = guardSlotV(s1, ...); FIRE_UW(U..)`: by value, the slot stays in registers; the messages and the cold path are the same. It applies to every check of a declared
   kind (parameters, locals, `foreach`). listparam 1e6 x 4 with gcc -O2: 115 ms before the round, 168 ms with `guardSlot(&s1)`, 110 ms with `guardSlotV`.
4. *The VM gave `new Inner<T>()` in inherited code no type argument* (found on the way): in `class D : Box<int>` the code of `Box` made an `Inner<any>`; so the `ListIter`
   of a list derived from `List<int>` was a `ListIter<any>` in the VM and checked nothing. Natively it was right (case 5557).

**Instructions (callgrind, millions), before -> after.**

| Benchmark | gcc -O2 | gcc -O0 | TinyCC |
|---|---|---|---|
| list | 517.7 -> 506.5 (-2.2 %) | 1875.5, unchanged | 2983.7, unchanged |
| lambda | 211.5 -> 214.5 (+1.4 %) | 589.5, unchanged | 841.6, unchanged |
| string | 158.6 -> 158.0 (-0.4 %) | 544.9 -> 544.7 | 663.0, unchanged |
| *listint* | 302.5 -> 304.9 (+0.8 %) | 970.7, unchanged | 1506.8, unchanged |
| *listfn* | 320.9, unchanged | 967.5, unchanged | 1503.6, unchanged |
| *listparam* | 358.5 -> **329.7** (-8.0 %) | 1257.1 -> **1093.9** (-13.0 %) | 1830.0 -> **1610.8** (-12.0 %) |
| *lambdafn* | 130.5 -> 140.5 (+7.7 %) | 390.5, unchanged | 605.6, unchanged |

fib, loop, float, array, alloc, method and arrayfn are unchanged to the instruction in all three columns. The check itself changes only listparam: with the first build
(item 3 not yet) list, listint, lambda and lambdafn were the same to the instruction as before; the differences of gcc -O2 in those rows come from `guardSlotV` - gcc
inlines differently once the slot's address no longer leaves the function (list and listparam fewer, lambda, lambdafn, listint more; in time lambdafn is faster, below).
-O0 and tcc do not inline, so there only listparam moves.

**Times (CPU ms, minimum of 5), before -> after.** The times of this session vary more than those of Teil 4 (fib with gcc -O0, the same C to the instruction, 1013 ms in
the run before and 1469 ms in the run after); so the rows that move are measured again, before and after alternately, twice (`run.sh -b "listint listfn listparam lambdafn"
-l fire-native`):

| Benchmark (gcc -O2) | before (2 runs) | after (2 runs) |
|---|---:|---:|
| *listint* | 2221, 2079 | 2192, 2227 |
| *listfn* | 2263, 2118 | 2283, 2132 |
| *listparam* | 2149, 2249 | 2081, 2178 |
| *lambdafn* | 1031, 1034 | **869, 878** |

The full runs (`run.sh -l "c fire-native fire-native-O0 fire-native-tcc"` and the extra benchmarks with all three compilers) gave list 5886 -> 4333 ms with gcc -O2,
listparam 6449 -> 7604 with -O0 and 16717 -> 15583 with tcc; the other rows within the noise named above. The VM (1 run each, `fire-vm`): list 40843 -> 37405, listint
36286 -> 33140, listfn 35341 -> 33174, listparam 37858 -> 33954 ms - one run each, no slower with the check.
Every program printed the checksum of C.

**Tests.** [tests/baseline](../tests/baseline/README.md) holds the runs of the end state: VM 1480 right, 3 skip, 1 wrong; vm-life 18 right; native gcc and native tcc
709 right, 3 skip, 1 wrong each. `baseline.py compare` against Teil 4: 5499 ("the file dialog painted again and again keeps its memory") is newly wrong in all three
runs - the dist of Teil 4 gives the same growth on this machine, so it is the machine, not this round (like 5541 in Teil 4, which is now right again). (Later found: not the
machine. The case counted the folders that Back keeps, about 400 bytes per round, and so lay just at its limit; it forgets them now, and the memory stays the same.) New cases 5552-5558
right everywhere; 5548 and 5549 now throw at the raw list with a string in a `List<int>` parameter (their `.expected` changed, the rest of their output is the same).
Package tests of the end state's dist with all standard packages: ui 243/243, ui.docking 36/36, ui.code 42, markdown 32, filesystem 18, dialogs 24, windows 20, graphics 20,
i18n 18, random 9, testing 7, time 4, ui.host 4, generator 4, io 3, linq 2, reflection 2 - all right; spark `FrameTests`, `TargetSetupTests`, `AssistantTests` 45/45. No
program, package or tool of the repository throws with the new rule.

**Open.** (1) A destroyed element passes the loop variable of a `List<Dog>` (as enumerating does today); whether it should throw like `Dog d = element` is left to the
owner. (2) A raw `List` fits a `List<int>` parameter, and `l[i]` gives the string through - the only way a wrong element reaches a typed list
today (`Add`, `Insert` and `l[i] = ...` of a real `List<int>` check their argument already, in the VM and natively); the options are in DECISIONS 19.12.2026. Not built:
it is a question of the design, not of a check.

### Teil 6 (25 Dec 2026): what the type checker proves is no longer checked again

Nothing here changes what a program does: the same exceptions with the same texts, the same bytecode format. **Measured** with callgrind on small programs that each do one
thing (the machine was busy with other work, so there are no times); forge native `-m RELEASE`, gcc 13 `-O2`; the VM built with `-O2`. `cls` = methods of a class with fields,
100 000 rounds; `itf` = two calls through an interface, 100 000; `lamc` = a method that takes an `int lambda<int>` and calls it twice, 20 000; `str` = two comparisons of
strings in a method and a store into a string field, 100 000; `ldef` = `Add` and `foreach` of a `List<defined int>` with 100 000 elements; `darre` = `foreach` over a
`defined int[]`, 100 x 1000; `dic` = a `Dictionary` and a `HashSet` with 20 000 int keys. An empty native program needs 0.4 (1.45 before item 5).

1. *The guard of a returned value says that the number has no unit* (compiler2.c `EmitReturnGuard`). A declared `int` or `float` has none - the type checker or a
   `CheckUnit` before the guard sees to it -, but the guard dropped that bit (`GuardTop` 33 instead of 161). So for the native code the result of every `defined int F()` whose value
   comes out of a call or a sum was "a number with some unit": a `Value`, `addR`, scopes to clean up. Now it is a C number. For `lamc` alone this is slower (27.4 -> 32.3):
   gcc then no longer inlines the check of the lambda's types with its constant text; item 3 takes that check away.
2. *The VM checks a value going into a field or a class parameter without making texts* (vm_run.c). Every store into a typed field formatted "Field 'x'" for a
   message that is almost never needed, and a class parameter compared names on every call. The text is made when the value does not fit; what a declaration asks is found by a
   hash instead of a list, and it remembers the two classes that fitted last (forgotten when a plugin brings classes).
3. *The check of a lambda's types remembers the lambda that passed last* (fire_rt.h `lamTypesSeen`; the VM in its inline cache). A method with a parameter `int lambda<int>`
   compared the texts of both signatures at every call. Each place keeps one pointer, the types of the last lambda that fitted; another lambda is checked as before. A
   declaration with a type parameter (`T lambda<T>`) and a lambda with a `ref` parameter are always checked.
4. *Two strings are compared first of all* (fire_rt.h `opEq`): `==` asked for frozen objects, words, chars and numbers before.
5. *The memory kept for an OutOfMemoryException is touched once per page* (fire_rt.h `fire_reserveTake`) instead of filled: 1 of the 1.45 million instructions of an empty program.
   The megabyte belongs to the program as before.

**Instructions (callgrind, millions), Teil 6: before -> after.**

| Program | item | native | VM |
|---|---|---:|---:|
| cls | 1 | 16.6 -> **6.4** | |
| itf | 1 | 22.3 -> **14.0** | |
| cls | 2 | | 524.6 -> **393.4** |
| itf | 2 | | 550.9 -> **377.9** |
| str | 2 | | 709.6 -> 618.7 |
| ldef | 2 | | 782.0 -> 686.2 |
| darre | 2 | | 392.9 -> 344.6 |
| dic | 2 | | 1569.2 -> 1476.0 |
| lamc | 1 + 3 | 27.4 -> **17.1** | 117.4 -> 95.2 |
| str | 4 | 37.0 -> 32.7 | |
| an empty program | 5 | 1.45 -> **0.41** | |
| all of it: cls | | 16.6 -> **5.3** | 524.6 -> **393.3** |
| all of it: itf | | 22.3 -> **12.9** | 550.9 -> **378.2** |
| all of it: lamc | | 27.4 -> **16.1** | 117.4 -> **95.2** |
| all of it: str | | 37.0 -> **31.6** | 709.6 -> **611.4** |
| all of it: dic | | 151.5 -> 148.8 | 1569.2 -> 1476.9 |

The text of the native programs shrinks with item 1: cls 73.1 -> 56.3 KB, itf 69.8 -> 52.6 KB.

**Tried and left out.** `defined` fields in the enumerators of the prelude (`ListEnumerator`, `ListIter`, `DictionaryIter`, `HashSetIter`): native `darre` 20.6 -> 15.6, `ldef` 37.5 -> 36.6,
but the VM checks each store into a `defined` field and gets 0.3 to 1.8 % slower. Typed specialisations of `Dictionary` for string keys: native -9 %, the VM +22 %. A constructor writes the
default value of a field and then the parameter: two C stores, and the default must be there when the constructor throws before it assigns.

**Not touched** by this: `foreach` over an array went through an enumerator (about six times what an index loop costs) - Teil 7.

### Teil 7 (25 Dec 2026): `foreach` counts an index, `[RawList]`

Measured like Teil 6 (callgrind, `-m RELEASE`, gcc 13 `-O2`; the VM `-O2`). `larr` = a method that adds up a `defined int[]`, 100 x 1000; `llist`, `lldef` = the same over a `List<int>` and a
`List<defined int>` it made; `lparam` = a `List<P>` that came as a parameter, a field read of every element; `ldict` = a `Dictionary<int, int>`, 20 x 1000 (it has holes and keeps its enumerator).

1. *`foreach` over an array, a buffer and a class with `[RawList]` - `List<T>` first of all - is a loop over an index* ([SPEC](spec/SPEC.md) 8.5): no enumerator, no `MoveNext`, no `GetCurrent`.
   What is left per element is the array of the collection read from its field and the bounds check.
2. *Native: a call through an interface, or on a class with derived ones, keeps its result type* (cppgenerator.c `DispatchResultType`). It was "anything" as soon as any class of the program had a method of
   the name with another result (`Area`, `Get`, `F`), and also when the calling method was translated before the called one; the variable the result went into stayed a `Value` for good. Now only the
   classes the receiver can be of count. `itf2` = `t = t + s[i].Area()` through an interface and `t = t + b.F(k)` on a base class, 100 000 each, in methods, with unrelated classes that have an `Area` and an `F`. A dispatcher that
   returns a C number instead of a `Value` was measured too and left out: nothing where gcc puts it into the loop, 2 of 84 instructions per call where it does not.
3. *The result of an `int` or `float` lambda has no unit*: the guard at the call asks for it, so native code knows the unit of the result. `lamc` = calls of an `int lambda<int>` that came as a parameter.

With the linkage `static` (and `shared`, and in plugins) the same loop over a `List<int>` of the program (100 x 1000) went from 97.6 to 12.8 million instructions (`source`: 11.9), 10 000 loops over
three elements of a class derived from `List<int>` from 76.1 to 6.4.

`Sleep` does not end early any more (40 times `Sleep(20ms)`, a loaded machine): the shortest 19.4 -> 20.1 ms, the mean 20.0 -> 20.3 ms, too short 19 of 40 -> 0.

**Instructions (callgrind, millions), Teil 7: before -> after.**

| Program | item | native | VM |
|---|---|---:|---:|
| larr | 1 | 18.3 -> **2.5** | 329.9 -> **84.8** |
| llist | 1 | 17.4 -> **7.0** | 399.6 -> **130.5** |
| lldef | 1 | 21.8 -> **10.8** | 364.6 -> **95.7** |
| lparam | 1 | 51.9 -> **18.9** | 479.6 -> **192.9** |
| ldict | 1, 2 | 46.8 -> 44.1 | 381.0 -> 380.0 |
| itf2 | 2 | 15.0 -> **9.1** | |
| lamc | 3 | 15.5 -> 14.5 | 90.9 -> 90.9 |

### Run times before and after Teil 6 and 7 (25 Dec 2026)

The programs and sizes of the comparison at the top (`tests/bench/compare/run.sh`), CPU time in ms incl. start-up; the factor is relative to C. *before* = `99150bb3`, *after* = `7bde8249` (Teil 6 and 7, and the
units and `sync` of the same day), minimum of 3 runs, VM and Python of 2 and 3; the same processor type as on 12 Dec, load about 2.7 on 4 vCPUs. The column *12 Dec* is the table at the top. All checksums are right.

| Benchmark | C | native 12 Dec | native before | native after | VM 12 Dec | VM before | VM after | Python |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| fib | 178 | 725 | 541 | 493 (2.8×) | 29120 | 26381 | 28641 (160.9×) | 11482 (64.5×) |
| loop | 181 | 197 | 186 | 189 (1.0×) | 13144 | 10790 | 11308 (62.5×) | 7394 (40.9×) |
| float | 232 | 316 | 235 | 234 (1.0×) | 2654 | 2863 | 3174 (13.7×) | 1830 (7.9×) |
| array | 113 | 4859 | 467 | 452 (4.0×) | 25833 | 23744 | 25422 (225.0×) | 14913 (132.0×) |
| list | 84 | 9901 | 4605 | 3094 (36.8×) | 80044 | 53454 | 29989 (357.0×) | 4074 (48.5×) |
| alloc | 285 | 902 | 845 | 832 (2.9×) | 13310 | 11277 | 8584 (30.1×) | 4874 (17.1×) |
| method | 207 | 272 | 215 | 213 (1.0×) | 24012 | 18671 | 14368 (69.4×) | 5082 (24.6×) |
| lambda | 139 | 2630 | 1396 | 1415 (10.2×) | 13010 | 10279 | 10880 (78.3×) | 4838 (34.8×) |
| string | 369 | 1361 | 1101 | 1122 (3.0×) | 6315 | 5340 | 5634 (15.3×) | 2175 (5.9×) |

* `list` (a `List<any>`, `Add` and `foreach`) gains most: native -33 %, VM -44 %. `alloc` and `method` gain about 23 % in the VM.
* `loop`, `float` and `method` are native as fast as C, within the noise.
* The simple programs of the VM (`fib`, `float`, `string`) look 5 to 11 % slower. Run in turns, 7 times each, 0 to 6 % are left, and the same bytecode is as slow on the new VM: it is the layout of the machine code of the
  interpreter, not more work (`fib(22)`: 76.0 -> 75.2 million instructions).
* What was left native: `list` with `any` elements (37×), `lambda` (10×), `array` as a global of the main program (4×); see Teil 8 for the first two.

### Run times after Teil 8 (25 Dec 2026)

The same programs on the merged state `1c4c422e` (Teil 8 and the changes to threads of the same day), CPU time in ms incl. start-up, minimum of 5 runs native and 2 in the VM, factor relative to the C of the same run.
Native and VM were measured at the same time on 4 vCPUs. *before* is the column *after* of the table above, measured hours earlier. All checksums are right.

| Benchmark | native before | native after | VM before | VM after |
|---|---:|---:|---:|---:|
| fib | 493 | 535 (3.0×) | 28641 | 26326 (144.6×) |
| loop | 189 | 193 (1.0×) | 11308 | 10670 (58.3×) |
| float | 234 | 234 (1.0×) | 3174 | 2978 (12.8×) |
| array | 452 | 423 (3.7×) | 25422 | 24558 (219.3×) |
| list | 3094 | 1770 (21.9×) | 29989 | 29576 (360.7×) |
| alloc | 832 | 758 (2.7×) | 8584 | 8735 (30.9×) |
| method | 213 | 215 (1.0×) | 14368 | 14728 (71.8×) |
| lambda | 1415 | 176 (1.3×) | 10880 | 12652 (92.4×) |
| string | 1122 | 1236 (3.3×) | 5634 | 5856 (15.9×) |

* Native `list` -43 %, `lambda` -88 %. The other native rows move by up to 10 % in both directions; for `fib` it is known to be the place of the function (below), `string` (+10 %) was not looked into.
* The VM rows are within its layout of the machine code (up to 17 %, below); `lambda` (+16 %) is the largest move, and Teil 8 found no more instructions for it. `list` in the VM is still the slowest row.

### Run times after Teil 10 and the typing rules (26 Dec 2026)

All programs of the comparison again, before and after Teil 9 (`[RawAdd]`), Teil 10 and the rules of typing that came with them (checked arithmetic for `!` and `+=`, the common type of `?:`, fields that are
`defined`). CPU time in ms, minimum of 5 runs (VM: 2), a quiet machine; the two states were measured some hours apart. The factor is against C (gcc -O2) of the same run.

| Program | C | native before | native now | factor | VM before | VM now | factor |
|---|---:|---:|---:|---:|---:|---:|---:|
| fib | 179 | 535 | 496 | 2.8 | 26326 | 28860 | 161 |
| loop | 183 | 193 | 183 | 1.0 | 10670 | 11905 | 65.1 |
| float | 236 | 234 | 235 | 1.0 | 2978 | 3289 | 13.9 |
| array | 118 | 423 | 434 | 3.7 | 24558 | 26399 | 224 |
| list | 86 | 1770 | 1270 | 14.8 | 29576 | 10547 | 123 |
| alloc | 291 | 758 | 724 | 2.5 | 8735 | 9380 | 32.2 |
| method | 216 | 215 | 218 | 1.0 | 14728 | 14363 | 66.5 |
| lambda | 151 | 176 | 176 | 1.2 | 12652 | 11280 | 74.7 |
| string | 381 | 1236 | 1127 | 3.0 | 5856 | 5612 | 14.7 |

* `list` is the one that changed: 2.8 times as fast in the VM, 1.4 times natively.
* Five programs take 7 to 12 % more time in the VM (fib, loop, float, array, alloc), three take less. The instructions did not grow (callgrind, small sizes, in millions: fib 33.5 -> 33.4, loop 151.0 -> 149.8,
  float 106.2 -> 106.7, array 341.3 -> 338.2, alloc 119.3 -> 118.2). So it is not more work; the layout of the machine code (Teil 8) is the likely reason, it was not examined further here.

### Teil 8 (25 Dec 2026): a `List<any>` of numbers, calls of lambdas

Measured like Teil 7. `list`, `lambda` = the programs of the comparison with 100 000 elements x 8 and 100 000 calls; `mlist` = the list in a method, `plist` = as a parameter (`List<any> l`); `luntyped`, `ltyped`,
`lparam`, `lfield`, `lcapt` = the lambda in a method without types, as an `int lambda<int, int>`, as a parameter, in a field, with a captured variable; `lambdafn` = `func (int a, int b)` in a method.

**Where the 460 instructions per element of `list` went** (native, before): the body of `Add` 186 (stack trace frame, two scope lists, the type argument, the chain of `is of` with a `Value` per answer, the
generic read of `length` and the generic store, three scopes left), the loops of the main program 173 (of which 36 to leave scopes and to hand over owners, 11 the `+`), copying the array when it grows 42, filling the
new one 32, freeing the old one 28. **Of the 190 per call of `lambda`**: 120 in the lambda (stack guard, two scope lists, frame, the owner of the result, `+`), 65 at the call (the arguments as an array, four tests, the
owner of the result three times).

1. *The runtime fills, copies and frees arrays in blocks* (`undefFill`, `valuesMove`, `releaseAll`): 64 values without a string or a lambda among them are moved and freed without a look at each one. This is
   shared with the VM. `list` 460 -> 413.
2. *Copies for numbers* ([NATIVE_BACKEND](spec/NATIVE_BACKEND.md) "Kopien für Zahlen"): a method or lambda called with plain numbers gets a copy whose parameters are C numbers. In it `value is of int` is known, what
   an object would need is not generated, and a number has no owner. A small copy with one or two callers becomes part of them (gcc does not do this in the main program, which runs only once). `foreach` over an array
   and `v = v + w` where both are plain ints make no temporaries. `list` 413 -> 227.
3. *A lambda whose literal is known is called directly*: the generator keeps which literal a variable, a parameter or a field was given. The call tests once that it is this lambda, that it is alive and that it is bound to no
   object, and calls its copy for numbers. If the guess is wrong, the call goes the old way.
4. *VM: the type argument of an object of the declaring class itself* is read at once, without the way through its base classes (`vmTypeArgOfAt`): `Add` asks twice per element. -3 to -4 %.

**Instructions (callgrind, millions), Teil 8: before -> after.**

| Program | item | native | VM |
|---|---|---:|---:|
| list | 1, 2, 4 | 367.8 -> **181.5** | 3804 -> 3657 |
| mlist | 1, 2, 4 | 363.8 -> **175.9** | 3886 -> 3739 |
| plist | 1, 2, 4 | 320.6 -> **181.5** | 3841 -> 3694 |
| listint | | 153.4 -> 156.6 | 3280 -> 3221 |
| listparam | | 208.6 -> 207.0 | 3274 -> 3215 |
| lambda | 3 | 19.0 -> **3.1** | 159.3 -> 159.7 |
| luntyped | 3 | 19.1 -> **2.9** | 159.8 -> 160.2 |
| ltyped | 3 | 15.2 -> **2.9** | 183.2 -> 183.6 |
| lparam | 3 | 15.0 -> **5.1** | 183.2 -> 183.6 |
| lfield | 3 | 23.0 -> **6.8** | 193.1 -> 193.5 |
| lcapt | 2, 3 | 17.8 -> **9.6** | 162.8 -> 163.3 |
| lambdafn | 3 | 13.1 -> **2.9** | 176.4 -> 176.8 |

(The 0.4 more of the VM in the lambda programs come once per program, from the larger prelude of the same day.)

**CPU time in ms, native** (sizes of the comparison, minimum of 3 runs in turns, a loaded machine; tcc and `-O0` with a quarter of the work):

| | gcc -O2 | gcc -O0 | tcc |
|---|---:|---:|---:|
| fib | 455 -> 607 (see below) | | |
| loop | 177 -> 185 | 173 -> 170 | 184 -> 189 |
| float | 221 -> 219 | | |
| array | 434 -> 422 | 503 -> 511 | 2049 -> 2079 |
| list | 2792 -> **1720** | 2766 -> **1864** | 6511 -> **4233** |
| alloc | 839 -> 714 | | |
| method | 200 -> 211 | 419 -> 382 | 886 -> 577 |
| lambda | 1336 -> **170** | 1008 -> **308** | 2259 -> **859** |
| string | 1080 -> 1126 | | |

* `lambda` takes about 1.2 times the time of C (139 ms, table above), it was 10 times. `list` still takes about 20 times the time of C (84 ms).
* `fib` runs the same C function and the same number of instructions before and after (6292.46 million). The time depends only on where the linker puts the function: with `-falign-functions=32` both programs take 555 ms, with
  the default alignment 495 and 655.
* A program that prints one line is as large as before (108 808 bytes) and takes as long to build (3.3 s); `list` has the same size too.

* The VM runs the other programs with the same number of instructions (`method` +0.2 %). Built the usual way its times move by up to 17 % in both directions with the layout of the machine code; with functions and loops
  aligned (`-falign-functions=64 -falign-loops=32`) they are, before -> after, `lambda` 947 -> 929 ms, `method` 1268 -> 1241, `loop` 893 -> 882, `string` 557 -> 518, `list` 2573 -> 2471 (a tenth of the work, minimum of 5).

**What is left of `list`** (227 per element): 178 in the main program, where the C compiler puts everything together - the call (alive, which type argument), `Add` (frame, the array alive, bounds, store), `foreach` with
the `+` -, and 49 for growing: filling, copying and freeing the arrays.
About a quarter of the time is memory, not instructions: with 80 000 lists of 1000 elements instead of 80 of a million the same work takes 1300 instead of 1876 ms.

**Tried and left out**

* A growing array that is only filled behind what is copied into it: it needs a new native function of the runtime, which the prelude would call - a table entry and a feature level. It would save the filling (8
  instructions per element) and one of the passes over the memory.
* `Add` as an operation of its own in both engines (an attribute on the method, like `[RawList]`): left out here because it changes the language. It was decided and built later the same day: Teil 9, with
  measured numbers in place of the estimate that stood here.
* The copy with `Value` parameters whose kind is known: gcc takes the head of a `Value` apart and puts it together again at every call, so the parameters
  became C numbers.
* Putting `Add<int>` of a `List<int>` into its callers in the same way: not done, every place that adds would carry it three times (`int`, `float`, `any`).
* `v = v + w` in place for floats: not built, only ints are.

### Teil 9 (25 Dec 2026): `[RawAdd]`, the runtime appends

`List.Add` carries the attribute `[RawAdd]` ([SPEC](spec/SPEC.md) 8.5): a number, a `bool`, a string or `undefined` that fits the array goes behind the last element without the body of `Add`, while there is room.
Measured like Teil 8: callgrind, before = the state of Teil 8. The programs `add ...` are 8 lists of 100 000 elements, filled in a method with one constant (`l.Add(3)`); the table has a loop, the call and
the growing of the array, no `foreach`. `list`, `listint`, `listfn`, `listparam` as before, 100 000 x 8 with a `foreach`.

**Instructions in millions, before -> after** (800 000 elements each: divide by 0.8 for instructions per element)

| Program | native | VM |
|---|---:|---:|
| list | 181.5 -> 171.9 | 3647 -> **1390** |
| listint | 156.6 -> 145.4 | 3223 -> **1521** |
| listfn | 156.6 -> 140.6 | |
| listparam | 207.0 -> 190.2 | 3216 -> **1513** |
| add an int, `List<int>` | 116.6 -> 107.0 | 2442 -> **742** |
| add an int, `List<any>` | 127.3 -> 126.5 | 2951 -> **690** |
| add a float, `List<float>` | 111.0 -> 103.0 | 2471 -> **726** |
| add a bool, `List<bool>` | 163.3 -> 146.5 | 3609 -> **868** |
| add a string, `List<string>` | 862.0 -> **565.2** | 5695 -> **1175** |
| add a string, `List<any>` | 419.5 -> **294.8** | 4237 -> **853** |
| add `undefined`, `List<int>` | 487.8 -> **171.1** | 4119 -> **753** |
| add `3cm`, `List<int:cm>` | 191.1 -> 179.9 | 3760 -> **758** |
| add 3, `List<byte>` | 319.8 -> **175.9** | 3574 -> **931** |
| add an array, `List<any>` (the body runs) | 406.3 -> 407.9 | 4566 -> 4599 |

**CPU time in ms** (minimum of 3 runs in turns, a loaded machine; native: the sizes of the comparison, `add a string` 400 lists of 100 000; VM: `list`, `listint` 100 000 x 80, the others smaller)

| | native | VM |
|---|---:|---:|
| list | 1679 -> 1641 | 2808 -> **915** |
| listint | 1054 -> 1025 | 2383 -> **968** |
| add a string | 2849 -> **2036** | |
| fib | 256 -> 253 | 215 -> 214 |
| loop | | 1060 -> 1062 |
| array | 569 -> 515 | 1184 -> 1101 |
| method | 216 -> 215 | 666 -> 638 |
| string | 638 -> 647 | |

* **VM**: `list` takes a third of the time and 38 % of the instructions. What is left, about 1740 instructions per element, is the bytecode of the loops and of the call. The programs without lists run the same
  number of instructions as before (between -0.3 and +0.2 %): `vmPushCall` asks one byte of the function in place of the number of its specializations.
* **Native**: less than was hoped. The estimate said about 60 instead of 227 instructions per element of `list`; it is 215. The 227 are the whole program, not `Add` alone: about 105 are the `foreach` with
  the `+`, about 45 the growing of the array, and neither changes. The loop that adds went from about 68 to 57, because the copies for numbers of Teil 8 had already removed most of the body. Where they do not
  apply - strings, `undefined`, a `List<byte>` - the gain is a third to two thirds.
* An element with an owner pays for the question in front of the body: 0.4 % natively, 0.7 % in the VM.

### Teil 10 (26 Dec 2026): a number is added at the place of the call, arrays without strings

The question after Teil 9 was why a plain access needs more than one or two handfuls of instructions. Most of them were questions with an answer that is known: whether an element is a string (asked again
at every copy and at every release of an array), whether the list is alive and which type argument it has (asked up to three times per `Add`).

1. *An array knows that it never held a string or a lambda* (`F_PLAIN`, [NATIVE_BACKEND](spec/NATIVE_BACKEND.md)): it is copied, freed and added to without a look at its elements. Shared with the VM.
2. *`Add` of a number, `l[i]` and `l.Count` run at the place of the call* where the method is called directly anyway. The old call stays behind it for every other case.
3. *A list the function made itself* (`new List<...>()` in a variable) has known type arguments: no test, and only the version of `Add` that fits is generated.
4. *Arrays of strings and of objects*: `new string[n]` is not converted element by element, and an array that holds strings is no longer scanned before it is copied or released.

**Native instructions per element** (callgrind, 8 lists of 100 000, the whole program; `foreach` and `l[i]` include the adding before them. The large `memcpy` of glibc is set not to use `rep movsb`, which
valgrind counts per byte; so the numbers before are lower than those of Teil 9 where arrays are packed)

| | add | add + `foreach` | add + `l[i]` up to `l.Count` |
|---|---:|---:|---:|
| `List<any>`, numbers | 117.1 -> **44.6** | 212.9 -> **119.6** | 355.1 -> **130.7** |
| `List<int>` | 109.8 -> **50.8** | 154.8 -> **91.8** | 211.8 -> **101.8** |
| `List<float>` | 108.8 -> **48.8** | 176.8 -> **105.8** | 201.8 -> **100.8** |
| `List<string>` | 693.0 -> **417.3** | 899.8 -> **570.2** | 1136.8 -> **651.2** |
| `List<Node>` | 1070.5 -> **820.7** | 1236.3 -> **877.6** | 1441.3 -> **924.6** |
| `List<any>` in the main program | 110.1 -> **46.6** | 214.9 -> **129.6** | 355.1 -> **148.7** |

* The loop that adds to a `List<any>` is 33 instructions per element, with the counter of the loop and the line for the stack trace: alive 3, the array and its place 14, store and count 8. The other 14 are the growing.
* A string is still a counted value (taken once for the list, once more at every growth, let go at the end), and an object has an owner: there the fast way ends at the body of `Add`.
* A `foreach` over a list and the locals it fills were not touched; the gain in that column is the adding, and the test for the type of a list made in the function.

**The programs of the comparison** (millions of instructions, small sizes: `list*` 100 000 x 8; CPU time in ms with the full sizes, minimum of 5 runs in turns, a loaded machine)

| Program | native, instructions | native, ms | VM, instructions |
|---|---:|---:|---:|
| fib | 12.50 -> 12.50 | 547 -> 547 | 760.7 -> 759.2 |
| loop | 28.43 -> 28.43 | 196 -> 188 | 1442.8 -> 1434.8 |
| float | 4.83 -> 4.83 | 231 -> 232 | 404.0 -> 401.6 |
| array | 80.83 -> 80.83 | 415 -> 439 | 3343.0 -> 3327.0 |
| list | 193.5 -> **111.0** | 1901 -> **1231** | 1394.4 -> 1365.4 |
| alloc | 121.6 -> 121.9 | 727 -> 665 | 1123.6 -> 1125.7 |
| method | 13.43 -> 13.43 | 210 -> 208 | 1901.8 -> 1910.8 |
| lambda | 29.43 -> 29.43 | 165 -> 163 | 1540.8 -> 1536.8 |
| string | 155.4 -> 155.4 | 1176 -> 1119 | 780.3 -> 778.7 |
| listint | 138.2 -> **80.6** | 1022 -> **695** | 1531.2 -> 1532.0 |
| listfn | 134.2 -> **77.4** | | |
| listparam | 183.8 -> **135.0** | | 1523.2 -> 1524.0 |

`list` built with gcc `-O0`: 5279 -> 3815 ms, with tcc 10991 -> 7286 ms.

* **VM**: next to nothing. It has no place of the call to put things at; what is left there is the bytecode of the loop and of the call. `list` gets the copying without the scan (-2 %). Built the usual way `list` and
  `listint` take 9 to 10 % *more* time (899 -> 986 and 983 -> 1086 ms, 100 000 x 80); with functions and loops aligned they take the same (888 -> 902 and 1015 -> 1017), so it is the layout of the machine code (Teil 8).
* **Size**: a program without a list is as large as before (`hello` 108 808 bytes). With lists it gets smaller, because the versions of `Add` that cannot be meant are gone: `list` 243 976 -> 223 496, `listint`
  223 496 -> 215 304, a program with windows 9 051 504 -> 9 043 312. With `--optimize size`, the
  setting of the small targets, `Add` and `l[i]` stay calls: the runtime grows by 100 to 140 bytes (`hello` 59 891 -> 59 995 bytes of code), `list` shrinks from 155 264 to 147 910, and its C for `dos16` by 13 %.

**Tried and left out, or not gained**

* A list that comes as a parameter (`listparam`) or lies in a field: its type argument is still tested once per access, and the other versions of `Add` stay behind the fast way.
* A new array is still filled with `undefined`, also the part that is copied over right after (7 instructions per element): it needs a new native function of the runtime, as in Teil 8.
* Instructions are not all of the time: `list` has 43 % fewer and takes 35 % less time.

### Teil 11 (26 Dec 2026): the VM

The question was where a VM that is 50 times slower than native spends its time. Before = `e79ccfc0`. The programs of `tests/bench` in small sizes and six more that look like real code: `lex` (a scanner over a text),
`orders` (objects, lists, properties, texts), `nbody` (fields of `float`), `coll` (`List`, `Dictionary`, `foreach`, properties), `typed` (typed locals, arrays, interface calls), `listint`. No language rule and no byte of a `.fbc` changed.

**Instructions (callgrind, millions, without the start-up; `-m RELEASE`, gcc 13 `-O2`).** The factor is VM / native.

| Program | native | VM before | VM now | less | factor before | factor now |
|---|---:|---:|---:|---:|---:|---:|
| fib | 0.3 | 25.8 | 12.7 | 51 % | 97 | 47.6 |
| alloc | 6.4 | 70.8 | 41.0 | 42 % | 11 | 6.4 |
| array | 1.7 | 64.3 | 34.7 | 46 % | 37 | 20.0 |
| float | 2.2 | 180.8 | 109.0 | 40 % | 82 | 49.5 |
| lambda | 1.6 | 91.6 | 49.0 | 46 % | 56 | 30.1 |
| list | 6.3 | 70.2 | 43.3 | 38 % | 11 | 6.8 |
| listint | 4.4 | 77.4 | 49.2 | 36 % | 18 | 11.2 |
| loop | 4.2 | 214.8 | 103.2 | 52 % | 51 | 24.6 |
| method | 0.7 | 168.8 | 78.5 | 54 % | 240 | 111.6 |
| string | 4.6 | 39.3 | 30.8 | 22 % | 9 | 6.7 |
| lex | 6.5 | 61.4 | 39.2 | 36 % | 10 | 6.1 |
| orders | 10.9 | 105.7 | 72.1 | 32 % | 10 | 6.6 |
| nbody | 4.0 | 110.9 | 60.0 | 46 % | 28 | 15.1 |
| coll | 18.4 | 375.9 | 142.7 | 62 % | 20 | 7.8 |
| typed | 8.7 | 295.2 | 177.1 | 40 % | 34 | 20.4 |

**CPU time** of the comparison at the top (`tests/bench/compare`, its sizes; ms incl. start-up, minimum of 2 runs, load 8 on 4 cores, so only the relations count). The factor is VM / native.

| Program | native | VM before | VM now | less | factor before | factor now |
|---|---:|---:|---:|---:|---:|---:|
| fib | 544 | 27182 | 12419 | 54 % | 50.0 | 22.8 |
| loop | 204 | 10575 | 4797 | 55 % | 51.8 | 23.5 |
| float | 233 | 2714 | 1545 | 43 % | 11.7 | 6.6 |
| array | 457 | 22934 | 12013 | 48 % | 50.1 | 26.3 |
| list | 1219 | 9788 | 5976 | 39 % | 8.0 | 4.9 |
| alloc | 755 | 7982 | 4342 | 46 % | 10.6 | 5.7 |
| method | 251 | 11707 | 4514 | 61 % | 46.7 | 18.0 |
| lambda | 178 | 11822 | 5438 | 54 % | 66.4 | 30.5 |
| string | 1174 | 5834 | 4157 | 29 % | 5.0 | 3.5 |

A program with windows (25 rounds of a combo box, a dialog and an editor painted headless) needs 1307 -> 896 million instructions; more than 200 of them are the native drawing library.

**Where it went before**

* About 40 instructions per opcode: `loop` took 716 per round over 18 opcodes, finding the next one 28 %, a scope for the body opened and closed about 80, the rest kind and unit tests of numbers.
* A call (`fib`) about 1180: the frame, a scope with two lists of what it owns, the guards of the parameters, the way back.
* `o.Name` of a property built the text `get_Name`, interned it and searched the class, each time. `l[i]` and `new` searched too. The UI program still spent a fifth of its instructions on looking for the fields of its large classes when
  all other steps were in.
* Most executed: `LoadLocal` (11 to 32 %), `ReleaseTemps` (7 to 17 %), `LoadConst`, `LoadThis` and `GetField` in object code.

**What was built**, one commit each, in per cent of instructions against the step before:

| Step | fib | loop | array | list | method | orders | coll | typed |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| scopes open and close with a few stores | -5 | -5 | -5 | -7 | -5 | -2 | -2 | -5 |
| a table of labels, plain numbers recognised with one compare | -3 | -25 | -15 | -12 | -3 | -2 | -3 | -21 |
| the usual call and return | -33 | -3 | -3 | -8 | -28 | -12 | -10 | -3 |
| caches for getters, setters, `operator[]`, `new`, `base()`, static fields | -6 | +4 | +1 | +1 | +5 | -7 | -21 | +3 |
| joined instructions | -13 | -31 | -25 | -16 | -25 | -6 | -8 | -18 |
| type arguments and specializations looked up once | -2 | -3 | -2 | -2 | -11 | -8 | -36 | -3 |
| `&` `|` `^`, `array.length`, setters and `operator[]=` as usual calls | +2 | +2 | -5 | +1 | +2 | -1 | -4 | +4 |
| the fields of a class in a table of the last answers | -2 | -3 | -2 | -2 | -2 | -0 | -1 | -2 |

The ways are described in [VM_C.md](spec/VM_C.md#der-sprung-zum-nächsten-befehl). Where a step shows `+`, the program does not use what the step is for; the likely reason is that the compiler places the registers
of the big function `vmRun` differently, it was not examined.

**Size and memory** (linux-x64; text): `-O2` 1 057 744 -> 1 109 230 bytes (+5 %), `-Os` 686 284 -> 722 236 (+5 %), `-Os -DFIRE_VM_SMALL` 712 876 (+4 %), tcc 1 222 964 -> 1 290 860. Tables in RAM +43 KB, with `FIRE_VM_SMALL` +1 KB.
A frame, a scope and a class are as large as before, a method takes 24 bytes more, the C stack of `vmRun` 4016 instead of 3760 bytes.

**Tried and left out**: `-fno-gcse` and `-fno-crossjumping` for the loop, often named for interpreters with a table of labels: no difference.

**What is left**

* `fib` and `method` are the furthest from native code, because there native code is a handful of instructions: about 580 per call in the VM, about 350 of them for the frame and its scope.
* The body of a loop is a scope with its own lists (about 40 instructions per round) even when it declares only numbers. Done since, without an opcode: Teil 12.
* Every value has 16 bytes, goes over the stack in memory and is asked for its kind. Opcodes with fixed types and registers (forge knows the types of typed locals) would take away the most of what is left (not measured);
  that is a second form of the bytecode, not a further step of this kind.
* A JIT would remove the dispatch and the stack too, and bring typed loops near to native code. It costs machine code per processor, memory that may be executed (not on every target), and a second place for every rule of the language.

### Teil 12 (26 Dec 2026): blocks that own nothing in the VM

Every block was a scope with its own lists of what it owns, also the body of a loop that declares only numbers. Now most blocks do without
([VM_C.md](spec/VM_C.md#blöcke-ohne-eigenen-scope)). Before = `a156020f`, the VM of Teil 11.

**Why in the VM and not as an opcode.** forge can prove that a block owns nothing only from declarations. `any x = f(i)` and the element of a list of `any` stay open, and a block with one such line would have to stay a scope.
The VM sees the value: a flat block gets a list only when it takes over an object. Counted over one run of each program:

| Program | blocks entered with a scope | flat blocks entered | values that could have needed an owner | lists really made |
|---|---:|---:|---:|---:|
| ui (editor, text area, button; 25 keys, headless) | 178 | 415 422 | 25 187 | 0 |
| typed | 0 | 128 832 | 20 004 | 0 |
| nbody | 3 601 | 27 600 | 18 001 | 0 |
| orders | 9 589 | 20 475 | 9 283 | 0 |
| coll | 283 011 | 355 963 | 87 | 0 |
| mixed (`any` that sometimes holds a new object) | 0 | 62 602 | 5 401 | 401 |
| lex (a new object from a call in every round) | 5 | 22 889 | 3 689 | 3 684 |

The proof was not built, so there is no time of it to compare with. The way in the VM also needs no new opcode, no feature level and no change in forge or in native code.

**Instructions (callgrind, millions, without the start-up; `-m RELEASE`, gcc 13 `-O2`).** The small programs were written anew or have other sizes than in Teil 11: compare only within a row.

| Program | before | now | less |
|---|---:|---:|---:|
| loop | 504.0 | 433.5 | 14 % |
| typed | 95.5 | 82.3 | 14 % |
| array | 432.7 | 372.2 | 14 % |
| nbody | 37.1 | 32.1 | 13 % |
| float | 322.2 | 289.8 | 10 % |
| list | 43.1 | 39.5 | 8 % |
| coll | 305.0 | 282.3 | 7 % |
| orders | 31.6 | 29.8 | 6 % |
| method | 194.0 | 185.3 | 4 % |
| lambda | 161.8 | 155.8 | 4 % |
| fib | 53.6 | 52.0 | 3 % |
| mixed | 69.2 | 68.0 | 2 % |
| lex | 42.3 | 42.4 | 0 % |
| string | 127.6 | 128.3 | -1 % |
| alloc | 122.4 | 124.6 | -2 % |
| ui (with the start-up and the native drawing) | 1205.7 | 1189.2 | 1 % |

**CPU time**, ms, minimum. The nine of `tests/bench/compare` at their full sizes (3 runs, load 10 to 21 on 4 cores) hardly move; a difference of 5 % is noise here. Four of them ran a second time (5 runs, load 8 to 13): loop 4984 -> 4945,
method 4797 -> 4843, alloc 4482 -> 4649, string 4514 -> 4330.

| Program | before | now |
|---|---:|---:|
| fib | 11610 | 11580 |
| loop | 4660 | 4940 |
| float | 1550 | 1570 |
| array | 12140 | 12080 |
| list | 5860 | 5600 |
| alloc | 4320 | 4540 |
| method | 4360 | 4590 |
| lambda | 5290 | 5310 |
| string | 4070 | 4120 |

The programs with typed local variables in functions gain (longer runs of the programs above, 5 runs, load 8 to 9; `blocks` is a loop with `if` and nested blocks that hold only numbers):

| Program | before | now | less |
|---|---:|---:|---:|
| blocks | 545 | 447 | 18 % |
| typed | 409 | 340 | 17 % |
| nbody | 188 | 162 | 14 % |
| coll | 284 | 252 | 11 % |
| orders | 58 | 53 | 9 % |
| mixed | 305 | 303 | 1 % |
| lex | 175 | 176 | 0 % |

* The nine programs loop at the top level with a body of one or two lines. `loop` and `array` need 14 % fewer instructions there and still take the same time. Why was not examined.
* `alloc` makes an object in every round. Its block keeps its scope, and the few new tests cost it 2 %.
* Joining the new instructions with their neighbours was left out: entering a flat block takes about 4 instructions, leaving one about 9, of 289 for a round of `loop`.

**Size** (linux-x64, text): `-O2` 1 109 230 -> 1 122 366 bytes, `-Os` 722 236 -> 727 116, `-Os -DFIRE_VM_SMALL` 712 876 -> 712 812 (nothing of it is in there). A function with flat blocks keeps 4 bytes per byte of its code: 311 KB for the ui program.

**What is left**: the block that holds the variable of a `foreach`, and blocks directly at the top level of the program (a `while` there), are still scopes.

### Causes (first written as hypotheses, 12 Dec; profiled 13 Dec - see the section above)

1. **Untyped top-level `var`s are dynamic values.** The benchmark sources (as in `tests/bench`) declare `var a = new int[n]`, `var total = 0` at the top level, so they are
   program globals holding the dynamic `Value`. The C that `forge native` generates for the `array` loop (read from `fire_program.c`) does, for each element, `poolMark()`, a generic
   `aset_g`/`aget_g`, the generic `ov__x002B` for `total + a[i]`, `claimToListP`/`hoistFromP`, `retainP`/`releaseP` on the global and `leave()` of two scopes - no C `int64_t` add.
   A control experiment (one run, not in the tables): the same `array` loop written as a static method with `int a[]`, `int total` and `int` loop variables runs native in **0.92 s instead of 4.9 s**
   (8x C instead of 44x), and in the VM in 36.5 s instead of 26 s (the VM got *slower*). So about 5x of the native `array` gap is typing/globals, the other 8x is the remaining per-access overhead
   (handle/generation check of the array, `FIRE_UW` unwind checks, `TF.line` bookkeeping for stack traces, ownership scopes). This also explains why `loop`/`float`/`method` are near C:
   the generator infers `int`/`float`/field types there and emits plain C arithmetic (`FireInt`).
2. **`list` is a fire class (prelude)**, holding `any` values; each `Add` is a call with ownership transfer (`claimToList`, retain) and `foreach` goes through the enumerator protocol. Java's
   `ArrayList<Long>` (boxed, 102x, with 4.5 s of GC threads on top) and C#'s `List<long>` (12x) show the cost range of lists; fire native is at the boxed-Java level, the VM 8x worse still.
3. **`lambda` and `fib`:** every call of a lambda or method opens a scope (`one scope per call`, stack-trace frame `FIRE_TF_ENTER`, argument/return `Value` boxing, `FIRE_UW` after the call).
   Native `fib` costs about 4x C per call; the untyped `func (a, b)` lambda goes through the dynamic `Value` call path (20x).
4. **The VM** is a bytecode interpreter over the same dynamic `Value` (with units, `defined` checks, reference counting for ownership) with a scope per call and no specialisation; per
   simple operation it needs about 50-100 ns (`loop`: 65 ns/iteration, 5 ops), where CPython needs about 47 ns/iteration for the same loop. `method` (CallMethod + GetField/SetField, 240 ns/call) and
   `list` are its worst cases.
5. **Not fire's fault, but in the table:** Java's `list` result is dominated by boxing and GC (9.8 s CPU, 4.5 s wall); Node's `string` is a rope (no copies); CPython's `text + "ab"` appends in place.

### Not done (larger, or they touch semantics) - proposals

(Status after Teil 2, 13 Dec 2026: 1 done, 2 done as far as the prelude allows, 3 done in part - see the section above. Later: `foreach` and `Add` of `List` in Teil 7, 9 and 10,
the direct call of a lambda whose literal is known in Teil 8.)

1. ~~**Typed top-level `var`s from their initialiser**~~ - done: `var a = new int[n]` is a typed array for good (a deliberate change of the language, SPEC 3.1/8.4.2), the globals that only `<main>` uses are C variables.
   No escape analysis was needed because the array no longer is open.
2. **`foreach` and `Add` of `List`**: the enumerator reads the array itself (`-D listgeneric` keeps the old one); the number path for `Add` brought nothing (the head of the generic function costs, not the chain),
   the stack-trace frames did not change in any test.
3. **Calls of lambdas and methods**: the `holdTemp` of a global that no other function writes is gone, `callLamU` is inline. Not done: the direct call of a once-assigned lambda (12 of 228 instructions) and
   the merge of the `g_unwind` test into the stack guard for `fib` (needs a sticky state after the guard has tripped; see above).

### Caveats on this measurement

* Minima under a load of about 3 on 4 CPUs; a quiet machine would make everything a little faster and the ratios a little tighter, but not change the order of magnitude.
* The fire sources deliberately stay as in `tests/bench` (untyped globals). A typed version of each benchmark would move `fire-native` closer to C on `array`, `alloc`, `lambda` (not measured here except
  the one control experiment above); the point of this document is what the benchmarks of the repository measure.
* Java/C#/Node results include JIT warm-up inside the loop and, in CPU time, the compiler and GC threads.
* No claims beyond these nine programs.
