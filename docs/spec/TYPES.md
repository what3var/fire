# Gradual typing

Goal: a leaner and faster native backend (and VM) by proving types where the program states them, without losing what the dynamic language can do today
(reflection, properties by name, probes/bindings, units from data).

## Starting point (measured before step 1; the steps below changed it)

* The parser already keeps `TypeRef` for declarations, parameters, return types, fields, `catch` and `is of` (then `src/fire/Ast/TypeRef.cs`; today `native/forge/typeref.c`), and `var` exists.
* **Annotations are not enforced.** `int x = 3; x = "hello"` and `int y = "text"` run and print the string; a parameter `int a` accepts `"s"`. Types are documentation only.
* The native backend therefore treats every value as a tagged `Value`; every method call goes through `call_<name>_<argc>` (a switch over all registered classes), every field
  access through `gf_/sf_/fp_<name>` (a switch over class ids). In the 3D sample that is about a quarter of the generated lines; the C++ compiler already drops the unused ones.

## Steps

0. **Inventory** (this document): what carries types, what is enforced, what a dispatcher costs.
1. **Make annotations mean something (checker only, no codegen change).** A new pass after the resolver computes a static type for every expression where it can
   (literals, annotated variables/parameters/returns/fields, `new`, `var x = <typed expr>`), with a distinguished `dynamic` type for everything else.
   Incompatible assignments, arguments and returns between two *known* types are reported (first as warnings, `E`-codes in `ErrorCatalog`, later errors by project setting).
   `dynamic` never reports, so existing code keeps running. Units stay out of the first cut (`int` vs `int:m` is the same type here).
2. **Runtime guard for annotated slots that the checker cannot prove** (`int x = f()` where `f` is dynamic): a cheap tag check at the assignment, throwing a catchable
   exception, switchable per project. This makes the annotation a promise the backend may rely on.
3. **Backend use.** Typed locals/params of `int`/`float`/`bool` unboxed in C++ (and typed opcodes in the VM); calls on a receiver with a proven class go straight to the
   method (virtual only if a subclass overrides it); field access by index without the `gf_` switch. Everything unproven keeps the dispatcher.
4. **Units in the type** (`int:m`, `float:unitless`): static unit mismatch errors where both units are known; `::` / `:` coercions typed.
5. **Optional strictness**: a project/file setting `types: strict` makes `dynamic` an error outside explicit `dynamic` declarations.

Each step is independently shippable and tested VM == native.

## Status

Step 1 is in: the type checker (then `src/fire.Compiler/TypeChecker.cs`; today `native/forge/typechecker*.c`) runs after the resolver on the code of the user (not the preludes and libraries). It reports conflicts between two known types as `TC001`
(assignment, initializer, field), `TC002` (argument of a method or constructor with exactly one candidate; with several, a call whose arguments all have a known type that no overload takes - typechecker3.c NoOverloadFits, SPEC 5.4.3; the operators of a class and the single method of a base-type extension the same way, SPEC 5.11, an argument of type `any` to the single one of them as to a single method; the built-in operators between built-in types where both types are known - a string only in `+` and the order of two strings, a bool only as `b!int`, a char as its code, SPEC 1.1; an operand of `&&`/`||` that is no bool, an operand of type `any` there as to a single method) and `TC043` (`==`/`!=` of two kinds that are never equal - `undefined` at run time; always a warning, SPEC 1.1) and `TC044` (an `undefined { }` branch of an `if` whose condition is a `defined bool` - it never runs; always a warning, SPEC 5.10.1; `!`/`&&`/`||` of `defined bool`s are a `defined bool`, with an operand that may be undefined the result may be) and `TC003` (return value, reserved); in lax mode as warnings, in strict mode as errors (since 13 December 2026 a conflict between two *known* types is an error in both modes, see Decisions).
Select the mode with `--types lax|strict` (compiler switch, wins), the project setting `typeChecking`, and `#lax` / `#strict` in a file (wins for that file). The editor shows the same diagnostics while
typing. `var x` without an initializer is the error `E4058` (fields declared `var name` in a class stay allowed: the libraries use them as untyped fields). Step 2 (the language and the standard library): `any`, `class` for objects only, no `var` fields/properties (`E4059`/`E4060`), untyped parameters reported (`TC004`), the unit `: any`. Step 2b: return types - a method without one is reported (`TC005`; constructors, destructors and operators are exempt), `undefined` is the type of "nothing", a bare `return` is `return undefined`, and a method that returns a value or nothing declares the value's type (`undefined` fits every type); calls of static methods (`Class.Method()`) are looked at too, and operators may carry a return type (`bool operator==(any o)`). The generated code of the `.fxml` markup is typed. All preludes and the UI
library are typed (fields, properties, parameters, callbacks with their number of parameters) and a test compiles every import in strict mode with the checker looking at the library code, too
(`FIRE_TYPECHECK_ALL=1` does the same for a build).

Step 3a: arrays (element types from declarations, `new`, literals; elements, `length`, `foreach`), indexers (`operator[]`), strings (`s[i]` is a `char`, `Length`), typed
lambdas (parameter and result types from the target or from the lambda's own declaration, arity of calls and assignments), `fire` blocks (with their `taking`/`with`
variables), `class extends`, interface signatures (`TC004`/`TC005`) and calls of lambdas in fields and variables are checked.

Step 3b: generics - type arguments in declarations (`List<int>`, nested, on base classes and interfaces), substitution of the type parameters in fields, properties,
methods, constructors and indexers, `foreach` over an `IEnumerable<T>` (or via `GetEnumerator()`/`GetCurrent()`), a `List<any>` (every type argument `any`), which does not go where a type argument is fixed; type arguments are required (`TC045`) and `generic X` is the type of an `X` with whatever type arguments (below);
interfaces are types; `List<T>`, `IEnumerable<T>`, `IEnumerator<T>` in the prelude (at runtime nothing changes: no specialisation - except the loop variable of
`foreach`, checked like a local `T v = element`, see "Local variables" below).

Step 3c: units (SPEC 3.5) - a value carries its unit in the static type (literals, declarations, `:`/`::`, the algebra of `+ - * /` and the comparisons). A declaration
with a unit converts a value of the same dimension into it (at run time `CheckUnit`, an `int` that does not fit is an `OverflowException`), another dimension is `TC006`;
a declaration without a unit takes the unit of its initializer (`int a = 5mm`), otherwise it is unitless (only `var` stays free, and an initializer of unknown unit leaves it free), `: any` takes every unit, `: any m` every unit of one dimension; the unit can stand at the type (`float:m Len()` converts the return value); a `float` declaration converts a whole number into a float. Where the compiler cannot see the unit of a value
that goes to a unitless declaration, it emits a run-time check. A whole number converted into a coarser unit is `TC007` (always a warning). Properties carry a unit
(`float X : m { get ... set ... }`: the setter's `value` and the getter's result are converted); Scene3D declares its lengths (`: m`, parameters `: any m`) and angles (`: any`).

