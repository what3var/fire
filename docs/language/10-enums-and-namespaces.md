# Enums and namespaces

## Enums

An `enum` is a type of its own with named values:

```fire
enum Color { Red, Green, Blue }
enum Status {
    Active = 10,
    Inactive,       // 11 - one more than the one before
    Paused = 20,
    Done            // 21
}
print(Color.Green)      // Green
print(Status.Done)      // Done

var c = Color.Blue
if (c == Color.Blue) { print("blue") }
switch (c) {
    case Color.Red:
        print("red")
    case Color.Blue:
        print("is blue")
    case default:
        print("something else")
}
```

- Without a value the first member is `0` and every following one is one more than the one before. An explicit value is an integer literal.
- A member is written with the enum name: `Color.Red`. The members are separated by commas and may stand on several lines.
- An enum value is **not an `int`** (like in C#): `Color.Red is of Color` is `True`, `Color.Red is of int` is `False`, and `print` and string
  concatenation show the name (`"Farbe: " + c` gives `Farbe: Blue`). A value without a member shows its number.
- `Color` can be used as a type everywhere: `Color c = Color.Red`, parameters, fields, return values. Assigning an `int` to a `Color` or a `Color` to an `int` is an
  error (`TC001`, in lax mode too) - write `n!Color` or `c!int`.
- Converting: `n!Color` makes an enum value of a number, `c!int` the number of an enum value. Comparing with a number (`c == 5`) and calculating
  (`c + 1`, a plain `int`) still work with the number.
- `c.ToString()` gives the name as a string.
- `c++` and `c--` (and `++c`, `--c`) go to the member with the next higher or lower number, whatever the order in the declaration; behind the last there is an
  `OverflowException`. The value stays a `Color`. `c += 1` is the error `TC001`.

### Helpers

Every enum has the static helpers `Name`, `Parse`, `IsDefined` and `Values`:

```fire
enum Color { Red, Green = 5, Blue }
print(Color.Name(Color.Blue))       // Blue
print(Color.Name(42))               // 42
print(Color.Parse("Green"))         // Green (the member, not the number)
print(Color.IsDefined(Color.Red))   // True
print(Color.IsDefined(1))           // False
foreach (x in Color.Values()) { print(x) }   // Red Green Blue
try { Color.Parse("Pink") } catch (ArgumentException e) { print(e.Message) }
```

- `Name(v)` gives the name of a member (the number as text if no member has the value), `Parse(text)` the member with that name (an
  `ArgumentException` for an unknown one), `IsDefined(v)` whether a member has the value, `Values()` an array of all members in the order of the
  declaration.
- A member called `Name`, `Parse`, `IsDefined` or `Values` hides the helper of the same name.

### Declarations with an enum are checked

A parameter, a field, a property, a return value or a variable declared with an enum (`Color c`) takes a value of that enum or `undefined`.
Anything else is an `ArgumentException` at run time (`Parameter 'c' is of type Color, not Int.`) - also a value of another enum. A number goes in with a
cast, and the number of an enum value comes out with one:

```fire error TC001
Color c = Color.Green
c = 2!Color             // a number: with a cast
int n = c!int           // 2
any five = 5
c = five                // ArgumentException: Variable 'c' is of type Color, not Int.
```

Where the type checker knows the value is an enum, `int n = Color.Blue` is the error `TC001` (write `Color.Blue!int`). Where it does not know (`any v = Color.Blue; int n = v`) the enum value still goes into an `int` and becomes its number there, as with `c!int`: `print(n)` gives `2` and `n is of int` is `True`. The same holds for a parameter, a field, a return value and an element of
`int a[]`; a `float` takes the number as a float.

The same holds for `T` in generic code when the type argument is an enum (`List<Color>`), and for the elements of `Color cs[]`.

An enum is a type of its own for **overloading** too: `Show(int n)`, `Show(Color c)` and `Show(Shade s)` can stand side by side, an enum value runs the
overload of its enum and a number the `int` one ([Overloading by type](08-classes.md#overloading-by-type)).

### A property with the enum's name

A class may name a property (or field, parameter, local) after its enum type - `public StartupPosition StartupPosition`. Inside the class
`StartupPosition.Default` is still the value of the enum, and `StartupPosition` alone (or `StartupPosition == ...`) is the property: a name that is a
variable *of that very type* and the type leaves `E.I` to the type when `I` is a member of the type, as in C# ("Color Color", SPEC 4.1.1). The same
goes for a class: in `Color Color`, `Color.Red` (static) is the class's, `Color.value` the object's. A `var` local counts when its value shows the
type where it is declared (`var StartupPosition = StartupPosition.Default`, `var Color = new Color()`); with a value whose type is only known later
(`var Mode = on ? Mode.On : Mode.Off`) it is the variable.

### `switch` over an enum

A `switch` over an enum value without `case default` that does not name every member gets the warning `TC010` (also in strict mode - a forgotten
member is a hint, not an error):

```fire error TC010
Color c = Color.Blue
switch (c) {            // warning TC010: The switch over 'Color' has no case for Green ...
    case Color.Red:
        print("red")
    case Color.Blue:
        print("blue")
}
```

### Flag enums

A `flag enum` holds values that are combined bit by bit. Its members are usually powers of two:

```fire
flag enum Access { None = 0, Read = 1, Write = 2, Execute = 4 }
var a = Access.Read | Access.Write
print(a)                            // Read, Write
print(a.HasFlag(Access.Write))      // True
print(a.HasFlag(Access.Execute))    // False
print(a & Access.Read)              // Read
```

- `|`, `&`, `#` (exclusive or) and `~` of two values of the same flag enum give a value of that enum again; `print` shows the names of the flags it combines
  (`Read, Write`) or the number if a bit has no member.
- `value.HasFlag(flag)` is `True` when all bits of `flag` are set in `value`.
- A plain `enum` combined with `|` gives an `int`.

### Flag enums as attributes

A flag enum is also an [attribute](08-classes.md#attributes): `[Access Read]` or `[Access Read, Write]` before a class, a method, a field or a property
marks it with these flags. Several attributes of the same enum are combined. Reflection reads them:

```fire
#import "reflection"
flag enum Test { a = 1, b = 2, c = 4 }

[Test a]
[Test c]
class Sensor {
    [Test b]
    int value
}

var t = Type.Of(new Sensor())
print(t.HasFlag(Test.a))                // True
print(t.Flags(Test.a))                  // a, c
print(t.Find("value").HasFlag(Test.b))  // True
```

- `HasFlag(flag)` on a `Type` or a `Member` says whether the flag is set; `Flags(e)` gives all flags of that enum together (`e` is a member of the enum,
  `Flags(Test.a)`; with its name as a string, `Flags("Test")`, the result is the number) - `0` if there is no such attribute.
- A name that is not a member of the enum is a compile error.
- See [Probes and reflection](16-probes-and-reflection.md).

## Namespaces

A `namespace` groups classes, interfaces and enums under a name:

```fire
namespace Geo {
    enum Kind { Square, Circle }

    class Shape {
        public Kind Variant
        construct(Kind k) { this.Variant = k }
        public static string Describe() { return "shape" }
    }

    namespace Deep {
        class Inner { }
    }
}

var s = new Geo.Shape(Geo.Kind.Circle)
print(s.Variant)                       // Circle
print(Geo.Shape.Describe())
print(new Geo.Deep.Inner() is of Geo.Deep.Inner)
```

- From outside, a member is written with its full name: `Geo.Shape`, `Geo.Deep.Inner`. Inside the namespace the short name is enough - for types
  (`new Shape(...)`, `Shape s`) as well as for static members and enum values (`Shape.Describe()`, `Kind.Circle` in a class of `Geo`; in
  `Geo.Deep` also the names of `Geo`). A local variable or a member of the object always wins: `Kind.Circle` with a variable `Kind` in scope is a
  member of the variable, also when `Kind` is a global enum or class.
- A short type name means exactly what its full name means, whatever kind of type it is and wherever it is written: in a declaration (a variable, a
  field, a parameter, a return value, an array, a type argument, a lambda type), `new`, `is of`, a cast (`x!IShape`, `n!Kind`), `catch`, a `where`
  condition (`where T is of IShape`), `Type.Of<Shape>()`, an attribute and an overload. `Kind k` inside `Geo` is checked at run time like
  `Geo.Kind k` (see "Declarations with an enum are checked"), and `x is of IShape` there is `x is of Geo.IShape`.
- Namespaces can be nested, also written with a dot: `namespace Geo.Sub { ... }`. Code in `Geo.Sub` sees the types of `Geo` by their short names too.
- A name is looked up from the inside out (as in C#): local variables, the members of the object (a field `count` hides a global `count` inside the class), the namespace the code is written in
  and the namespaces around it, the global names, then the `#using` namespaces - for classes, interfaces and enums alike. A class of the own namespace hides a global class of the same name - `new TimeoutException(...)`
  inside `namespace Net` is `Net.TimeoutException`. `global.Name` is the hidden global class (`class Port : global.Device`, `global.Helper.Tag()`); a base class with the
  class's own name (`class Port : Port`) is always the other one.
- The same namespace can be opened several times, also in different files; the contents are merged.
- Several libraries of the standard library live in namespaces: `IO`, `Net`, `Http`, `Tls`, `Gpio`, `I2c`, `Spi`, `WiFi`, `Audio`, `Tracker` (see [Standard library](19-standard-library.md)).

## `#using`

`#using Name` at the top of a file lets you write the **type names** of a namespace without the prefix:

```fire
#using Geo
namespace Geo {
    class Shape { public static string Describe() { return "shape" } }
}
Shape s = new Shape()               // Geo.Shape
print(s is of Shape)
print(Geo.Shape.Describe())         // shape - static members and enum values keep the full name
```

- `#using` applies to type names of every kind (classes, interfaces, enums): declarations, `new`, `is of`, casts, `catch`, `where` conditions, base classes.
- Static members and enum values are still written with the full name (`Geo.Shape.Describe()`, `Geo.Kind.Circle`) - except inside the namespace itself.
- If two `#using` namespaces contain the same name, the short name is ambiguous (`E4062`); write the full name.
- `#using` applies to the file in which it stands.
- `#import` of a library of a project or of a package makes its names available like a `#using` - in expressions too (`Parser.Name()`); what a library declares
  outside of every namespace is in a namespace with its import name (`LibA.Parser`, see Projects (`docs/tools/projects.md`), "Names of libraries"). The
  standard packages keep their global names (`DateTime`, `Framebuffer`).

## Exercises

1. Write an `enum Weekday` and a method that returns `True` for Saturday and Sunday.
2. Give the members of an `enum HttpStatus` the values `200`, `404` and `500` and print a text for each with `switch`.
3. Put two classes `Vector` and `Matrix` into a `namespace Math2D` and use them from top-level code - once with full names, once with `#using`.
4. Write a `flag enum Permission` with `Read`, `Write` and `Delete` and a method that prints for a combined value whether it may delete.
5. Mark two classes with a flag-enum attribute and print with reflection which of them has a certain flag.
