# Arrays and lists

## Arrays

An array holds a fixed number of values. It is created with a literal, with `new Type[size]` or by a declaration with a size:

```fire
var a = [1, 2, 3]           // a literal
var b = new int[3]          // three elements, all undefined
int fixed[4]                // a declared array of four elements
print(a.length)             // 3 (a.Length and a.Count are the same)
print(a[0])                 // 1
a[1] = 20
print(a[1])                 // 20
print(b[2])                 // undefined
```

- Indexes start at `0`. An index outside `0 .. length - 1` throws an `IndexOutOfBoundsException`.
- An index and a size (`new int[n]`, `new byte[n]`) are ints (a `word` counts by its bits). Any other type is an error when the program is compiled
  (`a["x"]`, `new int[2.5]`: `TC033`); a value of another kind that comes through `any` is a catchable `ArgumentException` at run time
  (`An index must be an int, not String.`, `An array size must be an int, not Float.`, `A byte buffer size must be an int, not String.`), in the VM
  and natively. A negative size is the `ArgumentException` `Invalid array size -1.`.
- New elements are `undefined` until something is assigned - also in an `int` array.
- The size never changes; for a collection that grows, use `List<T>` (below).
- An array is an `IReadOnlyList<T>` of its element type (`Count`, `[i]`, `foreach`), as a `List<T>` is: a method that only reads takes
  `IReadOnlyList<int> values` and gets an `int[]` or a `List<int>` (a buffer is an `IReadOnlyList<byte>`, a string an `IReadOnlyList<char>`).
