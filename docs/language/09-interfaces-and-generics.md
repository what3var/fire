# Interfaces and generics

## Interfaces

An `interface` lists methods (and properties, see below) that a class promises to have. It has no fields and no code.

```fire
interface IShape {
    float Area()
    string Name()
}

class Square : IShape {
    float side
    construct(float s) { this.side = s }
    public float Area() { return this.side * this.side }
    public string Name() { return "square" }
}

class Disc : IShape {
    float r
    construct(float r) { this.r = r }
    public float Area() { return 3.14159 * this.r * this.r }
    public string Name() { return "disc" }
}

class Report {
    public static undefined Show(IShape s) { print(s.Name() + ": " + s.Area()) }
}
Report.Show(new Square(2.0))
Report.Show(new Disc(1.0))
print(new Square(1.0) is of IShape)     // True
```

- A class names its interfaces after the base class: `class Dog : Animal, IShape, IComparable`. It has at most one base class but any number of
  interfaces.
- A class that misses a method of its interfaces is a compile error (`E4010`): a method of the name with the number of parameters must be there, and
  its parameters must take what the interface's take (`TC041`, see [Implementing a method](#implementing-a-method)).
- The methods of an interface are public, and so are the methods that implement them - written `public`: `int Area()` without a modifier
  (it is private), `private int Area()` or `protected` for a method of `IShape` is a compile error (`E4063`). That holds for a derived class too - it cannot hide a method of its base class's interface with a
  `private` one. A public method inherited from the base class counts, and other methods of the same name (another number of parameters) may be
  private. A call through a value of an interface type (`s.Area()` with `IShape s`) therefore needs no access check.
- An interface is a type: parameters, fields, variables and return values can be declared with it, and `is of IShape` tests it. `catch (IShape e)`
  catches an exception whose class implements it.
