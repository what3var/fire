# Units

Numbers in fire can carry a **unit**. The unit is part of the value: it is converted, checked and printed.

```fire
print(5mm + 2cm)        // 25mm
print(2m + 500mm)       // 2500mm
print(10m / 2s)         // 5m/s
print(3m * 2m)          // 6m^2
```

## Writing a unit

A unit stands directly after a number literal, without a space: `5mm`, `1.5km`, `90min`, `8kB`.

| Base unit | Meaning | With prefixes |
|---|---|---|
| `m` | metre | `mm`, `cm`, `km`, `µm`, `nm`, ... |
| `g` | gram | `mg`, `kg`, ... |
| `s` | second | `ms`, `µs`, `ns`, ... |
| `b` | bit | `kb`, `Mb`, ... |
| `B` | byte (8 bit) | `kB`, `MB`, `GB` |
| `l` | litre, the same as `dm^3` (compatible with `m^3`) | `ml`, `cl`, `dl`, `hl`, `kl`, ... |
| `min`, `h`, `d` | minute, hour, day (compatible with `s`) | no prefixes |

Prefixes: `f` (1e-15), `p` (1e-12), `n` (1e-9), `µ` or `u` (1e-6: `5µs` and `5us` are the same), `m` (1e-3), `c` (1e-2), `d` (deci, 1e-1),
`h` (hecto, 1e2), `k` (1e3), `M` (1e6), `G` (1e9).

A **power** stands as digits directly after the symbol: `1m3` is `1m^3`, `5dm3` is `5dm^3`, `2cm2` is `2cm^2`. A unit symbol has letters only, so
digits right after it can only be its power. The same works in declarations (`float v : m3`, `float:m/s2 a`, `kg*m2/s2`) and in texts
(`"5 m3".ToFloat()`); `^` keeps working (`m^3`). The power is a whole number of 1 or more (`1m0` is an error; `1/s` or `s^-1` is the way to divide).
The syntax of the number wins: `1e3` is the float `1000` (scientific notation), `0x1F` is `31`. A unit with a power is printed with `^`: `1m3` prints
`1m^3`.

```fire
print(1m3 + " " + 5dm3)         // 1m^3 5dm^3
float a : m/s2 = 9.81m / 1s / 1s
print(a)                        // 9.81m/s^2
print("2 m3".ToFloat():l)       // 2000l
```

```fire
print(1l == 1dm * 1dm * 1dm)    // True
print(1l:ml + " " + 1hl:l)      // 1000ml 100l
float volume : m^3 = 5l
print(volume)                   // 0.005m^3
print(2dm + " " + 1hm:m)        // 2dm 100m
print(1d + " " + 1h:min)        // 1d 60min - `d` and `h` alone are the day and the hour
```

- `d` and `h` alone are the day and the hour; only in front of another unit they are deci and hecto (`dm`, `dl`, `dg`, `hl`, `hm`, and `hPa` when
  the program declares `prefixed unit Pascal: Pa`).
