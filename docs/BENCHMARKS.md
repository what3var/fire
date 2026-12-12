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

### Causes (hypotheses, not profiled to the end)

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

### Caveats on this measurement

* Minima under a load of about 3 on 4 CPUs; a quiet machine would make everything a little faster and the ratios a little tighter, but not change the order of magnitude.
* The fire sources deliberately stay as in `tests/bench` (untyped globals). A typed version of each benchmark would move `fire-native` closer to C on `array`, `alloc`, `lambda` (not measured here except
  the one control experiment above); the point of this document is what the benchmarks of the repository measure.
* Java/C#/Node results include JIT warm-up inside the loop and, in CPU time, the compiler and GC threads.
* No claims beyond these nine programs.