- **The brackets stand after the name**: `int values[]`, `string names[10]`. Brackets after the type are a bit width (`int[8] small`, see
  [Types](02-types.md#bit-widths)).
- An array literal may hold different types (`[1, "two", 3.0]`); a typed declaration (`int values[]`, `Dog pets[]`, `string names[]`) makes a
  **typed array** (below).
- A unit at the declaration (`float:km/h speeds[]`, `int sizes[3] : mm`) converts every element stored into the array (see
  [Units in declarations](05-units.md#units-in-declarations)).
- A literal without such a declaration whose elements have **different units of one dimension** takes the finest one: `var a = [1m, 50cm]` is
  `[100cm, 50cm]`, an array of `int:cm` ([Units](05-units.md#calculating-with-units)).

```fire
try {
    var a = [1, 2, 3]
    print(a[5])
} catch (IndexOutOfBoundsException e) {
    print("caught: " + e.Message)
}
```

## Several dimensions

An array of arrays: `new int[2][3]`, a literal `[[1, 2], [3]]` or a declaration `int grid[][]`. The inner arrays may have different lengths.

```fire
var grid = new int[2][3]
grid[1][2] = 7
print(grid[1][2])           // 7
print(grid.length)          // 2
print(grid[0].length)       // 3
var rows = [[1, 2], [3]]
print(rows[1][0])           // 3
```

## Typed arrays

An array stored in a variable or a field declared with the element type `int`, `int[8|16|32|64]`, `float`, `float[8|16|32|64]`, `bool`, `char` or
`byte` becomes a **typed array**: the array itself knows its element type, so every write keeps it - through any reference, also `ref a[i]` and `a[i]++`:

```fire error TC001
int[8] small[4]                 // four 8-bit ints, made right here
small[0] = 300$int[8]           // `small[0] = 300` is TC001: 300 never fits an int[8]
print(small[0])                 // 44 - cut to 8 bits like an int[8] variable
var alias = small               // the same array
alias[1] = 100
alias[1]$ += 29                 // cut - `alias[1] += 29` is an OverflowException
print(small[1])                 // -127
byte raw[2]
raw[0] = 263$byte
print(raw[0])                   // 7 (0 .. 255)
float[32] f[] = [1, 2.5]
print(f[0])                     // 1 - the int became a float
float:cm sizes[] = [1cm, 2m]
print(sizes[1])                 // 200cm - every element is converted to the unit
try {
    any v = "x"
    small[3] = v
} catch (ArgumentException e) {
    print(e.Message)            // An element of an array of int[8] must be an int (or undefined), not String.
}
```

- `undefined` fits every element type (it is what a new array holds). Any other value is an `ArgumentException`, a number with another unit a
  `UnitMismatchException`; the type checker reports both already where it can see them (`TC001`, `TC006`).
- An assignment yields the stored value: `print(a[0] = n$int[8])` prints `44` for `n` = 300 (`a[0] = 300` itself is `TC001`: it does not fit).
- The array becomes typed where it is stored: the declaration's initializer, a declaration with a size (`int a[10]`), a later assignment to the
  variable or field. Its elements are converted then. An array typed already for another element type is an `ArgumentException`, and so is a value
  that is no array at all (`int a[] = 5`): a typed array declaration holds an array or `undefined`, like `int x` holds an int. This holds for every way
  a field is set - an assignment, `Reflect.Set`, `Json.Deserialize` (which reads the array typed).
- A parameter `int a[]` types what it receives like a variable (in place: the caller's array becomes typed; an element that does not fit is the
  exception). Copies (`copy`, `flat`, [`taking`](15-threads-and-actors.md)) of a typed array are typed.
- `int m[3][4]` types the inner arrays. `var`, `any` and pointers declare no element type: such an array takes any value. Classes, interfaces,
  frozen objects, strings, enums and lambdas type it too (below).
- **A declaration with a size makes the array** - a local or global where it is declared, a field together with its object
  (`class Box { int data[3] }`: `new Box().data.length` is 3). Without a size (`int arr[]`) the variable or field stays `undefined` until an array is assigned.
- Natively a typed array is **packed**: one C number per element (`int8_t` for `int[8]`, `float` for `float[32]`, one byte for `bool`) instead of a
  16-byte value - `int[8] a[100000]` needs 100 KB instead of 1.6 MB. Its elements are read and written in place, about as fast as a buffer's.
- In the VM a `bool` array is packed too: one byte per element (`false`, `true` or `undefined`) instead of a 24-byte value - `bool seen[20000000]`
  needs 20 MB. Arrays of the other element types hold one value per element there. A new array (`new int[n]`) takes its memory with its first use.

**`defined` arrays.** `defined int a[]` (any value type: `int`, `int[N]`, `float`, `float[N]`, `bool`, `char`) holds elements that are never `undefined`:

```fire error TC001
defined float speeds[] = new float[3]
print(speeds[0])                // 0 - a new defined array starts at 0 (false, '\0')
speeds[1] = 2.5
int raw[] = [1, undefined, 3]
defined int sure[] = copy raw   // a copy that becomes the defined array: its undefined element becomes 0 (without `copy`: TC057)
print(raw[1])                   // undefined - raw stays as it is
defined int first = raw[0] ?? 0 // an element of a plain array may be undefined: without `??` it is TC022
any nothing = undefined
try { sure[0] = nothing } catch (ArgumentException e) { print(e.Message) }   // An element of a defined array of int cannot be undefined.
```

- Reading an element gives a `defined` value (the type checker knows it; storing `undefined` where it can see it is `TC022`). Natively an element of a
  defined array is read with one load into a C number - use it for the numbers of a hot loop.
- An element of a plain array may be `undefined`: where a defined value is needed (`defined int d = raw[0]`, a `defined` parameter, also through
  `var n = raw[0]` or a `foreach`) the type checker says so (`TC022`, an error with `#strict`), and the run time throws when it is. Declare the
  array `defined` where all its elements are set, give a value for the gap (`raw[0] ?? 0`), or put the element into a variable and check that (`if (n != undefined)`).
- The elements of a list and of a dictionary follow the same rule: `defined int d = list[0]`, `dict["a"]`, the variable of a `foreach` over a list and
  `pair.Value` are `TC022` for a number, a `bool`, a `char` or an enum - a `List<int>` can hold `undefined`. Write `list[0] ?? 0`, or check it in a variable.
- The array stays defined through every reference: an `int b[] = sure` may not store `undefined` either. The variable or field itself may still be
  `undefined` (no array yet). `byte`/`word` declarations are buffers - never undefined anyway.

<a id="frozen-arrays"></a>**Frozen arrays.** `frozen int a[]` is an array whose elements never change after it is made, and that is compared by its content:

```fire error TC026
frozen int primes[] = [2, 3, 5]
primes[0] = 9                            // TC026: its elements never change
int raw[] = [4, 5]
raw[0] = 2
frozen int fixed[] = copy!frozen int[] raw   // from an array or a List: a copy
int back[] = copy!int[] primes           // and back: a copy that can be written
back[0] = 1
frozen int same[] = [2, 3, 5]
print(primes == same)                    // True - so it can be the key of a Dictionary
print(primes[0])                         // 2
```

- Its elements are what does not change either: numbers, texts, chars, bools, enums, [frozen objects](08-classes.md#frozen-objects), lambdas without captures and frozen arrays (in `frozen int grid[][]` the rows are frozen too). `frozen Dog ds[]` of an ordinary class, a `byte` or a `word` array is TC027.
- An `int[]` does not go where a `frozen int[]` is declared, nor the other way: write the copy. A method that only reads takes an `IReadOnlyList<int>` or an `IEnumerable<int>` and gets both.
- A `frozen Circle[]` goes where a `frozen Shape[]` is declared when `Circle` is a frozen class derived from `Shape`: nobody can store a wrong element.
- It is a type like every other: a field (also of a frozen class), a parameter, a result (`frozen int[] Load()`), a [type argument](09-interfaces-and-generics.md) (`List<frozen int[]>`), a parameter of a lambda type (`int lambda<frozen int[]>`), a test (`x is of frozen int[]`) and a cast. Through `any` a store is the AccessDeniedException.
- `frozen` is about the array, `readonly` about the variable: `readonly frozen int a[] = [1, 2]` is a full constant. It has no fixed length: `frozen int a[5]` is an error.

**Arrays of classes, strings, enums and lambdas.** `Dog pets[]`, `IShape shapes[]`, `string names[]`, `Color cs[]` (a variable, a field, a parameter, a
global) type the array the same way: an element takes a value of that type - an object of the class or of a class derived from it, of a class that
implements the interface, a string, a value of the enum - or `undefined`; anything else is an `ArgumentException`, through any reference. An array
**keeps its element type** for life, and arrays are **invariant**: an array of a derived class does not go where one of its base class (or of an
interface it implements) is declared - that view would let a `Cat` into the array of `Dog`. A method that only reads takes an
`IReadOnlyList<Animal>` or an `IEnumerable<Animal>`, which take a `Dog[]`:

```fire error TC001
enum Color { Red, Green }
class Animal { }
class Dog : Animal { }
class Cat : Animal { }
Dog dogs[] = new Dog[2]
dogs[0] = new Dog()
any other = new Cat()
try { dogs[1] = other } catch (ArgumentException e) { print(e.Message) }   // An element of an array of Dog must be of type Dog (or undefined), not Cat.
// Animal all[] = dogs             // error TC001: an array of 'Dog' is no array of 'Animal' - arrays are invariant
IReadOnlyList<Animal> all = dogs    // fine: a reader of animals
print(all.Count)                    // 2
defined Color colors[] = new Color[2]
print(colors[1])                    // Red - a defined enum array starts at the first value
int lambda<int, int> ops[] = [(int a, int b) => a + b, (int a, int b) => a * b]
print(ops[1](6, 7))                 // 42
```

- **`any xs[]` is an array without an element type**, and that is a type of its own: an `int[]` does not go where `any a[]` is declared, nor an
  `any[]` where `int a[]` is (`TC001`/`TC002`, through `any` an `ArgumentException`) - as a `List<int>` is no `List<any>`. A literal is made
  for its target (`any xs[] = [1, "a"]`), `copy!any[] ints` makes an untyped copy, `xs!int[]` types an untyped array. A method that takes
  arrays of every element type declares `any a`, `class a` or an `IEnumerable<T>`.
- **A literal for an array of `string` holds strings**: `string s[] = [1, 2]` is the error `TC001` - `copy!string[] [1, 2]` converts the
  elements to their text (`["1", "2"]`). A single element stored later is converted as every value stored where `string` is declared.
- Neither direction (a `Dog` array where `Animal a[]` is declared, an `Animal` array where `Dog d[]` is) nor an array of an unrelated class goes in
  (`An array of Dog cannot be stored where an array of Cat is declared.`) - by the type checker where it knows both types (`TC001`), at run time in
  any case. To change the element type, copy: `copy!Animal[] dogs` ([typed copies](13-ownership.md#typed-copies-copyt-flatt-copyt)).
- `new Dog[n]` (a class, an interface, `string`, an enum) **is** an array of Dog from the start, also where no declaration says so:
  `any d = new Dog[2]`, `var x = new Dog[2]`, an argument. `Cat c[] = d` and `Animal a[] = d` are the `ArgumentException` above. A literal (`[a, b]`) has no element type of its own: it takes it from the declaration that
  stores it (`int[8] small[] = [300, 2]`, `float:m lens[] = [1m, 2m]`). An array that has an element type - `new int[n]`, or the array of a declared variable - **keeps it for life**: a declaration never
  retypes it (`int` stays `int` and `int[8]` stays `int[8]`). `new int[n]` is an array of int from the start, wherever it goes (`any a = new int[3]`, an argument, a return value): `a[0] = "x"` is the
  `ArgumentException` of an element of the wrong type, the variable `any` may hold another array later. It goes where `int a[]` is declared and nowhere else - not into `int[8] b[]`, `int:cm c[]`,
  `float f[]`, a class or a text: `int[8] small[] = new int[4]` is the error `E4088` (the checker knows both types), through `any` the `ArgumentException` (`An array of int cannot be stored where an
  array of int[8] is declared.`; `any d = new int[2]; Cat c[] = d`: `... where an array of Cat is declared.`). Make an array of a width, a unit or floats with the declaration and its size:
  `int[8] small[4]`, `float:m lens[3]`, `float f[n]`.
- A method that returns an array (`Cat[] Find()`, `int[] Sizes()`) checks what it returns like a variable of that type: an array of another
  class or a value that is no array is the same `ArgumentException`.
- `defined` works for them too: `defined string s[] = new string[n]` starts with `""`, a `defined` enum array with the first value; `defined Dog d[]` has
  no zero, so it only takes an array whose elements are all given (`new Dog[2]` there is an `ArgumentException`).
- `any lambda<int, int> fs[]` holds lambdas with two parameters (or `undefined`); the types of the signature are hints for the type checker.
- Generic code does the same by its type argument: `T items[]` and `new T[n]` in a `Bag<Dog>` are an array of Dog - so `List<Dog>`,
  `Dictionary<string, Dog>` and `List<Color>` check their elements.

## Long arrays in a program with a narrow int

An array may be as long as the memory allows (the limit is 281474976710655 elements; on a system with 32 bits 2147483647). A length is an `int`, so with [`#intwidth 32`](02-types.md#the-width-of-the-whole-program)
an array, a buffer and a string have at most 2147483647 elements, and with [`#intwidth 16`](02-types.md#the-width-of-the-whole-program) at most
32767 - too few for a screen (320 x 200 are 64000 bytes) or a second of sound. `#arraywidth 32` makes the length an `int[32]` there:

```fire
#intwidth 16
#arraywidth 32
var screen = new byte[320!int[32] * 200]
print(screen.length)                     // 64000
for (int[32] i = 0; i < screen.length; i++) { screen[i] = 7 }
int[32] sum = 0
foreach (b in screen) { sum += b }       // foreach needs nothing
print(sum)                               // 448000
int lines = (screen.length / 320)!int    // a length into a plain int: a cast
print(lines)                             // 200
```

- Without the directive the compiler refuses the array (`TC071`: *An array of 64000 elements is longer than this program allows (32767: int has 16 bits) - write '#arraywidth 32'*). A size that only
  the running program knows throws an `OutOfMemoryException`. Nothing is cut.
- `length`, `Length` and `Count` of an array, a buffer and a string are an `int[32]` then: `var n = a.length` takes the width, `int n = a.length` asks for a cast. An index takes every width.
- `for (int i = 0; i < a.length; i++)` works for an array up to 32767 elements and throws an `OverflowException` behind them; the compiler warns (`TC072`). Take `int[32] i`.
- A `List`, a `Dictionary`, a `HashSet` and a `StringBuilder` still hold at most 32767 elements.
- The setting is one of the program: `--array-width` on the command line, `arrayWidth` in the project, the directive, `"arrayWidth"` of a target in `fire.native.json` - the first one counts.
  `64` makes lengths an `int[64]` (also with `#intwidth 32`), so an array can be longer than 2147483647 elements. With an `int` of 64 bits the setting changes nothing.

## Arrays as parameters and return values

A parameter is declared with brackets after its name; a return type has empty brackets after the type:

```fire
class Stats {
    public static int Sum(int values[]) {
        int total = 0
        foreach (v in values) { total += v }
        return total
    }
    public static int[] Squares(int n) {
        var result = new int[n]
        for (int i = 0; i < n; i++) { result[i] = i * i }
        return result
    }
}
print(Stats.Sum([1, 2, 3]))     // 6
print(Stats.Squares(4)[3])      // 9
```

Arrays are **references**: a method that changes an element of its parameter changes the caller's array. A returned array goes to the caller
(see [Ownership](13-ownership.md)).

## Copying

`flat a` makes a new array with the same elements, `copy a` also copies the elements (objects and inner arrays) - see
[Ownership](13-ownership.md#copying-flat-and-copy). A copy of another element type is a typed copy: `copy!float[] a` converts every element
(checked), `copy$byte[] a` cuts them - an array never converts its elements by itself
([typed copies](13-ownership.md#typed-copies-copyt-flatt-copyt)).

```fire
var a = [1, 2, 3]
var b = a           // the same array
var c = flat a      // a new array
b[0] = 99
print(a[0])         // 99
print(c[0])         // 1
```

## Lists: `List<T>`

`List<T>` from the standard library grows when you add elements:

| Member | Meaning |
|---|---|
| `new List<T>()`, `new List<T>([1, 2])`, `new List<T>(Owns.Values)` | an empty list, a list with the elements of an array, a list that owns its elements (below) |
| `Count` | the number of elements (a read-only property) |
| `Add(value)` | appends at the end |
| `list[i]`, `list[i] = value` | reads/writes an element |
| `Insert(index, value)` | inserts; the elements behind move up |
| `RemoveAt(index)` | removes the element at `index` |
| `TakeAt(index)` | removes the element at `index` and gives it to the caller (with its ownership, if the list owned it) |
| `Remove(value)` | removes the first equal element; `False` if there is none |
| `IndexOf(value)` | position of the first equal element, `-1` if there is none |
| `Contains(value)` | `true` if an equal element is in the list (`IndexOf(value) >= 0`) |
| `Clear()` | removes everything |
| `Sort()` | sorts the elements by `<` (numbers, texts, a class with `operator<`); stable - equal elements keep their order |
| `Sort((a, b) => ...)` | sorts by a comparison: below 0 - `a` first, 0 - equal (they keep their order), above 0 - `b` first |

```fire
var list = new List<int>()
list.Add(5)
list.Add(7)
list.Insert(0, 1)
print(list.Count)           // 3
print(list[0])              // 1
list.RemoveAt(0)
print(list.IndexOf(7))      // 1
foreach (x in list) { print(x) }
var ages = new List<int>([30, 20, 40])
ages.Sort()                              // 20 30 40
ages.Sort((a, b) => b - a)               // 40 30 20

var names = new List<string>(["Ada", "Linus"])
names.Add("Grace")
print(names[2])
```

A list owns the objects that are handed over to `Add`: one made in the argument (`list.Add(new Item())`) or given with `take` (`list.Add(take item)`).
An object that `Add` only gets a reference to (`list.Add(item)`) keeps its owner and dies with it (see [Ownership](13-ownership.md)). `List<int>` and `List<string>` are
checked by the type checker: `list.Add("x")` on a `List<int>` is reported. The type argument is always written (`new List()` is the error `TC045`); a `new List<any>()` takes everything,
and it does not go where a `List<int>` is declared ([a `List<any>` is no `List<int>`](09-interfaces-and-generics.md#a-listany-is-no-listint)). A `List<int>`,
`List<float>`, `List<bool>` or `List<char>` keeps its elements in a typed array (like `int a[]`: raw numbers, natively 8 bytes or less each) - inside a
generic class `new T[n]` makes such an array for the type argument it runs with. `foreach` over a list or an array counts an
index and reads the array directly, without a call per element: it is as fast as a `for` loop. It goes over the elements the list had when the loop began, also when the
list grows meanwhile. A class derived from `List` that overrides `operator[]` (`public override int operator[](int i) { ... }`) is read through its override by `foreach` as
well. A collection of your own gets the same loop with [`[RawList]`](09-interfaces-and-generics.md#rawlist), and lets the runtime append like `List.Add` with
[`[RawAdd]`](09-interfaces-and-generics.md#rawadd).

An element that is destroyed after it went in (its owner ended, `delete`) stays in the list: the list may hold it, but using it is a
`DestroyedException` (see [Ownership](13-ownership.md#destroyed-objects-in-containers)). `Count`, `list[i]`, `RemoveAt`, `Insert` and `foreach` give
and move it as it is; `Sort` throws the `DestroyedException` when a comparison gets it (`<` of its class, or the comparison you pass - its
parameters are of the element type) and then leaves the list in the order it had. `x is alive` tells a living element from a dead one without
throwing:

```fire
class Item { string n; construct(string n) { this.n = n } }
var items = new List<Item>()
var a = new Item("a")
var b = new Item("b")
items.Add(a)
items.Add(b)
delete a
for (int i = items.Count - 1; i >= 0; i--) { if (!(items[i] is alive)) { items.RemoveAt(i) } }
print(items.Count)                  // 1
```

## Dictionaries and sets: `Dictionary<K, V>`, `HashSet<T>`

`Dictionary<K, V>` maps keys to values, `HashSet<T>` holds each value once. Both keep the order in which the keys came in (`foreach`, `Keys`, `Values`).
Like a list, they keep keys and values of `int`, `float`, `bool` or `char` in typed arrays (`Dictionary<int, float>`: raw numbers); their table itself
(hashes, chains) is typed too.

| `Dictionary<K, V>` | Meaning |
|---|---|
| `new Dictionary<K, V>()`, `new Dictionary<K, V>(Owns.Values)` | an empty dictionary; one that owns its values (below) |
| `dict[key] = value` | adds the key or replaces its value |
| `dict[key]` | the value; an `ArgumentException` if the key is not there |
| `Add(key, value)` | adds a new key; an `ArgumentException` if it is there already |
| `Get(key)`, `Get(key, fallback)` | the value, or `undefined` / `fallback` |
| `TryGet(key, value)` | `True` and the value in the variable `value` (a `ref` parameter), or `False` |
| `ContainsKey(key)`, `ContainsValue(value)` | whether it is there |
| `Remove(key)` | removes key and value; `False` if the key is not there |
| `Take(key)` | removes the key and gives its value to the caller |
| `Keys`, `Values` | new lists of the keys / values |
| `Count`, `Clear()` | the number of entries; removes everything |
| `foreach (pair in dict)` | `KeyValuePair`s with `Key` and `Value` |

```fire
var ages = new Dictionary<string, int>()
ages["Ada"] = 36
ages["Linus"] = 28
ages.Add("Grace", 85)
print(ages["Ada"])                  // 36
print(ages.Get("Bob", -1))          // -1
int age = 0
if (ages.TryGet("Linus", age)) { print(age) }   // 28
foreach (pair in ages) { print(pair.Key + ": " + pair.Value) }

var seen = new HashSet<string>()
print(seen.Add("x"))                // True
print(seen.Add("x"))                // False - already there
print(seen.Contains("x"))           // True
```

`HashSet<T>` has `Add` (`False` if an equal value is there), `Contains`, `Remove`, `Take`, `Clear`, `Count` and `foreach`.

**Equal keys** are those that `==` finds equal: strings by their text, numbers by their value (`1` and `1.0`, also `1km` and `1000m`), chars, bools,
enum values; objects only themselves. A class whose objects should be equal by their content implements `IEquatable` - `bool Equals(any other)` and
`int GetHashCode()`, where equal objects give the same hash:

```fire
class Point : IEquatable {
    int x
    int y
    construct(int x, int y) { this.x = x; this.y = y }
    public bool Equals(any other) { return other is of Point && other.x == this.x && other.y == this.y }
    public int GetHashCode() { return this.x * 31 + this.y }
}
var names = new Dictionary<Point, string>()
names[new Point(1, 2)] = "home"
print(names[new Point(1, 2)])       // home
```

A key, a value or an element that is destroyed after it went in stays in the table, and the lookups pass over it without throwing. Such a dead
key has no class any more - neither `Equals` nor `GetHashCode` can be called -, so it is **matched by its reference, not by `Equals`**: an equal
living key does not find its entry (`names[new Point(1, 2)]` is then the `ArgumentException` of a missing key, `ContainsKey` is `False`), adding
an equal key makes a new entry beside it. The dead key itself is found where the parameter takes it - in a `Dictionary<any, V>` or a
`HashSet<any>` (`names.Remove(deadKey)`); a parameter of a class (`Dictionary<Point, string>.Remove(deadKey)`) is the `DestroyedException`.
`Keys`, `Values` and `foreach` give it as it is, and `x is alive` sorts it out.

## Containers and ownership: `Owns`

A list, a dictionary and a set are an owner like any object (see [Ownership](13-ownership.md)). The flag enum `Owns` in the constructor says what they
own of what comes in:

| `Owns` | The container owns |
|---|---|
| `Owns.Explicit` (default) | only what is handed over to it: an object made in the call (`dict.Add("a", new Node())`) or given with `take` (`dict.Add("a", take node)`) |
| `Owns.Values` | every value (of a list or set: every element), whoever owned it before |
| `Owns.Keys` | every key of a dictionary |
| `Owns.All` | keys and values |

What the container owns is **destroyed when it falls out**: `Remove`, overwriting (`dict[k] = other`, `list[i] = other`), `RemoveAt`, `Clear`.
That holds for everything that was handed over to it - with `Owns.Explicit` too: an object made in the call, one given with `take`, one moved in
with `node.TakeTo(dict)`. An object that belongs to someone else (a plain reference in an `Owns.Explicit` container) only leaves the container.
`Take` / `TakeAt` take a value out instead and give it to the caller, who owns it then:

```fire
class Node {
    public string Name
    construct(string n) { this.Name = n }
    destruct() { print("~" + this.Name) }
}
var nodes = new Dictionary<string, Node>(Owns.Values)
nodes["a"] = new Node("a")
nodes["a"] = new Node("b")          // ~a - the old value is destroyed
var kept = nodes.Take("a")          // out of the dictionary, it belongs to `kept`'s scope now
nodes["c"] = new Node("c")
nodes.Clear()                       // ~c
print(kept.Name)                       // b
```

With `Owns.Explicit` the same holds for what was handed over (`dict["a"] = new Node("a")`, `node.TakeTo(dict)`); a value that is only referenced
(`dict["k"] = keep`) stays with its owner. To keep an object that the container owns, take it out with `Take` / `TakeAt` instead of `Remove`.

## Queries: `#import "linq"`

With `#import "linq"`, arrays, lists and every `IEnumerable` get queries in the style of C# LINQ. `Linq.From(x)` starts a query; arrays have the
methods directly.

```fire
#import "linq"
var nums = [5, 3, 8, 1, 9, 2]
var big = Linq.From(nums).Where(n => n > 3).OrderBy(n => n).ToArray()
foreach (n in big) { print(n) }                 // 5 8 9
print(Linq.From(nums).Sum())                    // 28
print(Linq.From(nums).Count(n => n % 2 == 0))   // 2
print(Linq.Range(1, 5).Select(n => n * n).Aggregate(0, (acc, n) => acc + n))   // 55
print(nums.Where((int n) => n < 3).Count())     // 2
```

The methods an array has directly know its element type (linq declares them as `class extends IEnumerable<T>`, see
[Extensions](11-extensions.md#extending-interfaces); a `List`, a `Dictionary`, a string and a class of yours have them the same way): on an `int[]` they take a `lambda<int>` and give a `Query<int>`, on a `Dog[]` a `lambda<Dog>`; a
buffer has them too (`bytes.Where((byte b) => b > 0)`), and on an array of arrays the element is the inner array (`int grid[][]`:
`grid.Where((int row[]) => row.length > 1)`, `int first[] = grid.First()`). An array without an element type (`any a[]`) passes `any`: its
lambda takes `(any x)` or leaves the type away.

The lambda of `Where`, `TakeWhile` and `SkipWhile` is a condition: a result that is no `bool` is an `ArgumentException`, as in an `if`.

Every method of the table that a query has is there directly on an array and on a list as well - also `Select`, `SelectMany`, `Concat`,
`Zip`, `Join`, `ToList`, `ToArray` and `ForEach` (`nums.Select(n => n * 2).Join(",")`, `names.Join(", ")`); `Linq.From(x)` is needed only for
another `IEnumerable`.

| Kind | Methods |
|---|---|
| start | `Linq.From(x)`, `Linq.Range(start, count)`, `Linq.Repeat(value, count)` |
| filter | `Where`, `Take`, `Skip`, `TakeWhile`, `SkipWhile`, `Distinct` |
| transform | `Select`, `SelectMany`, `Zip`, `Concat`, `Join` |
| order | `OrderBy`, `OrderByDescending`, `Order`, `OrderDescending`, then `ThenBy`, `ThenByDescending`; `Reverse` |
| result | `ToArray`, `ToList`, `First`, `FirstOrDefault`, `Last`, `ElementAt`, `ForEach` |
| test | `Any`, `All`, `Contains`, `Count` |
| calculate | `Sum`, `Min`, `Max`, `Average`, `Aggregate` |

`Sum()` and `Average()` without a lambda are for numbers, whatever their width and unit: `["a", "b"].Sum()` is a compile error (`E4013`). Of a
`List<any>` or a `Query<any>` they ask for the type of the elements (`TC002`, at run time an `ArgumentException`): `rows.Sum(x => x!float)`.

### Ordering

Ordering works as in C#. `OrderBy(key)` and `OrderByDescending(key)` sort by what the lambda gives for an element, `Order()` and
`OrderDescending()` by the element itself. They never change the array or list they are called on (there is no sorting `Sort` for arrays in
linq): the result is an `OrderedQuery<T>` - a `Query<T>` with every method of the table, which is also an `IOrderedEnumerable<T>`. Only this
ordered type has `ThenBy(key)` and `ThenByDescending(key)`: one more key, which decides where all keys before it are equal. Any number of them
can follow, each with its own direction. The sort is stable: elements that are equal in every key stay in the order of the source.

```fire
#import "linq"
class Pet { public string name; public int price; public int age; construct(string n, int p, int a) { this.name = n; this.price = p; this.age = a } }
var pets = new List<Pet>()
pets.Add(new Pet("a", 20, 3)); pets.Add(new Pet("b", 10, 5)); pets.Add(new Pet("c", 20, 1)); pets.Add(new Pet("d", 10, 5))
var byPrice = pets.OrderBy(p => p.price).ThenByDescending(p => p.age)     // nothing is sorted yet
pets.Add(new Pet("e", 5, 9))
print(byPrice.Select(p => p.name).Join(""))     // ebdac - "e" is there; b and d are equal in both keys and keep their order
int nums[] = [5, 3, 8, 1]
print(nums.Order().Join(","))                   // 1,3,5,8
print(nums.OrderDescending().Take(2).Join(",")) // 8,5
print(nums[0])                                  // 5 - the array keeps its order
```

The sort is **deferred**, like `Where` and `Select`: `OrderBy` and `ThenBy` only note the keys. The elements are read and sorted when the result is
enumerated (`foreach`, `ToList`, `First`, ...), and every enumeration reads the source again - so the result shows what the source holds then,
and a result that is used several times is sorted several times (keep `ToList()` or `ToArray()` of it to sort once). Every key lambda runs once
per element and enumeration. `ThenBy` gives a new ordered query; the one it was called on stays as it was.

**A query owns what was handed to it as a temporary**, at every link of a chain - this holds for every lazy method (`Where`, `Select`, `Take`,
`Concat`, ...), not only for ordering. A collection that is made in the statement (`[3, 1, 2].Order()`, `Make().Where(p)`,
`Linq.From(new Bag())`), the query a method was called on (`Make().Where(p).OrderBy(k).ThenBy(k2)`: three queries, each keeps the one before
it) and a fresh second sequence (`a.Take(2).Concat(Make())`, `Zip`) live as long as the resulting query and are destroyed with it:

```fire
#import "linq"
var s = [3, 1, 2].Order()               // the array belongs to the query
var top = [4, 5, 6, 7].Where(n => n > 4).Take(2)
print(s.Join(",") + " " + top.Join(","))    // 1,2,3 5,6
int own[] = [9, 8]
var q = own.Order()                     // `own` belongs to its variable: the query only reads it
delete q
print(own[0])                           // 9
```

What belongs to somebody else - a variable, a field - is never taken: it must still be alive when the query is enumerated, as with every
reference ([Ownership](13-ownership.md)). The same holds for a query: `var a = list.OrderBy(k)`, `var b = a.ThenBy(k2)` leaves `a` with its
variable, and `b` reads it. A function can return a query over its own local or over a fresh collection (`return mine.Where(p)`): what the
query reads goes to the caller with it.

A variable of the interface type `IOrderedEnumerable<T>` reaches what the interface declares (`ThenBy`, `ThenByDescending`, `foreach`); for
the other methods declare it `OrderedQuery<T>` or `Query<T>`, or start again with `Linq.From(x)`.

## Byte buffers

`new byte[n]` is a compact buffer of bytes for binary data (files, network, devices). An element is an `int` from 0 to 255: a value the
compiler cannot prove to fit needs a cast - `n!byte` checks it, `n$byte` cuts it to its lowest 8 bits (`bytes[1] = 256` is the error `TC001`).

```fire
var bytes = new byte[3]
bytes[0] = 255
bytes[1] = 256$byte
print(bytes[0])             // 255
print(bytes[1])             // 0
print(bytes.length)         // 3
var text = "Hi".ToBytes()
print(text.ToString())      // Hi
```

| Member | Meaning |
|---|---|
| `length` | size in bytes |
| `ToString()`, `ToUnicode()`, `ToUnicode(n)` | read as text (1 or `n` bytes per character) |
| `ToUnicodeChar()`, `ToUnicodeChar(n)` | the first character |
| `littleEndian` | the byte order of the buffer |
| `ToLittleEndian()`, `ToBigEndian()` | a copy in that byte order (the whole buffer is reversed if needed) |
| `ReadInt16(at)`, `WriteFloat32(at, x)`, ... | a number of 1, 2, 4 or 8 bytes at a position (see below) |
| `Fill`, `CopyTo`, `Slice`, `IndexOf`, `Compare` | fast operations on the bytes (see below) |

### Reading and writing numbers

A buffer reads and writes whole numbers and floats at a byte position - in the byte order of the buffer (`littleEndian`: a new buffer is little
endian), or in the one given as the last argument (`true`: little endian, `false`: big endian):

```fire
var header = new byte[16]
header.WriteUInt32(0, 0x46495245, false)    // "FIRE", big endian
header.WriteInt16(4, -2)
header.WriteFloat32(8, 1.5)
header.WriteFloat16(12, -0.5)               // half precision
print(header.ReadUInt32(0, false))          // 1179210309
print(header.ReadInt16(4))                  // -2
print(header.ReadUInt16(4))                 // 65534
print(header.ReadFloat32(8))                // 1.5
print(header.ReadFloat16(12))               // -0.5
```

| Read | Write | Bytes | Value |
|---|---|---|---|
| `ReadInt8(at)`, `ReadUInt8(at)` | `WriteInt8(at, v)`, `WriteUInt8(at, v)` | 1 | -128 .. 127 / 0 .. 255 |
| `ReadInt16(at[, little])`, `ReadUInt16` | `WriteInt16(at, v[, little])`, `WriteUInt16` | 2 | -32768 .. 32767 / 0 .. 65535 |
| `ReadInt32(at[, little])`, `ReadUInt32` | `WriteInt32(at, v[, little])`, `WriteUInt32` | 4 | 32 bits signed / unsigned |
| `ReadInt64(at[, little])` | `WriteInt64(at, v[, little])` | 8 | 64 bits |
| `ReadFloat16(at[, little])` | `WriteFloat16(at, x[, little])` | 2 | IEEE binary16 (half precision) |
| `ReadFloat32(at[, little])` | `WriteFloat32(at, x[, little])` | 4 | IEEE binary32 |
| `ReadFloat64(at[, little])` | `WriteFloat64(at, x[, little])` | 8 | IEEE binary64 |

- A write takes the low bits of the number (`WriteUInt8(0, 300)` writes 44, `WriteInt16` and `WriteUInt16` write the same bytes); a float is rounded
  to the format (`WriteFloat16`: to nearest even, above 65504 infinity). A `word` can be written as an int; a number with a unit is an
  `ArgumentException`.
- A read that does not fit the program's `int` (`ReadUInt32` or `ReadInt64` with `#intwidth 32`) keeps its 64 bits, like the result of a native.
- A position outside the buffer (`at < 0` or `at + size > length`) is an `IndexOutOfBoundsException`; a buffer of words (`word a[]`) is an
  `ArgumentException` - its bytes depend on the target.

### Fast operations

```fire
var b = new byte[8]
b.Fill(0xFF)                      // every byte
b.Fill(0, 2, 4)                   // 4 bytes from position 2
var c = new byte[8]
b.CopyTo(c, 0)                    // all of b into c from position 0
b.CopyTo(c, 1, 2, 3)              // 3 bytes of b from 2 into c from 1 (overlapping parts of one buffer are fine)
var part = b.Slice(2, 4)          // a new buffer with the 4 bytes from 2 (in the same byte order)
var text = "hello world".ToBytes()
print(text.IndexOf(111))          // 4 - the first 'o'
print(text.IndexOf(111, 5))       // 7 - from position 5
print(text.IndexOf("wor".ToBytes()))  // 6 - a sequence of bytes
print(text.Compare("hello".ToBytes()))  // 1 - like comparing texts: -1, 0 or 1
```

| Method | What |
|---|---|
| `Fill(value[, start, count])` | sets the bytes to `value` (its low 8 bits) |
| `CopyTo(target, targetAt[, start, count])` | copies bytes into another buffer (or into itself: overlapping parts are copied as if through a copy) |
| `Slice(start[, count])` | a new buffer with those bytes |
| `IndexOf(value[, start])` | the position of the first byte `value` (0 .. 255) or of the first occurrence of a byte buffer; -1 if there is none |
| `Compare(other)` | -1, 0 or 1: byte by byte, a shorter buffer that is the start of the other is smaller |

A range outside a buffer is an `IndexOutOfBoundsException`. Natively these are a loop or `memset`/`memmove` over the bytes; for bits of single
numbers see [Bit functions](03-operators.md#bit-functions).

### `byte` declarations are buffers

A variable, a field or a global declared with the element type `byte` holds a byte buffer, not an array:

```fire
byte header[4]              // the same as new byte[4]: four zeros
byte magic[] = [0x89, 80, 78, 71]
print(magic)                // <buffer 4 bytes>
print(magic.length)         // 4
print(magic[1])             // 80
foreach (b in header) { print(b) }
var numbers = [1, 2, 300]
magic = copy$byte[] numbers // a new buffer with the elements cut: 1, 2, 44 (numbers stays an array)
// copy!byte[] numbers would throw an OverflowException: "Element 2 of a typed copy is 300 - it does not fit 'byte' ..."
class Packet {
    byte data[16]           // made with the object
    byte extra[]            // undefined until something is assigned
}
```

- Nothing is converted inside a container: an `int[]` (`var numbers = [1, 2, 300]`) is no `byte[]`, and storing it in a `byte` declaration
  is the type checker's error `TC001`. `copy!byte[] x` makes a new buffer of its elements and throws for one that does not fit, `copy$byte[] x`
  cuts them (`300` becomes 44). An array literal goes in directly when every element fits (`[0x89, 80, 78, 71]`); one that never fits is named
  (`its element 2 (300) - 300 never fits a 'byte'`). An untyped array that reaches the declaration through `any` (with `x!byte[]`, or the warning
  and the check) becomes a new buffer when every element is an `int` from 0 to 255 (`undefined` becomes 0), otherwise it is an
  `ArgumentException`. `byte grid[3][4]` is an array of three buffers.
- An element of a buffer is always an `int` from 0 to 255: it is never `undefined`. Writing one follows the rules of a `byte` variable - an `int`
  that is not proven to fit needs `!byte` or `$byte`, `magic[i]++` and `magic[i] += 10` are checked (an `OverflowException`; `magic[i]$ += 10` cuts) - and assigning something else through `any`
  (`magic[0] = "a"`, `magic[0] = undefined`) is an `ArgumentException`, `300` an `OverflowException`.
- `length`, `Count`, `[i]`, `foreach`, `copy`/`flat` and `is generic IEnumerable`/`is of IReadOnlyList<byte>` work as for arrays; `print` shows `<buffer n bytes>`, JSON writes a buffer as
  base64 text.
- A parameter `byte data[]` is a `byte` declaration too: an array given to it becomes a new buffer with its elements (what the method writes then
  does not reach the array; an `int[]` there is the error `TC002` - pass a buffer or `copy!byte[] x`), a buffer and `undefined` pass, anything else is an
  `ArgumentException` (`A byte buffer is declared here, not String.`). So the native backend knows what it holds: `b[i]` in a loop reads the byte
  in place.

### `word` declarations are buffers of machine words

`word` is the machine word of the target (see [Types](02-types.md#the-machine-word-word)). Declared with array brackets it holds a buffer of
words, just like `byte` holds a buffer of bytes:

```fire
word regs[4]                // the same as new word[4]: four zero words
word table[] = [1, 2, (-1)$word]   // (-1)$word is the largest word
print(table)                // <buffer 3 words>
print(table.length)         // 3 (words, not bytes)
print(table[2])             // 18446744073709551615 on the desktop, 4294967295 on the ESP32
regs[0] = regs[0] + 5       // an element is a word
```

- An array literal goes into a `word` declaration when every element fits a word (no negative one); an `int[]` needs `copy!word[] x` (checked) or
  `copy$word[] x` (each element's bits). Through `any` an `int` that is negative or wider than the word is an `ArgumentException`, a `word`
  stays, `undefined` becomes 0. Writing an element takes a `word`, or an `int` by a cast (`n!word`, `n$word`) unless it is a literal that fits.
- `length` counts words; `[i]`, `foreach`, `copy`/`flat` and `++` work as for bytes. `ref table[i]` is not possible.
- The words lie in memory in the byte order of the machine, each `Word.Bits / 8` bytes wide: **the size in bytes depends on the target**.
  That is why the functions that read or write bytes do not take a word buffer (an `ArgumentException`: "... not a word buffer"); JSON writes
  it as an array of numbers.

### Bytes for functions of the packages

The functions of the packages that **read** bytes - writing a file (`IO.File.WriteAllBytes`), a stream or a socket, hashing, compressing,
sending to a device - take a buffer and also a plain array of ints from 0 to 255 (an element outside it is an `ArgumentException`):

```fire
#import "filesystem"
IO.File.WriteAllBytes("out.bin", [0x46, 0x49, 0x52, 0x45])
```

A function that **fills** the buffer you give it (`stream.Read(buffer, 0, n)`, receiving) needs a real buffer (`new byte[n]` or a `byte`
declaration): an array there is an `ArgumentException` ("... expects a byte buffer (new byte[n]), not an array."), so is an element outside
0 .. 255 or a value that is no bytes at all (a string, an object).

### Buffers and threads

A buffer of the global variables (in a global, a static field, a field of a global object or an array of them) is **shared memory** for the fire
threads: every thread reads and writes its elements directly, without a section and without waiting for the main program. The bounds and the
destroyed state are checked as always, and the memory stays valid while any thread may still be in an access - after `delete` (or a reassignment
that destroys it) the next access of every thread is the `DestroyedException`. What is not guaranteed is the order and atomicity of the accesses of
different threads: a race reads the old or the new byte (a `word` may be torn), and what another thread wrote is certain to be seen only after a
synchronising operation (`sync global`, a channel, an actor message, `await`, ...). See Threads and actors, "Global buffers: shared memory"
(`15-threads-and-actors.md`). A buffer a thread owns itself - its own, a `taking` copy, one it got with `handover` - is its alone.

## Exercises

1. Fill an array with the first 10 square numbers and print them backwards.
2. Write `static int Max(int values[])` that returns the largest element; what should it do for an empty array?
3. Build a multiplication table `int table[][]` of 10 × 10 and print the row for 7.
4. Collect all words longer than 3 characters of `"the quick brown fox jumps"` in a `List<string>`.
5. Solve exercise 4 again with `#import "linq"` in one line.
