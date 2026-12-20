# Typing: principles, the type relation, special cases

**Status: draft for the owner's decision (20 December 2026).** Once decided, this file is the rule every check follows - type checker, VM and
native alike - and [SPEC](SPEC.md), [TYPES](TYPES.md) and [errors](../tools/errors.md) refer to it. What is built today, with every hole and every
check that is too strict, is in the [inventory](TYPING_INVENTORY.md) (its numbers S1, T1, R1, X1 ... are used below). Background:
[DECISIONS](../DECISIONS.md), the owner's answers of 20.12.2026 to "Nachtrag 19.12.2026 (3)".

## 1. Principles

**P1 - One relation.** There is exactly one rule for "a value of type A may go where type B is declared" (`A ≤ B`, section 2). It holds for every
place a value goes to a declaration - a variable, a field, a property, an element, an argument, a return value, a type argument, the parameters
and the result of a lambda, a cast, `is of` - and for the type checker and the run time alike. No place has its own variant. (Today the type checker
has two - `CheckClassAssignable` and `Assignable` - that disagree inside lambda types and `IEnumerable<T>`: S1, S2, S5.)

**P2 - The compiler proves, the run time does not repeat.** Where both types are known, `A ≤ B` is decided at compile time: true costs nothing at
run time (no instruction), false is an error in lax and in strict mode.

**P3 - Where knowledge is lost, the run time always checks, completely.** A value whose static type is not known (section 4) that goes to a typed
place is checked at run time by the same rule: the kind, the class, the type arguments (nested), the element type of an array, the signature of a
lambda. A failure is the catchable `ArgumentException`. There is no fallback that lets a value through because the run time cannot follow it
(today: R1-R4); where it cannot, that is a bug of the run time, not a rule. In lax mode the compiler warns about such a place, in strict mode it is
an error without a cast or an `is of` test (as today).

**P4 - VM and native are the same.** The same program gives the same result and the same message in both; every rule has a test case that runs
in both (today: section 5 of the inventory).

**P5 - Explicit, not silent.** A conversion happens only where section 3 names it; everything else either fits unchanged or is an error. `any` is
written where every type is really meant; the raw form of a generic class is `<any>` (19.12.2026 (2)).

**P6 - Every boundary is listed.** Section 4 lists every place where static knowledge is lost; a language feature or package API that adds one adds
it there, with its run-time check and its test case.

**P7 - Messages say why.** An error names the two types and the reason (the type argument, the element, the parameter of the lambda that does not
fit), at every depth (today a nested type argument gives the bare `TC001`).

## 2. The relation `A ≤ B`

Read: "a value of static type A may go where B is declared, without a cast". `undefined` fits every B except `defined T` (8.10b); `any` takes
every value, and a value of type `any` or `class` goes everywhere at compile time with the warning of lax mode / the error of strict mode, and is
checked at run time (P3).

| B (declared) | A that fits |
|---|---|
| `any` | every type |
| `class` | every object of a class (not a number, string, array, buffer, lambda) |
| a class `C` | `C` and every class derived from it |
| an interface `I` | a class that implements `I` or an interface that extends it, directly, through its base classes or through the interfaces it extends; an interface that extends `I` (owner, 20.12.2026) |
| a generic class or interface `G<X>` | as above, with the type arguments the value has *as* `G` (`class List<T> : IEnumerable<T>`) fitting `X` by 2.1 |
| an array `T[]` | an array whose element type fits `T` by 2.1 (Q2) |
| `IEnumerable<T>` | also an array, a buffer and a string (3.8), by their element type |
| `int`, `float`, `bool`, `char`, `word`, a bit width, a unit, `string`, an enum | section 3 |
| a lambda type | 3.7 |

### 2.1 Type arguments and element types

`Y` fits `X` (a type argument or the element type of an array): `X` is `any` → every `Y`; `Y` is `any` (the raw form, an untyped array) → only
`X = any` (an untyped array passes an array cast when every element fits); a class or interface → `Y ≤ X` by section 2, nested to every depth
(`List<List<Dog>>` fits `List<List<Animal>>`, `List<IGB<int>>` fits `List<IGA<int>>`); a value type (`int`, `float`, `string`, ...) → the same
type, no conversion (`List<int>` is no `List<float>`, `int[]` no `float[]`, `IEnumerable<int>` no `IEnumerable<string>` - the string conversion of
D14 converts a value, never a container) - **proposal**. Classes are covariant today (`List<Dog>` fits `List<Animal>`) - **Q1**.

## 3. Special cases

3.1 **Numbers.** `int` → `float` is the only implicit number conversion (a value, never inside a container: 2.1). `float` → `int` only by cast
(`x!int` rounds). A bit width (`int[8]` … `float[32]`, `byte`): a value is cut/rounded on store; `int[N]` → `int` fits. `word` holds bits: `int` →
`word` fits, `word` → `float`/`byte` fits, `word` → `int[N]` per SPEC 8.2 (today too strict: T2), `word` → plain `int` **Q8**.

3.2 **Units** ride on `int`, `float`, `undefined` (SPEC 3): a declaration with a unit converts into it, another dimension is the
`UnitMismatchException` (`TC006` at compile time, a warning in lax mode); a local takes the unit of its value. A conversion of a value from `any`
checks the dimension too (today a cast converts `5kg` into `5000cm`: R5).