Conversions from the context (SPEC 3.1, 3.2): `x!`, `x:` and `x:!` have a static type. In a binary operation the checker mirrors the compiler's anchor rule
(`TypeChecker.InferOperands`, `Compiler.EmitCoercedOperands`): the one operand that asks takes the kind and the unit of the anchor, two that ask become unitless and keep
their kinds. A value that goes to a declaration (`Infer` with an expected type: an initializer, an assignment, an argument, a `return`) takes the declared `int`/`float`/
`char`/`word` and the declared unit. Where the anchor's kind and unit are known the checker records the conversion (`ResolveResult.FixedCoercions`) and the compiler emits
`CoerceType`/`CoerceUnit`/`RelabelUnit`/`ConvertWidth` with that fixed target instead of `CoerceTypeDynamic`/`CoerceUnitDynamic`/`RelabelUnitDynamic`; an anchor of unknown
type (`any`), an int of a wider width next to an int anchor (`!int` would cut it) and `==`/`!=` with an anchor that may be undefined keep the run-time instructions. The
static type is never more than the run time gives: an anchor declared `any` gives `any`, and a whole number that `:` takes out of its dimension (`5mm:unitless` is `0.005`,
`2km:unitless` is `2000`) is "an int or a float" - `any` for a declaration (so `int n = a:unitless` keeps its run-time check), a float when it is computed with a float.
`FIRE_ANCHOR_AT_RUNTIME=1` (tests: `Compiler.AnchorAtRunTimeOverride`) makes the compiler ignore the recorded conversions of binary operations; the tests run every case
both ways. What always fails is `TC013` (`x!` next to a string or a bool), a whole number rounded into a coarser unit `TC007`. Because the fixed conversion relies on
the static unit of the anchor, a number parameter without a declared unit whose default value is not a plain number (`float d = 1cm`, `int n = undefined`) has no static
unit in its body: the run time checks such a parameter for no unit either (`DeclaredKind.Of`), so it holds the unit of the default or of the argument.

