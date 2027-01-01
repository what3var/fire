# Exception rules of the type relation - inventory

**Status: inventory of 22 December 2026.** The build of DECISIONS Nachtrag 22.12.2026 point 4 (`List<any>` takes only a `List<any>`)
listed every special case it found in the type relation and changed none. The owner asked for the list ([DECISIONS](../DECISIONS.md),
Nachtrag 22.12.2026 (3)). Function names are those of the report (`native/forge/typechecker1.c`, `native/vm/vm_run.c`,
`native/runtime/fire_rt.h`); the list was not re-checked line by line afterwards.

## Decided / built

| # | Rule | Decision |
|---|---|---|
| 1 | Array elements `any` fit both ways: `any[]` takes `int[]` and the reverse (`ArrayElementFits`, `TypeFitsAt`) | 22.12.2026: strict, as `List<any>` - **built** 22.12.2026: checker (`ArrayElementFits`; a literal is made for its target), cast and `is of` (`arrCastFits`), stores and overloads at run time (array element code 14 "no element type", descriptor test `X`). Rank 1; of an array of arrays the run time checks the outer array only. There is no spelling for "an array of any element type": such a parameter is `any`, `class`, `IEnumerable<T>` or `T a[]`. Cases `native/5675`, `types/3228` |
| 3 | Missing nested type arguments are not compared: `List<generic List>` and `List<List<int>>` fit both ways (`SameTypeArg`) | 22.12.2026: `generic List` into `List<int>` needs a cast - **built** 22.12.2026 (`SameTypeArg` compares a type with and one without type arguments at every depth; the run time already told them apart). At the top level it stays rule 13 (lax: a warning with the run-time guard). Cases `native/5677`, `types/3228` |
| 12 | A fresh `new X<any>()` is refused whatever the variance: `ISink<int> s = new Sink<any>()` is an error although `in T` allows it (`CheckRawFormAssignable`) | 22.12.2026: to be corrected - **built** 22.12.2026: an `in T` position takes the `any` of a fresh object or of a class with fixed type arguments (`CheckRawFormAssignable`, the run time allowed it already); `out T` and invariant positions stay refused. Cases `native/5676`, `types/3228` |
| 17 | A `byte` type argument is `int` at run time; widths are not kept (`fireEnumFitsTA`, `vmEnumFits`) | built 23.12.2026: a number as a type argument keeps its width and unit (SPEC 5.4.3, `native/5682`); what is left: a narrow array or a buffer read as an enumeration is also one of the plain kind (`IEnumerable<int>`) |
| 18 | A lambda value is known at run time only by its parameter count: `a is of (int lambda<int>)` is true for every one-parameter lambda | 22.12.2026: the run time gets the full signature - **built** 22.12.2026 (SPEC 4.3 "A lambda at run time", TYPES; `lambdaSigFits`). A lambda without types still fits every lambda type of its parameter count. Cases `native/5672`, `5673` |

## Open - static (type checker)

| # | Rule | Where | Note |
|---|---|---|---|
| 2 | A type argument that is a type parameter, `undefined` or an error already reported is open and fits everything | `RelOpen` | smaller since 26.12.2026: a type parameter **of the code around** is a type of its own - `List<T>` into `List<int>` and `T[]` into `any[]` need a cast (`paramsStrict`). Open stay the type parameters still to be found of a call, `undefined`, and an error already reported |
| 4 | In containers "no unit" and `unitless` are the same; a `: any` unit takes every unit | `SameValueType` | |
| 5 | The width of an int is not compared inside containers (arrays have `E4088`) | `ValueFits` | belongs to rule 17 |
| 6 | A `string` target takes every value (D14) | `ValueFits`, `TypeFitsAt` | owner's decision D14; warnings `TC034`/`TC037` exist |
| 7 | `char` widens to `int`, `int` to `float`, and the `word` rules | `ValueFits` | the usual widenings |
| 8 | `class` as a value behaves like `any`; a `class` target takes objects, arrays and buffers | `TypeFitsAt` | |
| 9 | Arrays, buffers and strings count as `IEnumerable<T>` / `IReadOnlyList<T>` although they are no classes | `IsEnumerableName` | |
| 10 | A lambda that passes `any` is refused by a typed parameter, except at the loose places (`await on`/`fire on` lambdas, probe handlers) | `LambdaParamTakes`, `anyArgsLoose` | the loose places are the exception |
| 11 | A lambda that gives a value fits an `undefined lambda` (the value is discarded) | lambda relation | owner's decision of 21.12.2026 (7) |
| 13 | `generic X` into `X<int>` or `X<any>` only with a cast (lax: a warning and a run-time guard) | `CheckGenericAnyAssignable` | a rule, listed for completeness |
| 14 | `any` wanted in an `out` position takes every type | `TypeFitsAt` | this is the variance, no exception |

## Open - run time

| # | Rule | Where | Note |
|---|---|---|---|
| 15 | An unknown type argument (empty text) is not checked at all | `vmTypeArgsFit`, ClassGuard in `cppgenerator.c` | programs of an older forge, places the checker could not type |
| 16 | An object made without known type arguments counts as `any` for each | `vmTTextIsAny`, `targIsAny` | with `TC045` (type arguments are mandatory) this should only come from rule 15 |
