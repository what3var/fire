# Array literals as defined arrays

**Status: built on 23 December 2026 - section 7 says what was built and where it differs from the proposal below** (sections 1 to 6 are the proposal
of 22 December 2026 as the owner decided on it). The owner raised it on 22.12.2026 ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026,
answer to point 2 of [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md): "außerdem sollten wir überlegen, ob es ein defined array wird, wenn kein
undefined enthalten ist."). Section 6 holds the points the owner decided.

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

```fire fragment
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

```fire fragment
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
time). Lax and strict mode alike.

The same for arrays (decided 22 December 2026): `var a = [1, 2]` is a plain `int[]` from its statement on when `a[i] = undefined`, or a
value that is not certainly defined, is stored through `a` anywhere in its scope; otherwise it is a defined array. At a parameter (decided 22 December
2026): a defined array is always copied into an `int[]` parameter, as into an `int[]` variable; the copy is left out where it is proven
that the method never writes into the array nor passes it on; where the method writes, the call warns.

## 7. As built (23 December 2026)

Type checker `native/forge/typechecker1.c`/`typechecker2.c` (the pins of a `var`: `FcVarPin`, `PinVarType`, `PinAssign`, `CheckDefinedArray`),
compiler (`TypeArray` with a mode, feature level 5 `DefinedArrays`, [BYTECODE](BYTECODE.md)), run time `typeArrayAt` in `native/runtime/fire_rt.h`
(the VM and native code call the same function). Cases: `tests/cases/native/5679`, `5680`, `tests/cases/types/3231` to `3234`.

**Literals.**

- `var a = [1, 2]`: the literal is typed by its values where it is made (`TypeArray` behind `MakeArrayLiteral`), as a defined array when every
  element is certainly defined: a literal that is not `undefined`, `new`, an arithmetic result of defined values, a value of a `defined`
  declaration, a constant of an enum, an element of another defined array, another `var` that is defined. All element types: numbers (one unit for
  all elements), `bool`, `char`, `string`, enums, classes. An element that turns out to be `undefined` at run time although the checker counted it
  as defined is an `ArgumentException` when the literal is made (`An element of a defined array of int cannot be undefined.`).
- A typed target decides (`int b[] = [1, 2]`, a field, a parameter of the chosen overload, a return type): the literal is made for it, as before.
- **Difference from section 3:** a literal that goes into `any` (`any x = [1, 2]`, an argument of an `any` parameter, an element of an untyped
  array) stays the array without an element type it was. Section 3 put `any` next to `var`; typing those literals by their values changes more than
  the store of `undefined`: such an array no longer converts into a `byte[]` or an `int[16][]` declaration ("nothing is converted inside a
  container"), it chooses the `int[]` overload instead of `any[]` ([ARRAY_OVERLOADS](ARRAY_OVERLOADS.md) section 7 and its cases 5661, 5663, 5674
  say the opposite), and JSON writes `3.0` for the `3` of `[0.1, 3]`. 19 existing cases changed their output with it. It is one condition in the
  compiler (`FcLitArray.ofVar`); the owner decides.
- A literal whose values are known not to fit the typed target is an error of the type checker (`TC001`/`TC002`/`TC003`): `int a[] = ['a']`,
  `int bad[] = [1, "z"]`, `float f[] = ['a', 1]`, `int z[][] = [[1], ["a"]]`, `Dog d[] = [new Dog(), "rex"]` (a number, a bool, a char or a string for an array of a
  class). Behind `any` it stays the `ArgumentException` of the run time.

**`var` is typed once** (arrays and single values, both modes). The checker keeps a pin per `var` and holds the reports back until the scope ends:

- An array: `a[i] = x` with an `x` that is not certainly defined, `a = other` with a plain array, `&a` and a `ref` argument make the array a plain
  one from its statement on (the literal is then made as a plain array). What depends on it follows: `var y = a`, `[a[0], 1]`.
- A single value: `var x = 5` with a later `x = undefined`, or `x = v` with a `v` that is not certainly defined, is "may be undefined" from the
  statement on; `TC022` is reported at every use into a `defined` target, also at the uses before the assignment and in loops.
- **Kept as it was:** a `var` whose first value is one of which nothing is known (the result of a native function, `buffer.length`, a value from
  `any`) is as unknown as before: nothing is reported for it and its state follows the assignments in the order of the source. Reporting it as "may
  be undefined" gave 306 new `TC022` in the repository, nearly all of them for values that are never undefined. A declared variable (`int n = 0`)
  keeps the rule of before, too - the decision names `var`.

