# Classes

Classes are the building blocks of every larger fire program: all methods live in classes (there are no free functions), and objects are created
from them with `new`.

## Fields, constructors, methods

```fire
class Animal {
    public string Name             // a field
    int legs = 4            // a field with an initial value
    public static int Created = 0  // one value for the whole class

    construct(string name) {
        this.Name = name
        Animal.Created++
    }

    public string Describe() {
        return this.Name + " has " + this.legs + " legs"
    }
}

var cat = new Animal("Tom")
print(cat.Describe())
print(cat.Name)
print(Animal.Created)       // 1
```

- A **field** is declared like a variable: `Type name` or `Type name = value`. A field always has a type (`var` is only for local variables).
  The initial values are set before the constructor runs.
- `construct(...)` is the **constructor**; `new Animal("Tom")` calls it. A class without a constructor gets an empty one. A `new` with a number of
  arguments that no constructor takes is an error (`TC002`, in lax mode too: `new Animal()` when the only constructor takes a name). Calling a method
  the class does not have (`cat.Fly()`) is the error `TC008`, calling one with a number of arguments that none of its overloads takes (`cat.Eat()`
  when `Eat` takes the food; arguments with a default value may be left out) the error `TC002`; through `any` they are the `MissingMemberException`
  and the `ArgumentException` at run time.
- **The fields of a class are fixed**: an object has exactly the fields its class (and its base classes) declare. Writing a field the class does not
  declare is an error when the type is known (`cat.Age = 3`: `TC008`, in lax mode too), and so is reading one (`print(cat.Age)`); through `any` it is the
  catchable `MissingMemberException` at run time - the same as reading one (`Field 'Age' does not exist on an instance of 'Animal' (and there is no 'set_Age' property either).`). Nothing adds a field to an
  object afterwards, neither in the VM nor natively (`Reflect.Set` of an unknown name is a `ReflectionException`). A property with only `get` cannot
  be assigned (`ArgumentException`), one with only `set` cannot be read (`MissingMemberException`).
- A **method** is `ReturnType Name(parameters) { ... }`. A method that returns nothing is declared `undefined`. A method without a return type returns
  `any` (the type checker says so, `TC005`). In a method declared `undefined`, `return` stands alone: `return 5` and `return Other()` are the
  error `TC003` (also when `Other` gives nothing - write `Other()` as a statement and `return` after it).
- Inside a method `this` is the object. A field can also be written without `this.` (`Name` instead of `this.Name`) when no local variable has the
  same name.
