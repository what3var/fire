# Typing: principles, the type relation, special cases

**Status: draft for the owner's decision (20 December 2026).** Nothing here is built yet beyond what the inventory below finds. Once decided, this
file is the rule every check follows - compiler, VM and native alike - and [SPEC](SPEC.md), [TYPES](TYPES.md) and [errors](../tools/errors.md) refer to it.
Background: [DECISIONS](../DECISIONS.md), the owner's answer of 20.12.2026 to "Nachtrag 19.12.2026 (3)" - checks were found where a case happened to
come up, not everywhere the same rule applies (a hole, a check that is too strict, and classes and interfaces treated differently).

## 1. Principles

**P1 - One relation.** There is exactly one rule for "a value of type A may go where type B is declared" (`A ≤ B`, section 2). The type checker
uses it for every place a value goes to a declaration - a variable, a field, a property, an element, an argument, a return value, a type argument,
a cast, `is of` - and the run time uses the same rule where it checks. No place has its own variant.

**P2 - The compiler proves, the run time does not repeat.** Where both types are known, `A ≤ B` is decided at compile time: true costs nothing at
run time (no instruction), false is an error in lax and in strict mode (as since December 2026).

**P3 - Where knowledge is lost, the run time always checks.** A value whose static type is not known (`any`, `class`, `object`, a raw element, a
member or call on `any`, a native without a declared type, deserialized data, reflection) that goes to a typed place is checked at run time with
the same rule, completely - class, type arguments (nested), element type of an array - and a failure is the catchable `ArgumentException`. There is
no fallback that lets a value through because the run time cannot follow it; where it cannot, that is a bug of the run time, not a rule.
In lax mode the compiler warns about such a place, in strict mode it is an error without a cast or an `is of` test (as today).

**P4 - VM and native are the same.** The same program gives the same result and the same message in both; a test of every rule runs in both.

**P5 - Explicit, not silent.** A conversion happens only where this file names it (section 3); everything else either fits unchanged or is an error.
`any` is written where every type is really meant; the raw form of a generic class is `<any>` and is never silently a `<int>`.

**P6 - Every boundary is listed.** Section 4 lists every place where static knowledge is lost; a new language feature or package API that adds one
adds it there, with its check and its test.

## 2. The relation `A ≤ B` (proposal)

Read: "a value of static type A may go where B is declared, without a cast".

| B (declared) | A that fits | Notes |
|---|---|---|
| `any` | every type | never checked |
| `class` / `object` | every object (class instance, array?, lambda?) | **open: Q6** |
| a class `C` | `C` and every class derived from it; `undefined` | |
| an interface `I<X>` | a class that implements `I<Y>` or an interface that extends it (over base classes and extended interfaces), with `Y ≤ X` by section 2.1 | owner, 20.12.2026: `IB` fits `IA` when `interface IB : IA` |
| a generic class `G<X>` | `G<Y>` and classes derived from a `G<Y>`, with `Y ≤ X` by 2.1 | the raw form is `G<any>` (19.12.2026 (2)) |
| an array `T[]` | an array whose element type `U ≤ T` by 2.1 | **open: Q2** |
| `IEnumerable<T>` | also arrays, buffers, strings with their element type ≤ `T` | section 3 |
| `int`, `float`, `bool`, `char`, `word`, `string`, an enum | section 3 | |
| a lambda type | section 3.7 | |

### 2.1 Type arguments

`Y ≤ X` for type arguments: `X` is `any` → every `Y` fits; `Y` is `any` (the raw form) → fits only `X = any`; otherwise the same relation, nested
(`List<List<Dog>>` vs `List<List<Animal>>`). Today classes are compared covariantly (`List<Dog>` fits `List<Animal>`) - **open: Q1**.

## 3. Special cases (what is not plain "same or derived")

3.1 **Numbers.** `int` → `float` implicitly (the only implicit number conversion). `float` → `int` never implicitly (`x!int` rounds). Bit widths
(`int[8]`, ... `float[32]`): a value is cut/rounded on store into a declaration of a width. `word` holds bits; a number → `word` only by cast.
Units ride on `int`/`float`/`undefined`: a declaration with a unit converts into it, another dimension is `UnitMismatchException` (SPEC 3).

3.2 **`bool`, `char`** take only their kind (and `undefined`); `65!char` and `'A'!int`... only by cast.

3.3 **`string`** takes every value and converts it into its text (D14: `"" + x`); strict mode warns (`TC034`/`TC037`). This is the one deliberate
"everything fits" target besides `any`.

3.4 **Enums** are not ints: `Color` ↔ `int` only by cast, in both directions.

3.5 **`undefined`** fits every declaration except `defined T` (8.10b).

3.6 **Arrays.** The element type of an array stays at run time (typed arrays, 8.4.2); an untyped array literal (`[1, 2]`) has the element type
`any` and passes an array cast when every element fits. Arrays never convert (`int[]` is no `float[]`). **Buffers** (`byte[]`, `word[]`) are no
typed arrays but their own kind with the element type `byte`/`word` - **open: Q3**.

3.7 **Lambdas** (lambda types with a signature, method references): parameters and return value - **open: Q4**.

3.8 **Strings, arrays, buffers as `IEnumerable<T>`**: a string is an `IEnumerable<char>`, an array an `IEnumerable<E>` of its element type, a
buffer an `IEnumerable<byte|word>` - checked like a class with that interface, at compile time and at run time - **open: Q3** for the element type
of a buffer.

3.9 **Value types are copied**, objects are owned (SPEC 2); typing does not change ownership.

## 4. Boundaries where static knowledge is lost (inventory)

*(filled from the inventory of 20.12.2026: for each boundary whether the run time checks it today, in VM and native, and where the code is.)*

## 5. Open questions for the owner

- **Q1 Covariance of type arguments.** `List<Dog>` fits `List<Animal>` today. It is convenient but not safe for writes: through the
  `List<Animal>` a `Cat` can be added; because type arguments stay at run time the `Add` then throws the `ArgumentException` (like Java's arrays).
  Keep covariance with this run-time check (and apply it to interfaces too, as decided), or make type arguments invariant (`List<Dog>` fits only
  `List<Dog>`, `IEnumerable<Dog>` - read-only - could still fit `IEnumerable<Animal>`)?
- **Q2 Covariance of arrays.** The same question for `Dog[]` → `Animal[]`.
- **Q3 Buffers.** Is a `byte[]` an `IEnumerable<byte>`, an `IEnumerable<int>`, or both? Does a buffer fit an `int[]` declaration?
- **Q4 Lambda types.** Exact signature only, or parameters contravariant / return covariant (a `(Animal) -> Dog` where a `(Dog) -> Animal` is wanted)?
- **Q5 Lax mode.** Stays as it is: a value whose type is not known is a warning plus the run-time check; a known wrong type is an error.
- **Q6 `class`/`object`.** Which values does `class` take - only class instances, or arrays and lambdas too?
