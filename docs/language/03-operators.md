# Operators

## Precedence

From the loosest to the tightest binding:

| Operators | Meaning |
|---|---|
| `=` `+=` `-=` `*=` `/=` `%=` `^=` `&=` `\|=` `#=` `<<=` `>>=` `>>>=` `??=` | assignment (right-associative) |
| `cond ? a : b` | conditional (right-associative) |
| `a ?? b` | null-coalescing: `a`, or `b` when `a` is `undefined` (right-associative, see below) |
| `catch a` `catch IOException a` | `a`, or `undefined` when it throws ([Exceptions](14-exceptions.md#catch-in-front-of-an-expression)) |
| `\|\|` `or` | logical or |
| `&&` `and` | logical and |
| `\|` | bitwise or (int, word, char; two bools: write `\|\|`) |
| `#` | bitwise exclusive or (int, word, char) |
| `&` | bitwise and (int, word, char; two bools: write `&&`) |
| `==` `!=` `##` | equality (`##` is the same as `!=`) |
| `<` `<=` `>` `>=` `is of` `is in` `is from` `is under` `is alive` `is temporary` `is local` `is global` | comparison and tests (see below), left to right |
| `a..b` | range: the whole numbers from `a` to `b` (see below) |
| `<<` `>>` `>>>` | bit shift (int and word only; `>>>` is the logical shift right) |
| `+` `-` | addition, subtraction, joining texts |
| `*` `/` `%` | multiplication, division, remainder |
| `^` | power (right-associative) |
| `-` `!` `~` `*` `&` (prefix) | sign, not, bit inversion, dereference, address-of |
| `x++` `x--` `x!` `x:unit` `x::unit` `.` `?.` `??.` `[]` `()` `f on obj` | postfix, conversions, member, conditional member (see below), index, call, rebinding a lambda |

fire differs from C-style languages in a few places:

- **`^` is the power**, not exclusive or. Exclusive or is `#`. A sign in front binds looser than `^`: `-2^2` is `-4`; the exponent may start with a sign: `2.0^-1` is `0.5`.
- **`##`** is another way to write `!=`.
- **`and`/`or`** are words for `&&`/`||`.
- **`cond ? a : b`** gives `a` when the condition is `true`, otherwise `b`; only that side is evaluated. Inside the middle part a `:` ends it, so
  a unit conversion there needs brackets: `ok ? (x:m) : 0m`. Both values get **one common type**: numbers the wider one (`ok ? 3 : 1.5` is a `float`),
  objects their common base class or interface, everything else `any`. Two units that do not convert into each other (`ok ? 1m : 2s`), or a unit
  and a plain number (`ok ? 1m : 2`), are the error `TC006` - unless the target takes any unit (`any x`, `float x : any`, a text).

```fire
print(2 ^ 10)        // 1024
print(-2 ^ 2)        // -4
print(2.0 ^ -1)      // 0.5
float half = 2 ^ -1  // 0.5: the target is a float
print(2 ^ -1)        // 0: two ints, an int power
print(5 # 3)         // 6 (exclusive or)
print(5 & 3)         // 1
print(5 | 3)         // 7
print(~0)            // -1
print(1 << 4)        // 16
print(-16 >> 2)      // -4 (the sign stays)
print(-1 >>> 60)     // 15 (zeros come in at the top)
print(3 ## 4)        // True
print(true and !false)
var n = 7
print(n % 2 == 0 ? "even" : "odd")              // odd
print(n < 0 ? "neg" : n == 0 ? "zero" : "pos")   // pos
```

## Arithmetic

- `+ - * / %` work on `int` and `float`. Two `int`s stay an `int`: `7 / 2` is `3`. With a `float` on one side the result is a `float`: `7.0 / 2` is `3.5`.
- A power of two `int`s is an `int` (`2 ^ 10` is `1024`; a negative exponent works like `/` of ints: `2 ^ -1` is `0`), with a `float` operand a `float`. When the result goes to a `float` - a `float` variable, field, parameter or return value - the float power is used also for two ints: `float f = 2 ^ -1` is `0.5`.
  A `word` to an int power is a `word` by the same rules: with `word p = 2`, `p ^ -1` is `0`.
- Division of an `int` by zero throws a `DivideByZeroException`.
- `+` joins texts as soon as one side is a `string`: `"n = " + 3` is `"n = 3"`.
- A `char` is its code in arithmetic, comparisons and the bit operators - an `int`: `'a' + 1` is `98` (`('a' + 1)!char` is `'b'`), `c - '0'` is the
  digit of `c`, `c < 128` and `c == 97` compare the code, `c & 0x1F` takes its bits; `-c` and `~c` are ints too (`-'a'` is `-97`).
- A `bool` is no number: write `true!int * -1` (`b!int` is `1` for `true`, `0` for `false`); `true * -1` is a compile error, as `int x = true` is.
- A `string` only joins (`+`) and compares with another string (`<`, `<=`, `>`, `>=` by the character codes): `"a" - 1`, `"x" * 2`, `s < 1` are
  compile errors. Arrays and lambdas take part in no arithmetic.
- Where the types of both operands are known these are compile errors (`TC002`), in lax mode too; through `any` the values decide at run time
  (`Type String is not numeric.`, `'&' expects int, not Bool.`).

```fire
char c = 'a'
int code = c + 1                 // 98
char next = (c + 1)!char         // 'b'
int digit = '7' - '0'            // 7
int minus = true!int * -1        // -1
print("n" + c + 1)               // na1 (a string on the left joins)
// print("a" - 1)                // error TC002: The built-in operator '-' takes no string ('string' - 'int') - only '+' joins texts
// print(true * -1)              // error TC002: ... takes no bool ('bool' * 'int') - write 'true!int' for its number (true is 1, false 0)
```
- Numbers with [units](05-units.md) are converted and checked: `500mm + 2m` is `2500mm`, `5mm + 2kg` throws a `UnitMismatchException`.
- `& | # << >> >>> ~` take `int`s (and `word`s) only. The right side of a shift is a count without a unit; it is taken `& 63`.
- `>>` keeps the sign of an `int` (`-16 >> 2` is `-4`); **`>>>` is the logical shift**: the `int` is shifted as the unsigned number of its width -
  64 bits, 32/16 with [`#intwidth`](17-preprocessor.md), N of an `int[N]` - and zeros come in at the top (`-1 >>> 60` is `15`; with `#intwidth 32` `-1 >>> 28` is
  `15`). A count of the width or more gives `0`. A `word` is unsigned anyway: `>>` and `>>>` are the same there.
- The bit operators work on the raw bits in the width of their operands, and a hexadecimal or binary literal is a bit pattern: it fits an `int[N]` when its bits fit, and beside one it
  takes its width. A decimal literal is a number and must be in range.

```fire
int[32] color = 0xFF202020
print(color)                       // -14671840 (the 32 bits as a number)
print(color >>> 24)                // 255
print(color == 0xFF202020)         // True
print(color & 0xFF000000)          // -16777216: an int[32] too, 0xFF000000
// int[32] c = 4280295456          // error TC001: 4280295456 never fits an 'int[32]' (-2147483648 to 2147483647)
// int[32] c = 0x55FF102030        // error TC001: 0x55FF102030 has 39 bits, an 'int[32]' holds 32
int[8] mask = -1
print(0x1234 & mask)               // 52 (0x34): the narrower operand has zeros above its bits
```

  The width is the one of the declared type. A number out of an `any` has the width of the program's `int`: put it into an `int[32]` before `>>>` or a comparison with a pattern.

```fire
print(7 / 2)         // 3
print(7.0 / 2)       // 3.5
print(7 % 3)         // 1
print("n = " + 3)
try { print(1 / 0) } catch (DivideByZeroException e) { print("caught: " + e.Message) }
```

## Assignment

`=` assigns; it is an expression and yields the assigned value. The compound forms `a op= b` mean `a = a op (b)` - the whole right side counts:

```fire
int a = 10
a += 5          // 15
a *= 2 + 1      // 45: a = a * (2 + 1)
a <<= 1         // 90
string s = "fire"
s += "!"
print(a + " " + s)
```

Because an assignment is an expression, it can stand inside another one: `int b = (a = 5) + 1`, `x = y = 7` (right to left),
`while ((i += 2) < 7)`, `print(arr[1] += 4)`. Put it in parentheses - it has the lowest precedence of all operators.

As the condition of `if`, `while`, `for`, `do ... while` or `? :`, a plain assignment is almost always a typo for `==`: `if (ok = true)` is the warning
`TC009`. Write it in its own parentheses if the assignment is meant: `if ((line = reader.ReadLine()) != undefined)` needs none (the condition is the
comparison), `if ((found = Search()))` says it on purpose.

The target of a compound assignment is evaluated twice, so it must not have effects of its own: a name, a member (`c.n += 1`) or an element
(`arr[i + 1] *= 5`) is fine; a call or `++` in the target is the error `E3159`.

`x++` and `x--` add or subtract 1 **in the unit of the variable**: `5cm` becomes `6cm`. As prefix and postfix they work like in C (`++x` yields the new value, `x++` the old one).

```fire
var length = 5cm
length++
print(length)       // 6cm
int i = 1
print(i++)          // 1
print(++i)          // 3
```

On an **enum** they go to the entry with the next higher (`++`) or lower (`--`) number, on a `char` to the next or previous character. The type stays, and
behind the last one there is an `OverflowException`:

```fire
enum Level { Low = 1, High = 10, Middle = 5 }
Level l = Level.Low
l++
print(l)            // Middle
char c = 'a'
print(++c)          // b
```

### A result that does not fit

`+=`, `-=`, `*=`, `/=`, `^=`, `++` and `--` are checked: a result that does not fit a `byte`, a `word`, an `int[N]` or an `int` is an `OverflowException`, and
the variable keeps its value. That holds for variables, fields, properties and elements alike. So `while (b < 300) { b++ }` with a `byte b` ends with an error
instead of never. A single operation (`a + b`) still wraps around, a `float` still becomes `Infinity`, and `&=`, `|=`, `#=`, `<<=`, `>>=`, `>>>=` cut: they work on bits.

**A cast on the left** is applied to the result. `$` cuts, `!` checks (and is needed where the types differ):

```fire
byte b = 250
int n = 40
try { b += 10 } catch (OverflowException e) { print(e.Message) }   // 260 does not fit 'byte' (0 to 255) - '!' checks the value; 'x$byte' cuts it.
b$ += 10                // cuts
print(b)                // 4
b! = n + 2              // `b = (n + 2)!byte`: checked
print(b)                // 42
b$ = 300                // cuts
b$++
print(b)                // 45
```

`!` works for every type (`dog! = animal`), `$` for numbers, `word` and `char`. The sign touches the target and a space follows it: `b!=1` is the
comparison "not equal". A comparison that stands alone as a statement does nothing and is the error `E3215`.

## Comparisons

`==` and `!=` compare numbers by value (units are converted: `1m == 100cm`), texts by their characters, `bool` and `char` by value, and objects, arrays and
lambdas **by reference** - unless the class defines `operator==` ([Classes](08-classes.md#operator-overloading)). Two
[frozen objects](08-classes.md#frozen-objects) are equal when they are of the same class and their fields are equal. `<`, `<=`, `>`, `>=` compare numbers (with
units), characters and texts (ordinal, see [Strings](06-strings.md#comparing)).

```fire
print(1m == 100cm)          // True
print("abc" == "abc")       // True
print('a' < 'b')            // True
var p = new Box()
var q = new Box()
print(p == q)               // False - two objects
print(p == p)               // True

class Box { }
```

**Kinds that are never equal.** A number (`int`, `float`, `word`, a `char` - its code - and an enum value), a `bool`, a `string`, an array and a
lambda are five kinds. Numbers compare with numbers (`1 == 1.0`, `c == 97`), but two values of different kinds are never equal, and asking is not
answered: `"1" == 1`, `true == 1` and `'a' == "a"` are **`undefined`** - not `false` - and so is their `!=`. As a condition it is neither true
nor false: an `if` does not run its `then` (see [Control flow](04-control-flow.md#undefined-as-a-condition)). Where the types are known the compiler
warns (`TC043`); compare values of one kind:

```fire
string s = "1"
int n = 1
// print(s == n)            // warning TC043: 'string' == 'int' is undefined at run time, not false: a string and a number are never equal
print(s == "" + n)          // True
print(true!int == 1)        // True
any a = "1"
print(a == 1)               // undefined
print(a == undefined)       // False - the test for undefined works with every value
```

`== undefined` stays the test for `undefined`, and an object compares as before (its `operator==`, or by reference: `false` against a number). The
cases of a `switch` take no `undefined`: a case of another kind than the value simply does not match.

## Ranges: `a..b`

`a..b` is an array of the whole numbers from `a` to `b`, both included; when `b` is smaller than `a` it counts down. A unit of `a` stays on every number.

```fire
foreach (i in 1..5) { print(i) }        // 1 2 3 4 5 (one per line)
print((5..1).length)                     // 5 - counting down: 5 4 3 2 1
var steps = 1cm..3cm                     // [1cm, 2cm, 3cm]
print(steps[2])                          // 3cm
```

The bounds are `int`s (a `float` is an `ArgumentException`). `..` binds looser than `+`, so `1..n - 1` is `1..(n - 1)`. In an attribute (`[Parameters 1..5]`,
see Testing: forge test (`docs/tools/testing.md`)) a range runs a test once for each of its numbers.

## Logic

`&&`/`and` and `||`/`or` evaluate their right side only when it is needed. `!` negates a `bool`. `&&`, `||` and `!` take only bools, and so does
every condition (`if`, `while`, `for`, `do`, `?:`): a value of another known type is a compile error (`TC002`, also in lax mode) - write the test
that is meant: `n != 0`, `s != ""`, `o != undefined` (for `!`: `n == 0`, `s == ""`, `o == undefined`). A value of type `any` needs a cast in strict
mode (`a!bool`); in lax mode it is checked when the program runs: with `any five = 5`, `true && five` throws "A condition must be a bool, not Int.",
as `if (five)` does. `&&` and `||` never give a value of another type, so `name || "none"` is no default value - that is `name ?? "none"`.

A `bool` may also be `undefined`, and the logic is three-valued: `!undefined` is `undefined`; `false && x` is `false` and `true || x` is `true`
(`x` is not evaluated); with `undefined` on the left the right side decides where it can - `undefined && false` is `false`, `undefined || true` is
`true` - and otherwise the result is `undefined` (`undefined && true`, `undefined || false`).

```fire
var list = [1, 2, 3]
var i = 5
if (i < list.length && list[i] > 0) { print("never reached: the index check stops it") }
print(!(1 > 2))
bool u = undefined
print(u && false)           // False
print(u || false)           // undefined
```

For a value that may be no bool at all (`any` - JSON, settings) **`x == true` is the safe test**: a value of another kind is never equal to a bool, so
`x == true` is `undefined` for it, and `if` does not run its `then`. `x != false` is *not* the same: for `1` or `"yes"` it is `undefined` as well, so
`if (x != false)` skips its `then` there too - write `if (x == true)` and let `else` take the rest. The compiler warns about a `!=` (or `!(a == b)`)
of a value of type `any` and a bool, a number, a string, an array or a lambda (`TC043`): it is undefined, not `true`, when the kinds differ.

An **object** compares by the `operator==` of its class, without one by its identity: against a number, a bool or a string that is `false`, not `undefined`. The usual trap is a time -
`later - start` is a `TimeSpan`, `1s` a number with a unit. The compiler warns where the types are known (`TC043`):

```fire
#import "time"
var start = DateTime.UtcNow
var span = start.Add(TimeSpan.FromSeconds(1)) - start
// print(span == 1s)                  // warning TC043: 'TimeSpan' == 'int : s' is always false: an object and a number are never equal
print(span == TimeSpan.Of(1s))        // True
```

## Tests: `is of`, `is in`, `is from`, `is under`, `is alive`, `is temporary`

| Test | True when |
|---|---|
| `value is generic Type` | the value is an object of the generic class or interface `Type`, whatever its type arguments are (`x is generic List`; `x is of List<int>` tests the type arguments too, `x is of List` is the error `TC045`) |
| `value is of Type` | the value has the type `Type`: a base type, the class or one of its base classes, an interface the class implements (an array, a buffer and a string are `IEnumerable` and `IReadOnlyList` of their element type; `is of class` is an object, an array or a buffer; a destroyed object: a `DestroyedException`, except for `is of class` and the base types) |
| `value is of Type name` | the same test; where it succeeded (in the condition of an `if` or a `while`) `name` holds the value as a `Type` - a pattern, see [`is of` narrows](02-types.md#is-of-narrows) |
| `value is in unit` | the value carries a unit of the same dimension as `unit` (`5mm is in m`) |
| `object is from owner` | the object's owner is exactly `owner` (see [Ownership](13-ownership.md)) |
| `object is under owner` | `owner` is anywhere in the chain of owners above the object |
| `x is from local`, `x is from global` | `x` belongs to a scope of the running call / to the global scope (see [Ownership](13-ownership.md#testing-the-owner)) |
| `x is local`, `x is global` | the same, written short (`TC060` for a number, a text, a `bool`, a `char` or an enum value: they have no owner) |
| `x is temporary` | `x` belongs to the statement temporaries of a scope: a value just made that nobody holds, also a fresh receiver of the running method (see [Ownership](13-ownership.md#testing-the-owner)) |
| `x is alive` | `x` is not `undefined` and not a destroyed object, array, buffer or lambda - never throws (see [Ownership](13-ownership.md#is-alive)) |

```fire
print(5mm is in m)          // True
print(5mm is in kg)         // False
print("x" is of string)     // True
var bag = new Bag()
print(bag.Content is from bag) // True

class Item { }
class Bag {
    public Item Content
    construct() { this.Content = new Item() }
}
```

## Null-coalescing: `??` and `??=`

`a ?? b` is `a` when it is not `undefined`, otherwise `b`. `a` is evaluated once; `b` only when it is needed (like the right side of `&&` and `||`).
Only `undefined` counts: `false`, `0`, `""` and an empty list are values. `a ??= b` puts `b` into `a` only when `a` is `undefined` (and gives what `a` holds
then); it is `a ?? (a = b)`, so - as with `+=` - its target must not contain a call, `++`, `--` or an assignment.

```fire
class Node { public string name = "end"; public Node next; public List<string> items }
Node node = new Node()
string name = undefined
print(name ?? "nobody")                 // nobody
print(node?.next?.name ?? "no next")    // no next - ?. and ?? together: the chain gives undefined, ?? the fallback
int count = undefined
print((count ?? 0) + 1)                 // 1 - ?? binds looser than +, write the brackets
name ??= "Ada"
name ??= "Grace"                        // name is defined: nothing happens
print(name)                             // Ada
node.items ??= new List<string>()       // a field made on first use (the object owns the new list)
```

- **Precedence** as in C#: below `||` and above `?:` - `a ?? b || c` is `a ?? (b || c)`, `a ?? b ? x : y` is `(a ?? b) ? x : y`. It is
  right-associative: `a ?? b ?? c` is `a ?? (b ?? c)`. At the start of a line `??` continues the expression of the line before, like the other
  binary operators.
- **Type**: the common type of both sides (as for `c ? a : b`): `string ?? string` is a `string`, `Dog ?? Cat` their nearest base class, an `int`
  and a `float` a `float`, other mixtures `any`. A length needs a length as its default: `length ?? 0m` (`length ?? 0` is `TC006`). The result is `defined` when `b` is (or `a` is): `int total = (n ?? 0) + 1` gives the type checker no
  `TC022`. Like `== undefined` it counts as asking whether a field is undefined (a field is then not derived as never undefined).
- `??` tests only for `undefined`, never calls an `operator==` of the class. A destroyed object is not `undefined`.
- An expression tree (`lambda expression<T>`) cannot hold `??` (`TC030`): write `a != undefined ? a : b` there.

## Conditional access: `?.` and `??.`

`a?.b` uses the member only when `a` is there: is `a` `undefined`, the result is `undefined` and nothing else of the chain runs - no call, no argument
is evaluated. `a??.b` checks the member too: it runs only when `a` is there **and** has `b` (a field, a property or a method; the built-in members such
as `Length` or `TakeTo` count too).

```fire
interface IAnimal { string Name() }
class Dog : IAnimal { public string Name() { return "dog" } string Bark() { return "wuff" } }
class Cat : IAnimal { public string Name() { return "cat" } }
class Box { public int V = 3; public Box Next }

Box b = new Box()
Box none = undefined
print(b?.V)                     // 3
print(none?.V)                  // undefined
print(none?.Next.V)             // undefined - the whole chain is skipped
IAnimal a = new Cat()
print(a??.Bark())               // undefined: a cat cannot bark
any x = 5
print(x??.Length)               // undefined: a number has no Length
```

- The whole rest of the chain belongs to the test: in `a?.b.c(d)` nothing after `a` runs when `a` is undefined. A later `?.` tests again
  (`a?.b?.c`).
- `?.` only tests for `undefined`; the member must be there as with `.` (the type checker says so where the type is known). A destroyed object is not
  `undefined`: `?.` uses it and gets the DestroyedException.
- `??.` tests the member at run time only when the type does not prove it:
  - the type of `a` has the member: only `undefined` is tested (as with `?.`);
  - the type certainly has not - neither the class nor a class derived from it (or implementing the interface): the error `TC025`, the access would
    always be skipped;
  - an interface or a base class whose member a derived class has (`a??.Bark()` above), `any`, a type parameter: tested at run time, a value without
    the member is skipped. A destroyed value has no members.
- `try` goes with it: `try x??.TakeTo(this)` moves `x` when it belongs to the call - and skips a number, which has no `TakeTo` (the collections of the
  prelude take their elements this way). The result is `undefined` when it was skipped.
- `?.` and `??.` read and call; they are not a place to assign to (`a?.b = 1`, `a?.n++` are errors - write an `if`).

## Conversions: `!`, `:` and `::`

- `value!type` converts between numbers and `char`, to a bit width - checked: `x!byte` throws where the value does not fit, `x$byte` cuts
  (`300$int[8]` is 44) - and casts objects to a derived class or an
  interface (`animal!Dog`) - see [Types](02-types.md#converting-). `x!int[]`, `x!Circle[]`, `x!int[][]` check that a value is an array of
  that element type and convert nothing. `!int`, `!float`, `!char` convert (`2.6!int` is 3, a tie rounds to even like C#'s `Convert.ToInt32`,
  not like C#'s cast `(int)`, which truncates - or throws for a boxed value); to check that a value of no known type is an int, test it:
  `if (x is of int i)`.
- `value$type` (and `value$` with the type from the context) is the cast that **cuts** a number instead of checking it: `300$byte` is 44, `2.6$int`
  is 2; only numbers, widths, `word` and `char` can be cut. `!` and `$` touch their value: `x ! int` is the error `E3178`. A container converts its
  elements only in a typed copy: `copy!List<byte> l` (checked), `copy$byte[] a` (cut) - see [Ownership](13-ownership.md#typed-copies-copyt-flatt-copyt).
- `value:unit` converts a number into another unit of the same dimension (`2km:m` is `2000m`); `value::unit` only relabels it (`12mm::m` is `12m`). See [Units](05-units.md).
- `value!` and `value:` without a type or unit take them **from the context**: in an operation from the other operand (`b + a:!` converts `a` into
  the unit and the type of `b`), in a declaration from its type (`int i = 2.6!`, `float:km d = a:!`, an argument `F(x!)` for a typed parameter, a
  `return x!`). The compiler fixes the conversion when it knows the type of the context, and the result is typed (`var c = b + a:!`); next to an
  `any` it is decided at run time. Without a context `value!` changes nothing and `value:` gives the number without its unit. Postfix `!` binds
  tighter than a sign: `-9.5!` is `-(9.5!)`.
- In an argument list **only the start of an argument** is special: `name:` followed by a value there is a named argument - `F(a: -b)` and
  `F(x, a: - b)` give the parameter `a` the value `-b`. Anywhere else in an argument the usual parsing applies and `a:` is the conversion:
  `F(1 + a: - b)` is `1 + a: - b`, `F(g(a:) - b)` and `F((a: - b))` are expressions too. `F(a:)`, `F(a:!)`, `F(a:! + b)` (nothing that could be a
  value follows the colon) are conversions as well.

## Bit functions

The class `Bits` (always there, like `Math`) counts, rotates and reverses the bits of an `int` or a `word`, and turns a `float` into its IEEE bits
and back:

```fire
print(Bits.PopCount(0xF0F0))             // 8
print(Bits.LeadingZeros(1))              // 63 (in 64 bits)
print(Bits.TrailingZeros(8))             // 3
print(Bits.RotateLeft(0x81, 1, 8))       // 3 - in 8 bits
print(Bits.ReverseBytes(0x11223344, 32)) // 1144201745 (0x44332211)
print(Bits.Extract(0xABCD, 4, 8))        // 188 (0xBC)
print(Bits.Insert(0xFF00, 0xA, 4, 4))    // 65440 (0xFFA0)
print(Bits.FromFloat32(1.0))             // 1065353216 (0x3F800000)
print(Bits.ToFloat64(Bits.FromFloat64(2.5)))  // 2.5
print(Bits.FromFloat16(0.1))             // 11878 (0x2E66, half precision)
print(Bits.ToFloat16(0x3C00))            // 1
```

| Function | Result |
|---|---|
| `PopCount(x[, width])` | the number of bits that are 1 |
| `LeadingZeros(x[, width])`, `TrailingZeros(x[, width])` | the 0 bits above the highest / below the lowest 1 (the width for 0) |
| `RotateLeft(x, n[, width])`, `RotateRight(x, n[, width])` | the bits rotated by `n` (what leaves on one side comes in on the other) |
| `ReverseBytes(x[, width])` | the bytes in the opposite order (the width a multiple of 8) |
| `ReverseBits(x[, width])` | the bits in the opposite order |
| `Extract(x, start, count)` | `count` bits from bit `start` on (0 is the lowest) as an unsigned number |
| `Insert(x, value, start, count)` | `x` with those bits replaced by the low bits of `value` |
| `FromFloat64(f)`, `ToFloat64(bits)` | the 64 bits of IEEE binary64 (an `int[64]`, also with `#intwidth 32`) and back |
| `FromFloat32(f)`, `ToFloat32(bits)` | the 32 bits of IEEE binary32 (`f` rounded to it; 0 to 2^32 - 1) and back |
| `FromFloat16(f)`, `ToFloat16(bits)` | the 16 bits of IEEE binary16, half precision (rounded to nearest even; largest value 65504, a larger one is infinity) and back |

- **The width**: an `int` is taken in the width of the program's `int` (64; 32 or 16 with `#intwidth`), a `word` in its width (`Word.Bits`);
  `width` (1 to 64) takes the low bits of another width. A result in the program's width is an `int` of the program (`Bits.RotateLeft(-1, 5)` is
  `-1`); one of a smaller width is the unsigned number of its bits (`Bits.RotateRight(1, 1, 32)` is `2147483648`). A number that does not fit the
  program's `int` keeps its 64 bits (like the result of a native). For a `word` the result is a `word` again.
- NaN gives the bits of the standard quiet NaN (`0x7FF8000000000000`, `0x7FC00000`, `0x7E00`); a number with a unit is an `ArgumentException`.
- Together with the [typed reads and writes of a byte buffer](07-arrays-and-lists.md#reading-and-writing-numbers) this is what binary formats need:
  headers, float data of a GPU, half-precision weights, checksums.

## Exercises

1. Compute `2^0.5` and `(-8)^(1/3)` - why does the second one not give `-2`? (Hint: `1/3` is an `int` division.)
2. Write `if (a ## b)` with `!=` and with `!(a == b)` - which do you find clearer?
3. Use `+=` to build the text `"1,2,3,4,5"` in a loop.
4. Swap two `int`s without a third variable using `#`.
