# `defined` in a type argument, the first value of a `defined` value, `undefined T`

**Status: built on 24 December 2026.** The owner decided it on 23 and 24 December 2026 ([DECISIONS](../DECISIONS.md), Nachtrag 23.12.2026
"`List<defined int>`, der Anfangswert eines `defined`-Werts"). The rules are part of SPEC 5.8 and 8.10b; this page puts them in one place.

```fire error TC022
List<defined int> l = new List<defined int>()
l.Add(3)
defined int first = l[0]                    // no TC022: what comes out is defined
int unknown
try { l.Add(unknown) } catch (e) { print(e.Message) }
    // TC022 at compile time (an error with #strict); at run time: Parameter 'value' is of type T (defined int) and never undefined.
print(l is of List<int>)                    // False
```

## 1. `defined` in front of a type argument

- It may stand in front of every type argument that `defined` may stand in front of as a declaration: a number (with a width, a unit), `bool`,
  `char`, `string`, an enum, a class, an interface, a type parameter - `List<defined int>`, `Dictionary<string, defined int>`, `Box<defined Dog>`,
  `List<List<defined int>>`, `List<defined T>` -, in a declaration, behind `new`, in a base class, a cast, `is of`, and in the type arguments of a
  generic method (`Make<defined int>()`). Not in front of `any`, `var` or a lambda type. In front of an array it speaks of the elements: section 1a.
- **`List<defined int>` and `List<int>` are two types** and do not go into each other, like any two type arguments (5.1). Where only values come
  out (`out T`), the defined one goes: a `List<defined int>` is an `IEnumerable<int>` and an `IReadOnlyList<int>`. `copy!List<defined int> l` makes a
  defined list of a `List<int>` and throws at the first undefined element; `copy!List<int> l` goes the other way.
- **What goes in is checked**: `TC022` at compile time where it may be undefined, the `ArgumentException` at run time where it is - in the VM and
  natively. **What comes out is defined**: no `TC022`. (A place that holds nothing still gives undefined: `l[5]` of a list with one element, whose
  array is longer. That value does not get into a `defined` declaration either - the check at run time stays there.)
- Type arguments that are found from plain values are plain: `Of(3)` of `List<T> Of<T>(T a)` makes a `List<int>`; write `Of<defined int>(3)`.
- A `T[]` inside the generic class is a plain array whatever `T` is (its elements start at undefined): an element read from it may be undefined
  and is checked on its way into a `T`.
- `T is of int`, `Type.Of<T>()`, a `where` condition and a typed specialization (`Put<int>`) look at the type without `defined`. A lambda type has no
  `defined`: a `lambda<T>` of a `List<defined int>` takes a lambda of ints.
- Overloads never differ by `defined` alone (`E4000`).
- **An implementation or an override keeps the promise**: where the result of the interface's or the base class's method is never undefined
  (`defined int`, or a `T`), a method whose result may be undefined (`int`, `undefined T`) does not replace it (`TC041`; for a written `defined int` too, in lax and strict mode since 26 December 2026).

## 1a. `defined` in front of an array type argument

`List<defined int[]>` (since 24 December 2026) holds arrays whose elements are never undefined: `defined int[]` means there what it means as the
return type of a method (SPEC 8.4.2). It says nothing of the array itself - the list may hold `undefined`, as a `defined int[] M()` may give it.

```fire
List<defined int[]> rows = new List<defined int[]>()
rows.Add([1, 2])
defined int first = rows[0][0]              // no TC022
int plain[] = [3, 4]
rows.Add(copy plain)                        // `rows.Add(plain)` is TC057: the array would change for everyone who holds it
defined int row[] = rows[1]
```

- **One rank**: `defined int[]`, `defined Dog[]`, `defined float[32][]`, `defined T[]`, `defined List<int>[]`. `defined int[][]` as a type argument is
  `E3000`: only an array of rank 1 carries the promise; write `List<List<defined int[]>>` or the like. `defined any[]` is `E4000`.
- **A type of its own**: `List<defined int[]>` and `List<int[]>` do not go into each other. Where only values come out, the defined one goes: it is an
  `IEnumerable<int[]>`. An `int[][]` is an `IEnumerable<int[]>` and no `IEnumerable<defined int[]>` (its inner arrays promise nothing).
  `copy!List<defined int[]> l` makes one of a `List<int[]>` and throws at an undefined element.