3.3 **`bool`, `char`** take only their kind; conversions only by cast (`65!char`). Today an implicit `char` is not checked at run time (R1): a bug.
`char` ↔ `int` storage - **Q9**.

3.4 **`string`** takes every value and converts it into its text (D14: `"" + x`; strict mode warns, `TC034`/`TC037`). This is the one target
besides `any` that every value fits - for a *value*, not inside a container or a lambda signature (2.1, 3.7; today S1).

3.5 **Enums** are not ints: `Color` ↔ `int` only by cast, in both directions; one enum is no other.

3.6 **Arrays.** The element type of an array stays at run time (typed arrays, 8.4.2); an array literal without a declared element type is an
array of `any`. An array never converts (`int[]` is no `float[]`); the one exception is `byte b[] = intArray`, which copies into a new buffer
(8.4.2) - **Q3**.

3.7 **Buffers** (`byte[]`, `word[]`) are their own kind, not typed arrays: a buffer is no `int[]` (today accepted at compile time: S4); `byte[]` ↔
`word[]` - **Q3**.

3.8 **Lambdas** (lambda types with a signature, method references): `(P) -> R` fits `(P') -> R'` when they take the same number of parameters,
every `P' ≤ P` (contravariant: the lambda must take what the caller gives) and `R ≤ R'` (covariant) - **proposal, Q4**. At run time a lambda from
`any` is checked by its signature, not only its parameter count (today R4); a lambda without declared types has `any` parameters and result.

3.9 **Strings, arrays and buffers as `IEnumerable<T>`.** An array is an `IEnumerable<E>` of its element type, a buffer an `IEnumerable<byte>` /
`IEnumerable<word>` (Q3), a string an `IEnumerable<char>` (Q5) - checked by that element type like a class with that interface, at compile time
(today S1-S3, T3) and at run time (today R2, R3, X3, X4).

3.10 **Value types are copied**, objects are owned (SPEC 2); typing does not change ownership.

## 4. Boundaries where static knowledge is lost

Each is checked at run time by section 2 (P3). Status from the inventory:

| Boundary | Today |
|---|---|
| a value of type `any` or `class` into a typed variable, field, parameter, return value, element (also through `any`: `l.Add(x)`, `a[i] = x`) | checked, except `char` (R1), `IEnumerable<T>` of arrays/strings/buffers (R2), lambdas by signature (R4) |
| a cast `x!T` (`T` with type arguments, an array cast) | checked; R3/X3 (arrays as `IEnumerable<T>`), R5 (units), X1 (interface extends interface) |
| `is of` | by the class only; no `is of List<int>`, `is of int[]` (Q7) |
| a type parameter `T` (a generic class's field and parameters, a generic method) | checked; X3 for `T = IEnumerable<int>` |
| a member or call on `any` (dynamic dispatch) | checked by the callee's typed parameters |
| `foreach` over `any` | the loop variable is `any`; a typed declaration inside checks |
| deserialization (`Json.Deserialize<T>`, `$type`) | checked, except R6 |
| reflection (`Reflect.Set`, `Member.Set`, `Reflect.Call`, `Reflect.New`) | checked |
| a native or package member without a declared type (127 `any` returns, 36 `any` fields in `packages/`, the prelude, every native) | the value is `any`: checked where it goes; the surface itself should shrink (DECISIONS 19.12.2026 (3), point 3) |
| the raw form of a generic class (`new List()`) | `List<any>`; D10 |

## 5. Open questions for the owner

- **Q1 Covariance of type arguments.** `List<Dog>` fits `List<Animal>` today, and the owner decided `IB` fits `IA` (`List<IB>` into `List<IA>`
  follows). It is not safe for writes: through the `List<Animal>` a `Cat` can be added - because type arguments stay at run time, that `Add` throws
  the `ArgumentException` (as Java's arrays do). Keep covariance with that check, or make type arguments of writable containers invariant
  (`List<Dog>` fits only `List<Dog>`; the read-only `IEnumerable<Dog>` would still fit `IEnumerable<Animal>`)?
- **Q2 Covariance of arrays.** The same for `Dog[]` → `Animal[]` (allowed today, with the run-time check on store).
- **Q3 Buffers.** Is a `byte[]` an `IEnumerable<byte>`, an `IEnumerable<int>`, or both? `byte[]` ↔ `word[]`? Keep `byte b[] = intArray` as a copy
  (the only array conversion)?
- **Q4 Lambda types.** Parameters contravariant and the result covariant (3.8), or the exact signature only?
- **Q5 Strings as `IEnumerable<char>`.** SPEC 1 says `IEnumerable` takes strings, SPEC 8.5 names only arrays and buffers, and the engines differ (X4,
  section 5 of the inventory). Is a string an `IEnumerable<char>` (`foreach` over a string gives chars)?
- **Q6 `class`.** Only objects of classes (as built), or arrays and lambdas too?
- **Q7 `is of` with type arguments.** A cast can say `x!List<int>`, a test only `is of List`. Add `is of List<int> l` and `is of int[] a` (the same
  rule as the cast), so a value can be tested without an exception?
- **Q8 `word` → `int`.** A word into a plain `int` (today ERR; `int[N]` should fit per 8.2).
- **Q9 `char` ↔ `int`.** Storage only by cast (as built), while operators treat a char as its code?
- **Q10 Lax mode** stays as it is: a value whose type is not known is a warning plus the run-time check; a known wrong type is an error.
