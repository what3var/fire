# Overloads by element type and by type argument

**Status: built on 22 December 2026** (section 7 "As built"; the rule of the language is SPEC 5.4.3). Sections 1 to 6 are the proposal as it was
written; where a decision of the owner or the build overrode a statement, a note in *italics* says so. The owner asked for it on 22.12.2026 ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026,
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
   *(As built: directly behind the exact type, in front of the interfaces - `generic List` was an ordinary class parameter before and ranked
   there; section 7.)*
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
    existing tie rule). *(Overridden by the owner's decision on point 3 of section 6: it fits only an `any[]` overload, else the call throws
    and asks for the cast.)*
- **`undefined`** fits every parameter equally, as today.
- **A width** (`int[8][]` next to `int[]`): overloads by width alone are allowed statically. At run time a typed array knows its width, so
  the choice works for arrays. For a *type argument* (`List<byte>` next to `List<int>`) the run time could not tell them apart until the
  TYPING item "width of a `byte` type argument at run time" was built (23.12.2026): since then the two are overloads (`native/5682`). The
  width of an array inside a type argument (`List<int[8][]>` next to `List<int[]>`) followed on the same day (`native/5692`).
  A variable of a number literal (`var a = [1]`) is an `int[]` (`float[]`) and picks that overload, also next to a narrower one (23.12.2026).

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

## 7. As built (22 December 2026)

The rule is in SPEC 5.4.3 ("The full type"); the mechanics in [TYPES](TYPES.md) ("The full type of a parameter") and BYTECODE.md
("Überladungs-Deskriptoren", feature level 4 `FullTypeOverloads`). Cases: `native/5657`-`5663`, `5671`-`5678`, `types/3221`-`3228`.

**Signature and duplicate check.** One function makes the signature text of a parameter (`fcSigOfParam`, `native/forge/typeref.c`): the
resolver's duplicate check, the checker's overload key and the compiler's descriptors all use it. `E4000` when every parameter has the same
text. The name of a parameter, `defined` and a default value are no part of it.

