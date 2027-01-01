# Typing: principles, the type relation, special cases

This file is the rule every check of types follows - type checker, VM and native alike - with the owner's answers it rests on ([DECISIONS](../DECISIONS.md), "Nachtrag 19.12.2026 (3)" and after).
[SPEC](SPEC.md) describes the language, [TYPES](TYPES.md) how the checks are built, [errors](../tools/errors.md) the codes.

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
`List<Wolf>`; `Box<int>` is no `Box<float>`; nested the same (`List<List<Dog>>` fits only itself). `any` is a type argument like every other ([DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026 (4)): a `List<any>` fits only a `List<any>`, statically and at run time (casts and `is of` included). `generic List` is the list with whatever type arguments; a reader takes
`IEnumerable<any>`/`IReadOnlyList<any>`, which a `List<int>` fits by `out T` (3.2) - `any` wanted in an `out` place takes every type, `any` had fits only `any`; in an `in` place the other way. Out of a `generic List` into a `List<int>` a cast is wanted, like for `any`. A class never declares variance - a field of type `T` is read and written.

`List<defined int>` and `List<int>` are two types as well (since 24.12.2026, [DEFINED_TYPE_ARGUMENTS](DEFINED_TYPE_ARGUMENTS.md)); in an `out` place `defined int`
fits `int`, not the other way.

3.2 **Declaration-site variance** for interfaces. A type parameter of an interface may be declared `out T` (covariant: `T` appears only where a
value comes out - a return value, a read-only property, a type argument that is itself `out`) or `in T` (contravariant: `T` only where a value goes
in - a parameter). The compiler checks the positions at the declaration (`TC052`). Then `I<Dog>` fits `I<Animal>` for `out T`, and
`I<Animal>` fits `I<Dog>` for `in T`; for value types an `out`/`in` parameter still needs the same type (no conversion inside a container: 4.1).
The prelude declares `IEnumerable<out T>`, `IEnumerator<out T>` and `IReadOnlyList<out T>` (`Count`, a read-only indexer, enumeration;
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
A [`frozen T[]`](FROZEN_ARRAYS.md) is a type of its own that nobody writes: neither goes where the other is declared (`copy!`), and it is covariant - a `frozen Circle[]` is a `frozen Shape[]`, a `frozen defined int[]` a `frozen int[]`.

3.5 **Direct types** are not affected: `Animal a = dog` fits, `dog!Wolf` and `dog!Animal` are casts the compiler proves (no instruction),
`animal!Wolf` is checked at run time (owner, Q1).

## 4. Values: numbers, widths, special cases

4.1 **No conversion inside a container** (owner, Q3). An element of a list or an array, a type argument, a parameter or result of a lambda type is
never converted: `List<byte>` is no `List<int>`, `byte[]` no `word[]`, `int[]` no `float[]`, `IEnumerable<int>` no `IEnumerable<string>`. A
container converts only explicitly, with a typed copy (4.9). In generic code a type parameter is no other type: `List<T>` goes into a `List<int>`, `T[]` into an `int[]` or an
`any[]` only with a cast (`this!List<int>`, checked at run time; owner, 26.12.2026) - a cast that certainly fails is the warning `TC013`.

4.1.1 **`any` into a parameter** (owner, 26.12.2026). A parameter keeps its type in its own body: `p = a` with `int p` and `any a` is the error `TC001` in lax mode too
(write `a!int`), also for a `ref` parameter and the `value` of a setter. A local variable stays a warning with a check at run time.

4.2 **Numbers and widths: implicit only where the value certainly fits** (owner, Q9). A single value (not a reference, not an element of a
container) widens implicitly: `byte`/`int[N]` → `int` and → a wider `int[M]`, `char` → `int`, `int` → `float`, a narrower `float[N]` → `float`.
Everything else is a cast: `int` → `byte`/`int[8]`/`char`, `float` → `int` (rounds), `word` ↔ `int` (owner, Q8: "nur noch explicit"), a wider into a
narrower width. An int literal that does not fit the `int` of a program with 32 or 16 bits is an `int[64]` (SPEC 8.2.2) and follows the same rules.
Where the compiler knows that the widths are the same, the cast costs no check. The cast to a width is written `x!int[8]`, an array
cast `x!int[]`, an array of a width `x!int[8][]` (owner, Q9).

4.2.1 **Two casts: `!` checks, `$` cuts** (owner, 20.12.2026). `x!T` / `x!` (the type from the target) converts and **throws** the
`OverflowException` when the number does not fit `T` (`300!byte`, `-1!word`, `70000!int[16]`, `1e40!float[32]`). `x$T` / `x$` converts and **cuts**:
an `int` to its low bits (two's complement, `300$byte` is 44), a `word` the same. The rest
(agreed by the owner): a `float` → `int` by `!` rounds (`2.6!int` is 3) and throws out of range, by `$` drops the fraction (`2.6$int` is 2); `$` exists
for numbers, widths, `word` and `char` only (a class has nothing to cut: `x$Dog` is an error); `copy$T x` / `flat$T x` are the cutting typed copy next
to `copy!T`. `!` and `$` are always a prefix or a suffix, never alone (owner, 20.12.2026): `x!int`, `x$byte`, `!x`; `x ! int`, `x $ byte`
and `copy ! x` are errors. A prefix `$"…"` stays the format string.

4.2.2 **Calculating in place is checked; a cast on the left** (owner, 26.12.2026). `+=`, `-=`, `*=`, `/=`, `^=`, `++` and `--` whose result does not fit
the target (`byte`, `word`, `int[N]`, `int`) throw the `OverflowException`, and the target keeps its value: a loop that waits for a value the width cannot hold ends with an error
instead of running on. It holds for variables, fields, properties, elements, captured variables, `ref` and pointers. `a + b` alone still wraps, a `float` still gives `Infinity`, the bit
operators and shifts still cut. **`b! = x`, `b! += x`** cast the result to the type of the target (checked), **`b$ = x`, `b$ += x`, `b$++`** cut it. An enum steps to its next entry with
`++` and `--`, a `char` to the next character (SPEC 1.1). The width also follows a value into a `var` (`var d = b` of a `byte`), a parameter of a lambda, a `foreach` variable and a
captured variable.

4.2.3 **One type of two values** (owner, 26.12.2026). `a ? b : c` and `a ?? b` convert the chosen value into the common type of both: numbers up to `float`, the longest
width, objects into the common base class or interface, else `any` (SPEC 5.10.1). Two values whose units do not convert into each other (`t ? 1m : 2s`,
`length ?? 0`) are the error `TC006` in both modes, unless the target takes any unit.

4.3 **`word`** holds bits: `word` ↔ `int` only by cast; `word` → `float` and `word` → `byte` by cast (SPEC 8.11).

4.4 **Units** ride on `int`, `float`, `undefined` (SPEC 3): a declaration with a unit converts into it, another dimension is the
`UnitMismatchException` (`TC006`, a warning in lax mode; an error there too for an initial value, a lambda literal's result and 4.2.3); a local takes the unit of its value - also a value from `any` is checked there. A cast
`:` (`x:cm`, `x!int:cm`, `x:`) is a conversion: into another dimension it takes the number in the base unit (`5kg:cm` is `5000cm`), also for a
value from `any` - allowed, with the warning `TC053` where the compiler knows both units (owner, 21.12.2026: "Wir sollten das erlauben, da es ja
auch ein cast ist. Allerdings sollte es eine Warnung geben, wenn die Dimension eine andere ist (und das einfache : genutzt wird)"; DECISIONS calls this question R5).

4.5 **`bool`, `char`** take only their kind. `char` ↔ `int`: `char` → `int` widens, `int` → `char` is a cast (owner, Q9).

4.6 **`string`** takes every value and converts it into its text (D14: `"" + x`; strict mode warns, `TC034`/`TC037`) - a *value*, never inside a
container or a lambda type (4.1).

4.7 **Enums** are not ints: `Color` ↔ `int` only by cast; one enum is no other. A value of an enum that comes through `any` into an `int` becomes its number, also where the `int` is
a type argument (`T` of a `Box<int>`).

4.8 **Strings, arrays, buffers as `IEnumerable<T>`**. A string is an `IEnumerable<char>` (owner, Q5), an array an `IEnumerable<E>` of its element
type, a buffer (`byte[]`) an `IEnumerable<byte>` (owner, Q3; a `word[]` an `IEnumerable<word>`) - checked like a class with that interface at compile
time and at run time; with `out T` a `Dog[]` is an `IEnumerable<Animal>`, but a `byte[]` no `IEnumerable<int>` (4.1). The same holds for
`IReadOnlyList<T>` (3.4: `Count` and `[i]`, since 21.12.2026). An array without an element type that was cast to one is checked at each read.

4.9 **Typed copy: `copy!T x`, `flat!T x`** (owner, Q3). A copy that converts into the type `T`, explicitly and checked: every element is converted
like a single value of the element type by a cast (`copy!List<byte> intList` throws the `OverflowException` as soon as a value does not fit a byte;
`copy!List<int> byteList` widens without a check; `copy!List<Dog> animals` throws for an element that is no `Dog`); a deep copy (`copy`) converts
at every level, a shallow one (`flat`) the elements of the top level. `copy! x` without a type takes `T` from the target - the declared type of the
variable, field, parameter or return value it goes to; without one it is an error. Spelling (owner, 20.12.2026): `!` is a prefix or a suffix, never
alone - `copy !x` is the copy of the negated `x`, `copy! x` and `copy!T x` the typed copy, `copy ! x` an error.

4.10 **`byte b[] = intArray`** (SPEC 8.4.2) is an error; the copy is written `copy!byte[] intArray` / `copy! intArray` (4.1, 4.9).

4.11 **Value types are copied**, objects are owned (SPEC 2); typing does not change ownership.

## 5. Boundaries where static knowledge is lost

Each is checked at run time by sections 2-4 (P3):

| Boundary | What the run time does |
|---|---|
| a value of type `any` or `class` into a typed variable, field, parameter, return value, element (also through `any`: `l.Add(x)`, `a[i] = x`) | checked, the signature of a lambda too |
| a cast `x!T` (with type arguments, an array cast, a width) | checked; a unit cast across dimensions converts (4.4) |
| `is of T`, also `is of List<int> l` and `is of int[] a` (owner, Q7): the rule of the cast as a test | checked by the same rule |
| a typed copy `copy!T` / `flat!T` | every element is checked |
| a type parameter `T` (fields and parameters of a generic class, a generic method) | checked |
| a member or call on `any` (dynamic dispatch) | checked by the callee's typed parameters |
| `foreach` over `any` | the loop variable is `any`; a typed declaration inside checks |
| deserialization (`Json.Deserialize<T>`, `$type`) | checked |
| reflection (`Reflect.Set`, `Member.Set`, `Reflect.Call`, `Reflect.New`) | checked |
| a native or package member without a declared type (127 `any` returns, 36 `any` fields in `packages/`, the prelude, every native) | checked where the value goes |
| a generic class without type arguments (`new List()`, `List xs`) | the error `TC045`: `List<any>`, or `generic List` for whatever type arguments |

(A write into a container through a covariant view is no boundary any more: type arguments are invariant, 3.1.)

## 6. What stays an exception

A write into a buffer, a `word[]` or an array of a width cuts only where `$` or a bit operator stands (`buf[i]$ += 10`, `buf[i] <<= 1`, 4.2.2); every other store is checked. The special cases of the
relation that are left, with the reason of each: [TYPE_RELATION_EXCEPTIONS](TYPE_RELATION_EXCEPTIONS.md).

## 7. Still open

- Immutable types in general (owner, Q6): frozen classes and [frozen arrays](FROZEN_ARRAYS.md) exist; an unchangeable dictionary does not.
- What is left of the conditions of type parameters: [CONSTRAINTS](CONSTRAINTS.md).

## 8. Where the rule is enforced

Comments in the code name these parts "phase 1" to "phase 4".

1. **Syntax.** `x!T` and `x$T`, the typed copies, the array cast with a width, `is of` with type arguments and arrays, `out T`/`in T` (`E3178`-`E3186`, `TC050`-`TC052`). `copy$T` takes only
   number elements. The variances of an interface are in the program file (flag 32, [BYTECODE](BYTECODE.md)).
2. **One relation.** Type checker: `TypeFitsAt`/`TypeFits` (`native/forge/typechecker1.c`), for every place - a value, an element, a type argument, a method reference, the result of an implementation,
   a cast (`TC013`). VM: `vmTextFits`, `vmObjFitsTText`, `vmEnumFits`. Native: `targFitsAt`/`targFitsVar` with `TArg.variance`, `fireEnumFitsTA`. An array without an element type that goes to an
   `IEnumerable<T>` is checked element by element.
3. **Widths and conversions.** `NumberWhy` decides, `NumberRange` proves that a value fits: literals, masks (`x & 0xFF`), `|`, `#` and shifts of proven values, `%` by a literal of a value that is not
   negative, `/`, `+`, `-`, `*` of proven ranges, a choice, a cast to the width, the counter of a plain counting loop (`LoopCounterRange`), and the type of every other value. A literal from 2^63 on is a
   `word`. A hexadecimal or binary literal fits an `int[N]` when its bits do, and takes the width of the operand beside it (`TakesPattern`, `InferBitWidths`; SPEC 1.1a). An array literal into a buffer or an array of a width is typed by its target when each element is proven to fit. `-1!word` is `-(1!word)` (the cast binds tighter than the sign): write
   `(-1)!word`. The checking casts are flag 16 of `ConvertWidth` and bit 0x40 of `CoerceType`; feature level 2 makes an older VM refuse the program instead of cutting silently.
4. **At run time.** A `char` takes a char or `undefined`. A lambda from `any` is compared with the declaration by the types of its parameters and its result (`CheckLambdaTypes`; feature level 3; DECISIONS calls this R4) at every place it
   goes into a lambda declaration - and nowhere the type checker proved it ("Da wo es bewiesen ist, sparen wir uns natürlich die prüfungen"). A declared parameter `any` passes every value: only a lambda parameter without a type,
   `any` or a type parameter takes it (owner: "Das sollten wir streng handhaben"). What a lambda without a known result gives is checked at the call. JSON read into a type is checked by the
   relation, a `$type` against the declared type of its place. A number stored through an array of unknown type is checked like `!` (`CheckElementWidth`). Only a call through a receiver of type
   `any` does not check a lambda against the type arguments of that call. Widths and units in type arguments (`List<byte>` is no `List<int>`) and in arrays inside them are compared too (feature levels 7 and 9).
