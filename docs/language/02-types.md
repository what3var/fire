# Types

fire is a typed language with a gradual type checker: what a declaration says is checked where the compiler can see both sides, and values whose type it
cannot know stay dynamic.

## The basic types

| Type | Values | Notes |
|---|---|---|
| `bool` | `true`, `false` | prints as `True`/`False` |
| `int` | 64-bit whole numbers | can carry a [unit](05-units.md) |
| `float` | 64-bit floating point numbers (`double`) | can carry a unit; 32 bit with `#floatwidth 32` |
| `char` | one 16-bit character | `'a'` |
| `string` | an immutable text | see [Strings](06-strings.md) |
| `undefined` | the value `undefined` | "nothing"; fits every type |
| `byte` | a whole number of 8 bits, 0 ... 255 | an unsigned `int[8]` without a unit (raw data) |
| `word` | the machine word of the target, unsigned | 64 bits on the desktop, 32 on the ESP32; no unit (see [below](#the-machine-word-word)) |
| `any` | every value | the type that accepts everything |
| `class` | every object, an array, a byte buffer | not a number, text or lambda; `is of class` tests the same |
| a class name | objects of that class or a class derived from it | `Circle c` |
| an interface name | objects of a class that implements it | `IEnumerable e` |
| `undefined lambda`, `int lambda<int, int>` | a lambda with that many parameters, its return type in front (required) | see [Lambdas](12-lambdas.md) |
| arrays | `int values[]`, return type `int[]` | see [Arrays](07-arrays-and-lists.md) |
| pointers | `int* p` | only in `unsafe` code, see [Native code](18-native-code.md) |

`bool`, `int`, `float`, `char` and `string` are **values**: assigning or passing them copies them. Objects, arrays and lambdas are **references**:
assigning them shares the same instance (see [Ownership](13-ownership.md)).

## Declarations and inference

```fire
int a = 5
float b = 2           // a float declaration holds a float: 2.0
var c = a * 2         // int - the type of the value
string s = "x" + a    // everything converts to string
any v = 5
v = "now a text"      // any takes every value
print(b / 4)          // 0.5
print(v)
```

- `var` takes the type of its value; it never changes later.
- `undefined` fits every type: `Circle c = undefined` is fine. `undefined!Circle` is a typed `undefined` (useful for `var`: `var c = undefined!Circle`).
- `int` converts to `float` implicitly, every value converts to `string`, an object converts to every class it derives from and every interface its class
  implements. Everything else between two known types is a conflict.
- A **`string` declaration holds a string** (or `undefined`): what goes into it is converted into its text, `x.ToString()` - see
  [`string` holds a text](#string-holds-a-text).
- A **field and a property always have a type** (`var` is for local variables). A **parameter** without a type is `any` (reported as `TC004`), a **method**
  without a return type returns `any` (`TC005`). A method that returns nothing is declared `undefined`.

### `int`, `float` and `bool` are a promise

A parameter or a field declared `int`, `float` or `bool` holds a value of that kind - or `undefined` (like a nullable type in C#: a field without an
initializer is `undefined` until it is assigned). This is checked at run time too, wherever the value comes from (dynamic code, a callback, reflection):

- a whole number given to a `float` becomes a float (`3` is `3.0`),
- anything else is an `ArgumentException` (`Parameter 'a' is a float, not String.`, `Field 'n' is an int, not Float.`),
- a number declared without a unit (and without an initializer, or with a plain number like `= 0.0`) is unitless: a value with a unit of no dimension
  is converted, one with a dimension is a `UnitMismatchException`. A declaration with a unit (`float:m`) converts into it, `: any` takes every unit, and
  one whose initializer has a unit (`float len = 1cm`) takes that unit (see [Units](05-units.md)).

```fire error TC001
class Box {
    public float Size
    construct(float s) { this.Size = s }
}
Box b = new Box(3)        // 3 becomes 3.0
print(b.Size)
any text = "big"
try { b.Size = text } catch (ArgumentException e) { print(e.Message) }   // Field 'Size' is a float, not String.
b.Size = undefined        // allowed
```

The same holds for a **class**: a parameter or field declared `Point p` holds `undefined` or an object of `Point` or of a class derived from it;
anything else is an `ArgumentException` (`Parameter 'p' is of type Point, not String.`). An **interface** is checked the same way (the class of the object
declares it; `IEnumerable` and `IReadOnlyList` also take arrays, buffers and strings), and a **type parameter** by its type argument: an object keeps the type
arguments of its `new` (`T value` of a `Box<int>` holds only ints without a unit - `Box<int : cm>` ints in cm, `Box<int : any>` ints in any
unit -, of a `Box<float>` a float - a whole number becomes one), a call of a generic
method those that were found for it. With `any` for it (`new Box<any>()`) `T` is checked by its `where` conditions (`T inside` with
`where T is of Animal` holds an `Animal`, `where T is in "m"` a length) and not at all without them; `any` and `class` are not checked.
A **local variable** keeps the promise of its type too: `int x = someAny` with a string in it is an `ArgumentException`
(`Variable 'x' is an int, not String.`), checked only where the type checker cannot tell beforehand.

```fire error TC002
class Point { public int X = 1 }
class Other { int x = 2 }
class Show {
    public static string Of(Point p) { return p == undefined ? "nothing" : "x = " + p.X }
}
print(Show.Of(new Point()))
print(Show.Of(undefined))
any o = new Other()
try { Show.Of(o) } catch (ArgumentException e) { print(e.Message) }   // Parameter 'p' is of type Point, not Other.
```

The native compiler relies on this promise: with it the arithmetic on such parameters and fields is plain C on the number, and the fields and
methods of a parameter or field of a class are reached directly (by index, without asking the class at run time).

### `defined`: never `undefined`

Write `defined` in front of a value type (`int`, `float`, `bool`, `word`, `char`, `byte`, with or without a width or a unit) and the declaration
never holds `undefined`: a parameter, a field, a property, a return value or a variable.

```fire error TC022
class Stats {
    public defined int Count                      // starts at 0
    defined float : m distance             // starts at 0m
    public static defined int Mix(defined int a, defined int b) { return a * 31 + b }
}
var s = new Stats()
print(s.Count)                             // 0
int total = 0
for (int i = 0; i < 5; i++) { total = Stats.Mix(total, i) }
print(total)
int missing
try { Stats.Mix(missing, 1) } catch (ArgumentException e) { print(e.Message) }   // Parameter 'a' is an int and never undefined.
```

- `undefined` going in is an `ArgumentException`, everything else is checked as above (a value of an enum becomes its number, as in every `int`).
- A field or variable declared `defined` without an initializer starts at zero (in its unit), `false`, the word 0 or the char 0.
- A class or an interface (`defined Dog pet`) has no zero: `new Dog()`, or what the constructor sets. The constructor must set the field before it reads it or returns - else it
  is the error `TC069`. If a method it calls reads the field too early, that is an `ArgumentException`. Numbers, strings and enums have their first value from the start.
- `undefined` as an initializer or a default value is an error, and so is a constant that never fits (`byte b = 300`, `F(byte a = 300)`).
- `defined int x = u ? 1 : 2` is an error where `u` may be `undefined`: write `(u ?? false) ? 1 : 2`.
- A method declared `defined int` must return a number on every path: the end of its body (which would return `undefined`) is the exception.
- The type checker warns (`TC022`) where something that may be `undefined` goes in - a parameter, field or uninitialized variable declared without
  `defined`, the result of a method that returns `int` (not `defined int`), an element of an array declared without `defined` (`int a[]`), of a list or a dictionary, the literal `undefined`. A local variable counts as defined while it was only given numbers (`int total = 0` above), so ordinary code
  stays quiet. When you know better, say so with **`trust`**: `Stats.Mix(trust a[0], 1)` - no warning. It is checked once, right there: were `a[0]` undefined after all, the
  `trust` throws an `ArgumentException`, before anything behind it runs.
  Only where a variable certainly is `undefined` - like `missing` above, which never got a value, or after a test `x == undefined` - the `trust` itself is the warning `TC073`.
- **A check counts**: where `n != undefined` holds, a local variable or a parameter `n` is defined - no `TC022`, no `trust`:

```
static int Next(int a[], int i) {
    int n = a[i]
    if (n == undefined) return 0      // or: if (n == undefined) n = 0
    defined int d = n                 // fine: n was checked
    return Stats.Mix(d, n)
}
```

  It holds in the `then` of an `if`, in the `else` of `n == undefined`, after an `if (n == undefined)` that leaves or gives `n` a value, in the rest of
  an `&&` (`||` the other way round), in `c ? a : b` and in the body of a `while` or `for` with that condition, also in a lambda written there (it has a copy of `n`). It
  ends where `n` is assigned something that may be undefined or goes to a `ref` parameter. A field and an element (`this.n`, `a[i]`, `list[i]`) are not
  covered - each read may give another value: put it into a variable first.

**Strings, enums and objects** can be `defined` too - `defined string name`, `defined Color c`, `defined Dog pet`, `defined IShape s`, a record - at a
parameter, a field, a property, a return value and a variable, with the same check and the same messages:

```fire error TC001
enum Color { Red, Green, Blue }
class Dog {
    public string Name
    construct(string n) { this.Name = n }
}
class Owner {
    public defined string Label                   // starts at ""
    public defined Color Favourite                // starts at the first value: Red
    public defined Dog Pet                        // no zero: every constructor sets it
    construct(Dog d) { this.Pet = take d }
}
var o = new Owner(new Dog("Rex"))
print("[" + o.Label + "] " + o.Favourite + " " + o.Pet.Name)              // [] Red Rex
any nothing = undefined
try { o.Pet = nothing } catch (ArgumentException e) { print(e.Message) }   // Field 'Pet' is of type Dog and never undefined.
```

- A `defined string` starts at `""`, a `defined` enum at its first value.
- An object starts at `new Dog()`: a field (also a static one) or an auto property without an initializer, when the class has a constructor without
  parameters. When it has none, as `Dog` above, the field needs an initializer, or **every constructor** of its class sets it as one of its statements
  (`this.pet = d`, `if (this.pet = try take d)`) - not inside a branch or a loop. Otherwise the program does not compile; neither does a class that
  would contain itself that way (`class Node { defined Node next }`). A local variable always needs its value (`defined Dog d` alone is an error).
- In front of a type argument it says it of what the object holds: a `List<defined int>` has no undefined elements
  ([Generics](09-interfaces-and-generics.md#defined-and-undefined-with-type-arguments)).
- `defined any`, `defined var` and a lambda are errors (they name no type). Overloads do not
  differ by `defined` alone. Of an array, `defined int a[]` says that its **elements** are never `undefined` (see
  [Arrays](07-arrays-and-lists.md#typed-arrays)).
- `Json.Deserialize` and `Reflect.Set` keep the promise: a `defined` field that the JSON text does not give stays at zero (an object field: the
  `ArgumentException`), a `null` for it is the `ArgumentException`.

Natively `defined` pays off: such parameters and return values are passed as plain C numbers, without packing them into values - on a 16-bit
target the code of a small arithmetic method shrinks to a fraction.

You do not have to write `defined` everywhere: the compiler **derives** it for the parameters and the return values of your own methods and
constructors. A parameter declared `int` or `float` that every call gives a number (a literal, the result of an operator, a `defined` value, a
parameter or a return that is derived itself, a default that is a number) is checked and passed like a `defined` one; so is a return value when
every `return` gives a number and the method cannot run off its end. Nothing is derived for a method that something may call unseen: a call
through a value of an unknown type (`any`), the method used as a value or named in a string, an override of a method of a package or the prelude,
the constructors of a base class - and not at all in a plugin or module. A debug build derives exactly like a release build: the same checks, the
same messages, the same values while you develop. A program that uses reflection derives no parameter (a
method can be called by its name), one that reads JSON into objects (`Json.Deserialize`) or uses reflection derives no field - unless the class says
otherwise (below).
The same holds for **fields** of your classes declared `int`, `float` or `bool`: a field whose every write gives a number (`count++`, `step = step + 1`,
the result of a method or a parameter that is derived itself) is a `defined` one. One with a number literal as initializer keeps it; one **without an
initializer** only when nobody can see its `undefined`: every constructor of its class sets it first (among its first plain statements - before any call,
before `x++` or any other read), the program never asks (`if (cache == undefined) ...`, `is of`, `?.`), and nothing reaches it before - the constructors
and field initializers of the base classes run first, so they must not use a member that the class (or a class derived from it) declares, nor hand out
`this`. It starts at 0 then (in a debug build as well). A field nothing writes, or one that `with`, a pointer, a `ref` argument or `Json.Deserialize` may set, is left alone. `FIRE_INFER_UNINITIALIZED_DEFINED=0` keeps the fields without an initializer out of it.
Natively such a field is a C number in the object.
`FIRE_NO_DERIVE=1` switches the derivation off.

**`[InferDefined]`** before a class (also a class of a package) derives its fields and parameters as above although the program uses reflection or
JSON. What comes from outside is checked then: `Reflect.Set` and `Reflect.Call` refuse `undefined` with a message that names the derivation, and
`Json.Deserialize` leaves a derived field that the text does not give at 0:

```fire
#import "reflection"
[InferDefined]
class Counter {
    public int Count = 0
    public undefined Add(int n) { this.Count = this.Count + n }
}
var c = new Counter()
c.Add(2)
try { Reflect.Set(c, "Count", undefined) } catch (ArgumentException e) { print(e.Message) }
// Field 'Count' (derived as never undefined: nothing in the program stores undefined in it) is an int and never undefined.
print(c.Count)                             // 2
```

Without the attribute the field stays as declared, and `Reflect.Set` stores the `undefined`. A debug build (the default in spark, `forge run -m
debug`) behaves the same as a release build here: it derives the same fields and parameters and gives the same messages.

## The type checker: lax and strict

The checker runs after every compile and in the editor while you type. Its findings have codes. The table has the ones you meet most; [Errors](../tools/errors.md) lists them all.

| Code | Meaning |
|---|---|
| `TC001` | a value does not fit the declared type (assignment, initializer, field); a value whose type is a class or an interface that the declared class or interface is not, does not derive from and does not implement - a downcast without a cast (`Circle c = shape`, write `shape!Circle`) or a type without a relation - is always an error (also as `TC002`, `TC003`; see [Classes and interfaces go up, not down](#classes-and-interfaces-go-up-not-down)), and so is an array or a generic object whose element type or type argument does not go up (`Circle cs[] = shapes`, `List<Circle> lc = shapeList`); a value of type `any` or `class` into a specific type without a cast (`Circle c = a`, write `a!Circle` - see [`any` needs a cast](#any-needs-a-cast)) |
| `TC002` | a call has a number of arguments that no overload takes, or an argument does not fit its parameter (on a value whose type is known - a class, an interface, a string, an array, ... -, a method or `new C(...)` with a number of arguments that nothing of that name takes, and the call of a lambda whose type is known (`g()` for a `lambda<int>`; default values of a lambda may be left out): always an error - not inside an expression tree); a built-in operator with an operand it never takes, where both types are known - `"a" - 1`, `true * -1` (write `true!int`), `1.5 & 1`; a `char` is its code and goes with numbers ([Operators](03-operators.md#arithmetic)); an operand of `&&`/`\|\|` that is no `bool` (`n && ok`: write `n != 0`) |
| `TC003` | a return value or a lambda result does not fit |
| `TC004` | a parameter has no type |
| `TC005` | a method has no return type |
| `TC006` | a unit does not fit (another dimension). A warning in lax mode; an error there too for an initial value (`float:m mm = 5kg`), the result of a lambda literal and the two values of `t ? 1m : 2s` or `length ?? 0` (see [Operators](03-operators.md)) |
| `TC007` | a whole number loses its fraction when it is converted into a coarser unit (always a warning) |
| `TC008` | a member that the (fully known) class or interface does not have - read, assigned or called; so on every other type that is not `any`: a string, a char, a number, a bool, an enum value, an array, a lambda have only their built-in members, the methods of `class extends string` (...) and the ownership methods (`"x".Foo()`, `arr.Nope`); reading an unknown member inside an expression tree or a selector (`lambda field<C>`) too (always an error, except a call inside an expression tree); `resume` on a value of a known type that is no `Exception` (always an error); through `any` it stays dynamic |
| `TC009` | an assignment as a condition (`if (a = b)`, probably meant `==`; always a warning) |
| `TC010` | a `switch` over an enum misses members and has no `case default` (always a warning) |
| `TC011` | a named argument that the method does not have, or a parameter without value (always an error) |
| `TC012` | a `private`/`protected` member used where it is not allowed (always an error) |
| `TC013` | a cast `x!Dog` that can never succeed, a `x!` next to a string or a bool that converts nothing |
| `TC014` / `TC015` | a member replaces an inherited one without `override` / `override` replaces nothing (`TC015` always an error) |
| `TC016` | an interface property written without `set` or read without `get` (always an error) |
| `TC017` | a unit at a `byte` or `word` (always an error) |
| `TC018` | a setter passes its new `value` on only on some paths (always a warning) |
| `TC019` / `TC020` | a `var` whose type is not known / was found late or is `any` (see [Basics](01-basics.md#variables)) |
| `TC021` | a compound assignment of an `int[64]` value cut into a narrower program `int` (`#intwidth 32`) |
| `TC022` | a value that may be `undefined` goes where `defined` is declared |
| `TC069` | a `defined Dog` field is read before the constructor has set it, or the constructor returns before (an error) |
| `TC074` | a private field has the name of a private field of a base class: these are two fields (always a warning; see [Classes](08-classes.md)) |
| `TC023` / `TC024` | a lambda or a `fire` block copies a local without `taking`/`handover` / `take` into such a copy (see [Lambdas](12-lambdas.md#captured-values)) |
| `TC025` | `x??.name` where the type proves the member is never there (an error) |
| `TC026` / `TC027` / `TC028` | a write to a field of a record / a record field that can change / `x with { }` on a class without `copy`/`flat` (errors) |
| `TC029` | `ch.Send(x)` of an object without `copy`/`take` (an error) |
| `TC030` | an expression tree that is not a lambda with an expression body, or that changes something (an error) |
| `TC031` | a temporary goes into a field without being taken: it dies at the end of the statement; the same for `take x` into a constructor or method that keeps only a reference (a field, a static field, an element, a list): it dies when the call ends (see [Ownership](13-ownership.md#temporaries-die-at-the-end-of-the-statement)) |
| `TC032` | an array given to a `byte`/`word` parameter becomes a new buffer: what the method writes does not reach it (since the width rules an `int[]` there is `TC002`, so it is rare) |
| `TC033` | an index or an array size that is certainly no int, `*x` of a value that is certainly no pointer (always an error) |
| `TC034` | a value that is certainly no string goes into a `string` declaration: it becomes its text (strict mode only, always a warning) |
| `TC037` | a number, a `char` or a `bool` is passed to a parameter of type `string` - a method, a constructor, an indexer, an operator, a setter, a lambda: it becomes its text (lax and strict mode, always a warning; see [`string` holds a text](#string-holds-a-text)) |
| `TC039` | `throw x` where the type of `x` is known and is no `Exception` (nor an interface derived from `IException`) (always an error; through `any` the `throw` is an `ArgumentException` at run time - see [Exceptions](14-exceptions.md)) |
| `TC040` | a `catch (T e)`, `catch threads(T e)` or block catch of a known type that is no exception - it never catches anything (always an error) |
| `TC041` | a class implements an interface, but none of its methods of a name takes the parameter types of the interface's method (or more general classes), or its result does not fit the interface's; an override, or a method that replaces an extension method of an interface, with a result that does not fit the replaced one's; a field of a base class declared once more with another type or less accessible (always an error; see [Interfaces](09-interfaces-and-generics.md#implementing-a-method)) |
| `TC042` | the variable of a pattern (`x is of Circle c`) is read where it is not bound - outside the `if`/`while` whose test bound it (always an error; see [`is of` narrows](#is-of-narrows)) |
| `TC043` | `==`/`!=` of two kinds that are never equal - a number and a string, a bool and a number, a `char` and a `string`, ... (`"1" == 1`): the result is `undefined` at run time, not `false`; a case of a `switch` of another kind never matches; an object against a number, a bool or a string that its class does not compare with (`span == 1s`): always `false` (always a warning; see [Comparisons](03-operators.md#comparisons)) |
| `TC044` | an `undefined { }` branch of an `if` whose condition is a `defined bool`: it never runs (always a warning; see [Control flow](04-control-flow.md#undefined-as-a-condition)) |
| `TC049` | a class implements `IException` (directly or through an interface derived from it) but does not derive from `Exception` (always an error - every thrown object is an `Exception`) |
| `TC053` | `:` converts into a unit of another dimension (`5kg:cm` is `5000cm`: the number in the base unit) - allowed, it is a cast, but always a warning; `::cm` relabels ([Units](05-units.md#converting--and-)) |
| `TC054` | a lambda type in a declaration without its return type - `undefined lambda<int>` if it gives nothing (an error in lax mode too; see [Lambdas](12-lambdas.md#lambda-types)) |
| `TC055` | `x!lambda` or `x!lambda<int>` where no lambda declaration takes the value - write the whole type, `x!(int lambda<int>)` (an error in lax mode too; see [Lambdas](12-lambdas.md#a-lambda-from-any)) |

**A value of a known type that does not fit is always an error** (since December 2026): `TC001`, `TC002` and `TC003` for `int n = "x"`, `f("two")` with `f(int n)`, `return "x"` in an `int` method, `a[0] = "x"` for an `int[]`, an enum value into an `int` (`Color.Red!int`) - in lax and in strict mode. What lax mode converts silently (an `int` into a `float`) it still converts. Where the type of the value is **not known** (`any`, `class`, a raw `List` element) the same codes are a warning in lax mode and an error in strict mode (the run time checks the value in both), and so are the other codes below, except where the table says "always". The full texts are in
Errors and warnings (`docs/tools/errors.md`). Choose the mode with `#strict` or `#lax` at the top of a file, the project
setting `typeChecking`, or the compiler switch `--types strict`.

### Classes and interfaces go up, not down

A value whose type is a class or an interface goes where its own class or interface is declared, a base class of it or an interface it implements
(or extends) - an *upcast*, which needs nothing. The other directions are errors in both modes, since a type that fits by its declaration is the point
of declaring it:

```
interface IShape { float Area() }
class Shape { }
class Circle : Shape, IShape { public float Area() { return 3.0 } }
class Rock { }

IShape s = new Circle()       // fine: Circle implements IShape
Shape sh = new Circle()       // fine: Circle derives from Shape
Circle c = s                  // error TC001: a downcast - write 's!Circle'
Circle c2 = sh!Circle         // fine: the cast checks it at run time (an ArgumentException for another Shape)
Rock r = c                    // error TC001: Circle and Rock have nothing to do with each other
```

The same holds for an argument (`TC002`), a return value (`TC003`), a field's initializer and an element of an array. After a test, no cast is needed:
`if (x is of Circle)` narrows `x` (see [`is of` narrows](#is-of-narrows)).

Arrays and the type arguments of generic types go up too, element by element: a `Circle[]` goes into a `Shape[]`, a `List<Circle>` into a
`List<Shape>`. Down or sideways is an error in both modes - and there is no cast for it, because an array and a list keep their element type at run
time: make a new one and copy the elements.

```
Circle circles[] = [new Circle()]
Shape shapes[] = circles      // fine: up
Circle back[] = shapes        // error TC001: an array of 'Shape' is no array of 'Circle'
shapes[0] = new Shape()       // ArgumentException at run time: the array is still an array of Circle
List<Shape> ls = new List<Circle>()   // fine; ls.Add(new Shape()) is an ArgumentException
```

### `any` needs a cast

A value whose type is not known goes into a class, an interface, an enum, `int`, `float`, `bool`, `char`, `word`, `string` or an array of
these only with a cast or after a test - otherwise a warning in lax mode, an error in strict mode. "Not known" is one rule: a value declared
`any`, a value of type `class`, and a value the compiler has no type for (an element of a raw `List`, a member read or a call on `any`, a
native without a declared type):

```
any a = new Circle()
Circle c = a                  // warning TC001 (strict: error) - write 'a!Circle'
Circle c2 = a!Circle          // fine: checked at run time
if (a is of Circle c3) { print(c3.radius) }   // fine: a pattern (see below)
print(a.radius)               // fine: calls and member reads on any stay dynamic
List<any> raw = new List<any>()
raw.Add("x")
string s = raw[0]             // warning TC001: the element of a raw List has no known type - write 'raw[0]!string', or use a List<string>
any nums = [1, 2, 3]
int n[] = nums                // warning TC001 - write 'nums!int[]'
```

**A parameter keeps its type in its own body.** Assigning a value of unknown type to a parameter is an error in lax mode too - also to a `ref`
parameter and to the `value` of a setter:

```fire error TC001
class Counter {
    public static int Next(int n, any step) {
        n = step              // error TC001 - write 'n = step!int'
        return n + 1
    }
}
```

The value is still checked at run time where it is assigned. A lambda and `any` take such a value without a cast. The better fix is
usually a type: `List<string>` instead of a raw `List`, a return type instead of `any`.

**What the cast does.** `!Circle`, `!string`, `!bool` and the array casts (`!int[]`, `!Circle[]`, `!int[][]`) only check - an
`ArgumentException` when the value is something else. `!int`, `!float`, `!char` and `!word` **convert**: `2.6!int` is 3, `65!char`
is `'A'`, `'A'!int` is 65, `true!int` is 1 (`false!int` 0). So where the value must already be a number, test it rather than cast it:

```
any x = 2.6
int a = x!int                 // 3 - converted
if (x is of int i) { ... }    // not taken: x is a float
if (x is of float f) { ... }  // taken
```

The array cast converts nothing either - neither the array nor its elements: `[1, 2]!float[]` throws (its elements are ints), an `int[]`
is no `float[]`. It checks that the value is an array made for that element type (or for a class derived from it), or an untyped array
whose elements all are of that type; arrays of arrays level by level. `undefined` passes.

### `is of` narrows

Where `x is of T` succeeded, a local variable or parameter `x` has the type `T` - no cast needed. That is the `then` of an `if`, the body of a `while`,
the rest of an `&&`, the `else` of a negated test and, when the `then` of a negated test leaves (`return`, `break`, `continue`, `throw`), the rest of
the block:

```
static string Describe(IShape s) {
    if (!(s is of Circle)) { return "other" }
    Circle c = s              // fine: s is a Circle here
    return "circle " + c.radius
}
```

An assignment to `x` ends it from that statement on (in a loop that assigns it, for the whole loop). Fields (`this.shape`), elements and calls are not
narrowed - each read may give another value; neither is `x` inside a lambda written there. For them, a **pattern** names the value: `x is of T name`
tests and, where the test succeeded, declares `name` of type `T` holding it - the operand is evaluated once:

```
if (this.shape is of Circle c) { print(c.radius) }
if (!(a is of Circle c)) return
print(c.radius)               // c is bound after an 'if' that leaves when the test fails
while (i < items.Count && items[i] is of Circle c) { print(c.radius); i++ }
```

A pattern stands only in the condition of an `if` or a `while`, alone, in an `&&` chain or negated in an `if` (`E3000` elsewhere); reading its variable
where it is not bound is `TC042`.

A method in strict mode needs its types:

```fire
#strict
class Calc {
    public static int Twice(int x) { return x * 2 }
}
print(Calc.Twice(21))
```

## Converting: `!`

`value!type` converts a value to another type; `value!` without a type takes the type from its context - the other side of the operation
(`a! + b`: the type of `b`) or the declaration the value goes to (`int i = 2.6!` is 3, like `2.6!int`). Without a context (`var c = a!`) the value
stays as it is. See [Units](05-units.md#the-target-unit-of-an-operation-advanced).

**`undefined` stays `undefined`** - into every value type (`int`, `float`, `char`, `bool`, `string`, `word`, a width, `byte`, a unit):
`undefined!int` is `undefined`, like an `int` that was never set. Only a `defined` target refuses it: `defined int d = x!int` with an undefined
`x` is the `ArgumentException` of every store of `undefined` there ("Variable 'd' is an int and never undefined."). Where a number is wanted
whatever comes, say which one: `(x ?? 0)!int`.

```fire
print(3.7!int)          // 4 (rounded)
print(5!float / 2)      // 2.5
print(undefined!int)    // undefined
print(65!char)          // A
print('b'!int)          // 98
print(66.4!char)        // B (rounded)
```

| Target | Converts from |
|---|---|
| `int`, `float` | `int`, `float`, `char` (its code), `bool` |
| `char` | `int` (the code), `float` (rounded) - a value that is no code throws |
| `int[8]`, `int[16]`, `int[32]`, `int[64]`, `byte`, `word` | like `int` - a value that does not fit the width throws; `$` cuts it (see [Bit widths](#bit-widths)) |
| `float[8]`, `float[16]`, `float[32]`, `float[64]` | like `float`, then rounded to the width - a value beyond its largest throws; `$` gives infinity (see [Bit widths](#bit-widths)) |
| a class or interface | an object of that class or of a derived class, `undefined` - see below |
| an array: `int[]`, `string[]`, `Circle[]`, `int[][]` | only an array of that element type, `undefined` - it converts nothing (see [`any` needs a cast](#any-needs-a-cast)) |
| an array of a width: `int[8][]`, `float[32][]` | only an array made for exactly that width - it converts nothing |
| a buffer: `byte[]`, `word[]` | a buffer, or an untyped array (`[1, 2, 3]` through `any`) whose every element fits - it becomes a new buffer |

**`$` cuts instead of checking.** `value$type` (and `value$` with the type from the declaration) converts a number like `!` but never throws:
an `int` keeps its low bits (`300$byte` is 44), a `float` drops its fraction (`2.6$int` is 2, where `2.6!int` rounds to 3). Its targets are the
numbers only - `int`, `float`, a width, `byte`, `word`, `char`; `x$Dog` and `x$string` are errors (`E3179`), a whole array is cut by a typed copy
(`copy$byte[] x`, see [Ownership](13-ownership.md#typed-copies-copyt-flatt-copyt)). `!` and `$` always touch their value: `x!int`, `x$byte` -
`x ! int` and `x $ byte` are the error `E3178` (a prefix `!x` is the logical not, a prefix `$"..."` a format string). A program with the
checking casts needs a virtual machine of feature level 2 (December 2026; every program has them through the standard library): an older one
refuses it with a message instead of cutting silently.

**Coming from C#?** `!int` is not C#'s `(int)`. In C#, `(int)2.6` truncates to 2, and `(int)(object)2.6` throws an `InvalidCastException`
(an unboxing cast checks, it does not convert). Fire's `!int` always converts and **rounds** the way `Convert.ToInt32` does - to the nearest
whole number, a tie to the even one: `2.6!int` is 3, `2.5!int` is 2, `3.5!int` is 4, `-9.5!int` is -10. It is the same whether the static
type of the value is `float` or `any`. For the C# unboxing behaviour - "it must already be an int" - use a test: `if (x is of int i)`.

### Casting objects

`value!ClassName` tells the compiler "I know this is a `ClassName`": the result has that type, so its members can be used. At run time the cast
is checked: an object of another class throws an `ArgumentException`. `undefined` passes unchanged. A cast that can never succeed - the static type
of the value and the target are two classes of which neither derives from the other, or a class and an interface that neither the class nor any class
derived from it implements - is reported by the type checker (`TC013`, a warning in lax mode, an error in strict mode).

A class in a namespace is written with it: `value!Shop.Item` (inside `namespace Shop` also `value!Item`, and `value!Deep.Thing` for a namespace
nested in it). After the class name a dot goes on with a member of the result: `value!Dog.Bark()` calls `Bark` - a name before the dot that is a
namespace belongs to the type, any other name is the class.

```fire
interface IAnimal { string Name() }
class Dog : IAnimal {
    public string Name() { return "Rex" }
    public string Bark() { return "Woof" }
}
class Cat : IAnimal {
    public string Name() { return "Tom" }
}

IAnimal a = new Dog()
print(a!Dog.Bark())             // Woof
IAnimal c = new Cat()
try {
    print(c!Dog.Bark())
} catch (ArgumentException e) {
    print(e.Message)            // Cannot convert a value of type 'Cat' to 'Dog'.
}
if (c is of Dog) { print("never") }     // test first with `is of` when unsure
```

Other conversions are methods: `'A'.ToInt()` (65), `65.ToChar()` (`'A'`), `"x".ToBytes()`, `value.ToString()`; a text becomes a number with `int.Parse(text)` or `int.TryParse(text)` ([Strings](06-strings.md#numbers-from-text)). A conversion that `!` cannot do
(`"42"!int`) throws an `ArgumentException`. `!` makes no text: `5!string`, and `a! + "x"` next to a string, are that exception (the error `TC013` at compile
time where the types are known) - write `"" + a` or `a.ToString()`. (A decision: `x!` next to a string stays an error, DECISIONS D15.)

### `string` holds a text

A variable, a field, a static field, a property, a parameter, a return value or an element of a `string` array (`string names[]`, the `T` of a
`List<string>`) declared `string` holds a string or `undefined`. Whatever else goes in becomes **its text** - `x.ToString()`, the same text as `"" + x`:

| Value | Text |
|---|---|
| a number, a number with a unit | `5`, `2.5`, `5m`, `2.5km` |
| `true` / `false`, a `char` | `True` / `False`, the character |
| a value of an enum | the name of its member (`Blue`) |
| an object | its `ToString()` (see [Classes](08-classes.md#tostring)); without one `<object Name>` - a record too |
| an array | `<array>` |
| a byte buffer | its bytes as characters (`buffer.ToString()`) |
| `undefined` | stays `undefined` (`defined string` makes it the `ArgumentException`) |

```fire error TC043
string j = 5
print(j.Length)          // 1 - j is the text "5"
print(j == 5)            // False: a string is not a number
class P { string ToString() { return "a P" } }
string t = new P()       // "a P" - the object's own ToString() runs; what it throws goes on
```

A value whose type the compiler knows to be a string costs nothing: no check is compiled. The conversion runs only for what may be something else
(an `any`, a number, an object); a parameter that every call of the program gives a string is not checked at all. In **strict** mode a value that
is certainly no string (`string j = 5`, an enum value or an object for a `string` parameter) is the warning `TC034` - write `5.ToString()` or `"" + 5`
where the text is meant; lax mode says nothing about it (the conversion is the rule of the language).

**A number given to a `string` parameter** is the warning `TC037`, in lax and in strict mode: a number (with a unit or without), a `char` or a `bool`
whose type the compiler knows, passed where a parameter is declared `string` - of a method, a constructor, an operator, an indexer (`operator[]`, the
index and the value), the `value` of a property's setter (`row.Title = 5`), a typed lambda, a generic parameter whose type argument is `string`
(`List<string>.Add(5)`), a named argument, and a number as the default value of a `string` parameter. It still becomes its text; the warning is there
because a name or a key passed as a number is usually a mistake - `row[0]` for an indexer `operator[](string name)` asks for the column named `"0"`,
not for the first one. Where the text is meant, say so: `"" + x` or `x.ToString()`.

```fire error TC037
class Row {
    any operator[](string name) { return name }
    public string Find(string key) { return key }
}
var row = new Row()
print(row[0])            // TC037: A number ('int') is passed as text to parameter 'name' of 'operator[]' of 'Row', which is a 'string' - ...
print(row.Find(7))       // TC037
print(row.Find("" + 7))  // no warning: the text is meant
```

Not reported: concatenation and interpolation (`"a" + 1`, `$"n = {n}"`), `print(x)`, `"" + x` and `x.ToString()`, an argument of type `any` or
of a type the compiler does not know, a parameter that is not `string` (or an overload that takes the number), and storage - a variable, a field,
an element, a return value (`string s = 5`, `row.name = 5`): there the `string` declaration itself says that the value becomes text, as described
above, and strict mode reports it as `TC034`. A property's setter is a call, so `row.Title = 5` is `TC037`.

## Testing a type: `is of`

```fire
var x = 2.5
print(x is of float)            // True
print(x is of int)              // False
print(new Dog() is of Animal)   // True - the inheritance chain counts
print([1, 2] is generic IEnumerable) // True - arrays are enumerable
print([1, 2] is of class)       // True - `class` is an object, an array or a buffer
print("ab" is of class)         // False - a string is no `class`
var ns = new List<int>()
any v = ns
print(v is of List<int>)        // True - with the type arguments
print(v is of List<string>)     // False
int arr[] = [1, 2, 3]
any w = arr
if (w is of int[] a) { print(a.Count) }    // 3 - an array test with a pattern
print(w is of IReadOnlyList<int>)          // True - an array is a reader of its element type

class Animal { }
class Dog : Animal { }
```

## Bit widths

`int` and `float` can declare a width in brackets directly after the type: `8`, `16`, `32` or `64` (the default). The brackets after the **type** are the width; array
brackets stand after the **name** (`int[8] small`, `int values[10]`).

```fire
int[8] small = 100
int[16] medium = 30000
float[32] single = 0.1
byte b = 200            // byte: 8 bits without sign (0 ... 255)
print(small + medium)
```

The width says how the value is stored natively and how it is marshalled to native functions. **Only widening is implicit**: a `byte` or an
`int[8]` goes into an `int` or a wider `int[N]`, a `char` into an `int` (its code), an `int` into a `float`, a `float[N]` into a `float`.
Everything that could lose something - a narrower width, a `float` into an `int`, an `int` into a `char` - needs a cast that says what should
happen: `!` checks (it throws an `OverflowException` when the value does not fit), `$` cuts (two's complement for `int[N]`, `0`...`255` for
`byte`, rounding for `float[32]`/`float[16]`/`float[8]`). Without one the type checker says `TC001` (`TC002` for a parameter, `TC003` for a
return value) with the reason and both casts:

```fire error TC001
int n = 300
byte b = n              // TC001: an 'int' is not proven to fit a 'byte' (0 to 255) - write 'n!byte' (throws if it does not fit) or 'n$byte' (cuts it)
byte c = n$byte         // 44
byte d = n!byte         // OverflowException: 300 does not fit 'byte' (0 to 255)
int[8] small = n$int[8] // 44
class Calc { public static int Narrow(int x) { return x$int[16] } }
print(Calc.Narrow(70000))   // 4464
```

A value the compiler **proves** to fit needs no cast: a literal in range (`byte b = 200`), a mask (`n & 0xFF`), a shift of a byte, `%` by a
literal of a value that is not negative, a choice between such values, a char literal, the counter of a plain counting loop
(`for (var i = 0; i < 256; i++) buf[i] = i`). A literal that can never fit is an error of its own (`byte b = 300`: `300 never fits a 'byte'`).
A compound assignment and `++`/`--` need no cast either: their result is checked when the program runs, and one that does not fit is an
`OverflowException` (`b += 10` at 250; `b$ += 10` cuts - see [Operators](03-operators.md#a-result-that-does-not-fit)). A value of type `any` goes into a width
with a warning and is checked at run time like `!` (in strict mode it is an error). A byte buffer (`new byte[n]`) holds only bytes: an element
store follows the same rules.

The small floats round to the nearest value they can hold (a tie goes to the even neighbour), and `print` shows the value that is stored:

| Width | Format | Largest value | Smallest value above 0 | Too large |
|---|---|---|---|---|
| `float[32]` | IEEE 754 single precision | about `3.4e38` | about `1.4e-45` | `Infinity` |
| `float[16]` | IEEE 754 half precision (5 exponent bits, 10 mantissa bits) | `65504` | `2^-24` (about `6e-8`) | `Infinity` |
| `float[8]` | FP8 E4M3 (OCP 8-bit float: 4 exponent bits, 3 mantissa bits) | `448` | `2^-9` (`0.001953125`) | saturates to `448` |

`float[8]` has no infinity: a larger value (and `Infinity`) becomes `448` (`-448` for a negative one); `NaN` stays `NaN`.

```fire
float[16] h = 0.1       // a literal in range rounds without a cast
print(h)                // 0.0999755859375
h = 70000.0$float[16]   // 70000.0 alone never fits: TC001
print(h)                // Infinity
float[8] q = 0.1
print(q)                // 0.1015625
q = 1000.0$float[8]
print(q)                // 448
print(300.7!float[8])   // 288
print(1000.0!float[8])  // OverflowException: 1000 does not fit 'float[8]' (up to 448)
```

`$` cuts a value to a width - `int[N]` is signed (two's complement), `byte` and `word` are unsigned; `!` gives the same value where it fits
and throws where `$` would change it:

```fire
print(300$int[8])           // 44
print(200$int[8])           // -56
print(300$byte)             // 44
print((-1)$byte)            // 255
print(5000000000$int[32])   // 705032704
print(100!int[8])           // 100
print(300!byte)             // OverflowException: 300 does not fit 'byte' (0 to 255) - '!' checks the value; 'x$byte' cuts it.
print(0.1!float[32])        // 0.10000000149011612
```

**How wide is it?** `Bits` gives the width of a value type in bits - at the type and at a value. It is a constant, natively a plain number:

```fire
print(int.Bits)             // 64 (32 with #intwidth 32)
print(int[16].Bits)         // 16
print(float[32].Bits)       // 32
print(byte.Bits)            // 8
print(char.Bits)            // 16
print(bool.Bits)            // 1
print(word.Bits)            // 64 on the desktop - the target's word, like Word.Bits
int[8] small = 3
print(small.Bits)           // 8: the width of the declared type
```

`-1$byte` is `-(1$byte)`: the cast binds tighter than the minus sign, so write `(-1)$byte`.

`byte` is raw data and has **no unit**: `byte b = 5m` (or a unit at a `byte` declaration) is the type checker's error TC017 - in every mode.
A value whose unit the checker cannot see loses it when it is stored. `int[8]` keeps units like every `int`.

## The machine word (`word`)

`word` is the machine word of the **target** the program is built for - **unsigned** and, like `byte`, without a unit: 64 bits on the
desktop (`windows`, `linux`, `macos`), 32 bits on the ESP32, FreeRTOS boards and wasm, 16 bits on old 16-bit machines. `Word.Bits` tells the
width, `#if word16`, `#if word32`, `#if word64` test it, a target in `fire.native.json` sets it with `"wordWidth"`.

```fire
word w = (-1)$word          // the largest word: 18446744073709551615 (64 bits)
print(w + 1)                // 0 - an operation on words wraps (`w += 1` here is an OverflowException, `w$ += 1` wraps)
word h = w / 2 + 1
print(h)                    // 9223372036854775808: all 64 bits, unsigned
print(h > 5)                // True - comparisons are unsigned
print(h >> 63)              // 1 - shifting right fills with zeros
print(h$int)                // -9223372036854775808: the same bits as an int
print(h!int)                // OverflowException: it does not fit an int
print(h!float)              // 9.223372036854776E+18
print(Word.Bits)            // 64
```

- **A word on one side makes it a word operation**: `word + int`, `int * word`, `word & int` ... give a word; the int is taken as a word
  (`-1` is the largest word). The result is cut to the width. `/`, `%`, comparisons and `>>` are unsigned; a shift by the width or more
  gives 0. With a float on the other side it is a float operation.
- **Conversions**: `word` and `int` meet only by a cast: `n!word` (throws for a negative value), `n$word` (its bits, `-1` is the largest
  word), `w!int` (throws above the largest int), `w$int` (the same bits as a signed int), `w!float` (the unsigned value), `w!byte`/`w$byte`.
  A literal that fits goes into a `word` without one (`word w = 42`), and a bare literal from 2^63 on is a word
  (`word big = 9223372036854775808`); otherwise the type checker says TC001.
- An int with a unit and a word in one operation is a `UnitMismatchException`; `word w = 3s` is TC017.
- `word data[16]` is a buffer of machine words (see [Arrays](07-arrays-and-lists.md#word-declarations-are-buffers-of-machine-words)).

Use `word` for raw data the size of the machine - checksums, hash values, registers, bit masks; use `int` for quantities and counters
(it has the same 64 bits everywhere and can carry a unit).

### The width of the whole program

A whole program can use 32-bit floats with `#floatwidth 32` and 32-bit ints with `#intwidth 32` (see [Preprocessor](17-preprocessor.md)) - useful for
small targets like a microcontroller; the VM then computes exactly like a 32-bit CPU. `#intwidth 16` does the same with 16 bits (the native width of the
8086, for `dos16`: `32767 + 1` is `-32768`). Without a directive `int` has 64 bits on every target.

```fire
#intwidth 32
int a = 2147483647
print(a + 1)            // -2147483648
print(65536 * 65536)    // 0
print(3000000000)       // 3000000000 - a literal is never cut silently: this one is an int[64]
```

- Every operation computes as before and its result is cut to 32 bits; explicit widths (`int[8]`, `int[64]`) keep their meaning - an `int[64]`
  holds 64 bits (`int[64] big = 3000000000` is `3000000000`), and so does what is computed from it (`big * 2`).
- The same holds for arrays and collections: `int[64] sizes[]`, `List<int[64]>`, `Dictionary<string, int[64]>` keep every number whole (8 bytes per element of an array). There
  they are types of their own, as `int[8]` is: `List<int[64]> l = new List<int>()` and an `int[]` given to an `int[64] a[]` are errors. In a program with 64 bits `int[64]` is `int`.
- A literal that does not fit the program's `int` is an `int[64]`, wherever it stands: as an argument (`list.Add(3000000000)`), returned, in an array, compared, printed. Where a plain `int`
  is declared it is an error: `int x = 3000000000` asks for `int[64]` or for `3000000000$int`, which cuts it. A hexadecimal or binary literal fits when its bits do: `int c = 0xFF000000`
  with 32 bits. A value whose size only the running program knows - out of an `any`, or in the code of a package - throws an `OverflowException` there.
- With 64 bits too: `9223372036854775808` (2^63) is no `int` and an error, not a negative number; `-9223372036854775808` is one. A hexadecimal or binary literal is a
  bit pattern: `0xFFFFFFFFFFFFFFFF` is `-1`, and `int[32] c = 0xFF202020` takes its 32 bits ([Operators](03-operators.md)).
- With 16 bits an array, a buffer, a string, a `List`, a `Dictionary`, a `HashSet` and a `StringBuilder` hold at most 32767 elements (characters); one more is an `OutOfMemoryException`,
  or an error where the compiler knows the size. `#arraywidth 32` allows longer arrays, buffers and strings: [Long arrays](07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int).
- A number is converted to the unit of a declaration first and must fit then: with 16 bits `int[8] x : cm = metres` throws for `1311m` (131100 cm).
- An address, a handle of the system or a process id (`handle.Address`, `window.WindowHandle`, `Process.CurrentId`) is an `int[64]`: keep it in an `int[64]`
  or an `any`.
- So is a number of a package that a narrow `int` may not hold: a port (`listener.Port`), the size of a file and a position in it (`IO.File.Size`,
  `stream.Length`), `Process.MemoryOf`, `LastInsertId`, a checksum of 32 bits (`Hash.Crc32.Of`), the sizes of the entries of an archive. With 64 bits `int n = stream.Length` is
  right as before; a program with `#intwidth 32` or `16` writes `int[64] n` or `var n`, or casts.
- Overrides: `-i 16|32|64` on the command line (wins), the project setting `intWidth`, a target's `intWidth` in `fire.native.json`.
- `#if int32` (`#if int16`) sees the width that the command line or the target gives, not the directive (it is read after the symbols).
- A plain `int` holds the program's int: an `int[64]` value stored into an `int` field, parameter or variable needs a cast (`TC001`; declare
  `int[64]`, or convert with `!int` (checked) or `$int` (cut)); a compound assignment (`i += big`) is checked (an `OverflowException`), one with a bit operator (`i |= big`) cuts with the warning `TC021`. A `var` takes the
  width of its initializer.
- Natively a value takes 16 bytes (it holds an `int[64]` too); with `#intwidth 32` and `#floatwidth 32` two fields declared `int`, `float` or
  `bool` share the 16 bytes of one value, and typed arrays (`int a[]`) store their elements raw - the memory of numbers is halved where the
  declarations say what they hold.

## Exercises

1. Declare an `int`, a `float` and a `string` with `var` and print their types with `is of`.
2. Put `#strict` at the top of a file and write a method without a return type - read the error, then fix it.
3. Convert `9.5` to an `int` with `!` - which way does it round? What does `-9.5!int` give?
4. Why does `float f = 3` print `3`, but `f / 2` print `1.5`?