**Ranking** (section 3). The scores of SPEC 5.4.3 are kept (scaled, so that there is room between two steps); in each of the three rankers
(the checker's `StaticScore`, the VM's `vmScoreFull`, the generated C's `OverloadScoreExpr`) a full type gives:

| argument for parameter | rank |
|---|---|
| an `int[]` for `int a[]`, a `List<string>` for `List<string>`, a byte buffer for `byte a[]`, `2m` for `float:m` | exact |
| a number in another unit of the dimension, or where only the dimension or `:any` is declared; a number with a unit where none is declared | exact, less 1 to 3 |
| an object of `X` for `generic X` (a typed array for `any a[]` does not fit since rule 1 of TYPE_RELATION_EXCEPTIONS) | exact, less 4 |
| a value for a parameter typed with a type parameter (`T a[]`, `List<T>`) | exact, less 5 |
| an object for an interface with type arguments, by its variance (`List<Dog>` for `IEnumerable<Animal>`); an array for `IEnumerable<int>` | where interfaces rank |
| anything for `class`, `any` | as before |

`generic X` ranks directly behind the exact type, not behind the interfaces as section 3 proposed: before this build a `generic List`
parameter was a class parameter like `List<int>` and ranked there, and a program with `M(generic List)` next to `M(IEnumerable<int>)` keeps
its meaning.

**Literals** (decision on point 2). A literal with values is typed by its values and ranked like a typed array. An argument without a type of
its own - `[]`, a literal that would take the element type of two different parameters, a lambda without parameter types - that fits two
overloads alike is the compile error `TC056` (docs/tools/errors.md), in lax mode too.

**An array without an element type** (decision on point 3; DECISIONS Nachtrag 22.12.2026 (5), point 2: no exception to "cast
required"). It fits only an `any[]` parameter, always; with none the call throws the `ArgumentException` that asks for the cast. The first
build kept one exception - where the overloads declared a single array type at a position, the array went there - and it is gone: the one
call that needed it (`new ToolPath(entry[0], entry[1], entry[2])` in `packages/graphics`) has the cast `entry[2]!float[]`. An array the
checker passes to the typed array parameter of the overload it chose is typed as that parameter at the call site; that also holds for an
argument of a static array type (the cast `x!float[]`) where the other arguments are `any` and the fitting overloads declare the same array
type there. An `any a[]` parameter itself takes an array without an element type and no other (TYPE_RELATION_EXCEPTIONS rule 1, built the
same day): a typed array given through `any` no longer ranks "exact, less 4" for it, it does not fit.

**Literals are strictly typed** (DECISIONS Nachtrag 22.12.2026 (5)). In an overloaded call a literal with values is typed by its values
first: `S.A([true])`, `S.A([1.5])` with only `A(int a[])` and `A(string a[])` are `TC002`. A literal whose target is an array of `string`
holds only strings - `string s[] = [true]`, `string s[] = [1, 2]` are `TC001` (`TC002` for an argument), in lax and strict mode, and the
message names the copy-cast (`copy!string[] [1, 2]`), which converts the elements. The run time agrees: an array without an element type
whose elements are no strings is not typed as a `string[]`. An int in a literal for an array of `float` stays.

**What stays `E4000`** (rule: where the run time cannot tell two full types apart, the pair is no pair of overloads, and the message says
why):

- the width of a single number (`int n` next to `int[8] n`; a value carries no width).

The rest is told apart since 23.12.2026: a number that is a type argument keeps its width and its unit, the numbers of an array inside a type
argument too (`List<int[8][]>` next to `List<int[]>`, `List<float:m[]>` next to `List<float[]>`), and an array of arrays chooses by the unit of
its numbers (`float:m a[][]` next to `float:s a[][]`; a `: any` or a dimension alone has no test).

**Arrays whose element type the run time could not test** (DECISIONS Nachtrag 22.12.2026 (5), point 4: "Die sollten definitiv zur Laufzeit
getestet werden, wenn sie nicht zur compilezeit bewiesen wurden"). A typed array of rank 1 carries the unit of its numbers, the type
arguments of its objects (`List<int> a[]`), the signature of its lambdas (`int lambda<int> a[]`) and `class` (`class a[]`, an array of
objects, arrays and buffers; `new class[n]` itself stays an array without an element type - the packages use it as a store for every
value - and the declaration it goes to types it). So `float:m a[]` next to `float:s a[]`, `List<int> a[]` next to `List<string> a[]` and `int lambda<int> a[]`
next to `string lambda<string> a[]` are overloads, chosen by the checker and, through `any`, by what the array carries; `generic List a[]`
takes the array that was made as one (arrays are invariant: a `List<int>[]` is no `generic List[]`). An array of numbers with a unit is no
array of plain numbers (it does not rank for `float a[]`). Cases: `native/5674`.

**Lambda types** (DECISIONS Nachtrag 22.12.2026 (5), point 4, and (6)). A lambda value carries the types of its parameters and of its
result (TYPES "A lambda at run time"): a lambda literal those it declares or was given by its target, a method reference those of its
method. Overloads that differ by a lambda signature are chosen by the checker (by the types of the lambda, of the lambda variable, or of
the method a reference names - `S.L(S.Twice)` chooses the overload whose lambda type the method fits, of an overloaded method the pair that
fits; several fit: `TC056`, none: `TC038`) and the call carries the choice as a binding hint. A lambda that came through `any` is ranked by
its signature; a lambda without types (`x => x`) fits every lambda type of its parameter count, and where the best overload then ties with
one that differs only in the types of a lambda type, the call throws an `ArgumentException` that asks for the cast (`f!(int lambda<int>)`)
instead of running the first one silently. Constructors are overloaded the same way (`construct(int lambda<int> f)` next to
`construct(string lambda<string> f)`; a `new` carries the binding hint too). Cases: `native/5671`-`5673`, `types/3227`.

**Units.** A number carries its unit, so `U(float:m)`, `U(float:s)` and `U(float)` are overloads, static and through `any`; a number in
another unit of the dimension goes to the overload of that dimension (converted).

**Overriding.** A method of a derived class replaces the inherited one when the full types are the same (or one side is untyped or names a
type parameter); `M(float a[])` next to an inherited `M(int a[])` is another overload.

**Program file.** Feature level 4 (`FullTypeOverloads`): a descriptor is `kind\x07signature[\x08test]`. A VM of level 3 refuses such a
program ("This program needs fire feature level 4"); the prelude has such parameters, so - as with levels 2 and 3 -
every program is of level 4 in practice. The level also covers what the
build of nested array types (DECISIONS Nachtrag 22.12.2026, point 2) had added without one: array and lambda types as type-argument texts, a
written `any` type argument, `TypeArray` with a rank above 1.