- **What goes in** follows the rules of a `defined int p[]` parameter: a literal, `new int[n]`, what a call gives and a fresh argument become defined in
  place (an undefined element of an `int` becomes 0, as in `defined int a[] = new int[n]`); a defined array goes as it is; a plain array that someone holds is refused, `TC057` where the type is known, through `any` the
  `ArgumentException` ("Parameter 'value' is of type T (defined int[]), not int[]: its elements may be undefined - 'copy x' makes a copy that becomes a
  defined array.").
- **What comes out** is a defined array: its elements need no check, and an undefined element does not go in.
- Type arguments found from values are plain (`Of(d)` with a `defined int d[]` makes a `List<int[]>`); write `Of<defined int[]>(d)`.
- `defined T[]` in a generic class with `T` = `int` is `defined int[]`. A `T` that is `defined int[]` makes `T[]` a plain array of arrays.
  `defined T` with `T` = `int[]` is `defined int[]`; with an array that cannot be defined (`byte[]`, `any[]`, `int[][]`) the word says nothing.
- `where T is of int[]` and `x is of int[]` look at the type without `defined`.
- A `null` among the elements in JSON is a `JsonException` ("$.Rows[0][1]: expected 'defined int', found null.").

## 2. The first value of a `defined` value

A `defined` value without an initializer starts like every other one: numbers at 0 (in their unit), `bool` at `False`, `char` at the character 0, a
string at `""`, an enum at its first value - and an **object at `new K()`**.

- `defined K k` as a field, an auto property or a static field without an initializer starts with `new K()` when `K` has a public constructor
  without parameters (or none at all, or one whose parameters all have defaults). When every constructor of the class sets the field anyway, no
  object is made before it.
- Without such a constructor, or when `K` is an interface: `E4000`, as before - give the field an initializer or set it in every constructor.
- A class that would contain itself that way, directly (`class Node { defined Node next }`) or in a circle, is `E4000`: its construction would never end.
- A field `T v` of a generic class starts the same way when `T` is `defined ...`: `Box<defined int>` at 0, `Box<defined Dog>` at `new Dog()`,
  `Box<int>` at undefined. `Box<defined N>` where `N` has no such constructor is `E4000` at the type argument - unless `Box` sets the field in every
  constructor or declares it `undefined T v`. The same holds for a local variable `T x` without a value.
- A **local variable** `defined Dog d` still needs its value (`E4000`): the owner's rule speaks of fields and properties, and a variable has its
  value one line further on. `defined int n`, `defined string s` start at 0 and `""`, as before.
- `Json.Deserialize` runs no constructor: a `defined` field that is not in the text starts at 0, `""`, ... - a `defined Dog` that is missing or `null`
  stays the `ArgumentException`. A `null` in a `List<defined int>` is a `JsonException` ("expected 'defined int', found null.").

## 3. `undefined T`

`undefined` in front of a type says that the value may always be undefined. It stands where `defined` may stand: a return type, a property, a field,
a parameter, a variable, and a type argument that is a type parameter (`List<undefined T>` in a generic class).

```fire
class Slot<T> {
    undefined T value                                  // starts at undefined, whatever T is
    public undefined Put(T v) { this.value = v }
    public undefined T TryGet() { return this.value }  // undefined: nothing there
}
var s = new Slot<defined int>()
print(s.TryGet())                 // undefined
defined int n = s.TryGet() ?? 0   // without the `?? 0`: TC022
```

- `undefined int x` is the type `int`, said explicitly: no other type, no other overload. The type checker takes the word: what a method declared
  `undefined string S()` gives may be undefined and is `TC022` where `defined` is wanted (a `string S()` says nothing about it; for a number `int M()`
  says it already).
- For a `T` it takes the `defined` of the type argument away.
- `defined undefined T`, `undefined defined T` and `undefined undefined T` are errors (`E3000`).
- `undefined Name(...)` stays the method without a result and `undefined lambda<...>` the lambda without a result. So the result of a lambda type cannot be
  written this way - it needs no word, a lambda type knows no `defined`. (A `T` that is a lambda type is fine: `undefined T`.)
- Methods that say "nothing there" with undefined, and are declared so: `Receive`/`TryReceive` of `Channel<T>`, `IChannelEnd<A, B>`, `ChannelEnd` and
  `Net.Channel<T>` (undefined: closed and empty, or nothing there now), `Dictionary.Get(key)` (without a fallback), `Handler.Live(f)`,
  `Data.Query.FirstOrDefault()`, `Data.Connection.QueryOne<T>(sql)`, `Find<T>(key)` of a connection and of a session, and `Second` of a `Data.Pair` (the partner of
  a `LeftJoin`). `First()`, `ElementAt()`, `Min()`, ... of linq throw instead, `FirstOrDefault(fallback)`, `Get(key, fallback)` and `TryGet` give what they were given.

## 4. How it is carried

The text of a type argument (`SetTypeArgs`, `New`, `is of`, the declared types) writes `defined int` as `!int`, `defined int[]` as `int![]`, `undefined T` as `?$k@Class`; a declared
type `undefined T` has the mark `\x0e` in front; `FirstValue` gives a `T v` its first value ([BYTECODE](BYTECODE.md) section 2). All of it is feature
level 10 (`DefinedTypeArgs`), which only programs that use it need. Natively a `TArg` carries the type without `defined` (`plain`) and, where the program needs
it, a function for the first value (`first`); a `defined int[]` is marked with `elems`, as the promise is one about the elements.
