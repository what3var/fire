# Typing inventory (20 December 2026)

A measurement of 20 December 2026: what the type checker and the run time let through or refused wrongly **before** the rules of [TYPING](TYPING.md) were built. It is kept because TYPING and
comments in the code use its numbers (S1, T1, R1, X1 ...); it does not describe today's behaviour, and its line numbers are those of that day. What holds now is in TYPING and [SPEC](SPEC.md).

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
| R5 | a unit cast or `:unit` of a value from `any` crosses dimensions (`5kg` → `5000cm`) - closed as allowed (owner, 21.12.2026): a cast converts, plain `:` across known dimensions is the warning `TC053` | passes (allowed) | passes (allowed) |
| R6 | `Json.Deserialize<List<int>>("{\"a\":1}")` gives an empty list | passes | passes |

Phase 4 (21.12.2026, TYPING section 8): R1 is closed (a `char` takes a char or `undefined`, VM and native; case `native/5620`); R4 is closed as far
as the run time knows the lambda - the types its parameters were written with are compared with the declaration's (`CheckLambdaTypes`), and the
result, which is not known before the call, is checked at every call of a lambda whose type names one (`native/5622`, `5623`); R6 is closed (an
object is no list, a `$type` must fit the declared type of its place, `JsonException` with the path; `native/5624`). R5 is closed as allowed
(owner, 21.12.2026): SPEC 3.1 says `:` never fails and `5kg:cm` is `5000cm`, also through `any`; the type checker warns for plain `:` across known
dimensions (`TC053`; `native/5641`). R4 is strict for a declared `any` parameter too (owner, 21.12.2026): a typed lambda parameter does not take
every value (`TC002`/`TC038`, the `ArgumentException` at run time; `native/5640`). R2 and R3 went with phase 2. Since Nachtrag (5) (21.12.2026) R4
holds for every store: an assignment, a `with` and a `return` check a lambda as a declaration does (only a value the type checker proved to fit is
not checked, there and in declarations); a lambda from `any` wants a cast as an object does (`x!lambda<int>`, `x is of lambda<int> l` keep the
parameter types), and `lambda<T>` checks against the type argument of `T` (`native/5642`-`5644`, `types/3194`-`3195`). Since Nachtrag (6) the cast has a
form with the return type (`x!(int lambda<string>)`, `x is of (int lambda<string>) l`), `x!lambda`/`x!lambda<int>` take what they do not name from the
lambda declaration they go to (`TC055` without one), a lambda type in a declaration names its return type (`TC054`), and a lambda is checked where it
is passed to a parameter typed by a type parameter bound to a lambda type, to a `lambda<T>` of a generic method whose type argument was found from the
other arguments, and to `: base(...)` and `base.M(...)` (which get `TC002` now) - `native/5645`-`5646`, `types/3196`-`3198`; a call through a receiver of type `any`
still does not check a method's `lambda<T>`.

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

Phase 4 (21.12.2026): none of these rows differs any more. The first four went with phase 2 (both engines reject); the `$type` row gives
`$.xs: expected 'List<int>', found 'List<string>'.` in both (`native/5624`).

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

*Phase 4 (21.12.2026; the line numbers above are those of the inventory):* `char` gets its guard in `fcDkOf` (bytecode.c) and `fcGuardNeeded`
(typechecker1.c); a lambda's parameter types are in its proto (`paramTypes`, compiler2.c `CompileLambda`/`CompileMethodRef`) and its `Lam.ptypes`,
compared by `checkLambdaTypes` (fire_rt.h; emitted after `CheckLambdaSignature` by `EmitCheckLambdaSignatureIfNeeded`, compiler.c), the call's
result guard is put by `CallLambda` (typechecker3.c); since Nachtrag (5) the type checker marks the stores it cannot prove (`lambdaStores`, the
proven initializers `provenLambdas`: `NoteLambdaStore`/`NoteLambdaInit`, typechecker1.c) and the compiler checks them (`EmitLambdaStoreCheck`,
compiler2.c; since Nachtrag (6) also a call's argument: `CheckArguments` with `TypeMentions`, the type built from the static type by `StTypeRef`,
`CompileArgs`; the lambda cast's type from its target: `InferLambdaCast`, `lambdaCasts`; the base arguments: `CheckBaseArgs`, typechecker3.c; `TC054`:
`CheckLambdaReturnTypes`, typechecker4.c); a parameter of a type parameter is `t:$k@Class` in the text, resolved by the running code (`checkLambdaTypesT`, `lamTArgDesc`,
fire_rt.h; `vmLamTRes`, vm_run.c; `xLamTypesText`, cppgenerator8.c); a store through an array of unknown type is `CheckElementWidth` (`checkElementWidth`,
fire_rt.h; marked by `InferAssign`, typechecker2.c); JSON checks the declared type in `jsBuildObject` (`jsCheckDeclared`, fire_json.h).