- Interfaces can be generic: `interface ICommand<T> { undefined Execute(T context) }`. A type parameter of an interface may declare a variance
  (`interface ISource<out T>`, see [Variance](#variance-out-t-and-in-t)).
- A value of an interface type goes into a variable or parameter of a class only with a cast: `Circle c = s!Circle` (`Circle c = s` is the error
  `TC001`, in lax mode too - see [Classes and interfaces go up, not down](02-types.md#classes-and-interfaces-go-up-not-down)).
- Through a value of an interface type only what the interface declares (with the interfaces it extends) is reachable: `s.radius` or `s.Grow()`
  with `IShape s` is the error `TC008` (in lax mode too) even when the class of the object has the member, and a call with a
  number of arguments no declared method takes is the error `TC002`. A cast to the class reaches the rest: `(s!Circle).radius`; `(s!any).radius` is
  looked up only at run time. The ownership methods every object has
  (`TakeTo`, `TakeLocal`, `TakeUpwards`, `TakeGlobal`) are always allowed.

### Implementing a method

The method that implements a method of an interface has its name, its number of parameters and, per parameter, its type - so that every value a
caller may pass through the interface has a method to go to:

```fire
interface IHandler { undefined Handle(any x) }

class Printer : IHandler {
    public undefined Handle(any x) { print("something: " + x) }     // (implements IHandler.Handle)
    public undefined Handle(int x) { print("a number: " + x) }      // (a more specific overload: allowed)
}

// class Split : IHandler {                                          // error TC041: no Handle(any x) -
//     public undefined Handle(int x) { }                            // a float through IHandler would
//     public undefined Handle(string x) { }                         // find no method
// }

IHandler h = new Printer()
h.Handle(1)       // a number: 1      (the overload for the value, see below)
h.Handle(2.5)     // something: 2.5
```

What "the type" means (the same comparison as for `override`, [Classes](08-classes.md#overloading-by-type)):

- A class, an interface or an enum is compared by its fully qualified name (`Point` inside its namespace `Geo` and `Geo.Point` outside are one type); a
  number by its kind (`int`, `float`, `word` - not by its unit: `float : m` takes a `float`). The interface's type
  arguments are put in: `class IntBox : IBox<int>` implements `undefined Put(T value)` with `Put(int value)`.
- Arrays, lambdas and type arguments follow the rule of an assignment: `Take(List<string> l)` does not implement `Take(List<int> l)`, `On(undefined
  lambda<string> f)` not `On(undefined lambda<int> f)`, `Fill(any v[])` not `Fill(int v[])`; `Take(IEnumerable<int> l)` implements `Take(List<int> l)`. A
  `ref` parameter has exactly the interface's type.
- The result is written and fits the interface's: `public Area()` without a type for `float Area()` is `TC041` too (unless the interface's method gives
  `undefined` or `any`).
- A parameter of the class's method with `any`, without a type or of a type parameter takes everything, so it implements any parameter. An interface's
  `any` (or a parameter without a type) wants `any` in the class: `Handle(int x)` and `Handle(string x)` together are no `Handle(any x)`.
- A more general class counts (contravariance): `Take(Shape s)` implements the interface's `Take(Circle c)` when `Circle` derives from `Shape` - directly
  or through a chain of bases - or `Shape` is an interface `Circle` implements: every `Circle` the interface passes is a `Shape`. A class that only
  shares a base with the interface's (`Take(Rock r)` with `Rock : Shape`) or a more specific one (`Take(Circle c)` for `Take(IShape s)`) does not.
- The result of the class's method is the interface's result type or one that fits it: a class derived from it (`Circle Make()` for `IShape Make()`),
  not an `int` for a `float` - nothing converts the result on its way. The unit is the same (`float:cm W()` is no `float:m W()`), `any` is no `int`, and what the interface
  declares `defined` the method declares `defined` too (`TC041`, in lax mode too). For an interface's `undefined` or `any` any result fits.
- The method may be inherited from a base class. More methods of the name (other parameter types, other numbers of parameters) may stand next to it.

A wrong signature is the error `TC041` (in lax mode too), at the class: "Class 'Split' implements interface 'IHandler', but none of its methods
'Handle' takes the parameters of the interface's 'undefined Handle(any x)' (it has ...) - add 'undefined Handle(any x)'; overloads for more specific
types may stay". An override of a method of a base class follows the same rule for its result ([Classes](08-classes.md)).

**Which overload runs.** A call through the interface (`h.Handle(1)`) goes to the object's class and chooses among the overloads of the name there by
the values at run time, as a call on the class itself would - so `h.Handle(1)` runs `Handle(int x)`, not the `Handle(any x)` that implements the
interface. This is the current behaviour (VM and native alike); the method that implements the interface is the one that takes every value the
interface lets through.

### Properties in an interface

An interface can declare properties - written like an auto-property of a class, the accessors without bodies:

```fire
interface IGauge {
    int Limit { get; set; }
    string Label { get; }
    float Delay : ms { get; }
}

class Gauge : IGauge {
    public int Limit { get; set; }                          // an auto-property
    public string Label { get { return "gauge" } }          // a property with its own get
    public float Delay : ms { get; set; }                   // read-write for a read-only member: fine
}

IGauge g = new Gauge()
g.Limit = 5
print(g.Label + " " + g.Limit)      // gauge 5
// g.Label = "x"                    // error TC016: IGauge declares Label without 'set'
```

- `{ get; set; }`, `{ get; }` or `{ set; }`; the type is required (`any` if every type is allowed), a unit is written as in a class (`float Delay : ms`).
- The class implements it with a **property** of the same name - an auto-property, one with its own `get`/`set`, or one inherited from the base class.
  It needs at least the accessors the interface names; a read-only member may be implemented by a read-write property. A missing property (or a missing
  `set`) is `E4064`, a `private`/`protected` one `E4063`, a type that does not fit `E4066` (`TC041` where only the type arguments of the interface or
  the signature of a lambda tell: `string Value` for `T Value` of `IBox<int>`).
- The type: value types and units must be the same (`string` for `int` or `int : s` for `int : ms` is `E4066`). For classes, interfaces, arrays, type
  arguments and `defined` the getter may give something more special (`Dog Pet { get; }` for `Animal Pet { get; }`, `defined int` for `int`,
  `List<Dog>` for `IReadOnlyList<Animal>` - not for `List<Animal>`: type arguments are invariant, `E4066`) and a setter may take something more general - so a property with `get; set;` has exactly the interface's type.
- A **field** of the same name does not implement it (`E4065`), and neither do methods `get_Limit()`/`set_Limit(v)` - a property is what the interface promises.
- Through a value of the interface type the property has its declared type and unit (`g.Limit = "x"` is `TC001`), and writing a property declared without
  `set` (or reading one without `get`) is the error `TC016`, even when the class of the object would have the accessor.

### Interfaces that extend interfaces

An interface can extend one or more interfaces. A class that implements it implements all of their members and is of every one of them:

```fire
interface IReader { int Read() }
interface IWriter { undefined Write(int v) }
interface IStream : IReader, IWriter { int Size { get; } }

class Memory : IStream {
    int last
    public int Read() { return this.last }
    public undefined Write(int v) { this.last = v }
    public int Size { get { return 1 } }
}

class Copy {
    public static int Pull(IReader r) { return r.Read() }
}

IStream s = new Memory()
s.Write(7)
IReader r = s                    // no cast needed: an IStream is an IReader
print(Copy.Pull(s) + r.Read())   // 14
print(s is of IWriter)           // True
```

- A missing member of a base interface is `E4010` (`E4064` for a property), as for the interface itself.
- `is of`, casts (`r!IStream`), `catch`, overloads (`Pick(IWriter w)`) and `where T is of IReader` see the base interfaces too.
- Only interfaces can be extended (`interface I : SomeClass` is `E4067`). An interface may not extend itself over any chain (`E4068`); reaching the same
  interface on two ways (a diamond: `IBoth : ILeft, IRight` with `ILeft : IBase` and `IRight : IBase`) is fine.
- A generic interface can extend a generic one: `interface IList<T> : IEnumerable<T> { ... }` - `foreach` over an `IList<int>` knows its elements are `int`.
- Through a value of a derived interface the members of its base interfaces are reachable directly (`s.Read()` with `IStream s`).
- `Type.Of(x).Interfaces` (reflection) lists every interface the class reaches - the ones it names, the ones they extend and those of its base
  classes; `Type.Of(x).DeclaredInterfaces` only the ones it names itself (see [Probes and reflection](16-probes-and-reflection.md#reflection-import-reflection)).
- An interface of exceptions derives from the prelude's `IException` (`interface INotFound : IException { string key { get; } }`): a value of it can be
  thrown and caught (`catch (INotFound e)`), and its members include `Message`, `StackTrace`, `Frames`, `CanResume` and `resume`. A class that implements it must derive
  from `Exception` (`class NotFound : Exception, INotFound`) - `TC049` otherwise. An interface that does not derive from `IException` cannot be thrown (`TC039`) or
  caught (`TC040`). See [Exceptions](14-exceptions.md#exception-interfaces-iexception).

## IEnumerable

`foreach` works with every class that implements `IEnumerable` - or simply has a method `GetEnumerator()` whose result has `bool MoveNext()` and
`GetCurrent()`:

```fire
class Countdown : IEnumerable<int> {
    int start
    construct(int start) { this.start = start }
    public IEnumerator<int> GetEnumerator() { return new CountdownEnumerator(this.start) }
}
class CountdownEnumerator : IEnumerator<int> {
    int current
    construct(int start) { this.current = start + 1 }
    public bool MoveNext() { this.current--; return this.current > 0 }
    public int GetCurrent() { return this.current }
}
foreach (n in new Countdown(3)) { print(n) }    // 3 2 1
```

`MoveNext()` is called before every round; it returns `False` when there are no more elements. With `IEnumerable<int>` the type checker knows that
`n` is an `int`. Arrays, byte buffers, strings and `List<T>` are `IEnumerable` too, and `IReadOnlyList<T>` (`Count`, `[i]`) of their
element type.

### RawList

An enumerator costs two calls per element. A class that keeps its elements in an array, from the first place on and without holes, can give `foreach` the array itself: `[RawList "count"]`
before the array field, with the name of the field that holds the number of elements. `List<T>` does it as well.

```fire
class Track : IEnumerable<int> {
    [RawList "count"] private int points[]
    private defined int count = 0
    construct(int size) { this.points = new int[size] }
    public undefined Add(int p) { this.points[this.count] = p; this.count++ }
    // still needed: for `any`, linq and a variable of the type IEnumerable<int>
    public IEnumerator<int> GetEnumerator() {
        var all = new List<int>()
        for (var i = 0; i < this.count; i++) { all.Add(this.points[i]) }
        return new TrackEnumerator(take all)
    }
}
class TrackEnumerator : IEnumerator<int> {
    List<int> all
    int at = -1
    construct(List<int> all) { this.all = take all }
    public bool MoveNext() { this.at++; return this.at < this.all.Count }
    public int GetCurrent() { return this.all[this.at] }
}
var track = new Track(100)
track.Add(3)
track.Add(5)
foreach (p in track) { print(p) }       // 3 5
```

- Without a name (`[RawList] private defined int data[]`) all elements of the array count.
- The attribute is a promise: `GetEnumerator()` gives the same elements in the same order. The compiler cannot check that; a class with holes (like `Dictionary`) or another order does not carry it.
- The number is read once, when the loop begins; the array is read for every element. A collection may grow in the loop and replace its array.
- A derived class with a `GetEnumerator()` or an `operator[]` of its own is enumerated by its `GetEnumerator()`.
- At most one field of a class, an array with one dimension, its elements of the type of the `IEnumerable<T>`; the number is a field `defined int` of the same class. Everything else is an
  error (`E3199` to `E3202`, `TC064` to `TC066`, [errors](../tools/errors.md)).

### RawAdd

A class with `[RawList "count"]` can let the runtime append as well: `[RawAdd]` before the method that adds one element. `List<T>` does it.

```fire
class Scores : IEnumerable<int> {
    [RawList "count"] private int points[]
    private defined int count = 0
    construct() { this.points = new int[4] }
    [RawAdd] public undefined Add(int p) {
        if (this.count == this.points.length) {
            int more[] = new int[this.count * 2]
            for (var i = 0; i < this.count; i++) { more[i] = this.points[i] }
            this.points = take more
        }
        this.points[this.count] = p
        this.count++
    }
    public IEnumerator<int> GetEnumerator() {
        var all = new List<int>()
        for (var i = 0; i < this.count; i++) { all.Add(this.points[i]) }
        return all.GetEnumerator()
    }
}
var scores = new Scores()
for (var i = 1; i <= 5; i++) { scores.Add(i * 10) }     // the fifth finds no room: the body runs and makes some
foreach (s in scores) { print(s) }                      // 10 20 30 40 50
```

- The runtime stores a number, a `bool`, a string or `undefined` that fits the array as it is, where there is room behind `count`, and counts up. For everything else - a full array, an object, an
  array, a lambda, a value of a wrong type or with another unit - the body runs as without the attribute.
- The attribute is a promise: for such values the body does nothing but store and count. A body that also adds to a sum or raises an event does not carry it.
- The method has one parameter of the type of the elements and returns `undefined`; the array is the `[RawList "count"]` of the same class. Everything else is an error (`E3203` to `E3207`,
  `TC067`, `TC068`).
- A derived class that overrides the method runs its own. The attribute is not inherited.

## Generic classes

A class can have **type parameters**: `class Box<T>`. `T` stands for a type that is chosen with `new Box<int>(...)`.

```fire
class Box<T> {
    T item
    construct(T item) { this.item = item }
    public T Get() { return this.item }
}
var b = new Box<int>(5)
print(b.Get() + 1)                  // 6
var s = new Box<string>("x")
print(s.Get())
```

- Several parameters: `class Pair<K, V>`. Type arguments can be nested: `new Box<List<int>>(...)`.
- A type with arguments can be used everywhere a type stands: `Box<int> b`, `List<List<string>> rows`, `IEnumerable<float> Values()`.
- The type checker replaces `T` by the argument: `new Box<int>(5).Get()` is an `int`, and `b.item = "x"` is reported.
- **The type arguments are required**: a generic class is named with them everywhere - `List<int> xs`, `new List<int>()`, `class Bag : List<int>`,
  `x!List<int>`, `x is of List<int>`. `List xs` or `new List()` is the error `TC045` (lax and strict); the message shows what to write. A list for values
  of every type is a `List<any>` - it is no `List<int>` (see "A `List<any>` is no `List<int>`" below).
- **`generic List`** is the type of a list with whatever type arguments (see "`generic X`" below).
- A generic class can have the same name as a non-generic one (`Box` and `Box<T>`); the number of type arguments selects the class, and `Box` alone is
  the non-generic one.

### Declarations with type arguments are checked

A parameter, a field, a return value or a variable declared with a generic class and type arguments takes only an object with those type
arguments - anything else is an `ArgumentException` at run time:

```fire error TC002
class U { public static int Count(List<int> l) { return l.Count } }
any floats = new List<float>()
U.Count(floats)         // ArgumentException: Parameter 'l' is of type List<int>, not List<float>.
```

An object of a class derived from the generic one with these type arguments (`class IntBag : Bag<int>`) passes. `Bag<any>` takes
only an object made as `Bag<any>`; [`generic Bag`](#generic-x-whatever-the-type-arguments-are) takes every `Bag`, and `Bag` alone is no type (`TC045`).

### `generic X`: whatever the type arguments are

A method that only counts the elements of a list does not care what they are. `generic List` says that: a `List` with whatever type arguments.

```fire
class U {
    public static int Size(generic List l) { return l.Count }
    public static string Describe(any x) {
        if (x is generic List l) { return "a list of " + l.Count }     // the class alone; `x is of List<int> l` tests the type arguments too
        return "something else"
    }
}
print(U.Size(new List<int>([1, 2])))        // 2 - every List<...> goes into a generic List
print(U.Size(new List<string>()))           // 0
print(U.Describe(new List<float>([1.5])))   // a list of 1

generic List g = new List<int>([1, 2])
any first = g[0]                            // a read gives a value whose type is not known
g.Add(3)                                    // a write is checked at run time: g.Add("x") is an ArgumentException here
List<int> ints = g!List<int>                // out of it: a cast, like for any (the cast checks the type arguments)
```

`generic X` stands everywhere a type stands: variables, fields, parameters, return types, inside type arguments (`List<generic Box>`) and lambda types
(`undefined lambda<generic List>`), the cast `x!generic List` and the test `x is generic List`. It exists for generic classes and interfaces only
(`generic Dog` of a class without type parameters is `TC046`), and it is a type, not something to make: `new generic List()` is an error.
`generic` is a word only in front of a class name - a variable may still be called `generic`.

When to write which: the **type arguments** where the code knows them (`List<int>`); **`generic List`** where any list is meant and the code does
not depend on what is inside; **`List<any>`** for a list that really holds values of every type (`new List<any>()`).

### A `List<any>` is no `List<int>`

A `new List<any>()` is the class with every type argument `any`. It does not go where a type argument
is fixed, just as a `List<string>` does not go where a `List<int>` is declared:

```fire error TC001 TC002
class U { public static int Count(List<int> l) { return l.Count } }
List<int> a = new List<any>()     // error TC001: 'new List<any>()' makes a List<any>, ... - write 'new List<int>()'
List<int> b = new List<int>()     // fine
List<any> raw = new List<any>()
any x = raw
U.Count(x)                        // ArgumentException: Parameter 'l' is of type List<int>, not List<any> (an object keeps the type arguments it was made with: write 'new List<int>()').
generic List anything = b         // fine: a List<int> goes where generic List is declared - and still takes only ints
List<any> wrong = b               // error TC001: its type argument 'int' is no 'any' ... a 'List<any>' takes only a 'List<any>'
IEnumerable<any> reader = b       // fine: IEnumerable declares 'out T', a reader of 'any' reads every list
```

`any` is a type argument like every other: a declared `List<any>` holds only a `List<any>` - for the type checker, a cast, `is of List<any>` and
the checks at run time alike. What takes every list is `generic List`, a generic method (`List<T>`), or, for reading, `IEnumerable<any>` and
`IReadOnlyList<any>`.

The type checker reports it where it knows it (a `new`, a class that gives its base `any`: `class Bag : List<any>`); where the value is only known
as `generic List` or `any` the check at run time says so, in the VM and natively alike. It holds for every generic class and interface (`Dictionary`,
`HashSet`, `IEnumerable`, classes of the program) and for each type argument: a `new Dictionary<string, any>()` is no `Dictionary<string, int>`. A generic
method takes a `List<any>` for a `List<T>` parameter (`T` is `any` there). So the elements of a `List<int>` are ints - `l[i]` and `foreach` give nothing else.

### Interfaces and nested type arguments are checked too

An object has the type arguments for an interface that its class declares: a `List<int>` is an `IEnumerable<int>` (`class List<T> : IEnumerable<T>`), an
object of `class IntIter : IEnumerator<int>` is an `IEnumerator<int>`, a `Dictionary<string, int>` an `IEnumerable<KeyValuePair<string, int>>`; a
`List<any>` has `any`. And type arguments are compared whole - the type argument of a type argument too:

```fire error TC002
class U {
    public static int Sum(IEnumerable<int> e) { int n = 0; foreach (x in e) { n = n + x } return n }
    public static int Rows(List<List<int>> rows) { return rows.Count }
}
any words = new List<string>()
U.Sum(words)                      // ArgumentException: Parameter 'e' is of type IEnumerable<int>, not IEnumerable<string> (an object of class 'List').
any loose = new List<List<any>>()
U.Rows(loose)                     // ArgumentException: Parameter 'rows' is of type List<List<int>>, not List<List<any>>.
```

`Json.Deserialize<List<int>>("[1, 2]")` (`#import "json"`) makes a real `List<int>`, nested ones too; `"[1, \"x\"]"` is a `JsonException`
("$[1]: expected 'int', found a string."), as for a field of that type.

A class that implements an interface for a type and hands out values it does not check returns them as `any` (`public any GetCurrent()`); an enumerator
made with `any` (`new LooseIter<any>()`) is an `IEnumerator<any>` and does not go where an `IEnumerator<int>` is declared - make it with the type argument
(`new LooseIter<int>()`). Arrays, buffers and strings are checked the same way, as an `IEnumerable<T>` and an `IReadOnlyList<T>` of their element type
(a string where an `IEnumerable<int>` is declared: "... is of type IEnumerable<int>, not IEnumerable<char> (a string).").

### The cast `x!List<int>`

A value whose type is not known goes into a generic type with a cast that names the type arguments; the cast checks at run time that the object has them
(nested, through interfaces) - the hint of the type checker names it so:

```fire error TC001
any x = new List<int>()
List<int> l = x                   // warning TC001: ... without a cast - write 'x!List<int>' where the value certainly is one (or test it: 'if (x is of List<int> l)')
var ints = x!List<int>            // a List<int> for the type checker, checked at run time
any raw = new List<any>()
var no = raw!List<int>            // ArgumentException: Cannot convert a value of type 'List<any>' to 'List<int>'.
```

In generic code `x!List<T>` checks against the type argument of the running code. The other way round needs a cast as well: a `List<T>` or a `T[]` goes
into a `List<int>` or an `int[]` only as `l!List<int>`, because `T` may be another type (`TC001`). The type arguments belong to the cast when they follow the class name
on the same line and no name, literal or `(` comes after them on that line (`a!b < c > (d)` stays a comparison). `is of` tests the same, with the
type arguments too, and a pattern names the result: `if (x is of List<int> l) { print(l.Count) }`, `if (y is of int[] a) { ... }`.

**Migrating** code written before 19 December 2026: where a list made without type arguments goes into a typed declaration, give it the type
arguments of that declaration - `new List()` becomes `new List<int>()` (`new Dictionary<string, int>()`, `new HashSet<string>()`, `new Box<Dog>()`);
`class Bag : List` that is used as a `List<int>` becomes `class Bag : List<int>`. A method that returns a `List` to callers that declare a
`List<string>` returns a `List<string>`. Since 21 December 2026 every place names the type arguments: a list that really holds values of every type is a
`List<any>` (`new List<any>()`), a parameter or a field that takes any list is a `generic List`, `x is of List` becomes `x is generic List`, and
`class extends List { ... }` becomes `class extends List<T> { ... }`.

### Type arguments are invariant

A `List<Dog>` is no `List<Animal>`: a type argument fits only the same type - not a base class, not a derived one, and a `List<byte>` is no
`List<int>` either. A list keeps the type arguments it was made with, so a `List<Animal>` view of a list of dogs would let a `Cat` in. The type
checker refuses it in lax mode too, and the message says what to write instead:

```fire error TC001
class Animal { }
class Dog : Animal { }
List<Dog> dogs = new List<Dog>()
List<Animal> animals = dogs          // error TC001: ... its type argument 'Dog' is no 'Animal' - the type arguments of 'List' are invariant;
                                     // a reader takes an 'IReadOnlyList<Animal>' or an 'IEnumerable<Animal>'
```

The run time knows it too, with the width and the unit of a number: behind `any`, a `List<byte>` is of `List<byte>` and not of `List<int>`,
and what is put into it must fit:

```fire
any bytes = new List<byte>()
print(bytes is of List<int>)     // False
bytes.Add(255)                   // fits
bytes.Add(300)                   // OverflowException: 300 does not fit 'byte' (0 to 255) ...
```

So `Show(List<int> l)` and `Show(List<byte> l)` are two overloads. Read as an enumeration, a buffer or an `int[8] a[]` still passes for an
`IEnumerable<int>` as well as for one of its own width.

A method that only reads takes an `IReadOnlyList<Animal>` or an `IEnumerable<Animal>` - those interfaces declare `out T` (next section) and take a
`List<Dog>`, a `Dog[]` and every other reader of dogs; a method that writes takes the exact `List<Animal>`. Arrays are invariant the same way
(`Animal all[] = dogArray` is `TC001`). To change the element type, make a new container: `copy!List<Animal> dogs` (a typed copy, see
[Ownership](13-ownership.md#typed-copies-copyt-flatt-copyt)).

### Variance: `out T` and `in T`

A type parameter of an **interface** may declare how values of it travel. `out T` (covariant): `T` only comes out - a return value, a read-only
property; then an `ISource<Dog>` is an `ISource<Animal>`. `in T` (contravariant): `T` only goes in - a parameter; then an `ISink<Animal>` is an
`ISink<Dog>`. A class never declares a variance (its fields are read and written).

```fire
class Animal { public string Name = "animal" }
class Dog : Animal { }
interface ISource<out T> { T Get() }
interface ISink<in T> { undefined Put(T x) }
class DogSource : ISource<Dog> { public Dog Get() { return new Dog() } }
class Printer : ISink<Animal> { public undefined Put(Animal a) { print("got " + a.Name) } }

ISource<Animal> source = new DogSource()     // out T: a source of dogs gives animals
ISink<Dog> sink = new Printer()              // in T: what takes every animal takes dogs
sink.Put(source.Get()!Dog)                   // got animal
```

- The type checker checks the positions at the declaration: an `out T` in a parameter or in a property with `set`, an `in T` in a return value is
  `TC052` (in lax mode too). Only interfaces declare a variance (`class Box<out T>` is `E3183`).
- The standard library declares `IEnumerable<out T>`, `IEnumerator<out T>` and `IReadOnlyList<out T>` (`Count`, a read-only `[i]`, `foreach`);
  `List<T>` implements `IReadOnlyList<T>`, and arrays, buffers and strings are one of their element type.
- A number type argument still needs the same type - nothing is converted inside a container: an `IEnumerable<byte>` is no `IEnumerable<int>`.
- The run time follows the same rule when the static type is lost (`any`): the `ArgumentException` names the declared variance.
- Lambda types work the same way, as `<in P..., out R>` (see [Lambdas](12-lambdas.md#lambda-types)).

### `defined` and `undefined` with type arguments

A `List<int>` may hold `undefined`; a `List<defined int>` never does. What goes in is checked, what comes out needs no check:

```fire error TC022
var l = new List<defined int>()
l.Add(3)
defined int first = l[0]
int unknown
try { l.Add(unknown) } catch (e) { print(e.Message) }   // Parameter 'value' is of type T (defined int) and never undefined.
```

The compiler warns at `l.Add(unknown)` already (`TC022`; with `#strict` an error). `List<defined int>` and `List<int>` are two types that do not go into
each other; a method that only reads takes both as an `IEnumerable<int>` or an `IReadOnlyList<int>`, and `copy!List<defined int> l` makes one of the other. In a
generic class a field `T v` without a value starts at the first value of the type: a `Box<defined int>` at 0, a `Box<int>` at `undefined`. An object has no
first value: a `Box<defined Dog>` compiles only when `Box` gives the field an initializer, sets it in the first statements of every constructor or declares it `undefined T v`.

In front of an array type `defined` speaks of the elements, as in `defined int a[]`: a `List<defined int[]>` holds arrays without undefined elements.

```fire
var rows = new List<defined int[]>()
rows.Add([1, 2])                      // a new array becomes a defined one
int plain[] = [3, 4]
rows.Add(copy plain)                  // rows.Add(plain) does not compile (TC057): 'plain' would change for everyone who holds it
defined int row[] = rows[1]
print(row[0])                         // 3
```

This works for one pair of brackets; `List<defined int[][]>` is an error.

A [frozen array](07-arrays-and-lists.md#frozen-arrays) is a type argument too, a type of its own: what is no `frozen int[]` does not get in, and a dictionary finds it by its content.

```fire
var names = new Dictionary<frozen int[], string>()
names.Add([1, 2], "pair")             // a new array becomes a frozen one
frozen int key[] = [1, 2]
print(names[key])                     // pair
any o = names
print(o is of Dictionary<int[], string>)   // False
```

`undefined` in front of a `T` says the opposite: the value may be undefined, whatever `T` is - for a method that has nothing to give:

```fire
class Slot<T> {
    undefined T value
    public undefined Put(T v) { this.value = v }
    public undefined T TryGet() { return this.value }
}
var s = new Slot<defined int>()
print(s.TryGet())                      // undefined
defined int n = s.TryGet() ?? 0
print(n)                               // 0
```

`Channel.TryReceive()`, `Dictionary.Get(key)` and others are declared like this. `undefined Put(...)` stays the method without a result. All rules:
[DEFINED_TYPE_ARGUMENTS](../spec/DEFINED_TYPE_ARGUMENTS.md).

### Conditions: `where`

`where` restricts the type arguments. Conditions joined with `:` must all hold, groups separated by `,` are alternatives:

```fire
class Animal { }
class Dog : Animal { }
class Kennel<T> where T is of Animal {
    T resident
}
var k = new Kennel<Dog>()       // fine
// new Kennel<int>()            // error E4013: int is not an Animal
print(k is generic Kennel)   // True (`k is of Kennel<Dog>` tests the type argument too)
```

- `where T is of Name` - `T` is the class/interface `Name` or derives from it. A whole type can stand there: `is of IEnumerable<int>`, `is of int[]`,
  another type parameter (`class Pair<A, B> where B is of A`). `is of float` takes every width and unit of a `float`, but no `int`.
  For a generic type with whatever type arguments write `generic`: `where T is of generic IEnumerable` takes every list, array and string.
- `where T is in "mm"` - `T` is a unit of the same dimension as `mm`.
- `where T is of float : is in "mm"` - both; `where T is of Dog, is of Cat` - one of them.

The conditions are checked at `new`, at a base (`class Dogs : Kennel<Dog>`), at the call of a generic method and wherever a type is declared
(`Kennel<string> k`, a parameter, a return type, `x!Kennel<string>`, `List<Kennel<string>>` - all `E4013`). A type parameter counts as what its own
conditions say: `new Kennel<U>()` needs a `where U is of Animal` in the class or method around it.

A method can ask something of the `T` of its class, so the class takes every type and only the method does not:

```fire
class Bag<T> {
    public List<T> Items = new List<T>()
    public float Total() where T is of float {          // bag.Total() on a Bag<string> is E4013
        float sum = 0
        foreach (x in this.Items) { sum = sum + x!float }
        return sum
    }
}
```

The same goes for `class extends List<T>` and `class extends T[]`.

A value of type `any` needs a cast to go into a parameter with a condition - otherwise the compiler warns (`TC002`, an error with `#strict`):

```fire
class Animal { }
class Dog : Animal { }
class Feeder {
    public static undefined Feed<T>(T x) where T is of Animal { print(T is of Dog) }
}
any a = new Dog()
Feeder.Feed(a!Animal)       // Feeder.Feed(a): TC002
```

What the compiler cannot know, a call on an `any` receiver above all, is checked when the method is called: `names.Total()` with `any names = ["Ann"]` and
`where T is of float` throws an `ArgumentException` ("'Total' asks 'where T is of float' - here 'T' is 'string'.").

In the code of a generic class or method, `T is of Name` asks the same at run time - about the type argument that runs, not about a value:

```fire
interface IShape { }
class Animal { }
class Dog : Animal { }
class Box<T> {
    public string What() {
        if (T is of Animal) { return "animal" }    // Box<Dog>: the base class counts
        if (T is of IShape) { return "shape" }     // a class that implements IShape
        if (T is of int) { return "int" }
        return "other"
    }
}
print(new Box<Dog>().What() + " " + new Box<int>().What())   // animal int
```

`List<int>` is of `List`; a type argument that is not known (the type is not generic there) is of nothing (`false`). The same in the VM and natively.

A type parameter can also stand on the right: `x is of T` asks whether a value is one of the type argument, `x!T` casts to it:

```fire
class Filter {
    public static int Count<R>(any items[]) {
        int n = 0
        foreach (var x in items) { if (x is of R) { n += 1 } }
        return n
    }
}
print(Filter.Count<string>([1, "a", "b"]))   // 2
print(Filter.Count<int>([1, "a", "b"]))      // 1
```

The test takes the value as it is (`3` is no `float`, `300cm` no `int:m`); the cast converts a number as a declaration `T v` does (`3!T` is `3.0`) and throws an
`ArgumentException` when the value does not fit. Where the type argument is `any` or not known (a call through `any`), nothing is refused.

The conditions are checked at `new`. At run time fire does not create a separate class per type argument - a `Box<int>` and a `Box<string>` are
the same class - but every object keeps its type arguments, and what is stored in a `T` is checked against them:

```fire error TC002
class Box<T> {
    T item
    public undefined Put(T item) { this.item = item }
}
var b = new Box<int>()
any text = "x"
try { b.Put(text) } catch (ArgumentException e) { print(e.Message) }   // Parameter 'item' is of type T (int), not String.
var f = new Box<float>()
f.Put(3)                                                                // stored as 3.0
```

`new Box<T>()` inside generic code passes the type argument on, and a class like `class IntBox : Box<int>` fixes it for its objects. A lambda
made in generic code takes the type arguments it uses along.

A number type argument means exactly what the declaration `int x` or `int x : cm` means - `T` is replaced by it:

| Type argument | `T value` holds |
|---|---|
| `Box<int>` | whole numbers without a unit (`Put(4cm)` is a `UnitMismatchException`) |
| `Box<int : cm>` | whole numbers in cm (`Put(2m)` stores `200cm`, `Put(3kg)` is a `UnitMismatchException`) |
| `Box<float : any m>` | floats of the dimension length, in their own unit |
| `Box<int : any>` | whole numbers in any unit |

```fire
class Box<T> {
    T item
    undefined Put(T item) { this.item = item }
}
var lengths = new List<int : cm>()
lengths.Add(3m)
print(lengths[0])        // 300cm
```

### Typed specializations

A method of a generic class can have its own body for particular type arguments - written with the types in angle
brackets after its name. It stands beside the generic method and is chosen by the type arguments of the object:

```fire
class Box<T> {
    T items[]
    construct() { this.items = new T[4] }
    public string Describe(T value) { return "something" }
    string Describe<int>(defined int value) { return "the int " + value }
    T operator[](int i) { return this.items[i] }
    int operator[]<int>(defined int i) { return this.items[i] }
}
print(new Box<int>().Describe(5))        // the int 5
print(new Box<string>().Describe("x"))   // something
int nothing
print(new Box<int>().Describe(nothing))  // something - a `defined` parameter takes no undefined
```

- The types name every type parameter of the class (`Pair<K, V>`: `Get<int, string>()`), as plain types: `int`, `float`,
  `bool`, `char`, `string`, `byte`, `word` - or `any` for one left open (`Get<int, any>()`: every pair with an int key).
  `Box<int : cm>` is not a `Box<int>`.
- An argument that does not fit the parameters of the specialization goes to the generic method - the result is the
  same either way; the specialization only does the case faster.
- A field `T items[]` holds an array of the type argument's element (`Box<int>`: raw ints). Natively a specialization reads
  and writes it directly; `List<int>` and `List<float>` of the standard library are built like that.

## Generic methods

A method can have its own type parameters. They are taken from the arguments - the call is usually written without `<...>`:

```fire
class Util {
    public static T Pick<T>(T a, T b, bool first) {
        if (first) { return a }
        return b
    }
}
print(Util.Pick("a", "b", false))   // b - the type checker knows the result is a string
```

The type arguments found for a call are passed to it, so its parameters are checked like those of a generic class (`Util.Pick(1, text, true)`
with an `any text = "x"` is an `ArgumentException`). An `int` and a `float` together give a `float` (`Pick(2, 3.5, true)`), and the `2` is a
`2.0` already at the call. In native code a call with `int`, `float` or `bool` type arguments runs a copy of the method made for them, with
typed arithmetic - for generic methods and for the methods of a `Box<int>` or `Box<float>` alike.

The type arguments can also be written: `Util.Pick<string>(a, b, true)`. Then they are not inferred, and when the method is overloaded
(see [Overloading by type](08-classes.md#overloading-by-type)) the call means the generic overload with that many type parameters:

```fire
class Util {
    public static string Describe(string s) { return "a string" }
    public static string Describe<T>(T x) { return "something" }
}
print(Util.Describe("x"))           // a string
print(Util.Describe<string>("x"))   // something
```

A number gives its unit to the type argument: `T` is `int:cm` for `3cm` and `int` for `3`. Where the compiler does not know the unit (`x!int` of a
parameter `any`), `T` takes the unit of the value when the method is called. The list keeps this unit. A value whose type is written `int:any` gives `T` = `int:any`: `"3cm".ToInt()` can have
any unit, so `texts.Select(s => s.ToInt()).ToList()` is a `List<int:any>`. Write the type argument for a list of mixed units:

```fire
class Util {
    public static List<T> ListOf<T>(T x) {
        var list = new List<T>()
        list.Add(x)
        return list
    }
    public static undefined Show(any x) {
        var list = Util.ListOf(x!int)       // List<int> for 3, List<int:cm> for 5cm
        try {
            list.Add(1m)
            print(list[1])
        } catch (UnitMismatchException e) {
            print(e.Message)
        }
    }
}
Util.Show(5cm)                              // 100cm
Util.Show(3)                                // Expected unit 'unitless', got: m.
var mixed = Util.ListOf<int:any>(3)
mixed.Add(5cm)
print(mixed[1])                             // 5cm
```

A declaration of the result is checked too: `List<int> a = Util.ListOf(x!int)` throws an `ArgumentException` when `x` is `5cm`.

## Generic types of the standard library

| Type | Meaning |
|---|---|
| `List<T>` | a growing list (see [Arrays and lists](07-arrays-and-lists.md#lists-listt)) |
| `Dictionary<K, V>`, `HashSet<T>` | keys and values, a set (see [Arrays and lists](07-arrays-and-lists.md#dictionaries-and-sets-dictionaryk-v-hashsett)) |
| `Channel<T>`, `IChannel<T>`, `IChannelEnd<A, B>` | a queue between threads (see [Threads and actors](15-threads-and-actors.md#channels)) |
| `IEnumerable<T>`, `IEnumerator<T>` | something that `foreach` can walk through |
| `ICommand<T>`, `Command<T>` | a command as an object: `Execute(T context)` calls a lambda |
| `Query<T>` | a query of `#import "linq"` |

## Exercises

1. Add a third shape `Triangle` to `IShape` and print the total area of an array of shapes.
2. Write a generic class `Pair<A, B>` with `First` and `Second` and a method `Pair<B, A> Swap()`.
3. Write `class Range : IEnumerable<int>` that counts from `first` to `last` in steps of `step` (`from` and `to` are keywords, not names).
4. Restrict a generic class `Measure<T>` to lengths with `where T is in "m"` and try it with `"cm"` and `"kg"`.
5. Write `static T Largest<T>(T values[])` and call it with an `int` array and a `float` array.
