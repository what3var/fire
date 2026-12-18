# Test baseline

The results of the last full test runs, kept in the repository so that the next run can be compared with them. The last commit that touches
`tests/baseline/` says which state of the sources they belong to (`git log -1 -- tests/baseline`); every branch updates the files with its own state
when it runs the tests, so a branch normally carries the results of its current commit.

| File | Run |
|---|---|
| `conformance-vm.txt` | `forge conformance --engine vm --list`: every group of `tests/cases` in the VM, except `vm-life` |
| `vm-life.txt` | the group `vm-life` of the same run |
| `conformance-native-gcc.txt` | `forge conformance native --engine native --toolchain gcc --list`: the group `native` as native programs (release, gcc) |
| `conformance-native-tcc.txt` | the same with `--toolchain tcc` (TinyCC) |
| `benchmarks.txt` | the last benchmark run of `tests/bench/compare` (C with gcc -O2, fire native by C compiler, fire VM): CPU time and factor against C, callgrind instructions where measured |

## Format

A header of `#` lines - the run, the command, the environment (system, compilers, installed packages), the counts - and then one line per case, sorted:

```
<group>/<case>[ [native]] <right|wrong|skip|other>[ - <short reason>]
```

`skip` is a case that did not run (its `//# needs:` are not met, with the reason), `other` a case that differs only on Windows (`--wine`). A wrong case keeps
the error code of its output when there is one (`E2000`: a package is not installed) - cases that are red only because of the machine (packages that are not
installed, a database without a server) are listed all the same. There are no times, dates, process ids or temporary paths: two runs of the same state
give the same file, and `git diff` shows exactly the cases that changed.

`benchmarks.txt` is the exception: it holds times by nature. Its lines are `<benchmark> <column> <cpu ms> <factor against C> [<instructions>]`, under a header
with the machine, the toolchains, the sizes and the load. The tables for the documentation stay in [docs/BENCHMARKS.md](../../docs/BENCHMARKS.md);
`tests/bench/compare/results/` keeps the output of the last full cross-language run of `run.sh` (all languages), which this file does not replace.

## Making and comparing

```
forge conformance --engine vm --list > vm.log
forge conformance native --engine native --toolchain gcc --list > gcc.log
tools/tests/baseline.py convert vm.log -o tests/baseline/conformance-vm.txt --exclude-group vm-life \
    --run "conformance, VM" --command "forge conformance --engine vm --list" --env "Linux x86_64, gcc 13.3, tcc 0.9.27, standard packages installed"
tools/tests/baseline.py convert vm.log -o tests/baseline/vm-life.txt --group vm-life --run "vm-life, VM" --command "..."
tools/tests/baseline.py convert gcc.log -o new-gcc.txt --run "conformance, native, gcc" --command "..."

tools/tests/baseline.py compare tests/baseline/conformance-native-gcc.txt new-gcc.txt    # newly wrong / newly right / changed / new / gone
tools/tests/baseline.py bench-compare old-benchmarks.txt tests/baseline/benchmarks.txt   # new/old per cell
```

`compare` exits with 1 when a case is newly wrong. Run the tests with the standard packages installed (`FIRE_PACKAGES`, `forge install-standard`),
`FIRE_MARKUP_SOURCES=<repo>/packages` and `FIRE_DISPLAY=headless`, as [docs/tools/testing.md](../../docs/tools/testing.md) says.