- `d` and `h` are no prefixes of the bit and the byte: `dB` is not a deci-byte. A program that needs the decibel declares it (see
  [Units that become a plain number](#units-that-become-a-plain-number)).
- **A unit wins over a prefix**: the exact symbols - those of fire and those the program declares - are looked up first, a prefix is split off only
  when no unit has the whole symbol. A program may therefore declare `dB`, `hs` or `Gs` as units of their own; it may not declare a symbol that is
  already a unit of fire without a prefix (`m`, `l`, `h`, `min`).

Any other word is an **own unit** that is only compatible with itself: `5apples + 3apples` is `8apples`, `5apples + 3pears` is an error.

## Declaring units

A program can declare units of its own - with a name, a symbol and, if it has one, a conversion into a unit that already exists:

```fire
prefixed unit Volt: V
unit Inch: in { coerce m => 0.0254 }
unit Foot: ft { coerce to in => value * 12 }
unprefixed unit Knot: kn { coerce m/s => 1852 / 3600.0 }

print(5V + 300mV)             // 5300mV
print(1.0m:in)                // 39.37007874015748in
print(10in + 1ft)             // 22in
float speed : kn = 10m / 1s
print(speed)                  // 19.438444924406046kn
print(2Inch)                  // 2in - the name works like the symbol
```

- `unit Name : symbol` - the symbol stands after the number and is printed. It is written with letters only.
- `prefixed` allows the prefixes (`mV`, `kV`); `unprefixed`, the default, does not.
- Without a body the unit is a new dimension. With `coerce` it gets the dimension of the unit it names:
  - `coerce m => 0.0254` - 1in is 0.0254m;
  - `coerce to m => value * 0.0254` - how a value in inches becomes metres;
  - `coerce from m => value / 0.0254` - how a value in metres becomes inches.

  The compiler computes the factor from either form (and checks that several of them agree).
- Declare units at the top level of a file. They are known everywhere in the program, also above the declaration and in other files.

### Offsets and other conversions

`coerce unit => ...` without `to` or `from` is a **factor and an offset**: the expression may use `value`, numbers, `+ - * / ^`, `Math.PI` and
`Math.E`. The compiler computes it and inverts it itself:

```fire
unit Kelvin: K
unit Celsius: C { coerce K => value + 273.15 }
unit Fahrenheit: F { coerce C => (value - 32) * 5 / 9 }

print(100.0C:F)        // 212F
print(32.0F:C)         // 0C
print(20C + 9F)        // 7C - the right operand is converted into the unit of the left one
```

`coerce to` and `coerce from` take **any expression** - a method call, `Math.Log10`, a calculation of your own. Such a unit needs both
directions; they are called at run time (slower than a factor):

```fire
prefixed unit Watt: W
unit DecibelMilliwatt: dBm
{
    coerce to mW => 10 ^ (value / 10)
    coerce from mW => 10 * Math.Log10(value)
}

print(30.0dBm:W)       // 1W
print(1.0W:dBm)        // 30dBm
float level : dBm = 2mW
print(level)           // 3.010299956639812dBm
```

- If `coerce to` and `coerce from` turn out to be a factor and an offset, the compiler uses that - nothing is called at run time.
- A unit with an offset or conversion functions takes no prefixes.
- Multiplied with another unit (`20C * 2s`) such a unit counts as its reference unit: the offset and the functions do not take part (`40K*s`).
  A number keeps the unit (`20C * 2` is `40C`).
- An exception in a conversion function is thrown where the conversion happens.

### Units that become a plain number

`coerce to unitless` and `coerce from unitless` make a unit of its own that **stands for a plain number**, like decibels for a ratio (the package
`circuits` declares `dB` this way):

```fire
unit Decibel: dB {
    coerce to unitless => 10 ^ (value / 20)
    coerce from unitless => 20 * Math.Log10(value)
}

print(1V * 6dB)               // 1.9952623149688795V: multiplied it is the factor
print(3dB + 3dB)              // 6dB: added it stays in decibels
float k : unitless = 20dB     // 10 - a declaration without a unit (a parameter, a field) takes the factor
print(20dB:unitless)          // 10
float:dB g = 2                // a plain number goes the other way: 6.020599913279624dB
```

### The electrical units

The package `units.electrical` declares `V`, `A`, `Ohm` (V/A), `F` (A\*s/V), `H` (V\*s/A), `W` (V\*A) and `Hz`, all with prefixes:

```fire
#import "units.electrical"

print((12V / 4.7kOhm):mA)     // 2.553191489361702mA
print((5.0V * 200mA):W)       // 1W
print(2kHz:Hz)                // 2000Hz
```

`circuits` and `gpio` import it, so a program with one of them has these units already. A unit is declared once in a program: with this package a
declaration of `V` or `W` of your own is an error (`E3000`).

## Calculating with units

- `+`, `-`, `%` and the comparisons need the **same dimension**. Different scales are converted automatically: two `int`s are converted into the **finer** unit
  (`2m + 500mm` is `2500mm`); with a `float` the result is a `float` in the unit of the left operand (`1.5mm + 1m` is `1001.5mm`).
- An **array literal** without a declared unit takes the finest unit of its elements, nested literals included: `[1m, 50cm]` is `[100cm, 50cm]` and
  `[1m, 50cm].Sum()` is `150cm`. A declared unit decides instead: `float:m a[] = [1m, 50cm]` is `[1m, 0.5m]`; with `int:m` the `50cm` lose their
  fraction (`TC007`). With units of different dimensions, a number without a unit among them, or an element whose unit is known only at run time
  (a value of type `any`), every element keeps its own unit, as in `any a[] = [1m, 50cm]`.
- `*` and `/` combine the dimensions: `3m * 2m` is `6m^2`, `10m / 2s` is `5m/s`. With a number without a unit the unit stays: `20mm / 2` is `10mm`.
- The **name** of a product or a quotient keeps the symbols of its operands: `5kg * 2m / 1s / 1s` is `10kg*m/s^2`, `2km / 1h` is `2km/h`,
  `1m * 1mm` is `1m*mm`; the same symbol is counted once (`3mm * 2mm` is `6mm^2`). Everything after the `/` divides, like in a declaration; a
  unit with only a denominator is written with a negative power (`2 / 4s` is `0s^-1`).
- Parts of one unit of fire with **different prefixes that cancel** (`m` and `mm` in `m/mm*s`) leave the name; their factor goes into the prefix
  of another part when one fits: `1m / (1mm * 1s)` and `"1m/mm*s".ToFloat()` are `1ms^-1`. When no prefix fits, the name stays as it is
  (`"3 km/m*h".ToFloat()` is `3km/m*h`).
- A value stored in a declaration with a unit, or converted with `:`, takes the name of that unit also when the unit is the same: `1.0dm3:l` is
  `1l`, and after `float:kg*m/s^2 f = x` the value prints in `kg*m/s^2`.
- `==` compares the values after conversion: `1m == 100cm` is `True`.
- Different dimensions (`5mm + 2kg`, `5mm + 2`) throw an `UnitMismatchException`. The type checker reports it already where it knows both units (`TC006`).
- `x++` and `x--` count in the unit of `x`: `5cm` becomes `6cm`.

```fire error TC006
var a = 1500mm
var b = 2m
print(a < b)                    // True
print(b - a)                    // 500mm
try {
    print(5mm + 2kg)
} catch (UnitMismatchException e) {
    print("caught: " + e.Message)
}
```

## Converting: `:` and `::`

| Expression | Result | Meaning |
|---|---|---|
| `2km:m` | `2000m` | convert into another unit of the same dimension |
| `90min:h` | `2h` | an `int` stays an `int` (rounded; `TC007` warns) - convert a float for `1.5h`: `90min!float:h` |
| `12mm:unitless` | `0.012` | the value in the base unit, without a unit |
| `7:s` | `7s` | give a number without unit a unit |
| `5mm:kg` | `0.005kg` | another dimension: the number in the base unit, with the new unit (warning `TC053`) |
| `12mm::m` | `12m` | **relabel**: same number, other unit, nothing is calculated |
| `12mm::unitless` | `12` | remove the unit, keep the number |

`:` never fails; use it only when you really mean a conversion. `value:` without a unit takes the unit from the other operand (see below).
A conversion into another dimension is allowed - it is a cast - but the compiler warns where it knows both units (`TC053`, also in strict mode):
`5kg:cm` is `5000cm`, which is rarely meant; `::cm` relabels instead. There is no warning for `::`, for a number without a unit (`7:s`), for the
target `unitless`, and for a value from `any` whose unit the compiler does not know (the run time converts it the same way).

```fire
var distance = 2.5km
print(distance:m)               // 2500m
print(distance::m)              // 2.5m - only the label changed
var seconds = 150s
print(seconds!float:min)        // 2.5min
```

## Testing a unit: `is in`

`value is in unit` is `True` when the value has a unit of the same dimension (the scale does not matter):

```fire
print(5mm is in m)      // True
print(5mm is in kg)     // False
print(3h is in s)       // True
```

When the units of a product or a quotient cancel, their factor goes into the number: `5cm / 1mm` is `50`, `1s / 1ms` is `1000`, `1.5ms / 1us` is
`1500`. Two `int`s stay an `int` when the factor is a whole number or one divided by one (`1ms / 1s` is `0`, like `1 / 1000`).

## Units in declarations

A unit after the name (`int length : mm`) or at the type (`float:m width`) fixes the unit of everything that is stored there:

- A value of the same dimension is **converted** when it is stored: `int a : mm = 2m` holds `2000mm`.
- A value of another dimension or without unit is reported (`TC006`) and throws an `UnitMismatchException` at run time.
- `: any` accepts every unit unchanged; `: any m` accepts every unit of the dimension of `m` without converting it.
- A declaration **without** a unit takes the unit of its initializer: after `int e = 5mm`, `e = 2cm` holds `20mm`. Without an initializer (or with a
  number without unit) it is unitless. `var` is free: `var x = 5mm` and later `x = 3s` is allowed.
- The compiler remembers the unit of the last value of a `var` and of an `any` variable. It reports a wrong unit where it knows it (`TC006`).
- The return type of a method, a property and a [lambda type](12-lambdas.md#lambda-types) can have a unit too: `float:m Length()` and `float:m lambda<int>`
  convert their result into metres.

An **array** with a unit (`float:km/h speeds[]`, `float speeds[] : km/h`, `int sizes[3] : mm`, a parameter `float v[] : m`, a field, a return
type `float:cm[] Sizes()`) fixes the unit of its elements: the elements of an initializer or of an array stored there are converted (where they
are - the array is the same), and so is every element stored through the name (`speeds[i] = 5m / 1s`, also `+=` and inner arrays of `float:m
grid[][]`). An element of another dimension is a `UnitMismatchException`, and `TC006` where the type checker knows the unit. An array declared
without a unit says nothing about its elements. With `: any` (`int a[] : any = [2cm, 3kg]`) every element keeps its unit. A `List` takes a unit at its type argument: `new List<float : cm>()`.

```fire
float:km/h speeds[] = [36m / 1s, 10km / 1h]
speeds[1] = 5m / 1s
print(speeds[0] + " " + speeds[1])     // 129.6km/h 18km/h
```

A declaration can also name a **combined unit**: units joined by `*` and `/`, each with an optional power - `m/s`, `km/h`, `m/s^2`, `kg*m/s^2`,
`m^2`. Everything after a `/` divides. It may stand after the name (`float v : m/s`) or at the type (`float:m/s v`), also at the return type of a
method or a property (`float:km/h Speed()`): the returned value is converted and checked like a value stored in a variable of that unit.

```fire
float speed : km/h = 10m / 1s
print(speed)                    // 36km/h
float g : m/s^2 = 9.81m / 1s / 1s
print(g)                        // 9.81m/s^2
float area : m^2 = 2m * 3m
print(area)                     // 6m^2

class Run {
    float:m dist
    float:s time
    construct(float:km d, float:min t) { dist = d; time = t }
    public float:km/h Speed() { return dist / time }
}
print(new Run(10km, 48min).Speed())   // 12.5km/h
```

```fire error TC006
any u = 3
var numbers = new List<int>()
numbers.Add(u)                  // 3 has no unit
u = 5cm
try {
    numbers.Add(u)              // TC006: the list takes numbers without a unit
} catch (UnitMismatchException e) {
    print(e.Message)            // Expected unit 'unitless', got: cm.
}
```

```fire
int a : mm = 2m
print(a)                        // 2000mm
int e = 5mm
e = 2cm
print(e)                        // 20mm
float len : any m = 3km
print(len)                      // 3km

class Board {
    public float:mm ThicknessMm
    construct(float t : mm) { this.ThicknessMm = t }
    public float:cm Thickness() { return this.ThicknessMm }
}
var board = new Board(0.02m)
print(board.ThicknessMm)          // 20mm
print(board.Thickness())        // 2cm
```

## The target unit of an operation (advanced)

When one operand asks for automatic conversion with `:` (no unit after it), the **other** operand decides the unit; when both operands ask for it, the
result is unitless. `!` asks for the type the same way, `:!` for both:

```fire error TC007
float b = 2km
int a = 500m
var c = b + a:!         // b decides: 2.5km (a is converted, and to float with !) - c is a float in km
print(c)
print(a: + b)           // 2km - a stays an int: 500m is 0km, rounded (the compiler warns: TC007)
print(b: + a:)          // 2500 - both ask: no unit
float:km d = a:!        // the declaration decides: 0.5km
print(d)
int i = 2.6!            // 3 - like 2.6!int
print(i)
```

- The operand that asks for nothing is the **anchor**. Where the compiler knows its type and unit, the conversion is fixed when compiling and the
  result has a type (`var c = b + a:!` needs no declared type); next to an `any` it is decided at run time, with the same result.
- A value that goes to a **declaration** - a typed variable, field, parameter, return value - takes the declared type (`int`, `float`, `char`,
  `word`) and the declared unit: `float:km d = a:!`, `area.Resize(w:!)`, `return x:!`. A declaration without a unit, a `string`, a class or `any` is
  no context.
- Without a context (`var x = a:!`) the type stays and the unit is removed (`a:unitless`).
- `:` never fails: a value of another dimension gets its number in the base unit (`500m: + 2kg` is `502kg`, with the warning `TC053`). `!` next to a string or a bool converts
  nothing and throws (`TC013` where the compiler sees it).
- A whole number that leaves its dimension is the number in the base unit - whole or not (`5mm:unitless` is `0.005`, `2km:unitless` is `2000`): the
  compiler does not know which, so `int n = a:unitless` is checked at run time (`Variable 'n' is an int, not Float.` for 5mm). Declare a float for it
  (`float n = a:unitless`). The order in which `:` and `!` are written does not matter - the type is always converted first, also with parentheses.
- As an argument write `F(a:)`, `F(a:!)`, `F(a:!, b)`; `F(size: 2)` with a value after the colon is a [named argument](08-classes.md#parameters).
  That holds only at the **start** of an argument: `F(a: -b)` and `F(x, a: - b)` name the parameter `a`, while `F(1 + a: - b)`, `F(g(a:) - b)` and
  `F((a: - b))` are expressions with the conversion `a:` (see [Operators](03-operators.md)).

A chain `a + b + c` is calculated from left to right: `(a + b) + c`, and the rule applies at every step.

## Exercises

1. Compute the speed of a runner who runs `10km` in `48min` - in `m/s` and in `km/h`.
2. Write a method `float:mm Perimeter(float w : mm, float h : mm)` and call it with `2cm` and `0.5m`.
3. What is the difference between `150cm:m` and `150cm::m`? Print both.
4. Catch the error of `1m + 1s` and print its message.
5. Store file sizes with `B` and `kB` and add them. In which unit is the result?
6. Declare `Yard` (`yd`, 3 feet) on top of `Foot` and print a 100m run in yards.