- `static` fields and methods belong to the class: `Animal.created`, `Calc.Twice(2)`. A static method has no `this`. A name is static or for instances, never both: a class must not declare a
  static and an instance member of the same name - methods, fields and properties alike, also over its base classes (`E4076`, see
  [Parameters](#parameters)). A field or a property is declared once in a class (`E4077`).
- **A derived class that declares a field of its base class once more** means the same field: it can give it another initial value, but the type is the same - with its unit,
  its width and `defined` - and it is not less accessible (`protected` may become `public`). Anything else is the error `TC041`: give the field another name.
- **A private field with the name of a private field of a base class** is a field of its own, of any type: each class reads and writes its own, and code that
  has the object as `any` finds the one of the base class. This is easily confused, so it is the warning `TC074`. In error texts and in the debugger the derived
  class's field has the class in front of its name (`B_n`). A field that is not private cannot have the name of a private one of a base class (`TC041`).
- **Order of the static initial values**: they are set once at program start, before the first statement of the program runs. An initial
  value runs **after the initial values of the static fields it needs** - the fields it reads itself, and those read by the code it calls while
  it runs: static methods and properties (`Config.Compute()`, `Config.Size`), the constructors and the field initial values of the objects it
  makes (`new Grid()`), the methods it calls on `this` or on a variable whose class is known (`var g = new Grid(); g.Size()`) - and so on
  through all of them. The compiler works this out; the order of the declarations decides only between fields that do not need each other
  (class by class in the order of the program - the standard library and the imported libraries first, then the files of the project in their
  order - and in a class from the top down). Fields that need each other in a cycle are an error when the program is compiled (`E4078`, the
  message names the cycle: `A.x -> B.y -> (through B.Get()) A.x`; a field that reads itself: `E4073`).

  Not seen by the compiler (the order of the declarations applies, the field may still be `undefined`): a read through `any` or an interface
  (`any c = ...; c.Width`), through reflection, a call of a method of a derived class that overrides the one called, and the body of a lambda -
  it runs when it is called, so a lambda in an initial value may read every static field.

  **Top-level variables** are set by the top-level code, which runs after all static initial values: a static initial value that reads a
  top-level variable itself is an error (`E4079`; one in a lambda is fine, and so is a method that reads it when it is called later). The
  other way round always works: the top-level code reads the static fields set already.

  ```fire
  class Config {
      public static int Tile = Sizes.Unit * 2       // runs after Sizes.Unit, although Sizes comes later
      public static Grid Layout = new Grid()          // the constructor reads Grid.Width: runs after it
      public static int Area = Config.Compute()     // Compute reads Grid.Width: runs after it
      static int Compute() { return Grid.Width * Grid.Width }
  }
  class Sizes {
      public static int Unit = 8
  }
  class Grid {
      public static int Width = Config.Tile * 4
      public int Cells
      construct() { this.Cells = Grid.Width * 2 }
  }
  print(Config.Tile)          // 16
  print(Grid.Width)           // 64
  print(Config.Layout.Cells)    // 128
  print(Config.Area)          // 4096
  ```

## Parameters

```fire
class Calc {
    public int Add(int a, int b) { return a + b }
    public int Add(int a, int b, int c) { return a + b + c }
    public string Greet(string name, string greeting = "Hello") { return greeting + ", " + name }
}
var c = new Calc()
print(c.Add(1, 2))              // 3
print(c.Add(1, 2, 3))           // 6
print(c.Greet("World"))         // Hello, World
print(c.Greet("World", "Hi"))   // Hi, World
```

- **Overloads**: several methods (and constructors) with the same name are allowed when they have a different **number** of parameters or different
  parameter **types**. The overload closest to the given values runs (see [Overloading by type](#overloading-by-type)).
- **Static and instance methods are never overloads of each other**: all methods of one name in a class are either `static` or not. Mixing them
  is forbidden - `static int Get(int a)` next to `int Get()` is not allowed, even with other parameters; give one of them another name (`E4076`). The
  same holds for fields and properties: `static int n` next to `int n`, a static property next to an instance method of its name.
- **Default values**: `Type name = value` makes a parameter optional. Optional parameters stand at the end.
- A parameter without a type is `any` (`TC004`).
- **Passing**: numbers, `bool`, `char` and strings are copied; objects, arrays and lambdas are passed by reference.
- **`ref`**: a parameter declared `ref` changes the caller's variable itself. The call needs no marker:

```fire
class Util {
    public static undefined Swap<T>(ref T a, ref T b) { T t = a; a = b; b = t }
}
int x = 1
int y = 2
Util.Swap(x, y)
print(x + " " + y)      // 2 1
```

A `ref` argument must be a variable, a field (also a static one: `Counter.total`) or an array element (a property is none of them, what is `readonly` must not change: `E4051`, `E4052`); `ref` parameters cannot have a default value.

The variable must have **exactly** the type of the parameter, because the method reads it and writes it (`TC002`):

- `ref any x` takes only variables of type `any`: the method could store a text in an `int`. A method for every type is generic, like `Swap<T>` above.
- `ref Animal a` takes no variable of the class `Dog`: the method could store a `Cat` in it. The same for `ref List<Animal>` and a `List<Dog>`.
- `ref int n` takes no `defined int` variable (the method could store `undefined`), `ref defined int n` no `int` (it may be `undefined`).
- The width counts too: `ref int n` takes no `byte` and no `int[8]` variable (the method could store 1000), `ref float f` no `float[32]` - nor the
  other way round. A method with `ref int[8] n` does not override one with `ref int n`.

Where the class of the receiver is not known (`any o; o.Set(i)`), the same mismatch is an `ArgumentException` at run time, and the variable is unchanged.
An `any` variable goes to every `ref` parameter; what it holds is checked at the call. For `ref` in an actor see [Threads and actors](15-threads-and-actors.md#ref-parameters-of-actors).
Lambdas have them too: [`undefined lambda<ref int>`](12-lambdas.md#ref-parameters).

### Named arguments

An argument can name its parameter: `name: value`. Named arguments follow the positional ones, in any order; a parameter that gets no argument takes
its default value - also one in the middle:

```fire
class Window {
    public string Title
    construct(string title, int width = 640, int height = 480, bool resizable = true) {
        this.Title = title + " " + width + "x" + height + (resizable ? "" : " fixed")
    }
    public static string Line(string text, int indent = 0, string bullet = "-") { return indent + bullet + " " + text }
}
print(new Window("Editor", height: 300).Title)              // Editor 640x300
print(new Window("Tool", resizable: false, width: 200).Title) // Tool 200x480 fixed
print(Window.Line("item", bullet: "*"))                     // 0* item
```

- Methods (also static ones, `base.` and extensions) and constructors take named arguments; lambdas, native and `extern` functions do not.
- The names take part in the choice of an overload and find a `ref` parameter, also through a receiver of type `any`.
  One limit: with `--linkage static` or `shared`, code of a library cannot call a method with named arguments on an object of a class the library does not know (an
  `ArgumentException` that says so); a class derived from one it knows works, except where a default value stands in the middle or its overloads have the names in different places.
- Write a space after the colon: `size: 2`. `x:m` without a space is a [unit conversion](05-units.md) (`print(distance:m)`), also as an argument, and so is `x:` when no value follows: before an operator, a comma or the closing parenthesis, and `x:!`
  (`print(a: + b)`, `F(a:)`, `F(a:!, b)`). `F(flag: !x)` and `F(a: -b)` have a value after the colon and are named arguments.
- A name that the parameters do not have, and a parameter without argument and without default value, are compile errors (`TC011`) when the
  method is known when compiling (otherwise an `ArgumentException` at run time). A name given twice and a positional argument after a named one are
  syntax errors.
- The arguments are evaluated in the order they are written; then each goes to its parameter.
- With overloads, only the overloads that have parameters of these names come into question.

## Inheritance

A class can derive from **one** base class: `class Dog : Animal`. It inherits all fields and methods; a method with the same name and parameters
**replaces** the inherited one and is marked **`override`** (every method can be overridden, there is no `virtual` keyword).

```fire
class Animal {
    string name
    construct(string name) { this.name = name }
    public string Speak() { return "..." }
    public string Describe() { return this.name + " says " + this.Speak() }
}
class Dog : Animal {
    construct(string name) : base(name) { }
    public override string Speak() { return "Woof" }
    public override string Describe() { return base.Describe() + "!" }
}

Animal a = new Dog("Rex")
print(a.Describe())             // Rex says Woof!
print(a is of Dog)              // True
```

- `override` stands after the access modifier, which it always writes - the access of the member it replaces (`public override string Speak()`,
  `protected override undefined Draw(...)`; without one it is the error `E4085`, another one `E4086`; a private member cannot be overridden, `E4087`). It
  also marks a property (`public override int Legs { get { ... } }`) and an operator (`override bool operator==(any o)` - operators are public and take no
  modifier) that replace inherited ones. Without it the type checker warns (`TC014`, in strict mode an error); `override` on a
  member that replaces nothing - a typo in the name, other parameter types - is always an error (`TC015`). A method that only implements an interface method is
  not marked, nor are static members, constructors and destructors.
- The result of an override is that of the method it replaces, or a class derived from it (`Dog Create()` for `Animal Create()`;
  anything for `undefined` and `any`). `any` does not replace an `int`, a length in `cm` no length in `m` (declare `m`: `return 5cm` converts by itself), and an `int` no
  `defined int`. A result is not converted: `int F()` over `string F()` or `float F()` is an error too, although `string s = 5` and `float f = 5` work. `string Count()` over `int Count()` is the error `TC041`, in lax mode too. So is an override that
  names no result type (`public override Count()`), unless the replaced method gives `undefined` or `any`. A property has the same type and unit; where
  the replaced one only has `get`, its type may be a derived class.
- `construct(...) : base(args)` calls the constructor of the base class first.
- `base.Method(...)` calls the version of the base class.
- Constructors are not inherited: `new Dog(...)` uses only the constructors of `Dog`.
- A variable of the base type can hold an object of a derived class; calls go to the method of the real class.
- Besides the base class, a class can implement several interfaces: `class Dog : Animal, IComparable` (see
  [Interfaces and generics](09-interfaces-and-generics.md)).

## Access: `public`, `private`, `protected`

A field, a property or a method **without an access modifier is private** (static ones too) - as in C#. `public` members can be used everywhere,
`private` members only inside the class itself, `protected` members also in derived classes. A **constructor** without a modifier is public;
classes, interfaces and enums are always public, and so are the members an interface declares. The rule applies to the code, not to the object: a
method of `Account` may use the `private` members of any other `Account`, and a lambda inside a method counts as code of its class (also one bound
with `on`: the members of its target need the access of the class the lambda is written in). Code outside of every class (the top level of a
program) may use only public members.

A base class can leave a step to the classes derived from it: it calls its own `protected` method, and the override of the object's class runs.

```fire
class Shape {
    protected int Size() { return 1 }
    public string Describe() { return "size " + this.Size() }
}
class Square : Shape { protected override int Size() { return 2 } }

print(new Square().Describe())   // size 2
```

> Write `public` on what other classes, the top level, markup bindings or
> serializers use; an override and the implementation of an interface method write their modifier (`public override ...`, `public int Area()`).

The access is decided when the program is compiled, wherever the class of the object is known: `this`, a variable, field or parameter with a type,
`var a = new Account()`, the result of a method with a return type, `ClassName.Member` and `new ClassName(...)`. A forbidden access is then an error
(`TC012`, in lax mode too), with the same message the run time would give:

```fire
class Account {
    private int balance = 0
    protected string owner = "nobody"
    public undefined Deposit(int amount) { this.balance += amount }
    public int Balance() { return this.balance }
}
var acc = new Account()
acc.Deposit(50)
print(acc.Balance())            // 50
// print(acc.balance)           // error TC012: Field 'balance' of 'Account' is private and cannot be accessed from here.
```

Only where the class is not known - a value of type `any` (or without a type) and the reflection (`Reflect.Get`, `Reflect.Call`, ...) - the check
happens at run time and a forbidden access throws an `AccessDeniedException`:

```fire
any some = acc
try {
    print(some.balance)
} catch (AccessDeniedException e) {
    print(e.Message)            // Field 'balance' of 'Account' is private and cannot be accessed from here.
}
```

A variable of a base class can hold an object of a derived class, and the member is looked up on the real object. When a derived class declares
the same name again with another access, the compiler cannot know which one is found, and the run time decides. `#performance` leaves out the
checks at run time, not the ones of the compiler.

The methods and properties of an interface are public: a class implements them with methods and properties written `public` (a `private` or `protected` one, or one without a modifier, is the error `E4063`, see
[Interfaces and generics](09-interfaces-and-generics.md)). A call through a value of an interface type is therefore always allowed - nothing is
checked for it, neither by the compiler nor at run time.

## Naming

Public members - fields, properties, methods and events - are written in **PascalCase**: `Message`, `Count`, `Add`, `Changed`. Private members,
parameters and locals are usually camelCase (`message`, `count`):

```fire
class Order {
    int count                                       // private: camelCase
    public string Customer                          // public: PascalCase
    public int Count { get { return this.count } }
    construct(string customer) { this.Customer = customer }
    public undefined Add(int amount) { this.count = this.count + amount }
}
```

This is a style agreement, not a rule of the language: the compiler does not check it and reports nothing - a lowercase public member compiles and
works as before. The prelude (`e.Message`, `IndexOutOfBoundsException.Index`, `StackFrame.Line`, `Resource.Id`,
[Exceptions](14-exceptions.md#the-message-the-property-message)), the standard packages, the samples and the examples of this documentation follow it
([SPEC 5.1.2](../spec/SPEC.md#512-naming-a-style-convention)); a lowercase public member in older code is renamed when it is touched.

## `readonly`

A `readonly` field can be set only in its initializer or in a constructor of its class or of a class derived from it (as `this.field = ...`). The compiler reports
`this.field = ...` in other methods and `obj.field = ...` from anywhere else (`E4052`). The field that `obj.field` means is the one of the class of
`obj`: a field or property of the same name in another class does not count. Where the class of `obj` is not known (`any`), the write is reported
only when every instance member of that name in the program is a `readonly` field. A `static readonly` field is set only by its initializer:
`ClassName.field = ...` is the error `E4081` (it says nothing about `obj.field` of an object).

```fire
class Circle {
    public readonly float Radius
    construct(float r) { this.Radius = r }
}
print(new Circle(2.5).Radius)
```

## Properties

A property looks like a field but runs code on reading (`get`) and writing (`set`); in `set`, `value` is the new value.

```fire
class Temperature {
    public float Celsius
    public float Fahrenheit {
        get { return this.Celsius * 9 / 5 + 32 }
        set { this.Celsius = (value - 32) * 5 / 9 }
    }
    public bool Freezing { get { return this.Celsius <= 0 } }      // read-only
}
var t = new Temperature()
t.Fahrenheit = 212
print(t.Celsius)        // 100
print(t.Freezing)       // False
```

**Auto-properties** create the field themselves: `string Name { get; set; }`, with an initial value `int Count { get; set; } = 5`. The hidden field is called `_AutoName`; a get-only auto-property is
set through it in the constructor:

```fire
class Person {
    public string Name { get; set; }
    public int Age { get; }
    construct(string name, int age) {
        this.Name = name
        this._AutoAge = age
    }
}
var p = new Person("Ada", 36)
p.Name = "Ada L."
print(p.Name + ", " + p.Age)
```

Writing a property without `set` or reading one without `get` is an error. A property must not have the same name as a field.

## Destructors

`destruct()` runs when the object is destroyed - when its owner ends (for a local object: when its block is left) or with `delete`. For a derived
class the destructors of the whole chain run, the derived one first. See [Ownership](13-ownership.md).

```fire
class Handle {
    string n
    construct(string n) { this.n = n; print("open " + n) }
    destruct() { print("close " + this.n) }
}
{
    var r = new Handle("A")
    print("using A")
}
print("after")          // open A, using A, close A, after
```

## Overloading by type

Overloads with the same number of parameters are told apart by the types of their parameters. The one **closest to the values** runs: per argument
the exact type or class first, then a base class (the closer, the better), then an interface, then a type parameter, then `class` (any object),
then an untyped (`any`) parameter - so **derived class > base class > interface > generic > `class` > `any`**.

```fire
interface IShape { float Area() }
class Animal { }
class Dog : Animal { }
class Puppy : Dog { }
class Square : IShape { public float Area() { return 4.0 } }

class Show {
    public static string Of(int x) { return "int" }
    public static string Of(float x) { return "float" }
    public static string Of(Animal a) { return "animal" }
    public static string Of(Dog d) { return "dog" }
    public static string Of(IShape s) { return "shape" }
    public static string Of<T>(T x) { return "generic" }
}
print(Show.Of(1))               // int
print(Show.Of(2.5))             // float
print(Show.Of(new Puppy()))     // dog - Dog is closer to Puppy than Animal
print(Show.Of(new Animal()))    // animal
print(Show.Of(new Square()))    // shape
print(Show.Of("text"))          // generic
print(Show.Of<int>(1))          // generic - written type arguments mean the generic method
```

- The values decide at run time: a variable of type `any` picks the overload of what it holds then. Where the type checker knows the argument types,
  it makes the same choice and knows the return type of that overload.
- When it knows the type of every argument and **no overload takes them**, the call is the compile error `TC002` (in lax mode too):
  `Show.Of(true)` with only `Of(int)` and `Of(string)` gives `No overload of 'Of' of 'Show' takes (bool) - the candidates are Of(int), Of(string)`.
  Through `any` the values decide, and a call that none takes is the `ArgumentException` at run time. Nothing is reported where the run time could
  still find one (an object of a base class for a parameter of a derived class, a generic parameter, a derived class with a method that takes it).
  A method of `class extends string` (or `int`, ...) that is the only one of its name gets the argument check of any call: `"a".Y("s")` with only
  `Y(int n)` is `TC002` as well.
- An `int` goes into a `float` parameter, but an exact `int` overload wins. An `int` goes into a `word` parameter too, and rather there than into
  a `float` one; a `float` never goes into a `word` parameter.
- An **enum** is a type of its own: `Of(int n)`, `Of(Color c)` and `Of(Shade s)` are three overloads. An enum value picks its enum's overload, a number
  the `int` one - also next to default values: with `F(int a, int m = 0)` and `F(int a, Color m)`, `F(1, 1)` is the first and `F(1, Color.Red)` the
  second. A number never goes into an enum parameter; only where the values decide (`any`) and no overload of its enum exists does an enum value go into
  an `int` parameter, as its number ([Enums](10-enums-and-namespaces.md#declarations-with-an-enum-are-checked)).
- The type of a parameter is its **full type**: an array with its element type (`int a[]`, `string a[]`, `int a[][]`), a buffer (`byte a[]`), a
  generic class with its type arguments (`List<int>`, `List<string>`), a lambda type with its types (`bool lambda<int>`), a number with its unit
  (`float:m`). All of these are different overloads:

  ```fire
  class Show {
      public static string Of(int a[]) { return "ints" }
      public static string Of(string a[]) { return "strings" }
      public static string Of(any a[]) { return "any array" }
      public static string Of(List<int> l) { return "list of ints" }
      public static string Of(List<string> l) { return "list of strings" }
  }
  int xs[] = [1, 2]
  print(Show.Of(xs))                    // ints
  print(Show.Of(["a", "b"]))            // strings - a literal with values has the type of its values
  print(Show.Of(new List<string>()))    // list of strings
  any a = xs
  print(Show.Of(a))                     // ints - the array carries its element type
  ```

  - Arrays and type arguments are exact: a `Dog[]` goes to `Of(Dog a[])`, not to `Of(Animal a[])`. Behind the exact type come
    `generic List`, a parameter typed with a type parameter (`T a[]`, `List<T>`), then an interface (`IEnumerable<int>`), `class` and `any`.
  - An argument that has no type of its own does not choose between two such overloads: `Show.Of([])` is the error `TC056` - write
    `Show.Of([]!int[])` or pass a typed variable. The same holds for a lambda without parameter types (`x => x`) where two lambda types of one
    parameter count are declared: write `(int x) => x`.
  - A literal with values is typed by its values first: `Show.Of([true])` with only `Of(int a[])` and `Of(string a[])` is `TC002` - there is
    no overload for an array of `bool`.
  - An array **without an element type** (`any a = [1, 2]`) fits only the `any a[]` overload, always; without one the call throws an
    `ArgumentException` that asks for the cast (`Show.Of(a!int[])`). And `any a[]` takes only such an array: a typed array through `any`
    goes to its own overload or to none.
  - Arrays also differ by what their elements are: `Of(float:m a[])` next to `Of(float:s a[])`, `Of(List<int> a[])` next to
    `Of(List<string> a[])`, `Of(int lambda<int> a[])` next to `Of(string lambda<string> a[])`, `Of(class a[])` next to `Of(any a[])`.
  - A lambda carries the types of its parameters and of its result, so a lambda that came through `any` chooses between
    `Of(int lambda<int> f)` and `Of(string lambda<string> f)` by them. Only a lambda without types (`any f = x => x`) cannot: the call throws
    and asks for the cast (`f!(int lambda<int>)`). A method reference chooses the overload its method fits: `Show.Of(Tools.Twice)`.
- `ref` belongs to the type: `F(int n)`, `F(ref int n)` and `F(ref string s)` are three overloads. One with a `ref` parameter only takes a variable that is
  declared with exactly that type (also at run time, when the receiver is an `any`); a variable of another type goes to another overload, or the call is an
  error. Beside `F(ref int n)`, `F(int n)` comes first. An `any` variable goes by what it holds.
- Two methods with the same parameter types in one class are an error (`E4000`; `Color` twice is the same type, `int` and `Color` are not). So are
  two whose types the run time cannot tell apart, and the message says why: the width of a single number (`int n` next to `int[8] n`;
  a value carries none). The width and the unit of the elements of an array do count, also inside a type argument (`List<int[8][]>` next to
  `List<int[]>`, `float:m a[][]` next to `float:s a[][]`).
- In a derived class, a method with the same parameter types (or untyped ones) **overrides** the inherited one (mark it `override`); with other types it is one more
  overload next to it.
- Constructors and operators (`Vec operator*(float f)`, `Vec operator*(Vec o)`) are overloaded the same way - constructors by the types of a
  lambda too (`construct(int lambda<int> f)` next to `construct(string lambda<string> f)`).

## Operator overloading

A class can define the operators `+ - * / % ^ & | # << >> >>> == != < <= > >=` and the index `[]`. `this` is the left operand; the right one is the
parameter. Only the left operand decides: `5 + point` does not call the operator of `Point`.

```fire
class Point {
    int x
    int y
    construct(int x, int y) { this.x = x; this.y = y }
    Point operator+(Point o) { return new Point(this.x + o.x, this.y + o.y) }
    bool operator==(any o) { return o is of Point && this.x == o.x && this.y == o.y }
    string ToString() { return $"({x}, {y})" }
}
print(new Point(1, 2) + new Point(3, 4))        // (4, 6)
print(new Point(1, 2) == new Point(1, 2))       // True

class Bag {
    int data[]
    construct() { this.data = new int[3] }
    int operator[](int i) { return this.data[i] }               // read: bag[i]
    undefined operator[](int i, int v) { this.data[i] = v }     // write: bag[i] = v
}
var bag = new Bag()
bag[1] = 4
print(bag[1])
```

Without `operator==`, `==` compares objects by reference (the same instance).

`x == undefined` of an object whose class declares `operator==` calls that operator with `undefined`. The type checker knows up front which operators exist -
it reads every source of the run, the packages and the libraries too -, so a comparison with an object is a `bool` unless the class of the left operand (for
an interface: a class that implements it; for an `any`: any class) or a class derived from it declares that operator; then its type is `any`, because an
operator may return anything, and a condition of it is the warning `TC001` ([SPEC 5.11](../spec/SPEC.md#511-operator-overloading)).

An operator is overloaded by the type of the right operand like a method, and an enum is a type of its own there:

```fire
enum Color { Red, Green }
class Box {
    int n
    construct(int n) { this.n = n }
    Box operator*(int k) { return new Box(this.n * k) }
    Box operator*(Color c) { return new Box(this.n + 100) }
    string operator[](int i) { return "int " + i }
    string operator[](Color c) { return "color" }
}
Box b = new Box(2)
Box c = b * Color.Red      // operator*(Color); the result is a Box, no cast needed
b *= 3                     // b = b * 3: operator*(int)
print(b[Color.Green])      // color
```

Where the types of the operands are known and nothing takes them, it is the compile error `TC002` (in lax mode too): `b * "x"` (`No operator '*'
of 'Box' takes (string) - the candidates are operator*(int), operator*(Color)`), `b[true]`, an object whose class has no such operator (`p * 2` -
only `==`, `!=` and a `+` with a string work on any object) and an object on the right only (`2 * b`: the left operand decides). Through `any` the
values decide at run time, and an operator that none takes is the `ArgumentException` there.

## `ToString()`

`print`, `+` with a string and format strings use the method `string ToString()` of the class if it has one; otherwise an object prints as
`<object Name>`. A destroyed object is no text at all: printing it throws the `DestroyedException`.

**Every class has `ToString()`** and may override it: without one of its own (or of a base class) `obj.ToString()` gives `<object Name>`, the
text `print` shows. The same text is what an object becomes when it goes into a `string` declaration - a variable, a field, a parameter, a return
value, an element of `string a[]` (see [Types](02-types.md#string-holds-a-text)):

```fire
class Point {
    int x = 1
    string ToString() { return $"Point {x}" }
}
string s = new Point()      // "Point 1": ToString() runs here
print(s.Length)             // 7
```

`ToString()` runs right where the value goes in, in the VM and natively; an exception it throws goes on from there (the declaration keeps what it
held before).

## Attributes

An attribute is a name in square brackets on the line before a class, a method, a field or a property, with arguments after the name and no parentheses (as in C#, `[Name 1, "text", {1, 2},
new List<int>()]`; `{...}` is an array here, like `[...]`). A declaration may have several. Attributes do nothing by themselves; tools read them (reflection: `Type.Attributes`, `Member.Attributes`, see [Probes and reflection](16-probes-and-reflection.md)) - `forge test`
runs the methods with `[Test]` (Testing: forge test (`docs/tools/testing.md`)):

```fire
class CalcTests {
    [Test "Adds", "2 + 2 is 4"]
    undefined Adds() { print(2 + 2) }

    [Test]
    [Parameters 1..3, 10]
    undefined Commutes(int a, int b) { print(a + b == b + a) }
}
```

The arguments are ordinary expressions; they are evaluated when a tool uses them (the test runner: when the test runs).

The compiler reads `[Map OtherName]` before a field or a property: another name for [mappings](13-ownership.md#mapping-objects-mapt) (`map!T x`).

The editor reads one attribute itself: `[Colorize 0x6010C0]` before a field, property or method shows its name in that color - in the declaration and
wherever it is used as a member. The program does not change; a circuit drawn in spark marks its inputs and outputs so, in the colors of the schematic:

```fire
class Mixer {
    [Colorize 0xE03030]
    float Left = 0.0
    [Colorize "#3070E0"]
    float Right = 0.0
}
```

Fields and properties can have attributes too. `#import "json"` reads two of them (JSON (`docs/stdlib/json.md`)):

```fire
class Account {
    string owner
    [JsonName "pin_hash"]
    string pinHash
    [NonSerialized]
    int cachedBalance
    construct() { }
}
```

These attributes change what happens to a class:

- **`[Keep]`** (before a class, method, field or property): a native build keeps it even when the program never reaches it - for a class only made by its name
  (`Reflect.New("Plugin", [])`, `Type.Named("Plugin")`) or read from JSON. Before a class it keeps the class with all its members; before a member that member
  and its class. It is not inherited. A name given as a literal to reflection (`Reflect.New("Plugin", [])`) is kept the same way without it; the VM keeps everything
  anyway (see [Probes and reflection](16-probes-and-reflection.md#reflection-in-native-builds), the stripping levels).
- **`[NotSerializable]`** (before a class): `#import "json"` neither writes nor reads objects of the class or of a class derived from it (an `ArgumentException`).
- **`[InferDefined]`** (before a class, also one of a package): the compiler derives `defined` for its fields and parameters even in a program that
  uses reflection or JSON, and checks what these bring in (see [Types](02-types.md#defined-never-undefined)).
- **`[NoCopy]`** (before a class): `flat` and `copy` never duplicate an instance of the class or of a class derived from it (an `ArgumentException`, see
  [Ownership](13-ownership.md#copying-flat-and-copy)) - for classes that stand for a resource, like `NativeHandle`.

```fire
[Keep]
class Plugin {
    construct() { }
    string Hello() { return "hello" }
}

[NotSerializable]
class Session { int token }
```

An attribute whose name is a `flag enum` takes members of that enum as its arguments (`[Access Read, Write]`) and marks the declaration with
these flags; reflection checks them with `HasFlag` (see [Enums](10-enums-and-namespaces.md#flag-enums-as-attributes)):

```fire
flag enum Access { Read = 1, Write = 2 }

[Access Read]
class Report {
    [Access Read, Write]
    string title
}
```

## Frozen objects

`frozen Point { ... }` declares a class whose objects do not change after they are made: their fields are written only while they are constructed (the constructor, its
field initializers, a copy). Two frozen objects are equal (`==`) when they are of the same class and their fields are equal - so one can be the key of
a `Dictionary` or an element of a `HashSet` by its content:

```fire
frozen Point {
    int x
    int y
    construct(int x, int y) { this.x = x; this.y = y }
    int Sum() { return this.x + this.y }        // methods and properties only read
}
var a = new Point(1, 2)
var b = new Point(1, 2)
print(a == b)                                   // True - the same content
var names = new Dictionary<Point, string>()
names[a] = "start"
print(names[new Point(1, 2)])                   // start
any some = a
try { some.x = 5 } catch (AccessDeniedException e) { print("unchangeable") }
```

- A write to a field of a frozen object outside its construction is an error where the type is known (TC026, also in lax mode); through `any` it is the
  AccessDeniedException at run time.
- A frozen object holds only what does not change either: numbers, texts, chars, bools, enums, frozen objects, [frozen arrays](07-arrays-and-lists.md#frozen-arrays) (`public frozen float Xs[]`) and lambdas without
  captures. A field declared as an object of a class, a plain array or a list is TC027; what a field declared `any` holds is checked at the end of the construction (the ArgumentException).
- A frozen class derives only from a frozen class, an ordinary class not from one; interfaces are fine.
- A frozen object belongs to an owner like an object (SPEC 2): what a constructor stores keeps it only with `take` (`this.from = take from`), as for objects.
- `copy r` makes an equal frozen object (a copy is constructed too).

### A changed copy: `with`

`r with { .X = 1, .Y = 2 }` is a copy of the frozen object `r` with the named fields changed - the fields of the copy are written like in its construction,
`r` stays as it is. For an object of a class the same works with the word of the copy: `copy obj with { ... }` (a deep copy) or `flat obj with { ... }`
(a flat one, SPEC 2.4):

```fire
frozen Point {
    public int X
    public int Y
    construct(int x, int y) { this.X = x; this.Y = y }
}
class Settings {
    public string Name = "default"
    public int Size = 10
}
var p = new Point(1, 2)
var moved = p with { .X = 5 }
print(moved.X + " " + moved.Y + " " + p.X)        // 5 2 1
var s = new Settings()
var big = copy s with { .Name = "big", .Size = 40 }
print(big.Name + " " + big.Size + " " + s.Size)   // big 40 10
```

- The assignments run in their order with the rules of an ordinary assignment (a property's setter, the visibility, `take`); the constructor does not run.
- At the end a frozen object is checked like after its constructor: what its fields hold must not change.
- `x with { ... }` without `copy`/`flat` is for frozen objects only: on an object of an ordinary class it is TC028 (an error) where the type is known, else the
  ArgumentException.

## Static members and the top level

Top-level code (outside of classes) runs from the top when the program starts; it can declare variables and use all classes, wherever they stand in the
file. Methods that do not need an object are `static`. A `static` field is shared by all objects of the class.

## Exercises

1. Write a class `Rectangle` with `width` and `height`, a method `Area()` and a property `bool IsSquare`.
2. Derive `Square : Rectangle` with a constructor that takes only one side.
3. Give `Rectangle` an `operator==` and a `ToString()`, then compare two rectangles.
4. Write a class `Counter` with a `private int` and the methods `Increment()` and `Value()`; count how many counters exist with a `static` field.
5. Write a class with a destructor and observe when it runs: in a block, in a loop, in a method.