**An element of a plain array may be undefined** (owner, 23.12.2026: "Undefined an defined sollte werfen, wenn ich mich nicht irre. Also sollten wir
zumindest warnen, wenn nicht sogar einen Fehler melden"). An element read (`a[i]`, the variable of a `foreach` over the array) counts as a field
`int f` does: "may be undefined" for a number, a `bool`, a `char`, an enum, nothing for a string or an object. It is `TC022` where a defined value is
needed, read directly, through a `var` or through a declared plain variable. The elements of a `defined` array, of the literal of a `var` that stays
defined, and of byte and word buffers are defined; when the `var` turns out to be a plain array, the reads of its elements are reported too. The elements of a `List<int>` and of a
`Dictionary` follow the same rule (owner, 23.12.2026, the first of four points; 346 places in the repository, all migrated; SPEC 8.10b). Not
changed: a native function's result.

**A defined array and a plain declaration** (point 4; SPEC 8.4.2 has the rules). `typeArrayAt` never changes an array that somebody holds: the
defined array is copied for the plain declaration (`deepCopy`, into the scope, the object or the program that stores it), the plain array is
refused for the defined declaration. An array is nobody else's when it has no owner yet, is a statement temporary, an argument made for the call,
or - at a parameter and at `return` - an array of the call's own scope.

**Parameters** (points 1 to 3 of the proposal for parameters). The compiler asks `fcArrayParamUse` what the method does with its parameter: only
element reads, `Length`/`Count`/`length` and `foreach` - the defined array stays (mode `TA_Keep`); a store, `++`, `&p[i]` - the call warns
(`TC059`) and the method gets the copy; anything else (passed on, compared, returned, captured by a lambda) - the copy, without a warning. A method
reference keeps the array, the method it calls decides. The receiver of a `class extends T[]` method is the array itself.

**New: `defined T[]` as a return type** (`defined float[] Normal()`, a property `defined int[] Counts { get ... }`). Without it a method could not
give a defined array to a caller the checker can follow, and every helper that returned an array for `defined` parameters would have needed a copy
at each call. `E4000` still refuses `defined int[] name` as a declaration (`defined int name[]`).

**Messages.** `TC057` (error: a named plain array into a `defined` declaration), `TC058` (warning: the defined literal of a `var` is copied into a
plain declaration - point 1, "aber warnen"), `TC059` (warning: a defined array for a parameter the method writes into) - [errors](../tools/errors.md).

**Migration in the repository.** `tests/cases/native/0297` and `3580` relied on the conversion in place (`defined int c[] = b` now reads `copy b`,
and `b` keeps its `undefined`); `1540` and `3140` gave the mixed literal directly to an `int[]` (now through `any`, the same exception). The spark
extensions `blocks` and `mesh` gave plain arrays to `defined float[]` parameters in 35 places: their vector helpers now return `defined float[]`
and declare `defined float r[] = new float[3]`. 14 new `TC022` warnings by the `var` rule (packages `ui`, `usb`, spark `services`, `ext/markdown`,
`ext/markup`), each for a `var` that starts defined and is assigned a value that is not certainly defined later.

**Limits.**

- Arrays of rank 2 and more keep the rule of before (the inner arrays become defined in place); `T a[]` of a type parameter likewise.
- `copy!defined int[] b` does not make a defined array (as before); `defined int d[] = copy b` does. An undefined element throws there since 26 December 2026
  (`Element 0 of a typed copy is undefined - the elements of 'defined int[]' are never undefined.`), it is no longer a 0.
- A comparison of the parameter (`p == other`) counts as "passed on": the copy is made.
- The checker does not derive `defined` for the parameters and fields of a method from element reads of a pinned `var` before its scope ended.
- A message that names the type of a `defined T[]` result writes it without `defined` (`of type 'float[]'`).

## 8. The unit of a literal

Decided on 24 December 2026 (DECISIONS), built the same day: `LiteralUnitOf`, `LiteralTypesIn`, `LiteralUnitsFinish` in `native/forge/typechecker2.c`.
Cases: `tests/cases/types/3277` to `3280`.

- A literal whose numbers have **different units of one dimension** is made in the finest of them: `var a = [1m, 50cm]` is `[100cm, 50cm]`, an array of
  `int:cm`. The unit is the one `+` gives their sum (`fcUFiner`, the choice of `alignUnits` in the run time), so `[1m, 50cm].Sum()` and
  `Math.Sum([1m, 50cm])` agree. For scales with an offset (`C`, `F`) that is the unit of the first element. Floats are treated alike (`[1.5m, 50cm]` is
  `[150cm, 50cm]`; a whole number beside a float becomes a float). Nested literals share one unit: `[[1m], [50cm]]` is `[[100cm], [50cm]]`.
- **It holds wherever no unit is declared**: a `var`, an argument of type `any` or `T a[]`, the receiver of a method. A declared unit decides
  (`int:mm a[]`, a parameter, a return type, the `T` of `new List<T>([...])`), and in `any a[] = [1m, 50cm]` and `int a[] : any = [1m, 50cm]` every element keeps its unit.
- **Every element keeps its unit** too when units of different dimensions meet (`[1m, 2kg]`), when a number without a unit or another value is among them
  (`[1m, 2]`), and when the unit of an element is known only at run time (`any u = 50cm`, then `[1m, u]`). Nothing is converted then; `Sum()` of `[1m, 2kg]`
  throws the `UnitMismatchException` of `+`.
- A **constant** that does not fit an `int` in the finest unit is the error `TC001`; a value that is no constant is an `OverflowException` when the literal
  is made. A constant that is no whole number in the finest unit (`[1ft, 1cm]`: 30.48cm) is the warning `TC007`.
- `TC007` for a target looks at the elements: `int:m a[] = [1m, 50cm]` and `new List<int:m>([1m, 50cm])` warn, `[1m, 200cm]` does not - nor does `int:m x = 200cm`.
- A literal with units that is the receiver of a method is typed by its elements (`FcLitArray.ofVar`): `[1m, 2m].Select(x => x * 2)` threw before, the lambda
  "takes 'int'", its declaration passed `any`.
