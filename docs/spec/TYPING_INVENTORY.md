# Typing inventory (20 December 2026)

What the type checker and the run time do **today** (branch `clippy`, after the merge of the run-time type arguments), measured with small test
programs in lax and strict mode, in the VM and as native programs (gcc). It is the starting point for [TYPING](TYPING.md): every finding below is
either a bug against its principles or a question listed there. Nothing was changed for it.

Notation: OK accepted, ERR error, W warning (lax mode), "bare" = `TC001` "Cannot assign a value of type 'X' to 'y' of type 'Z'" without a reason.
Lax and strict differ only where the type of the value is not known (`any`, `class`), for units (`TC006`), `defined` (`TC022`), a cast that can
never succeed (`TC013`) and `TC034`.

## 1. Compile time: holes (accepted, but wrong)

| # | Case | Note |
|---|---|---|
| S1 | any array into `IEnumerable<string>`: `int[]`, `Dog[]`, `byte[]` (variable, argument, return, field) | `Assignable` takes every target `string` as fine (D14) - also as an element type of `IEnumerable<string>`; `List<int>` → `IEnumerable<string>` is ERR |
| S2 | `Animal[]` → `IEnumerable<Dog>` (a downcast) | `Assignable` takes classes related in either direction; `List<Animal>` → `IEnumerable<Dog>` is ERR |
| S3 | `int[]` → `IEnumerable<float>` | `List<int>` → `List<float>` is ERR |
| S4 | a byte buffer into `int[]`, `int[8][]`, `float[]` | the run time always throws |
| S5 | lambda types: `lambda<Dog>` → `lambda<Animal>`, `lambda<IB>` → `lambda<IA>`, `Animal lambda` → `Dog lambda`, the literal `lambda<Animal> = (Dog d) => …` | parameters must go the other way |
| S6 | method references with a parameter or result that is a downcast (`lambda<Animal> = W.Of` with `Of(Dog)`) | against SPEC 4.2.2 |
| S7 | `class` → `string` silent in lax mode | `any` → `string` is W/ERR |
| S8 | `any` → `byte[]` without a warning | `any` → `int[]` is W/ERR |
| S9 | a cast that can never succeed by its type arguments (`IGA<int>` value `!IGA<string>`) | no `TC013` |

## 2. Compile time: too strict (rejected, but right)

| # | Case | Note |
|---|---|---|
| T1 | a type argument that is generic itself must be equal: `List<IGB<int>>` → `List<IGA<int>>`, `List<Box2<int>>` → `List<Box<int>>`, `List<List<Dog>>` → `List<List<Animal>>`, `Box<List<Dog>>` → `Box<List<Animal>>` | bare TC001; `IGB<int>` → `IGA<int>` alone is OK |
| T2 | `word` → `int[8]` … `int[64]` | SPEC 8.2: a word goes into an `int[N]` |
| T3 | `string` → `IEnumerable`, `IEnumerable<char>` | SPEC 1: `IEnumerable` takes strings (SPEC 8.5 names only arrays and buffers) |
| T4 | `class` → `int`, `class` → `int[]` an error in lax mode | SPEC 5.1: a warning in lax mode |

Messages: an error caused by a type argument has a reason text only when the arguments are plain classes; nested generics, value-type arguments
and generic interfaces get the bare `TC001`.

## 3. Run time: unchecked (a wrong value passes)

| # | Case | VM | native |
|---|---|---|---|
| R1 | implicit `char` (local, parameter, return value) takes a string, an int, a float | passes | passes |
| R2 | an array, a buffer, a string into an `IEnumerable<T>` declaration (parameter, return value, field, variable): the element type is not checked (`string[]` as `IEnumerable<int>`, a buffer as `IEnumerable<string>`) | passes | passes |
| R3 | `x!IEnumerable<int>`, a type parameter `T` = `IEnumerable<int>`, of a `string[]` | rejected | passes |
| R4 | `int lambda<int> g = anyValue`: only the number of parameters is checked; a `(int) => "str"` goes in and `g(1)` returns `"str"` | passes | passes |
| R5 | a unit cast or `:unit` of a value from `any` crosses dimensions (`5kg` → `5000cm`) | passes | passes |
| R6 | `Json.Deserialize<List<int>>("{\"a\":1}")` gives an empty list | passes | passes |

## 4. Run time: too strict (a right value is rejected)

| # | Case | VM | native |
|---|---|---|---|
| X1 | `List<IB>` → `List<IA>`, `List<IGB<int>>` → `List<IGA<int>>` (interface extends interface), cast and implicit | rejected | rejected |
| X2 | `IB[]` → `IA[]`, `IGB<int>[]` → `IGA<int>[]` (the checker accepts it) | rejected | rejected |
| X3 | `x!IEnumerable<int>` of an `int[]` or a buffer; `T` = `IEnumerable<int>` given an `int[]` | rejected | passes |
| X4 | a string as `IEnumerable<char>` (cast, `is of IEnumerable`) | rejected | rejected (cast); the declaration passes |