## 11. Phase 0: what the new rules would reject (measured 20 December 2026)

Measured with a report of the type checker made for it (not in forge any more; [TYPING](TYPING.md) section 8, phase 0) on branch `clippy` (7e8ff900): every package project (`forge test
<project> --filter <none>` where it has a `testing/` folder, so its tests are checked with it; else `forge build <project> --check`), the spark projects
(`tools/spark`: app, services, api and the 12 extensions, with the `testing/` folders of app, services and api), the 24 sample projects, every
`tests/cases/*/*.fire` alone (`forge bytecode`; 1230 of 1507 compile, the others fail by design or need what a case alone lacks - their places before
the error are counted) and the prelude (reached by every run). A place is counted once (file, line, code), in the area of the project whose own
source it is. The packages behind a project come from a dist of the same state. The cases 3100-3104 written for the diagnostic are not counted.

| Area (packages: per package, `-tests`: its `testing/` folder) | TN01 | TN02 | TN03 | TN04 | TN05 | TN06 | TN07 | all |
|---|---|---|---|---|---|---|---|---|
| packages/circuits | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 2 |
| packages/compression | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| packages/compression-tests | 0 | 0 | 5 | 0 | 0 | 0 | 0 | 5 |
| packages/data | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| packages/data.mysql | 0 | 0 | 7 | 0 | 0 | 0 | 0 | 7 |
| packages/data.postgres | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 1 |
| packages/data.sqlserver | 0 | 0 | 10 | 0 | 0 | 0 | 0 | 10 |
| packages/graphics | 0 | 0 | 4 | 0 | 0 | 0 | 3 | 7 |
| packages/graphics-tests | 0 | 0 | 2 | 0 | 0 | 0 | 0 | 2 |
| packages/hash | 0 | 0 | 3 | 0 | 0 | 0 | 1 | 4 |
| packages/http | 0 | 0 | 11 | 0 | 0 | 0 | 3 | 14 |
| packages/i2c | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| packages/io | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 1 |
| packages/random | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 2 |
| packages/scene3d | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| packages/spi | 0 | 0 | 1 | 0 | 0 | 0 | 1 | 2 |
| packages/ui-tests | 0 | 0 | 2 | 0 | 0 | 0 | 0 | 2 |
| packages/usb | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| packages/usb-tests | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 1 |
| packages/windows | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| prelude | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| samples | 0 | 0 | 3 | 0 | 0 | 0 | 0 | 3 |
| spark | 0 | 0 | 11 | 0 | 0 | 0 | 2 | 13 |
| spark-tests | 0 | 0 | 4 | 0 | 0 | 0 | 5 | 9 |
| tests/cases/diag | 0 | 0 | 0 | 1 | 0 | 0 | 0 | 1 |
| tests/cases/native | 7 | 7 | 101 | 3 | 0 | 0 | 14 | 132 |
| tests/cases/syntax | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 1 |
| tests/cases/types | 2 | 1 | 8 | 1 | 0 | 0 | 0 | 12 |
| tests/cases/vm-rf | 0 | 0 | 1 | 0 | 0 | 0 | 0 | 1 |

| **packages (sum)** | 0 | 0 | 50 | 0 | 0 | 0 | 16 | 66 |
| **spark (sum)** | 0 | 0 | 15 | 0 | 0 | 0 | 7 | 22 |
| **samples** | 0 | 0 | 3 | 0 | 0 | 0 | 0 | 3 |
| **tests/cases (sum)** | 9 | 8 | 111 | 5 | 0 | 0 | 14 | 147 |
| **prelude** | 0 | 0 | 0 | 0 | 0 | 0 | 1 | 1 |
| **all** | 9 | 8 | 179 | 5 | 0 | 0 | 38 | 239 |

TN03 by kind: `int` → `byte` 120 (nearly all a store into an element of a byte buffer), `int` → `int[8]` 26, `int` → `word` 10, `int` → `int[16]` 8,
`int[64]` → `int` (an `#intwidth 32` program) 4, `word` → `byte` 3, `float` → `float[16]`/`float[32]` 4, `word` → `float` 2, an `int` into an
element of an `int[32]` array 2.