Step 3e: generic methods (`R Select<R>(R lambda<T> fn)`, `static Box<U> Of<U>(U value)`) take their type parameters from the arguments, one after the other
(`IEnumerable<T>` from a `List<int>` or an `int[]`, `R` from the result of a lambda argument; what is not found is `any`). Linq is typed: `Linq.From(xs)` is a `Query<T>`,
`Where`/`Take`/... keep `T`, `OrderBy`/`OrderByDescending`/`Order`/`OrderDescending` give an `OrderedQuery<T>` (a `Query<T>` that is an `IOrderedEnumerable<T>`; only it has `ThenBy`/`ThenByDescending`), `Select<R>`/`Zip<U, R>`/`Aggregate<A>`/`Sum<R>` take their result types from the lambdas, `First`/`Last`/`Min`/`Max` return `T`,
`ToList()` a `List<T>`; the operators of a `List<T>` are the same, those of an array take `any` (at run time nothing changes). A member that a fully known class does
not have (`e.Mesage` on an `Exception`) is `TC008`, a call with a number of arguments no overload takes is `TC002`. If the static type of a receiver is not `any`, only its known members can be used: on a receiver whose class or interface is fully known these are errors in lax mode too (since December 2026) - reading or assigning a field or property the class does not have (`TC008`, also `with { .x = ... }`), calling a method it does not have (`TC008`), a call whose method name exists but no overload takes that number of arguments (`TC002`; arguments with a default value may be left out; also `M(...)` without `this.` in the class), a member an interface type does not declare itself or over the interfaces it extends (`TC008`/`TC002`: `(s!IShape).Radius` is an error, `(s!Circle).Radius` is fine, `(s!any).Radius` is checked at run time only), `resume` on a value whose type is known and is no `Exception` (`TC008`, SPEC 7.5) and `new C(...)` with a number of arguments that no constructor of `C` takes (`TC002`; a class without a constructor takes none). Through `any` all of them stay dynamic (the run-time `MissingMemberException`/`ArgumentException`); a call inside an expression tree stays a warning in lax mode (a provider may translate it), reading an unknown member there and in a selector (`lambda field<C>`) is the error. A class with a base that is not known is not checked. The same rule for the other types that are not `any` (since December 2026, errors in lax mode too): a string, a char, an int, a float, a bool, a word, an enum value, an array (a buffer: `byte[]`, `word[]`, `any[]`) and a lambda have only their built-in members (BuiltinMembers: `Length`, `ToString()`, `ToBytes()`, `HasFlag`, the buffer methods, `Bits`), the methods of the base-type extensions (the classes `$string`, `$char`, `$int` - also for an enum value -, `$float`, `$bool`, `$array` of the prelude, the program and its packages) and the ownership methods: another member is `TC008`, a known method with a number of arguments it does not take `TC002` (typechecker3.c IsKnownValueType/ValueHasMember/ReportMissingValueMethod). A call of a lambda value whose type is known with a number of arguments the type does not take is `TC002`, an error in lax mode too; a lambda literal with default values (paramCount -1) keeps the number it needs at least (`FcST.required`) and is checked against that range. `throw x` of a known type that is no `Exception` (nor `IException` or an interface derived from it) is `TC039` (an error; CheckThrown); a `catch` of such a type is `TC040` (CatchVariableType) and a class that implements IException without deriving from Exception `TC049` (CheckExceptionInterfaceImplementation); the variable of an untyped `catch (e)` and `catch threads(e)` is an `Exception` (SPEC 7.1, 7.3). A value of an enum has no member of the enum type (`m.Off`: TC008 "A value of enum 'Mode' has no ..."). Assignments to fields and properties without
`this.` (also inherited ones) are checked like those with it. A `private`/`protected` member that the code may not use is `TC012` (an error in lax mode too, with the
message of the `AccessDeniedException`): on a receiver whose class is known (also `this`, a member without `this.`, `ClassName.Static`, `new`, `base.M()` and the
call of the base constructor), when every class the object can be denies it (a derived class that declares the name again with another access leaves it to the
run time); `any` and reflection are checked at run time. A method, property or operator that replaces an inherited one without `override` is `TC014`;
`override` on one that replaces nothing (nothing of that name and parameters in the base classes) is `TC015` (an error in lax mode too; SPEC 5.1). A member of an interface is public (a class implements it with a public method or property, `E4063`), so a call
through a value of an interface type has nothing to report. A class that implements an interface has, per method of it, a method of the name and number of
parameters whose parameter types are the interface's - by fully qualified name for classes, interfaces and enums, by kind for numbers (not by unit), by element
for arrays, with the interface's type arguments put in - or `any`/untyped/a type parameter in the class, or a class or an interface the interface's class derives from or implements (contravariance: `Take(Shape)`
implements `Take(Circle)`, through a chain of bases too; a class that only shares a base does not); an interface's `any` wants `any`, and the result fits the
interface's (covariance): otherwise `TC041`, an error in lax mode too (since December 2026; typechecker2.c CheckImplementations, SPEC 8.5). Classes and interfaces are assigned
only upwards (since December 2026, errors in lax mode too, with the code of the place - `TC001`/`TC002`/`TC003`): a value whose static type is a class or an
interface goes only into its class or interface, a base class or an interface it implements or extends; a downcast (`Circle c = shape`) needs the cast
`shape!Circle`, and types without a relation are refused (typechecker1.c CheckClassAssignable, SPEC 5.1). Only classes and interfaces the checker knows count.
Since phase 2 of [TYPING](TYPING.md) every place compares by one relation (typechecker1.c `TypeFitsAt`/`TypeFits`): arrays and the type arguments of classes
are invariant - `Circle[]` into `Shape[]` and `List<Circle>` into `List<Shape>` are errors in lax mode too, like a downcast and unrelated element types (the
element type stays at run time; the array cast `x!Circle[]` only checks it); an interface's `out T`/`in T` lets its type argument go up/down
(`IEnumerable<Circle>` into `IEnumerable<Shape>`), an interface that extends one maps its type arguments to it; an array, a buffer and a string are an
`IEnumerable<T>` and an `IReadOnlyList<T>` of their element type (`Count`, since 21.12.2026); lambda types are `<in P…, out R>`; `class` takes objects,
arrays and buffers, not a string (`is of class` the same). The position of an `out T`/`in T` in an interface is checked at its declaration (`TC052`).
A typed copy (`copy!T x`, `flat!T x`, `copy$T x`, `copy! x` with the type of its target; SPEC 2.4) has the static type `T` and converts every
element at run time (the prelude's `__CopyTo`); a target that is no List, Dictionary or array, or `copy! x` without a typed target, is `TC050`.
`is of List<int> l` and `is of int[] a` test the type arguments and the element type (SPEC 6) and narrow like `is of Circle c`. A value whose type is not known - a declared `any`, the type `class`, or a value the checker has no type for (an element
of a raw List, a member or a call on `any`, a native without a declared type) - into a class, an interface, an enum, `int`, `float`, `bool`, `char`, `word`,
`string` or an array of these needs a cast (`a!Circle`, `a!string`, `a!int[]`) or a test that narrows it: a warning in lax mode, an error in strict mode
(typechecker1.c CheckDynamicAssignable, one rule since December 2026; not reported: a lambda, a value of a type parameter, a number of either kind, a value
whose expression already has an error or is a `throw` - FcST.silent, typechecker2.c Infer). The checker types a few results the prelude declares `any`
(typechecker3.c MathResult, EnumNameResult): `Math.Abs/Min/Max/Clamp/Round/Floor/Ceiling` of values of one number type, `Mode.Name(v)`; `x + "text"` with
an `x` of no known type is a string unless a class declares `operator+` (typechecker2.c InferBinaryType). The array cast is parsed as a type reference
with `arrayRank` (parser.c CastArrayRank), compiled to `OP_CastTo "int[]"` and checked by `arrCastFits` (runtime/fire_rt.h: the VM in vm_run.c
vmArrayCast, the C backend in cppgenerator6.c) - no element is converted. **Flow narrowing** (typechecker2.c, "flow narrowing"): where `x is of T` succeeded (the `then` of an `if`, a `while` body, the
rest of an `&&`, the `else` of a negated test, after an `if` that leaves when the test fails, a conditional expression) a local variable or parameter `x`
has the static type `T` until a statement assigns it; a pattern `x is of T y` declares `y` there (the parser lowers it to `x is of T && ((y = x!T) is alive)`
with `T y` declared before the `if`/`while`, so the walkers and backends see nothing new; reading `y` where it is not bound is `TC042`). Fields, elements,
calls, globals a method or a lambda assigns, and the code of lambdas and methods inside the region are not narrowed. DerivesFrom resolves the bases where the class is declared (`Shape` in namespace UI is UI.Shape, also next to a global Shape),
and a class whose bases are interfaces only derives from no other class. A property of an interface has its declared type and unit through a value of the interface; writing
one the interface declares without `set` (or reading one without `get`) is `TC016` (an error in lax mode too). An interface that extends others (`interface
IConnection : IO.IStream`) is assignable to each of them without a cast, and its members include theirs (SPEC 8.5).
`byte` and `word` are raw data without a unit (SPEC 8.10/8.10a): a value with a unit stored there, or a unit at such a declaration, is `TC017` (an error in
lax mode too). `word` is a static type of its own: `word` and `int` meet only by a cast (`n!word`/`n$word`, `w!int`/`w$int`; a literal that fits
goes into a `word`), a `word` into a `float` or a `byte` too (`TC001`, [TYPING](TYPING.md) 4.2, phase 3); `word op int` and `int op word` are `word`, with a float `float`.

**Widths** (December 2026, [TYPING](TYPING.md) 4.2, phase 3; `NumberWhy`/`NumberRange` in typechecker1.c): a single number widens implicitly
(`byte`/`int[N]`/`char` → `int`, a narrower `int[N]` → a wider one, `int` → `float`, `float[N]` → `float`); a narrowing store wants `x!T` (checks:
`ConvertWidth` with flag 16, `CoerceType` with the bit 0x40) or `x$T` (cuts) - `TC001`/`TC002`/`TC003` in both modes - unless the range analysis
proves the value fits: literals, `&` with a mask, `|`/`#`/`>>`/`/`/`%`/`+`/`-`/`*` of proven ranges, a choice, a cast to the width, and the type
of anything else (the types `Infer` records in `numberTypes`). A compound assignment and `++`/`--` are not checked (they cut, as in C#). A value
of type `any` into a width is the warning of lax mode and checked at run time; into an element of a buffer or an array of a width the compiler
emits the checking `ConvertWidth` before the element store (`ResolveResult.checkWidths`), a returned one too. Nothing is converted inside a
container: an `int[]` into a `byte[]`, `float[]` or `IEnumerable<float>` is `TC001` with `copy!byte[] x` / `copy$byte[] x` in the message.

Known gaps: `SelectMany` and the selector projections (`SelectMember`, ...) are `Query` of `any`.

Step 3 (backend use), first part: the native generator (then `src/fire.Native/CppGenerator.cs`; today `native/forge/gen/`) proves types from the bytecode itself, with the same fixpoint as
the ownership analysis (`VarRef`): every stack slot carries a static type (an `int`, `float` or `bool` without a bit width, and the static unit of a number),
joined where paths meet; every variable (local, global, parameter) joins the types of everything stored into it, and a variable written through a pointer,
a parameter or a value of unknown type is unknown. Instructions that are not taught about types forget the types of the slots they write, so an
unknown instruction can never make the generator believe a wrong type. Globals are trusted only in the main program (a method can run before their declaration). Two more kinds are
known where the generator made the value itself: a machine word (`KindWord`: a conversion into a `word`, an element of a word buffer, word arithmetic) and a buffer
(`KindBuf`: `byte a[n]`, `new byte[n]`, `word a[n]`, `new word[n]`; bytes or words) - word arithmetic and comparisons, `byte`/`word` stores of a known int and the
elements and `length` of a known buffer are written out in C (a checksum loop over a byte buffer: about ten times faster). The locals themselves stay 16-byte values;
`uint8_t`/`uintN_t` C variables for `byte`/`word` locals are not done (ROADMAP 13, item 2).
With the types known the C++ is the operation itself: `+ - * / %` (ints wrap; `/` and `%` by 0 throw), the comparisons and the conditional jumps (no
`truthy`), `-x`, `!b`, `x++`/`x += k`, no ownership bookkeeping for numbers (`HoistValue`, `adopt` after a call). Units: `+ - %` and the comparisons
of two numbers of the same unit keep it, `* /` with a number without a unit keep the other one, a float plus a number of another unit of the same dimension
is converted by the factor of `alignUnits` (looked up once per pair), `:`/`::` and the unit check of a declaration disappear where the unit is already
the right one. The return type of a method is the join of its `return` values; a call of a known method (static, base, initializer) or a dispatcher call
whose candidates all return the same type gives it. In a loop like `for (int i ...) { sum += i % 7 }` the generated code is plain C++ on the
`Value` fields (30M iterations: 0.19 s -> 0.027 s; `float:m len = len + 0.5mm`: 0.67 s -> 0.071 s).

Step 2 (the guard): a parameter or field declared `int`/`float`/`bool` holds that kind or `undefined` (nullable), checked at run time (`DeclaredKind`):
the parameters at the end of the prologue of a method (`GuardLocal`), the fields in their setter (VM: the slow route and one compare in the inline
cache; native: `sf_`), static fields on every assignment. A whole number for a `float` becomes a float, another kind is an `ArgumentException`, a number
declared without a unit and without an initializer (or with a number literal as initializer) is converted into `unitless` (another dimension:
`UnitMismatchException`; an initializer with a unit gives the declaration that unit, checked where it is assigned as before, so its unit is not static). With that the generator types parameters and fields
too: the type "kind or undefined" runs the C++ operation behind a test of the kind (`a.kind == K_Float ? Float(a.f * b.f) : mul(a, b)`; the generic
function throws for `undefined`). The result of a call of a function whose `return`s were not seen yet is "nothing yet" (it joins to the other side),
and which scopes need an ownership list is found again in every round, so a type that becomes known later still makes the code lean.

Objects of a known class: `new C(...)` and `this` in a method of `C` give the type "an object of `C` or of a class derived from it", carried
through variables like the other types. A field of such an object is read and written by its index (the fields of a base class come first, so the index
is the same in every derived class; the declaration's unit and kind checks stay, unless the stored value's type already fits), and a method that no
derived class overrides is called directly instead of through the dispatcher (a destroyed object still throws). An object with probes (its flag 2)
is written through the setter, which tells them - one compare per write, every other object is written by the index. Properties, members with an
access check, ownership methods and programs with threads or actors keep the helpers.

Parameters and fields declared with a class (`Point p`, `Node next`) are a promise, too: `undefined` or `is of` the class, checked like the
numbers (VM: `GuardLocalClass` at the end of the prologue, `FieldInfo.RequiredClass` in the setter and the inline cache; native: `isof_` in the
prologue and in `sf_`). Interfaces and type parameters with `where` are checked roughly, by the same guard: the declaration is encoded as
alternatives of conditions (`DeclaredType`: `is of` a class, interface or basic type, `is in` a unit) - an interface by the classes that declare
it (`IEnumerable` also takes arrays, buffers and strings), `T` by its `where` (a single `is of` a class also gives the native type of an object of
it). The type arguments are kept at run time: an object keeps those of its `new` (`ObjectInstance.TypeArgs`, natively a pointer `targs` in the
object head to an interned list of `TArg`s; `new Box<int>()` costs one pointer, `class IntBox : Box<int>` gives them through
`RuntimeClass.BaseTypeArgs`, `new Box<T>()` inside generic code takes them from the running code), and a call of a generic method gets those the
type checker found (`SetTypeArgs` before the call, `TakeCallTypeArgs` in the method: `Scope.TypeArgs`, natively `ctargs`). A `T` whose type argument
is known is checked exactly (`Box<int>`: only an int - a whole number for a `float` is converted; `Cage<Dog>` with `where T is of Animal`: only a
`Dog`); with `any` for it (`new Box<any>()`) by its `where` alone, and `T` without `where` not at all. `any` and `class` stay unchecked.
**A declaration with type arguments (D10) takes only an object with them - and an object without known ones has `any` for each** (since 19 December 2026, DECISIONS "the raw
form is `List<any>`", option 1): a `new List<any>()` (`targs` is null or holds `any`) is no `List<int>`, for every generic class (`Dictionary`,
`HashSet`, a class of the program; a class derived from one, `class Bag : List<any>`, too). The check of the type arguments treats "none" and `any` against a fixed
argument as a conflict (VM `vmTypeArgsFit`: `vmTypeArgOfAt` tells "no type argument" from "not reached"; native `ClassGuard`: a null `th_` fails unless the
declaration's own is `any`, `targIsAny`), with the message of the
check and what to write instead (`guardTypeArgsFailed`, `vmTypeArgsFailed`: "... is of type List<int>, not List<any> (an object keeps the type arguments it was made with:
write 'new List<int>()')."). A declaration `generic List` takes every list; **a declaration `List<any>` takes only a `List<any>`** (since 22 December 2026, DECISIONS
Nachtrag 22.12.2026 (4) - the exception that a declared `any` took every type argument is gone): the compiler writes a type argument `any` of a declaration as `any` into its
DeclaredType text (`DeclaredTypeOfCore`; an empty one stays "not known here - not checked": a type parameter without a type argument, an array of a type parameter), the VM compares
it like every other (`vmTextSame`: `any` wanted is the same only as `any` had; `vmTypeArgsFit` skips only the empty one), the native check gets `FIRE_TARG_ANY` for it (`ClassGuard`;
`targSameAt`), and by the variance an `out T` still takes everything for `any` (`targFitsAt`/`vmTextFits`: `IEnumerable<any>` reads a `List<int>`) while an `in T` turns it around
(`vmTArgFitsAt`/`targFitsVar`: an `ISink<int>` is no `ISink<any>`). The type checker: `SameTypeArg` (an invariant place: `any` only with `any`; a type parameter or a value of an
error already reported stays open), `TypeFitsAt` in an `out`/`in` place, `CheckGenericAnyAssignable` (a `generic List` into a `List<any>` wants the cast `x!List<any>`). The type checker reports what it knows - a `new` or a class that fixes its base's
type arguments (`CheckRawFormAssignable`, an error in both modes, the code of the place: TC001/TC002/TC003) - and puts a guard on a local or a return value
whose static type leaves a fixed type argument open (`fcTypeArgsUnproven`: a `generic List` into a `List<int>`).
**Arrays of arrays, of lambdas and of generic objects carry their whole element type** (since 22 December 2026, DECISIONS Nachtrag 22.12.2026 (2)): the element type of a typed
array of objects is an entry of `g_arrClasses` (`ArrTyped.unit`, `TU_CLASS`) - for a class its DeclaredType text, now with the type arguments of a generic class (`List<int> ls[]`:
display `List<int>`, the check `objFitsTArgs`/`vmObjFitsTText` beside the class), for a lambda type `lambda/N`, and for an array of arrays an entry of its own keyed
`[<element code>]<text of the inner entry>` (display `int[]`, `Dog[][]`, `byte[]`; the check `arrOfFits`: an inner array that is typed has exactly that element type - arrays are
invariant -, one without a type becomes one when every element fits, as a declaration types a literal; `arrBufFits` for buffers). `TypeArray` with a rank above 1 types the inner
arrays as before and then each level outwards (`vmTypeArrayCode`, the generator's `TypeArrayOuter`); no opcode and no file format changed. The width and the unit of the innermost numbers are part of the entry
(`int[8][]`, `float:m[]`: `ArrClass.display`), a unit `: any` as written; `defined` is checked on the innermost arrays and is no part of the outer entries. The type argument an element is (`T` of `class extends T[]`, of `T items[]`, of
an `IEnumerable<T>`) is the text the compiler writes for the same type as a type argument (`TypeArgText`: `int[]`, `Dog[][]`, `List<int>`, `lambda/1`; the VM `g_vmArrTArg`, the
generator `ArrKeyTArgText`), so a `List<int[]>`, a `Box<int lambda<int>>` and a `Dictionary<string, int[]>` check what goes in (`vmHoldsArrayText`, `HoldsExpr`) - before, a type
argument that was an array or a lambda type was not known at run time. The table of the VM holds 256 entries (64 before).
**Type arguments are required, and `generic X`** (since 21 December 2026, DECISIONS Nachtrag (7); SPEC 5.8): a generic class or interface named without
type arguments is `TC045` in both modes - a declared type, `new`, a base, a cast, `is of` (`CheckTypeArguments`, a walk over the type references of the
program's own sources; not the element class of `new X[n]`, `x!X[]` and `is of X[]`). `generic X` (`FcTypeRef.anyArgs`) is the static type "an X with
whatever type arguments" - the class without type arguments (`args == NULL`), shown as `generic X` in messages: every `X<...>` fits it, out of it into an
`X<int>` a cast is wanted like for `any` (`CheckGenericAnyAssignable`: TC001/TC002/TC003, a warning in lax mode, an error in strict mode; the run time
checks), a read through it gives a value whose type is not known, a write is left to the run time. `generic` before a class that is not generic is
`TC046`. In the program file and at run time `generic List` is the declaration `List`: no check of type arguments. **Interfaces and nested type arguments** (since 19 December 2026, DECISIONS Nachtrag 19.12.2026 (3)): the compiler gives every
class the type arguments of the interfaces it implements, in terms of its own type parameters (`RuntimeClass.interfaceTypeArgs`: `List` `IEnumerable` `$0`,
`Dictionary` `IEnumerable` `KeyValuePair<$0,$1>`, closed over the interfaces an interface extends; in the program file the interface name carries them,
`IEnumerable\x05$0`). What an object has as a class or an interface (`vmTypeArgFrom` in the VM, `ViewToken` of the generator and the `targOf_<Class>_<k>`
functions natively) walks its chain: the class itself, its interfaces, then its base with the type arguments it gives it. A raw object has `any`. A type
argument that is itself generic keeps its type arguments (`new List<List<int>>()` has the type argument "List<int>", nested texts `Name<a,b>` with `any` for one
not known; natively a `TArg` with `head`, `args`, `nargs`, `objArg` - an object's type arguments as that head - and `asArg` - a type argument's own as a class
or interface of its chain; one made at run time from type parameters, `List<T>`, by `fireTArgCompose`). The comparison is the same in the VM (`vmTextFits`)
and natively (`targFits`): `any` wanted takes everything, `any` had fits only `any`; the same, or one that is of the wanted one, with its type arguments as
that one compared the same way, nested; a head that is an interface the run time cannot follow compares its arguments in pairs when it is the wanted one and
passes otherwise. A `T` whose type argument has type arguments checks them too (`fitsTArg`/`objFitsTArgs`, `vmObjFitsTText`). `Json.Deserialize<List<int>>`
makes a `List<int>`, its elements read as that type (`"[1, \"x\"]"` is the `JsonException` "$[1]: expected 'int', found a string.", as for a field), nested
alike; `Type.Of<T>()` of a `List<int>` is the class `List` (`__type_arg` gives the head). A cast `x!List<int>` checks the same at run time
(`vmCastTypeArgs`, `castTArgsFailed`: "Cannot convert a value of type 'List<any>' to 'List<int>'.").
**Hybrid generics (native):** a call of a generic method whose type arguments are constant and include `int`, `float` or `bool` (`Max(i % 7, 3)`)
calls a copy of the method made for them, in which those parameters are numbers of that kind without a unit - typed operations instead of generic
ones; the call site tests the arguments when their types do not already say so and calls the generic method otherwise (`5cm` through `any`). One
copy per method and type arguments, object types share the generic one. 30M calls of `Max`/`Clamp`/`Sum3` with ints and floats: 0.96 s -> 0.09 s.
A type parameter found to be `int` becomes `float` when a later argument is a float (`Max(2, 3.5)`), and the whole number is converted at the call,
so the call takes the float copy. Copies are also made for the constant type arguments of classes (`new Acc<int>()`, `class IntBox : Box<int>`,
passed on to base classes) and for the calls the program makes; a generic method starts with a **trampoline** that sends a call whose type
arguments and arguments fit a copy there - so calls through the dispatcher, lambdas and generic code reach the copies too. Methods of
`Acc<int>`/`Acc<float>`, partly through `any`: 0.30 s -> 0.20 s for 25M calls.
A type parameter of the running method or class is passed on as a type argument (`Outer<V>` calling `Nested(v, 3)`, a generic class passing
`item` or `this.item`); a lambda made in generic code takes the ones it uses along (SetTypeArgs before MakeLambda, `LambdaValue.TypeArgs`,
natively `Lam::targs`; its body names the i-th `$i@`, nested lambdas pass them on).
**Number type arguments carry their unit:** `int` is a whole number without a unit (like a declared `int`), `int:cm` one in cm, `int:any` one in
any unit, `int:any m` one of a dimension (`Box<int : cm>`; texts in ObjectInstance.TypeArgs, `DeclaredType.NumberDemand`). A value of the kind is
converted into the unit (`Value.AdaptToUnit`; another dimension is a `UnitMismatchException`). The type checker keeps the unit when it replaces
`T` (`Put(5mm)` on a `Box<int : cm>` is TC007, `Put(3kg)` TC006). Natively a `TArg` has its kind and a conversion function (`taa_N`); the copies
of generic methods are made for a known unit (`int : cm` too), and in a copy for the type arguments of a class a field of `this` declared `T`
is typed (its setter converts every value into the type argument; `Acc<int>`/`Acc<float>` with two `T` fields: 0.48 s -> 0.36 s).

**Local variables** are checked at run time where the type checker cannot prove their declaration (`int x = someAny`, `Dog d = animal`,
`T w = other`; a conflict it reports stays a warning in lax mode, and the program runs on as before): `ResolveResult.LocalGuards` marks the value, the compiler emits `GuardTop` (int/float/bool, without a unit demand - a local
takes the unit of its value) or `GuardTopType` (DeclaredType). A value whose static type already fits is not checked, so typed code pays nothing.
Their type "object of the class or undefined" reaches the
fields and methods directly, too - the object is tested to be one (`kind == K_Class`), and `undefined` takes the helper, which reports it. A
comparison with `undefined` of a number, a bool or an object of a known class is a test of the kind (unless a class overloads `==`). A linked
list walked through typed parameters and fields (`Step(Body first, float dt)`, `b.pos.x`, `b = b.next`) runs a third fewer instructions.

**The loop variable of `foreach`** over an expression whose static type gives its elements a type `T` that is not `any` (a `List<T>`, an
`IEnumerable<T>`, a class derived from one or implementing it - a local, a parameter, a field or a return value alike) is such a local: every element
goes in as into `T v = element` (since 19 December 2026, DECISIONS "Option (a)"; SPEC 5.8). The type checker puts the guard of `T` under the statement
(`LocalGuards`, GuardForeachVariable in typechecker2.c: the declaration ContextParamType makes of `T`, so a class keeps its type arguments and a type
parameter of the place is `$k@Class`), the compiler emits it after `GetCurrent` (EmitForeachGuard) - `GuardTop` for a number with the unit demand of
the type argument (`int`/`float`: none, like a parameter `int x` and like `T w = x` in a `Box<int>`; `int : cm` converts), `GuardTopType` for a class, an
interface, an enum or a type parameter, the conversion of a `string`. `undefined` passes when `T` holds it, as into `T v` (a type argument is never
`defined`, so over a `List<T>` it always does - `RemoveAt`/`Add(undefined)` leave it in a list; only a `defined` element type of an enumerator of its own would
refuse it, whose `GetCurrent` already checks its return), and so does a destroyed object (the class guard carries the mark `\x08` in front of its spec,
FC_PASS_DEAD_MARK: enumerating gives the dead elements of a container without an exception, SPEC 2.5 - where `Dog d = x` would be the
`DestroyedException`; the class of a dead object cannot be told any more); an assignment to the loop variable in the body is checked as for `int v` (DeclareLocalType). A raw
`List`, `any`, an array or a string are not checked (an array's elements are typed by the array), nor are elements typed as an array or a lambda. The
VM and the native code run the same instructions, so they throw the same exception with the same message ("Variable 'v' is an int, not String.") at the
line of the `foreach`. Natively the check is what makes the loop variable a number: after a `GuardTop` of a nullable `int`/`float` without a unit the
value is such a number or `undefined` (DeclaredResultType), so `total + v` stays a C number; over a `List<int>` the function made itself the element
already is one and the test is left out (GuardTopProven).

**Return values** are checked the same way: a `return` of a method (or getter) with a declared type whose value the type checker cannot prove
(`int F() { any v = ...; return v }`) is checked at run time ("Return value of 'F' ..."), so the declared type of a call holds for its result.

**Overloads chosen at compile time.** Where the static types of the arguments decide which overload by type a call takes (SPEC 5.4.3), the type
checker records the overload and what it assumed of each argument (`ResolveResult.OverloadHints`; a kind, a class or an interface - or nothing for
an argument all overloads take untyped). The compiler puts `OverloadHint` in front of the call. At run time the arguments are compared with the
assumptions (one test each): when they hold, the overload is taken without scoring the candidates, and the call site's inline cache keeps it
(`SiteCache.Guard` - a cache hit checks the assumptions again); when they do not (a lax program after a warning, a value from code that was not
checked), the call scores the candidates as before - the hint only saves time, it never changes the choice. No hint is made when the choice
depends on more than the static types: a dynamic argument where an overload is typed, a parameter typed with a type parameter of the class or one
with `where` conditions, or (on an object) a class derived from the receiver's that adds an overload of its own. The native backend does the same:
a hinted call tests the assumptions and calls the method directly. `FIRE_NO_OVERLOAD_HINTS=1` switches the hints off (to compare or to find a
wrong one).

**The full type of a parameter** (22.12.2026, SPEC 5.4.3, [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md)). Overloads differ by the full type of each
parameter. The checker's choice (`StaticScore`) compares the argument's static type with it through the relation (`TypeFits`); the overload
descriptor of a method keeps its kind (`k:array`, `c:List`, ...) and carries, behind it, the signature (`int[]`, `List<string>`,
`(int lambda<int>)`, `float:m`) and the test the run time makes for it (BYTECODE "Überladungs-Deskriptoren"). Three things follow from the
choice at compile time: an array passed to the typed array parameter of the chosen overload is typed as that parameter at the call
(`TypeArray`), so a literal or an array without an element type reaches it; a call the checker chose by the *types* of a lambda among lambda
types of one parameter count carries a binding hint (a `new` too: constructors are overloaded by lambda types, DECISIONS Nachtrag 22.12.2026
(6); a lambda without types says nothing at run time); and an argument without a type
of its own that fits two overloads alike is `TC056`. Where the values decide, VM and native code rank with the same scores
(`native/runtime/fire_rt.h`, `ovArrayScoreU`, `ovLambdaSigScore` and their neighbours). A method reference in an overloaded call is tried
against the lambda type of every candidate (`InferOverloadMethodRef`): one fits - that overload; several - `TC056`; none - `TC038`.

**A lambda at run time** (22.12.2026, SPEC 4.3; DECISIONS Nachtrag 22.12.2026 (3), point 1). A lambda value (`Lam` in `fire_rt.h`) carries,
besides the number of its parameters, one type descriptor per parameter and one for its result (`ptypes`: `k:int`, `c:Dog,Animal`, `a`
for `any`, empty for "not known") and the type texts next to them (`psigs`: `int[]`, `List<int>`, `(int lambda<int>)` - what says more than
the kind). The compiler writes both into the lambda's prototype (`LambdaFullSignature`): the declared parameter types, the result the checker
found for the body (`lambdaResults`: a number, `bool`, `char`, `string`, a class, an enum; a block that gives nothing or an array is "not
known"), for a method reference the method's. A lambda declaration checks a value against a text of the same shape (`CheckLambdaTypes`, the
`L<n>|<types>` test of an overload descriptor, the type argument `lambda/<n>/<types>`): `lambdaSigFits` lets a parameter take what the
declaration passes (its alternatives, the type text for arrays and classes with type arguments), wants the lambda's result among those the
declaration names, and passes whatever is not known. Typed arrays carry the same texts for their elements: the entry of an array of lambdas
is its lambda type (`(int lambda<int>)`), of generic objects the class with its type arguments, of numbers the unit, `class` for a `class
a[]`; `any a[]` is element code 14, "no element type", which types nothing and refuses a typed array.

Field access on something that is not an object (`undefined.x`, `5.x = 1`) is an `ArgumentException` in the native code as in the VM.
A scope that owns nothing (nothing in it creates an object or a temporary string) keeps no bookkeeping: hoisting a value out of it is
dropped, and so is its list (`leave` in every loop iteration) and that of the function when only the hoist needed it. In the linked list above the
instructions go from 685M to 418M (-39%).

Unboxed C++ locals (`int64_t`/`double` instead of `Value`) were measured and left out: with wrapper types for the typed locals the number of
instructions of a loop is the same to the instruction (62.0M each), and so is a loop over globals of the main program compared with locals
(13.0M) - the C++ compiler already keeps the fields of a `Value` that do not escape in registers and drops the stores of `kind` and `unit`.
The unit stays static in the type either way.

Typed opcodes in the VM were measured and left out, too: an instruction of the VM costs about 20 ns on the test machine whatever it does
(`s = t` - load, hoist, store - takes 65 ns, `s = s + t` 120 ns), so the test of the kinds in `Add`/`Lt`/... is a small part of it; what
costs is the dispatch of each instruction and the copying of `Value`s on the stack. Two cheap things were done instead: `HoistValue` (every
assignment) and the guards of the prologue (`GuardLocal`, `GuardLocalType`) go through the fast `Step` instead of `Execute`, and the main loop
(`RunLoopCore`, entered once) is compiled fully optimised straight away (about 4 % on the benchmarks). What would really help the VM is fewer
instructions (more fused ones, or registers instead of the stack) - a step of its own.

## Decisions

* **TypeChecking mode `lax` | `strict`.** Project-wide (project setting), per file (`#lax` / `#strict`), or by compiler switch. An incompatible assignment, argument or return between two
  *known* types is an error in both modes (since 13 December 2026, DECISIONS "Nachtrag 13.12.2026: ein bekannter Typfehler ist ein Fehler"); a value whose type is **not known** (`any`, `class`, a raw `List` element) into a specific type without a cast: `lax` a warning, `strict` an error (the run time checks it). `any` itself never reports in either mode.
* **`var` is inferred from the initializer only.** The initializer may be a value, another variable, a return value, or `undefined!TypeName` (a typed null). `var` without an initializer is
  illegal (unlike a declaration with a type). The type of a target never changes - at run time either: an assignment the type checker cannot prove
  (or a conflict it reported, a warning in lax mode) is guarded like one into a declared local (`GuardTop`/`GuardTopType`), so `var x = 0; x += 0.5`
  is TC001 and an `ArgumentException`, never a float in an int. `0.` is a float literal (the fraction digits may be left out), `0` an int.
  Where the type does not come from the initializer:
  - **An array made by `new T[n]` is typed at run time too** (December 2026): `var a = new int[n]` (a local or a top-level `var`) is an `int[]` for good, the array is typed as the one of `int a[] = new int[n]`
    (SPEC 8.4.2), so `a[i] = "x"` is the `ArgumentException` of a declared array (before it was an *open* array that took any value after the warning
    `TC001`); the backends need no escape analysis for it: the element type is a fact (the native build reads and writes the elements of such an array of a top-level `var` unboxed, with the array and the
    counters in C variables when only the main program uses them). The literal `[1, 2]` and `new any[n]` stay untyped.
  - **Every `new T[n]` is that array, in every position** (December 2026): `any a = new int[n]`, an argument, a return value, a field, a temporary. The compiler types the array right after its allocation (`NewArray`, `TypeArray` of the kind: `int`, `float`, `bool`, `char` of the program's width and no unit; natively packed from the start, `newTypedArray`).
    **An array keeps its element type for life** (decision of 13.12.2026): a declaration never retypes it - `int[8] b[] = a` for an `a` made by `new int[n]`, `float c[] = a`, `float:m c[] = a` are errors, `int` stays `int` and `int[8]` stays `int[8]`.
    The checker reports it where it knows both types (`E4088`, always an error: `new int[n]`, or the value of a variable, field, parameter or call that declares an array of numbers; not a literal, a cast or a type argument),
    otherwise it is the `ArgumentException` "An array of int cannot be stored where an array of int[8] is declared." (VM and native the same, `typeArraySlow`). Only a literal (`[1, 2]`, which has no element type of its own)
    is typed by the declaration that takes it. The array of a width or unit is made by the declaration with its size (`int[8] a[n]`, `float:m c[3]`). There is no open-array state any more (`Arr.open`, `arrOpenFits`, `arrRetypeOpen`,
    `AE_OpenFlag` are gone). The variable that holds it is `any` and free; the array is not. Where the checker knows the type of the array, a wrong element is `TC001` on the store.
  - `var x = undefined` takes the type of its first assignment (in the order of the source) - `TC020`, always a warning: the declaration should say it;
  - an initializer whose type the checker does not know (an `any[i]`, a call on an `any`), or `undefined` that no assignment types, is `TC019`: an
    error in strict mode, in lax mode a loud warning and the variable is `any`;
  - an initializer declared `any` (an `any` field, parameter or return value), or values of unrelated types (`c ? 1 : "one"`, `[1, "one"]`) make `any`
    with `TC020`; `any x = ...` says it on purpose and is quiet.
  Values of related types join: `int`/`float` to `float` (the whole number is converted at run time), objects to the nearest class or interface all of
  them are (`c ? new Dog() : new Cat()` is an `Animal`). The point of all this is that every variable has one static type the backend can lay out (a
  narrow value where it is known, the wide one only for `any`). For the same reason no operation has a type that depends on a value: `int / int` is an
  `int` (`7 / 2` is 3), a power of two ints an `int` (`2 ^ 3` is 8) unless its target is a `float` (then 8.0, SPEC 1.1). `var a = []` says nothing about its elements: `TC020`, an `any[]`
  (`int a[] = []` says it).
* **`defined` (SPEC 8.10b).** A static type of a value type carries what the checker knows about `undefined` (`StaticType.Null`): *defined* - a
  literal, the result of an operator, a `defined` declaration, a call of a method whose return value is `defined`, `trust x`; *may be undefined* - a
  parameter, field or property declared without `defined`, a call of a method of the program whose value type is returned without `defined` (`int F()`),
  a variable without an initializer, the literal `undefined`; *inferred* - a variable that was
  only given defined values so far (in the order of the source: a loop may give it something else later, so a `defined` variable still checks what it
  takes from it); *unknown* - everything else (the natives, the prelude, the packages seen from the code of the user). Inside a package (or a library of
  the project) the declarations of the packages count like those of the code of the user: a package is checked by the same rules (the strict check of the
  standard library, `FIRE_TYPECHECK_ALL=1`, keeps them free of findings); the code of the user takes the declarations of the packages at their word
  as well. `trust x` is defined whatever the checker knows of x.
* **Deriving `defined` (ROADMAP 13.9).** After the check, TypeChecker.Derive marks the parameters (ResolveResult.DerivedDefined) and returns
  (ResolveResult.DerivedReturns) of the methods and constructors of the code of the user that are certainly numbers; the compiler emits their checks
  like those of `defined` declarations (GuardLocal with the non-null bit, the return kind), so the VM checks them and the native backend passes C
  numbers. Each resolved call notes per parameter whether its argument is defined - or what it depends on: the returns of the method it is the result
  of (`ret:name/arity`) or a parameter of the calling method that its body never assigns; each method notes the same for its returns, and whether its
  last statement returns or throws. A greatest fixpoint over these dependencies decides. Excluded: a name a call could not be resolved for, used as a
  value or written as a string (not in a class with `[InferDefined]`); every method and constructor of a class without `[InferDefined]` when the
  program uses reflection (TypeChecker.ReflectionUsed: the class `Reflect` of the package is part of it); a method that overrides or implements one of a package or the prelude; the methods the language calls itself
  (`GetIndex`, `CompareTo`, ...); the constructors of base classes and of classes a `new` was not resolved for. The Linker switches the derivation
  off for a program that writes class metadata (a plugin) or has imports of its own; a debug build derives exactly like a release build (the debugger's
  `set` writes a value of the kind the variable holds, never `undefined`). Fields: DisqualifyFields leaves out every
  field of a class without `[InferDefined]` when the program (a package included) calls `Json.Deserialize` - `$type` in the text may name any class -
  and FieldCandidates every one when it uses reflection; `[InferDefined]` makes a class of a package a candidate too. What reaches a derived member of
  such a class from outside goes through the checks it is compiled with: `Reflect.Set`/`Reflect.Call` check the declared kind and `undefined`, and the
  message names the derivation ("Parameter 'by' (derived as never undefined: every call in the program gives a value) is an int and never undefined.",
  RuntimeClass.DerivedParameterWhat/DerivedFieldWhat); JSON reads a derived field like a `defined` one (0 when missing, `null` an error; the flag 0x80
  of the field's row adds the note). A value that may be undefined going into a `defined` parameter,
  field, property, variable or return value is `TC022` (a warning in lax mode, an error in strict mode); it is checked at run time either way.
* **Assignability.** `int` -> `float` is implicit (coerced). Everything converts implicitly to `string` (a `ToString` like in C#): a declaration `string` holds the text of what goes in, converted at run time
where the static type is not a string (DECISIONS D14; strict mode: the warning `TC034` for a value that is certainly no string; lax and strict mode: the warning `TC037` for a number, a char or a bool passed to a `string` parameter). Anything else between known types is a conflict.
* **Units** (step 4): if both types are known and only the unit is not, the site is a *unit adaptation* `b = AdaptUnit(a, targetUnit)` with three outcomes: same unit -> `a` unchanged;
  same dimension -> `a * factor`; otherwise `UnitMismatchException`. The factor is cached per (source unit, target unit) at the site; where the source unit is also static the whole thing
  folds at compile time (no-op or a constant multiply). A variable whose unit is statically known does not need a unit field in its unboxed representation at all.