## 5. VM and native differ

| Case | VM | native |
|---|---|---|
| `x!IEnumerable<int>` of `int[]` / `string[]` / a buffer | rejected | passes |
| `T` = `IEnumerable<int>` given an array | rejected | passes |
| a string into an `IEnumerable<…>` declaration | rejected | passes |
| `Sum(anyString)` with `IEnumerable<int> xs` | "Parameter 'xs' is of type IEnumerable, not String." | "Variable 'x' is an int, not Char." |
| `$type` `"List<string>"` into `List<int>` | "... not List<string>." | "... not List<any>." |

## 6. Checked correctly (VM = native)

`any` → `int`, `float`, `bool`, `word`, enum, class, interface, `IB` value into `IA`, `int[]`, `List<int>`, `List<List<int>>`, `Dictionary<string,int>`,
`List<Dog>` → `List<Animal>`, `IEnumerable<int>` ← `List<string>` (rejected); parameters, return values, fields, properties, the type parameter `T` of a
`Box<int>`, element writes through `any` into a `List<int>`, a `Dictionary`, an `int[]`; calls on `any` (wrong argument types and counts, missing
members); `Json.Deserialize<T>` (everything but R6); `reflection` (`Reflect.Set`, `Member.Set`, `Reflect.Call`, `Reflect.New`); a lambda in `any`
called with wrong arguments (by its own typed parameters). Compile time: value types among themselves, units, `defined`, classes, interfaces
(`IB` → `IA`), downcasts, generics with plain class arguments, `Dictionary`, arrays of classes, `E4088`, returns and arguments like assignments.

## 7. Conversions instead of errors (documented)

`string` takes every value as its text (D14; also a `Dictionary<string, …>` key through `any`: `5` becomes `"5"`); `byte[] b = intArray` copies
into a new buffer (8.4.2); a buffer element wraps (`300` → `44`); `int x = any5kg` takes kg from its value (a local takes the unit of its value).

## 8. What cannot be written

No type `object` (`E4016`; the object type is `class`); no `is of List<int>` (`E3041`) and no `is of int[]` (`E3066`); no typed `foreach` variable
(`foreach (int i in …)` is `E3055`); no generic return type in a lambda type (`List<Dog> lambda<int>`, `E3046`).

## 9. Untyped package surface (rough count)

127 public methods returning `any` in `packages/` (data 23, ui 22, reflection 15, linq 15, mcp 6, json 4, …), 36 public `any` fields or properties,
4 raw `List` members, 49 `any` returns in the prelude; every native (`natives.def`) is untyped.

## 10. Code locations

**Type checker** (`native/forge/`): `CheckAssignableAt` (typechecker1.c:570) - `TC022`, then `CheckClassAssignable` (:418; `CheckElementAssignable`
:347 with `ElementRelation` :332 compares class names only, `CheckRawFormAssignable` :381, `DerivesFrom` :687, `InterfaceClosure` :726),
`CheckArrayKeepsType` (:452, `E4088`), `CheckDynamicAssignable` (:532), then `Assignable` (:641) - false gives the bare error (:587). `Assignable`:
any target `string` fine (:643, the cause of S1); array into `IEnumerable<T>` by element (:644); lambdas by `Assignable(target, value)` for the
parameters (:655, the cause of S5); classes fine if related in either direction (:670, the cause of S2/S5 inside lambdas and `IEnumerable`); type
arguments only `any`, equal or a plain class upwards (:678, the cause of T1). Callers: argument typechecker1.c:1750, return typechecker2.c:320,
initializer :444, field :844, assignment/element :1845, property typechecker3.c:845, lambda literal :1267, method references ~:255, `TC013`
`CastPossible` :1009.

**VM** (`native/vm/`): `vmHolds` (vm_run.c:226: a lambda by its parameter count only - R4), `vmIsOfName` (:125/:136: arrays and buffers are
`IEnumerable` only by the plain name - X3; strings never - X4), `vmTextFits` (:384; :402 lets a different interface head through - not reached
today because `vmTypeTextIsOf` (vm_core.c:1495) does not follow an interface's extended interfaces - X1), `vmObjFitsTText` (:424: not an object →
true), `vmTypeArgsFit` (:543: not an object → true - R2), `vmFitsDeclared` (:569).

**Native** (`native/runtime/fire_rt.h`, `native/forge/gen/`): `targFitsAt` (fire_rt.h:6220: needs `isA`, NULL for interfaces - X1; :6228 the same
latent pass), `objFitsTArgs` (:6247: not an object → true - R2/R3), `fitsTArg` (:6289), array typing (~8030, `isA` lists :1644/:1765 - X2);
`HoldsExpr` (cppgenerator.c:1534: `IEnumerable` holds array, buffer and string), `isof_IEnumerable` (:2457: no strings), the type-argument check only
for objects (:1494), the cast (cppgenerator6.c:649). `char` without `defined` gets no guard (bytecode.c:455, typeref.c:153 - R1).
