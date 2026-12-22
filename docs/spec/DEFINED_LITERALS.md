# Array literals as defined arrays - proposal

**Status: proposal of 22 December 2026, not built.** The owner raised it on 22.12.2026 ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026,
answer to point 2 of [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md): "außerdem sollten wir überlegen, ob es ein defined array wird, wenn kein
undefined enthalten ist."). The points in section 6 are for the owner to decide.

## 1. Today (measured 22.12.2026)

A defined array exists already (SPEC 8.4.2, "Defined arrays"): `defined int a[]` says the *elements* are never `undefined`. The array carries
that at run time as part of its type; storing `undefined` into an element is an `ArgumentException` through any reference; an element read
is one load into a C number natively.

What a literal is today:

| Code | Type checker | Run time |
|---|---|---|
| `var a = [1, 2]` then `a[0] = undefined` | `TC022`: "undefined goes into an element, which is 'defined int': that is an ArgumentException at run time" | no exception, the element is `undefined` |
| `var f = [1.5, 2]` then `f[0] = undefined` | no message | no exception |
| `var s = ["a", "b"]` then `s[0] = undefined` | no message | no exception |
| `int b[] = [1, 2]` then `b[0] = undefined` | no message | no exception |
| `defined int d[] = [1, 2]` then `d[0] = undefined` | `TC022` | `ArgumentException` |

So the type checker already treats an int literal behind `var` as a defined array, the run time does not: the message of the first row
announces an exception that never comes, and in strict mode it is an error for a program that would run. Floats and strings behave
differently from ints. This proposal makes the first three rows agree with each other and with the run time.

Two more measured rules of defined arrays matter here:

- An array that goes into a `defined` declaration becomes defined **in place**: `int b[] = [3, undefined]; defined int d[] = b` leaves
  `b[1] == 0`, and `b[1] = undefined` throws from then on. A call `G(b)` with `G(defined int p[])` does the same to the caller's array.
- A defined array that goes into a declaration without `defined` stays defined: `H(int p[]) { p[0] = undefined }` throws when it is given
  a defined array.

## 2. The rule

**An array literal without a typed target is an array of its elements' type, and it is a defined array when every element is a defined
value.** "Defined value" is the type checker's state *defined* of SPEC 8.10b: a literal, the result of an operator, a `defined` declaration,
`new X(...)`, `trust x`. An element that may be undefined, or of which nothing is known, makes it a plain array.

```fire
var a = [1, 2]            // defined int[]
var f = [1.5, 2]          // defined float[]
var s = ["a", "b"]        // defined string[]
var d = [new Dog("a")]    // defined Dog[]
var u = [1, undefined]    // int[]
var p = [x, y]            // defined int[] only when x and y are known to be defined
```

The run time sets the defined flag when it creates the array, so `a[0] = undefined` is the `ArgumentException` the type checker announces.
The element type follows the decision of 22.12.2026: a literal with a float value is a `float[]`, otherwise an `int[]`.

## 3. A literal with a typed target

**The target decides, as it does for the element type today** (`float g[] = [1, 2]` is a float array):

```fire
int b[] = [1, 2]            // a plain int[]: b[0] = undefined stays allowed
defined int d[] = [1, 2]    // a defined int[]
S.F([1, 2])                 // the parameter of the chosen F decides
```

A target is a declaration, a field, a parameter of a single method, a return type. Without one (`var`, `any`, an argument of a type
parameter) section 2 applies. For an overloaded call, see section 5.

This keeps every `int b[] = [...]` of today's code as it is. Only `var x = [...]` and literals that go into `any` change, and only when the
code later stores `undefined` into such an array.

## 4. What changes for existing code

- `var a = [1, 2]; a[0] = undefined` throws (ints: the checker reports it today already; floats, strings, objects: new, with `TC022`).
- A literal passed through `any` or `var` into a method that stores `undefined` into its parameter throws there.
- The repository has 76 `var x = [...]` lines in packages, tools and samples; how many of them later take an `undefined` is not measured.
  The builder measures that first and reports before migrating. The fix at such a site is a typed declaration (`int a[] = [1, 2]`).
- Gain: element reads of such arrays are `defined` for the checker (no `TC022` into `defined` targets) and one load natively, without the
  check for the `undefined` marker of a packed int array.
- No change to the program file: the defined flag of an array exists (`ArrayElem.DefinedFlag`, natively `TU_DEFINED`).

## 5. Overloads

SPEC 8.10b says "Overloads do not differ by `defined` alone", for `F(int)` next to `F(defined int)` and for arrays alike. This proposal
keeps that: `defined` is not part of the signature of [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md). A literal argument of an overloaded call is
ranked by its element type (`[1, 2]` fits `F(int a[])` and `F(defined int a[])` exactly, never `F(float a[])`), and the chosen parameter
then decides whether the array is defined, as in section 3.

## 6. Open points (owner)

1. **Typed target:** the target decides (`int b[] = [1, 2]` stays a plain array, proposed), or every literal without `undefined` is a
   defined array and stays one (`b[0] = undefined` would throw; that breaks existing code)?
2. **Which element types:** all of them (numbers, bools, chars, strings, enums, objects - proposed, no exception), or value types only?
3. **Expressions as elements:** `[x, y]` is defined only when the checker *knows* both are defined (proposed), or only literals count?
4. **Becoming defined in place** (section 1, existing rule): `defined int d[] = b` changes the caller's array `b`. Keep it, or require
   `copy!defined int[] b`? With defined literals fewer places need the conversion. Not part of this proposal unless the owner wants it.
5. **Overloads by `defined`:** keep "do not differ by `defined` alone" (proposed), or make it part of the full type?

Decided on 22 December 2026 (DECISIONS, Nachtrag 22.12.2026): point 1 - the target decides; a defined array that comes through `var` into a
plain declaration (`var x = [1, 2]; int y[] = x`) is copied, with a warning. Point 2 - all element types, and single values alike. Point 3 -
as proposed, defined wherever it can be assumed. Point 4 - the conversion in place goes: `b` stays as it is; a defined array is copied
implicitly into a plain declaration (the copy changes nothing), a plain array into a `defined` declaration needs an explicit copy. Point 5 -
kept. Open: whether the implicit copy also applies to an argument of a parameter (a method that changes its array would change the copy).

Also decided on 22 December 2026, for single values: a `var` is typed once, at its statement. If the variable is ever assigned `undefined`
or a value that is not certainly defined, anywhere in its scope, it is typed as "may be undefined" from the `var` statement on; otherwise
it is defined. Nothing flips in the order of the source (today the state changes at the assignment, and a loop is only caught at run
time). Lax and strict mode alike. Not built.

The same for arrays (decided 22 December 2026): `var a = [1, 2]` is a plain `int[]` from its statement on when `a[i] = undefined`, or a
value that is not certainly defined, is stored through `a` anywhere in its scope; otherwise it is a defined array. At a parameter (decided 22 December
2026): a defined array is always copied into an `int[]` parameter, as into an `int[]` variable; the copy is left out where it is proven
that the method never writes into the array nor passes it on; where the method writes, the call warns.