Examples (file:line, the code):

- **TN01** `tests/cases/types/2902-arrays-and-type-arguments-of-classes-go-only-up.fire:23` `List<Shape> upList = new List<Circle>()`;
  `:24` `Box<Shape> upBox = new Box<Circle>()`; `tests/cases/native/5152-an-array-or-a-list-of-classes-passed-up-checks-what-is-stored.fire:13`
  `List<Shape> ls = lc`; `tests/cases/native/3720-kovarianz-decisions-d10-ein-listdog-ein-bagdog-u.fire:34` `List<Animal> la = dogs`; `:33`
  `U.InBag(bag)` (a `Bag<Dog>` for a `Bag<Animal>`).
- **TN02** `tests/cases/types/2902-...:22` `Shape up[] = new Circle[1]`; `tests/cases/native/1657-new-dogn-ist-ein-dog-array-auch-in-any-es-geht-n.fire:35`
  `Animal fresh[] = new Dog[2]`; `tests/cases/native/5152-...:8` `Shape shapes[] = circles`; `tests/cases/native/3720-...:35` `Animal aa[] = pack`.
- **TN03** `packages/http/http.fire:3085` `frame[2] = n / 256`; `packages/data.mysql/mysql.fire:546` `out[i] = h1[i] # h3[i]` (two bytes, xor -
  the type of the operands is not followed); `packages/data.sqlserver/sqlserver.fire:153` `two[1] = hi >> 8`; `packages/graphics/graphics.fire:211`
  `bytes[i] = (bytes[i] * r + 127) / 255`; `tools/spark/services/01_trace.fire:232` `SparkTrace.beat[0] = now` (an `int` into a `word` buffer).
- **TN04** `tests/cases/types/3020-an-array-keeps-its-element-type-a-declaration-does-not-retype-it.fire:35` `byte raw[] = new int[2]`;
  `tests/cases/diag/0360-class-b.fire:5` `B.Fill(ints)` (an `int[]` for a `byte[]` parameter); `tests/cases/native/2680-bytes-byte-x-und-byte-x4-sind-puffer-print-lengt.fire:13`
  `a = plain`; `tests/cases/native/2710-word-puffer-aus-maschinenwoertern-word-a-word-an.fire:21` `a = plain` (`int[]` → `word[]`), `:57`
  `ms.Read(n, 0, 1)` (`word[]` → `byte[]`).
- **TN05** none: no `x ! T`, `x !T`, `x! T`, `copy ! x` or `copy! x` anywhere.
- **TN06** none.
- **TN07** `native/tables/prelude.fire:1764` `public byte[] Bytes() { return __ResourceCall(2, this.Id) }`; `packages/graphics/graphics.fire:138`
  `public byte[] ReadBytes() { return __GRPHFbReadBytes(this.Id) }`; `packages/data/data.fire:237` `byte[] Bytes(any column) { return this.Get(column) }`;
  `packages/hash/hash.fire:53` `return this.Update(data)`; `tools/spark/app/FileTypes.fire:303` `IO.File.WriteAllBytes(to, bytes)` - all 38 are
  `any` into a byte buffer without a cast (S8); no `class` into `string`, no downcast inside `IEnumerable<…>` was found.

**What it means for the plan.** Covariance of classes and arrays (TN01, TN02) occurs only in test cases written to show today's behaviour (17
places in 4 cases: `types/2902`, `native/1657`, `native/3720` - the case of D10 -, `native/5152`), a lambda type that is too narrow (TN06) nowhere -
phase 2 changes no package, no spark source, no sample; those cases are rewritten to show the new errors. Conversions inside containers (TN04) are 5 places, all in
test cases. The work of phase 3 is the narrowing stores (TN03): 179 places, 68 of them outside `tests/cases` - mostly byte buffers filled from an
`int` in the protocol code (`http` 11, `data.sqlserver` 10, `data.mysql` 7, `graphics` 4, `hash` 3) and spark (`services/01_trace` writes `int`s into a
`word` buffer, `58_devices` copies a `List<int>` into a buffer); the rest is `tests/cases/native` (101). Many are provably in range by a little more
analysis than phase 0 does (the xor or or of two bytes, `x >> 8` of a 16-bit value, a ternary of a byte and a literal); a range of the operands' types
in phase 3 removes them before anything is migrated. TN07 (38, `any` into `byte[]`) belongs with the typing of the natives (section 9): the natives
that return a buffer get the type `byte[]` and the places go away. Phase 2 and phase 3 can each be one step.
