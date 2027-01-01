# Switching warnings off

A warning can be meant exactly as it is written. Then it is switched off by its code: for one file with a line in that file, for all files of a project in the
project. It works for every warning with a code, wherever forge finds it: the type checker (`TC009`), a `warn` in the code (`W204`), the markup (`E8053`), the
linker (`E6004`), the project. The [list of the codes](errors.md) says what each one means.

## In a file: `#nowarn`

```fire
#nowarn TC009, W204   // both are meant here

bool done = false
if (done = true) print("done")
```

- The codes are separated by commas or blanks; case does not matter. A comment may follow.
- The line may stand anywhere in the file (nothing but blanks in front of `#`), and it holds for the **whole file**, also for the lines above it.
- It belongs to the file it is written in: a file that is included (`#include`) or another file of the project keeps its warnings. The markup a script
  includes has no lines of fire of its own - the `#nowarn` of the script holds for it.
- Under `#if` it counts only when its branch is taken: `#if vm` ... `#nowarn W204` ... `#endif` switches the warning off in the VM only.

## In a project: `noWarn`

```json
"settings": { "noWarn": ["E6004", "TC022"] }
```

It holds for all files of the project ([project files](projects.md)). In the settings of a solution it holds for all of its projects; the codes of the solution
and of the project are added up. A library that is a project keeps its own list, and the program that uses it does not change it.

In spark: *Project > Project Properties... > Build > Warnings switched off*.

## What it does not do

- **An error stays an error.** A code that is only ever an error cannot be switched off, and neither can a warning that has become an error: `"typeChecking":
  "strict"` makes errors of the findings of the type checker, and `#nowarn TC001` does not change that.
- **A code that no warning has** is a warning itself (`E2025`, at the line of the `#nowarn` or in the project file), so a typing error is noticed. `#nowarn E2025` works
  as well.
- **Packages** keep their own settings: neither the `#nowarn` of a file nor the `noWarn` of a project reaches the sources of an imported package, and what a package
  switches off stays in it. In a package that is packed, its files are one text: a `#nowarn` in one of them then holds for all of its files.
- A message without a code (a line that begins with `warning:` only, from a tool or a C compiler) has nothing to name and cannot be switched off.

`forge run`, `build`, `diagnostics`, `test` and `publish`, the reports for tools and the Error List of spark all follow the same rule. A changed list takes effect
with the next build; nothing has to be cleaned.
