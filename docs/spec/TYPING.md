# Typing: principles, the type relation, special cases

**Status: decided in its main lines by the owner on 20 December 2026; phases 1 (the syntax), 2 (one relation, invariance and variance), 3 (widths and conversions), 4 (run-time gaps) and 5 (docs and editor) of section 8 built, with `Count` and `is of class` of 21.12.2026, R5 (a unit cast across dimensions: allowed, the warning `TC053`) and R4 strict for `lambda<any>` (21.12.2026); still open: the width of a `byte` type argument at run time, arrays in overload ranking and constraints by name (see the phase 4 note)** ([DECISIONS](../DECISIONS.md), the owner's answers of
20.12.2026 below "Nachtrag 19.12.2026 (3)"; the points still open are in section 7). This file is the rule every check follows - type checker, VM
and native alike; [SPEC](SPEC.md), [TYPES](TYPES.md) and [errors](../tools/errors.md) are brought in line with it when it is built. What is built
today, with every hole and every check that is too strict, is in the [inventory](TYPING_INVENTORY.md) (its numbers S1, T1, R1, X1 ... are used
below); section 6 lists what changes against today.

## 1. Principles

**P1 - One relation.** There is exactly one rule for "a value of type A may go where type B is declared" (`A ≤ B`, section 2). It holds for every
place a value goes to a declaration - a variable, a field, a property, an element, an argument, a return value, a type argument, the parameters
and the result of a lambda, a cast, `is of`, a typed `copy!`/`flat!` - and for the type checker and the run time alike. No place has its own
variant.

**P2 - The compiler proves, the run time does not repeat.** Where both types are known, `A ≤ B` is decided at compile time: true costs nothing at
run time (no instruction), false is an error in lax and in strict mode. Type arguments are invariant (section 3), so a container whose type the
compiler knows is never checked again when it is written.

**P3 - Where knowledge is lost, the run time always checks, completely.** A value whose static type is not known (section 5) that goes to a typed
place is checked at run time by the same rule: the kind, the class, the type arguments (nested), the element type of an array, the width of a
number, the signature of a lambda. A failure is the catchable `ArgumentException`. There is no fallback that lets a value through because the run
time cannot follow it; where it cannot, that is a bug of the run time, not a rule. In lax mode the compiler warns about such a place, in strict mode
it is an error without a cast or an `is of` test (owner, Q10).

**P4 - VM and native are the same.** The same program gives the same result and the same message in both; every rule has a test case that runs
in both.

**P5 - Explicit, not silent.** A conversion happens only where section 4 names it; everything else either fits unchanged or is an error. Narrowing
is always written (`x!byte`, `copy!List<byte> l`). `any` is written where every type is really meant: a generic class is named with its type arguments everywhere (`List<any>`,
`TC045`; `generic List` for a list with whatever type arguments - 21.12.2026 (7), SPEC 5.8).

**P6 - Every boundary is listed.** Section 5 lists every place where static knowledge is lost; a language feature or package API that adds one adds
it there, with its run-time check and its test case.

**P7 - Messages say why.** An error names the two types and the reason (the type argument, the element, the parameter of the lambda that does not
fit, the declared variance), at every depth.

## 2. The relation `A ≤ B`

Read: "a value of static type A may go where B is declared, without a cast". `undefined` fits every B except `defined T` (8.10b). `any` takes every
value; a value of type `any` or `class` goes everywhere at compile time with the warning of lax mode / the error of strict mode and is checked at
run time (P3).

| B (declared) | A that fits |
|---|---|
| `any` | every type |
| `class` | an object of a class, an array, a buffer - not a number, a `char`, a `bool`, a `string`, a lambda (owner, Q6); `is of class` the same (owner, 21.12.2026) |
| a class `C` | `C` and every class derived from it |
| an interface `I` | a class that implements `I`, directly or through its base classes; an interface that extends `I`, directly or over other interfaces (owner, 20.12.2026: `IB` fits `IA` when `interface IB : IA`) |
| `G<X…>`, a generic class or interface | a value whose type, *as* `G` (through its base classes and interfaces: `class List<T> : IEnumerable<T>` makes a `List<int>` an `IEnumerable<int>`), has type arguments `Y…` that fit `X…` by section 3 |
| an array `T[]` | an array of exactly `T` (section 3: arrays are invariant) |
| `IEnumerable<T>`, `IReadOnlyList<T>` | also an array, a buffer and a string by their element type (4.8) |
| `int`, `float`, `bool`, `char`, `word`, a width, a unit, `string`, an enum | section 4 |
| a lambda type | 3.3 |

## 3. Type arguments: invariant, variance declared

