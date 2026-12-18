# Cross-language comparison benchmark

Nine small programs (the ones of `tests/bench/*.fire`: `fib`, `loop`, `float`, `array`, `list`, `alloc`, `method`, `lambda`, `string`), each written the same way in
C, Rust, Java, C#, JavaScript (Node), Python, Ruby, PHP and fire (run in the VM and built natively). The results of one measurement are in
[docs/BENCHMARKS.md](../../../docs/BENCHMARKS.md).

## Layout

| Path | What |
| --- | --- |
| `src/<lang>/<bench>.<ext>` | one source per language and benchmark (`c`, `rs`, `java`, `cs`, `js`, `py`, `rb`, `php`, `fire`); Java classes are called `Fib_`, `Loop_`, ... (`Float`, `List` would clash with `java.lang`/`java.util`); `hello.*` is the empty program for the start-up time |
| `sizes.conf` | the problem size of each benchmark: `@N@` and `@M@` in every source are replaced by it, so all languages do the same amount of work |
| `run.sh` | builds, runs, checks, writes the tables |
| `results/` | `raw.tsv` (per benchmark and language: status, checksum, CPU ms, core-loop us), `table.md`, `env.txt` (date and load); written by `run.sh` |
| `build/` | build products (git-ignored) |

## Start

```
tests/bench/compare/run.sh                       # everything, 5 runs each (3 for py rb php fire-vm)
tests/bench/compare/run.sh -b "fib loop" -l "c rs fire-native" -r 3
tests/bench/compare/run.sh --report-only         # only the tables from results/raw.tsv
```

For the fire columns `run.sh` needs a dist: `FIRE_DIST=<folder>` or `--dist`, else `out/spark` (the folder of `make` or `build.bat`, [BUILDING](../../../docs/BUILDING.md)), else `src/ember/bin/dist`, else it builds one into `build/dist` with
`native/forge/package-dist.sh` (4-5 minutes). The VM runs `forge bytecode x.fire -m RELEASE` + `fire x.fbc`, the native program is
`forge build x.fire --engine native -m RELEASE --toolchain gcc` (gcc -O2 by the toolchain of forge; `forge build` alone would take TinyCC when it is installed - it is the recommended toolchain for builds -, `FIRE_BENCH_TOOLCHAIN=tcc` measures that one). Two more columns measure the same generated C with another C compiler, only when named with `-l`: `fire-native-O0` (forge's gcc toolchain with `-O0`, from [gcc-O0.native.json](gcc-O0.native.json) via `--config`) and `fire-native-tcc` (`--toolchain tcc`); the reference of their factors stays C with `gcc -O2` - e.g. `run.sh -l "c fire-native fire-native-O0 fire-native-tcc"`. Needed on the `PATH`: gcc, rustc, javac/java, dotnet (10), node, python3,
ruby, php. `FIRE_BUILD_JOBS` is set to 1 unless given. A language that is missing is skipped.

## Method

* **Same algorithm, same size, same result.** Every program prints its checksum as the first line; `run.sh` compares it with the one of C. A cell with another
  result is shown as `WRONG` and does not count (none did in the published run). Integers are 64 bit everywhere (fire's `int` is 64 bit by default).
* **CPU time, not wall time.** Other processes use the machine, so each run is timed with the `times` builtin of bash: user+sys of the child, with all its threads
  (JIT, GC and compiler threads of Java, .NET and Node are included, which is why they can exceed the wall time). Per benchmark and language the **minimum** of the runs
  is taken (5; 3 for the slow ones: Python, Ruby, PHP, the fire VM). The minimum is the run least disturbed by the load; it is not an average.
* **Two numbers.** *Total* is the CPU time of the whole process, including start-up (runtime start, JIT warm-up, the VM loading the program). *Core loop* is
  measured **inside** the program around the work (monotonic wall clock of the language: `clock_gettime`, `perf_counter_ns`, `hrtime`, `System.nanoTime`,
  `Stopwatch`, `Instant`, fire's `DateTime.UtcNow`), printed as `kernel_us=`; it needs no start-up, but it is wall time (the minimum of the runs again), and for the
  JIT languages it includes the warm-up of the loop itself. The empty program (`hello`) gives the start-up of each language by itself.
* **Factor** is relative to C (gcc -O2, `-lm`), per column in the same row.
* Compile time is not part of any number. Compile flags: `gcc -O2`, `rustc -O`, `javac` + `java` (default JVM, G1), `dotnet build -c Release` (tiered JIT, default),
  `node`, `python3`, `ruby`, `php` (no JIT, no opcache for the CLI - the defaults), fire `-m RELEASE`.

## Limits (read before quoting a number)

* **Measured under load** (see `results/env.txt` / the doc): two other builds ran on the machine (4 vCPU), the numbers are minima over a few runs and still vary by some percent.
  CPU time hides part of the disturbance (a shared cache, a shared core with another hyper-thread, a VM host) but not all of it.
* **Micro-benchmarks.** Each tests one thing in a loop, with a result that is consumed. They say nothing about whole programs, memory use or latency.
* **Optimiser tricks are fought, not eliminated.** In C an `asm` barrier keeps the size out of constant folding, `malloc` results and the function pointers
  of `lambda` are hidden from the optimiser, `method` calls are `noinline` (Rust: `#[inline(never)]`, `black_box`). Java, C# and V8 are free to inline,
  to remove the allocation of `alloc` (escape analysis) or to hoist the string work of `string` out of the loop - that is a property of those systems, but it means
  such a column measures "what the JIT can remove" more than allocation or call cost.
* **Not the same thing under the same name.** `array`: JS uses a `Float64Array`, the others native 64-bit integer arrays. `list`: C and Rust a growable array of `i64`,
  Java `ArrayList<Long>` (boxed), the others their dynamic array; fire's `List` is the prelude class (a list of `any`). `string`: `text = text + "ab"` copies the text
  each time in C, Rust (`format!`), Java, C#, PHP and Ruby; CPython does it in place (reference count 1) and V8 builds a rope, so those two do far less work.
  In C `IndexOf` is `strchr`, `Substring` a `malloc`+`memcpy`; the compiler may still hoist loop-invariant calls.
  `lambda`: a function pointer in C, `Box<dyn Fn>` in Rust, a delegate/lambda elsewhere; fire's lambda is untyped (`func (a, b)`).
* fire programs are the sources of `tests/bench` with the size parameters, `public` where the type checker wants it, and the clock (`#import "time"` + `DateTime`);
  top-level `var`s are globals of the program, not locals of a function - that is how the original benchmarks are written and is part of what is measured.
* One machine, one run of `run.sh`, one gcc 13 / Node 22 / Python 3.13 / Ruby 3.3 / PHP 8.3 / Java / .NET 10 / rustc version. Other versions and flags change the order of the middle field.
