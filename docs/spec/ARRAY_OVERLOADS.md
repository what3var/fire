# Overloads by element type and by type argument - proposal

**Status: proposal of 22 December 2026, not built.** The owner asked for it on 22.12.2026 ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026,
point 1: "Schreib bitte einen Vorschlag dazu. Wenn es beide Methodenköpfe gibt, müssen natürlich auch beide arrays akzeptiert werden."). It
replaces section 5 of [ARRAY_EXTENSIONS](ARRAY_EXTENSIONS.md). The points in section 6 are for the owner to decide.

## 1. Today (measured 22.12.2026)

An overload is told apart by the *kind* of its parameters (SPEC 5.4.3): a basic type, a class, an enum, "an array". The element type of an array
and the type arguments of a generic class are not part of the signature. All three of these are `E4000` ("already defined in this class"):

```fire
class S {
    public static string F(int a[]) { return "int[]" }
    public static string F(string a[]) { return "string[]" }      // E4000

    public static string G(List<int> a) { return "List<int>" }
    public static string G(List<string> a) { return "List<string>" }   // E4000

    public static string H(int a[]) { return "array" }
    public static string H(byte a[]) { return "buffer" }          // E4000
}
```

Everywhere else the type relation already knows these types apart: a declaration, a single method's parameter, `is of`, a cast (TYPING phases
2-4). The overload signature is the one place that still looks only at the kind.

## 2. The rule

**The signature of an overload is the full type of each parameter**, the same type the relation (`TypeFitsAt`) compares everywhere else:

- an array with its element type, at every depth, and its width: `int[]`, `string[]`, `Dog[]`, `int[][]`, `int[8][]`;
- a buffer as its own type: `byte[]`, `word[]`;
- a generic class or interface with its type arguments: `List<int>`, `List<string>`, `Dictionary<string, int>`, `IEnumerable<Dog>`;
- a lambda with its parameter and return types: `bool lambda<int>`, `bool lambda<string>`;
- a unit where the parameter declares one (`float:m` next to `float:s`).

Two methods of one name and one parameter count are a duplicate (`E4000`) only if every parameter has the same full type. So the three pairs
above all become overloads. A parameter's *name* and its default value stay out of the signature, as today.

## 3. Which overload runs

An argument **fits** a parameter if the relation lets it be passed there without a cast. That is the same test as for a single method, so
there is no second rule for overloads. Among the overloads that fit, the closeness order of SPEC 5.4.3 stays; the full types slot into its
existing steps:

1. **Exact type**: an `int[]` for `F(int a[])`, a `List<string>` for `G(List<string>)`, a byte buffer for `H(byte a[])`. Arrays and type
   arguments are invariant, so there is no "closer base" among `Dog[]` and `Animal[]`: a `Dog[]` fits only `F(Dog a[])`.
2. **Variance interfaces** rank where interfaces rank today (step 4): a `List<Dog>` fits `M(IEnumerable<Animal>)` through `out T`, behind an
   exact `M(List<Dog>)`.
3. **`generic X`** (any instantiation) ranks behind every `X<...>` and before `class`: `M(generic List)` takes the lists no typed overload takes.
4. **A type parameter** (`M<T>(T a[])`, `M<T>(List<T> l)`) ranks where type parameters rank today (step 5), behind the exact type.
5. `class`, then `any`, as today.

The type checker chooses by the static types where it knows them and the call carries that choice (SPEC 5.4.3, the binding hint). Where an
argument is an `any`, the run time chooses by the value, with the same order. VM and native must agree.

**Run time needs the types on the value.** An object carries its type arguments, a typed array its element type. Arrays of arrays, of lambdas
and of generic objects get their full element type with DECISIONS Nachtrag 22.12.2026 point 2 (being built). This proposal depends on that.

## 4. Values without a full type

- **An untyped array** (a literal `[1, 2]` that no declaration has typed, `new any[3]`):
  - Where the checker sees the literal at the call (`S.F([1, 2])`), it types it by its elements, as a declaration would: all `int` → `int[]`.
    If the elements fit several overloads equally (`[]`, or `[1, 2]` with `F(int a[])` and `F(float a[])`), the call is ambiguous: a compile
    error that asks for a typed variable or a cast.
  - Through `any` at run time, an untyped array fits an `any[]` overload exactly. It fits a typed overload only if every element fits (the
    test `x is of int[]` makes today), ranked behind an exact typed array. If two typed overloads take it, the first declared one runs (the
    existing tie rule).
- **`undefined`** fits every parameter equally, as today.
- **A width** (`int[8][]` next to `int[]`): overloads by width alone are allowed statically. At run time a typed array knows its width, so
  the choice works for arrays. For a *type argument* (`List<byte>` next to `List<int>`) the run time cannot tell them apart until the open
  TYPING item "width of a `byte` type argument at run time" is built. Until then such a pair stays `E4000`, with a message that says why.

## 5. What changes for existing code

- No program that compiles today changes its meaning: today's legal overload sets differ by kind, and the kind is part of the full type.
- At run time the ranker picks the "array" overload for every array today, and that overload's parameter check then refuses an array of
  another element type (measured: `F(int a[])` next to `F(string s)`, a `string[]` through `any` → "An array of string cannot be stored where
  an array of int is declared."). With full types the ranker itself finds that no overload fits; the result is the same exception, or `TC002`
  where the checker knows the types.
- Places to change: the duplicate check (`E4000`), `StaticScore` in the type checker, the overload descriptors of the program file (they
  carry `k:array` today) and the two run-time rankers (VM, native). The descriptor change is a program-file change: it needs a feature level
  (BYTECODE.md), as phases 3 and 4 did.

## 6. Open points (owner)

1. **Scope:** this proposal makes type arguments and lambda signatures part of the signature too, not only array element types, so the rule
   has no exception ("the full type"). Build all of it, or arrays only first?
2. **Ambiguous literal** (`S.F([])`, `S.F([1, 2])` with `int[]` and `float[]` overloads): a compile error as proposed, or pick the first
   declared overload as the run time's tie rule does?
3. **An untyped array through `any` into a typed overload:** accept it when every element fits (proposed, like `x!int[]` today), or refuse it
   and take only an `any[]` overload?
4. **Feature level:** a new level for the full-type descriptors means an older VM refuses new programs (as with levels 2 and 3). In order?

Decided on 22 December 2026 (DECISIONS, Nachtrag 22.12.2026): point 1 - all of it together; point 2 - an empty literal needs a cast or a
typed variable (a compile error otherwise), a literal with values is a `float[]` when it holds a float value (a number with a decimal point,
`1.0` too) and an `int[]` otherwise, as the type checker types it today; point 4 - a new feature level is in order. Point 3 - a cast is required: an array without an
element type that arrives through `any` fits only an `any[]` overload; with none the call throws and asks for `x!int[]` (this replaces the
"every element fits" rule of the sections above). The owner's thought whether a literal without `undefined` should be a defined
array has a proposal of its own: [DEFINED_LITERALS](DEFINED_LITERALS.md).