3.1 **Invariant by default** (owner, Q1). A type argument fits only the same type: `List<Dog>` fits `List<Dog>`, not `List<Animal>` and not
`List<Wolf>`; `Box<int>` is no `Box<float>`; nested the same (`List<List<Dog>>` fits only itself). `any` is a type argument like every other (since 22.12.2026, [DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026 (4) - before that a declared `List<any>` took every list, an exception from
the invariance): a `List<any>` fits only a `List<any>`, statically and at run time (casts and `is of` included). `generic List` is the list with whatever type arguments; a reader takes
`IEnumerable<any>`/`IReadOnlyList<any>`, which a `List<int>` fits by `out T` (3.2) - `any` wanted in an `out` place takes every type, `any` had fits only `any`; in an `in` place the other way. Out of a `generic List` into a `List<int>` a cast is wanted, like for `any`. A class never declares variance - a field of type `T` is read and written.

`List<defined int>` and `List<int>` are two types as well (since 24.12.2026, [DEFINED_TYPE_ARGUMENTS](DEFINED_TYPE_ARGUMENTS.md)); in an `out` place `defined int`
fits `int`, not the other way.

3.2 **Declaration-site variance** for interfaces. A type parameter of an interface may be declared `out T` (covariant: `T` appears only where a
value comes out - a return value, a read-only property, a type argument that is itself `out`) or `in T` (contravariant: `T` only where a value goes
in - a parameter). The compiler checks the positions at the declaration (a new error). Then `I<Dog>` fits `I<Animal>` for `out T`, and
`I<Animal>` fits `I<Dog>` for `in T`; for value types an `out`/`in` parameter still needs the same type (no conversion inside a container: 4.1).
The prelude declares `IEnumerable<out T>`, `IEnumerator<out T>` and a new `IReadOnlyList<out T>` (`Count`, a read-only indexer, enumeration;
owner, 20.12.2026); `List<T>` implements it. A method that only reads a list takes an `IEnumerable<Animal>` or an `IReadOnlyList<Animal>` and gets
a `List<Dog>` that way; one that writes takes the exact `List<Animal>`.

3.3 **Lambda types** are built in as `<in P…, out R>`: `(P) -> R` fits `(P') -> R'` when they take the same number of parameters, every `P' ≤ P`
(the lambda takes at least what a caller gives) and `R ≤ R'`. A `lambda<Animal>` fits where a `lambda<Dog>` is wanted, not the other way. A
method reference follows the same rule (SPEC 4.2.2). A lambda without declared types has `any` parameters and result.

3.4 **Arrays** are invariant like a writable container (owner, Q2): `Dog[]` is no `Animal[]`; an array is an `IEnumerable<out T>` and an
`IReadOnlyList<out T>` of its element type, so a `Dog[]` goes where an `IEnumerable<Animal>` or an `IReadOnlyList<Animal>` is wanted. The same
holds for an array type as a type argument: a `List<Dog[]>` and a `Dog[][]` are an `IEnumerable<IEnumerable<Animal>>`, a `List<int[8][]>` is an
`IEnumerable<IEnumerable<int>>`, a `List<byte[]>` is none (cases `types/3380`, `native/5941`). For that
arrays, buffers and strings have a `Count` (the same value as `Length`, which stays; owner, 21.12.2026: "Length ist ein Feld und nicht im
Interface, richtig? Dann gebe ihnen Count"): an `int[]` is an `IReadOnlyList<int>`, a buffer an `IReadOnlyList<byte>`, a string an
`IReadOnlyList<char>`, and `r.Count`, `r[i]` and `foreach` read them through the interface - also when the static type is lost (`any`: checked at
run time) and with `is of IReadOnlyList<int>`. The element type is compared as for `IEnumerable<T>` (4.8): exactly that type for numbers, the width
ignored where the plain kind is wanted (an `int[8] a[]` is an `IReadOnlyList<int>`); an `IReadOnlyList<int[8]>` takes only an array of that
width (23.12.2026).

3.5 **Direct types** are not affected: `Animal a = dog` fits, `dog!Wolf` and `dog!Animal` are casts the compiler proves (no instruction),
`animal!Wolf` is checked at run time (owner, Q1).

## 4. Values: numbers, widths, special cases

4.1 **No conversion inside a container** (owner, Q3). An element of a list or an array, a type argument, a parameter or result of a lambda type is
never converted: `List<byte>` is no `List<int>`, `byte[]` no `word[]`, `int[]` no `float[]`, `IEnumerable<int>` no `IEnumerable<string>`. A
container converts only explicitly, with a typed copy (4.9).

4.2 **Numbers and widths: implicit only where the value certainly fits** (owner, Q9). A single value (not a reference, not an element of a
container) widens implicitly: `byte`/`int[N]` → `int` and → a wider `int[M]`, `char` → `int`, `int` → `float`, a narrower `float[N]` → `float`.
Everything else is a cast: `int` → `byte`/`int[8]`/`char`, `float` → `int` (rounds), `word` ↔ `int` (owner, Q8: "nur noch explicit"), a wider into a
narrower width. Where the compiler knows that the widths are the same, the cast costs no check. The cast to a width is written `x!int[8]`, an array
cast `x!int[]`, an array of a width `x!int[8][]` (owner, Q9; today `x!int[8]` exists for a value, the array form does not).

4.2.1 **Two casts: `!` checks, `$` cuts** (owner, 20.12.2026). `x!T` / `x!` (the type from the target, as today) converts and **throws** the
`ArgumentException` when the value does not fit `T` (`300!byte`, `-1!word`, `70000!int[16]`, `1e40!float[32]`). `x$T` / `x$` converts and **cuts**:
an `int` to its low bits (two's complement, `300$byte` is 44 - what a store into a width does today, SPEC 8.2), a `word` the same. Proposal for
the rest (agreed by the owner): a `float` → `int` by `!` rounds (as today, `2.6!int` is 3) and throws out of range, by `$` drops the fraction (`2.6$int` is 2); `$` exists
for numbers, widths, `word` and `char` only (a class has nothing to cut: `x$Dog` is an error); `copy$T x` / `flat$T x` are the cutting typed copy next
to `copy!T`. `!` and `$` are always a prefix or a suffix, never alone (owner, 20.12.2026): `x!int`, `x$byte`, `!x`; `x ! int`, `x $ byte`
and `copy ! x` are errors. A prefix `$"…"` stays the format string.

4.3 **`word`** holds bits: `word` ↔ `int` only by cast; `word` → `float` and `word` → `byte` as today by cast (SPEC 8.11).

4.4 **Units** ride on `int`, `float`, `undefined` (SPEC 3): a declaration with a unit converts into it, another dimension is the
`UnitMismatchException` (`TC006`, a warning in lax mode); a local takes the unit of its value - also a value from `any` is checked there. A cast
`:` (`x:cm`, `x!int:cm`, `x:`) is a conversion: into another dimension it takes the number in the base unit (`5kg:cm` is `5000cm`), also for a
value from `any` - allowed, with the warning `TC053` where the compiler knows both units (owner, 21.12.2026: "Wir sollten das erlauben, da es ja
auch ein cast ist. Allerdings sollte es eine Warnung geben, wenn die Dimension eine andere ist (und das einfache : genutzt wird)"; R5 closed).

4.5 **`bool`, `char`** take only their kind. `char` ↔ `int`: `char` → `int` widens, `int` → `char` is a cast (owner, Q9).

4.6 **`string`** takes every value and converts it into its text (D14: `"" + x`; strict mode warns, `TC034`/`TC037`) - a *value*, never inside a
container or a lambda type (4.1).

4.7 **Enums** are not ints: `Color` ↔ `int` only by cast; one enum is no other.

4.8 **Strings, arrays, buffers as `IEnumerable<T>`**. A string is an `IEnumerable<char>` (owner, Q5), an array an `IEnumerable<E>` of its element
type, a buffer (`byte[]`) an `IEnumerable<byte>` (owner, Q3; a `word[]` an `IEnumerable<word>`) - checked like a class with that interface at compile
time and at run time; with `out T` a `Dog[]` is an `IEnumerable<Animal>`, but a `byte[]` no `IEnumerable<int>` (4.1). The same holds for
`IReadOnlyList<T>` (3.4: `Count` and `[i]`, since 21.12.2026).

4.9 **Typed copy: `copy!T x`, `flat!T x`** (owner, Q3). A copy that converts into the type `T`, explicitly and checked: every element is converted
like a single value of the element type by a cast (`copy!List<byte> intList` throws the `ArgumentException` as soon as a value does not fit a byte;
`copy!List<int> byteList` widens without a check; `copy!List<Dog> animals` throws for an element that is no `Dog`); a deep copy (`copy`) converts
at every level, a shallow one (`flat`) the elements of the top level. `copy! x` without a type takes `T` from the target - the declared type of the
variable, field, parameter or return value it goes to; without one it is an error. Spelling (owner, 20.12.2026): `!` is a prefix or a suffix, never
alone - `copy !x` is the copy of the negated `x`, `copy! x` and `copy!T x` the typed copy, `copy ! x` an error.

4.10 **`byte b[] = intArray`** (8.4.2, today a silent copy into a new buffer) becomes `copy!byte[] intArray` / `copy! intArray` (4.1, 4.9).

4.11 **Value types are copied**, objects are owned (SPEC 2); typing does not change ownership.

## 5. Boundaries where static knowledge is lost

Each is checked at run time by sections 2-4 (P3):

| Boundary | Today (inventory) |
|---|---|
| a value of type `any` or `class` into a typed variable, field, parameter, return value, element (also through `any`: `l.Add(x)`, `a[i] = x`) | checked, except `char` (R1), `IEnumerable<T>` of arrays/strings/buffers (R2), lambdas by signature (R4) |
| a cast `x!T` (with type arguments, an array cast, a width) | checked; R3/X3, X1 to fix; a unit cast across dimensions converts (R5, allowed: 4.4) |
| `is of T`, now also `is of List<int> l` and `is of int[] a` (owner, Q7): the rule of the cast as a test | by the class only today |
| a typed copy `copy!T` / `flat!T` | new |
| a type parameter `T` (fields and parameters of a generic class, a generic method) | checked; X3 |
| a member or call on `any` (dynamic dispatch) | checked by the callee's typed parameters |
| `foreach` over `any` | the loop variable is `any`; a typed declaration inside checks |
| deserialization (`Json.Deserialize<T>`, `$type`) | checked, except R6 |
| reflection (`Reflect.Set`, `Member.Set`, `Reflect.Call`, `Reflect.New`) | checked |
| a native or package member without a declared type (127 `any` returns, 36 `any` fields in `packages/`, the prelude, every native) | checked where the value goes; the surface shrinks with the typing of the packages |
| a generic class without type arguments (`new List()`, `List xs`) | the error `TC045` since 21.12.2026 (7): `List<any>`, or `generic List` for whatever type arguments |

(A write into a container through a covariant view is no boundary any more: type arguments are invariant, 3.1.)

## 6. What changes against today

1. **Covariance of classes goes** (3.1, 3.4): `List<Dog>` → `List<Animal>`, `Dog[]` → `Animal[]`, `Dictionary<string, Dog>` →
   `Dictionary<string, Animal>` become errors; readers take `IEnumerable<…>`/`IReadOnlyList<…>`. Packages, samples, spark and test cases that rely on
   it are changed (counted first).
2. **`out`/`in` on interface type parameters** (3.2): syntax, the position check, the prelude (`IEnumerable<out T>`, `IEnumerator<out T>`,
   `IReadOnlyList<out T>` new), the run time compares by the declared variance.
3. **One relation in the type checker** (P1): `Assignable` and `CheckClassAssignable` become one; the holes S1-S9 and the strict cases T1-T4 of the
   inventory go with it.
4. **Lambda types** contravariant in the parameters (S5, S6).
5. **Narrowing needs a cast** (4.2; built in phase 3): `byte b = 300`, `int[8] x = n`, `word` ↔ `int`, `int` → `char` become errors without `!` or `$`; `!` throws
   where today it cuts, `$` is new and cuts (4.2.1); the array cast with a width (`x!int[8][]`, `x!byte[]`) is new.
6. **No conversion inside containers** (4.1), `byte b[] = intArray` included (4.10); the typed copy `copy!T`/`flat!T` is new (4.9).
7. **Strings are `IEnumerable<char>`** in both engines (4.8; X4); arrays and buffers by their element type (R2, R3, X3).
8. **`is of` with type arguments and arrays** (Q7).
9. **The run-time gaps** R1 (`char`), R4 (lambda signature), R5 (units), R6 (JSON) and the VM/native differences are closed.
10. **Messages** name the reason at every depth (P7).

## 7. Still open

- Immutable types in general (owner, Q6) - a topic of their own.

## 8. Implementation plan (proposal)

The changes of section 6 break existing code; each phase changes the code of the repository it breaks (packages, `tools/spark`, samples, test
cases) in the same step, runs all tests (conformance VM and native, the package tests, the spark tests) and updates `tests/baseline`.

0. **Measure first.** The type checker gets the new rules as a diagnostic (a hidden option that reports every place the new rules would reject),
   run over packages, spark, samples and test cases: how many places use covariance of classes, a silent narrowing store, `byte b[] = intArray`,
   `x ! T`, `word` ↔ `int`. The numbers decide whether a phase is one step or split per package.
   *Built (20.12.2026):* the environment variable `FIRE_TYPES_NEXT=1` makes the type checker report, as warnings, every place of the program's own
   sources that these rules reject and today's checker accepts; `FIRE_TYPES_NEXT=all` also those of the prelude and of every source behind the
   program, each with its file (`[module] file(line)`, `[-]` for the program's own) - the form of a measurement. The codes are a measurement only,
   not in [errors](../tools/errors.md), and go when phases 2 and 3 make the places errors: `TN01` covariance of a type argument of a class (or of an
   interface without declared variance; 3.1), `TN02` covariance of an array (3.4), `TN03` a narrowing store of a single number without a cast - a
   value not proven to fit (a literal, a mask `x & 0xFF`, a cast to the width prove it), a wider width into a narrower, `word` ↔ `int`, `word` →
   `byte`/`float` (4.2, 4.3), `TN04` a conversion inside a container (`byte b[] = intArray`, `int[]` → `IEnumerable<float>`, an array into
   `IEnumerable<string>`; 4.1, 4.10), `TN05` a `!` with whitespace (`x ! T`, `x !T`, `x! T`, `copy ! x`, and `copy! x`, whose meaning changes;
   4.2.1, 4.9; since phase 1 the parser refuses these forms with E3178 first, so TN05 no longer arises), `TN06` a lambda or a method used as one that takes less than its target is called with or gives more (3.3), `TN07` the rest the
   relation rejects (`class` silently into `string`, `any` into a byte buffer without a cast, a downcast inside `IEnumerable<…>`). It is a report
   only: off, the output and the program file are byte for byte those of before. The cases `tests/cases/types/3100`-`3104` check it
   (`//# env: FIRE_TYPES_NEXT=1`); the measurement is [TYPING_INVENTORY section 11](TYPING_INVENTORY.md). Since phase 2 `TN01`, `TN02`, `TN06`
   and `TN07` are gone: those places are errors of the type checker itself (`TC001`-`TC003`, `TC038`), `class` into `string` and `any` into a
   byte buffer its warning that wants a cast (an error in strict mode). Since phase 3 `TN03` and `TN04` are gone too: a narrowing store and a
   conversion inside a container are errors (`TC001`-`TC003`; cases 3101 and 3102 show them). `FIRE_TYPES_NEXT` stays as the switch of the
   measurement; of its codes only `TN05` is left, which the parser's `E3178` comes before.
1. **Syntax, additive** (little breaks): `$` and `x$` / `copy$T` / `flat$T`; `copy!T`, `copy! x`, `flat!T`; the array cast with a width
   (`x!int[8][]`, `x!byte[]`); `is of List<int> l`, `is of int[] a`; `!`/`$` never alone; `out T`/`in T` on interface type parameters (parsed, the
   position check), `IReadOnlyList<out T>` in the prelude, `List<T>` and arrays implement it. VM and native.
   **Done** (20.12.2026): SPEC 2.4 (typed copy), 3.1/3.1.1 (`$`, never alone, the array cast with a width or to a buffer), 6 (`is of` with type
   arguments and arrays), 8.5 (variance, `IReadOnlyList`, the indexer of an interface); errors `E3178`-`E3186`, `TC050` (typed copy), `TC051` (`x$`
   without a numeric target), `TC052` (variance position); the variances in the program file (flag 32, BYTECODE.md). Open from this phase: arrays,
   buffers and strings do not implement `IReadOnlyList` yet (they have no `Count`; `is of IEnumerable<int>` is false for an array - with phase 2;
   both done since: phase 2, and `Count` with `IReadOnlyList<T>` on 21.12.2026, 3.4);
   `copy$T` takes only number elements (`copy$Dictionary<string, byte>` is `TC050`); an interface's write indexer is not refused at compile time.
2. **One relation, invariance and variance** (breaks): `Assignable` and `CheckClassAssignable` become one function (P1); invariant type
   arguments, declared variance, lambda types `<in P…, out R>`, arrays invariant, strings `IEnumerable<char>`, `class` = objects, arrays,
   buffers; the run time (`vmTextFits`, `targFitsAt`, array typing) the same - interfaces that extend interfaces followed, no pass-through; messages
   with the reason (P7). Migration: readers to `IEnumerable<…>` / `IReadOnlyList<…>`.
   **Done** (20.12.2026): the relation is `TypeFitsAt`/`TypeFits` in `native/forge/typechecker1.c` (positions: a value, an element, a type
   argument); `CheckClassAssignable`, method references, lambda literals, extension arguments, operators, results of implementations and the cast
   check (`TC013`: type arguments that can never meet) use it. Type arguments are invariant unless the interface declares `out T`/`in T`; an
   interface that extends an interface maps its type arguments to the base (`ISource<out T> : IEnumerable<T>`); lambda types are `<in P…, out
   R>` (method references too, `TC038` names the parameter or the result that does not fit); arrays are invariant; an array, a buffer and a
   string are an `IEnumerable<T>` of their element type (`byte`, `char`) without a conversion inside (`int[]` is no `IEnumerable<float>`, a
   buffer no `IEnumerable<int>`); a string is no `class`, an array and a buffer are; `class` into `string` and `any` into a byte buffer warn
   like every other typed place (lax) and are checked at run time. The run time: the VM (`vmTextFits`, `vmObjFitsTText`, `vmEnumFits`) and the
   native runtime (`targFitsAt`/`targFitsVar` with the declared variance in `TArg.variance`, `fireEnumFitsTA`) compare by the same rule, follow
   the base interfaces (the variance table of the program file carries them, BYTECODE.md flag 32) and check an array or a string that goes to an
   `IEnumerable<T>` element by element where the array has no element type; `is of` agrees (`"ab" is of IEnumerable` is true; `is of class`
   stayed objects only in this phase - since 21.12.2026 it takes arrays and buffers, see below). Messages give the reason at every depth (`its type argument 'Dog' is no 'Animal' - the type arguments of 'List' are
   invariant; a reader takes an 'IReadOnlyList<Animal>' or an 'IEnumerable<Animal>'`). Cases `types/3134`-`3139`, `native/5579`-`5582`;
   `types/2902`, `native/1657`, `3720` (D10, now invariance) and `5152` rewritten. No package, spark source or sample relied on covariance; the
   natives that return a buffer are cast with `!byte[]` where the new warning arose. Open from this phase: arrays, buffers and strings were still
   no `IReadOnlyList<T>` (they had no `Count`) - **decided and built 21.12.2026** (DECISIONS, Nachtrag 21.12.2026, point 1): they have `Count`
   and are an `IReadOnlyList<T>` of their element type in the type checker, the VM and native (3.4; cases `types/3141`-`3142`,
   `native/5583`-`5584`); the overload ranking (`StaticScore`) and the
   constraints of generic type parameters still compare by names, not by the relation (since 23.12.2026 by the relation, SPEC 5.8); value kinds inside a container still convert where they
   did (`byte b[] = intArray`, `TN04` - phase 3); `any` into a byte buffer with an untyped array: the cast `x!byte[]` the warning proposes refuses
   an array without an element type that the implicit check converts (phase 3, with the widths); `is of class` was true only for an
   object while a declaration `class` takes arrays and buffers - **decided and built 21.12.2026** (point 2): `is of class` is true for an object,
   an array and a buffer (not a string, not a lambda), in the VM, native and the debugger's watch expressions; the places
   that meant "an object" by it (the ownership of `List`/`Dictionary`/`HashSet` with `Owns.Values`/`Owns.Keys`, the typed copy `__CopyArray`,
   `Math`'s `Numbers`, `NativeHandle.Arg`, `http.rpc`'s `IsArray` and `FromItems`) ask the run time `__EnvCall(16, x)` (an object) instead;
   dictionary keys keep `is of class` (a living array or buffer is no `IEquatable` and is hashed by its reference as before); a cast between
   type arguments that never meet (`TC013`) stays a warning in lax and an error in strict, like every cast that can never succeed (point 3, decided 21.12.2026); read as an enumeration a buffer or a narrow array is also one of the plain kind (a `byte` type argument was an `int` at run time until 23.12.2026; a `List<byte>` is no `List<int>` since then), so through `any` a buffer
   passes for an `IEnumerable<int>` that the type checker refuses; units of array elements are not compared at run time (R5, phase 4).
3. **Widths and conversions** (breaks): narrowing needs `!` or `$`; `!` throws where it cut; no conversion inside containers; `byte b[] =
   intArray` → `copy!`. Migration: mostly `platform/`, `packages/devices`, samples for microcontrollers.
   **Done** (21.12.2026): *The rule* (`NumberWhy` in `native/forge/typechecker1.c`, used by every place that checks a value - a variable, a
   field, an element, a parameter, a return value): a single number widens implicitly (`byte`/`int[N]` → `int` and a wider `int[M]`, `char` →
   `int` - the compiler makes the char its code -, `int` → `float`, `float[N]` → `float`); everything else is the error `TC001`/`TC002`/`TC003`
   with the reason and both casts (`an 'int' is not proven to fit a 'byte' (0 to 255) - write 'n!byte' (throws if it does not fit) or 'n$byte'
   (cuts it)`): a narrower width, `word` ↔ `int` (a literal that fits goes into a `word`), `word` → `byte`/`float`, `float` → `int`, `int` →
   `char`. A value the compiler proves to fit needs no cast (the store still carries the check of the run time, which then always holds - only a
   cast of a literal is folded): the range analysis (`NumberRange`) knows literals,
   masks (`x & 0xFF`), `|`, `#` and shifts of proven values, `%` by a literal of a value that is not negative, `/`, `+`, `-`, `*` of proven
   ranges, a choice `c ? a : b`, a cast to the width, the counter of a plain counting loop (`for (var i = 0; i < n; i++)` whose body does not
   assign `i`: at least its start, below the bound - `LoopCounterRange` in `typechecker2.c`), and the type of every other value. A bare literal
   from 2^63 on is a `word` (`word big = 9223372036854775808`). A literal that can never fit is said so (`256 never
   fits a 'byte' (0 to 255) - write a value in range, or '256$byte'`); an array literal into a buffer or an array of a width is typed by its
   target when each element is proven to fit (`byte b[] = [1, 2, 255]`), otherwise the element that does not is named. A compound assignment
   and `++`/`--` compute in the width and cut, as in C# (`b += 10`, `buf[i]++`) - no cast and no check. *No conversion inside a container*: an
   `int[]` is no `byte[]`, `float[]` or `IEnumerable<float>`; the message names `copy!byte[] x` (checked) and `copy$byte[] x` (cut). *The run
   time*: `x!T` to a width, `word`, `int` (from a `word` or a `float`) and `char` throws the `ArgumentException` when the value does not fit
   (`300 does not fit 'byte' (0 to 255) - '!' checks the value; 'x$byte' cuts it.`; `2.6!int` is 3, `1e30!int`, `1e40!float[32]`, `70000!char`
   throw), `x$T` cuts; a store of a value the compiler could not prove - a value of type `any` in lax mode, with the warning - is checked the same
   way: into a variable, a field, a parameter, a return value and an element of a buffer, a `word[]` or an array of a width (the compiler converts
   the value with the check before the element store). A typed array that reaches a buffer through `any` is refused (`copy!byte[] x` converts
   it); an untyped array (`[1, 2, 3]` through `any`) goes into a buffer when every element fits a byte, and `x!byte[]` takes it - this resolves
   the warnings of phase 2 for `any` into `byte[]`: the twelve places in packages and spark now write `x!byte[]`. VM and native agree (the flag
   16 of `ConvertWidth`, the bit 0x40 of `CoerceType`, `coerceTypeToChecked` for `CoerceTypeDynamic`; BYTECODE.md). Cases `types/3160`-`3169`,
   `native/5600`-`5605`; `types/3101`, `3102`, `3104` rewritten. Feature level 2 (`CheckedWidths`, `native/tables/features.def`): a VM of level 1
   refuses a program with the checking casts instead of cutting silently. Migration: 42 casts in 14 files of packages (`hash`, `compression`,
   `data.sqlserver`, `data.mysql`, `data.postgres`, `http`, `spi`, `i2c`, `usb`, `io`, `random`, `graphics`, `circuits`; 10 of them `!byte[]`), 12
   in 7 files of spark (one `$byte`: the hex digits of `58_packagedrivers`, also in the driver agent it generates), 2 in samples, the test
   fixtures of `compression`, `graphics`, `ui` and spark, the suites `linkage`, `retro`, `ide`, and about 45 test cases - `!` where the value must
   fit, `$` where cutting is meant. A behaviour change: `Hash.Md5.Of([1, 300])` and `Spi.Sim.Reply([999])` throw where they cut.
   Open from this phase: a store through an array whose type is not known here (`any a = buf; a[0] =
   300`) and a value of a type parameter into a width still cut at run time (checked like `!` since phase 4, below); `-1!word` is
   `-(1!word)` (the cast binds tighter than the sign): write `(-1)!word`; the float limits of `!float[16]`/`!float[8]` are those of IEEE
   half and of the 8-bit format of the run time (65504, 448).
4. **Run-time gaps** R1 (`char`), R4 (lambda signature), R5 (units), R6 (JSON), the VM/native differences of the inventory - each with a case that
   runs in both engines.
   **Done** (21.12.2026), VM and native alike: *R1* - a `char` without `defined` (local, parameter, return value) takes a char or `undefined`; a
   string, an int, a float from `any` is the `ArgumentException` (`Variable 'c' is a char, not String.`); a char from `any` into an `int` is its
   code (4.2). *R4* - a lambda that goes into a lambda declaration (a variable, a field, a parameter; from `any` or anywhere the compiler cannot
   prove it) must take the declaration's parameter types (`in`): the run time compares the types the lambda's parameters were written with (or got
   from the context) by the relation - the same type, a widening the type checker allows (`int` → `float`/`word`, `char` → `int`, `word` →
   `float`), a base class of a declared class, `class` for a class or an array; a parameter without a type, `any`, a type parameter or one of an
   interface passes (the lambda checks its argument when it is called) - `The lambda takes 'Dog' as parameter 1, its declaration passes 'Animal' -
   a lambda must take every value its declaration passes.` A declaration parameter `any` passes every value: only a lambda parameter without a type,
   `any` or a type parameter takes it - `any lambda<any> f = (int x) => …` is an error in the type checker (`TC002`, `TC038` for a method, `TC001` for a
   lambda value of known type; lax and strict, a known false relation) and the `ArgumentException` at run time (owner, 21.12.2026: "Das sollten wir
   streng handhaben"; cases `types/3192`-`3193`, `native/5640`). The values of a probe are no declared `any`: a typed handler takes them. *Since
   21.12.2026* (DECISIONS Nachtrag (5)) the check runs at every place a lambda goes into a lambda declaration: also an assignment to an existing
   variable, field, property, static field or element of an array or a `List` (`f = raw`, `this.q = rd`, `obj.h = raw`, `list[0] = raw`), a `with`
   and a `return` - and nowhere the type checker proved the value fits (a lambda literal, a lambda of a fitting declared type, `undefined`): there no
   check is emitted, in declarations too ("Da wo es bewiesen ist, sparen wir uns natürlich die prüfungen"). A lambda from `any` behaves as an
   object from `any`: into a lambda declaration it wants a cast (`TC001`/`TC002`/`TC003`, a warning in lax mode, an error in strict mode: "write
   'raw!lambda'", the short cast that takes the type from the declaration); the cast `x!lambda<int, Dog>` and the test `x is of lambda<int> l` keep the parameter types and check them as a declaration
   does. *Since 21.12.2026* (DECISIONS Nachtrag (6)) the cast names the return type in parentheses, `x!(int lambda<string>)` (the test `x is of (int
   lambda<string>) l`); `x!lambda` takes the whole type of the lambda declaration it goes to, `x!lambda<int>` its return type, and without one there
   both are the error `TC055`; a lambda type in a declaration must name its return type (`undefined lambda<int>`; `TC054`, lax and strict). A parameter of a type parameter (`lambda<T>`) is checked against the type argument of `T`
   where the code runs - of the object (`Box<string>` takes no `(int x)` lambda; a `generic Box` and `Box<any>` pass every value, so only an untyped,
   `any` or type-parameter parameter goes), of a base class (`IntBox : Box<int>`), of the call (`Apply<string>`; since Nachtrag (6) also a
   type argument the type checker found from the other arguments, checked at the call - `any` from a value of type `any`; only a call through a
   receiver of type `any` stays unchecked); a lambda passed to a parameter typed by a type parameter bound to a lambda type (`List<undefined
   lambda<string>>.Add(raw)`) and to `: base(...)` or `base.M(...)` is checked at the call as well (their arguments get `TC002` like every call); a lambda typed with a type parameter of its own (`(T x) => x`) passes (cases `types/3194`-`3195`, `native/5642`-`5644`). What a lambda gives is not known before it is called (a lambda from `any`, one typed by
   its context that returns `any`): **the result is checked at the call** - every call of a lambda value whose type names a result (`int`,
   `float`, `bool`, `char`, `string`, a class, an enum) checks it (`The result of the lambda 'g' is an int, not String.`; `string` takes every value
   as its text, D14). Widths of parameters and results are not compared (a `byte` parameter is an `int` there; the lambda's own parameter check
   holds the width). *R6* - JSON read into a typed target is checked by the relation: an object is no list (`$: expected 'List<int>', found an
   object.`), a `$type` must fit the declared type of its place, a field, an element or the whole value (`$.d: expected 'Dog', found 'Cat'.`). *The
   leftovers of phase 3*: a number stored through an array whose type is not known (`any a = buf; a[0] = 300`) is checked like `!` (the opcode
   `CheckElementWidth`), and so is a value of a type parameter going into a width (`byte Get() { return this.v }` with `T` = `int`); a `class`
   parameter takes an array and a buffer in the overload ranking too (static and both run times). *VM/native*: the differences of the inventory
   (section 5) are gone. Cases `native/5620`-`5625`. Feature level 3 (`CheckedElements`, `native/tables/features.def`) for the opcodes
   `CheckElementWidth` and `CheckLambdaTypes`: a VM of level 2 refuses such a program instead of storing or passing silently; the `char` guard and
   the result check use the existing `GuardTop`/`GuardTopType` of level 2 (an older VM throws there as well). *R5* is closed as allowed (owner,
   21.12.2026): `x:unit` and a unit cast of a value from `any` convert across dimensions (`5kg` → `5000cm`) exactly as the compiler does for
   `5kg:cm` (SPEC 3.1: `:` never fails); where the compiler knows both units and they are of different dimensions, plain `:` is the warning `TC053`
   in lax and strict mode (`::` relabels, a value without a unit, the target `unitless` and a value from `any` are not warned; cases
   `types/3190`-`3191`, `native/5641`). A `byte` type argument was an `int` at run time then (the type texts carried no width; they do since 23.12.2026, SPEC 5.4.3); the overload ranking ranks by the full type of each parameter
   since 22.12.2026 ([ARRAY_OVERLOADS](ARRAY_OVERLOADS.md), SPEC 5.4.3: arrays by their element type, type arguments, lambda signatures, units; feature
   level 4 `FullTypeOverloads`; cases `native/5657`-`5663`, `types/3221`-`3224`), and constraints of type parameters still compared by names (until 23.12.2026).
   *Since 22.12.2026* (DECISIONS Nachtrag 22.12.2026 (5), (3), (2), (6)) *R4 is whole*: a lambda carries the types of its parameters and of
   its result, so `is of (int lambda<int>)`, the cast, a store, a type argument (`List<int lambda<int>>`) and the overload ranking test the
   signature of a lambda from `any` (SPEC 4.3 "A lambda at run time", TYPES; a lambda without types fits every lambda type of its parameter
   count); methods and constructors are overloaded by lambda types, a method reference chooses the overload its method fits; arrays of rank 1
   carry the unit, the type arguments, the lambda type of their elements and `class`, and are overloads by them; an array without an element
   type fits only `any[]` (no exception), `any[]` and `int[]` are strict both ways, `generic X` inside another type is compared at every
   depth, and an `in T` takes the `any` of a fresh object; a literal for a `string[]` holds only strings; `return` with a value in a method
   declared `undefined` is `TC003` (cases `native/5671`-`5678`, `types/3225`-`3230`). Built on 23.12.2026: the width and the unit of a number that
   is a type argument at run time (`List<byte>` is no `List<int>`, a store into its `T` through `any` checks the width; SPEC 5.4.3, feature
   level 7, case `native/5682`). And the constraints of type parameters, by the relation instead of by name (SPEC 5.8, 5.5.1;
   cases `types/3239`-`3242`; what small rest is open: [CONSTRAINTS](CONSTRAINTS.md)). Also on 23.12.2026: the width and the unit of the numbers
   of an array inside a type argument and the unit inside an array of arrays as an overload (feature level 9, case `native/5692`).
5. **Docs**: SPEC (1, 3.1, 5.1, 5.8, 8.2, 8.4, 8.5), TYPES, errors.md (new codes), the editor (highlighting of `$`, completion after `!`/`$`),
   then TYPING.md loses its "not built yet".
   **Done** (21.12.2026): the docs - SPEC 3.1 (feature level 2 of the checking casts), 5.1 (an `out T` reader takes arrays too, the typed copy),
   5.8 (a nested type argument is kept whole), 8.2 and 8.5 (`IReadOnlyList<T>` of arrays, buffers and strings); TYPES (`IReadOnlyList`, `is of
   class`, `TC052`, the typed copy, `is of List<int> l`); errors.md was complete from phases 1-3; the language guide: invariance and declared
   variance with an example (09), lambda types `<in P…, out R>` (12), typed copies `copy!T`/`flat!T`/`copy$T` (13), `$`, the array casts of a
   width and of a buffer and feature level 2 (02, 03), `is of List<int>`/`is of int[] a`/`is of class` (02), arrays invariant and buffers that
   want a cast (07) - every example touched runs as the text says (`forge-c run`). The editor: the lexer of `ui.code` (`FireLexer`, spark's
   editor and the Markdown view) colours a cast - `x!int`, `n$byte`, `x!List<int>`, `x!int[8][]`, `copy!byte[] x`, `x!` - operator and type in
   the colour of a type (a prefix `!x`, `!=`, `copy !x` and `$"..."` stay what they were), and `out` of a variance as a word (test
   `LexerTests.CastsAreTypes`); `forge serve` completes after a cast and a typed copy with types only - after `!` the type words, the widths,
   the array forms, the classes, interfaces and enums, after `$` what can be cut (`svIsCastAt`/`svAddCastTypes` in `serve_complete.c`;
   `tests/ide/serve-cast-completion`, `ServeTests.CastCompletion` of spark's services). Phase 4 (R1, R4, R5, R6) was still open then; since
   it is built (21.12.2026) the guide says that a lambda through `any` is checked by the types of its parameters (12) and that `:` across dimensions
   warns (`TC053`, 05).

Phases 1 and 4 do not depend on the others; 2 before 3 (both touch the relation). One agent per phase, one after the other where they touch the
same files (the type checker), so no merge has to join two versions of it.
