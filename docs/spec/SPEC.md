# fire – Language Specification

The rules of the language as the compiler checks them and as the VM and a native build run them. For learning it, read [The language](../language/01-basics.md).

Multithreading (`fire`/`taking`/`handover`/`with`/`sync`/`leave`/`terminate`/
`catch threads`/`catch terminate`/actors) is deliberately NOT part of this
document – see [THREADING_DESIGN](THREADING_DESIGN.md) for it.

## 0. Statement separation

Two statements must be separated by a `;` **or** a line break – if both are missing, that is a parse error (instead of silent misbehavior in which the parser ambiguously keeps reading across a line). The end of a block (`}`) and the end of the file also count as a valid termination, which allows one-line blocks such as `{ return x }`.

Consequence for the parser: every "optional keep reading" decision (binary operators, assignment `=`, the postfix chain including the coercion suffixes `:`/`!`) stops at a line break instead of greedily reaching into the next line. This does not apply inside an open `(` or `[` – multi-line function calls, argument lists and conditions work as usual, because the bracket makes it clear anyway that the expression continues. An expression can still span several lines if the operator is at the **end** of the first line (`var x = a +\n    b`), since parsing the right operand after an already consumed operator is no longer an "optional keep reading" but is mandatory. The same for a token that cannot start a statement at the **start** of the next line: `.`, `?.`, `??.`, the binary operators `+ - / % ^ | == != < <= > >= && || and or ??`, the `?` of a condition and the binding `on` of a lambda (4.2) continue the expression of the line before (`Parser.ContinuesAtLineStart`) - fluent chains (`list\n    .Where(...)\n    .Count`), `var h = func () => { ... }\n    on dog`. Not so `++`/`--`, `*` (a write through a pointer `*p = 1`), `&`, `!`, `~`, `(`, `[`, `#` and the assignments: they start a statement. A line that starts with a unary `-`/`+` therefore belongs to the statement before. In the body of a `with` block a `.` at the start of a line is the member of the block (`.x = 10`), a new statement.

**Explicit continuation with `_`:** If a lone `_` is the last "word" of a line (optionally followed by a line comment), the following line break is not counted as a statement separator – the next line continues the current statement as if there were no line break. The `_` itself produces no token (it is swallowed by the lexer) and in every other position remains a perfectly normal, valid identifier (e.g. as a variable name).

```
var x = a _
    + b + c    // one statement, even without '(' and without a trailing operator

var _ = foo()  // '_' here is a perfectly normal identifier, not a continuation
```

```
var a = 1
var b = 2          // ok: the line break separates

var c = 1; var d = 2   // ok: the semicolon separates

var e = 1 var f = 2    // ERROR: neither ';' nor a line break
```

## 1. Basic types

`bool`, `int`, `float`, `char`, `string`, `class`, `undefined`

- `bool`, `char`, `string` are value types (copied on assignment) and carry no unit.
- `int`, `float`, `undefined` additionally carry a **unit** (see section 3). If it is missing, the default is `unitless`.
- **Numbers widen implicitly and narrow only by a cast** ([TYPING](TYPING.md) 4.2): `byte`, `int[N]` and `char` go into
  `int`, `int` into `float`, a narrower width into a wider one; everything else - `int` into `byte`/`int[8]`/`char`, `float` into `int`, `word` ↔
  `int` - needs `x!T` (converts and throws the `OverflowException` when the value does not fit) or `x$T` (cuts), unless the compiler proves the
  value fits (a literal in range, `n & 0xFF`); details in 3.1 and 8.2.
- `class` references an object instance (reference type, subject to the ownership model, see section 2). As a declared type it also takes an array
  and a buffer - not a string, a number, a `char`, a `bool` or a lambda (a string into `class` is an error: [TYPING](TYPING.md) 2); `is of class` is
  the same test: true for an object, an array and a buffer.
- A **parameter or field declared `int`, `float` or `bool`** holds a value of that kind or `undefined`, checked at run time on every assignment and call
  (also from dynamic code): a whole number for a `float` is converted to a float, another kind is an `ArgumentException`, and a number declared without a
  unit and without an initializer (or with a plain number as initializer) is converted into `unitless` (another dimension: `UnitMismatchException`); a
  declaration with a unit converts into it, `: any` takes every unit, one whose initializer carries a unit takes that unit.
- A **parameter or field declared with a class** (`Point p`) holds `undefined` or an object of that class or of a class derived from it, checked the same
  way (`ArgumentException`: `Parameter 'p' is of type Point, not String.`); likewise an interface (`IEnumerable` also takes arrays, buffers and strings) and a
  type parameter (checked against the type argument: an object keeps those of its `new`, a call of a generic method those the type checker found,
  a lambda made in generic code those it uses - `new Box<int>()` takes only ints, a whole number for `Box<float>` becomes a float,
  `Parameter 'v' is of type T (int), not String.`). A number type argument is what the same declaration means: `Box<int>` holds ints without a unit
  (`UnitMismatchException` for `5cm`), `Box<int : cm>` ints converted into cm, `Box<int : any m>` lengths in their own unit, `Box<int : any>` ints
  in any unit. A type argument found for a generic method from a value carries that value's unit (`Max(5cm, 3cm)`: `int : cm`), at run time where the type checker does not know it (5.8). Without a known
  type argument that is `any` (`new Box<any>()`) a type parameter is checked by its `where` conditions (`is of`, `is in`) and not at all without them;
  `any` and `class` are not checked.
- A **declaration `string`** (a variable, a field, a static field, a property, a parameter, a return value, an element of `string a[]`, a type parameter
  whose type argument is `string`) holds a string or `undefined`: any other value is converted into its text, `x.ToString()` - the text `"" + x`
  gives (a number with its unit, `True`/`False`, the name of an enum's member, `<array>`; an object its own `ToString()`, run at that place in VM and
  native code - an exception it throws propagates -, otherwise `<object Name>`; a byte buffer its bytes as characters). `undefined` stays undefined
  (`defined string`: the `ArgumentException`). A value the type checker knows to be a string is not checked (no instruction); a parameter that every
  call of the program gives a string is not checked either (derived like `defined`, 8.10b). Strict mode reports a value that is certainly no string
  as the warning `TC034`; a number, a char or a bool passed to a `string` parameter (an argument, an indexer, an operator, a setter, a typed lambda, a
  default value) is the warning `TC037` in both modes. DECISIONS D14. **Not inside an array literal, and not for a whole array** (DECISIONS Nachtrag 22.12.2026 (5): "Ich bin da auch für die strenge Variante"): a literal whose target is an array of `string` holds only strings -
  `string s[] = [true]`, `string s[] = [1, 2]` are `TC001` (an argument `TC002`), in lax and strict mode ("... its element 0 (1) is no string - a literal
  takes only values of its element type; 'copy!string[] [...]' converts the elements to their text"), and an array without an element type that is typed
  as a `string[]` at run time (`string s[] = anyValue`) must hold strings ("An element of an array of string must be a string (or undefined), not Int -
  element 0 of the array; 'copy!string[] x' converts the elements to their text."). The copy-cast converts (`copy!string[] [1, 2]`, 2.4); a single
  element stored later (`s[0] = 5`) is converted as before.
- **Every value but `undefined` has `ToString()`**, and every object (a class without one gives `<object Name>`); it is the text of `"" + x`, except
  for a byte buffer (`ToString()` decodes it, `"" + buffer` is `<buffer n bytes>`).
- A **local variable** declared with int/float/bool, a class, an interface or a type parameter holds the same: a value the type checker cannot
  prove for it (from `any`, `class`, a cast; a conflict it reports as a warning in lax mode stays unchecked; a value of a known wrong type is a compile error, see "Type checking" below) is checked when it is assigned (`ArgumentException`: `Variable 'x' is an int, not String.`). Unlike a
  parameter or a field, a local takes the unit of its value (SPEC 3.5).

```
var x = 1;              // int, unitless
var y = 2mm;             // int, unit mm
var z = undefined : kg;  // undefined, unit kg
```

### 1.1 Operators (arithmetic, bitwise) & precedence

From loose (far up) to tightly binding (far down):

```
||                        logical or
&&                        logical and
|                         bitwise or     (int only)
#                         bitwise exclusive or (int only - NOT '^', that is exponentiation)
&                         bitwise and      (int only)
== != ##                  equality (`##` is a synonym for `!=`)
< <= > >=                 comparison
..                        range (int only): `1..5` is [1, 2, 3, 4, 5], `5..1` counts down
<< >> >>>                 bit shift operators (int and word only; >>> the logical shift right)
+ -                       addition/subtraction
* / %                     multiplication/division/modulo
^                         exponentiation       (right-associative, NOT bitwise XOR)
- ! ~ * &                 unary (sign/negation/bit inversion/dereference/address-of)
```

Looser than all of these are, from loose to tight: the assignment, `? :`, `??` and **`catch` in front of an expression** (7.7): `catch a + b ?? 0` is
`(catch (a + b)) ?? 0`.

**Special case `^` and unary operators** (Python's `**` convention, not
"unary always binds tightest"): a sign IN FRONT OF the whole power
binds LESS tightly than `^` itself - `-2^2` is `-(2^2) = -4`, not
`(-2)^2 = 4`. The EXPONENT (right of `^`), on the other hand, may simply
start with a unary operator without needing parentheses - `2^-2`
is `0.25`, neither rejected nor `-4`.

`+`/`-`/`*`/`/`/`%` work on `int`/`float` (see section 3 for the
interplay with units), and `+` additionally for string
concatenation (as soon as one side is a `string`, the other is appended via
its normal `ToString()` representation). `^` (exponentiation) also accepts
`int`/`float` with two variants: two `int`s give the **int power** (`2 ^ 10` is `1024`, an `int`; it wraps like `*`; a negative exponent gives what `/` of
ints gives - `2 ^ -1` is `0`, `1 ^ -n` is `1`, `(-1) ^ -n` is `±1`, `0 ^ -1` a `DivideByZeroException`), a `float` operand the float power. When the
**target is a float** - a variable, field, parameter or return value declared `float`, also through `+ - * / %`, a sign and the branches of `?:` -
the float variant wins also for two ints: `float f = 2 ^ -1` is `0.5`, `float g = 2 ^ 3 / 3` is `2.666…` (the type checker marks it, OpCode.PowerFloat).
The type of an expression never depends on a value: `int ^ int` is an `int` wherever the target is not a float. A `word` to an int power stays a `word`,
and a negative exponent gives it what it gives an int: `2!word ^ -1` is `0`, `1!word ^ -1` is `1`, `0!word ^ -1` a `DivideByZeroException`; where the target is a
float the float power is taken here too.

**Which operands the built-in operators take** (DECISIONS Nachtrag 14.12.2026 (4)). Arithmetic (`+ - * / % ^`) and the order (`< <= > >=`) take
numbers: `int`, `float`, `word`, an enum value (its number) and a **`char`, which is its code** - an `int`: `'a' + 1` is `98` (an `int`; `('a' + 1)!char`
is `'b'`), `c - 'a'`, `c * 2` and `c ^ 2` are ints, `c * 1.5` a float, `w + c` a word, `c < 100` compares the code, and so does `c == 97` (as `1 == 1.0`
compares the numbers); the bit operators (`& | # << >> >>>`) take `int`, `word`, an enum value and a `char` (not a `float`). A **`bool` is no number**:
`true * -1` is written `true!int * -1` (`b!int` is 1 for `true`, 0 for `false`; the result is an `int`), as `int x = true` is an error. A **`string`**
joins with `+` (on either side, with any value: `"n" + 1`, `1 + "n"`, `'a' + "b"`) and compares with another string by `<`, `<=`, `>`, `>=` (ordinal);
every other operator takes no string. An array, a buffer and a lambda take part in no arithmetic, order or bit operation (only in the `+` of a string).
Where the type checker knows the types of both operands, an operand the operator does not take is the compile error `TC002`, in lax mode too (`The
built-in operator '-' takes no string ('string' - 'int') - only '+' joins texts`, `The built-in operator '*' takes no bool ('bool' * 'int') - write
'b!int' for its number (true is 1, false 0)`, `&`/`|`/`#` of two bools: write `&&`/`||`/`!=`; `The built-in operator '&' takes no float ...`); where
the values decide (`any`) it is the run time's `ArgumentException` (`Type String is not numeric.`, `'&' expects int, not Bool.`), in the VM and in
native code alike. Not judged by these rules: `==`/`!=` (below), `&&`/`||` (below), `??`, an object (its class's operators, 5.11) and `undefined`.
An operand of type `any` to an arithmetic, order or bit operator is not reported - like an argument of type `any` to a method with several overloads
(5.4.3), the value chooses at run time.

**Equality of two kinds that are never equal** (DECISIONS Nachtrag 14.12.2026 (5)). For `==` and `!=` the built-in values are of five kinds: a
**number** (`int`, `float`, `word`, a `char` - its code - and an enum value: they compare by their numbers, `1 == 1.0`, `c == 97`, `Color.Red == 0`),
a **`bool`**, a **`string`**, an **array** (a byte buffer too) and a **lambda**. Two values of two different kinds are never equal, and the result of
comparing them is not defined: **`undefined`** - for `==` and for `!=` alike (`"1" == 1`, `true == 1`, `"x" != [1]`, `'a' == "a"`, `1.5 == true`),
in the VM, in native code and in the debugger's expressions. Used as a condition (`if ("1" == 1)`, `while`, `?:`, `!`, `&&`/`||`) it is what
every condition `undefined` is (5.10.1): no `then` - the `else`, or the `undefined` branch of the `if`. Not affected: `undefined` on either side
(`x == undefined` is the test for undefined, `false` for a value), an object (its class's `operator==` decides - 5.11 -, otherwise its identity:
`false` against a value of another kind, as before), a pointer, two values of one kind. An object against a number, a bool or a string is `TC043` as
well where the types say that it cannot be equal: its class has no `operator==`, or one that takes only objects of a class (`return (o is of T) && ...`,
as `TimeSpan`: `later - start == 1s` - write `TimeSpan.Of(1s)`), or the object is on the right (`1s == span`: the left operand decides). The result
stays `false`, for `!=` `true`. Where the type checker knows the types of both operands
such a comparison is the warning `TC043`, in lax and in strict mode (`'string' == 'int' is undefined at run time, not false: a string and a number
are never equal - ...`); its type is then a `bool` that may be undefined (it goes into a `bool`, not into a `defined bool`). An equality the
checker knows can meet no two such kinds (two operands of one kind, or an object or `undefined` on one side) is a `defined bool`. The **cases of a
`switch`** compare with `==` but take no `undefined`: a case of another kind than the value does not match (`switch (x) { case "1": ... case 1: ...
}` over an `any` takes the case of the value's kind) - where the types are known that is `TC043` too ("The case never matches: ..."). A `!=`
(or `!(a == b)`) of a value of type `any` and one of the five kinds *may* be such a comparison: `TC043` as well, in its own words (`'any' != 'int'
may be undefined at run time, not true: ...`; not for `==` - 5.10.1).

**`&&` and `||` take only bools** (DECISIONS Nachtrag 14.12.2026 (5)): an operand whose type the checker knows and that is no `bool` - a number, a
string, an object, an array, a lambda, `undefined` - is the compile error `TC002`, in lax mode too (`The built-in operator '&&' takes only bools
('int' && 'bool') - write 'n != 0'`; for a string `s != ""`, for an object, an array or a lambda `o != undefined`); at run time it is the
`ArgumentException` of a condition. `undefined` is no error there: `&&`, `||` and `!` are three-valued (5.10.1). The result of `&&` and `||` is therefore always a `bool` or `undefined`: with `any five = 5` in lax mode
`true && five` and `false || five` throw "A condition must be a bool, not Int.", as `if (five)` does - the 5 never comes through; an operand that is not
evaluated (`false && five`) is not checked (DECISIONS Nachtrag 25.12.2026 (11)). An operand of type `any` is what a single method says of an argument of type `any` (5.4.3): a warning in lax
mode, an error in strict mode (`TC001`, "... to an operand of '&&' of type 'bool' without a cast - write 'x!bool' ..."). The same rule holds for
**the operand of `!` and every condition** (`if`, also with an `undefined` branch, `while`, `for`, `do ... while`, `?:`; DECISIONS Nachtrag
14.12.2026 (5) E): a known type that is no `bool` is `TC002`, in lax mode too (`A condition must be a 'bool', not 'int' - write 'n != 0'`, `The
built-in operator '!' takes only a bool ('int') - write 'n == 0'`), at run time the `ArgumentException` ("A condition must be a bool, not Int.",
"'!' (negation) expects bool, not Int."); one of type `any` is `TC001` (a warning in lax mode, an error in strict mode); a `bool` that may be
undefined and `undefined` itself are no error (5.10.1).

`&`/`|`/`#`/`<<`/`>>` (bitwise operators, including the unary `~`)
accept **only** `int` (and `word`, an enum value and a `char` - its code: `~'a'` is `-98`, `-'a'` is `-97`, both ints) - a compile error for a `float`/
other types whose type is known (above), a run-time error otherwise. The right operand of `<<`/`>>` (the shift distance) is
deliberately exempt from any unit check (a pure count), and the
result takes over the unit of the left operand unchanged; `&`/`|`/
`#`, on the other hand, require the same unit on both sides, like `+`/`-`/`%`.

**Important:** `<<`/`>>` are deliberately NOT recognized by the lexer as separate two-
character tokens (unlike e.g. `==`), but are only combined by the parser from
two consecutive `<`/`>` tokens - for the lexer `<`/`>` always remain single characters (except `<=`/`>=`), because `>` also serves to
close a generic type argument list, even arbitrarily deeply
NESTED (`new Box<Box<int>>()`, see section 5.8) - a lexer
that greedily merged `>>` into a shift operator token would
break that. Since type argument lists run through their own, completely separate parser
methods (never through the normal expression precedence chain), there is
no conflict anyway.

**`>>>`** is the logical shift right (three `>`, joined by the parser like `>>`): an `int` is shifted as the unsigned number of its width (that of the
program's int: 64, 32/16 with `#intwidth`; of an `int[N]` its N, 1.1a), zeros come in at the top; the count is taken `& 63`,
a count of the width or more gives 0. On a `word` it is `>>`. A class can overload it (`operator>>>`). VM: Value.ShiftRightLogical, natively `ushr` /
`FIRE_SCALAR_USHR`. The bit functions of the prelude class `Bits` and the typed reads and writes of byte buffers: docs/language/03-operators.md "Bit
functions", 07-arrays-and-lists.md "Reading and writing numbers".

#### 1.1a Bits are raw

(Owner, 27.12.2026.) A **hexadecimal or binary literal is a bit pattern**, a decimal literal a number. A pattern fits an `int[N]` - and the plain `int` of a program with `#intwidth 32`
or `16` - when its bits fit in N bits: `int[32] c = 0xFF202020` is the number `-14671840`, `int[8] b = 0xFF` is `-1`. That holds for variables, fields, properties, default values, arguments,
returned values, elements (of `new List<int[32]>([0xFF202020])` too), the index of a class (`d[0xFF202020]`), a `case`, `x!int[N]` and the members of the markup. Too many bits are the error `TC001` to `TC003` (`0x55FF102030 has 39
bits, an 'int[32]' holds 32`), and so is a decimal literal out of range (`int[32] c = 4280295456`). Where nothing narrower is wanted the pattern is the number it always was: `int x =
0xFF202020` with 64 bits, `byte b = 0xFF`, `int[64] w = 0xFFFFFFFF` (4294967295 in every program).

`&`, `|`, `#`, `~`, `<<`, `>>>` and their assignments work **on the raw bits, in the width of their operands**:

* A literal beside an `int[N]` takes its width when it fits - as a pattern, or as a decimal number in range: `c & 0xFF000000`, `c # 0xFFFFFFFF`, `b & ~1`, and with `==` and `!=`
  `c == 0xFF202020`. So does a pattern in the other branch of `dark ? c : 0xFF202020` and `c ?? 0xFF202020`. A mask as wide as the number (`b & 0xFF` of an `int[8]`, `s & 0xFFFF` of an `int[16]`) keeps
  its plain meaning: the bits as a number without a sign, an `int`.
* The result has the width of the operands: `c & 0xFF000000` and `~c` are an `int[32]`. Of two different widths the narrower operand gets **zeros** above its bits, and the result has the
  wider width: `x & m` with `int[8] m = -1` is `x & 0xFF`. An `int[N]` beside a `word` too, in every program; a plain `int` of `#intwidth 32` or `16` beside an `int[64]` or a wider `word` too.
* A shift has the width of its left operand: `c >>> 24` of `0xFF202020` is `255`, `c << 8` loses the upper 8 bits.
* `>>` is the arithmetic shift: it keeps the sign (`-8 >> 1` is `-4`).
* `<`, `>`, `<=`, `>=`, `==` and `!=` of two values and all arithmetic work on the number, not on its bits: `c < 0` is true for `0xFF202020`, and `c + 0xFF000000` adds 4278190080.
* A `byte`, a `char` and an enum value are numbers without a sign. Beside a wider `int[N]` a byte takes that width; `b << 8`, `~b` and two bytes compute in the program's `int`, so that
  `data[i] << 8 | data[i + 1]` keeps its value.

The width comes from the **declared type** - a variable, a field, an element, a result, a cast that is an operand itself (`x$int[32] >>> 24`). It is not in the value: an `int[8]`, `int[16]` or
`int[32]` in an `any` is an `int` like any other, so `z >>> 24` of an `any z` shifts the program's width and `z == 0xFF202020` compares with 4280295456 (a value *wider* than the program's
`int` does carry its width). Read it into an `int[32]` first. The same is true of the variable in `var v = x$int[32]`, which is an `int`.

**Compound assignment**: `a += b`, `-=`, `*=`, `/=`, `%=`, `^=` (power), `&=`, `|=`, `#=` (xor), `<<=`, `>>=` and `>>>=` mean `a = a op b` (the right side is
the whole expression to the right: `a *= b + c` is `a = a * (b + c)`; the operators are right-associative like `=`; `+=` also appends to a string; units work as
in `a = a + b`). The target is evaluated twice, so it must not have effects of its own: a name, a member (`c.n += 1`) or an element whose operands are names,
members, literals and operators (`arr[i + 1] *= 5`) is fine, a call, `++`/`--` or an assignment in the target is the error `E3159` (write the assignment out).
**The result must fit** ([TYPING](TYPING.md) 4.2.2): `+=`, `-=`, `*=`, `/=`, `^=`, `++` and `--` whose result does not fit the target - `byte`, `word`, `int[N]`,
`int` (the program's width) - throw an `OverflowException` (`260 does not fit 'byte' (0 to 255) - ...`, `9223372036854775807 + 1 does not fit 'int' (...) - 'x$ += y'
cuts it.`), for a variable, a field, a static field, a property, an element, a captured variable, a `ref` and a pointer; the target keeps its old value. The operation counts,
not only the store: `i += 1` at the largest `int` throws, `i + 1` still wraps silently, a `float` still gives `Infinity`. The bit operators and shifts (`&=`, `|=`, `#=`, `<<=`,
`>>=`, `>>>=`) work on bit patterns and cut as before. A negative int beside a `word` counts with its sign (`w += -1` is `w -= 1`).
**A cast on the left** applies to the result: `b! = x` is `b = x!`, `b! += x` is `b = (b + x)!`, `b$ = x` and `b$ += x` cut, `b$++` and `b!++` too. `!` takes every declared type of a
target (numbers, enums, classes, arrays), `$` numbers, `word` and `char` (`TC051` otherwise). The target is evaluated once in `x$ = v`; the sign touches the target and a space or the
operator follows it: `b!=1` is the comparison, and a comparison that is a statement of its own is the error `E3215`. As a condition `if (b! = 4)` is an assignment (`TC009`).
**`++`/`--` on an enum** go to the entry with the next higher or lower number, whatever the order of the declaration (two names of one number are one entry, a value without an entry goes to
the next one above or below it); behind the last there is an `OverflowException`. On a `char` they go to the next or previous character. The type stays. `c += 1` on an enum stays `TC001`.
A loop counter that provably stays below its limit (`for (int i = 0; i < n; i++)`) has no check. Feature level 15 (`Overflows`, [BYTECODE](BYTECODE.md#formatversion-und-feature-stufe)).
`<<=`, `>>=` and `>>>=` are the only shift tokens the lexer knows (`<<` and `>>` stay two single characters, see above, since `>>=` can never close a type argument list).

**Loops**: the initialiser of a `for` is a declaration with `var` or with a type (`for (int i = 0; i < n; i++)`, `for (float x = 0.5; ...)`) or an expression; `foreach (x in list)` can also be written
`foreach (var x in list)`. The loop variable has the type of the elements; over a `List<T>` or an `IEnumerable<T>` it is checked at run time like `T x = element` (5.8).

**Number literals in binary/hexadecimal notation**: `0b`/`0x` prefix
(upper or lower case of both letters allowed), e.g. `0b01101100`,
`0xFFCC8080` - always `int`, never `float` (no fraction/exponent for a
bit pattern notation; what fits where: 1.1a). They support the same unit suffix as a
normal number literal (`0xFFmm`). Since the language already has a base unit
`b`/`B` (bit, with SI prefixes), `0b`/`0x` is only read as a radix
prefix if DIRECTLY after it at least one digit valid for the respective
radix follows - `0b` without a following valid binary digit
therefore still means "the number `0` with unit suffix `b`" (zero bits), not a
lexer error.

## 2. Ownership model

Every object instance (`class`) has **exactly one owner**: either a scope (block/function/global) or another object instance.
**Arrays and byte buffers** (`new int[n]`, `[1, 2]`, `new byte[n]`) are part of the model as well (2.5): they also have exactly one owner, but they own nothing themselves
(the elements of an array do not change their owner). Strings and the basic types are plain values and have no owner.

### 2.1 Initial owner: the first slot a value lands in

**One rule for everything that is created:** an **unclaimed** value belongs to the owner of the **first slot it lands in**. Unclaimed - recognizable at the
expression itself, before it runs - are:

- `new X(...)`, an array literal (`[1, 2]`), `new int[n]`, `new byte[n]`, `copy x` / `flat x`;
- the **result of a call** (a method, a function, a property getter, a native) - when it arrives by the return rule (2.3), i.e. the callee handed it over;
  a value the callee returns that belongs to somebody else (an object, the caller, the global scope) is not unclaimed and stays where it is;
- `c ? E1 : E2` and `(E)` pass on whatever the chosen operand is.

Until a slot claims it, an unclaimed value belongs to the **statement temporaries** of the current scope. The slot that claims it, and so its owner:

| Slot | Owner |
| --- | --- |
| `var v = E` | the current scope (the block that declares `v`) |
| `v = E`, `v` a variable of an outer block | the scope that **declares** `v` (not the current block, not the function scope) |
| `g = E`, `g` a global variable | the global scope |
| `obj.f = E`, a field (also `this.f`, a bare field name in a class, a field initializer) | the object `obj` |
| `arr[i] = E`, an element of an array literal (`[new A(), Make()]`) | the **array** `arr` (an array can own objects and arrays, 2.5) |
| `f(E)`, `obj.M(E)`, `new X(E)`, `base(E)`, a lambda call; a default value of a parameter | the scope of the **called** method (the call); it dies when the call ends, after the callee's own locals, unless the callee keeps it (`TakeTo`, `take`, a field of an object it keeps, `return`) |
| `obj.Prop = E`, a property | the **setter call**, see "Setters" below |
| `return E` | the target of the call expression at the caller: ownership is handed on, `var v = F()` gives it to the scope of `v`, `obj.f = F()` to `obj`, `arr[i] = F()` to the array, `f(F())` to the call of `f`, `return F()` on to the next caller |
| `fire M(E)`, a message to an actor `a.M(E)` | see 2.4 and THREADING_DESIGN.md: the message (a thread) |
| no slot: `F();`, `print(new X())` (a native has no call scope), an object made only to call a method on it | the statement temporaries: it is **destroyed at the end of the statement** |

- **Chains:** in `a = b = E` the inner assignment claims: `b` owns, `a` only refers to it (the value of an assignment expression is not unclaimed).
- **Values held by the statement temporaries count as unclaimed.** `var b = new Builder().With(1).With(2)` - `With` returns `this`: the builder belongs to
  the temporaries (it was made in this statement, nobody claimed it yet), so the result of the last `With` is unclaimed and `b` claims it. The same holds for
  a getter or method that returns an object of the temporaries. It also holds for what hangs on a temporary object: `var m = Type.Of(c).Find("radius")` -
  the member belongs to the type, which is a temporary; `m` takes it out of the type (with what hangs on it) before the type dies at the end of the statement.
- **Inner arrays:** an array made in one expression together with inner arrays (`new int[3][4]`, `[[1, 2], [3]]`) owns them: they live and die with the
  outer one.
- **Lambda values** follow the same rule (a field: the object, otherwise as above). The `on` binding (4.2) does not change the owner. A lambda owns nothing
  itself: what it captured (4.2.1) and is unclaimed goes to the slot of the lambda - the holder of a field, the scope of a variable.
- **The end of a statement:** an expression statement, a declaration, an assignment, `return`/`throw` (their value goes on first), `delete`; the condition of
  `if`/`while`/`do`/`for` and the subject of `switch` after they are evaluated; the collection of `foreach` and the value of `with` at the end of the loop / the
  block (`foreach (x in F())`: what `F` returned dies when the loop ends - keep it in a variable if its elements should outlive the loop). A thrown object is claimed by the throw (it travels with the exception) and belongs to the `catch` variable when it is caught: to the scope of its handler, which ends - and with it the exception, destructor and all - when the handler is left (7.6). A `finally` block that is left by its own `return` or `throw` while an exception (or a returned object) passes through it destroys that value with its scope (7.6).

**Assignment moves ownership up - inside the method.** `v = x` where `v` is a variable of an *outer* block and `x` is **not** unclaimed (a variable, a field
read, an element): if `x` belongs to a block between the current one and the block that declares `v` (a loop body, an `if`), it moves to the scope that
declares `v`. `keep = b` inside a loop keeps `b` alive after the loop, as long as `keep`'s block lives. It moves only upwards and never over the boundary of
the method (in the top-level code a global variable takes it into the global scope; in a method a global variable does not); over the boundary of a method a
value goes only by `return` or `take`. (Objects assigned in a loop accumulate in that scope: use `delete` or `take` for something that should not.)

**A value that is not unclaimed keeps its owner** wherever it is assigned or passed: `obj.f = tmp`, `arr[i] = tmp`, `f(tmp)` only refer to `tmp`; it still
belongs to its scope and dies with it - `take tmp` / `tmp.TakeTo(obj)` move it (2.2).

**Setters.** `obj.Prop = E` with an unclaimed `E` gives the value to the **setter call** first. The compiler decides statically, for every control-flow
path through the setter, where the setter passes it on - its **claim site**:

1. the first assignment of `value` to a **field or a property** on that path: a field gives it to that field's object (`this.f = value`,
   `this.node.child = value`), a property to the next setter call (which applies the same rule, recursively);
2. if the path has no such assignment, the first call with `value` as an argument: the value goes to that call (`Store(value)`, `list.Add(value)`), like `f(E)`.

Only the name `value` is followed (no aliases: `var v = value; this.f = v` claims nothing). A claim site that does not run on the path taken (a branch not
taken, a loop that runs zero times) claims nothing: the value is destroyed when the setter returns - there is no fallback at run time. In a loop the first pass
claims. A call is a claim site only where every path through it has no field or property assignment of `value` (a call followed, on some path, by
`this.f = value` claims nothing - the assignment does); where such a call is the only candidate on another path, the compiler warns that ownership
does not pass on there (`TC018`: the value dies with the setter on that path). A value that is not unclaimed (`obj.Prop = tmp`) keeps its owner, as before; the setter only refers to it
(it can still `take value`).

### 2.2 Ownership transfer (member functions on object instances)

**What belongs to the caller.** `try x.Take...(...)`, `try take x` and `try delete x` (2.5) act only on what belongs to the **caller** - the code they stand in - at this moment. That is one rule for all of them:

- The caller is the **running call**: a value that belongs to one of its scopes, from the innermost block to the body, with the arguments that were handed to it (given with `take`, or fresh: the result of a call, a new object) and its
  statement temporaries.
- In an **instance method** the caller is in every case also the **object** (`this`): a value that belongs to it directly. An instance method is also a constructor, a destructor, a getter or setter of an object, an operator, a method of
  `class extends X` - and a lambda bound with `on`: its `this` is the object it is bound to.
- A static method and a lambda without `on` have no object: only their own scopes count, not those of the code around the lambda. At the top level of the program the **global scope** belongs to the caller too.
- Not the caller's: what a caller further out, another object (also one that belongs to `this`: a list in a field owns its items) or, in a method, the global scope owns. One exception, the same for all of them: a statement temporary of a
  caller further out (a fresh receiver, `new X().M()`) counts as the caller's - nobody could miss it (below).

The tests of the owner (6) are narrower: `x is from this` asks the object alone, `x is from local` the scopes of the running call alone.

- `obj.TakeLocal()` – the owner becomes the **current scope** (the scope that contains the call).
- `obj.TakeUpwards()` – the owner becomes the parent scope of the current owner scope (only meaningful if the current owner is a scope).
- `obj.TakeGlobal()` – the owner becomes the global scope.
- **`take x`** - the keyword form of the transfer, valid as an **argument** of a call and on the **right of `=`** or `var a =`: `x` (an object, an array or a buffer; anything else is let through) belongs to the receiver
  from now on, **whoever owned it before** (no check, unlike `try`). `var a = b(take e, d)` is the same as `var a = b(c(), d)` with `var e = c()`: the value belongs to the **call** of `b` and dies after the
  callee's own locals unless `b` keeps it (`TakeTo`, `try x.TakeTo(this)`, return). In an assignment the receiver is the holder of the target: `obj.field = take x` / `field = take x` the object,
  `arr[i] = take x` the array (an array can own objects and arrays, 2.5), `v = take x` the scope of the variable `v`, `var a = take x` the current scope. For a native function or a built-in method, which have no call scope of their own, an argument
  `take x` goes to the current scope. A destroyed value throws a `DestroyedException`; moving it below itself is a run-time error (cycle). Anywhere else `take` is a compile error; it is a reserved word (not an identifier any more) - `Take`, `TakeTo` and the other methods are unaffected.
  `list.Add(take it)` therefore does not make the list the owner - `Add` only keeps a reference; use `it.TakeTo(list)` for that.
- **`try take x`** - the same places and receivers as `take x`, but `x` only moves if it **belongs to the caller** at this moment (above), like `try x.Take...` below. Otherwise nothing
  changes - the value keeps its owner and is still passed or assigned as a reference. A destroyed value is not taken and does not throw (unlike `take`). A function can thereby keep
  what is handed to it without stealing from the caller: `undefined Keep(Item i) { this.held = try take i }` keeps `b.Keep(new Item())` and `b.Keep(take mine)`, but leaves `b.Keep(mine)` with the caller.
  Like `take` it is allowed only as an argument of a call and on the right of `=` / `var a =`. **As a value, `a = try take x` is a `bool`**: whether the
  ownership moved (`if (this.item = try take i) { ... }`, `return this.other = try take i`) - not the value assigned, which `a` holds anyway; the type checker
  types it so and does not warn about it as a condition (TC009). `a = take x` keeps the value of an assignment. (VM: OpCode.TookResult after the store reads
  what the TryTakeTo* before it found; natively a local `took_` of the function.)
- `obj.TakeTo(other)` – the owner becomes `other` (an object instance).
- All four are built-in methods of every object instance - and of every array and buffer (`TakeTo(obj)` needs an object as the target; a class that declares a method of the same name itself takes precedence). A function can thereby keep an object that belongs to it (e.g. a copy passed as a parameter, 2.4): `param.TakeTo(this)`.
- **What travels along.** Every one of them takes a last argument of the enum `Takes` (always available): `TakeLocal(Takes.Locals)`, `TakeUpwards(Takes.Children)`, `TakeTo(obj, Takes.All)`, `TakeGlobal(Takes.This)`. Without it the mode is `Takes.This`.
  - `Takes.This` - only the object itself (what it owns goes along anyway, it is part of its tree).
  - `Takes.Children` - the object and everything it points to directly; it owns them afterwards. For an array and for everything that implements `IEnumerable` that are its **items** (an object: through its
    enumerator - `GetEnumerator`, `MoveNext`, `GetCurrent`), for any other object its fields.
  - `Takes.Locals` - like `return` (2.3): everything reachable from the object that belongs to a scope of the running call, recursively. A thing that is taken along belongs to the object that points to it
    (for an array: to the owner of the array, if that is an object, else to the array itself - an array can own objects and arrays that were taken along; they die with it), otherwise to the new owner of the object.
  - `Takes.All` - everything reachable, recursively, whoever owns it.
  
  Every thing is visited once (references can form cycles; the ownership stays a tree: what would end up below itself stays where it is). A destroyed object is never taken.
- **`try`: only the owner moves it.** `try obj.Take...(...)` (also `try obj.TakeTo(other, Takes.X)`) moves the object only if it **belongs to the caller** at this moment (above) and gives `true` if it moved it, else `false` (nothing changes). A library can thereby take what is handed to it without stealing what belongs to somebody else:
  `construct(source) { this.source = source; try source.TakeTo(this) }` keeps a stream that is only the result of a call passed straight on (`new Reader(File.Open(p))`, 2.1) and leaves a stream of the caller alone.
  What travels along (`Takes`) only moves when the object itself moved.
  **`try` takes a statement temporary too** ([IS_TEMPORARY](IS_TEMPORARY.md) 5): a value that belongs to the statement temporaries of a scope - also a
  caller's, as a fresh receiver (`[3, 1, 2].OrderBy(k)`: `try this.TakeTo(q)` in `OrderBy`) or the result of a call used as the receiver - is owned by nobody who
  could miss it and would die at the end of its statement; `try x.Take...` and `try take x` move it and give `true` (`x is temporary` is the test alone, 6).
- **Cycle protection:** `TakeTo(other)` checks whether `other` is transitively already a "descendant" (directly or indirectly owned) of `obj`. If so: run-time error instead of a cycle in the ownership tree.
- **Race with an ongoing deletion:** If `other` (the target of `TakeTo`) is itself currently in cascade deletion (its own owner was just destroyed, its `destruct()` cascade is already running), the transfer is treated as if it had happened one second *before* the start of that deletion: `obj` is also taken into the running cascade immediately and deleted along with it (including the `destruct()` call), instead of remaining behind as an orphan with a half-destroyed owner.
- Variable bindings (name → value) themselves do **not** move – only object ownership is transferable.
- **Ownership in property accessors.** In the `get` and `set` bodies of a property of an object (not in methods, not in static properties, not in a lambda
  inside the accessor) an assignment hands on what belongs to the running accessor call - an object, an array or a buffer whose owner is one of the
  accessor's scopes (a local like `var it = new Item()`, also of an inner block), and in a setter also a value that another accessor handed to it this way:
  - `this.field = it` / `field = it` - a **field of `this`**: `this` takes `it` over after the store (only the value itself, like `take`; what it owns goes along
    anyway). Only fields of `this` count: `this.node.child = it` or `other.field = it` does not move anything (decided at run time: the target object must be `this`).
  - `this.Prop = it` / `other.Prop = it` - a **property** (a setter call, of `this` or of another object): `it` goes to the setter call like `take it` - the setter
    keeps it by assigning it to a field of its object (the same rule), else it dies when the setter returns (natively: right after the setter's own locals).
  - **`return` wins in a getter:** a value that the getter's `this` took over in this call and that the getter returns (`this.cache = it; return it`, also
    `return this.cache`) goes to the caller by the return rule (2.3), not to `this`. Only the returned value itself; other values the call gave to `this` stay there.
  - An exception after the assignment does not undo it: the field keeps the object.
  - The setter's `value`: an **unclaimed** value (2.1, `obj.Prop = new X()`) belongs to the setter call and goes to its claim site - a field or a
    property of **any** object (not only of `this`), or a call (2.1, "Setters"). A value that is **not** unclaimed (an object of the caller, `obj.Prop = tmp`)
    stays with its owner and needs `take`/`TakeTo`; methods keep the rules above. An auto-property (`{ get; set; }`) is a field: its setter claims the value
    like `this.f = value`. `this.f = try take value` in a setter takes exactly the unclaimed value (and one given with `take`) and leaves the rest: the value of a property assignment is
    owned by the setter call (like an argument that is a new object), also when a probe (8.14) watches the property - the probes hear of the write with the object alive.

### 2.3 Lifetime / cascade deletion

- When an owner is destroyed (a scope when it is left, or an object when it is deleted), all objects whose owner it still is are destroyed recursively along with it (cascade). `destruct()` is called per object (see 5.3).
- **End of program, `leave` and `terminate`:** At the **normal end** of the program, on `leave` and on `terminate`, the **global scope** is released like any other
  scope when it is left: `destruct()` runs for everything it (transitively) owns, so open streams are closed. `leave` ends
  the **calling thread**, `terminate` **all threads** (can be triggered from anywhere, the gentle end for everything). The thread that calls `leave`/`terminate`
  stops **immediately** (no further statement, in every execution mode, even in the middle of a property/a destructor/an operator overload); afterwards its
  open scopes are unwound and `finally` blocks run. The main program **waits at its end for all running
  `fire` threads** (they can write back into its objects via `sync`; this also applies after `leave`/`terminate`), and only then are its globals destroyed - the
  global destructors therefore run after the end of the last thread. At its
  end a fire thread only destroys objects it created itself - copies of objects of the main program (globals snapshot, `taking`) are left untouched, so that they e.g. do not close a
  shared handle. An exception that nothing catches is reported, then the open scopes of the throw site are left (innermost first, with their destructors and `finally` blocks) and the global scope is
  released like at the normal end (7.6); the exit code is 1. As a
  safety net the host additionally closes all streams that are still open at the end (the host session of the io package: `PackageHost.Begin(...).Dispose()`). A destructor should never
  throw: an unhandled error in it ends the program (the `IO` destructors therefore swallow IO errors).
- **`return`:** If a value that belongs to one of the scopes being left (directly, or through objects that belong to them, also to their statement
  temporaries) is returned - an object, an array or a buffer -, it does not die with them: the ownership passes on **to the target of the call expression**
  at the caller (2.1: the scope of `v` in `var v = F()`, the object in `obj.f = F()`, the array in `arr[i] = F()`, the call of `f` in `f(F())`; without a
  target the caller's statement temporaries - it dies at the end of that statement), **together with everything that hangs on it and also belongs to those
  scopes** (that is `Takes.Locals`, 2.2): the elements of a returned list, the objects a returned object points to. What is taken along belongs to the object
  that points to it, so it lives and dies with it. The arguments of the call count among those scopes (an argument belongs to the call): `return new W(arg)`
  takes `arg` along. A returned **lambda** takes along what it captured from them (`return () => list.Count`). A value that belongs to someone else (an object that stays, the caller, the global scope) is not touched -
  and is not unclaimed at the caller.
- **Destroyed objects.** A destroyed object is **dead** when the destruction that destroyed it is over (the scope is left, `delete` returned): using it - a field, a method, a property - throws a catchable
  `DestroyedException`, like an array (2.5). A **declaration with a type** is a type check like `is of` (6), so storing a dead object into one throws the same `DestroyedException`: a variable, a parameter
  (also of a property setter), a field (`obj.f = x`), a return value, an element of a typed array (`Dog ds[]`, also an array typed by a type argument, `new T[n]` of a `List<Dog>`) and a parameter
  or variable of a type parameter whose type argument is a class (frozen or not) or an interface (`List<Dog>.Add(x)`). Also where the static type proves the class (`Dog d = otherDog`: a check of the generation
  only). `undefined` stays allowed where the declaration allows it; `var`, `any`, an untyped declaration and a type parameter whose type argument is not known (or `any`) take the reference as it is - only its
  use throws. A **field or a return value of a type parameter** (`T value`, `T Get()`, also when the type argument is a class) passes a dead object on: that is what a generic container keeps and hands
  out - **holding** a dead object is allowed (a field, an element, a return value of `T` take and give the reference as it is), **using** it is not (a field, a method, a property, `is of` a class,
  `!`, `throw`, printing it: the `DestroyedException`). A **parameter or a variable of `T`** whose type argument is a class (frozen or not) or an interface checks like a declaration of that class and throws
  (`List<Dog>.Add(dead)`, `T x = dead` in a `Box<Dog>`). `== undefined` of a dead object is `false` (the reference is still there; `==` compares references), `is of class` is `true`; the test that
  does not throw is `x is alive` (6).
- **Dead objects in the containers of the prelude.** An element of a `List`, a key or value of a `Dictionary`, an element of a `HashSet` that dies after it went in stays in. Lookups pass over it without
  throwing: a dead key or value equals only itself (`Equals` of an `IEquatable` is not called for it, nor with it as the argument) and a dead object looked up is found by its reference
  (`set.Remove(dead)` of a `HashSet<any>`; its `GetHashCode` is not known any more, so the table is searched) - where the parameter takes it: a parameter of a class type argument checks it
  (`HashSet<Dog>.Remove(dead)`, `Dictionary<Dog, V>.ContainsKey(dead)` are the `DestroyedException`); such a container is cleaned by keeping the living ones (`is alive`, 6). So a dead `IEquatable` key is **matched by its reference, not by `Equals`**: `dict[otherEqualKey]` does not
  find the entry of a dead key that was equal to it, and an equal key that is added is a new entry beside it. Enumerating (`foreach`, `Keys`, `Values`, the `KeyValuePair`s), `list[i]`, `dict[key]`, `RemoveAt`, `Insert`
  and growing the table move and give it **as it is** (the moves go through `__array_copy`, which does not check); using it then throws, and so does storing it into a typed declaration
  (`Dog d = list[0]`, `foreach (p in dict) { Dog k = p.Key }`). **Sorting** a `List` that holds a dead element throws the `DestroyedException` when a comparison gets it: `Sort()` compares
  with `<` (the `operator<` of the class uses it), `Sort(compare)` passes it to the comparison, whose parameters are of the type argument. The list keeps the order it had (the sort works
  in arrays of its own and puts the result back only at the end). To drop the dead ones first: a loop with `is alive` (`for (int i = list.Count - 1; i >= 0; i--) { if (!(list[i] is alive)) { list.RemoveAt(i) } }`). In `#performance` nothing is checked (2.5). While the destruction is still running (the destructors of one scope), the objects of that scope can still be used, also those that were destroyed before - the destructor of a
  writer can flush a stream that was destroyed before it. The same holds for the arrays and buffers destroyed in it (those of the scope and those of its objects, e.g. the elements of a `List`):
  they die when the destruction is over, so a destructor at the end of the program can still read a static `List`. What reaches the scope while it is destroyed (an object a destructor stores in a global variable at the end of the program;
  an exception a destructor throws and catches belongs to the scope of its handler and dies with it, 7.6) is released with it, without its destructor. A reference does not keep anything alive: what a function wants to hand out has to be returned, taken (`Take...`) or stored in an owner that lives on.

### 2.5 Arrays and buffers in the ownership model, `delete`

- An **array or buffer is destroyed** when its owner is destroyed or left (a scope is left, an object is deleted) and when `delete` is applied to it. Destroying it releases its memory (when the destruction
  it belongs to is over, 2.3: until then the destructors of the same scope still read it); nothing runs
  (there is no destructor), what it owns is destroyed with it: the inner arrays made with it (2.1) and every unclaimed value stored into one of its
  elements (`arr[i] = new X()`, `arr[i] = Make()`, `arr[i] = [1, 2]`: the array claims it, 2.1) or taken (`arr[i] = take x`). Overwriting or clearing the
  element does not destroy what the array owns - it lives as long as the array.
- **`replace target = value`** (a statement; DECISIONS D16): an assignment to a field - `this.f`, `f` in a class, `obj.f`, `Class.f`, a property - after
  which the old value is destroyed (like `delete`) when it is an object, array, buffer or lambda that the holder owns directly (`old is from obj`; a static
  field: the global scope) and the field does not hold it again. Order: the old value is read, the value is evaluated and stored with the ownership of
  `=`, then the old value is destroyed - the field never refers to a destroyed value. A value of another owner (a reference, a value taken out of the
  field by the value expression), `undefined` or a value type is just overwritten, no error. A variable as the target is the resolver error `E4080`;
  an element, a pointer and a compound assignment are parse errors (`E3165`, `E3166`). Bytecode: `GetField`/`GetStaticField` of the old value, the
  assignment, the field again, `ReplaceOld mode` (0: [old, holder, now], 1: [old, now] for a static field).
- **Using a destroyed array or buffer is an error**: reading, writing, `Length` and `foreach` throw a catchable `DestroyedException` in the execution modes Debug and Release. In `#performance` mode
  nothing is checked (the behaviour is undefined; natively that is a read of freed memory). A destroyed **object** is treated the same way (2.3): dead objects throw `DestroyedException` (a shallow copy, 2.4, may point to one),
  also when one is stored into a declaration with a type (2.3) - in `#performance` natively not (the generation is not kept), the VM checks there too (the behaviour is undefined either way).
- **References from before a `fire handover`** (THREADING_DESIGN.md section 1) are dead the same way: the handed-over value and everything reachable from it
  belong to the thread, and every other reference to them that existed before - in the sender or anywhere else, in any thread - throws the
  `DestroyedException` "Access to an object that was handed over to a thread ('fire handover')." (`an array`, `a buffer`; "Access to a destroyed object."
  once the thread has destroyed it) wherever a destroyed one throws: a field or element read or written, `Length`, a method call, `is of`/`!` a class,
  `throw`, `take`, `foreach` (`copy`/`flat`: the `ArgumentException` of a destroyed object). `==`/`!=`, `== undefined` and `is of class` are no use: they answer, and `==` compares the object (a dead reference
  equals the thread's). Only the thread's variable and the references among the moved values work. VM and native the same (the moved values get a new
  identity: a new instance in the VM, the next generation of the handle slot natively - no check is added anywhere else); not checked in `#performance`.
- **Buffers of the globals and fire threads** (THREADING_DESIGN.md 7.1): a buffer owned by the global scope or by an object or array of the globals
  is shared memory - every fire thread reads and writes its elements without a section. Bounds and destroyed-checks apply as above; destroying it is
  seen by every thread (the next access throws `DestroyedException`), and its memory is never freed or reused while a thread may still be inside an
  access (Debug and Release; natively without the GIL by deferring the free). Order, atomicity (a `word` may be torn) and visibility between
  threads are not guaranteed; a synchronising operation (`sync global`, `sync globals`, a channel, an actor message, `Completion`, thread start and
  end) makes earlier writes visible.
- **Debug warning for references that outlive their object**: in Debug mode the VM notes when a field or an array element is given an object that belongs to a scope (a local, an
  argument passed with `take`, or something they own). When that object is destroyed while a holder that lives on still points to it, a warning is printed (once per place):
  `warning (line N): an Item is destroyed at the end of the call it belonged to, but the field 'last' of a Shelf still points to it (...)`. Release, Performance and native programs do not check.
- A reference does not keep anything alive: `this.items = tmp` does **not** move `tmp` to the object - `tmp` is not unclaimed (2.1), it still belongs to the
  scope and dies with it. The owner has to be changed explicitly: `this.items = take tmp`, `tmp.TakeTo(this)`. An assignment to a variable of an outer block moves
  it up to the block that declares the variable (2.1).
- **`delete expression`** destroys an object, an array or a buffer at once and detaches it from its owner: for an object the destructor runs and everything it owns is destroyed (2.3), exactly as if its owner
  had been left. Variables that still refer to it see a destroyed object (see above). `delete` on anything else is a run-time error. `delete` is a word only in front of a name on the same line.
- **`try delete expression`** deletes only what **belongs to the caller** (2.2) and says whether it did: a `defined bool`, an expression (`if (try delete x)`, `return !try delete x`) and a statement. `true`: `x` was an object, an array, a
  buffer or a lambda of the caller, and it is destroyed now, as by `delete`. `false`, and nothing happens: `x` is `undefined`, a value that is no object (a number, a text), destroyed already, or it belongs to somebody else (a borrowed
  parameter, an item of a list, a value given away with `take`). An exception of a destructor comes through as with `delete`. `delete` is the word here as above - in front of a name on the same line; `try { }` and `try Name(...)` stay what they are.
  (Bytecode: `TryDelete`.)

```
var a = new int[4]
delete a
print(a[0])                 // DestroyedException

class Cache { int items[]; Grow() { var bigger = new int[8]; this.items = bigger; bigger.TakeTo(this) } }
```

### 2.4 Copying: `flat` and `copy`

```
var a = new Box("a")
a.item = new Item(1)

var f = flat a        // shallow copy: new Box object, a.item is shared
var d = copy a        // deep copy: new Box object AND new Item
holder.other = copy a // assigned directly to a field: the copy belongs to holder (as with `new`, 2.1)
Work(flat a)          // also as an argument
```

`flat` and `copy` are prefixes in front of an expression (`copy a.b` copies `a.b`) and reserved as words - `copy` is thus
no longer an identifier; `flat` already was one (`sync flat`). They stay reserved (like `on`, unlike the contextual `word`): in front
of an operand a name could not be told from the prefix - `copy (a)` would be the call of a lambda `copy` or the copy of `a`, `copy [0]` an index or
the copy of an array, `copy -x` a subtraction or the copy of `-x`.

**`flat x`** copies the object itself together with its fields (including the backing fields of auto-properties). Value-like fields
(`bool`/`int`/`float`/`char`/`string`/`undefined`) are taken over as a value, everything reference-like - objects, arrays, buffers,
lambdas, pointers - remains **the same reference as in the original**.

**`copy x`** is a deep copy: every instance reachable from the operand via fields and array elements is copied exactly **once**.
If the same instance (or the same array) occurs again - shared or cyclic -, the copy points to the
copy already made: the structure of the original (sharing, cycles) is preserved.

**Owner.** The copy is a new object and gets an owner, depending on where it goes:
- A copy is **unclaimed** (2.1): it belongs to the first slot it lands in.
- **As an argument** of a call (`f(copy a)`, `obj.M(flat a)`, `new X(copy a)`, `base(copy a)`, lambda call): the copy belongs to the **scope of the
  called function** and is destroyed when it ends - unless the function returns it (then it goes on to the target of the call, 2.3) or
  keeps it with `param.TakeTo(...)`/`TakeGlobal()` (2.2). This also applies to constructors: `construct(i) { this.held = i }` alone is not enough,
  `i.TakeTo(this)` is part of it. A **native** function (`print(copy a)`) has no such scope - the copy dies at the end of the statement. A **message to an
  actor** (`a.M(copy x)`) owns the copy and hands it on to the method when it runs in the actor's thread (THREADING_DESIGN.md section 2). The copy is only created **at the call**, after all arguments have been evaluated (`f(copy a, a.Inc())` thus copies the
  state after `Inc()`); `flat`/`copy` as an argument is possible for the first 16 arguments.
- **Assigned to an object** (`obj.field = copy x`, `this.field = ...`, bare `field = ...` in a class, field initializer `Item i = copy x`): the
  object becomes the owner, as with `copy.TakeTo(obj)` (2.2) - the special rule applies as well: if the target object is already in cascade deletion, the copy
  is destroyed along with it immediately.
- **Otherwise** as everywhere (2.1): a variable - the scope that declares it, `arr[i] = copy x` - the array, an expression without a slot - the
  end of the statement.

For `copy`, the following applies to the instances below: if a copied instance was owned in the original by an instance that is also copied, its copy belongs to that
instance's copy (the ownership tree is reproduced); everything else - in particular instances that belong to someone else in the original (a scope, an object outside
the copy) - belongs to the owner of the root copy. This way every copy is destroyed with its owner (2.3), and the originals remain untouched.

**Further rules**
- **No constructor** runs - the field values are simply transferred. The destructor runs for the copy as for any object.
  Be careful with objects that hold an external resource (e.g. an `IO.FileStream` with its handle): the copy shares the
  handle with the original, and both close it when destroyed. A class marked **`[NoCopy]`** (5.12; `NativeHandle` is one) cannot be copied at all:
  an instance of it as the operand of `flat`/`copy`, or reached by `copy` through a field or an array element, is an `ArgumentException`
  ("'NativeHandle' cannot be copied ([NoCopy]) - ...") before anything is copied - also for a class derived from it, as an argument
  (`f(copy h)`), assigned to a field and for the arguments of `fire global` (deep copies). `flat` of an object or array that only *refers* to one is fine
  (the reference is shared, nothing is duplicated). The copies of the threads (no form of them moves an object - `fire handover x` does, without a copy, THREADING_DESIGN.md section 1): `fire taking x` / `fire M(args)`
  (a copy of everything reachable, an array included) refuses one reached from any of its values at the `fire` - nothing is copied, the thread does not start
  ("... - 'taking' would copy an instance of it, which exists only once." / "... - 'taking' reaches an instance of it (a field or an element of the copied
  value), which exists only once."); `fire global { } taking x` refuses an object argument that reaches one before the job is queued (`'fire global'`; an
  array argument is handed over as it is, not copied); `sync`/`try sync` refuses before anything is written back when case A (a new object, copied into
  the original) reaches one or when case C of the full sync would write the fields of one into another instance (`'sync' reaches ...`), `sync flat` only
  in case A (its case C keeps the reference). `fire with a` and the global variables (read directly, written in a section) share, they never copy.
- An **actor** as an operand is an error; an actor inside a copy remains a shared reference (actor references are meant to be
  passed around). Likewise an already destroyed object inside remains a shared reference; as an operand it is the `DestroyedException`
  "An already destroyed object cannot be copied." (like every other use of a destroyed object; VM and native the same).
- Lambdas and pointers are shared in both cases, not copied.
- Operands without content (number, text, `true`, `undefined`) simply yield themselves. An **array** as an operand: `flat` creates a new
  array with the same elements, `copy` also copies the elements; a **buffer** (`byte[]`) is copied byte by byte in both cases.
- `flat` can leave shared references between original and copy whose owner is the original: if the original is
  destroyed (together with what it owns), the shallow copy points to destroyed objects. Whoever needs a self-contained structure uses `copy`.
- Unlike `taking` (a copy for a thread of everything reachable, refuses lambdas and pointers in it, `sync` writes back), this is an
  ordinary copy without a link back to the original.

**Typed copy: `copy!T x`, `flat!T x`, `copy$T x`, `flat$T x`** ([TYPING](TYPING.md) 4.9). A copy that converts into the type `T` -
a `List<...>`, a `Dictionary<..., ...>` or an array (`int[]`, `int[8][]`, `byte[]` a byte buffer, `word[]`, nested `List<List<byte>>`): the result is a new
container of that type, and each element is converted like a single value by a cast - `!` checks (a number that does not fit the element type, an object of
another class is the `OverflowException` "Element 2 of a typed copy is 300 - it does not fit 'byte' (the
typed copy with '$' cuts it: 'copy$T x')."), `$` cuts numbers (only numbers, widths, `word` and `char` elements: `copy$List<string> x` is `TC050`).
A value that is no `string` becomes its text for a `string` element (`copy!string[] [1, true]` is `["1", "True"]` - the way to make strings of a literal of other
values, DECISIONS Nachtrag 22.12.2026 (5)). `copy!List<int> byteList` widens. `copy` converts every level (the nested containers are new ones of their type), `flat` the elements of the top level
(a container in it stays the one of the source - checked, not copied). `copy! x` / `flat! x` without a type take `T` from the variable, the field, the
parameter or the return value they go to (`List<byte> b = copy! ints`, `F(copy! ints)`, `return flat! x`); without one it is `TC050`. The value must be a
container of the same kind (a List for a List - or a class derived from it -, a Dictionary for a Dictionary, an array or a buffer for an array): another
known type is `TC050`, at run time the `ArgumentException` ("... a typed copy to 'List<int>' copies a List."); `undefined` stays `undefined`. The source is
not changed; the new container belongs where the copy goes, as for every copy. `copy !x` (a space before the `!`) is the plain copy of the negated `x`;
`copy ! x` is an error (3.1.1). An element type that is a class which has nothing to do with the class of the source's elements (`copy!List<Cat> dogs`) is `TC050`.

### 2.4.1 Mapping: `map!T x`

`map!T x`, `map! x` (`T` from the target, as for `copy! x`), each with an optional `with { .Field = value, ... }` behind `x` (owner, 01.01.2027), makes a new
value of type `T` from `x`, whose type is another one. Both types are known at compile time, otherwise - `any`, `class`, a type parameter - it is `TC075`; every error below is `TC075`, at the
`map!`. `map` is a contextual word: it is one where a `!` touches it and a value follows on the same line (`map!T` alone is the cast of a variable `map`).

- **Classes.** For every *target field* - a public, non-static field or a public, non-static property with a setter of `T`, inherited ones included - exactly one *source field* - a public, non-static field
  or readable property of the type of `x` (a class or an interface) - is found by its names. The names of a field are its own and those of its attributes `[Map Name1, Name2]`
  (a name or a string literal); a source field and a target field belong together when they have a name in common, whichever side the attribute stands at. More
  than one source field: an error that names them (no name goes first). None: an error, unless the target field has an initial value (it stays) or `with` sets it.
  Source fields that nobody takes are left out. One source field may serve several target fields.
- **Values.** A value goes over as in an assignment (conversions, units, `defined`, the warnings of an assignment included). Of an object, array or buffer that fits
  the type of the target field, a copy is made when it belongs to the source object (`is from`), otherwise the reference is taken. An object of another class, a `List`, a
  `Dictionary` or an array with other elements is mapped in turn; `undefined` stays `undefined` (an error where the target is `defined` and the source is not).
- **Making the object.** With the constructor without parameters. When `T` has none, or has `readonly` target fields: with the public constructor with the most
  parameters of which every one has a source - a set of the `with`, the source of the target field of its name, a source field of its name; the case of the first letter does not count. What a
  constructor took is not set again. A target field that is `readonly` and not taken by the constructor is an error. A `frozen` object is made by `new T(...) with { ... }`.
- **The same type** (`map!T` of a `T`) is `copy x`.
- **Circles.** Where a pair of types can reach itself, every object is mapped once per `map!`: a reference back to an object that is being mapped gives its new one. Through an object
  that is made as a whole - a `frozen` one, the argument of a constructor - that is impossible: an `Exception`.
- `with { ... }` sets its fields after the mapping, in the order written; those the constructor takes are evaluated first.

The compiler writes a method for each pair of types (a class `__Map_...` in the module of the source file, native/forge/mapping.c) - a stack trace shows it with the
line of the `map!`.

## 3. Units

### 3.1 Syntax

- Directly on a number literal without a separator: `5mm`, `2mm`, `1km`.
- `:` operator for **unit** annotation/coercion on a value: `undefined : km`.
  - `value:` (without an argument) → the unit is derived automatically from the context: the other operand of the operation (the anchor, see 3.2) or the declaration the value goes to; without a context it becomes `unitless`.
  - `value:unit` → the unit is explicitly forced/converted to `unit`. `:` never fails: a value of the same dimension is converted (`2km:m` is `2000m`), one of another dimension (or a unitless one) gets its number in the base unit with the target unit (`5mm:kg` is `0.005kg`, `7:s` is `7s`).
    Another dimension is allowed - it is a cast - but a warning where the compiler knows both units (`TC053`, in lax and strict mode; owner,
    21.12.2026): for `x:unit`, `x!int:unit`/`x!float:unit` and `x:` (3.2), not for `::`, a value without a unit, the target `unitless` or a value
    from `any` whose unit is not known (3.5: the run time converts it the same way, also for a unit cast `x!int:cm`).
  - To `unitless` the **dimension is calculated out**: the number in the base unit, `12mm:unitless` is `0.012` (an int stays an int when the result is whole: `2km:unitless` is `2000`).
- `::` operator (**relabel**): `value::unit` gives the same number the other unit and calculates nothing - `12mm::unitless` is `12`, `12mm::m` is `12m`. The unit after `::` is always written out.
- `!` operator for **type** coercion: `value!`, `value!int`.
  - `value!` (without an argument) → the type is derived from the context: the other operand of the operation (the anchor, see 3.2) or the declaration the value goes to (`int i = 2.6!` is `2.6!int`: 3); without a context the value stays as it is.
  - `value!type` → the type is explicitly forced.
  - Targets: `int`, `float`, `bool`, `string`, `char` (from/to the character code; a float is rounded; `b!int` of a bool is 1 for `true`, 0 for `false`), a bit width `int[8|16|32|64]` (signed two's complement), `byte` (unsigned 8 bits), `word`, `float[16|32|64]` (`float[32]` rounds to single precision).
  - **`!` checks that the value fits** ([TYPING](TYPING.md) 4.2.1): a value outside the target's range is the `OverflowException` that says why and names the cutting cast - `300!byte`: `300 does not fit 'byte' (0 to 255) - '!' checks the value; 'x$byte' cuts it.`; also `(-1)!word`, `70000!int[16]`, `0x110000!char`, `1e30!int`, `1e40!float[32]`, `70000.0!float[16]`, a `word` above the largest `int` into `!int`. A float is rounded first (`2.6!int` is 3, `255.4!byte` is 255). In the VM and natively alike. The cast binds tighter than the sign: `-1!word` is `-(1!word)` - write `(-1)!word`. The checking instructions are feature level 2 (`CheckedWidths`, [BYTECODE](BYTECODE.md#formatversion-und-feature-stufe)); the standard library uses them, so every program is of level 2 and a VM of level 1 refuses it with a message instead of cutting silently (DECISIONS, Nachtrag 21.12.2026 (2)).
  - `undefined` stays `undefined` into every value type (`undefined!int`, `!float`, `!char`, `!bool`, `!string`, `!word`, a width, `byte`, with a unit, `x!` from the context): it converts nothing, as a declaration of the type holds `undefined` too. A `defined` target (8.10b: a variable, a parameter, a field, a property, a return value, an element of a `defined` array) is the `ArgumentException` of a store of `undefined` there (`Variable 'd' is an int and never undefined.`). For the type checker the result is never undefined only where the operand is not (a value that is `defined`, a literal, the result of an operation); otherwise it may be undefined (TC022 into a `defined` target).
  - `value!ClassName` (a class or an interface) is a checked **cast**: the static type becomes `ClassName`; at run time an object of another class throws an `ArgumentException` (`Cannot convert a value of type 'Cat' to 'Dog'.`), `undefined` passes unchanged. With type arguments (`value!List<int>`, `value!IEnumerable<string>`, `value!List<T>` in generic code, DECISIONS Nachtrag 19.12.2026 (3)) the static type is that type, and at run time the object's type arguments as that class or interface are checked too, nested, as a declaration of the type checks them (5.8): `Cannot convert a value of type 'List<any>' to 'List<int>'.` The type arguments belong to the cast when they follow the name on its line and no name, literal or `(` follows them there (`a!b < c > (d)` stays a comparison); a cast to an array names the element's class without them. A class of a namespace is named with it (`value!Shop.Item`, relative names as everywhere): after `!` a dot goes on with the type name while the name so far is a namespace of the program (all files are scanned for `namespace` declarations before parsing); otherwise the dot is a member of the result (`value!Dog.Bark()`).
  - `value!int[]`, `value!Circle[]`, `value!int[][]` (an **array cast**, the element type `int`, `float`, `bool`, `char`, `string`, a class, an interface or an enum; any number of `[]`) checks at run time that the value is an array whose elements are of that type - an array made for that element type (`new int[3]`, a `float[]` field), or for a class that derives from it, or an untyped array (`[1, 2]`) whose every element `is of` it; an array of arrays level by level - and gives it unchanged: it **converts nothing**, not the array and not its elements (an `int[]` is no `float[]`, `[1, 2]!float[]` throws). An array of a width (`int[8]`) passes `!int[]`. Otherwise an `ArgumentException` (`Cannot convert an array of Int to 'string[]'.`, `Cannot convert an array to 'float[]': its element 0 is of type 'Int', not 'float'.`, `Cannot convert a value of type 'Int' to 'int[]'.`); `undefined` passes. Its use: a value whose type is not known that is certainly such an array (5.1). A value whose type says it can never be one (an `int`, a `string`, an array of another element type) is `TC013` at compile time (a warning in lax mode: "can never be"). An **array of a width** is cast with its width (`x!int[8][]`, `x!float[32][]`, [TYPING](TYPING.md) 4.2): only an array made for exactly that width fits - another width and an untyped array (its elements have no width) are the `ArgumentException` (`Cannot convert an array of int to 'int[8][]'.`); a **buffer** is cast with `x!byte[]` (a byte buffer) or `x!word[]` (a buffer of machine words). These check too and convert nothing; the typed copy (2.4) converts. `x!byte[]` and `x!word[]` also take an untyped array (`[1, 2, 3]` through `any`) whose every element fits (since phase 3 of TYPING): the declaration it goes to makes the buffer, checking each element; an array typed for another element type (`new int[3]`) is the `ArgumentException` - its fix is `copy!byte[] x`.
- `$` operator, the **cutting cast** ([TYPING](TYPING.md) 4.2.1): `value$type`, `value$`. Where `!` converts and checks, `$` cuts: an `int` keeps its low bits (two's complement - `300$byte` is 44, `70000$int[16]` is 4464, `(-1)$word` the largest word), a `float` drops its fraction (`2.6$int` is 2, `-2.6$int` is -2; `2.6!int` rounds to 3), out of the range of an int it wraps around (NaN and infinity give 0). Targets: `int`, a bit width `int[8|16|32|64]`, `byte`, `word`, `char`, `float`, `float[N]` - a class, a `string`, a `bool` have nothing to cut (`x$Dog`, `x$string` are `E3179`), an array is cut by a typed copy (`x$int[]` is `E3180`: `copy$int[8][] x`, 2.4). `value$` takes its type from the declaration it goes to (`byte b = n$`), which must be a number, a width, a `word` or a `char` (`TC051` otherwise). A unit stays with the number.
- `:` (unit) and `!` (type) are independent operators and can be combined freely: `a:km!`, `a:!`. However they are written, the type is converted before the unit (`500m:!` next to a float in km is `0.5km`, not a rounded `1km`).
- `value!` to a `string` or a `bool` converts nothing: next to a string or bool anchor only a value of that type (or `undefined`) passes, anything else is an `ArgumentException` (`Cannot coerce type Int to String: '!' does not make the text of a value (write "" + x or x.ToString()).`) - and `TC013` at compile time where the types are known (an error in lax mode too; also for `5!string` and `1!bool`). The text of a value is `"" + x` or `x.ToString()`.
- As an argument: `F(a:)`, `F(a:!)`, `F(a:, b)`, `F(a:!int)`, `F(a:! + b)` are the conversion of `a`; `F(size: 2)` and `F(flag: !x)` are named arguments (after `name:` a named argument has a value; a `!` there is a logical not when a value follows it). `F(a: -b)` is a named argument too - write `F((a:) - b)` for the subtraction.

### 3.1.1 `!` depends on the context by position (prefix vs. suffix)

- **Prefix** `!expression` → logical negation (classic "not").
- **Suffix** `expression!`, `expression!type` → type coercion (see above).
- Since both positions are syntactically unambiguous (prefix in front of a unary operand, suffix after an already parsed expression), a single lexer token (`Bang`) is enough; the disambiguation is done in the parser by grammar position.
- **Never alone** ([TYPING](TYPING.md) 4.2.1): `!` and `$` stand directly at their value - a suffix touches the value before it (`x!int`, `x$byte`, `x!`), a prefix the operand after it (`!x`). `x ! int`, `x !int`, `x! int`, `x $ byte`, `x$ byte` and `copy ! x` are `E3178` ("'!' never stands alone - write 'x!int' ..."). The cast on the left of an assignment (`b! = x`, `b$ += x`, 1.1) touches its target too; `b ! = x` is `E3178`. `a != b`, `a && !b`, `f(flag: !x)` and `! x` (a not with a space before its operand) are as before. With `copy`/`flat` the spacing decides: `copy !x` is the copy of the negated `x`, `copy! x` and `copy!T x` are the typed copy (2.4).
- **`~expression`** (prefix only) → bitwise inversion.

**Type checking.** A conflict between two *known* types - assigning a string to an `int`, an argument that does not fit a typed parameter - is reported by the type checker ([Gradual typing](TYPES.md)) as an **error, in `lax` mode (the default) and in `strict` mode alike** (DECISIONS "Nachtrag 13.12.2026: ein bekannter Typfehler ist ein Fehler"): `TC001` for a variable, a field, a property or an element, `TC002` for an argument, `TC003` for a return value - `int n = "x"`, `int k = 2.5`, `f("two")` for `f(int n)`, `a[0] = "x"` for an `int[]`, an enum value into an `int` or the other way (`Color.Red!int`, `1!Color`). What lax mode converts silently it still converts (an `int` goes to a `float`; `string` takes any value's text, `TC034`/`TC037`) - the rule adds no conversion and takes none away. Where the type of the value is **not known** (`any`, `class`, a raw `List` element, a call on `any`) the checker cannot tell: that is a warning in `lax` mode and an error in `strict` mode (`--types strict`, the project setting `typeChecking`, `#strict` / `#lax` at the top of a file), and the run time checks it. A condition that is no `bool`, a range bound and a unit that does not fit (`TC006`) stay warnings in lax mode. `int` goes to `float` implicitly; a **number goes into a narrower width only by a cast** ([TYPING](TYPING.md) 4.2, phase 3; 8.2): `byte b = n`, `int[8] s = n`, `int i = 2.5`, `word w = n`, `int i = w`, `char c = n` are `TC001` (`TC002`/`TC003`) in both modes, the message names `n!byte` (checks) and `n$byte` (cuts); a value the compiler proves to fit needs none (a literal in range, `n & 0xFF`, a cast to the width), and a compound assignment (`b += 10`, `b++`) is checked when it runs (an `OverflowException`). Everything goes to
`string`, `undefined` goes to everything, an object goes to the class it derives from. The type of a variable never changes. `var x = expr` has the type of its initializer (a value, a variable, a
return value, `undefined!Type`); `var x` without an initializer is an error (declare it with a type: `int x`). A value whose type is not known - declared `any`, of type `class`, or without a type the checker knows (an element of a raw `List`, a native without a declared type) - into a specific type wants a cast or an `is of` test (5.1).

**`any`** is the type that accepts every value (also in strict mode); use it where every type is really allowed - everywhere else a declaration says what it holds. **`class`** holds object
instances, arrays and buffers (not an `int`, a `string` or a lambda; [TYPING](TYPING.md) 2, since phase 2 - `is of class` the same); `undefined` goes to every type (it is the typed null). **A field and a property always have a type** (`int count`, `undefined lambda<int> onTick`,
`any value`): `var` is for local variables, because their type comes from the initializer (error `E4059`/`E4060`). That type is fixed for good, at run time
too (`var n = 0; n += 0.5` is `TC001` and an `ArgumentException`; `var n = 0.` is a float) - **also for an array**: `var a = new int[n]` is an `int[]` at run time, typed
exactly as `int a[] = new int[n]` is, so `a[0] = "x"` is the `ArgumentException` of an element of the wrong type (`An element of an array of int must be an int (or undefined), not String.`),
in the VM and in the native build, for a local `var` and for one at the top level - **and in every other
place a `new T[n]` can be**: `any a = new int[n]`, an argument (`f(new int[n])`), a return value, a field, an element of another array, a temporary are the same closed array. The *array* is closed, the *variable* `any` is not: `any a = new int[3]`
may hold `[1, "two"]`, `new any[2]` or `new float[2]` afterwards, and `a[0] = "x"` on the array it holds now is the `ArgumentException` (checked at run time against the element type; where the checker knows
the array's type - a `var`, a typed variable, a field, a parameter, a return value, `(new int[2])[0] = "x"` - it is `TC001` on the store, an error in lax and in strict mode - a value of a known wrong type; a value whose type is not known is the warning of lax mode and the error of strict mode);
an initializer that says no type (`undefined`, a value of a type
the compiler does not know) is `TC019`, a type taken from the first assignment or an `any` by accident `TC020` (docs/spec/TYPES.md, "Decisions"). A parameter without a type is taken as `any` and said so (`TC004`: a warning in lax
mode, an error in strict mode). **A method says what it returns** (`int Area()`, `Shape[] Parts()`, `undefined Draw()`): a method without a return type is taken as returning `any` and said so
(`TC005`, a warning in lax mode, an error in strict mode; constructors, destructors and operators need none). A method that returns nothing is declared `undefined`; one that sometimes returns a
value and sometimes nothing declares the type of the value, because `undefined` fits every type (a bare `return` is `return undefined`) - `any` is for methods that return values of different
types. Operators can say it too (`bool operator==(any o)`). A declaration can say that it accepts values of every unit with `: any` (`float width : any`), or of every unit of one dimension with `: any m` (see 3.5); a declaration without a unit takes the unit of its initializer (`int a = 5mm` is in mm), without one it is unitless; only `var` takes any unit.
A `lambda` type counts the parameters of the lambda it takes (`lambda` = none, `lambda<int, int>` = two) and names its return type before `lambda` (`undefined lambda`, `int lambda<int, int>`; required in every declaration, `TC054`, 4.3); an optional callback is therefore declared `any`, because `undefined` is not a lambda.
**Lambdas are typed**: a lambda takes the types of its parameters and of its result from the target it goes to - the typed parameter, field or variable
(`int lambda<int, int> add = (x, y) => x + y`: `x` and `y` are `int`, the result must be an `int`); without such a target (`var f = ...`, an `any` parameter) the types
written at its own parameters count (`var f = (int k, string s) => k`), and a parameter without one is `any` and said so (`TC004`). A lambda with another number of
parameters than its target, a parameter type that does not take the target's argument, a wrong result (`TC003`) and a call with the wrong number of arguments (`TC002`)
are reported. A call of a lambda value whose type is known with a number of arguments that type does not take is an error in lax mode too (`g()` where
`g` is a `lambda<int>`, `f(1)` where `f` is a `lambda`): the run time refuses it as well (`ArgumentException`). Each argument is checked and converted as one of a method (since 24 December
2026: a `string` for a `lambda<int>` is `TC002`, an `any` wants a cast, a number for a `string` is `TC037`). A lambda written with default values (`var h = (int x, int y = 2) => x + y`)
takes from the number of its parameters without one up to all of them (`h(1)`, `h(1, 2)`; `h()` is the error); a `lambda<...>` type carries no default values. Through `any` the call is checked at run time only. **Arrays** have the type of their elements (`int[]`, from the declaration, `new int[n]` or a literal `[1, 2]`): an element, `foreach` over the array and
`a.length` are typed; `s[i]` of a string is a `char`, `obj[i]` is what the `operator[]` of the class returns. A **generic method** (`T Id<T>(T x)`) takes its type parameters from the arguments (`Util.Id("a")` is a `string`); the queries of `#import "linq"` are typed this way (`Query<T>`). Using a member that a known class does not have is `TC008`. **If the static type of a receiver is not `any`, only its known members can be used** - on a receiver whose class (or interface) is fully known these are errors in lax mode too: reading or assigning a field or property the class does not have (`TC008`, also `with { .x = ... }`), calling a method it does not have (`TC008`), a call of a method whose name it has with a number of arguments that no overload takes (`TC002`; arguments with a default value may be left out - also `M(...)` inside the class), a member that an interface type does not declare itself or over the interfaces it extends (`TC008`/`TC002`: `(s!IShape).Radius` is an error, `(s!Circle).Radius` reaches the field of the class, `(s!any).Radius` is looked up at run time), `resume` on a value whose type is known and is no `Exception` (7.5) and `new C(...)` with a number of arguments that no constructor of `C` takes (`TC002`; a class without a constructor takes none). Through `any` all of them stay dynamic (the run-time `MissingMemberException`/`ArgumentException`); a call inside an expression tree stays `TC008`/`TC002` of the mode (a warning in lax mode: a provider may translate a method the class does not have, `orders.Any(...)` for SQL) - reading an unknown member there (and in the body of a selector, `lambda field<C>`, 8.13) is the error as everywhere. A class whose base is not known (a native or an unknown package) is not checked.
The rule holds for every static type that is not `any`, not only for classes (an error in lax mode too): a **string**, a **char**, an **int**, a **float**, a **bool**, a **word**, an **enum value**, an **array** (a buffer) and a **lambda** have exactly the members of their kind - the built-in ones (`Length`/`length` and `Count` of a string or an array, `ToString()` of every value, `ToBytes()`/`ToUnicode(w)` of a string, `ToByte()`/`ToUnicode(w)` of a char, `ToChar()` of an int, `HasFlag(f)` of an enum value, `GetEnumerator()` of a string or an array, `littleEndian`, `Fill`, `CopyTo`, `Slice`, `IndexOf`, `Compare`, `ReadInt32`, ... of a `byte[]`/`word[]` buffer (also an `any[]`, which may hold one), `Bits` of a number), the methods of the base-type extensions (`class extends string { ... }` of the prelude - `Substring`, `IndexOf`, `Split`, ... - and of the program and its packages - linq's `class extends T[]`), and the ownership methods (`TakeTo`, `TakeLocal`, `TakeUpwards`, `TakeGlobal`). Anything else is `TC008` (`"x".Foo()`, `arr.Nope`, `n.Round()`, `f.Invoke()`; `s.Length()` - `Length` is a property), a known method with a number of arguments it does not take is `TC002` (`s.Substring()`); a call inside an expression tree stays of the mode. Through a value typed `any` the member is looked up at run time (`MissingMemberException`).

The **type** of a variable is given BEFORE the name (`int x`, `float y = 2.5`, `Foo f`); `var x` derives it from the value. A `:` after the variable name (`var x : mm`), on the other hand, only fixes the **unit** (see "unit declarations") – `var x : int` as a type declaration no longer exists.

### 3.2 Target unit in operations ("anchor rule")

For a binary operation between operands with units:

- If **exactly one** operand does not request a coercion from the context (`:`, `!` or `:!` without an argument), it is the **anchor**: the other operand takes its unit (`:`), its type (`!`) or both (`:!`).
- If **both** operands request one, there is no anchor: their units become `unitless`, their types stay as they are.
- `:` to the anchor never fails, like `value:unit`: a value of another dimension gets its number in the base unit with the anchor's unit (`500m: + 2kg` is `502kg`; the warning `TC053`, also for `:` to the unit of a declaration). A whole number converted into a coarser unit is rounded (`500m: + 2km` is `2km`; `TC007`) - ask for the type too next to a float (`500m:! + 2.0km` is `2.5km`).
- `!` to the anchor is `value!type` with the type of the anchor: `int`, `float`, `char`, `word` (an enum value counts as its number, an `int`); `undefined` becomes `0`. An anchor that is `undefined` at run time is an `ArgumentException` for `==`/`!=` (`Cannot coerce type Int to Undefined: the operand that gives '!' its type is undefined.`) and the error of the operation itself otherwise.
- **The conversion is fixed at compile time** where the type checker knows the type and the unit of the anchor (TYPES.md): the compiler emits `value!float`, `value:km` instead of looking at the anchor at run time, and the result has a static type (`var c = b + a:!` is a `float` in km). Where the anchor is not known (`any`), the conversion looks at it at run time - with the same result.
- **The context of a declaration**: a value that goes to a typed variable, field, parameter or return value takes the declared type for `!` (`int`, `float`, `char`, `word`) and the declared unit for `:` - `int i = 2.6!` (3, rounded like `!int`), `float:km d = a:!`, `F(x!)` for a parameter `int x`, `return x:!` in a `float:km` method. A declaration of another type (`string`, `bool`, a class, `any`) and one without a unit are no context: the type stays, the unit becomes `unitless`.
- If **no** operand requests a coercion and the units have the **same dimension but a different scale** (`500mm + 2m`), the operands are converted **implicitly** - no `:` needed. The type never changes: two `int`s stay `int`, and the **finer** unit is the target as long as the converted value does not overflow (`2m + 500mm` and `500mm + 2m` are both `2500mm`). If it would overflow, the **coarser** unit is the target and the fraction is cut off (`1500mm + 900000000000000000m` is `900000000000000001m`). With a `float` operand the result is a `float` in the unit of the left operand (`1.5mm + 1m` is `1001.5mm`, `2.5m + 250mm` is `2.75m`). This applies to `+`, `-`, `%` and the comparisons.
- Incompatible dimensions (`5mm + 2kg`, `5mm + 2`) are a run-time error, unless a suitable coercion is requested.
- **Chains with more than two operands** (`a + b + c`) are evaluated in the classic left-associative way: `(a + b) + c`. The anchor rule is applied again at every partial step, with the intermediate result (including its already determined unit) counting as the left operand of the next step – so there is no global "all operands at once" view across the whole chain.

```
int a = 5mm
float b = undefined:km

var c = b + a:!     // a is auto-coerced (unit+type), b is the anchor -> c : float:km
var d = b: + a:!    // both request auto-coercion -> no anchor -> d is unitless (a float here; an int that leaves its dimension is a whole number or not)

b = a:km!            // a explicitly to km (unit: an int, rounded) and to float (type) by the declaration of b
```

### 3.3 Prefix system

Prefixes (decimal, implicitly coerced):

| Symbol | Name  | Factor |
|--------|-------|--------|
| f      | femto | 1e-15  |
| p      | pico  | 1e-12  |
| n      | nano  | 1e-9   |
| µ, u   | micro | 1e-6   |
| m      | milli | 1e-3   |
| c      | centi | 1e-2   |
| d      | deci  | 1e-1   |
| h      | hecto | 1e2    |
| k      | kilo  | 1e3    |
| M      | mega  | 1e6    |
| G      | giga  | 1e9    |

Base units that accept prefixes: `m` (meter), `g` (gram), `s` (second), `b` (bit), `B` (byte, 8 `b`), `l` (litre, the dimension `m^3`: 1l = 1dm^3 =
0.001m^3; `ml`, `cl`, `dl`, `hl`, `kl`).

`d` and `h` alone are the day and the hour (below); in front of another unit they are deci and hecto (`dm`, `dl`, `dg`, `hm`, `hl`, `hPa` of a declared
`prefixed unit Pascal: Pa`). They are no prefixes of `b` and `B` (`dB` is not a deci-byte; the decibel is a unit a program declares, 3.3.1).
**A unit wins over a prefix**: the exact symbols of fire and of the program are looked up before a prefix is split off.

Time units that do not accept prefixes but are dimension-compatible with `s`, with fixed factors:

| Unit    | Factor to `s`  |
|---------|----------------|
| `min`   | 60             |
| `h`     | 3600           |
| `d`     | 86400          |

Any other, unrecognized suffix string on a literal is treated as an **atomic unit** (compatible only with itself), e.g. `5apples`.

`u` is the ASCII spelling of `µ` (the micro sign, also the Greek `μ`): `5us` and `5µs` are the same. When the dimensions of a product or a quotient cancel, the
factor of the units goes into the number and the result has no unit: `5cm / 1mm` is `50`, `1s / 1ms` is `1000`. Two `int`s stay an `int` when the factor is a
whole number or its inverse is one (`1ms / 1s` is `0`, like `1 / 1000`); otherwise the result is a `float`.

### 3.3.1 Own units

A program declares units of its own at the top level of a file (not in a block, a class or a namespace); they are known in all files of the program and above
their declaration, too:

```
prefixed unit Volt: V                       // a new dimension V, with prefixes: mV, kV, MV, ...
unit Inch: in { coerce m => 0.0254 }        // 1in = 0.0254m: the dimension of m, no prefixes
unit Foot: ft { coerce to in => value * 12 }
unit Mile: mi
{
    coerce from m => value / 1609.344       // the same as `coerce m => 1609.344`
}
unprefixed unit Knot: kn { coerce m/s => 1852 / 3600.0 }
```

- `unit Name : symbol`: the **symbol** stands after a number (`5in`) and is printed; it is written with letters only and may be a keyword (`in`). The **name** may be used
  wherever a unit is written, too (`2Inch` is `2in`). `prefixed` allows the prefixes of 3.3 in front of the symbol (not in front of the name), `unprefixed` (the default) does not.
- Without a body the unit is a **dimension of its own** (like an atomic unit, but with prefixes if `prefixed`).
- `coerce target => k` says 1 symbol = k target: the unit gets the dimension of `target` (any unit, also a combined one `m/s`, `kg*m^2/s^3`, or another own unit) and the factor
  k. `coerce to target => expression` converts a value of the unit into `target`, `coerce from target => expression` a value of `target` into the unit (`value` is the value) -
  the compiler computes the factor from it. A body may hold several conversions; they must agree.
- `coerce target => expression` (without `to`/`from`) is a **factor and an offset**, computed while compiling (numbers without a unit, `value`, `+ - * / ^`,
  `Math.PI`, `Math.E`; 1 symbol = a target, 0 symbol = b target for `a * value + b`): `unit Celsius: C { coerce K => value + 273.15 }`,
  `unit Fahrenheit: F { coerce C => (value - 32) * 5 / 9 }`. Anything else is an error there.
- `coerce to target => expression` and `coerce from target => expression` take any expression (`value` is the number, as a `float`). When they are a factor
  and an offset, the unit is one; otherwise they are **conversion functions**: both directions are needed (into the same unit, which itself has no
  conversion functions), they become the static methods `To` and `From` of a hidden class and are called at run time (VM and native) - in the VM
  nested on the VM that converts, like a getter or setter (with the globals of the program). An exception in them is thrown where the conversion
  happens (the same exception object).
- `coerce to unitless => expression` with `coerce from unitless => expression` makes a unit of a **dimension of its own whose values become plain numbers**
  (`unit Decibel: dB { coerce to unitless => 10 ^ (value / 20); coerce from unitless => 20 * Math.Log10(value) }`): multiplied or divided
  such a value is its number (`1V * 6dB` is `1.995V`, `10V / 20dB` is `1V`), stored in a declaration without a unit (a parameter, a field, `float k : unitless`)
  and coerced with `:unitless` it becomes the number too, a plain number stored in a declaration of the unit is converted back (`float:dB g = 2` is
  `6.02dB`); added, subtracted and compared it stays in its unit (`3dB + 3dB` is `6dB`). Both directions are needed, no prefixes; VM and native.
- A unit with an offset or conversion functions takes no prefixes. Converting it into another unit of the same dimension goes through the base unit
  (`to(value) * scale + offset` and back); adding, subtracting and comparing convert the right operand into the unit of the left one. Multiplied or
  divided by another unit it counts as its reference unit (the offset and the functions do not take part: `20C * 2s` is `40K*s`), by a number it
  keeps its unit.
- A symbol or name that is already a unit of fire (`m`, `min`, `l`, `h`) is an error, so is a unit declared twice and units that are only defined by each other.
  A symbol that is a prefix in front of a unit of fire (`dB`, `hs`, `Gs` = giga-second) may be declared: **the unit wins over the prefix** - the exact
  symbols (of fire and of the program) are looked up before a prefix is split off, so with `unit Decibel: dB` the text `dB` is the decibel.
- An own unit behaves exactly like a built-in one: conversion with `:`, declarations (`float d : in = 30cm`), `is in`, arithmetic, comparison (`12in == 1ft`), VM and native code.

### 3.4 Dimension arithmetic

- Multiplication/division combines dimension vectors additively/subtractively via the exponents (`mm * mm → m²` dimension with scaling factor 1e-6, `m / s → m·s⁻¹`).
- Two units are compatible (can be added/compared) if their dimension vectors match; the conversion is done via the ratio of their scaling factors to the base unit.
- Multiplication/division with a unitless operand returns EXACTLY the unit of the other operand (`20mm / 2 → 10mm`, not some newly constructed, unnamed unit) - otherwise the display would swallow the scaling factor (see the `mm` example). Any other product or quotient gets a name made of the symbols of its operands (`kg*m/s^2`, `km/h`, `mm^2`, `m*mm`; the same symbol is counted once, everything after `/` divides, only a denominator is written with negative powers: `s^-1`). Parts of one unit of fire with different prefixes that cancel (`m/mm*s`) leave the name and give their factor to the prefix of another part when one fits (`ms^-1`), otherwise the name stays as it is. Only a unit without such a name (a derived unit with a factor and no symbols) shows the factor explicitly (`m^3(×1e-09)`). A power can also be written as digits right after a symbol (`m3`, `m/s2`); it is printed with `^`.

### 3.5 Unit declarations

A unit after the name of a declaration (`int len : mm`, `float t : s`, a parameter `float v : mm`, a field, a property `float Width : m { get ... set ... }`) or at
its type (`float:m len`, the return type of a method `float:m Length()`, `float : mm` with spaces is the same) fixes the unit of everything stored there - the calculation
in it always happens in that dimension **and** factor:

- A value of the **same dimension is converted** into the declared unit when it is stored: `int a : mm = 2m` holds `2000mm`, `bx.Set(2cm)` with `float v : mm` gets `20mm`.
  A method with a unit at its return type and the getter of a property with a unit convert their result the same way. If the converted number does not fit an `int`, that is an `OverflowException` (the factor is never raised for
  a declared unit). A whole number converted into a coarser unit may lose its fraction (`int r : m = 5mm` is `0m`) - the compiler warns about that (`TC007`, a warning also in strict mode; not for a constant that is a whole number there: `int r : m = 200cm`), for the elements of an array literal too (`int:m a[] = [1m, 50cm]`).
- **An array literal without a target that has a unit** whose elements have different units of one dimension is made in the finest of them (`[1m, 50cm]` is `[100cm, 50cm]`, `int:cm`; [DEFINED_LITERALS 8](DEFINED_LITERALS.md#8-the-unit-of-a-literal)).
- A value of **another dimension** (or a unitless number) is a `UnitMismatchException`; where the compiler knows both units it reports it already (`TC006`, a warning in lax mode,
  an error in strict mode). `:` and `::` coerce explicitly when that is really meant (`7:mm`, `x::mm`).
- **Without a unit** a variable or field takes the unit of its **initializer** for good: `int a = 5mm` is in mm from then on (`a = 3cm` holds `30mm`, `a = 2kg` is `TC006`).
  Without an initializer, with a unitless one (`int n = 5`) and for parameters, properties and return values a declaration without a unit is **unitless**: `n = 5mm` is reported
  (`TC006`) and refused at run time. When the compiler cannot see the unit of the initializer (a value of type `any`), the unit stays free. `var` without a unit is always
  free: `var x = 5mm` and later `x = 3s` are allowed.
- For a `var` and for an **`any` variable** the type checker keeps the unit of the last assignment, for `any` also the kind of number: after `any u = 3` the value `u!int` is an
  `int` without a unit, after `u = 5cm` it is an `int:cm`, and a wrong unit is reported there (`TC006`). A pattern variable (`u is of int i`) has the unit of the
  tested value. The declared type does not change. After a branch, a loop, a `try` or a lambda that assigns the variable, and for a variable given to a `ref` parameter
  the unit is not known; the run time has it. A value whose type is written `int:any` (`"3cm".ToInt()`, a parameter `int:any q`) has the known type `int:any`, also after
  `var v = "3cm".ToInt()`.
- A `float` declaration holds a float: `float f = 3` holds `3.0` (`f / 2` is `1.5`), the same for parameters and return values.
- `: any` takes every unit unchanged, `: any m` takes every unit of the dimension of `m` (`3km`, `20cm`, ...) without converting it - the code then asks `is in` or converts itself.
  An array `int a[] : any` (`int:any a[]`) keeps the unit of every element (`[2cm, 3kg]`). It is a type of its own: an array of `int` or `int:cm` is none.

```
float len : any m = 3km        // stays 3km
int d : mm = 1.5m              // 1500mm
int e = 5mm                    // in mm from now on: e = 2cm holds 20mm
float t : s = 2kg              // TC006, UnitMismatchException at run time
float:m Width() { ... }         // returns meters (a value in cm is converted)
```

## 4. Scopes & lambdas

### 4.1 Scope hierarchy

- Every block (`{}`), every loop iteration and every function creates its own scope node in a tree with a parent pointer, up to the global scope.
- Name resolution for **normal code** walks up the scope chain in the classic (lexical) way.

### 4.1.1 A name that is a variable and a type ("Color Color")

A simple name `E` at the start of a member access `E.I` is looked up in this order: the locals and parameters (innermost scope first), the fields
and properties of the class and its bases (in a static method only the static ones) - and when none of them has the name, the types (classes, enums,
namespaces; a global variable does not hide a type here). A variable or member therefore hides a type of the same name - with one exception, the
rule C# calls "Color Color" (C# spec 12.8.7.2, "Identical simple names and type names"):

- When `E` is a local, a parameter, a field or a property **whose declared type is the type named `E`** (the same type, after the namespaces are
  resolved), both meanings stand. `I` decides: when `I` is a **member of the type** - a value of the enum, `Name`/`Parse`/`IsDefined`/`Values` of an
  enum, a static field, property or method of the class (or of a base), or a type inside it (`E.T.I`, a class or enum `E.T`) - `E` is the type;
  otherwise `E` is the variable or member and `I` a member of its value.
- The type is the one **written** in the declaration. A `var` local takes part when the type of its initializer is known where it is declared
  (as in C#, which takes the inferred type): `new T(...)`, a cast `x!T`, a value of an enum (`var Mode = Mode.Off`), a variable, field or property
  with a known type, a call of a method with a written return type (`T.Make()`, `box.Make()`, `Make()`), and a field, property or method of such a
  value. Where it is not known there - a conditional, an operator, an index, a generic method, a lambda call - the `var` local is the variable.
  An array, a generic type (`List<int> List`), a pointer or a lambda type does not take part. A member whose type is another type (`Shade Color` next to a class `Color`) is the member only: `Color.Count()` looks in `Shade`, not in
  `Color` (as in C#: no fallback to the type).
- fire forbids a static and an instance member of the same name in one class, so the choice by `I` is never ambiguous.
- Where `E` is the variable and `I` a member of the type that its value does not have - `Mode.On` with a `var Mode` of a conditional, or `m.Off` on any
  value of an enum - it is the error `TC008`, whose message says that it is about the value: "A value of enum 'Mode' has no field, property or method
  'On' - 'On' is a member of the enum type, not of its values (here 'Mode' is the variable, not the enum)".

```fire
enum StartupPosition { Default, ParentCenter, ScreenCenter }
class Window {
    public StartupPosition StartupPosition { get; set; }  // a property of the enum's type, with the enum's name
    public undefined Place() { StartupPosition = StartupPosition.ScreenCenter }   // the property = the value of the enum
    public bool Centred() { return StartupPosition == StartupPosition.ScreenCenter }
}
class Color {
    public static Color Red = new Color()
    public int value = 1
}
class Brush {
    public Color Color = new Color()
    public int Show() { return Color.value + Color.Red.value }   // Color.value: the field's object; Color.Red: the static member of the type
}
class Use {
    public static string Start() {
        var StartupPosition = StartupPosition.ParentCenter          // a 'var' of a value of the enum: the enum's type
        return StartupPosition.Name(StartupPosition)                // "ParentCenter"
    }
}
```

The resolver makes the choice (forge `native/forge/resolver.c`, `ColorColorKeeps`): the bytecode - and with it the VM and the native backend, which is
generated from the bytecode - and the type checker read the same `E.I`. (DECISIONS.md D17.) `var` locals take part too
(`InitializerTypeName`).

### 4.2 Lambdas

- During name lookup a lambda sees **its own scope, the global scope and copies of the outer local values that its body uses** (captures, see 4.2.1) – no closure over scopes in between.
- `on obj` binds an object as the `this` context, at definition (`func (X) on obj => { ... }`). `a on obj2` rebinds an existing lambda value: a NEW lambda with the same body, captures and default values and `obj2` as `this` (`a` stays as it is; a value that is not a lambda is an `ArgumentException`).
- `on` is a reserved word (no name of a variable, a parameter, a field or a method): the binding after a lambda literal's parameters or after an operand (`func () on c`, `f on c`) and `fire on`/`await on`. An `on` at the start of a line continues the expression of the line before (as `.` and the binary operators, section 0), so the binding may stand on the next line - `var h = func () => { print(this.Name) }` and then `    on dog` binds the lambda; so does `f` and then `    on dog`.
  The binding does not keep the object alive: calling a lambda whose `on` target is destroyed (2.1 "Destroyed objects") is the catchable `DestroyedException`
  before its body runs - also when the body does not use `this`; a target that dies during the call makes the next use of `this` or of a member throw the same
  (VM and native the same).
  A lambda the runtime calls itself - a probe's handler, a callback of a native of a package - whose `on` target is destroyed is **skipped silently**: it is
  not called at all, no exception is thrown, and the caller gets `undefined` as its result (a skipped `changing` handler cancels nothing). The jobs of `await`
  and calls routed to a target in another thread are calls of the language, not callbacks. (Outlook: a report of such skipped callbacks, e.g. a warning in
  debug builds, may come later.)
  The handlers a class keeps itself - an event field (`button.OnClick`, `watcher.OnEvent`), a list of listeners - follow the same rule through the
  prelude's `Handler`: `var h = Handler.Live(this.OnClick); if (h != undefined) { h() }` gives the handler, or `undefined` when its `on` target is
  destroyed - and then clears the field (a `ref` parameter), so a dead handler is dropped the first time it is met; `Handler.Prune(list)` removes such
  handlers from a list (the number removed); `Handler.Alive(f)` only asks (false for `undefined` and for a destroyed lambda, too; the other two leave a destroyed lambda where it is, and calling it is the `DestroyedException`). The packages dispatch their handlers so (ui, ui.code,
  ui.docking, circuits.ui, markdown, filesystem, process, http, http.pages, i18n, gpio, wifi, windows, ui.host, mcp, ai.agent).
- `obj.name(args)`: when no class declares a method `name` but a field or property `name` that can hold a lambda (`lambda`, `any` or untyped), the lambda in it is called (also `name(args)` inside the class; likewise `Class.name(args)` for a static field or property of the class that holds a lambda, `I18n.Loader(domain, culture)`). When some class does declare a method `name`, the call is a method call, and at run time an object whose class has no method `name` but a field or property `name` that holds a lambda calls that lambda (`a.Done(3)` with `any Done` in `A` beside `undefined Done()` in `B`; a field without a lambda: `MissingMemberException`, as before; VM and native).
- Member variables of the bound `this` object are visible unqualified in the lambda body: for a lambda with `on target` (`func (x) on win => { n = n + x; Hello() }`) unknown names are members of the target - reading, writing, `++` and method calls act as if `this.` were in front (the class is only known at run time, an unknown name there is a run-time error). Local variables, parameters and captures take precedence. A lambda without `on` knows no members (an unknown name is a compile error).
- A lambda without `on` has no `this`: `this` (`E4082`), `base` (`E4083`) and a member of the class around used without `this.` - a field, a property, a method (`E4084`, "'n' is an instance member - a lambda without 'on' has no 'this' ...") - are resolver errors, in a method, a constructor, a field initializer and in a lambda nested in one with `on` (the nested lambda does not see the binding around it; it is bound with its own `func (...) on this`). The only later binding is `a on obj` (a new lambda): a lambda literal written directly before it (`(() => n++) on counter`) counts as bound and may use them; a lambda value rebound later must have been written with `on` (`func () on this => ...`) - so no lambda reaches a `this` at run time that it does not have. Static members, locals, parameters and captures are unaffected. Only a lambda bound to `undefined` (`func () on undefined => ...`, `f on undefined`) has none at run time: `this` and a member in it throw the catchable `ArgumentException` "'this' is not bound at this point." (VM and native the same).
- Ownership of the lambda value follows section 2.1 (field assignment → object owner, otherwise scope owner) – independent of the `on` binding.
- For a type annotation that expects a lambda value (field, parameter, return type, `var`), the type name **`lambda`** is available, optionally with a signature: `[ReturnType] lambda[<ParamType1,...,ParamTypeN>]`. Deliberately **not** `func` (that introduces a lambda *expression*, `func (x) => ...`, and as a type name it would collide with that expression syntax). See 4.3 for details.

### 4.2.1 Short syntax and captures

**Short syntax.** Besides `func (x) => ...` there are `x => expression`, `(a, b) => expression`, `() => expression` and in each case `=> { ... }` with a block. Parameters may carry
types/default values as usual (`(int a, int b) => a + b`); `on obj` exists only for the `func` form.

**Captures.** If the body of a lambda uses names that are **local variables or parameters** in the enclosing code (method parameters, `var` in blocks and
loops, parameters of an enclosing lambda), their **values are copied when the lambda is created**:

```
class T {
    static Run() {
        var limit = 3
        var f = x => x > limit          // limit is copied
        limit = 10
        print(f(5))                     // True - the lambda still sees 3
    }
}
```

- The **value** is copied, not the variable and not a scope: a lambda that outlives its place depends on nothing that is destroyed there. Later changes outside are invisible inside and vice versa (there are no shared, mutable variables - and also
  no loop-variable trap: `for (...) { fs.Add(() => i) }` captures the current value on each iteration).
- A declaration of its own with the same name - `var limit = 100`, a variable of a `for`, `foreach` or `catch`, a parameter - hides the variable outside
  from there to the end of its block, and is no capture. A use before it or in another block means the variable outside and captures it. `taking` or
  `handover` at a use of the own variable is an error (`E4000`; in a thread `E3000`). A lambda in the lambda and a `fire` block follow the same rule. (The rule that an assignment to a capture is an error was removed:
  see [Lambdas - captured values](../language/12-lambdas.md#captured-values) for `taking`, `handover` and the warning `TC023`.)
- **Objects and arrays** are copied **deep**, with everything they own, when the lambda is made (`(taking x)`, or no word with the warning `TC023`): the
  lambda does not see or change the object outside. A copy the body only reads is lent to the calls; otherwise every call starts with a copy of its own.
  What the lambda gives back of the copy belongs to the copy and dies with it. A copy of an object that keeps a resource by its number (a mesh, a texture)
  frees that resource when it dies. `(handover x)` moves the object itself into the lambda (`x` is `undefined` outside afterwards, every call gets the
  same instance); `take x` in the body passes it on. To use an object that stays outside, pass it as a parameter, use a global, or bind it with `on`
  (details and examples: [12-lambdas.md](../language/12-lambdas.md#captured-values)).
- **Global** variables are not copied, they stay alive (`g = 7` is visible in the lambda). This also applies to top-level variables. `(taking g)` gives a
  copy; `handover` of a global is an error.
- `this` is not captured (use `on this` for that; without `on` a use of `this` or of an instance member is a compile error, 4.2). `fire global { }` captures nothing - only `taking` applies there.
- Names that are not a local of the enclosing code (class members, natives, classes) are not captured: they resolve as before.

### 4.2.2 Method references

A method named without a call is a function value, like a lambda: it can be stored, passed, returned and called (December 2026, DECISIONS D18).
**A method can be referenced in every form in which it can be called; without the parentheses the call is the reference:** `obj.Method`,
`Class.StaticMethod`, `obj.StaticMethod` (a static method reached through an object), `this.Method`, a bare `Method` or `StaticMethod` inside the
class, `obj.child.Method`, a method inherited from a base class or declared by an interface, and `base.Method`:

```
class Window {
    public string title = "main"
    public undefined OnClick(string who) { print(this.title + " got " + who) }
    public static int Twice(int x) { return x * 2 }
    public any lambda<string> Handler() { return OnClick }   // a bare name: this.OnClick
}
var w = new Window()
any lambda<string> h = w.OnClick          // bound to w
h("ok")                               // main got ok
int lambda<int> t = Window.Twice
print(t(21))                          // 42
int lambda<int> t2 = w.Twice          // the static method - w is not bound; t2 == t
handlers.Add(w.OnClick)               // a List<lambda<string>>: subscribe ...
handlers.Remove(w.OnClick)            // ... and unsubscribe - an equal reference
```

- **What it is:** `obj.M` (and `this.M`, a bare `M` of an instance method: `this.M`) is the lambda `func (params) on obj => this.M(params)` - bound
  with `on` to the object the expression gives when the reference is made (evaluated once); `Class.M` (and a bare static `M`) is
  `(params) => Class.M(params)`. `obj.StaticM` refers to the static method: the object is evaluated (and checked, below) but not bound - the reference
  equals `Class.StaticM` and does not depend on the object's life. `base.M` is bound to `this` and calls the base class's implementation, not
  virtually, as `base.M()` does. Its parameters are typed by the target type (below) like those of a lambda written at that place (4.3,
  `int lambda<string> g = s => ...`): a value is converted and checked as for `(string s)`.
- **On an array or a string**: `names.Head`, `text.Half` name a method of `class extends T[]`, `class extends string` or an extended
  interface (5.5), `text.IndexOf` one of the string's own; bound to the array (dead with it) or to the text (it lives with the reference; two references
  on equal texts are equal). In such an extension write `this.Head` - a bare name is no reference there.
- **On a number, a `char`, a `bool`**: `5.Twice`, `c.IsDigit`, `ok.Text` name a method of `class extends int`, `char`, `float`, `bool`; an enum value has the methods of `int` besides its own (`mode.ToString`, `flags.HasFlag`), a `word` and
  every other value its built-in methods (`n.ToString`, `n.ToChar`, `text.ToBytes`, `buffer.Slice`). The method of an extension hides the built-in one, as in a call, where it takes the parameters of the target. The reference keeps the **value it was made with** - the variable may
  change afterwards. Two references are equal when the methods and the values are equal and the values have the same type (`1.Twice` is not `1.0.Twice`).
- **Target type, overloads:** the reference needs a lambda type to go to - the declared type of the variable, field, property, parameter, return value,
  element (`List<any lambda<string>>.Add`, the index of `Dictionary<any lambda<string>, int>`) it is assigned or passed to; at an overloaded call the one
  overload with a lambda parameter at that position - with several, the one whose lambda type the method fits (5.4.3 "Lambda types": `TC056`
  when several fit, `TC038` when none). That type chooses the overload: of the methods `M` (static for `Class.M`, instance for
  `base.M`, either for the other forms) a call with as many arguments as the target has parameters reaches those whose
  parameter types take the target's parameter types and whose result fits the target's result (a method that gives nothing fits no target with a
  result; a `word` and an `int` or `float` do not fit each other, as for a variable). The closest wins: parameter types exactly the target's first, then a method with exactly as many parameters (no default filled in), then
  one that is not generic; when two are equally close, or none fits, or there is no target type (`var f = obj.M`, `any`, `print(obj.M)`, an operand
  of `==`): the compile error `TC038`.
- **Exactly that overload:** the reference calls the overload the compiler chose - not the one the values would choose at run time (5.4.3): a
  `lambda<any>` that chose `Show(any)` calls `Show(any)` also with an int, a `lambda<Animal>` that chose `Of(Animal)` calls it also with a `Dog`.
  An override of the chosen overload in the object's class is called (the call is virtual by its signature); through `base` it is not.
- **Default parameters:** a method whose last parameters have default values fits a target with fewer parameters; the reference fills them with
  their defaults, as a call with fewer arguments does.
- **Generic methods:** the method's type parameters are inferred from the target type - from its parameter types and its result, as a call infers
  them from its arguments - and the reference calls the method with them. A type parameter the target type does not give: `TC038`.
- **`ref` parameters**: a method with a `ref` parameter fits a lambda type that writes `ref` there, with the same type (4.3
  "`ref` parameters"): `undefined lambda<ref int> f = c.Bump`. `ref` on one side only, or another type (`ref any`, a base class), is `TC038`. The
  reference hands the variable of its caller on to the method, also as a generic method, through `base` and on a fire thread.
- **A field wins:** when a field or property `name` exists (in the class or a base class), `obj.name` (and a bare `name`) reads it, as before - no
  reference.
- **No unbound instance methods:** `Class.InstanceMethod` as a value is a compile error (`E4057`, as for every instance member named through the class).
- **Access** is checked where the reference is written, as for a call there (`TC012`): a private method can be referenced in its class, a protected
  one in the class and its derived classes; the reference can then be called anywhere.
- **`undefined`, destroyed:** making the reference `obj.M` (also `obj.StaticM`) when `obj` is `undefined` or an object that is already destroyed
  throws where it is made - the exception the call `obj.M(...)` would throw there (a `MissingMemberException`: "'M' (n argument(s)) is not a known
  built-in method on a value of type Undefined.", a `DestroyedException`: "Access to a destroyed object."). An object destroyed after the reference
  is made is the `DestroyedException` of its call (Lifetime, below).
- **Equality:** two references are equal (`==`, `!=`, `List.Remove`/`IndexOf`/`Contains`, the key of a `Dictionary`/`HashSet`) when they refer to the
  same method on the same target object (the same object, also seen through a base class or an interface, also when it is destroyed), with the same
  captures (a reference captures nothing). The method is compared by fully qualified names: its name, the fully qualified types of its parameters
  (an override that spells a type differently - `Point` in its namespace, `Geo.Point` outside - or leaves it untyped is the same method, and so is
  the implementation of an interface's method whose parameters are typed more loosely - `Handle(any x)` for `Handle(int x)` (a more strictly typed
  method implements nothing, 8.5: `TC041`): an
  instance method is compared by the declaration it overrides or implements first, up the base classes and then the interfaces they implement; a
  looser declaration that several overloads of one class override - `M(any)` above `M(int)` and `M(string)` - joins none of them), for a static
  method and for `base.M` the fully qualified class that declares it; a reference that fills defaults in is another function than one to the whole
  method, and the two are not equal. Two references made at different places (or in different
  forms: `Tick` and `this.Tick`, `obj.StaticM` and `Class.StaticM`) are equal; `base.M` is not equal to `this.M`; a lambda written with the same body
  is not (a lambda is equal only to itself). `r on other` (4.2) keeps the method: it equals `other.M`.
- **Lifetime:** a reference does not keep its object alive (like `on`). Calling it after the object is destroyed is the catchable `DestroyedException`
  ("Access to a destroyed object.") before the method runs; `Handler.Live`/`Alive`/`Prune` (4.2) treat it as dead. The reference itself is a lambda
  value with an owner (2.1) - a callee that keeps it takes it (`this.handlers.Add(try take h)`: a fresh one and one given with `take`; the lambda of a variable stays with the variable).
- VM and native the same: the compiler makes the lambda (`MakeLambda`, then `MethodRef` with what it compares by: the runtime's `Lam.origin`); the
  call in it carries the signature of the chosen overload (a binding `OverloadHint`), and `MethodTarget` checks the object where the reference is made.

### 4.3 Lambda types with a signature

(`lambda member<T> name` & co. - a selector that picks a member of an object - are described in 8.13.)

```
class Runner {
    public int Execute(int lambda<int> callback, int x) {
        return callback(x)
    }
}

var r = new Runner()
var doubleIt = func (n) => n * 2      // short form: '=> expression' instead of '=> { return expression }'
print(r.Execute(doubleIt, 21))         // 42

int lambda<int, int> adder = func (a, b) => { return a + b }
print(adder(3, 4))                     // 7

undefined lambda greet = func () => { print("hi") }   // 'lambda' without '<...>' = 0 parameters; 'undefined': it gives nothing
greet()
```

`lambda` alone stands for a lambda without parameters; `lambda<P1,...,Pn>` for one with `n` parameters; the **return type** goes **before** `lambda`
(`int lambda<int>`, not inside the angle brackets) – this makes the grammar unambiguous without needing a separator between return and parameter
types. **The return type is required** in every declaration that has a lambda type (DECISIONS Nachtrag (6): "Pflicht machen") - a
variable, a field, a property, a parameter, the return type of a method, a type argument (`List<undefined lambda<string>>`) and a parameter type of
another lambda type (`int lambda<int lambda<int>> n`): a lambda that gives nothing is declared `undefined lambda<...>`, one that gives values of
different kinds `any lambda<...>`. A lambda type without one there is the error `TC054` (in lax mode too). A selector (`lambda member<T>`, 8.13) and
an expression tree (`lambda expression<T>`) name none. The return type is a promise of the declaration: every call of a lambda value whose type names
a result (`int`, `float`, `bool`, `char`, `string`, a class, an enum) checks what it gives (`The result of the lambda 'g' is an int, not String.`; an `int` or a `float` written without a unit has none, as the result of a method: `1m` is the
`UnitMismatchException` at the call - and where the lambda is written there and the unit of its result is known, the error `TC006` in both modes: `int lambda<int> k = x => 3m`, also as an
argument, in a field, a `return` or an array literal; a result `T` is what `T` stands for: a call of the field `T lambda<int>` of a `Box<int:s>` gives seconds,
`1min` as `60s`, and `3m` is the `UnitMismatchException` at the call);
`any` checks nothing. A lambda that gives a value fits an `undefined lambda<...>` declaration (DECISIONS Nachtrag (7): "Ja, wie bei
aufrufen in methoden") - a call through that type gives `undefined`, the value is discarded like the unused result of a method call
(`undefined lambda f = () => 5`, `any r = f()`: `r` is `undefined`). **Using the result of a call that gives nothing is `TC019`** wherever a
value stands (DECISIONS Nachtrag 22.12.2026 (3): "Ja, da sollten wir warnen. Der wert ist dann undefined."): an argument
(`print(f())`), an operand, an initializer (`var r = f()`, `any r = f()`), a condition, an interpolation, an element of an array literal, an
assignment, and `return f()` of a method or a lambda that gives a result - for a lambda of a type `undefined lambda<...>` and for a method
declared `undefined` alike ("'f(...)' gives nothing - 'f' is an 'undefined lambda': the value here is 'undefined'."); a warning in lax mode, an
error in strict mode, and the value at run time is `undefined`. Not reported: the call as a statement (also as the branch of `c ? f() : g()`,
after `ok && f()`, `x?.F()`), `x => f(x)` given to an `undefined lambda`. **`return` with a value in a method declared `undefined` is the
error `TC003`** (DECISIONS Nachtrag 22.12.2026 (3), point 4: "einen wert sollte man nicht returnen können, wenn die methode
undefined ist"), in lax and strict mode, also when the expression gives nothing (`return 5`, `return f()` with `undefined f()`): "'return' with
a value in a method declared 'undefined': it gives no value - write the expression as a statement of its own and 'return' without a value".
The same holds for the `return` statement of a block lambda written where an `undefined lambda<...>` is declared
(`undefined lambda<int> f = (int x) => { return x }`); an expression lambda (`x => x * 2`) is no return statement and still fits, as does a
lambda value of another type (`any lambda<int> g = ...; undefined lambda<int> f = g`).

**A lambda at run time** (DECISIONS Nachtrag 22.12.2026 (3), point 1: "Ja, das ist nötig."). A lambda value carries the
types of its parameters and of its result: those the lambda declares, those the declaration it was written for gave it (`int lambda<int> f =
x => x + 1`), for a method reference those of its method; the result of a lambda literal is what its body gives where the checker knows it (a
number, `bool`, `char`, `string`, a class, an enum). So `x is of (int lambda<int>)`, the cast `x!(int lambda<int>)`, a store into a variable,
a field or a parameter of a lambda type, a type argument (`List<int lambda<int>>` - a `List<string lambda<string>>` is another type) and the
choice of an overload (5.4.3) test the signature of a lambda that came through `any`: a parameter must take every value the declaration
passes ("The lambda takes 'string' as parameter 1, its declaration passes 'int' - a lambda must take every value its declaration passes."),
and the result must be what the declaration says ("The lambda gives 'string', its declaration 'int' - a lambda gives at most what its
declaration says."; an `int` for `float`, a derived class for its base, anything for `any` or `undefined` fit). A lambda without types
(`x => x` through `any`) fits every lambda type of its parameter count, and a result the lambda does not know (an array, a value of type
`any`, a lambda that ends without a value) is checked where it is called, as before.

**The result of a lambda type is a whole type** (DECISIONS Nachtrag 22.12.2026 (5)): with type arguments (`List<int>
lambda<int>`, `Dictionary<string, int> lambda`), an array (`int[] lambda<string>`, `byte[] lambda<int>`, `int[][] lambda`), `generic List
lambda<int>`, and a lambda type again (`int lambda<int> lambda<string>`: a lambda that takes a string and gives an `int lambda<int>`) - in every
declaration, in a type argument, in the cast `x!(List<int> lambda<int>)` and the test `x is of (List<int> lambda<int>) f`. The word `lambda`
after a lambda type is its type only before `<`, another `lambda` or a name on the same line (`int lambda<int> lambda = f` still declares the
variable `lambda`). The type checker checks the result as written (a `List<int> lambda<int>` is no `List<string> lambda<int>`; what a call
gives is a `List<int>`); at run time a lambda value is tested by the number of its parameters as before, and a call checks its result (above) against
the whole type: `List<int> lambda<any> m = (any x) => x` throws for a `List<string>` (`The result of the lambda 'm' is of type List<int>, not List<string>.`), an
`int[] lambda<any>` for an array of texts, an `int lambda<int> lambda` for a lambda with another number of parameters. The check is left out where the
type checker has proven the result of the lambda the variable holds.

**Units and arrays inside a lambda type.** A number among the parameter types can have a unit, as a parameter has: `undefined lambda<float:m> f`,
`undefined lambda<ref int:cm, List<float:km/h>> g`. A value of another dimension at a call is `TC006`, a value of the same dimension is converted, as at the call
of a method. **It counts at run time as well**, as the one of the result does (owner, 26.12.2026): `is of List<undefined lambda<float:m>>` is false for a
`List<undefined lambda<float:s>>` and for a `List<undefined lambda<float:cm>>`, and a lambda with an `(float:s x)` that comes through `any` into an
`undefined lambda<float:m>` is the `UnitMismatchException` where it is stored. A lambda whose parameter names no unit takes every unit; one of the same dimension fits, the lambda
converts the value. **The result can have a unit as well** (DECISIONS Nachtrag
25.12.2026 (10)), as the result of a method has: `float:m lambda<int>`, `int:cm lambda<string>`, `float:any lambda<int>`, `float:any m lambda<int>`, `float:m/s^2 lambda[]`.

- The literal: a result with another known unit, or with none, is `TC006` (`float:m lambda<int> f = x => 3s`); the call gives the value in the unit of the
  declaration (`x => 300cm` gives `3m`). Where only the run time knows the unit, the call checks and converts it (`UnitMismatchException`).
- A lambda value into another lambda type: the unit belongs to the type, nothing is converted between two of them, as an `int lambda` is no `float lambda`:
  an `int:m lambda<int>` is no `int:cm lambda<int>`, no `int:s lambda<int>` and no `int lambda<int>` (`TC001`). `int:any lambda<int>` takes every unit and
  `int:any m lambda<int>` every length; the other way round (from `int:any` into `int:m`) the call checks. As a type argument `List<float:m lambda<int>>`,
  `List<float:s lambda<int>>` and `List<float lambda<int>>` are three types.
- At run time the lambda carries the unit of its result where the checker knows it: `is of`, a cast and a lambda declaration that takes an `any` accept a unit of
  the same dimension (the call converts) and refuse another dimension, or a unit where the declaration has none and the other way round (the
  `UnitMismatchException` of the call, already where the lambda is stored or cast). A unit the
  lambda does not know passes, and the call checks. A parameter without a written type leaves the unit of an expression with it unknown
  (`x => x * 2s`; `(int x) => x * 2s` gives seconds).
- `lambda` after a number with a unit is the type only before `<...>`, `[]` with a name, or a name on the same line: `float:m lambda = 3m` declares the variable `lambda`.

A **width** stands nowhere in the result (`int[32] lambda<int>` is `E3208`): it says how a variable, a field or an array stores a number, so it is written there. `defined`
stands neither before a lambda type nor before its parameter types. **An array of lambdas** is written with the
brackets after the name in a variable, a field or a parameter (`int lambda<int> fs[]`), and behind the lambda type where no name follows: as a type
argument (`List<undefined lambda<T>[]>`, `Dictionary<string, int lambda<int>[]>`), as a parameter type of another lambda type and as the return type of a method
(`int lambda<int>[] Steps()`). Every lambda type is a type argument like that: after `new`, in a declaration, in `is of`, a cast and the type arguments of a call
(`F<undefined lambda<float:m>>(...)`).

Unlike other type annotations (SPEC 8.1: purely syntactic, not enforced at run time), for `lambda` the **number and the types of the parameters are
checked** wherever a lambda goes into a `lambda` declaration whose type checker could not prove it fits (5.1, *A lambda into a lambda declaration*):
in a declaration with an initializer, an assignment, a return, and in every function call for a parameter typed this way (right at the start of the
function body, before any user code runs; for a parameter typed by a type parameter at the call). If the number of parameters does not match, that is
a run-time error (`ArgumentException`), and so is a lambda parameter that does not take the type the declaration passes.

**Casts.** A value from `any` goes into a lambda declaration with a cast (5.1). `x!lambda` takes the whole type from the declaration it goes to
(`int lambda<int> d = raw!lambda` checks the lambda as `int lambda<int>`), `x!lambda<int>` names the parameters and takes the return type from there;
where no lambda declaration takes the value (`var v = raw!lambda`, an `any` parameter, an operand) that is the error `TC055`. The whole type is
written in parentheses: `x!(int lambda<string>)`, and `x is of (int lambda<string>) l` is its test (true when the lambda takes those parameters; the
result is checked at each call). As a type argument it stands without them, and one without parameters is `lambda<>`: `new List<int lambda<>>()`,
`x is of List<int lambda<>>`, `x!List<int lambda<>>`; `x is of lambda<>` tests that a lambda takes none. `x!lambda<int>` and `x is of lambda<int> l` in a test keep the parameter types and give `any` as the result.

**`ref` parameters**: `undefined lambda<ref int> f = (ref int x) => { x++ }` - the lambda gets the variable of the caller, as a
method with a `ref` parameter does (5.4.2), and `f(i)` is written without `ref`, as a call of such a method. `ref` stands in front of a parameter
of a lambda, of a lambda type and nowhere else (`List<ref int>` is an error); not in an expression tree. What can be passed is what a method takes: a
variable, a field, an element of an array or buffer; a value is the `ArgumentException` "Parameter 'x' is declared 'ref': ...".

- **`ref` stands on both sides or on none.** A lambda or a method with `ref int` fits no `lambda<int>` and the other way round. The lambda reads **and**
  writes the variable, so the type of a `ref` parameter is the same on both sides, as between a method's `ref` parameter and its argument: neither
  `ref Animal` nor `ref any` fits `lambda<ref Dog>`, a `ref int` no `lambda<ref any>`. `TC001`/`TC002`/`TC038`; a cast or a store from `any` checks the same
  at run time ("The lambda takes parameter 1 by 'ref', its declaration passes a value ..."), `is of` answers it, and a type parameter
  (`lambda<ref T>`) is what `T` stands for there. An interface's method and its implementation (`TC041`), overloads (5.4.3) and `where` (5.8) compare it too; an
  `out T` or `in T` of an interface cannot stand there (`TC052`).
- **A lambda literal writes `ref`:** `(ref x) => { x++ }` takes the type of `x` from the target; `x => { x++ }` for a `lambda<ref int>` is the error `TC002` - it
  would look like a change of the lambda's own copy. Where the type has a width (`ref int[8]`) the literal writes the type too.
- **A call whose lambda is typed** passes the variable exactly where the type says `ref`. Through `any` (or a lambda type without parameter types) it passes
  the variable where **some** lambda or lambda type of the program with as many parameters declares that position `ref`; a lambda that does not gets the
  value. (The rule of a method call, 5.4.2, without the name.) The first 16 parameters can be `ref`.
- Where the call becomes a message to the thread of the lambda's `on` object, a variable of this thread cannot go there: an `ArgumentException`.

**A lambda into a field.** What comes through `any` into a field of a lambda type (`any a = z; a.F = (string t) => t.Length` with `int lambda<int> F`) is checked where it is
stored, as at a property, a parameter or a variable: `Field 'F' is of type (int lambda<int>), not a lambda with other parameters or another result.`

## 5. Classes

### 5.1 Declaration & inheritance

- Single inheritance: `class Foo : Bar { ... }`
- `base(...)` in the constructor calls the parent constructor.
- `base.Method(...)` calls an overridden parent method.
- **`override`:** a method, a property or an operator of an object that replaces one of a base class (any class up the chain; the rule of 5.4.3
  "Overriding" decides which method replaces which) is marked `override`, after the access modifier: `public override string Speak()`,
  `protected override undefined Draw(UI.Root root, int x, int y)`, `public override int Count { get { ... } }`, `override bool operator==(any o)`.
  The access modifier is written and is the one of the member it overrides (5.1.1, `E4085`/`E4086`); operators have none.
  The type checker reports a missing `override` (`TC014`: a warning in lax mode, an error in strict mode) and an `override` that replaces nothing - a mistyped
  name, other parameter types, a property the base classes do not have (`TC015`, an error in lax mode too). It changes nothing at run time: every method is
  virtual as before. **The result** of the overriding method fits the one of the method it replaces, by the rule of the implementation of an interface's
  method (8.5): `Dog First()` replaces `Animal First()`, not the other way round; `string F()` over `int F()` is the error `TC041` (in
  lax mode too), marked `override` or not. A method without a written return type gives `any`, so it replaces only one that
  gives `any` or `undefined` (owner, 26.12.2026). A field that a base class declares, too, is the same field: its type is the same, with unit, width and
  `defined`, and it is not less accessible - `TC041` otherwise, in lax mode and in a package too (owner, 29.12.2026). Two **private** fields of one name are two fields, of any types,
  with the warning `TC074` (owner, 29.12.2026): the code of a class means the field of its own class. At run time the derived class's is called `Class_name`
  (`Shop_Till_n`), so access by name (`any`) finds the base class's. A property follows the rule of a property
  an interface declares (8.5, `E4066` there): a value type is the same, with its unit; a class may be a derived one where the replaced property only has
  `get`. Not marked: the implementation of an interface method (only interfaces declare it: `override` there is `TC015`), a method with other
  parameter types (another overload, 5.4.3), static members (they belong to their class; `static override` is a syntax error), constructors and destructors
  (both chains run). Code generated from markup follows the same rule: the handlers of a `.fxml` code-behind and `OnBuilt` of a circuit replace those of the
  generated base class (`public override undefined Ok(any sender)`).
- **Classes and interfaces go up, not down:** a value whose static type is a class or an interface goes - as a variable's initializer, an assignment,
  an argument, a return value, a field's initializer, an element - only where its own class or interface is declared, a base class of it or an
  interface it implements or extends (an upcast, no cast needed). The other directions are compile errors, in lax mode too: a
  *downcast* - an interface into a class that implements it, a base class into a class derived from it, an interface into one that extends it
  (`IShape s = ...; Circle c = s`) - needs the cast `s!Circle` (checked at run time: an `ArgumentException` for an object of another class); a class
  or an interface without such a relation in either direction (`Rock r = circle`) is no assignment at all. The code is the one of the place
  (`TC001`, `TC002` for an argument, `TC003` for a return value). Where a test proved it, no cast is needed: `if (x is of Circle)` narrows `x`
  (**is of narrows**, below). Only the classes and interfaces the type checker knows count (a class with a base it does not know may derive from
  anything).
- **Arrays and type arguments are invariant** ([TYPING](TYPING.md) 3.1, 3.4; since phase 2, an error in lax mode too, the code of the place): an
  array goes only into an array of the same element type, a generic class's object only into the same generic type with the same type arguments -
  `Shape shapes[] = circles`, `List<Shape> ls = circleList`, `Box<Shape> b = circleBox`, `Dictionary<string, Shape> d = byName` are errors like
  the downcast (`Circle cs[] = shapes`, `List<Circle> lc = shapeList`) and types without a relation (`Rock rs[] = circles`): the element type of
  an array and the type arguments of an object stay at run time, a wider view would let a `Shape` into the list of `Circle`. A method that only
  reads takes an `IEnumerable<Shape>` or an `IReadOnlyList<Shape>` - an interface that declares `out T` (8.5): both take a `List<Circle>` and a
  `Circle[]`; one that writes takes the exact type. A new container of another type is a typed copy (`copy!List<Shape> circles`, 2.4). The message says why: "Cannot assign a value of type 'List<Circle>' to 'ls' of
  type 'List<Shape>': its type argument 'Circle' is no 'Shape' - the type arguments of 'List' are invariant; a reader takes an
  'IReadOnlyList<Shape>' or an 'IEnumerable<Shape>'". No cast helps (`x!List<Shape>` of a `List<Circle>` always fails, `TC013`): make a new array
  or list and copy the elements (with `x!Circle`). Through `any` the run time checks the same - `List<Shape> ls = anyValue` of a `List<Circle>` is
  the `ArgumentException` "... is of type List<Shape>, not List<Circle>." -, and what is stored through `any` is checked by the object itself
  (`shapes[0] = new Shape()` into an array of `Circle`: "An element of an array of Circle must be of type Circle (or undefined), not Shape."), in
  the VM and natively. Numbers, strings and the other value kinds as element types are not converted either ([TYPING](TYPING.md)
  4.1, phase 3): an `int[]` is no `byte[]`, `float[]` or `IEnumerable<float>` - `byte b[] = ints` is `TC001` with the fix in the message,
  `copy!byte[] ints` (a new buffer, every element checked) or `copy$byte[] ints` (cut); an `IEnumerable<T>` takes an array, a buffer or a string only by its exact element type.
  **`any` as an element type is a type of its own** (DECISIONS Nachtrag 22.12.2026 (2): "Das soll wie bei List<any> streng
  werden"): an `any[]` is an array without an element type - an `int[]` is no `any[]`, nor the other way (`any xs[] = ints`, `int is[] = anys`,
  `Len(ints)` for `Len(any a[])`: `TC001`/`TC002`/`TC003` in lax mode too), as a `List<int>` is no `List<any>`. A literal is made for its
  target (`any xs[] = [1, 2]`; a literal whose values have no common type, `int a[] = [1, x]` with `any x`, is typed by its target too and the
  run time checks each element, as before), `copy!any[] ints` makes an array without an element type of a typed one, `x!int[]` types one. Through `any`
  the run time checks the same: "An array of int cannot be stored where an array of any is declared: ...", `ints is of any[]` is false,
  `ints!any[]` throws. A method that takes arrays of every element type declares `any a` (or `class a`, an `IEnumerable<T>`, a `T a[]` of a
  generic method) - there is no spelling for "an array of whatever element type". Of an array of arrays (`any g[][]`) the run time checks
  the outer array only.
  **`generic X` inside another type** (the same decision: "generic List in List<int> soll einen cast brauchen"): a `List<generic List>` is no
  `List<List<int>>`, nor the other way, at every depth - the cast (`x!List<List<int>>`) and `is of` test it.
  **The declared variance decides for `any` too** ("Das sollte korrigiert werden"): `ISink<int> s = new Sink<any>()` is allowed for an
  `in T` (a sink of every value is a sink of ints); `ISource<int> s = new Src<any>()` of an `out T` stays an error.
- **`any` and `class` need a cast into a specific type:** a value whose static type is not known goes into a class, an interface, an enum,
  `int`, `float`, `bool`, `char`, `word`, `string`, an array of these or a lambda type (`lambda<int>`, `lambda<T>`) only with a cast (`a!Circle`, `a!int`, `a!string`, `a!int[]`, `a!lambda<int>`) or where a
  test narrowed it (`if (a is of Circle c)`): otherwise a warning in lax mode and an error in strict mode (a value of a type the checker knows that does not fit is an error in both modes, 3.1) (`TC001`/`TC002`/`TC003`, the code of
  the place), at every place a value is assigned. One rule for every value whose type is not known: a declared `any` (a variable, a parameter, a
  field, a result declared `any`, a `var` initialized from one), the type `class`, and a value the checker has no type for - an element of a raw
  `List`, a member read or a call on `any`, the result of a native without a declared type, a member of a value of a type parameter. The value is
  still checked where it is assigned, at run time, as before. Method calls and member reads on such a value stay dynamic (`a.radius`). Not
  reported: a lambda going into `lambda` without parameter types, `any` itself, a value of a type parameter, a value that is known to be a number of either kind (`int` or `float`), and a
  value whose expression already has an error (an unknown member, a wrong call) or that is a `throw` (it has no value). The checker knows some
  results the prelude declares `any`: `Math.Abs`, `Math.Min`, `Math.Max`, `Math.Clamp` of values of one number type (with the same unit) and
  `Math.Round`, `Math.Floor`, `Math.Ceiling` of one have that type; `"5".TryToInt()` is an `int : any`, `TryToFloat()` a `float : any`;
  `Mode.Name(v)` of an enum is a `string`; `x + "text"` is a `string` unless a class has its own `operator+`.
  The hint of the message says what the cast does: `!int`, `!float`, `!char` and `!word` **convert** (`2.6!int` is 3, rounded half to even like
  `Convert.ToInt32`: `2.5!int` is 2, `3.5!int` is 4) and throw where the value does not fit (3.1) - where the value must already be the number, test it instead (`if (x is of float f)`);
  `!Circle`, `!string`, `!bool` and the array casts only check.
- **`is of` narrows**: where `x is of T` succeeded, the static type of the local variable or parameter `x` is `T` - `T` a
  class or an interface `x`'s type is a base of (or `x` is `any`, `class` or a type parameter), an enum, `int`, `float`, `bool`, `char`, `string`
  or `word`. That is: the `then` of an `if`, the body of a `while`, the right side of `&&` and the rest of an `&&` chain in a condition, the
  `else` of a negated test (`if (!(x is of T))`) or of a `||` chain of negated tests, the statements after an `if` whose `then` leaves (`return`,
  `break`, `continue`, `throw`) when its test fails, and the true branch of a conditional expression (`x is of Circle ? x.radius : 0`). An
  assignment to `x` (`x = ...`, `x++`, passing it to a `ref` parameter) ends the narrowing from that statement on; in a loop body that assigns it,
  for the whole loop. Not narrowed: fields and properties (`this.shape`, `p.element`), elements and calls (each read may give another value), a
  global variable that a method or a lambda assigns, and the code of a lambda or a method around which the test stood (it may run later). The
  narrowing changes no run-time behavior; only the checks of the type checker see it.

### 5.1.1 Access: `public`, `private`, `protected`

- A **field, property or method** of a class (also a `frozen`, an `actor`, a `class extends`; static ones too) **without an access modifier is
  private**: only the code of its own class uses it. `public` makes it usable everywhere, `protected` in its class and the classes derived from it
  (an object of the class or of a derived one). The rule is about the code, not the object: a method of `Account` may use the private members of
  another `Account`; a lambda written in a method is code of that class - also one bound with `on target`: the members of the target it reaches
  (`func () on w => { Count }`) need the access of the class the lambda is written in, not of the target's class.
- A **constructor** without a modifier is **public** (`private construct()`/`protected construct()` restrict it).
- **Classes, interfaces, enums** and the values of an enum have no access modifier: they are public. The methods and properties an **interface**
  declares are public.
- **Operators** (`operator+`, `operator==`, `operator[]`, ...) are public and are written without a modifier (one before them changes nothing).
- The backing field of an auto-property is private; a **specialization** `Add<int>(...)` without a modifier has the access of its generic method.
- **Interfaces:** the method or property that implements an interface member must be written `public` - without a modifier it is private, the
  compile error `E4063` (8.5 "`interface`").
- **`override`** writes its access modifier (`public override ...`), and it is the access of the member it overrides: without one `E4085`, another one
  `E4086` - as in C#. A **private member cannot be overridden** (`E4087`): every method is virtual, so the code of the base class would call the override,
  which is not its own private member.
- **A `protected` override:** which method runs is decided by the object (the override of its class, else the nearest one up the base chain), who may
  use it by the declaration seen at the place of the call: the nearest one from the type known there upwards. The base class calls `this.Size()` on
  every object, also where a derived class overrides `Size`; a sister class may use it through the base class (`Shape s`), not through the class that
  overrides it (`Square s`: `TC012`). Where the type is not known (`any`, reflection) the class of the calling code has to be the class that
  declares the member first, or derived from it. (Until 30.12.2026 the run time asked the class of the override: an `AccessDeniedException` from the
  code of the base class.)
- **Checked:** at compile time wherever the class of the object is known (`TC012`, in lax mode too); for a value of type `any`, a member a bound lambda
  reaches through its target, and the reflection (`Reflect.Get/Set/Call/New`, `Member.Get/Set/Call`) at run time: `AccessDeniedException`
  (`#performance` leaves the run-time checks out). `Member.Access` of the reflection says `"public"`, `"private"` or `"protected"` - a member without a
  modifier is `"private"`. VM and native backend check the same.
- **Who reads public members only:** the bindings of markup and `UI.Element.Bind` (they go through the normal access check), the `PropertyGrid` and the
  columns of a `DataGrid`/`ListView` (`Member=`) use the public members of an object, as in C#. The serializer (`json`) and the data mapping (`data`)
  stay as they were: they write and read the instance **fields** of an object whatever their access (`[NonSerialized]` leaves one out) - an object
  written to a file keeps its private state; the data model generator writes its fields public anyway. The code generated from markup is a base class
  of the code-behind: its elements with a `Name`, `UIRoot`, `Window`, `Framebuffer`, `View`, `DataContext`, its handlers and `Run`/`Show`/`Open`/`Attach`/
  `SetDataContext` are public, its helpers (`fx...`) private; the code-behind overrides the handlers with `public override`, and the members its
  bindings name (of the data context or of an element) are public. The same for the classes generated from schematics (`public override undefined
  OnBuilt()`, public fields of the named parts and ports) and from data models (public fields, `Model`, `Context`).
- **Tests:** the driver of `forge test` calls the methods with `[Test]`, `[PrepareTest]`, `[CleanTest]`, `[PrepareTesting]` and `[CleanTesting]` whatever their
  access (they may stay without a modifier).

### 5.1.2 Naming (a style convention)

**Public members - fields, properties, methods, events - are written in PascalCase** (`Message`, `StackTrace`, `Count`, `Add`, `Changed`); private
members, parameters and locals are usually camelCase (`message`, `count`). This is a convention of style - an unwritten law the prelude, the standard
packages and the documentation keep -, **not a rule of the language**: the compiler does not check it and reports nothing (no error, no warning, no
diagnostic in any mode), and a lowercase public member works as before. Since December 2026 the exceptions of the prelude follow it (7.1:
`Exception.Message`, `IndexOutOfBoundsException.Index`/`Length`, `UnitMismatchException.ExpectedUnit`/`ActualUnit`, `StackFrame.Function`/`File`/`Line`), and so do the
public members of the standard packages, the tools and the examples. What stays lowercase is not a public member of the code: the object name that
`Name="..."` gives an element in markup (it names an object, not a member of the class), the keys of data formats (JSON, SQL columns, i18n keys), and
protected or private fields (`Exception.message`, which the runtime reads by name).

### 5.2 Constructor

```
class Foo : Bar {
    construct(int x) : base(x) {
        // ...
    }
}
```

### 5.3 Destructor

```
class Foo {
    destruct() {
        // clean-up work, called during cascade deletion through ownership
    }
}
```

For a derived class the **whole chain** of destructors runs: first that of the
derived class, then that of each base class (as in C#) - a class without its own
`destruct()` therefore still cleans up with that of its base class.

An object whose **constructor ends with an exception** never came to be: its
`destruct()` does not run (neither that of its class nor those of its base
classes) - what it already owns and its fields are freed as usual when it goes
(with the scope that held it, usually the statement's temporaries). A constructor
that catches the exception itself and returns normally makes a normal object.

### 5.4 Method overloading

```
class Calculator {
    int Add(int a, int b) {
        return a + b
    }

    int Add(int a, int b, int c) {
        return a + b + c
    }
}
```

Several methods with the same name are allowed as long as they differ in the
**number of parameters** or in the **types** of their parameters (5.4.3). Two
methods with the same name, the same number of parameters and the same
parameter types in the same class are an error (an untyped parameter and a
type parameter count as the same type there, and so do two spellings of one
fully qualified type: `Point` and `Geo.Point` in the namespace `Geo`; the type is the full type - `int a[]` and `string a[]`, `List<int>` and
`List<string>` are different types, 5.4.3). A derived class can add
overloads without hiding the inherited overloads of the base class – the call
searches across the whole inheritance chain for the overload that matches the
arguments.

A name is either **static or for instances**, not both: a class may not declare
`static bool Inside(R a, R b)` next to `bool Inside(int x, int y)`, and a
derived class may not add an instance method named like a static method of a
base class (or the other way round) - `E4076`, also in packages, where it stops
the package from being built. The rule holds for every member with a name -
methods, fields and properties, also one of each kind (`static int n` next to
`int n`, a static property next to an instance method). A field or a property is
declared once in a class (`E4077`). (Otherwise `R.Inside(a, b)`, `r.Inside(a, b)` and
`Inside(a, b)` inside the class would choose between them by how they are
written.)

**Constructors** work the same way – several `construct(...)` with
different numbers or types of parameters in the same class:

```
class Point {
    int x
    int y

    construct() { this.x = 0; this.y = 0 }
    construct(int x, int y) { this.x = x; this.y = y }
}
```

(unlike methods, however, without a base class chain – `new Derived(...)`
only ever uses Derived's own constructors, never those of the base class.)

### 5.4.1 Optional parameters

```
string Greet(string name, string greeting = "Hello") {
    return greeting + ", " + name
}

Greet("World")             // "Hello, World"
Greet("World", "Howdy")    // "Howdy, World"
```

A parameter can get a **default value** (`= expression`), which is
used if the call supplies fewer arguments. Optional
parameters must be contiguous at the **end** of the parameter list – no
required parameter after an optional one. Applies to methods, constructors
and lambdas alike. A parameter is written like a variable:
`Type name` (the type before the name, as with `int x`), optionally followed by
`= default value`. The earlier notation `name : Type` no longer exists.

```
f(int x = 42) { ... }
```

The default value expression only sees its own context + global +
`this` (like a field initializer) – **not** the other parameters
of the same function, since it is evaluated independently of them (only at the actual
call, if the argument is missing).

### 5.4.2 Passing arguments: reference or copy, `ref`

What a parameter receives depends on the kind of the argument:

- **Objects and arrays (also byte buffers) are passed by reference.** The function works on the very same instance; nothing changes about its owner (2).
  Whoever wants a copy writes `flat x` or `copy x` in front of the argument (2.4).
- **Basic types (`bool`, `int`, `float`, `char`) and strings are copied.** Assigning to the parameter does not change the variable of the caller.
- **`ref`**: a parameter declared with a leading `ref` is passed by reference, whatever its type. The function reads and writes the variable of the caller itself.

```
class Util {
    public static Swap<T>(ref T a, ref T b) { T t = a; a = b; b = t }
    static Add10(ref int x) { x = x + 10 }
}
var p = 1
var q = 2
Util.Swap(p, q)        // p = 2, q = 1 - no marker at the call: the declaration of the parameter decides
Util.Add10(arr[3])     // a variable, a field (`obj.n`, a bare field name in a class) or an array/buffer element
```

- The call needs **no marker**: when the parameter is declared `ref`, the passing is implicitly by reference. The argument has to be a **variable, a
  field - also a static one, `Class.field` - or an element of an array or buffer** (`a`, `obj.field`, `a[i]`); what is `readonly` is an error, since the method may write it (31.12.2026) - a field, also a static one, is `E4052`, a variable `E4051`, a field of a frozen object `TC026`; a constructor may give a `readonly` field of its own object (8.6), and where the method is not known before the call the `readonly` thing goes there as a value; a value (`Util.Add10(5)`) is an `ArgumentException` when the function starts ("Parameter 'x'
  is declared 'ref'", catchable in the VM and natively). A `ref` argument can be handed on to another `ref` parameter. `copy x`/`flat x` do not combine with `ref`.
- **`ref` is invariant:** the variable has exactly the type of the parameter; every other known one is the error `TC002`, in `lax` too. The method reads the variable and writes it, so neither a narrower nor a
  wider type is safe:
  - `ref any x` (also `ref x` without a type) takes only a variable of type `any` - it could store a text in an `int`. A method for every type is generic: `Swap<T>(ref T a, ref T b)`; `T` is exactly the type of the
    variable, so two variables of different types do not fit;
  - `ref Animal` takes no variable of the derived class `Dog`, `ref IShape` none of a class that implements it, `ref List<Animal>` no `List<Dog>`, `ref float` no `int`, `ref int` no `int[8]`;
  - the width counts too (owner, 26.12.2026): `ref int` takes no `int[8]`, `byte` or `int[16]` variable, field or element of an `int[8][]` (the method could store 1000), `ref int[8]` no `int`, `ref float` no `float[32]`. The
    width of the program is the plain type (`int[64]` is `int`, with `#intwidth 32` it is `int[32]`). In a derived class `F(ref int[8] x)` does not override `F(ref int x)` (`TC015` with `override`);
  - `ref int` takes no `defined int` variable (the method could store `undefined`), `ref defined int` no `int` (it may be `undefined`). A `var` counts as what it is typed to at that place;
  - the type of a variable is the declared one, not what a test in front of the call says of its value (`if (x is of Dog d)`).
  The same holds for fields and elements as arguments, for constructors, static methods and lambdas (4.3). An overload that does not fit by a `ref` parameter is no candidate for the type checker (5.4.3). A property is no
  variable: passing one is `TC002`.
- What a `ref` parameter with a type gets from a variable of type `any` is checked at the call like the value given to a parameter without `ref` ("Parameter 'x' is an
  int, not String."); a converted value (an int for a `ref float`, the text for a `ref string`) is written back into the variable.
- **A receiver of unknown type** (`any o; o.M(i)`, a lambda in an `any` variable) changes nothing: a variable that is declared with another type than the parameter is the `ArgumentException` "Parameter 'x' is declared
  'ref string': a variable declared 'int' cannot go there - ..." when the method starts, and the variable keeps its value. For a `ref T` the type is what `T` stands for in the object or the call; there only the kind, the class
  and whether it is an array are compared, not a width, a unit or type arguments, and nothing where `T` is not known.
- With **named arguments** the name says which argument goes to the `ref` parameter, not its place: `o.P(s: "a", n: i)` with `P(ref int n, string s)` writes `i`.
- `ref` is possible for the parameters of **methods, constructors and lambdas** (4.3; not for `extern` functions and operators), also with a unit
  (`ref int len : mm`, checked at the call and on every assignment), but a `ref` parameter **cannot have a default value**. The first 16 parameters of a call can be `ref`.
- **`ref` and actors:** a call of an actor's method is a message that the actor runs later, in its own thread. It would write into a variable of the caller that may be gone by then, beside the caller's thread. Nothing
  checks this at run time; the type checker reports it:
  - `TC061`, an error: a call with a `ref` argument on another actor without `await` (`counter.Add(i)`, also inside `fire`). `await counter.Add(i)` is right: the caller waits, so the variable lives until the method is done.
  - `TC062`, a warning (also in `strict`; `#nowarn TC062` switches it off): a `ref` parameter of a public method of an actor, at the declaration; a method reference to such a method; a lambda with a `ref` parameter
    bound to an actor (`on`); a call without `await` of the actor's own method with a local variable (`this.Add(i)`, `Add(i)` - also a message to itself); `await ... until ...`, which may end before the method; and
    `fire Add(i)`, whose thread gets a copy of the variable, so that what it writes is lost.
  Private and protected methods get no warning at the declaration (only the actor calls them), nor does `base.Add(i)`, which is an ordinary call. Calls through `any` are not seen.
- A lambda that is created inside the function captures the **value** of a `ref` parameter (4.2.1), not the reference.
- A call is bound to its method only at run time (by name and number of arguments). The caller therefore passes the reference when **any** method of this name
  and number of parameters declares that position `ref`; a method that declares it without `ref` receives the value (a copy for basic types and strings).
  Which overload runs is chosen by the declared type of the variable too (5.4.3, "`ref` parameters").
- `ref` is a word only in front of a parameter; as a variable name it stays possible.

### 5.4.3 Overloading by parameter type

Overloads may have the same number of parameters when their parameter types
differ. The overload that runs is the one **closest to the given values**. The
values decide at run time (a variable of type `any` holds whatever it holds
then); the type checker makes the same choice where it knows the types of the
arguments, and uses the return type of that overload.

```
class Show {
    public static string Of(int x) { return "int" }
    public static string Of(float x) { return "float" }
    public static string Of(string x) { return "string" }
    public static string Of(Animal a) { return "animal" }
    public static string Of(Dog d) { return "dog" }
    public static string Of(IShape s) { return "shape" }
    public static string Of<T>(T x) { return "generic" }
}
Show.Of(1)              // int
Show.Of(new Puppy())    // dog (Puppy : Dog : Animal - the closest class)
Show.Of(new Square())   // shape (Square implements IShape)
Show.Of('c')            // generic
Show.Of<string>("x")    // generic - written type arguments mean the generic method
```

Per argument the closeness is, from the closest:

1. the exact basic type (`int`, `float`, `bool`, `char`, `string`, `word`, a lambda,
   an array) or the exact class of the object - with its full type, see "The full type" below,
2. a base class of the object – the closer in the chain, the better,
3. an `int` for a `word` parameter (the store converts it; where the type checker knows the argument is an `int`, only a literal that
   fits goes without `!word` - 8.10a), then an `int` for a
   `float` parameter (both rank with a distant base class: below the exact type,
   above everything that follows); a `float` never goes into a `word` parameter,
4. an interface the object implements,
5. a type parameter (of the method or the class; its `where` conditions and a
   known type argument must fit),
6. `class` (any object),
7. an untyped or `any` parameter.

An **enum** is a type of its own here (DECISIONS D8, Nachtrag 14.12.2026): `M(int x)` next to `M(Color c)` and `M(Color c)` next to
`M(Shade s)` are overloads; the same enum twice (also spelled `Side` and `Geo.Side`) is the same signature (`E4000`). A value of an enum fits a parameter
of exactly its enum, like an exact basic type (1.); a number fits no enum parameter, and where the type checker chooses by the static types an
enum value fits no `int` parameter either (no implicit conversion, as for an assignment: `TC001`/`TC002`). Where the values decide (`any`), a value of an
enum that has no overload of its enum still goes into an `int` parameter - as it does into a single method (it is its number there, 8.10b) - ranked
just below the exact type, above the `int` for a `word` or `float` parameter (3.). So with `F(int a, int m = 0)` next to `F(int a, Color m)`,
`F(1, 1)` runs the first and `F(1, Color.Red)` the second, also when the argument is an `any`; a method reference chooses by its target type
(`lambda<Color>` the enum overload, 4.2.2). Constructors are overloaded the same way.

```
class Show {
    public static string Of(int n) { return "int" }
    public static string Of(Color c) { return "color" }
    public static string Of(Shade s) { return "shade" }
}
Show.Of(2)               // int
Show.Of(Color.Red)       // color
any v = Shade.Dark
Show.Of(v)               // shade
Show.Of(Color.Red!int)   // int
```

**The full type** (DECISIONS Nachtrag 22.12.2026, [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md)). The signature of an overload is the **full type of each
parameter**, the type the relation of 8.10 compares everywhere else: an array with its element type at every depth and its width (`int[]`,
`string[]`, `Dog[]`, `int[][]`, `int[8][]`), a buffer as its own type (`byte[]`, `word[]`), a generic class or interface with its type arguments
(`List<int>`, `Dictionary<string, List<int>>`, `IEnumerable<Dog>`), a lambda type with its parameter and return types (`bool lambda<int>`), a
number with its unit (`float:m`). Two methods of one name and one parameter count are the same signature (`E4000`) only if every parameter has the
same full type; the name of a parameter, `defined` (8.10b) and a default value are no part of it.

```
class S {
    public static string F(int a[]) { return "int[]" }
    public static string F(string a[]) { return "string[]" }
    public static string F(any a[]) { return "any[]" }
    public static string G(List<int> l) { return "List<int>" }
    public static string G(List<string> l) { return "List<string>" }
    public static string H(int a[]) { return "array" }
    public static string H(byte a[]) { return "buffer" }
}
int xs[] = [1, 2]
S.F(xs)                   // int[]
S.F(["a"])                // string[] - a literal with values has the type of its values
any a = xs
S.F(a)                    // int[] - the array carries its element type
S.G(new List<string>())   // List<string>
S.H(new byte[4])          // buffer
```

An argument fits a parameter if the relation lets it be passed there without a cast - arrays and type arguments are invariant, so a `Dog[]`
fits `F(Dog a[])` and not `F(Animal a[])`. Among the overloads that fit, the full types slot into the order above:

- **Exact** (1.): an `int[]` for `int a[]`, a `List<string>` for `List<string>`, a byte buffer for `byte a[]`, a `float:m` for `float:m`.
  Just below the exact type, in this order: a number with another unit of the dimension (`3cm` for `float:m`, converted) or for a parameter that
  names only the dimension; a number with a unit for a parameter that declares none;
  `generic X` (every `X<...>`) for an object of `X`; a parameter typed with a type parameter (`T a[]`, `List<T>`); and, where the values decide, a lambda type for a
  lambda with another number of parameters (as before: its call throws; the checker takes such a lambda for no overload). All of them rank
  above a base class.
- **An interface** with type arguments ranks where interfaces rank (4.), by its variance: a `List<Dog>` fits `M(IEnumerable<Animal>)`
  (`out T`), behind an exact `M(List<Dog>)`; an array fits `M(IEnumerable<int>)` behind `M(int a[])`.
- `class`, then `any`, as before.

**Literals.** A literal with values is typed by its values first (a float value makes it a `float[]`, else `int[]`; strings a `string[]`;
bools a `bool[]`; mixed values an `any[]`) and then ranked like a typed array: `S.A([true])` with only `A(int a[])` and `A(string a[])` is
`TC002` - no overload takes a `bool[]` (DECISIONS Nachtrag 22.12.2026 (5)). An argument that has no type of its own does not choose: the
empty literal `[]`, a literal whose values fit the element types of two overloads only by taking the type of the parameter (`W([1, 2])` with
`W(byte a[])` and `W(float[32] a[])`), a lambda whose parameters have no types. Where two overloads that differ in that parameter fit it
equally, the call is the compile error **`TC056`**, in lax mode too - a cast (`[]!int[]`, `[1, 2]!byte[]`) or a variable of the type says which
is meant, a lambda writes the types of its parameters. Where the overloads declare one type there, the argument takes it as for a single
method.

**An array without an element type** - one that came through `any` (`any a = [1, 2]`), an `any x[]` - fits only an `any[]` parameter, always:
there is no exception to "a cast is required" (DECISIONS Nachtrag 22.12.2026 (5)). If no overload takes the call, it throws an
`ArgumentException` that asks for the cast: `No overload of 'F' takes an array without an element type (...) - say the element type with a
cast ('x!int[]') or pass a typed array.` An array the checker passes to the typed array parameter of the overload it chose (a literal, a
`var`, a cast `x!float[]` beside arguments of type `any`) is typed as that parameter at the call, so it reaches that overload. An `any a[]`
parameter takes an array without an element type and no other (5.1: an `int[]` is no `any[]`).

**What the run time cannot tell apart stays `E4000`**, and the message says why (`... the two differ only in parameter 1 ('int' next to
'int[8]'), and the run time does not tell two values apart by that ...`): the width of a single number (`int n` next to `int[8] n`,
`float` next to `float[32]`; a value carries no width). The width of the numbers of an array inside a type argument (`List<int[8][]>` next to
`List<int[]>`) and the unit of the numbers inside an array of arrays (`float:m a[][]` next to `float:s a[][]`) are told apart since 23.12.2026.

**A number as a type argument keeps its width and its unit at run time** (since 23.12.2026): a `List<byte>` is no `List<int>`, a
`List<int[16]>` no `List<int[8]>`, a `List<float[32]:m>` no `List<float:m>` - for `is of`, for a cast, for a parameter and for the choice of
an overload (`F(List<int> l)` next to `F(List<byte> l)` are overloads). What reaches a `T` of such an object through `any` must fit: a value
of the kind that does not fit the width is the `OverflowException` of the checked conversion (`300 does not fit 'byte' (0 to 255) ...`), a
`float` into a `float[32]` is rounded to it, the unit is adapted first (`2km` into a `List<int[16]:m>` is `2000m`, `70km` does not fit).
Read as an enumeration, a narrow array stays what it was: an `int[8] a[]` is an `IEnumerable<int[8]>` and an `IEnumerable<int>`, a buffer an
`IEnumerable<byte>` and an `IEnumerable<int>` (`T` is `out`, a narrow number read as an `int` loses nothing); an `int[]` is no
`IEnumerable<byte>`. An array made inside the class with `new T[n]` stays an array of the plain kind (`int`, `float`).
The `T` of `class extends T[]`, of a `T a[]` and of an `IEnumerable<T>` that takes an array is the element type with its width and its unit: `byte`
for a buffer, `int[16]` for an `int[16] a[]`, `float:m` for a `float:m a[]` - `bytes.ToList()` is a `List<byte>`. `T is of int` asks for the kind and
stays true for every width. `int[64]` and `float[64]` are the plain kind (`int[64]` only where the program's `int` has 64 bits, 8.2.2). The type checker compares the same way: a `List<int[16]>` where a `List<int>`
is declared is `TC001`.

**`x is of T` and `x!T` with a type parameter** (of the class or of the method, in its lambdas too) ask for the type argument that runs. `x is of T` is `true` when the value is one as it is: its kind and width, exactly its unit (`300cm`
is no `int:m`, `3` no `float`), its class or interface, the type arguments of a `List<int>`, an array of exactly the element type; `undefined` is `false`.
`x!T` checks and converts like a declaration `T v`: an `int` becomes a `float`, a number goes into the unit (`300cm!T` is `3m`), an enum value becomes its
number, any value its text for a `string`; anything else is the `ArgumentException` of a cast ("Cannot convert a value of type 'String' to 'int'."), a
unit of another dimension or a number too large the exception of the declaration. `undefined` stays `undefined`. `x is of T[]` and `x!T[]` follow
the rules of the array cast. A type argument that is `any` or not known at run time refuses nothing (`x is of T` is `true` for every value but `undefined`,
`x is of T[]` for every array): a raw `new Box()`, a call through `any` or a method called without its type arguments being found.

**Arrays by what their elements are.** An array of rank 1 carries the unit of its numbers, the type arguments of its objects, the signature of
its lambdas, and `class`: `M(float:m a[])` next to `M(float:s a[])`, `G(List<int> a[])` next to `G(List<string> a[])`, `L(int lambda<int>
a[])` next to `L(string lambda<string> a[])` and `C(class a[])` next to `C(any a[])` are overloads, chosen by the checker and, through `any`,
by the array (`new class[n]` and `new any[n]` make an array without an element type; the declaration `class cs[]` types it). `generic List a[]` takes the array made as one (a `List<int>[]` is no `generic List[]`, arrays are invariant), and an array of
numbers with a unit is no array of plain numbers.

**A type parameter in the type arguments of the elements.** `Rows<T>(List<T> l[])` and a field `List<T> Rows[]` of a class `Box<T>` take an array of
what `T` stands for there: a `List<Dog>[]` for `T` = `Dog`, no `List<Cat>[]` and no `List<Animal>[]` (arrays are invariant). A call that does not give
`T` binds it to what the array has. An array of lambdas with a type parameter in their types is checked the same way since 25 December 2026:
`undefined lambda<T> l[]` takes an `undefined lambda<Dog>` array and no array of `undefined lambda<Cat>`; where `T` is `any` or not known, only the number of the parameters
counts. So are arrays of arrays, `T a[][]` and `List<T> l[][]` - except where `T` is `any`, `byte` or `word` or not known. Static
code of a generic class does not know its `T`: nothing is checked there.

**An array of a type parameter as a type argument.** `new List<T[]>()` in a class `Box<T>` or a method makes a list of what `T` stands for: a
`List<Dog[]>` for `T` = `Dog`, a `List<float:m[]>` for `float:m`, a `List<int[][]>` for `int[]` - and so for `Dictionary<string, T[]>`, `x is of
List<T[]>`, a base class `List<T[]>` and `defined T[]`. Where `T` is `any` or not known, it is a `List<any>`. The width counts here too: a
`List<int[8][]>` is no `List<T[]>` of a `Box<int>`.

**A lambda type with a type parameter as a type argument.** `new List<undefined lambda<T>>()` in a class `Box<T>` or a method makes a list of the lambda type `T`
stands for: a `List<undefined lambda<Dog>>` for `T` = `Dog`. The same holds for a result (`T lambda<int>`), for types with `T` in them (`undefined lambda<List<T>, T[]>`), `ref T`,
base classes, `is of` and casts. Where `T` is `any` or not known, the list takes lambdas with that number of parameters. A parameter `List<undefined lambda<T>> l` of a call
that does not know `T` takes every list.

**Lambda types.** A lambda carries the types of its parameters and of its result at run time (those it declares, those its target gave it;
a method reference those of its method), so methods and constructors are overloaded by the types of a lambda (`L(int lambda<int> f)` next to
`L(string lambda<string> f)`, `construct(int lambda<int> f)` next to `construct(string lambda<string> f)`): the checker chooses by the types
of the lambda, and the call (also a `new`) carries that choice (it calls exactly that overload; an override of it in the object's class is
called). A **method reference** chooses the overload whose lambda type its method fits (`S.L(S.Twice)`; of an overloaded method the pair
that fits); when several fit it is `TC056`, when none does `TC038` (4.2.2). A lambda that came through `any` chooses by its signature. A
lambda without types (`x => x`) fits every lambda type of its parameter count: where two overloads then differ only in the types of the
lambda type, the call throws an `ArgumentException` (`The overloads of 'L' differ only in the types of a lambda parameter, and a lambda that
came through 'any' does not say which is meant - say its type with a cast ('f!(int lambda<int>)').`).

**`ref` parameters** (DECISIONS Nachtrag 25.12.2026 (5)). `ref int`, `int` and `ref string` are three types: `F(ref int x)`, `F(int x)` and `F(ref string x)` are
overloads. An overload with a `ref` parameter is a candidate only for a variable, and only if the variable is **declared with exactly the type of the parameter** (5.4.2) - for the type checker and at run time alike:

```
class S {
    public static string I(ref int x) { return "ref int" }
    public static string I(string x) { return "string" }
    public static string H(ref int x, int k) { x = k; return "ints" }
    public static string H(ref string x, string k) { x = k; return "strings" }
}
int i = 1
string s = "a"
any k = "new"
S.I(i)       // ref int
S.I(s)       // string - never the variable of another type
S.H(s, k)    // strings
S.H(i, k)    // ArgumentException: only H(ref int, int) can take `i`, and `k` holds no int - `i` stays 1
```

- The address the call passes carries the declared type of its variable, so a receiver of type `any`, a constructor, a method of an actor and a method reference choose the same way.
- A variable of type `any` has no such type: it fits by what it holds, like a value given to a parameter without `ref`, and is checked at the call (5.4.2). An `any` variable is the only one a `ref any` takes.
- Named arguments are compared with the parameters of their names (`o.H(k: 2, x: i)`); an overload without such a name, or with a parameter that gets neither an argument nor a default value, is no candidate.
- The closeness: just behind the same type without `ref` (`F(int x)` runs beside `F(ref int x)`), before everything that converts (`W(ref int x)` beside `W(float x)` takes an `int` variable by `ref`); `ref T` ranks as a type
  parameter, `ref any` as `any`.
- A value (a literal, a result; also every argument of `Reflect.Call`) is no variable: no overload with `ref` there is a candidate.
- When no overload fits, the first one whose `ref` parameters have the types of the variables says what does not (its checks throw); when there is none, the call throws the `ArgumentException` "No overload of 'H' takes
  the variables given to its 'ref' parameters: a variable must have exactly the type of the parameter."
- `F(ref any x)` beside `F(any x)` and `F(ref T x)` beside `F(T x)` stay `E4000`. In a derived class `F(int x)` does not override `F(ref int x)` (`TC015` with `override`), it is another overload.

So between a derived class, its base class, an interface and a generic
parameter the priority is exactly that order: **derived > base > interface >
generic > `class` > `any`**. The scores of all arguments add up; the overload with the best sum
runs. An overload a value does not fit at all (a `string` for an `int`, an
object of an unrelated class) is out. Where two overloads fit equally well, the
one of the most derived class wins, then the one whose number of parameters
matches without default values, then the one declared first. `undefined` fits
every parameter equally. When no overload fits, the first one (in that order)
is called and its parameter check reports the `ArgumentException` (the two cases of "The full type" above - an array without an element type,
a lambda through `any` - throw their own message instead).

**No overload fits: `TC002`** (DECISIONS D8, Nachtrag 14.12.2026). Where the type checker knows the static type of **every** argument and no
overload with that number of arguments (default values filled in) takes them by the scores above, the call is the compile error `TC002`, in lax mode
too - like an argument of a known wrong type for a single method (3.1): `Show.Of(true)` with only `Of(int)` and `Of(string)`, `Of(1)` with only
`Of(Color)` and `Of(Shade)`, `Of(Color.Red)` with only `Of(int)` and `Of(string)`. The message names the call and its candidates
(`No overload of 'Of' of 'Show' takes (bool) - the candidates are Of(int), Of(string)`). It holds for static and instance methods, a method named
without `this.` in its class, `base.M(...)`, constructors (`No constructor of 'P' takes (string) - ...`), calls through an interface and the
methods of a base-type extension (`class extends string`, two or more of one name; the single method of a name gets the argument check of every
call, for the arguments whose type is known - `"a".Y("s")` with only `Y(int n)` is `Cannot assign a value of type 'string' to parameter 'n' of 'Y'
of type 'int'`, through `any` the values decide as before) and the operators of a class (5.11). The checker uses the run time's scores, so it reports what no
overload takes by them (one exception: where none fits, the run time calls the first overload, and if that one has a `string` parameter its check makes
a number, a char or a bool its text - `I(2)` with `I(string)` declared before `I(bool)` runs; the checker reports it all the same, and so for an
operator: `b[1] = 5` with only `operator[](int i, string v)` and `operator[](Color c, string v)` is `TC002` - a text is passed explicitly, `b[1] =
5.ToString()` or `"" + 5` (`5!string` makes no text, `TC013`); decision of the owner, DECISIONS Nachtrag 14.12.2026 (4)); it says nothing where the run time could still find an overload: an argument of type `any` (or another type it does not
know: a number of either kind, an object whose class has a base it does not know) - there the values decide as before (a call that none takes is
the `ArgumentException`); an argument whose class is a base class or an interface of a parameter's class (the object may be one, 5.1); a parameter
typed by a type parameter (a generic method, or the class's `T`); a virtual call where a class below the receiver's (or one implementing its
interface) has a method of that name that takes the arguments; a receiver whose class has a base the checker does not know; named arguments.
Inside an expression tree it stays of the mode (a warning in lax mode, 8.13). A method reference that no overload fits is `TC038` (4.2.2).
The built-in operators are such overloads too (1.1): arithmetic, the order and the bit operators have several (int, float, word, string ...) - an
operand of type `any` is not reported, the value chooses; `&&`/`||` have one (two bools) - an operand of type `any` there is what an argument of type
`any` to a single method is (a warning in lax mode, an error in strict mode, `TC001`); `==`/`!=` take every two values, but two kinds that are never
equal give `undefined` (`TC043`, 1.1).

**Written type arguments.** A generic method can be called with its type
arguments: `DoThis<string>(that)`. Then only the generic overloads with that
many type parameters are considered – the call clearly means the generic one –
and the type arguments are those written (not inferred from the arguments).
The type checker reports `TC002` when there is no such generic method.

**Overriding.** A method of a derived class overrides the one of a base class
when it has the same number of parameters and, per parameter, the same type –
or an untyped parameter or a type parameter on either side (`public override string Over(int
x)` in the derived class overrides `string Over(any x)` of the base class; such a method is marked `override`, 5.1).
The type is the full type (above): `M(float a[])` in the derived class stands next to the inherited `M(int a[])` as another overload, `M(List<int> l)`
overrides `M(List<T> l)` of a generic base class (a type that names a type parameter is replaced by whatever stands there).
Types are compared by their fully qualified names: an override that spells a
type differently - `Point` inside its namespace `Geo`, `Geo.Point` outside - is
the same method, not another overload (a call through the base class reaches it,
a call on the derived class finds one method), and two methods of one class whose
types differ only so are the same signature (`E4000`).
With other parameter types it stands next to the inherited method as another
overload: `Derived.Hello(int)` and the inherited `Base.Hello(string)` are both
callable on a `Derived`.

**Operators** (5.11) are overloaded the same way: `Vec operator*(float f)` and
`Vec operator*(Vec o)` can stand side by side, chosen by the right operand (5.11 "Overloads and their check").

The native backend chooses the same way: where the values decide, the generated
code scores the arguments (also for `ref` parameters, static calls, base calls,
constructors and base-type extensions); elsewhere the call goes directly to the
one method.

**Chosen at compile time.** Where the type checker knows the types of the
arguments, it already makes the choice: the call carries the overload and what
it assumed of the arguments (`OverloadHint`). At run time only these
assumptions are checked (one test per argument); when they hold, the overload
runs without scoring the candidates, and the call site caches it like any other
call. Should a value not be what its static type says (in lax mode after a
warning), the call scores the candidates as usual - the result is always the
same as without the shortcut ([Gradual typing](TYPES.md)). The call in a method reference (4.2.2)
carries a binding hint instead: the overload of the chosen signature runs,
whatever the values are.

### 5.5 Extension classes (`class extends`)

```
class Animal {
    string name
    construct(string name) { this.name = name }
}

class extends Animal {
    int age

    string Describe() {
        return this.name
    }
}
```

`class extends Name { ... }` adds the members it contains (fields,
methods, properties, ...) directly to the **existing** class `Name` –
no new class name, no inheritance, but "reopening" as in Ruby:
the new members end up 1:1 in the original class as if
they had been there from the start. `Name` must be known in the same (when used with the
prelude: combined) program, otherwise it is an error –
an extension cannot create a new class. Several `class extends
Name` blocks for the same name are all merged. This allows
e.g. your own additional methods for `List` from the standard library without having to
touch its source code yourself. An interface can be extended too (5.5.2). **A generic class is extended with names for its type parameters**
(type arguments are required, 5.8): `class extends List<T> { public T Last() { return this[this.Count - 1] } }`.
The names are the extension's own - `class extends List<E>` is the same extension -, as many as the class has;
inside the block they stand for the type parameters of the class. `class extends List { ... }` is an error that shows the
form, and so are names for a class that has no type parameters and another number of them. The name may be qualified (`class extends Api.Device`). In a
fire plugin (`--linkage plugin`) an extension of a class it does not declare (of a library, a
base type) may contain only methods and properties with bodies - a field, an auto-property, a
constructor, a destructor or an operator is a build error, because the program that loads the
plugin makes the objects of that class.

### 5.5.1 Extending base types (`class extends string`)

```
class extends string {
    string Shout() { return this.ToUpper() + "!" }
    bool IsBlank() { return this.Trim().Length == 0 }
}

class extends int {
    bool IsEven() { return this % 2 == 0 }
}

print("hello".Shout())      // HELLO!
int n = 21
print(n.IsEven())           // False
```

The base types `string`, `char`, `int`, `float` and `bool` can also be extended with `class extends`.
Inside the methods `this` is the **value itself** (not an object), otherwise everything is as with
methods (overloading by number of parameters, optional parameters, `private`, exceptions, calling other
extension methods via `this.`). Several blocks for the same type - also from other files or
namespaces - are merged; the extension applies to all values of that type.

**Only methods** are allowed: a base value has no storage in which a field or a property
could live. A field, an (auto-)property, a constructor/destructor, a `static` method
(`string.Foo()` does not exist) and an operator overload are a compile error
("'class extends string': field 'x' is not allowed ..."). `byte` cannot be extended - a `byte`
is an `int` at run time, so use `class extends int`. For **arrays** there is **`class extends T[] { ... }`** ([ARRAY_EXTENSIONS](ARRAY_EXTENSIONS.md); the same rules apply: instance methods only) - this gives every
array e.g. the LINQ operators (`#import "linq"`):

- The block extends **every array**, and it declares the type parameter `T` (the name is free: `class extends E[]`), which stands for the **element
  type of the array the method is called on**. Inside the block `this` is a `T[]`, an element (`this[i]`, `foreach (x in this)`) a `T`; the methods
  use `T` in their parameters, their result and beside type parameters of their own (`Query<R> Select<R>(R lambda<T> fn)`), like the methods of
  `class extends List<T>`. Several blocks are merged (each may use its own name for `T`).
- **The type checker** binds `T` at a call `a.M(...)` to the element type of `a`'s static type where the array carries that type at run time too:
  `int` for an `int[]`, `Dog` for a `Dog[]` (a class, an interface, an enum, `string`), `byte`/`word` for a buffer, `any` for an `any[]`; the call
  is then checked like one of a method of `List<int>`. Arrays stay invariant (8.4): `T` is exactly the element type. **An array of arrays, of
  lambdas or of generic objects** binds the whole type of its elements ([DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026
  (2)): `int[]` for an `int[][]`, `int lambda<int>` for an array of those, `List<int>` for a `List<int>[]` - `grid.Where((int row[]) =>
  row.length > 1)` and `grid.Where(row => ...)` are checked with `int[]`, and `int first[] = grid.First()` needs no cast. For a name and a number of arguments
  that an array or a buffer has built in (`GetEnumerator()`, a buffer's `Fill`, `Slice`, `IndexOf`, `ReadInt32`, ... 8.10) the type checker
  checks the call as the built-in one.
- **The receiver is the method's `T this[]`:** a call on an array of a static element type the run time can carry types the array with it, as
  passing it to a parameter `int a[]` does (in place: `var a = [1, 2]; a.Where(...)` makes `a` the `int[]` its static type says, 2.3 "typed
  arrays"). So the `T` at run time is the `T` the type checker bound, also for an array literal that no declaration has typed yet.
- **At run time** (a receiver only known as `any`, the checks of a `lambda<T>` parameter, `new List<T>()` inside the method) `T` is the element type
  the array carries: `int`, `float`, `bool`, `char` of a typed array of numbers (with their width and unit: `int[8]` for an `int[8] a[]`), the class, interface, enum or `string` of a typed array of these, a generic class with its type arguments (`List<int>` for a
  `List<int>[]`), a lambda type by the number of its parameters (what an array of lambdas checks), `int` for a byte buffer and `word` for a
  buffer of words - and for an array of arrays the type of the inner arrays (`int[]` for an `int[][]`, `Dog[][]` for a `Dog[][][]`, `byte[]` for
  an array of buffers; with the width and the unit of the innermost numbers: an `int[8][][]` gives `int[8][]`, a `float:m[][]` `float:m[]`). An array that carries no element
  type (`any a[]`, a literal no declaration has typed) gives none: a `lambda<T>` parameter is not checked there (the lambda checks what it is
  called with) and `new List<T>()` is a `List<any>`. VM and native agree (`native/5652`, `5653`).
- **Buffers** have the methods too (`bytes.Where((byte b) => b > 0)`).
- There is one extension of arrays. `class extends int[]` (an extension of the arrays of one element type; also `class extends Dog[]` of a class,
  an interface or an enum declared in the same file - elsewhere the name is the type parameter, as a class `T` beside linq's `T[]`) is an error
  ("'class extends int[]': an extension of arrays names a type parameter for the element type, not a type ..."), `class extends T[][]` too; the old spelling `class extends array` is
  an error that names the new form. 
- **A method of the block can restrict `T`** with a `where` clause of its own, beside those of its type parameters:
  `public float Total() where T is of float { ... }`. The call on an array whose element type does not satisfy it is the error `E4013`
  (`names.Total()` on a `string[]`), also inside the block from a method that does not have the condition itself. An `any[]` (a `List<any>` for a method of `List<T>` too)
  asks for a cast, as an argument `any` does: `TC002`, a warning in lax mode; a receiver known only as `any` is checked at run time, an array without
  an element type by its elements. The condition takes no part in the choice of an overload.

### 5.5.2 Extending interfaces (`class extends IEnumerable<T>`)

```
class extends IEnumerable<T> {
    public defined int Size() { var n = 0; foreach (x in this) { n++ } return n }
    public T Head() { foreach (x in this) { return x } return undefined }
}
class Bag : IEnumerable<int> { ... }

int h = new Bag().Head()          // T is int
print([1.5, 2.5].Size())          // an array, a List, a Dictionary (T: its pairs), a HashSet, a string (T: char) ...
IEnumerable<string> e = names
print(e.Head())                   // ... and a value declared as the interface
```

Since 23 December 2026 the name may be an **interface**, of the standard library or of the program. Every class that implements it - by itself,
through an interface that extends it or through its base class - gets the methods, and a value whose type is the interface has them. An array
and a string are an `IReadOnlyList<T>` and an `IEnumerable<T>` (3.4), so extensions of these two are for them too. linq is one block of this kind.

- **The names in `<...>` are the interface's type parameters** as the block calls them, as many as it has (`class extends IShape { ... }` for an
  interface without any). In a class `T` is what the class gives for it: `int` in `class Bag : IEnumerable<int>`, `KeyValuePair<K, V>` in a
  Dictionary. Inside the block `this` is a value of the interface: the methods use what the interface, the interfaces it extends and their
  extensions have; another member is `TC008`.
- **Only instance methods**: no field, property, constructor, operator or `static` method, no `override`, and none that the interface declares itself.
- **A method of the class itself comes first.** Where a class (or a base class) has a method of the name that takes the same number of arguments, it
  has that one and not the extension's, also for a value declared as the interface: `List.Contains`, `Query<T>.Where`. A class that derives from
  one with the extension's method replaces it by a method of its own without `override`. If it takes the parameters of the extension's method, its result
  fits that one's (`TC041`, by the rule of 8.5: a value declared as the interface gets the class's method). An overload with another number of arguments is added
  beside the class's own. Extensions of `IReadOnlyList<T>` come before those of `IEnumerable<T>`. The class does not have to implement a method
  of the block, and two extensions of one interface with the same method are a duplicate definition as in a class.
- **A condition on `T`** (`public float Total() where T is of float`, below 5.8) is checked with the type the class gives: `E4013` at the call, an
  `ArgumentException` at run time through `any`.
- The code of the block is part of every class that has the methods (a native program keeps the ones it calls). It is type-checked once, as written.

The prelude methods for `string` and `char` (8.12) are exactly such extensions. A method of your own
with the same name and the same number of parameters as an existing one is - as with any class -
a duplicate definition.

### 5.6 `with` statement

```
with obj {
    .field = 5
    .Method()
    print(.otherField)
}
```

BASIC-style `with`: the `with` expression is evaluated **once**, and
every expression inside the block that starts with `.` implicitly refers
to that result (`.field` instead of `obj.field`) – both for reading
and as an assignment target. Pure syntactic sugar, no run-time
semantics of its own: `with p { .x = 5 }` behaves exactly like
```
{
    var __temp__ = p
    __temp__.x = 5
}
```
(including a block scope of its own for the temporary variable). `with` blocks
may be nested; a `.` always refers to the
**innermost** enclosing `with` block.

### 5.8 Generic classes (`class Name<T>`)

```
class Animal { }
class Dog : Animal { }

class Container<T> where T is of Animal {
    T item
}

var c = new Container<Dog>()   // ok, Dog satisfies "is of Animal"
```

A class can declare type parameters (`class Name<T1, T2>`), with
optional `where` conditions (one `where` clause **per** type parameter,
any order, before the opening `{`):

```
class Precise<T> where T is of float : is in "mm" { }
```

Every `where` clause consists of one or more **condition groups**,
joined with `,` (**OR** – at least one group must be satisfied);
within a group several conditions can be joined with `:`
(**AND** – all must be satisfied). A single condition is either
`is of Type` or `is in "unit"`
(the type argument, read as a unit name, is dimensionally compatible).

**What satisfies `is of Type`**. `Type` is a whole type, compared
by the type relation with the whole type argument:

- a class or an interface: itself and what derives from it or implements it. With type arguments (`is of List<int>`,
  `is of IEnumerable<int>`) they have to fit too, by the declared variance (an `int[]` is an `IEnumerable<int>`); `is of generic List`
  takes a `List` with any type arguments, `is of generic IEnumerable` and `is of generic IReadOnlyList` also an array, a buffer and a `string`.
  A generic type is named here like everywhere, with its type arguments or with `generic`: `is of List` is `TC045`. `is of class`: every class, interface and array.
- `int`, `float`, `word`, `bool`, `char`, `string`: that kind, with every width and unit (`is of float` takes `float[32]` and
  `float:m`); with a width or a unit written, that one. Nothing is converted: an `int` is no `float` here, and a `float[]` is none either.
- an array (`is of int[]`), a lambda type, an enum: that very type.
- another type parameter (`class Pair<A, B> where B is of A`): what stands for it.
- **A type parameter as the argument** (`new Box<U>()` inside `class Shelf<U> where U is of Animal`) satisfies what its own conditions
  say; without conditions it satisfies none.

A generic class is instantiated with **explicit** type arguments:
`new Name<Arg1, Arg2>(...)`. The type checker compares the arguments with the `where` conditions – a violation (`E4013`, in lax mode too), a
wrong number of arguments or type arguments on a non-generic
class are errors. The same check is made for the type arguments of a **base** (`class Kennel : Box<Dog>`, `interface IPets<T> : IBox<T>`) and
for those of a **generic method**, written (`Pick<Dog>(x)`) or found from the arguments (`Pick(x)`) - where the type of an argument is not known, see
"`any` and the conditions" below. A **declared type** is checked like `new`: a variable, a field, a property, a
parameter, a return type, a lambda type, a cast, `is of` and a type argument (`Box<string> b`, `List<Box<string>>`) that names type arguments
which do not satisfy the conditions is `E4013` - it could only ever hold `undefined`. A **method can ask something of the type parameters of its class**, with a `where` clause beside
those of its own type parameters: `class Bag<T> { public float Total() where T is of float { ... } }`, also in `class extends List<T>` and
`class extends T[]` (5.5.1). The call on a receiver whose type argument does not satisfy it is `E4013`; inside the method the condition holds
together with those of the class. It takes no part in the choice of an overload or in `override`; a static method has no `T` of the class.

**`any` and the conditions**. A value of type `any` for a parameter whose type uses a type parameter with conditions asks
for a cast, as an `int` parameter does: `Feed(a)` with `any a` and `Feed<T>(T x) where T is of Animal` is `TC002` - a warning in lax mode, an error
in strict mode - and the message names the cast, `a!Animal` (`a!Animal[]` for a `T x[]`, each alternative where there are several). An `any[]` and a
`List<any>` whose elements have a condition ask for it too: `arr!Animal[]`, and for the list a copy (`copy!List<Animal> l`; no cast makes one of a `List<any>`). A `T` without
a condition takes `any` as before, and a method call on an `any` receiver needs no cast. What was not proven that way the **run time checks at the
call**, for every form of a condition: `'Total' asks 'where T is of float' - here 'T' is 'string'.` is an `ArgumentException`. What `T` is it takes from
the type arguments of the call or of the receiver, else from the arguments: a value, the element type of an array (of one without an element type,
each element), the type argument of an object (`List<T>`; an object of the raw form has `any`, which satisfies no condition), for a `ref` parameter from what it
refers to. `undefined` passes. Since 24 December 2026 also from deeper inside a type argument (`List<List<T>>`, `List<T[]>`) and from a lambda type whose
parameter or result is `T` (`R lambda<T> f`: is there a `T` this lambda fits with?); the cast is asked for these too, and a direct call of a method no parameter of
which shows `T` (`Make()` of `T Make<T>() where T is of Animal`) is a `TC002` that asks for the type arguments. Not checked: `where B is of A` where the only
trace of `A` is a value (a `Dog` value may have been meant as an `Animal`), a type parameter no parameter shows, through `any`. The table and the rest:
[CONSTRAINTS](CONSTRAINTS.md). A declared type argument that names a type parameter the call does not know is not checked, at any depth (`List<List<T>> l` as `List<T> l`).

`T` itself may be used inside the class anywhere
a type name would otherwise stand (fields, parameters,
return types) – without the resolver reporting "unknown type".

Type ARGUMENTS may be NESTED arbitrarily deeply
(`new Container<Box<int>>(...)`, `new Container<Box<Box<int>>>(...)`, ...)
- fully supported syntactically. The
constraint check (`where`) compares the whole type argument; the object keeps the whole type
argument (see below): an element of a `Container<Box<int>>`
is checked to be a `Box<int>` (a `Box<string>` through `any` is the `ArgumentException`
"Field 'item' is of type T (Box<int>), not Box<string>.").

**Same name as a non-generic class**: A generic class
may bear the same name as a non-generic one (as in C#):

```
class Box { }                 // non-generic
class Box<T> { T item }       // generic, a different type

var a = new Box()             // the non-generic one
var b = new Box<int>()        // the generic one
```

The **number of type arguments** selects the class. Every place
WITHOUT type arguments (type annotation, `new Box()`, `is of Box`, `catch (Box e)`,
`Box.Static`, base class, `class extends Box`) means the non-generic
class; the generic one is written with its type arguments (`Box<int> b`, `new Box<int>()`,
`class extends Box<T>`) or as `generic Box` (below).
Internally the generic class is then called `Box`1` (name + '`' + number of
type parameters), which is only visible in error messages
and stack output. Only "generic NEXT TO non-generic" is allowed;
two generic classes of the same name remain a duplicate definition (even
with a different number of type parameters).

**Type arguments are required.** A generic class (or interface) is named with its type arguments wherever a type stands ([DECISIONS](../DECISIONS.md) Nachtrag (7): "Das sollte allgemein zur Pflicht werden"): a declared type - a variable, a field, a property, a parameter, a return
type, a type argument, a lambda type (`List<int> xs`, `Box<Dog> b`, `List<List<int>> rows`, `IEnumerable<float> GetValues()`, `undefined lambda<List<int>>`) -,
`new List<int>()` (also where the target says the type: `List<int> l = new List<int>()`), a base class or interface (`class Bag : List<int>`,
`class Bag<T> : IEnumerable<T>`), a cast (`x!List<int>`) and a test (`x is of List<int>`). Without them it is the error `TC045`, in lax mode too; the message
shows what to write. Not checked, because their syntax takes no type arguments: the element class of `new Box[n]`, of an array cast `x!Box[]` and of an
array test `x is of Box[]`. A static access names the class alone (`Box.Make()`). A name that also has a non-generic class (`Box` beside `Box<T>`) means that one.

**`generic X`** is the type of an object of the generic class or interface `X` whatever its type arguments are: `generic List items`, `generic IEnumerable seq`.
It stands everywhere a type stands (the owner: "Überall erlauben") - a variable, a field, a property, a parameter, a return type, inside type arguments
(`List<generic Box>`) and lambda types (`undefined lambda<generic List>`, `generic List lambda<int>`), the cast `x!generic List` (checks the class, not the
type arguments) and the test `x is generic List` (`if (x is generic List l) { ... }` binds `l`; `is of List` is `TC045` and names both `is generic List` and
`is of List<int>`). Every `X<...>` goes into a `generic X` without a cast. Out of it, into an `X<int>`, a cast is wanted like for `any`
(`g!List<int>`, or `if (g is of List<int> l)`): a warning in lax mode, an error in strict mode, checked at run time. Through a `generic X` a read gives a
value whose type is not known (`any`), and a write is checked at run time against the type arguments the object has (`g.Add("x")` on a `List<int>` is the
`ArgumentException` of `Add`). `generic` is a word only before the name of a class (`var generic = 1` stays a name); `new generic List()`, `generic List<int>`
and `generic` before a class that is not generic (`TC046`) are errors. At run time a `generic List` is the declaration `List` without type arguments:
nothing about the type arguments is checked there.

**`defined` in a type argument** ([DEFINED_TYPE_ARGUMENTS](DEFINED_TYPE_ARGUMENTS.md)): `List<defined int>` is a list whose elements are
never undefined. It is a type of its own - it does not go into a `List<int>`, nor the other way; into an `IEnumerable<int>` or an `IReadOnlyList<int>` (`out T`) it
goes, and `copy!List<defined int> l` converts (an undefined element throws). What goes into its `T` is checked like a `defined int` parameter (`TC022`, at
run time the `ArgumentException`: "Parameter 'value' is of type T (defined int) and never undefined."), what comes out is defined. A field `T v` without a value
starts then as a `defined` one does (8.10b): `Box<defined int>` at 0. An object has no value to start with: `Box<defined Dog>` needs a `Box` that gives `v` an initializer, sets it in the first
statements of every constructor or declares it `undefined T v` (`E4000` where the type is written); a local variable `T x` without a value throws then (`ArgumentException`). **`undefined T`** in front of a return type, a property, a field, a parameter or a variable
(and as a type argument inside a generic class, `List<undefined T>`) says that the value may be undefined whatever `T` is: `public undefined T TryReceive()`.
In front of an array it speaks of the elements, as in a return type: **`List<defined int[]>`** holds arrays whose elements are never undefined; what goes in follows the rules
of a `defined int p[]` parameter (8.4.2: `TC057` for a plain array that someone holds). Only for one rank: `defined int[][]` as a type argument is `E3000`.
A `frozen int[]` ([FROZEN_ARRAYS](FROZEN_ARRAYS.md)) is a type argument of any rank and a type of its own; `T[]` with `T` = `frozen int[]` is a writable array of frozen rows.

**Type arguments in declarations.** The type checker ([Gradual typing](TYPES.md)) then replaces the type parameters
by them: `xs.Add("x")` is a conflict, `xs[0]` is an `int`, `foreach (x in xs)` gives `int`s - also over every class that implements `IEnumerable<T>` (otherwise over what
the `GetCurrent()` of its enumerator returns). **At run time the loop variable is what its type says** ([DECISIONS](../DECISIONS.md)
"Option (a)"): over an expression whose static type gives the elements a type `T` that is not `any` - a `List<T>`, an `IEnumerable<T>`, a class derived from
one or one that implements it, whether the expression is a local, a parameter, a field or a return value - every element goes into `x` as into a local
`T x = element`: the same check, in the VM and natively, with the same exception (an `IEnumerable<int> xs` that is a raw list with a string: the `ArgumentException`
"Variable 'x' is an int, not String.", where the loop is; an `IEnumerable<Dog>` with a `Cat`: "Variable 'x' is of type Dog, not Cat." - a `List<int>` itself holds
only ints since a `List<any>` does not go into it, below). A number takes the unit of
the type argument (`int` and `float` none - an int in cm is the `UnitMismatchException`, as for a parameter `int x`; `int : cm` converts into cm), an `int`
goes into a `List<float>`'s variable as a float (`float x = 1`), any value into a `List<string>`'s as its text (`string x = 5`), and `undefined` passes as
it does into `int x` (`RemoveAt`, `Add(undefined)`; over a `List<defined int>` nothing undefined comes out). A destroyed object passes too: enumerating a container gives its dead elements without an exception
(2.5), only a typed declaration of one in the body (`Dog d = x`) is the `DestroyedException`. An assignment to the loop variable in the body is checked the same way. Over a `generic List`, a `List<any>`, `any` or an
enumerator whose elements have no known type nothing is checked; arrays and strings keep their own rule (their elements are typed by the array), and so do
elements typed as an array or a lambda. `List<int>` and `List<string>` do not go into each other, nor `List<Dog>` into `List<Animal>` (type arguments are invariant, 5.1; a reader takes an `IReadOnlyList<Animal>`). A list of values of every type is a `List<any>`
(`new List<any>()`): every type argument is `any`. **A `List<any>` does not go where a type argument is
fixed** ([DECISIONS](../DECISIONS.md) "the raw form is `List<any>`"): a `new List<any>()` is no `List<int>`, as a `List<string>` is none -
for every generic class and interface (`Dictionary`, `HashSet`, `IEnumerable`, a class of the program), for each type argument (a `new Dictionary<string, any>()`
is no `Dictionary<string, int>`). Where the type checker knows it - the value is a `new` (`List<int> l = new List<any>()`, an argument, a return value, a field
initialiser), or of a class that gives its base `any` (`class Bag : List<any>`) - it is an error in both modes ("'new List<any>()' makes a
List<any>, ... - write 'new List<int>()'"); where it does not (a variable declared `generic List`, `any`), the check of the type arguments at run time
says so, in the VM and natively alike: `ArgumentException` "Parameter 'l' is of type List<int>, not List<any> (an object keeps the type arguments it was made
with: write 'new List<int>()')." **Interfaces and type arguments of type arguments are checked too** ([DECISIONS](../DECISIONS.md) Nachtrag
19.12.2026 (3)): an object has the type arguments for an interface that its class declares - `class List<T> : IEnumerable<T>` gives a `List<int>` the
`IEnumerable<int>`, `class IntIter : IEnumerator<int>` fixed ones, `Dictionary<K, V>` an `IEnumerable<KeyValuePair<K, V>>`, through base classes and the
interfaces an interface extends -, a raw object `any`; `IEnumerable<int> e = x` of a `List<string>` is "Variable 'e' is of type IEnumerable<int>, not
IEnumerable<string> (an object of class 'List')." And type arguments are compared whole, nested: a `List<List<int>>` takes no `List<List<any>>` ("... is of
type List<List<int>>, not List<List<any>>."), a `T` that is a `List<int>` no raw list ("Parameter 'value' is of type T (List<int>), not List<any>."). Where the
type checker has proven the fit nothing is checked at run time. Since phase 2 of [TYPING](TYPING.md) the comparison follows the declared variance (8.5) and
arrays, buffers and strings are checked as an `IEnumerable<T>` of their element type too ("Parameter 'xs' is of type IEnumerable<int>, not IEnumerable<char>
(a string)."). (Not at run time: an object reached through an interface whose type arguments its class does not give.) The other direction: a `List<int>` goes where `generic List` is declared (and keeps checking what goes in) - **not where `List<any>` is
declared** ([DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026 (4), the owner: "Ich möchte möglichst wenig bis keine ausnahmeregeln"): `any` is a type argument
like every other, the type arguments of a class are invariant, so a `List<any>` takes only a `List<any>` - in the type checker (TC001/TC002: "its type argument 'int' is no 'any' ... a
'List<any>' takes only a 'List<any>'; 'generic List' is a List with whatever type arguments; a reader takes an 'IReadOnlyList<any>' or an 'IEnumerable<any>'"), in a cast, in `is of List<any>`
and in every check at run time, VM and native alike ("Parameter 'l' is of type List<any>, not List<int>."). What takes every list is `generic List` (any type arguments, written and read through `any`),
a generic method (`List<T>`), or - for reading - an interface that declares `out T` (`IEnumerable<any>`, `IReadOnlyList<any>` take a `List<int>` by the variance, no special case; an `in T`
goes the other way: an `ISink<any>` is an `ISink<int>`, not the reverse). A generic
method takes a `List<any>` for its `List<T>` (`T` is `any` there). So the elements of a `List<int>` are ints: `l[i]` gives no other type. The number of type arguments must be
the number of type parameters (`E4061`), a class that is not generic takes none (`E4045`). `List<T>`, `IEnumerable<T>` and `IEnumerator<T>` of the standard library are
generic in this way.

**Type arguments at run time.** The type arguments are not erased: the check against the `where` conditions happens
**once at `new Name<...>(...)`**, and the object keeps its type arguments - a parameter, a field or a local declared `T`
then takes only what the type argument says (`new Box<int>()`: ints; a whole number for a `float` is converted; see
section 3 and [Gradual typing](TYPES.md)). There is one class at run time for all instantiations (a `Box<int>` and a `Box<string>`
are both a `Box`); the native backend additionally makes **specialised copies** of the methods for type arguments
`int`, `float` and `bool` (typed arithmetic instead of generic values) and sends calls there that fit them.
Inside a generic class, a generic method or an extension block a declaration of type `T` takes only a value of type `T`: a value of
a known other type is the error `TC001`/`TC002`/`TC003` (`public T Text() { return "x" }`), as is one of another type parameter. A number goes into a `T`
whose conditions name only numbers (`where T is of int, is of float`: `T sum = 0`), `undefined` into every `T` without `defined`, and a value of type `any`
is checked at run time.

Generic **methods** (`RetType Name<T>(params) where T ... { }`) take their type arguments from the arguments
(the type checker finds them and passes them to the call, where they are kept like those of an object), or they are
written at the call: `M.Pick<Dog>(x)`. An inferred one is known at run time as a written one is, also an enum, a `word`, a class with type arguments
of its own (`List<int>`), an array and a lambda type (`int[8][]`, `int lambda<int>`) - not an array of `any`, of a
type parameter or of lambdas, nor a literal the run time gives no element type (`[w]` of a `word`, a mixed one). Taken from the result of a lambda that gives back a cast to a width,
it has that width: `a.Select((int x) => x!int[16]).ToList()` is a `List<int[16]>`, no `List<int>`. Two `return`s of different
widths have `int` in common. A number has its unit there: `T` is `int:cm` for `3cm` and `int` for a number without a unit - also for the count of a string or an array
(`"a".length`) and the code of a char, a bool or an enum (`c!int`, `~c`). **The unit of an inferred type argument always comes from its value, unless
its type is written `int:any`**: then `T` is `int:any`. It can be written at the call (`M.L<int:any>(x)`) or be the type of the argument, the declared result of a
method, a variable, a field, a parameter, an element or a type argument (`M.L("3cm".ToInt())`, `texts.Select(s => s.ToInt())`). The result of a lambda whose unit the
type checker does not know (`x => x!int` of an `any x`) is `int:any` too. Such a list goes into no `List<int>` and no `List<int:cm>` (`TC001`).
Where the type leaves the unit open (`u!int` of a parameter `any`, of a value from JSON), `T` takes the unit that the
argument has when the method is called: `M.L(u!int)` is a `List<int>` for `3` and a `List<int:cm>` for `5cm`. The unit also comes from inside
an argument: a type argument of an object (`List<T> l`), an element of an array (`T a[]`, the first one that is not `undefined`). Of several
arguments the first that has a value decides, and the others are converted into its unit or refused. Without such a value - `undefined`, an empty array -
`T` is a number without a unit. An array given to `T` itself makes `T` an array type with the unit of its elements: `M.L([u!int])` is a
`List<int[]>` or a `List<int:cm[]>`. The receiver of an extension of arrays counts like an argument (`[u!int].ToList()`).
A written type argument is a declaration: `M.Map<int:cm>("3cm", s => s.ToInt())` accepts the lambda with the result `int:any`, and each result is converted into cm or
is the `UnitMismatchException` when it runs. A result of a known wrong unit (`s => 3kg`) is `TC006`.
The unit is fixed from then on: after `var l = M.L(u!int)` with `u = 3`, `l.Add(5cm)` is the `UnitMismatchException`. Where a definite type is declared
for the result (`List<int> l = M.L(u!int)`, a field, a parameter, a `return`, the result of a lambda) and the unit is not proven, it is checked there:
`Variable 'l' is of type List<int>, not List<int : cm>.`

### 5.8.1 Typed specializations (`Add<int>(int item)`)

A generic class can give a method its own body for particular type arguments: concrete types in angle brackets after the
method name (or after `operator[]` etc.), for **all** type parameters of the class, in their order.

```fire
class Box<T> {
    T items[]
    construct() { this.items = new T[8] }
    undefined Put(int i, T value) { this.items[i] = value }                  // every type argument
    undefined Put<int>(int i, defined int value) { this.items[i] = value }   // a Box<int>: no owner to take, raw ints
    T operator[](int i) { return this.items[i] }
    int operator[]<int>(defined int i) { return this.items[i] }
}
```

- A specialization stands **beside** the generic method of the same name and number of parameters (before or after it in
  the class); without one that is an error. It is not a method of its own: a call always names the generic method
  (`b.Put(1, 5)`, `b[1]`) - `Put<int>(...)` is no call syntax.
- A call runs the specialization when the type arguments **of the object** are exactly those written (`Box<int>`; not
  `Box<int : cm>`, not `Box<float>`) **and** every argument fits its parameters - a `defined` parameter takes no `undefined`;
  otherwise the generic method runs. So the result of a program is the same with or without the specialization; it only
  says how a case is done faster or more simply.
- Only plain types can be written (`int`, `float`, `bool`, `char`, `string`, `byte`, `word`) - no width, no unit, no
  `defined`. `any` leaves a type argument open (`Find<int, any>` in `class Table<K, V>`: every table with int keys); at
  least one must be fixed. A static method cannot be specialized (it has no object).
- The VM chooses at every call; natively the call site chooses when the class of the object is known (a test of its type
  arguments, then the C body of the specialization), every other way in goes through the generic method, which chooses first.
- `T name[]` (a field holding an array of a type parameter) is typed by the type argument at every assignment, like
  `new T[n]`: in a `Box<int>` it holds an array of raw ints. In a specialization the native backend therefore knows the
  element type and reads and writes the elements directly.
- The standard library uses this: `List<int>` and `List<float>` have `Add`, `operator[]` (read and write) and their growing specialized;
  the table behind `Dictionary` and `HashSet` has its hash, its search and its insertion specialized for int keys.
- Where the type checker knows the type arguments of the receiver (`List<int> l; l[i]`), the compiler notes them beside the code (no
  instruction); natively the result of `l[i]` is then a number - a generic `operator[]` that runs instead (an object whose type arguments
  differ after all) is checked to give one. The loop variable of `foreach` over such a list needs no hint: it is checked in the VM and natively
  like `T x = element` (5.8).

### 5.9 `switch` statement (with comparison operators)

```
switch (x) {
    case <= 1:
        print("small")
        break
    case 2:
        print("two")
        break
    case default:
        print("large")
}
```

Each `case` consists of an optional comparison operator (`<`, `<=`,
`>`, `>=`, `==`, `!=`) followed by a value – if the operator is missing, `==` is assumed
(`case 2:` therefore means `x == 2`). The switch expression
is evaluated **once** and compared again at every `case` with the
given condition; unlike in C-style switches there is
**no fallthrough** – every branch is exclusive, at most one runs.
`case default:` catches everything that does not satisfy any of the previous conditions
(optional, preferably – but not necessarily – as the last branch).
`break` ends the current branch; since there is no fallthrough anyway,
it is a purely syntactic termination (no jump) and therefore **optional**
– a branch ends just the same at the next `case` or at the `}`. If `break` is
used, it must be the last statement of the branch. `switch (x) {
case OP value: ... }` behaves exactly like an if/else-if chain:
```
{
    var __temp__ = x
    if (__temp__ <= 1) { print("small") }
    else if (__temp__ == 2) { print("two") }
    else { print("large") }
}
```

Inside a `switch`, `break` is valid **exclusively** as a branch termination
(see above) – that is something different from the general
loop `break` of 5.10, even though both use the same keyword.
If a `switch` is inside a loop, a `break`
directly in one of its `case` branches therefore ends **the switch branch, not the
loop** (as in most C-style languages) – for the loop
itself the `break` would have to be inside a loop construct of its own nested in the `case` branch.

`x++`/`x--` count in the unit of the variable: `5cm` becomes `6cm` (they are `x = x + 1<unit>`, not `x + 1` with a unitless 1, which would be a unit mismatch).

An operation with units that do not fit (`5cm + 1`, `1m < 2kg`) throws a `UnitMismatchException` that `try`/`catch` can catch (a conversion into a declared unit that does not fit an `int` throws an `OverflowException`); an unhandled one stops the program at that statement (in the editor a dialog offers to go on after it, with the result `undefined`).

### 5.10 `break`/`continue` in loops

```
var i = 0
while (i < 10) {
    i = i + 1
    if (i == 3) { continue }
    if (i == 6) { break }
    print(i)
}
```

`break` ends the **innermost** enclosing loop (`while`/`for`/
`foreach`) immediately; `continue` skips the rest of the current
iteration and jumps to the next condition check – for `for`
**after** the increment step has still been executed (otherwise
`continue` would never advance the loop variable). Both may stand arbitrarily
deep in nested blocks/`if`s within the loop body;
all scopes in between are closed cleanly in the process.

**Restrictions**:
- `break`/`continue` are only valid inside a loop – outside
  that is an error.
- A nested lambda does not "see" the loop of an enclosing
  function – `break`/`continue` inside a lambda are only
  valid if the lambda ITSELF encloses a loop.
- `break`/`continue` may be used to leave the `try` and `catch` blocks: the
  exception handler is deregistered and an existing `finally` runs before the jump (for several
  nested `try`s from the inside out). Only out of the `finally` block itself they are an
  error (a loop INSIDE the `finally` may of course use `break`/`continue`).

### 5.10.1 A condition that is `undefined`; the `undefined` branch of an `if`

A plain `bool` (not `defined bool`) may be `undefined` - a comparison of two kinds that are never equal is one (1.1), a variable without a value
another. A condition is **true, false or undefined** (DECISIONS Nachtrag 14.12.2026 (5)), in the VM, in native code and in the debugger alike:

* `if (c) { A }` runs `A` only when `c` is `true`; `false` and `undefined` pass by. `else { E }` takes `false` and `undefined`.
* `undefined { U }` takes only `undefined`: `if (c) { A } undefined { U } else { E }` - `true` runs `A`, `undefined` runs `U`, `false` runs `E`.
  `undefined` and `else` may stand in either order, with the same meaning (`if (c) { A } else { E } undefined { U }`); each at most once per
  `if`. In an `else if` chain an `undefined` branch belongs to the nearest `if` before it: `if (a) {} else if (b) {} undefined { U } else {}` runs
  `U` when `b` is undefined; an `a` that is undefined (with no `undefined` branch of its own) goes to its `else` - the `if (b)`. The branch is
  always a block (`undefined {`; `undefined f()` stays the declaration of a function), and `undefined {` right after an `if` is always this branch.
* `while`, `for` and `do ... while` end when their condition is `undefined`, as on `false`.
* `c ? a : b` with `c` undefined is `undefined`; neither `a` nor `b` is evaluated. So where a `defined` type is declared (a variable, a field, a parameter, a
  return value), a condition that may be undefined is the error `TC022`, in lax mode too: `defined int x = u ? 1 : 2` with a plain `bool u` is written
  `defined int x = (u ?? false) ? 1 : 2` (owner, 26.12.2026). Without `defined` it stays allowed, and the result may be undefined.
* **The two values of `a ? b : c` and of `a ?? b` have one common type** (owner, 26.12.2026), and the value that is chosen is converted into it:
  * numbers: `int` and `float` give a `float` (`(t ? 3 : 1.5) / 2` is `1.5`), `char` and `int` an `int`, `char` and `float` a `float`. The longest width wins
    (`int[8]` and `int[16]` give `int[16]`, `float[32]` and `float` a `float`; `int[32]` and `int` give the program's `int`, with `#intwidth 32` an `int[64]` and an
    `int` give `int[64]`; `byte` and `int[8]` an `int`). `word` and `int` give an `int` where the int holds every value of the word, else a `float`; an int
    literal that is not negative beside a `word` is a `word`.
  * units: two values of one dimension get the unit of the first one (two ints the finer of the two units, so nothing is lost: `t ? 1m : 50cm` is in `cm`);
    two units that nothing converts into each other (`t ? 1m : 2s`, `t ? 1m : 2`, `length ?? 0`) are the error `TC006`, in lax mode too, unless the target takes any unit: `any x`,
    `float x : any`, an argument for `any`, an element of a literal, a text or a cast (`(t ? 1m : 2s)::unitless`). There each value keeps its own (owner, 26.12.2026).
  * objects: the nearest common base class, else a common interface; everything else (a `bool` and a number, a string and a number, an enum and an int, two
    classes that share nothing) is an `any`.
* `!undefined` is `undefined`. `&&` and `||` are three-valued (Kleene) and keep their short circuit: `false && x` is `false` and `true || x` is
  `true` without evaluating `x`; `true && x` and `false || x` are `x` (a bool or `undefined`: a value
  of another type is the `ArgumentException` of a condition, 1.1). With `undefined` on the left the right side is evaluated:
  `undefined && false` is `false`, `undefined && true` and `undefined && undefined` are `undefined`; `undefined || true` is `true`,
  `undefined || false` and `undefined || undefined` are `undefined`.

| `a` \ `b` | `a && b`: true | false | undefined | `a \|\| b`: true | false | undefined |
|---|---|---|---|---|---|---|
| true      | true | false | undefined | true (b not run) | true (b not run) | true (b not run) |
| false     | false (b not run) | false (b not run) | false (b not run) | true | false | undefined |
| undefined | undefined | false | undefined | true | undefined | undefined |

**`x == true` is the safe test of a value that may be no bool** (`any`: JSON, settings): it is `true` only for `true` - for a value of another
kind it is undefined (two kinds that are never equal, 1.1), which is no `then`. `x != false` is not its opposite there: on a number or a string it
is undefined too, so `if (x != false)` does *not* run its `then` for `x = 1` (before December 2026 it did - `!=` of two kinds was `true`). Write
`if (x == true)` (or `x is of bool b && b`): its `else` takes `false`, `undefined` and every value of another kind. The compiler warns where a `!=`
*may* meet two such kinds - one operand of type `any` (wherever it comes from), the other a `bool`, a number, a string, an array or a lambda;
`!(a == b)` the same: `TC043` (always a warning; `'any' != 'bool' may be undefined at run time, not true: when 'x' is not a bool ... - 'if (x ==
true)' is the safe test ...`). Not for `==`: an `==` that is undefined goes into the `else` like the `false` that is expected, while an undefined
`!=` goes into the `else` where `true` was expected. Not for `undefined`, an object or `any` on both sides.

The type checker: `!`, `&&` and `||` of two `defined bool`s are a `defined bool`; with an operand that may be undefined the result may be
undefined; otherwise it is a plain `bool`. An `undefined` branch whose condition is a `defined bool` (a comparison `<`, a test `is of`, two
`defined bool`s under `&&`) never runs: the warning `TC044`, in lax and in strict mode. A pattern (`x is of T y`) binds its variable only in the
`then`.

### 5.11 Operator overloading

```
class Vector2 {
    float x
    float y

    construct(float x, float y) {
        this.x = x
        this.y = y
    }

    operator+(class other) {
        return new Vector2(this.x + other.x, this.y + other.y)
    }

    operator==(class other) {
        return this.x == other.x && this.y == other.y
    }
}

var a = new Vector2(1.0, 2.0)
var b = new Vector2(3.0, 4.0)
print(a + b)     // Vector2(4, 6)
print(a == b)    // false
```

A class can overload any of the arithmetic/bitwise/comparison operators
(`+ - * / % ^ & | # << >> == != < <= > >=`) as well as the index operator `[]`:
`operator SYMBOL(params) { body }`. Internally purely syntactic
sugar – every overload becomes an ordinary method with a
special name that script code itself cannot write as an ordinary identifier
(`"operator+"`, `"operator=="`, ...) – inheritance,
overloading by number of parameters and everything else in the existing
method infrastructure therefore works automatically.

- **All operators except `[]`** expect exactly **one** parameter (the
  right operand – `this` is implicitly the left one). Only the **left**
  operand is checked for a matching overload at run time (no
  equivalent to C#'s overloading for swapped operand types or
  Python's `__radd__`) – if it is not an object, or an object whose class has no
  operator of that symbol, the built-in default operation applies (for `==`/`!=` e.g.
  reference equality); an object with overloads of it of which none fits runs the
  first one, whose parameter check throws (below).
- **`[]` (index operator)** is a special case: `operator[](int index) { ... }`
  (one parameter) overloads **read** access (`arr[i]`),
  `operator[](int index, class value) { ... }` (two parameters) overloads **write** access
  (`arr[i] = value`) – distinguished purely by the number of
  parameters, like any other method overload in this language.
  `operator[]` is merely parser sugar for a naming convention that
  has existed for some time: internally ordinary methods
  named `GetIndex`/`SetIndex` are created, which index access (`OpCode.ArrayGet`/
  `ArraySet`) had already been looking up by naming convention if the target is
  not a real array but an object – writing `operator[](...)` and
  `GetIndex(...)`/`SetIndex(...)` by hand are therefore
  equivalent, the former merely being the more explicit, recommended notation.

**Overloads and their check** (DECISIONS Nachtrag 14.12.2026 (3)). An operator is overloaded by the type of its parameter like a method (5.4.3):
`Box operator*(int k)` beside `Box operator*(Color c)` and `Box operator*(Shade s)` - an enum is a type of its own -, `operator[](int i)` beside
`operator[](Color c)`; the same parameter types twice (also an enum spelled `Side` and `Geo.Side`) is `E4000`. At run time the overload is chosen by
the value of the right operand (of the index, and of the value for a write `x[i] = v`) with the scores of 5.4.3, also through `any`; when none
fits, the first one runs and its parameter check throws the `ArgumentException` - in the VM and in native code alike. The type checker makes the
same choice where it knows the types and the result has the type of that operator (`Box c = b * Color.Red`, `bool less = b < 5`, `string s =
b[Color.Green]` need no cast; where the values decide and all the overloads have one result type, it is that type). A compound assignment is the
operator and an assignment (`b *= Color.Red` is `b = b * Color.Red`), so it is chosen and checked the same way. Where the static types of the
operands are known, these are the compile error `TC002`, in lax mode too (as a call that no overload takes, 5.4.3):

- several overloads of the operator and none takes the right operand (`No operator '*' of 'Box' takes (Shade) - the candidates are operator*(int),
  operator*(Color)`; for `operator[]` the index, and for a write the index and the value);
- one operator whose parameter never takes the right operand - the argument check of a single method (`Cannot assign a value of type 'string' to
  parameter 'i' of 'operator[]' of 'One' of type 'int'`); a number for a `string` parameter becomes its text (`TC037`, a warning);
- an object of a class that has no such operator - neither the class nor a class derived from it declares one -, where the built-in operator takes no
  object: every operator except `==`/`!=` (they compare references) and a `+` with a string on the right (it appends the object's text) (`No operator
  '*' of 'Plain' takes (int) - 'Plain' declares no 'operator*', and the built-in '*' takes no object`);
- an object on the right only (`2 * box`, `"s" - box`): the operator of a class is chosen by the left operand alone, and the built-in one takes no
  object - again except `==`/`!=` and the `+` of a string (`The built-in operator '*' takes no object ('int' * 'Box') - ...`).

A right operand of type `any` (an index of type `any`) to the **single** operator of its symbol is what a single method says of an argument of
type `any` (5.4.3): a warning in lax mode, an error in strict mode (`Cannot assign a value of type 'any' to parameter 'o' of 'operator-' of 'One' of
type 'One' without a cast - write 'a!One' ...`); so is an argument of type `any` to the single method of a name of a base-type extension
(`"a".PadLeft(k)`; DECISIONS Nachtrag 14.12.2026 (4)), and an operand of type `any` of the built-in `&&`/`||`, which take only bools (1.1;
DECISIONS Nachtrag 14.12.2026 (5)).
Nothing is reported where the run time could still find one: a right operand of type `any` to several overloads (or of a class the checker does not fully know), a left
operand whose class the checker does not fully know or that is an interface, a class derived from the left operand's class that declares an
overload taking the operand, a parameter typed by a type parameter of the class (`Dictionary<K, V>`'s `operator[](K key)`). Inside an expression
tree it is of the mode. Operators of the built-in types among themselves (`true * 2`, `"a" - 1`, `'a' + 1`) follow 1.1 (`TC002` where the types are known). There are
no unary operators to overload and no user-defined conversions.

**The type of a comparison with an object** (DECISIONS Nachtrag 14.12.2026 (5) G). `a == b`, `a != b`, `a < b` ... of an object on the left is a `bool` unless
an operator of a class may decide it - then the result is `any`, because an operator may return anything (and `x == undefined` is no exception: the class's
`operator==` is called with `undefined`, in the VM and in native code). Which operators exist is known up front, because the type checker reads every source
of the run (the prelude, the packages, the libraries and the program, ROADMAP 24): for a class the operator is asked of the class and of every class derived
from it (an operator is inherited and overridden); for an **interface** of the interface itself and of every class that implements it, directly, through
another interface or through a base class; for an `any` or `object` on the left (it may hold any object) of every class of the run; and `==` and `!=`
are two operators (`operator==` for `==`, `operator!=` for `!=`). A class the checker does not fully know (a base it does not see) keeps `any`. When none
of them declares the operator, the comparison is a `bool` - an interface compared with `undefined` needs no `x?.M()` or `x is of I` for the condition.
**Limit:** the run is all the checker knows. A library or package is checked with the classes of its own run, so a class that a program adds later - a
class of the program that implements the interface of a package and declares an `operator==`, or a plugin loaded at run time - is not in the set while the
package is checked alone. That changes only what the checker reports there (a condition of type `any` is `TC001`, which a `bool` is not): the code
generated for `==` looks at the object at run time, never at this type, and calls the class's operator wherever one exists. Every class and interface is
treated alike (the language has no `sealed`); nothing is kept `any` for the types a package exports.

### 5.12 Attributes

`[Name arg1, arg2, ...]` on the lines before a class, a method, a field or a property (several are allowed, each in its own brackets): a name and arguments without parentheses, as in C#
(`[Parameters 1..3, "x", {1, 2}, new List<int>()]`; `{a, b}` is an array literal here, the same as `[a, b]`). The arguments are arbitrary expressions; the
compiler keeps them with the method (and their source text) without evaluating them - a tool that reads the attribute evaluates them where it needs them.
Reflection (`Member.Attributes`, section on reflection) gives every attribute with its name, the source texts of its arguments and the values of those
that are constants (numbers, strings, `bool`, arrays of constants, ranges of `int` constants; otherwise `undefined`).
Attributes stand before classes (and actors), methods, fields (`[NonSerialized] int secret`; before a declaration of several fields they belong to all of them) and
properties - nowhere else. Reflection lists them for every member (`Member.Attributes`) and for the class (`Type.Attributes`). Two attributes concern a class as a whole:
`[Keep]` (before a class, method, field or property) - a native build keeps the declaration even when the program does not reach it (a class made only by its name,
`Reflect.New(name)`; before a class: the class with all its members, before a member: that member and its class; not inherited; a name given as a literal to
reflection - `Reflect.New("X")`, `Reflect.Call(o, "M")` - is kept the same way without it; the VM keeps everything anyway; how much a native build leaves out is its
stripping level 0-3, [Natives Backend (AOT): fire -> C](NATIVE_BACKEND.md) "Größe des Programms"); `[NotSerializable]` (before a class) - `#import "json"` neither writes nor reads objects of the class or of a class
derived from it (an `ArgumentException`; a package does the same for all its classes with `"serializable": false`, [JSON](../stdlib/json.md)); `[InferDefined]` (before a class, also in a package) - its fields and the parameters of its methods are
derived `defined` (8.10b) although the program reads JSON or uses reflection; `[NoCopy]` (before a class) -
an instance stands for something that exists once (a resource, a handle): `flat`/`copy` never duplicate it, also not of a class derived from it (an
`ArgumentException`, 2.4; inherited because a subclass of a resource is still that resource; `NativeHandle` is `[NoCopy]`; the copies of the threads -
`taking`, the arguments of `fire global`, what `sync` copies back, the isolated copy of the globals for a host callback after the end of the program - refuse it the same way before anything is copied). A `[` on a new line after a declaration (`int count` + newline + `[Test]`) starts an attribute, it never continues the
declaration as an array size. `forge test` reads `Test`, `Parameters`, `PrepareTest`, `CleanTest`, `PrepareTesting`, `CleanTesting` ([Testing: forge test](../tools/testing.md)), `#import "json"` reads `NonSerialized`
and `JsonName` on fields ([JSON](../stdlib/json.md)); `map!T x` reads `Map` on fields and properties (2.4.1); `[RawList "count"]` before the array field of a collection lets `foreach` read it by an index and `[RawAdd]` before its method that appends lets the runtime append (8.5); other names are allowed and ignored. `[Colorize 0xRRGGBB]` (or `[Colorize "#RRGGBB"]`) is read only by the
editor: it shows the name of the member in that color where it is declared and wherever it is used as a member (`amp.In`); the generated class of a
schematic marks its ports so ([Circuits](../circuits/README.md)).

The range `a..b` (section 1.1) is an array of the `int`s from `a` to `b` inclusive, descending when `b < a`; the unit of `a` stays on every element. In
`[Parameters]` a range runs a test once per element.

## 6. Test operators: `is in`, `is of`, `is from`, `is alive`

- **`value is in unit`** → `bool`. Checks whether `value` (int/float/undefined) carries a unit that is dimensionally compatible with `unit` (see 3.4), regardless of prefix/scaling factor. Example: `5mm is in m` → `true`, `5mm is in kg` → `false`.
- **Pattern `value is of Type name`**: the test of `is of`, and where it succeeded `name` is a new local variable of type
  `Type` holding the value - `if (shape is of Circle c) { print(c.radius) }`. The operand is evaluated once (a call, a field, an element are
  fine: `if (this.transport is of HttpTransport h)`). It stands only in the condition of an `if` or a `while`, as a test that decides it: alone,
  in an `&&` chain, or negated (`!(x is of T y)`) in an `if` - not under `||`, not negated in a `while`, not in a `for`, an initializer, an
  argument or a lambda (`E3000`). `Type` is a class, an interface, an enum or a value type (`int`, `float`, `string`, ...), not `any`, `class`,
  `undefined` or `lambda`; the name is on the same line. The variable is bound - like C#'s definite assignment - where the test succeeded: the
  `then` of the `if`, the body of the `while`, the rest of an `&&` chain, the `else` of a negated test, and after an `if` without `else` whose
  `then` leaves when the negated test fails (`if (!(a is of Circle c)) return` - then `c` is a local of the rest of the block). Its scope is the
  `if` or the `while` otherwise; reading it where it is not bound is `TC042` (an error in lax mode too). An `int`/`float` pattern takes the number
  without its unit; `x is of int n` is true only for an int (a float is no int).
- **`value is of Type`** → `bool`. Checks type membership **recursively**: for base types a simple kind comparison; for `class` instances the inheritance chain is searched upwards (the instance itself or one of its parent classes matches `Type`). Example: `a is of float`. An **interface** is also allowed as a type (`value is of IShape`, `value is of IEnumerable<int>`): true if the class (or a base class) names it in `class X : IFoo`; **arrays, buffers and strings** satisfy `IEnumerable` and `IReadOnlyList` (a string since phase 2 of [TYPING](TYPING.md): it is an `IEnumerable<char>`; `IReadOnlyList`, with `Count`); `is of IReadOnlyList<int>` of an `int[]` is true. `is of class` is true for an object, an array and a buffer (as a declaration `class`; not a string, not a lambda). **A generic class or interface is tested with its type arguments (`x is of List<int>`) or as `x is generic List`** - of that class with whatever type arguments; `x is of List` is the error `TC045` (5.8). The pattern form binds both: `if (x is generic List l) { ... }`. The same for the cast: `x!List<int>`, `x!generic List`.
  A **destroyed object** (2.3, 2.5) has no class any more: `x is of Dog` (a class, an interface or an enum), `x!Dog` and `throw x` throw the `DestroyedException`,
  in the VM and natively; the kind tests (`x is of class`, `is of int`, ...) only look at the value and stay answerable (`is of class` is `true`).
  `undefined is of Dog` stays `false`. `x is from`/`is under` of a destroyed object is `false` (it belongs to nothing).
- **`is of` with type arguments and of arrays** ([TYPING](TYPING.md) 5.1): `x is of List<int>`, `x is of IEnumerable<string>`, `x is of int[]`, `x is of int[8][]`, `x is of byte[]`, `x is of Dog[]` test what the cast `x!T` (3.1) checks - the class and the object's type arguments as it, an array made for exactly the element type (arrays are invariant, 8.4) or an untyped array whose every element is one, a width exactly, a byte or a word buffer - and give `false` instead of the exception (`undefined` is `false`). The test narrows like every `is of`, and the pattern binds a variable of that type (`if (x is of List<int> l)`, `if (a is of int[8][] small)`). `is of int[8]` without `[]` is `E3184` (a single number is tested with `is of int`), an array of a class names it without type arguments (`is of List<int>[]` is `E3185`).
- **`object is from ownerExpression`** → `bool`. Checks whether the current owner of `object` is exactly `ownerExpression` (direct owner comparison). Example: `obj is from objList`.
- **`object is under ownerExpression`** → `bool`. Like `is from`, but **transitive**: checks whether `ownerExpression` is anywhere in the ownership chain above `object` (direct owner, its owner, and so on, arbitrarily deep).
- **`value is alive`** → `bool`, never throws: `false` for `undefined` and for a **dead** object, array or buffer (destroyed - 2.3, 2.5 - or handed over to a thread) and for a **destroyed lambda** (its owner ended), `true` for every other value
  (a living object, array, buffer or lambda, a number, a text, a `bool`, a `char`, an enum value). A lambda whose `on` target is destroyed is alive itself; `Handler.Alive(f)` (4.2) tells both. It is the test before a use that would throw: `if (x is alive && x.n > 0)`, `var d = list[i]; if (d is
  alive) { ... }`. It looks at the value only (no class, no type argument): the same in the VM and natively, a load and a compare of the generation natively. While the destruction of a scope runs,
  its objects are still alive (2.3). In `#performance` nothing is checked: natively the generation is not kept, so there only `undefined` is `false` (the VM still answers). There is no `is not alive`
  (as there is no `is not of`): `!(x is alive)` - `!` binds tighter than `is`. `alive` is a word only after `is` (a name everywhere else). Bytecode: `IsFrom 4` (BYTECODE.md).
- **`value is temporary`** → `bool` ([IS_TEMPORARY](IS_TEMPORARY.md)): true when the value belongs to the **statement temporaries** of a scope (2.1) - the
  running one's (`new Dog() is temporary`) or a caller's: a fresh receiver (`[3, 1, 2].Keep()`: `this is temporary` in `Keep`), the result of a call used as the receiver
  (`Make().Keep()`). Such a value dies at the end of its statement unless somebody keeps it; `if (this is temporary) { this.TakeTo(h) }` keeps it. A **fresh argument is not
  temporary** (`f(new Dog())`, `f(Make())`): it belongs to the call of `f` (`x is local` there, and `try x.TakeTo(obj)` takes it). False for a value a variable, a field, an
  element or the global scope owns, for a destroyed value and for `undefined`. Nothing moves by the test. Bytecode: `IsFrom 5`.
- **`value is local`**, **`value is global`** → `bool`: what `value is from local` and `value is from global` ask (2.2) - the value belongs to a scope of
  the running call (a local, something the call made in this statement, a fresh argument) / to the global scope.
- **Values without an owner** in these three tests: only objects, arrays, buffers and lambdas have an owner. `x is temporary`, `x is local`, `x is global` of a number, a
  `bool`, a `char`, a text or an enum value is the error **`TC060`** where the type is known (the test could only be false); behind `any` it is `false` at run time.
  (`x is from local`, `x is from global` keep their answer `false` without a report.) `temporary` and `local` are words only after `is` (names everywhere else); `global`
  after `is` is this test.

## 7. Exceptions

### 7.1 Base class

There is a built-in base class `Exception` (a class of the prelude, with the property `Message`) from which all exception classes inherit. The errors of the runtime (`IndexOutOfBoundsException`, `DestroyedException`,
`AccessDeniedException`, `UnitMismatchException`, `OverflowException`, `ArgumentException`, `MissingMemberException`, `ReflectionException`) derive from it as well. A call with a number of arguments that no method, constructor or lambda takes is an `ArgumentException`; a method or field that the value does not have (`obj.Nope()`, `p.Mesage`) is a `MissingMemberException` - both can be caught (and the type checker reports them already where it knows the class: `TC002`, `TC008`). A `private`/`protected` member that the code may not use is reported where the class of the object is known (the compile error `TC012`, in lax mode too); only a value of type `any` and the reflection throw the `AccessDeniedException` at run time. Its constructor takes the message and has the default `""`, so a derived class that does not call `base(...)`
simply has an empty message:

```
class Exception : IException {
    protected string message                        // the field behind the property
    public string Message { get { return this.message } set { this.message = value } }

    construct(string message = "") {
        this.message = message
    }
}

class InvalidUnitException : Exception {
    construct(string message) : base(message) { }
}
class TooLarge : Exception {
    construct(int size) { this.Message = "too large: " + size }
}
```

**`Message` is a property**: the property of `Exception` over its protected field
`message`, which keeps its name - so the runtime reads it for `print(e)` (`Class: Message`) and for the text of an unhandled exception, the
serializer writes `"message"` and the reflection lists the field as before (now protected). A derived class sets the message with `this.Message = ...`
or `base(...)`, and may still write `this.message = ...` (the exceptions of the prelude and of the standard packages do: they also derive from a program's own class `Exception`
that has a field `message`); `e.message` outside the classes of exceptions is `TC012`. A derived class that still declares its own field `message` (as
several did, to "redeclare" it) shares the field of `Exception` - the same storage, so `Message` reads what it holds. The other public members of the prelude's exceptions are
PascalCase too: `IndexOutOfBoundsException.Index`/`Length`, `UnitMismatchException.ExpectedUnit`/`ActualUnit`, `StackFrame.Function`/`File`/`Line` (the
naming convention of 5.1.2).

A program that declares a class `Exception` itself (as programs had to before the prelude brought one) replaces the one of the prelude; its derived classes get that one as their base.

**`IException`**: the prelude's interface of what every exception offers - `Message`, `StackTrace`, `Frames`, `CanResume` and, built in as on `Exception`, `resume` (7.5). `Exception`
implements it like any class implements an interface: only a property implements a property (a field does not, `E4065` - there is no exception to that). Interfaces of exceptions derive from it:

```
interface IException {
    string Message { get; set; }
    string StackTrace { get; }
    StackFrame[] Frames { get; }
    bool CanResume { get; }
}

interface INotFound : IException { string key { get; } }
class NotFound : Exception, INotFound { ... }
```

A value of IException or of an interface derived from it can be thrown (7.2) and caught (`catch (INotFound e)`, 7.3; the VM and the native build match the catch by the interface).
**A class that implements IException** - directly or through an interface derived from it - **must derive from `Exception`**: otherwise the compile error `TC049` ("Class 'Fake'
implements 'INotFound' (an IException) but does not derive from Exception - ..."), in lax mode too. So every object an IException holds - every thrown object - is an Exception at run time.

`throw` expects a value that derives (directly or indirectly) from `Exception` (checked like `is of`); otherwise a run-time error already at the `throw` itself.

### 7.2 Throwing

```
throw expression;
```

**Only an exception can be thrown**: `throw x` where the static type of `x` is known and is not `Exception`, a class derived from it, `IException` or an
interface derived from it (7.1) - another class, another interface, a string, a number, an array, a lambda, `undefined` - is the compile error `TC039` ("Only an Exception (a class derived
from it, or an interface derived from IException) can be thrown, not a value of type 'Oops'"), in lax mode too, for the statement and for `throw` as an expression (7.5). An interface that
does not derive from IException stays `TC039` whatever object it holds at run time: derive it from IException (`interface IReport : IException`) or cast the value to its exception class
first (`throw x!MyError`). A class whose only bases are interfaces derives from no class - it is no Exception. Through `any` (or the type `class`, a type
parameter) the run time checks it at the `throw`: a value that is no `Exception` is not thrown, the `throw` throws a catchable **`ArgumentException`** instead - "throw on an object of class
'Oops', which is no Exception - only an Exception (or a class derived from it) can be thrown." for an object, "throw on a value of type Int which is not an object." for a value that is
no object (the VM and the native build the same). So a `catch` only ever gets an `Exception`.

### 7.3 Catching

```
try {
    // ...
} catch (ErrorType e) {
    // only if the thrown value is an instance of ErrorType or a subclass
} catch (e) {
    // untyped catch-all, catches everything else
} finally {
    // always executed, also for uncaught exceptions before they propagate further
}
```

- Several `catch` blocks are checked in order; a typed `catch (Type name)` filters via an `is of` check, an untyped `catch (name)` catches everything. The type stands - as with every declaration (`int x`) - BEFORE the name.
  The type is an exception class or an interface derived from `IException` (7.1: `catch (INotFound e)` catches every exception whose class implements INotFound). A known type that is
  neither - another class, an interface that does not derive from IException - never catches anything, since only exceptions are thrown: the compile error `TC040` ("A catch of 'Oops'
  never catches anything: ..."), in lax mode too; the same for `catch threads(Type e)` and the implicit block catch (7.4).
- Since only an exception can be thrown (7.2), the variable of an untyped `catch (e)` has the type `Exception`: `e.Message`, `e.StackTrace` and `e.resume()` are
  checked like on `catch (Exception e)`, and a member that `Exception` does not have is `TC008` (`e.Mesage`). A member of a derived exception is reached with a typed `catch`
  (`catch (HttpException e) { e.status }`) or a cast (`(e!HttpException).status`); `any x = e` makes it dynamic again. Every thrown object is an Exception - also one thrown through an
  IException, whose classes derive from Exception (7.1) -, so `Exception` (with its whole API) is the type, not `IException`.
- The exception of a thread that no `catch` of the thread handles goes to the main program (SPEC 13): `catch threads(Type e) { ... }` catches it by its class or an interface derived from
  IException - the type is written as in `catch (Type e)`: a name, also qualified (`catch threads(Net.TimeoutException e)`, `catch threads(Shop.Orders.Refused e)`) -, `catch threads(e) { ... }` (a name without a type) and `catch threads() { ... }` every one. The `e` of an untyped `catch threads(e)` is an `Exception` like the one of `catch (e)`.
- `finally` is optional and runs **always**, on every path that leaves the `try`: normally, after a `catch`, on an exception that passes this `try` (also out of a `catch` block), on `return`
  (also in the `try`/`catch`/in a `foreach` inside it), on `break`/`continue` and on `leave`/`terminate`. The block sees the local variables of the function. A `return` in the `finally` replaces the return value, a `throw`
  in it replaces the original exception; `break`/`continue` out of the `finally` are an error. The return value of a `return` in the `try` is fixed before the `finally` runs (if it changes the variable, the return value stays).

### 7.4 `catch` without `try` – implicit block-scope catch

`catch` can also stand **without a preceding `try`**. It then acts like an implicit `try` block that starts at the position of the `catch` and extends to the end of the current enclosing block – all errors thrown afterwards in the same block are handled by this `catch`:

```
{
    riskyStepOne()

    catch (e) {
        log(e.Message)
    }

    riskyStepTwo()   // errors here are caught by the catch above
    riskyStepThree()
} // the protected area ends here with the end of the block
```

### 7.5 Default behavior & resume

Without a `catch` that matches, the program ends with an error message. A handler can also let the program go on: `resume` is a built-in method of every `Exception` (and of `IException`, 7.1).

```
class NoPort : Exception { public int Port = 80; construct() : base("no port") { } }
static int Port() { var e = new NoPort(); throw e; return e.Port }

try { print(Port()) } catch (NoPort e) { e.Port = 8080; e.resume() }   // 8080
```

- **`e.resume()` goes on directly behind the `throw` that threw last.** The handler is over at once (7.6). A `throw` in a `catch` block is such a place too: the program goes on in that block, and the block may itself
  resume, one level deeper.
- **It takes no argument.** What the handler has to say goes into a field of the exception. An argument is the compile error `TC002` where the type is known, through `any` an `ArgumentException`.
- **Nothing is left before the handler ends.** The handler runs on top of the place that threw, also where a `try` with `catch` blocks of other types only (or a `catch OtherType F()`, 7.7) lies between, in the same or in a
  deeper function: the frames and scopes under it are whole while it runs. When it ends without a resume they are left, innermost first, with their destructors; after a `resume` the `catch` blocks that were stepped over are
  active again. This holds in every program, with or without a `resume`. A `finally` on the way runs first (7.6), and what lies inside it is gone then; the end of a `sync` section is such a `finally`.
- **An error of the runtime** (7.1: arithmetic, an index, a member of `undefined`, a cast, a call, a check of a value that goes into a variable ...) **leaves the whole statement it happened in.** What the statement has done
  before stays done; its temporaries are released; the program goes on behind it:

| Statement | After the `resume` |
|---|---|
| an expression: `print("x: " + b.N)` | is not run |
| `x = a + b.N`, `x += b.N`, `x++`, `o.f = b.N`, `a[i] = b.N` | nothing is stored, the old value stays - plain or static, through a typed receiver as through an `any` |
| `var x = b.N` | `x` is `undefined`; where it is `defined`, or a `var` whose value is never `undefined` (`var x = a / b`), the value a `defined T x` has without a first value (8.10b: `0`, `""`, `false`, the first entry of an enum) |
| `return b.N`, a lambda of one expression `() => b.N` | gives `undefined`, or that value where the result is `defined` |
| `if (b.N > 3) { ... } else { ... }` | no branch runs, also no `else if` and no `undefined` branch |
| `while (b.N > 3)`, `do { ... } while (b.N > 3)`, the condition of a `for` | the loop ends |
| the first part and the step of a `for` | each is a statement of its own: the loop goes on |
| `foreach (x in b.List)` | no round runs; an error of the enumerator ends the loop; an element that does not fit the loop variable is `undefined` or the value above |
| `switch (b.N)`, one of its `case` values; the object of a `with` | nothing of the `switch`, of the `with` runs |
| the first value of a field, of a parameter | as for `var x` |

- The rule ends with the method: the statement that called it goes on with the `undefined` that its `return` gave. A constructor always calls the constructor of its base class: an argument of `: base(...)` that failed is
  `undefined` or the value above.
- **`throw` as an expression** (`x ?? throw e`) is no error of the runtime: the program goes on directly behind it, in the statement, with `undefined` or the value above. The same holds for a **parameter** whose check failed: the method runs.
- **A property** is no exception from the rule for assignments, nor is `a[i] = v` through `operator[]`: where a value does not fit the parameter of the setter, the setter does not run. An error in the body of a setter leaves its
  statement there.
- **A place that is never undefined and whose type has no such value** (a class, an interface) cannot go on - `defined Box b = f()`, the `return` of a `defined Box` -: the same exception is thrown again at the same place.
- **No endless loop.** An exception that a place throws again directly after its `resume`, with no other code in between, cannot be resumed: `resume` throws a **`ResumeException`** out of the handler to the outside; the other
  `catch` blocks of the handler's `try` do not catch it, its `finally` runs. A `throw` statement goes on behind itself and is never such a place, also not in a loop.
- **`e.CanResume`** is false exactly where `resume` would throw a `ResumeException`: the place above; an exception that is not being handled now (its handler is over, it was resumed already, it was never thrown); a `finally`
  ran on the way to the handler (also the end of a `sync` section), so the throw site is gone.

```
static defined Box Need(Box b) { if (b == undefined) { throw new Exception("no box") }; return b.Inner }
```

`Need(undefined)` with a handler that always resumes: "no box"; the error of `b.Inner`, whose `return` has to give a `Box`; the same once more - now `CanResume` is false, and the
`ResumeException` leaves the handler. With the result `Box` the method returns `undefined`.

- `resume` can be called from deeper code to which the exception was passed on (7.6). On a value whose static type is known and is no exception it is the compile error `TC008` (in lax mode too), unless that class declares a method
  `resume` of its own; a receiver typed `any` is looked at at run time.
- **What it costs:** nothing where nothing is thrown, and a program that never uses `resume` holds nothing of it.

### 7.6 Interplay with ownership

During stack unwinding through a thrown exception, all scopes that are left are dissolved regularly as when a block is left normally: objects whose owner is one of these scopes are deleted in a cascade (including `destruct()` calls). With `resume()` nothing of the throw site is left.

**Who owns the exception.** A thrown exception is an ordinary object with an owner, and the owner changes with its journey - never to the global scope:

- **At the `throw`** the throw claims it (2.1): it leaves its owner (the scope of the throw site, the statement temporaries, or - for `throw e` - the scope of the handler that has it) and belongs to nobody while it travels, like a returned value (2.3). The scopes that are left on the way up do not destroy it. It travels with the unwinding to the next handler that takes it.
- **In the handler** every `catch` block has a scope of its own, and the exception belongs to it (the catch variable, also when the `catch` has no variable). The scope is left like any scope: after the scopes of the throw site that the unwinding leaves (2.3), when the handler ends - normally, by `break`/`continue`/`return`, by another exception, by `resume`. The exception then dies with its destructor (also those of the derived classes) and with what it owns (its stack trace, the objects it holds). A `catch (Type e)` that does not match never has it: it goes on to the next handler.
- **Rethrow.** `throw e` in a handler hands the exception on like a `return`: it leaves the scope of the handler and belongs to the next handler that takes it, to its scope. A new exception thrown in a handler is a new object; one that holds the old one (`new Cause("...", take e)`) owns it like any object owns what it holds, and the old one dies with it.
- **Taking it out.** The handler's scope is an ordinary scope, so everything of 2.1 and 2.2 holds: `return e` gives it to the caller, `keep = e` (a variable of an outer block of the method) moves it up to that block, `obj.f = take e` / `e.TakeTo(obj)` / `take e` give it to an object. `obj.f = e` without `take` only refers to it, and it dies with the handler.
- **`e.resume()`** ends the handler **at once**: its scopes are left before the program goes on behind the `throw`, also those of the methods between the handler and the call of `resume`. The exception does not die with them: it
  **belongs again to whoever threw it**. `var e = new Missing(); throw e; return e.Port` reads what the handler stored in `e.Port`; the exception of `throw new X()` dies at the end of that statement; after `throw e` in a `catch` block
  it is again the exception of that block. What the handler puts into it follows the ordinary rules: `e.answer = take local` goes along, `e.answer = local` is a reference to an object that dies with the handler. When the handler
  gave the exception away (`take e`, `keep = e`), it stays there, and the thrower has a reference to it.
- **Nobody catches it:** the exception is reported (message and stack trace on the error output) and the program ends like at its normal end, with the exit code 1: the open scopes of the throw site are left - innermost frame first, within a scope the oldest object first, `finally` blocks run on the way and a `finally` that throws or returns displaces the traveling exception as below - and then the global scope is released in the usual order, so the destructors of the open scopes and of the globals run. The exception itself is the last to die (it is handed to the global scope after the report). An exception that is thrown during this teardown - by a destructor, or by a `finally` on the way - is **swallowed**; the teardown goes on (it does not start again). **A destructor that throws while the globals are destroyed at the normal end** (no earlier failure) is the same case: nothing catches it there (the handlers of the program's functions are gone, `catch threads` is for the threads, and there is no handler for the global scope) and the code that runs at that time is not safe, so the exception is destroyed at once (destructor, what it owns) and **dropped without a message** - the other destructors still run - and the exit code stays what it was (0, 1 after an earlier uncaught exception, the number of `terminate(n)`). A **Debug** build (the VM in the mode Debug, a native `-m debug`) writes one line on the error output for each: `(dropped while the program ends: Unhandled exception of type 'T': text)`. A destructor that catches its own exception, or a destructor that runs inside a function whose `try` takes the exception, is not affected. Crashes (a segfault, a stack overflow, running out of memory, the last-resort handler of exit code 70) do not run any destructor. In a native program the unwinding exists when the program uses exceptions or has a class with a `destruct()`; a callback of a native that nobody awaits, or a handler of the host, reports it on the error output and the exception is destroyed after the report; the exception of a `fire` thread or of a job goes to `catch threads` of the main program (13): it waits there owned by nobody, until the thread (or the job) has ended completely - its scopes, its global scope with the destructors - and then belongs to the scope of the `catch threads` handler (below).
- **In a thread or a job.** The exception that no `catch` of a `fire` thread, of a job of `fire global` (the main program) or of a `fire on` block takes ends that thread or job and travels to the main program like a returned value: it belongs to nobody. The thread has ended completely before the main program gets it - its scopes and its global scope are destroyed, destructors run (also those of the objects that a `handover` gave it, also after a failure) - and then the matching `catch threads` handler (the first that matches; 13) is called like a `catch` block: the exception belongs to the scope of the handler and dies when the handler is left, with its destructor and what it owns; `kept = take e` takes it out as in any handler, `kept = e` without `take` leaves a reference to a dead object (`DestroyedException`). What the exception holds goes with it: the objects it owns, and its strings as copies for the main program (they can be read when the thread is long gone); a reference to an object of the thread that the exception does not own is a reference to a dead object in the handler (the thread's objects went with the thread). A handler that matches nothing: the exception is reported, the program ends as at an exception that nothing caught in the main program (exit code 1, the scopes and globals destroyed, the exception dies last). When the program ends while threads still run, the end of the program waits for them and delivers their exceptions to the handlers; an exception that nobody could take (the program is aborted) is destroyed without a message.
- **`finally`** runs while an exception passes: the code of the `finally` runs as usual, and while it runs the traveling exception (and an ownerless object that a `return` carries through the `finally`) belongs to the scope of the `finally` block, so that it cannot leak; when the block ends normally it is unlinked again and travels on. A `finally` that is left by its own `throw` or `return` ends the journey of the exception: it is not rethrown (the `throw` replaces it, 7.3) and it **dies** - with its destructor and what it owns - together with the scope of the `finally` block, as the oldest object of that scope, so **before** the objects that the block itself declared (a scope destroys oldest first). With a `throw` this happens while the new exception unwinds: the catch body of the new exception has run on top of the throw site by then, and the displaced exception dies after it and before the handler scope of the new exception. With a `return` it dies when the `finally` block is left. `break` and `continue` cannot leave a `finally` (compile errors E4027/E4029), so only `throw` and `return` displace. This holds in a method, a lambda, a generator and a `fire` thread, in nested `try`/`finally` (each level displaces the one before) and in a loop (nothing accumulates: the memory is flat), in the VM and natively.

### 7.7 `catch` in front of an expression

```
catch expression
catch ExceptionType expression
```

**`catch expression`** evaluates the expression and gives its value. If it throws, the evaluation is aborted and the result is `undefined`:

```
defined int port = catch ReadPort() ?? 8080
var cfg = catch IOException File.ReadAllText(path)      // any other exception passes
return catch list[i].Name
print($"{catch a / b ?? 0}")
```

**What happens on an exception** is what `try { x = expression } catch (e) { x = undefined }` does (7.3, 7.6): `finally` blocks on the way run, the scopes of the functions that are left are dissolved, then the temporaries
the expression had made so far die, then the exception - no variable holds it. The order of the destructors is that of 7.6. The exception is never resumed (7.5). An exception that a handler inside the expression takes, also one that resumes,
does not reach the `catch`. In a lambda, a generator, a constructor or a `fire` block the form means what a `try` at that place means; a thread that the expression starts throws in its own thread, not here.

**With a type** the form takes only exceptions of this class, of classes derived from it, or of classes that implement this interface derived from IException; every other exception passes as if there were no `catch`. The name may be qualified
(`catch Net.TimeoutException client.Read()`). A known type that is no exception is `TC040`, an unknown one `E4030`, as in `catch (T e)`. Nesting gives several types: `catch IOException catch ParseException F()`.

**The type** of the form is the type of the expression, but the value may be undefined: `defined int p = catch F()` is reported like every other value that may be undefined (`TC022`), `catch F() ?? 0` is a `defined int` when `F` gives an int. The
expression is checked against the target as if the `catch` were not there (`float f = catch 4`, `byte b = catch x!`). The result belongs to nobody yet when the value of the expression did not (2.2): `Dog d = catch new Dog()` owns the dog.
`undefined` does not tell a failure from an expression that gave `undefined`: where the difference or the reason matters, use `try`.

**What the expression assigned or proved** does not hold behind it: a variable assigned inside may still have its old value, a test of the type inside (`x is of T`) narrows nothing behind it.

**Precedence.** `catch` binds more loosely than arithmetic, comparison, bit and logical operators, and more tightly than `??` and `? :` (1.1): `catch a + b ?? 0` is `(catch (a + b)) ?? 0`, `catch ok && F() ? 1 : 2` is `(catch (ok && F())) ? 1 : 2`.
It may stand wherever a prefix operator may: as an argument, an element, the right operand of an operator (`1 + catch a + b` is `1 + (catch (a + b))`), in an interpolation, behind `return`.

**As a statement**, `catch` also takes what only a statement can do: `catch Save()`, `catch x = F()`, `catch a.b += 1`, `catch i++`, `catch delete x`. The whole assignment is tried, with a `??` or `? :` on its right: `catch x = F() ?? 3` tries `F() ?? 3`.
If it throws before the value is stored, the target keeps its old value; `x = catch F()` stores `undefined` instead. A declaration cannot stand there (`E3219`): `var x = catch F()`. In a value an assignment needs parentheses: `y = catch (x = 3)`.

**The `{` decides.** `catch (...)` followed by `{`, also on the next line, is a handler: that of the `try` before it, or that of the rest of its block (7.4). `catch threads(...) {` and `catch terminate(...) {` are those of the program. Everything else is the form of this section: `catch (a + b)`,
`catch (F()).G()`, `catch (F());` in front of a block of its own. Directly behind the block of a `try` a `catch` is always its handler (`E3049` without parentheses). `catch` without an expression on its line and `catch { ... }` are errors (`E3216`), and so is
`catch (e) { ... }` where there is no block to handle (`E3217`).

**Type or value.** In `catch Name X` the name is the type when X can only begin an expression of its own: a name, a literal, `new`, `this`, another `catch` (`catch Name F()`, `catch Name new Dog()`, `catch Name "x"`). Before `(`, `[`, `-` and the other tokens that
could also continue a value, the name is the type when the program knows an exception class or an interface derived from IException of that name (`catch IOException (a + b)`, `catch IOException -x`), otherwise a value (`catch f(a + b)`, `catch x - 1`). At the end of a line the
name is a value.

An expression tree (`lambda expression<T>`) cannot hold the form (`TC030`). A `catch` around a literal, a local variable, `this` or a lambda costs nothing; around anything else at most what a `try` block costs.

## 8. APIs, bit widths, pointers/unsafe, arrays, enumerables

### 8.1 Declaring native functions (`extern`)

```
extern int MessageBoxW(int hwnd, string text, string caption, int type)
extern PlaySound(string path)   // no return type -> effectively returns 'undefined'
```

`extern` declares only the **signature** – no body. Which library it is in says the
`#extern "libName"` directive before it (8.1.1). Without one, compiling does not fail - the
declaration and the library are decoupled - but the call ends the program with a clear error.

(What a native of a package declares as its result is checked when it returns: an `ArgumentException` at the call when it is something else.)

Most programs do not need it: the natives of a [package](../packages/natives.md) are the usual way to
call C or C++, and `Library.Load` loads a library whose name is known only at run time
([Native code](../language/18-native-code.md)).

#### 8.1.1 `#extern "libName"` – dynamic linking

```
#extern "kernel32.dll"
extern int GetTickCount()

#extern "user32.dll"
extern int MessageBoxW(int hwnd, string text, string caption, int type)

print(GetTickCount())
MessageBoxW(0, "Hello!", "Title", 0)
```

`#extern "libName"` is a preprocessor directive (not an expression, not a
statement with a run-time effect) – it determines against which native
library **all following** `extern` declarations in the source text
are dynamically bound, until another `#extern` directive changes that.
On the first call the runtime loads the library, looks up the export under exactly the declared name and
calls it with the passed arguments. Parameter and return types: `bool`/`int`/`float`/
`char`/`string` as well as pointer types (as a raw native address).

fire brings no declarations for the APIs of an operating system along.

#### 8.1.1a `inline c` – functions with a C body

```
inline c int Add(int a, int b) { return a + b; }
```

A function whose body is C: the lexer reads the body as one raw token (from the first `{` after the parameter list to its `}`; braces in C strings,
character literals and comments do not count), the preprocessor of fire leaves its lines alone (its `#if` is C's), and the native generator puts it
into the program as `static <C type> fire_inl_<Name>(...)` with a `#line` to the fire source. It is called like an `extern` function (`CallExtern`),
the arguments converted by their declared types: `int` -> `FireInt` (`int[N]`: `intN_t`), `float` -> `Real`, `bool`, `char` -> `uint32_t`,
`string` -> UTF-8, `byte name[]` -> `uint8_t* name` + `FireLen name_length` (`uint64_t` on a system with 64 bits, else `uint32_t`), `any` -> `Value`, pointers -> `void*`; the result likewise
(`undefined`: none). The VM cannot run it: a call throws (an alternative goes in `#if native ... #else`). A native build adds the kind of its toolchain
as a symbol of `#if` (`gcc`, `clang`, `msvc`, `tcc`, `watcom`, ...). In a class, `[access] [static] inline c ...` is a static method whose body calls
the C function `<Class>_<Name>` (C: `fire_inl_<Class>_<Name>`); the error of the VM names it `Class.Name`.

### 8.1.2 `#include "fileName"`

```
#include "shapes.fire"

var c = new Circle(2.0)
```

Pure **textual preprocessing** before the actual parsing (like a
classic C preprocessor): `#include "fileName"` is replaced by the (recursively
also preprocessed) content of the referenced file, relative
to the directory of the including file. Unlike in C the same
file is inserted only **once** in total (later `#include`s of the same,
already inserted file are silently skipped – like
`#pragma once`) – this prevents duplicate class/`extern` declarations
when two files include the same third file. Circular includes
are detected and abort with a clear error.

**Markup of a user interface**: a file ending in `.fxml` is not read as text but translated first - `#include "Form.fxml"` inserts the fire script generated from it ([UI markup (.fxml)](../ui/markup.md)): the base
class of the code-behind with the elements, handlers and data bindings of the interface. Mistakes in the markup abort with the line of the markup file.

The rule "only once" holds for the whole program, not per root file.

### 8.1.3 `try` in an expression

`try` followed by `{` is a try/catch block (statement); in front of these forms it is an expression, a `defined bool` or `bool` that says whether it
happened, instead of an exception: `try sync x` (below), `try process x` ([Threads and actors](../language/15-threads-and-actors.md)), `try take x`,
`try x.TakeTo(owner)`, `try x.TakeLocal()`, `try x.TakeUpwards()` and `try x.TakeGlobal()`, also after `?.` (2.2), and `try delete x` (2.5). In front of anything else, such as a call `try Name(...)`, it is an error (`E3036`): `catch Name(...)` catches the exception of an expression (7.7).

`try sync x` is `false` only when another thread writes into the owner of the original or waits for that already; otherwise it waits, like `sync x`,
for the next safe point of the owner and writes (`undefined`: the original is gone; DECISIONS Nachtrag 25.12.2026 (4), THREADING_DESIGN 4.5).

While a `fire` thread is inside `sync global { }`, another `fire` thread that reads a global variable, a static field or an object or array of the globals waits until that block is over (also when a method
or a lambda it calls reads; DECISIONS Nachtrag 25.12.2026 (6), THREADING_DESIGN 4.5); the block itself reads at once.

### 8.1.4 Native callbacks

A native of a package may take a lambda, keep it and call it (`callLam`, [Writing natives](../packages/natives.md)).

**Where a callback runs.**

- **On the thread of the program** (the normal case: the program calls e.g. `Window.Tick`, and the events fire during it) the lambda runs **nested**
  in that call, with the **real global variables**, reading and writing, like any other lambda (4.2) - nothing is concurrent, so there is nothing to
  isolate. `leave`/`terminate` in the callback act on the program. As with destructors and properties, during a
  nested callback `leave`/`terminate` of other threads is not checked (only afterwards).
- **On another thread** (a thread of the library, e.g. a serial event) the callback is **queued** to the main program and runs there - automatically at a
  safe point or at `sync globals`, as `#globaljobs` says (with `sync`/`#nosync` only then) - with the real globals. When the main program has ended, it
  no longer runs.

**An exception that leaves a callback.** It depends on whether the program waits for the native that runs the callback:

- **Synchronous** - the callback runs during a native call of the program, on its thread (the events of `Window.Tick`, `Window.Cycle`, `WindowManager.Tick`/`Run`/`RunModal`; a
  native of a package that calls a lambda it was given): the exception does **not** run the catch blocks around the call while the native is still running. It is kept; the
  native's further callbacks do not run (the other handlers of the event, the rest of the events of that cycle); the native finishes as usual (it frees what it holds); then
  **its call throws the exception** - the same object, with its fields and trace - and a `try` around the call catches it like any other. Without such a `try` it is an ordinary
  unhandled exception: the program ends (`win.Run()` with a throwing handler ends the program, in the VM and natively). The catch block runs after the native has returned, so
  `resume()` cannot go back into the callback. A window event handler that runs as a member of the main program's group (the program has tasks) counts as synchronous until it
  first waits.
- **Asynchronous** - nobody waits for it: a callback at a safe point (the cycle a started `WindowManager` asks for, a host service, a callback from another thread queued to the
  main program, a group member that goes on after a wait), or an idle turn of a wait. The exception is **reported** - one line on the error output,
  `(unhandled exception in the callback: Unhandled exception of type 'Class': message)`, the same in the VM and natively - and
  the program goes on.

The windows' prelude restores its state when a handler throws (`try`/`finally` in `Window.Cycle`, `WindowManager.Tick`, `Run` and `RunModal`): the manager is ready for the next
`Run`, a modal loop ends (the other windows take input again; the modal window stays open as an ordinary window).

In a native build a package's `callLam` is `fire_cbCall` (fire_rt.h): a catch for every exception around the lambda that keeps it (UW_DEFER), a guard that runs no lambda
while an exception or a `leave` unwinds, and `fire_cbRethrow` at the call site of every native of a package. In a package library for the VM
the host keeps the exception (`fire_host.call_lambda` gives 2, native/abi/fire_pkg_abi.h) and throws it when the call returns.

### 8.1.5 Preprocessor directives

A directive has the form `#name` or `#name value`; it stands alone on its line. The arguments are literals (a string, a number with or without a
unit, a character, `true`/`false`, `undefined`), no expressions: before the program is parsed there are no variables.

| Directives | What they do |
|---|---|
| `#include "file"` (8.1.2), `#import "package"` (8.18), `#using Name` | bring other code in |
| `#if`, `#elif`, `#else`, `#endif`, `#ifdef`, `#ifndef`, `#error` | conditional compilation (8.1.7) |
| `#nowarn CODE, ...` | switches warnings off (8.1.8) |
| `#debug`, `#performance`, `#floatwidth n`, `#intwidth n`, `#noconsole` | how the program is built |
| `#name`, `#codename`, `#author`, `#comments`, `#description`, `#icon`, `#version`, `#fileversion` | what the program says about itself |
| `#extern "lib"` (8.1.1), `#noshadow` | hold for the declarations that follow |
| `#lax`, `#strict`, `#stacktrace off\|calls\|lines`, `#globaljobs safepoints\|sleep\|sync`, `#nosync`, `#timeout value`, `#endwait value` | settings of the program |

The preprocessor carries out the first five rows and passes every other line on; the parser reads the last two. A name neither knows is the error `E3013`. A
program or a package cannot define directives of its own.

### 8.1.7 Conditional compilation (`#if`)

```
#if windows
    var port = "serial:COM3"
#elif esp32 && native
    var port = "uart:1"
#else
    var port = "serial:/dev/ttyUSB0"
#endif

#ifdef DEBUGGING
print("starting")
#endif
```

A preprocessor feature (text, before the lexer, like `#include`): the lines of a branch that is **not taken** are replaced by empty lines - they are
never lexed, parsed or checked, so they may use libraries, classes or syntax that do not exist on the target (`#import "graphics"` in a branch for
`windows`), and the line numbers of everything else stay the same.

| Directive | Meaning |
|---|---|
| `#if expr`, `#elif expr`, `#else`, `#endif` | choose a branch; `#if` can be nested; every `#if` is closed in the file it starts in |
| `#ifdef NAME`, `#ifndef NAME` | the same for one symbol |
| `#define NAME`, `#undef NAME` | add or remove a symbol (from here on, also for the files processed after this one) |
| `#error text` | in a branch that is taken: stops the compilation with `text` |

`expr`: symbol names, `true`, `false`, `!`, `&&` (binds tighter), `||` and parentheses. Names are case-insensitive; a name that is not defined is false.

**Symbols** come from the build:

* the target (`TargetProfile.Symbols`): `windows`, `linux`, `macos` (and `posix` for the last two), `esp32` and `freertos` for the board, the symbols a target of
  `fire.native.json` lists under `symbols`;
* the engine: `vm` or `native`;
* `float32` when `float` has 32 bits (`-f 32` or the default of the target; `#floatwidth` is read after the symbols are needed);
* `word16`, `word32` or `word64`: the width of `word`, the target's machine word (8.10a; `wordWidth` of the target);
* `-D NAME` on the command line (repeatable, also `--define NAME`, `-DNAME`).

The VM that runs a script in the editor uses the machine it runs on (`windows`, `linux` or `macos`, `vm`), so the same script does the same thing in the editor and
as a native program for the same system. The live diagnostics of the editor do the same; an `#import` in a branch that is not taken does not import. The editor greys out the lines of the branches that are not taken (the symbols follow the configuration of the script: with `"engine": "native"` in the nearest `fire.native.json` its target, engine `native` and its defines, otherwise the machine and `vm`); they get no syntax colours.

### 8.1.8 Warnings (`warn`) and error codes

```
class Cache {
    Flush() {
        warn 204: "Flush is obsolete, use Clear() - it goes away in the next version"
        this.Clear()
    }
}
```

`warn <id>: "text"` is a **warning of the developer in the code**: it points to a problem or to something that is going to be obsolete. It is a statement, and it may stand wherever a statement
or a member of a class may. The compiler **reports** it (the editor lists it in the Error List and in the Build Log, an amber squiggle marks the line; the command line prints
`warning W204: ... (line 3)` to stderr) and **does not compile** it: nothing of a `warn` reaches the program, it costs nothing at run time, and the build does not fail because of it. `id` is
a whole number from 0 to 99999 that names the warning - its code is `W<id>`, e.g. `W204`. `warn` is a keyword only where a number and a colon follow it, so it remains usable as a name.

**Where it is reported** depends on where it is written:

* in the code of the program (outside of classes): where it stands;
* in a **class body**, outside of its members: the class is obsolete - reported at every `new` of the class and at every static access (`Cache.Make()`);
* in a **constructor**: reported at `new` with that many arguments;
* in a **method**: reported at every call of the method (that name, that many arguments);
* in a **property** (or next to a field it belongs to): reported at every access.

A warning of a class or member that is never used is never reported, and each place of use gets it once (`Flush is obsolete, use Clear() (Cache.Flush)`: the text and where it was declared). The
class's own code is not told about its own obsolete parts. As the language has no static types, the compiler knows the class of an object only when it is clear from the code - `this`, `new Cache()`,
a variable declared with a class (`Cache c`) or with `new` (`var c = new Cache()`), a parameter with a class. A call on an object of unknown class (an untyped parameter, the result of a call) reports
the declared warnings of every class that has a member of that name and that number of arguments - with the class in the message, so that it can be told.

**Switching warnings off** ([Switching warnings off](../tools/warnings.md)): `#nowarn CODE, CODE ...` (codes separated by commas or blanks, case-insensitive) is a directive of the preprocessor: a line whose
first character is `#`, in a branch of `#if` that is taken. It holds for the whole **file it stands in** - not for files it includes, except for the script of an included markup file - and for every
warning of forge with that code, whichever part reports it. `settings.noWarn` of a project does the same for all its files; the lists of the solution and the project are added up. Only
warnings are switched off: an error, also a finding of the type checker in strict mode, stays. A code that no warning has is the warning `E2025`. The sources of imported packages
follow their own directives and settings only.

Every **error** of the compiler has a code, too: `E` and four digits (`E4022: Unknown identifier 'x'`); [Error codes and warnings](../tools/errors.md) lists them. After a build, its errors and warnings are in the Error List
until the next build replaces them; the Error List has a filter for the warnings.

A reference `ClassName.Member` to a static member that the class (or a base class) does not have is an error when the program is compiled (`E4056`), not a failure at run time.

The initialisers of static fields run once at program start, before the first top-level statement, in **dependency order**: the resolver
finds for every static initialiser the static fields it reads - by name, as `Class.field` or `this.field`, also through
a base class - directly and in the code it reaches: static methods and properties, instance methods called on `this` or on a receiver whose class
the resolver knows (`this`, a variable declared with a class or initialised with `new`), constructors (with `base(...)`), the parameter defaults and
the instance field initialisers of the classes it instantiates, transitively. A plain assignment `A.x = v` is a write, not a read. Not followed:
lambda bodies (they run when called), receivers of an unknown class (`any`, interfaces), reflection, overrides in derived classes. The compiler
(`StaticInitOrder`) runs the initialisers in a topological order of these dependencies; ties - and everything without dependencies - keep
the order of the declarations (class by class in the order of the program: prelude, imported libraries, then the files in their order; in a class
from the top down). The order is the one of the top-level code, so the VM, the native program (and its modules) and plugins (which run the
initialisers of their classes themselves) agree. A cycle is a resolver error: `E4078`, naming the cycle (a
field that reads itself in its own initialiser: `E4073`). A static initialiser that reads a top-level variable directly is the resolver error
`E4079` - the top-level code runs only after the static initialisers (a read in a lambda or in a method called by it is not reported).

### 8.2 Bit widths for `int`/`float`

```
int[8] a        // 8 bits
int[16] b       // 16 bits
int c           // default: highest precision (64 bits)
float[32] Compute(int[16] x) { ... }   // also for parameters/return types
```

Syntax: `[bit width]` directly after the base type (`int`/`float`), allowed
are `8`, `16`, `32`, `64`. Without it the highest precision applies (64 bits,
i.e. int64 or double). This bracket deliberately stands directly after the *type*
– in contrast to array brackets, which stand after the *identifier* (see
8.4), so there is no ambiguity. An **array return type** (8.4.1)
has no identifier after which the brackets could go: there *empty*
brackets stand after the type (`int[]`) - a bit width always has a number
(`int[8]`), which tells the two apart.

**Copy behavior** ([TYPING](TYPING.md) 4.2, phase 3): a value goes into a variable, field, parameter, return value or
element of a **narrower** width only when it certainly fits - a literal in range (a hexadecimal one: when its bits fit, 1.1a), a value the compiler proves (`n & 0xFF`, `(n >> 8) & 0xFF`,
the xor of two bytes, a choice between such values, the counter of a plain counting loop - `for (var i = 0; i < 256; i++) buf[i] = i`, whose
body does not assign `i`) or a cast: `n!byte` checks and throws the `OverflowException` when the value does not
fit, `n$byte` cuts (3.1). Anything else is the error `TC001`/`TC002`/`TC003`, in lax mode too: `byte b = n` ("an 'int' is not proven to fit a
'byte' (0 to 255) - write 'n!byte' (throws if it does not fit) or 'n$byte' (cuts it)"), `int[8] s = mid` of an `int[16]`, `float[32] g = f`,
`int i = 2.5`; a literal that never fits is said so (`byte b = 256`: "256 never fits a 'byte' (0 to 255) - write a value in range, or
'256$byte'"). A wider width takes a narrower one implicitly (`int x = b`, `int[16] m = s8`, `float f = g32`). A value whose type is not
known (`any`, lax mode: the warning) is checked at run time like `!` - it throws where it does not fit. A **compound assignment** and
`++`/`--` need no cast, and their result is checked: `byte b = 250; b += 10` is an `OverflowException` and leaves 250, `b$ += 10` is 4 (1.1). What follows is the
cut itself, the one of `$` (`convertWidth` in `fire_rt.h`, the same in the VM and natively):
for `int` two's-complement truncation, for `float` by rounding to nearest (ties to even) to IEEE754
binary32 (32 bits), IEEE754 binary16 (16 bits, half precision, a too large value becomes
infinity) or FP8 E4M3 (8 bits, the OCP 8-bit float "E4M3FN": bias 7, 3 mantissa bits,
largest value 448, no infinity - a too large value saturates to +-448, NaN stays NaN).
The width is applied on every assignment: the resolver keeps the
declared width of every variable and parameter, the compiler that of every field name
(when all classes that declare it agree), and emits an implicit `ConvertWidth`
before the store - with the check of `!` (the flag 16 of `ConvertWidth`, BYTECODE.md), without it for `$` and the bit operators (`b <<= 1`). Implicit means: only a number of the declared kind is converted
(`int[8]` an `int`, `float[32]` a `float`); every other value is
stored as it is. A parameter given an `any` takes what a variable takes and checks what it then holds: the code of a char (`'Ł'` into a `byte` is an
`OverflowException`), a whole number as a float (`70000` into a `float[16]`), a number in the unit of the declaration (`2m` is 200 in an `int[8]:cm`, `200mm` is 20). Where the name alone does not tell the width (another class has a field or a property of this name and another type, or the object
is an `any`), the store itself checks the width of the field of this object, after its unit and its kind (`vmFieldStore` in the VM, `storeWidth` natively);
through an `any` too the width is that of the number in the unit of the field: `o.w = 200mm` stores 20cm in an `int[8]:cm w`, `200cm` is the `OverflowException` (an element of an array and the result of a method do the same with a value of type `any`);
a property never gets the width of a field that only shares its name. A char that goes into an `int` with a unit is a number without one: the
`UnitMismatchException`, at a field as at a variable. The value of an assignment to a variable or a field is what the
variable or field took: `any r = (a.i = 'a')` of an `int i` is 97, `(a.h = 2.6)` of a `float[16] h` 2.599609375. The value of an assignment to a property or through an `operator[]=`
is the value assigned (`(b.p = 2.6)` is 2.6): the setter may store something else. `byte` keeps `0`...`255` (unsigned), `int[N]` wraps in two's
complement, `float[32]`/`float[16]`/`float[8]` round. `print` shows the stored value
(`float[16] h = 0.1` prints `0.0999755859375`).

**Raw data without a unit: `byte` and `word`.** `int`, `int[N]`, `float` and `float[N]` carry units (3.x) as before.
`byte` and `word` (8.10a) are raw data: they have **no unit**. A unit at them - a value with a unit stored there
(`byte b = 5m`, `word w = 3s`, `byte data[] = [1m]`), a unit at the declaration (`byte b : m`, a field, a parameter) - is
the type checker's `TC017`, an error in lax mode too (take the number with `::unitless`). A value whose unit the checker
cannot see (`any x = 5m; byte b = x`) loses its unit when it is stored or given to a parameter, a `defined` one too: the stored value never has one (the VM and natively).
A word goes into a `byte` (and an `int[N]`) only by a cast (`w!byte` checks, `w$byte` cuts like an int; 8.10a).

**The width as a number: `Bits`.** Every value type tells its width in bits, at the type and at a value: `int.Bits` (the
program's int: 64, or 32/16 with `#intwidth`), `int[8].Bits` (8), `float.Bits` (the program's float), `float[32].Bits`, `byte.Bits`
(8), `char.Bits` (16), `bool.Bits` (1), `word.Bits` (the target's word, the same as `Word.Bits`); `x.Bits` of a variable, field or
any expression of a value type is the width of its declared type (`int[8] small; small.Bits` is 8). It is a `defined int` and a
constant: the compiler puts the number in (the expression `x` is still evaluated), natively a plain C number. Not for arrays and objects.

#### 8.2.1 Program-wide float precision (`#floatwidth`)

```
#floatwidth 32      // every `float` without an explicit bit width is a 32-bit float (default: 64)
```

Without a directive `float` is a `double` (64 bits). `#floatwidth 32` makes it a 32-bit IEEE float for the whole program, which is
what small targets with a single-precision FPU (ESP32) want. It is meant to be **the same program with the same results** in
every engine: the VM rounds every float result (and every float constant, and every int that is converted to float) to the
nearest 32-bit float, which is exactly what a float32 CPU computes for `+ - * /` and `%`; `print` shows the shortest text that reads back
as the same 32-bit float (`0.1 + 0.2` is `0.3`, `1.0 / 3` is `0.33333334`). The native backend (see `NATIVE_BACKEND.md`) then computes
with `float` instead of `double`.

The build can override the directive: `forge run|build|native ... -f 32|64` (and `floatWidth:` / `floatWidthOverride:` for
hosts that call `Linker.CompileAndLink`). Any other value is an error. The precision is process-wide while a
program runs; explicit widths (`float[16]`, `float[64]`) keep their meaning.

#### 8.2.2 Program-wide int width (`#intwidth`)

```
#intwidth 32        // every `int` without an explicit bit width is a 32-bit int (default: 64)
```

Without a directive `int` has 64 bits - on every target, the small ones included. `#intwidth 32` makes it a 32-bit two's
complement number for the whole program: every operation computes as before and its result is cut to 32 bits
(`2147483647 + 1` is `-2147483648`, `65536 * 65536` is 0, `1 << 32` is 0, `-2147483648 / -1` is `-2147483648`). An int
literal is never cut silently (**A literal is whole**, below). The VM cuts every int it computes (process-wide while a program
runs), the native backend stores an int in an `int32_t` (`FIRE_INT32`) - the same results in every engine. Explicit widths
(`int[8]`, `int[64]`) keep their meaning. An explicit width beyond the program's (`int[64]` with `#intwidth 32` or `16`, `int[32]` with `#intwidth 16`) is kept by
the value: a variable, parameter or field declared so stores the number whole, and the value carries its width on - an operation with
such an operand computes in that width and its result keeps it (`int[64] t = ...; t * 3` is a 64-bit number), until it is stored
into an explicitly narrower declaration (`int[32]`, `int[16]`, ...), which cuts as always. A plain `int` holds the program's int: a
field, parameter, return value or variable declared `int` takes a wider value only by a cast (since phase 3 of [TYPING](TYPING.md) `TC001`:
declare `int[64]`, or write `!int` (checked) or `$int` (cut)); a compound assignment (`n += t`) checks it (an `OverflowException`), one with a bit operator (`n |= t`) cuts it (the warning `TC021`); a `var` takes the width of its initializer. A whole number from native code (a package, the host) that does not fit
the program's int keeps its 64 bits; so does every address and handle the runtime, a library or an `extern` function gives (`NativeHandle.Address`,
`Window.WindowHandle`, `Process.Id` are declared `int[64]`). Overrides: `-i 16|32|64` on the command line (wins), the project setting `intWidth`, a
target's `intWidth` in `fire.native.json`; `#if int32` sees the width the command line or the target gives (the directive is read
later than the symbols). Natively a value takes 16 bytes on every target (it holds an `int[64]` too); what is statically narrow is
stored narrow: with `#intwidth 32` (or `16`) and `#floatwidth 32` two fields declared `int`, `float` or `bool` share the 16 bytes of one
value (docs/spec/NATIVE_BACKEND.md "Schmale Felder"), and typed arrays (`int a[]`, `float f[]`) store their elements raw.

**A literal is whole** (since 27.12.2026). An int literal that does not fit (a hexadecimal or binary one fits when its bits do, 1.1a: `int c = 0xFF000000` with 32 bits) the program's `int` has the type `int[64]`, wherever it stands: `print(3000000000)`, an
argument (`list.Add(3000000000)`), a `return`, an element, an initialiser, the default value of a parameter, a branch of `c ? a : b` or `a ?? b`, a `case`, an operand
(`i > 3000000000`, `i + 3000000000` computes in 64 bits), a literal with a unit (`3000000km`), a value that goes into an `any`. The numbers of an `enum` are whole too. A minus belongs to
the literal: `-2147483648` fits 32 bits, `2147483648` does not. The rules for wide numbers say the rest:

* Where the plain `int` of the program is declared - a variable, a field, a parameter and its default value, a property, a return type, an element, an operand of a
  compound assignment - it is an error of the compiler (`TC001` to `TC003`): `3000000000 never fits the 'int' of this program (-2147483648 to 2147483647) - declare
  'int[64]', or write '3000000000$int' (cuts it)`. The cut that is meant is written: `3000000000$int` is a constant and costs nothing.
* Where only the running program knows (a value in an `any`, an enum value) the assignment to a plain `int` throws an `OverflowException`; `x$int` cuts, `x!int` checks.
* A number that is converted to the unit of its declaration is converted whole and must fit afterwards: with `#intwidth 16` `1311m` for an `int[8] : cm` is an error of the compiler,
  the same value out of a variable an `OverflowException` (131100 does not fit), and an `int k : m` for an `int[64] : cm` is converted in 64 bits. In a program with 64 bits the same holds for its explicit widths.
* A wrap-around of ordinary arithmetic stays what it is: `i < 100000` is always true for an `int i` of 16 bits.

**Arrays and type arguments of a wider int** (since 27.12.2026). In a program whose `int` is narrower than 64 bits `int[64]` is an element type and a type
argument of its own, as `int[8]` is: an `int[64] a[]`, a `List<int[64]>`, a `Dictionary<string, int[64]>` and a `HashSet<int[64]>` keep every number whole, 8
bytes per element of an array (`undefined` is a mark of its own, a real `-9223372036854775808` stays one), and what is read from them computes in 64 bits. So `List<int[64]> f = new
List<int>()` is `TC001` and an `int[]` where an `int[64][]` is declared `E4088`, in both directions (through `any` the `ArgumentException`: `An array of int cannot be stored
where an array of int[64] is declared.`). An array of ints wider than the program's (`int[64]`, with `#intwidth 16` also `int[32]`) is not read as one of `int`: no
`IEnumerable<int>`, no `x!int[]` - copy it (`copy$int[] a` cuts, `copy!int[] a` checks). A type argument the compiler finds takes the width of the value
(`Id(w + 1)`, `a.Select(x => x + 1).ToList()` of an `int[64] a[]` is a `List<int[64]>`). With 64 bits `int[64]` is `int` and nothing of this applies.
A wide number stays wide when its unit is converted (`int[64] w : cm = metres`); `x!int` of one is an `int` of the program, what is computed from it is cut again.

`#intwidth 16` (the native width of the 8086/286, for `dos16`) cuts the result of every operation to 16 bits the same way
(`32767 + 1` is `-32768`, `256 * 256` is 0; the literal `70000` stays `70000`, an `int[64]`): the VM cuts every int it computes, natively an int
is cut when it is made (`FIRE_INT16`; it is stored in 32 bits, the field that also holds a `char`). A length is an int too, so an array, a buffer and a string have
at most 32767 elements - more with `#arraywidth` (8.2.3). What counts with an
`int` ends at 32767 elements and says so (since 27.12.2026): a `List`, a `Dictionary`, a `HashSet` and a `StringBuilder` (its characters) take that many and throw an
`OutOfMemoryException` for one more. `#if int16` sees the width as for `int32`.

A wide number that reaches a plain `int` where the compiler does not see it - out of an `any`, in the code of a package - is checked when it is stored (a variable, a field, a property,
a parameter, a return value, an element, `List<int>.Add`): an `OverflowException`, never a cut.

**Widths inside a container** (since phase 2 of [TYPING](TYPING.md)): an array of a width (`int[8] a[]`) is an
`IEnumerable<int>` and an `IReadOnlyList<int>` like an `int[]` (and an `IEnumerable<int[8]>`); the width of its elements stays with the array (8.4.2). Deeper inside
nothing widens: an `int[8][][]` is an `IEnumerable<int[8][]>`, no `IEnumerable<int[]>`, a `List<int[8][]>` no `List<int[]>` (5.4.3). A buffer is an `IEnumerable<byte>`, no `IEnumerable<int>` (at run time, through `any`, it passes for one: a `byte` type
argument is an `int` there).

#### 8.2.3 Width of arrays (`#arraywidth`)

```
#intwidth 16
#arraywidth 32      // arrays, buffers and strings may have more than 32767 elements; default: native
```

How many bits the length of an array, a buffer and a string has (since 27.12.2026): the larger one of the program's `int` and the setting. `native` (the default on every
target) is the `int` itself, `32` and `64` matter only where `int` is narrower. An array has at most 32767 elements where a length has 16 bits, 2147483647 where it has 32, and
281474976710655 (2^48 - 1: what memory there is) where it has 64 - in every program without `#intwidth`, on a system with 64 bits; a system with 32 or 16 bits makes none longer than
2147483647. The setting is one of the program: command line (`--array-width native|32|64`) before the project (`arrayWidth`) before the directive before the target (`"arrayWidth"` in
`fire.native.json`); what a library says does not count.

**Too long** is an error of the compiler where the number is known - the size of `new T[n]` and of a declaration `T a[n]` in every dimension (a literal, what is computed from literals, a
`readonly` variable or `static readonly` field with such a value), the number of elements of an array literal, the characters of a string literal, `new Resource("f").Bytes()` and `.Text()` -,
`TC071`; a size above 281474976710655 is one in every program. Else the array, buffer or string is not made and an `OutOfMemoryException` is thrown (`An array of 40000 elements is larger than one
can be (at most 32767; '#arraywidth 32' allows longer ones).`), also for what a native of a package makes.

**Where a length is wider than `int`** (`#arraywidth 32` or `64` with `#intwidth 16`, `64` with `#intwidth 32`):

* `length`, `Length` and `Count` of an array, a buffer and a string are an `int[32]` (`int[64]`): `var n = a.length` is one, `a.length * 2` computes in this width, also through an `any`, and
  `int n = a.length` needs a cast (`TC001`). In the code of a package the same line is checked when it runs (an `OverflowException` above 32767).
* An index and a size take every width, as always. `foreach` reaches every element.
* `for (int i = 0; i < a.length; i++)` compares wide; `i` itself ends at 32767 and `i++` then throws the `OverflowException`. The compiler warns (`TC072`): `int[32] i` reaches the end.
* `Count` of a `List`, a `Dictionary`, a `HashSet` and `StringBuilder.Length` stay `int`, and so does their limit of 32767. An array behind an `IReadOnlyList<T>` says its `Count` as an `int`:
  an `OverflowException` when it has more elements.

With `#intwidth 32` a `List` and a `StringBuilder` end at 2147483647, a `Dictionary` and a `HashSet` at 1073741824 entries (an `OutOfMemoryException`); with 64 bits they go as far as an array.

A plugin (`.fireplugin`, native or for the VM) must have the array width of the program (else the `LibraryException`); a program file says it (docs/spec/BYTECODE.md, feature level 20), and
every VM of its `int` runs it. Libraries are compiled with the program or, linked statically or shared, once per width. A program with 64 bits has none of this: its bytecode and
its C do not know the setting. How it is built: [ARRAY_WIDTH](ARRAY_WIDTH.md) (German).

### 8.3 Pointers & `unsafe`

```
unsafe {
    int[32]* p = &x
    var y = *p
    p = p + 1        // pointer arithmetic
}
```

- `Type*` (one or more `*`) is a pointer type, C#-style directly after
  the (possibly bit-width-qualified) base type.
- `&expression` (address-of) and `*expression` (dereference) are prefix
  operators, **valid only inside an `unsafe { }` block** (checked by the
  resolver) – as in C#.
- For APIs, pointers point to the *underlying values*, not to the
  objects with unit/width metadata – this conversion only happens at the
  actual API call (marshalling), not already at `&x` itself.

A
pointer points to an *existing, managed storage location* – a
scope slot (local/global variable) or an object field – instead of to a
raw memory address. This gives real aliasing (`*p = x` actually changes
the variable `p` points to) without rebuilding a byte
memory model of its own. `&` is thereby only applicable to *addressable*
expressions (variables, object fields) – like lvalues in C#,
not to arbitrary intermediate values. "Pointer arithmetic" (`ptr + n`, `ptr - n`) means
accordingly "n elements further" instead of "n bytes further", and `ptr1 - ptr2` is the number of elements
between two pointers into the same array, buffer or variable. A pointer **to a variable or a field behaves like a pointer to an
array with exactly one element** (as in C): `p + n` is always allowed (also past the end and back: `p + 1 - 1`), but dereferencing it
only works at offset 0 - otherwise (and for an element beyond the bounds of its array or buffer, or of a destroyed one) the
dereference throws a catchable `IndexOutOfBoundsException` (`DestroyedException`); with `#performance` nothing is checked
(natively: reading or writing outside of the memory). Pointers into arrays and buffers (`ref a[i]` arguments) carry their array, so
the bounds are exact in the VM and in the native backend alike; one to a field (`ref o.f`) carries its object and ends with it. **What is written through a pointer is checked** like an assignment to the variable or the field
`&` was taken of, also through `any` (`any p = &i; *p = "x"`: `The variable the pointer leads to is an int, not String.`): converted into its kind and its unit, a number
that does not fit its width is the `OverflowException`, `undefined` for a `defined` one the `ArgumentException`; an array, an object, an enum value or a lambda of another
type too (`any p = &this.ys; *p = "text"` for an `int ys[]`). A write to a field is the assignment `obj.x = v`: its probes run, a private field takes it only from
code that may write it, and the field of a frozen object that is made refuses it. In generic code the type arguments count that hold where the
address is taken (`T v`, `T a[]`, `List<T> l`). Who owns the value does not change: an object made for the write belongs to where it was made (SPEC 6). An `extern` function gets the
address of the value the pointer points to; what it writes there is stored back when it returns.

### 8.4 Arrays

```
int arr[]                // array of unspecified size
int fixedArr[10]          // array of fixed size
int matrix[][]            // multidimensional (array of arrays)
var a = new int[10]       // array allocation
```

A declaration with a size (`int fixedArr[10]`, `int m[3][4]`) makes the array right away - a local or global variable
where it is declared, a field with its object (a static field at program start); the elements are `undefined`. Without
a size (`int arr[]`) the variable or field is `undefined` until an array is assigned.

The array brackets stand **after the identifier**, not after the type
(deliberately different from C#, where `int[] arr` is usual) – this avoids a collision
with the bit width bracket, which stands after the type. Several `[...]` groups
in a row make a multidimensional array (rank = number of groups).

`new Type[sizeExpr]` allocates an array. The element type here is deliberately only
a base name (without a bit width bracket of its own, for the same
collision reason) – a specific element width is instead set via the
declared variable type (`int[16] a = new int[10]`).

The elements start as `undefined`; the memory of an array is allocated with its first use. Index access is `arr[i]`/`arr[i] = value`,
an array literal `[1, 2, 3]` (with as many values as memory holds; one of more than 4096 is made part by part). An index outside `0..Length-1` is a catchable
`IndexOutOfBoundsException`.
Multidimensional arrays are arrays of arrays ("jagged arrays", as in Java and C#), not a
representation of their own.

**Array initializers**: a `var` declaration may carry array brackets AND
an array literal initializer at the same time:

```
var a[] = [1, 2, 3, 4]        // size implicitly from the literal (4)
var b[] : int = [1, 2, 3, 4]  // with a type annotation
var c[4] = [1, 2, 3, 4]       // explicit size, MUST match the literal size
```

If an explicit size is given AND it is itself an integer literal
(the common case), the resolver checks that it matches the number of
literal elements – a mismatch is a compile error instead of
a silently differently sized array. A dynamic size (variable/
expression instead of a literal) is not checked.

For `List` (see the prelude) there is the same idea via a second
constructor overload: `new List([1, 2, 3, 4])` copies the array elements
one by one via `Add()` into a new list.

### 8.4.1 Arrays as a return type

```
class Kennel {
    int[] Numbers() { return [1, 2, 3] }
    Dog[] Dogs() { ... }
    string[][] Grid() { ... }        // several bracket pairs: array of arrays
    byte[] Bytes() { return "AB".ToBytes() }
    int[8][] Small() { ... }         // array of 8-bit integers (bit width + empty brackets)
}
interface IHolder { int[] Items() }
```

A method, an interface entry or a property may return an array: `Type[] Name(...)`, with **empty**
brackets after the type. Only there - wherever an identifier exists, the brackets stay after it
(`int values[]`); `int[] values` as a field, parameter or variable is an error with exactly this hint, and so is
an array return type on `extern` (the native interface knows no script arrays). The array that goes back is
typed and checked like one stored in a variable of that type (8.4.2): `Cat[] Find(any a) { return a }` with an
array of Dog, and `int[] Sizes(any a) { return a }` with a text, are the `ArgumentException` of `Cat c[] = a` and
`int n[] = a` (`TC003` where the type checker knows the value); `undefined` passes. The editor uses the type for
type inference (`k.Dogs()[0].` suggests the members of `Dog`, `k.Numbers().` suggests `Length` and `Count`).

### 8.4.2 Typed arrays

```
int a[] = new int[1000]      // only ints (and undefined)
int[8] samples[256]          // only ints that fit 8 bits, like an int[8] variable
float[32] coeffs[] = [1, 2.5] // floats, rounded to 32 bits; the int 1 becomes 1.0
bool flags[8]
char text[16]
float:cm sizes[] = [1cm, 2m] // the elements are converted into cm
byte raw[64]                 // NOT a typed array: a byte buffer (new byte[64]), see below
word regs[8]                 // NOT a typed array either: a buffer of machine words (new word[8]), see below
```

An array stored in a variable or a field declared with the element type `int`, `int[8|16|32|64]`, `float`,
`float[8|16|32|64]`, `bool` or `char` becomes a **typed array**: the array itself knows its element type, so
every write through any reference to it (`var d = a; d[0] = 300`, `ref a[i]`, `a[i]++`) keeps it:

* an `int` element must fit the width (since December 2026, [TYPING](TYPING.md) 4.2: the type checker wants `n!int[8]` or `n$int[8]` for a
  value it cannot prove; a value of type `any`, and every value stored through an array whose type is not known (`any d = a; d[0] = 300`), is checked
  like `!` before the store: an `OverflowException`), and so is the result of `a[i] += 1` and `a[i]++`; `a[i]$ += 1` and `a[i]$++` cut it (two's complement,
  `byte`: 0..255); a `float` element is rounded to it, an `int` becomes a `float` in a float array;
* an `int[64]` array of a program with `#intwidth 32` or `16` is one of its own width beside `int` (8.2.2); with 64 bits it is an `int` array;
* `undefined` fits every element type (it is what a new array holds);
* any other value is a catchable `ArgumentException` (`An element of an array of int[8] must be an int (or undefined),
  not String.`), a number with another unit a `UnitMismatchException` (without a declared unit the elements have no
  unit) - the type checker reports both as TC001/TC006 already;
* the assignment yields the stored value (`print(a[0] = n$int[8])` prints 44 for an `int[8]` array and `n = 300`).

It becomes typed where it is stored: the declaration's initializer, the automatic allocation (`int a[10]`), a later
assignment to the variable or field. Its elements are converted then; one that does not fit is the exception (also a number that does not fit the width: `any a = [400]` into an
`int[8] b[]` - "Element 0 of the array is 400 - it does not fit 'int[8]' ..."; in a literal, `int[8] b[] = [400]`
or `[n]`, it is the error `TC001` of a single value). An array
that is typed already stays as it is if the types agree; an array of another element type, width or unit is an `ArgumentException` (it is never retyped: `E4088` where the checker sees it).
A parameter types what it receives the same way (`int a[]`: the array given to it becomes typed, in place - one with an element that does not fit
is the exception, undefined passes; anything else but an array is the exception). A copy (`copy`, `flat`, `taking`, `sync`) of a typed array is typed.
Multidimensional declarations (`int m[3][4]`) type the innermost arrays. `any`, lambdas, type parameters with a non-number
type argument and pointers declare no element type - such an array takes any value, as before (the array of `any` is `new any[3]` or a literal `[1, "two"]`). **`new int[3]` (also `new float[n]`, `new bool[n]`, `new char[n]`, `new int[n][m]`) is an array of
that element type wherever it goes, also where no declaration types it** (`any a = new int[3]`, `f(new int[3])`, a returned or stored one): its elements are checked like those of `int a[]` (`a[0] = "x"` is the `ArgumentException` above, a float into an array of int too, a number with a unit
a `UnitMismatchException`), through any reference, in the VM and natively. The *variable* `any` stays free - it may be given another array or value later. **The array keeps its element type for life** (decision of 13.12.2026): a declaration does not
retype an array that has an element type - `int` stays `int` and `int[8]` stays `int[8]` (next paragraph).
A `var` takes the type of its initializer (3.1): `var a = new int[n]` (also `new float[n]`, `new bool[n]`, `new char[n]`, `new int[n][m]`) is typed like `int a[] = new int[n]`, of the program's `int`
(64 bits by default, no unit) - an element of another type is the `ArgumentException` above, a number with a unit a `UnitMismatchException`, and such an array does not go where another width or unit is
declared (`int[8] b[] = a` is `An array of int cannot be stored where an array of int[8] is declared.` - `E4088` where the checker knows both types (`new int[n]`, a `var` of it, a variable, field, parameter
or call that declares an array of numbers), the `ArgumentException` of that text otherwise, VM and native the same; the same for another kind (`float c[] = a`), another unit (`float:m c[] = a`) or a class or text
(`string s[] = a`)). Only a **literal** has no element type of its own and is typed by the declaration that takes it (`int[8] b[] = [300, 2]`, `float:m l[] = [1m, 2m]`); so is the array of `var a = [1, 2]` until a
declaration takes it. An array of a width, a unit or a float is made by the declaration with its size: `int[8] b[n]`, `float:m c[3]` (a local or a global; a field with a size `int[8] f[4]` is made with its object; to
give an `int[8]` array of a size known only later to a field, make it in a local `int[8] tmp[n]` and hand it over with `take`). `new int[n]` is an array of the program's `int` (no width, no unit) and goes where that is declared.

**Arrays of classes (frozen or not), interfaces, strings and enums.** `Dog pets[]`, `IShape shapes[]`, `Pt ps[]`, `string names[]`, `Color cs[]`
(variable, field, parameter, global) type the array the same way: an element takes an object of that class (or of a class derived from it), of a
class that implements the interface, the frozen class, a string, a value of the enum - or `undefined`; any other value is an `ArgumentException`
(`An element of an array of Dog must be of type Dog (or undefined), not Cat.`), through any reference. The elements stay values (no packing). An array
typed with another class does not go into such a declaration (`An array of Dog cannot be stored where an array of Cat is declared.`). Arrays are invariant
([TYPING](TYPING.md) 3.4, since phase 2): an array of a derived class goes neither where one of its base class or of an interface it implements is
declared (`Animal all[] = pets` is `TC001`; through `any` the `ArgumentException` "An array of Dog cannot be stored where an array of Animal is
declared.") nor the other way (an Animal array into `Dog d[]`) - an array keeps the element type it was given, so a wider view would let a `Cat` into
the array of `Dog`. An array literal is made for its target (`IShape shapes[] = [new Sq(2.0)]` is an array of `IShape`). A reader takes an `IEnumerable<Animal>`: an array is an `IEnumerable<T>` of its element type (`out T`), a buffer an
`IEnumerable<byte>`, a string an `IEnumerable<char>` - exactly that element type for numbers (`int[]` is no `IEnumerable<float>`, a buffer no
`IEnumerable<int>`), checked at run time too (an array without an element type element by element). An array is an `IReadOnlyList<T>` of its element
type the same way (a buffer an `IReadOnlyList<byte>`, a string an `IReadOnlyList<char>`; since 21.12.2026): `Count` (the same as `Length`) and `[i]` read
it through the interface, also through `any`. An array **without** an element type seen as an `IReadOnlyList<int>` (`raw!IReadOnlyList<int>`) can change afterwards, so what `[i]`
reads through the interface is checked where it is read (`ArgumentException`: `The element of 'IReadOnlyList<int>' is an int, not String.`). The type `class` takes an array and a buffer (not a string), `is of class` too. `new Dog[n]` starts with
n `undefined` elements and is an array of Dog from the start, also where no declaration types it (`any d = new Dog[2]`: `Cat c[] = d` is that
`ArgumentException`); an array of numbers (`new int[n]`, `new float[n]`, `new bool[n]`, `new char[n]`) is an array of its kind from the start, for life: it goes where an array of exactly that element type is declared (`int a[]`; `defined int a[]`) and nowhere else - not where ints of another width or unit are declared (`int[8] a[]`, `int:cm a[]`), not where floats are, not where a class, a string, bools or chars are (`any d = new int[2]; Cat c[] = d` is `An array of int cannot be stored where an array of Cat is declared.`), and `new float[n]` not where ints are - `E4088` where the type checker knows both (8.4.2 above). `defined` works for them too: `defined string s[] = new string[n]` starts with `""`, `defined Color c[] = new Color[n]`
with the first value of the enum; `defined Dog d[]` has no zero, so it only takes an array whose elements are all given (`[new Dog("a")]`) -
`new Dog[2]` there is an `ArgumentException` (`An element of a defined array of Dog cannot be undefined.`). VM and native backend behave the
same (ArrayElem.Class, natively E_CLASS/TU_CLASS with a table of checks, g_arrClasses). JSON types what it reads for such a field like any other
assignment. Generic code does the same by the type argument: `T items[]`, `new T[n]` and a parameter `T v[]` in `class Bag<T>` are an array of Dog for a `Bag<Dog>`, of
strings for a `Bag<string>`, of the enum for a `Bag<Color>` (so `List<Dog>`, `Dictionary<string, Dog>`, `List<Color>` hold typed arrays; with an
enum as the type argument a `T item` takes only a value of that enum or `undefined`). A class whose name is a type parameter of some other generic class or method
(`class A` next to `class Pair<A, B>`) is typed like any class outside of that class or method: only where the type parameter is in scope does the name mean it.

**Frozen arrays** (`frozen int xs[]`, since 01.01.2027, [FROZEN_ARRAYS](FROZEN_ARRAYS.md)): the elements are given when the array is made - by a literal or by the typed copy `copy!frozen int[] a` of an array or a `List` - and never
change: a store is `TC026`, through `any` the `AccessDeniedException`. They are numbers, strings, chars, bools, enums, frozen objects, lambdas without captures, `undefined` or frozen arrays (`TC027` otherwise, also for `byte` and `word`).
`==` and the hash compare length and elements. A `frozen T[]` is no `T[]` and the other way round (`TC001`; `copy!`); it is an `IReadOnlyList<T>` and covariant. A `class extends T[]` does not apply to it.

**A lambda into a lambda declaration** (since 21.12.2026, DECISIONS Nachtrag (5), [TYPING](TYPING.md) phase 4): wherever a lambda goes into a
`lambda<...>` declaration - a variable, a parameter, a field, a property, a static field, an element of an array or a `List`, an assignment, a `with`, a
`return` - the run time checks the number of its parameters (`CheckLambdaSignature`) and that they take the declared types (`CheckLambdaTypes`: `The
lambda takes 'string' as parameter 1, its declaration passes 'int' - ...`, an `ArgumentException`), except where the type checker proved it fits (a
lambda literal, a value of a fitting lambda type, `undefined`): there nothing is checked. A value from `any` wants a cast, as above: `x!lambda<int, Dog>`
checks the same and has that type (the parameter types; the return type it takes from the declaration it goes to), `x!lambda` takes the whole type
from there, `x!(int lambda<int, Dog>)` names it whole (4.3; without a lambda declaration to go to `x!lambda` and `x!lambda<int>` are `TC055`);
`x is of lambda<int> l` and `x is of (int lambda<int>) l` test it without the exception and bind it. A parameter declared with a type parameter
(`lambda<T>` in `Box<T>`, in `Apply<T>`) is checked against the type argument where the code runs: `new Box<string>(f)` takes no `(int x) => ...`; the
`generic Box` and `Box<any>` pass every value, so only a parameter without a type, `any` or a type parameter goes (as into `lambda<any>`). Since 21.12.2026
(DECISIONS Nachtrag (6)) a lambda is also checked where it is passed to a parameter typed by a type parameter bound to a lambda type
(`List<undefined lambda<string>>.Add(raw)`, `T item` of a `Holder<int lambda<int>>`) and to a `lambda<T>` parameter of a generic method whose type
argument the type checker found from the other arguments (`Apply(f, s)` with `any s`: `T` is `any`, the lambda must take every value) - at the call,
against the type the parameter has there; the arguments of `: base(...)` and of `base.M(...)` are checked as those of every other call (in the type
checker too: `TC002` for `any`, a known type that does not fit is the error; the result of `base.M(...)` has the method's return type). A call through a receiver of type `any` (`anyObj.Apply(f, 1)`) knows no type argument: there the method's `lambda<T>` is not checked.
Where the type checker proved the value fits, none of these checks is made.

**Arrays of lambdas.** `any lambda<int, int> fs[]` (and `int lambda<int> fs[]`) types the array, too: an element is a lambda with that many parameters or
`undefined` - what a single `lambda<...>` declaration checks (the types of a signature are hints for the type checker). Anything else is an
`ArgumentException` (`An element of an array of lambda with 2 parameter(s) must be a lambda with 2 parameter(s) (or undefined), not a lambda with 1
parameter(s).`; since 21.12.2026 an element assigned from `any` also has the types of its parameters checked, as a lambda declaration does). `defined lambda<int> fs[]` only takes an array whose elements are all given. An array of trees
(`lambda expression<T> es[]`) is an array of `LambdaExpression`; an array of selectors (`lambda member<T> xs[]`) stays untyped.

**Defined arrays.** `defined` in front of the element type (`defined int a[]`, `defined float[32] v[]`, `defined bool f[8]`) makes the elements
never `undefined`: the array keeps that as part of its type (ArrayElem.DefinedFlag in TypeArray and FieldInfo.RequiredArray, natively TU_DEFINED).
A new one starts at the zero of the type (0, 0.0, false, '\0', in the unit of the elements); storing `undefined` into an element is an
`ArgumentException` (`An element of a defined array of int cannot be undefined.`), through any reference. JSON reads `null` there as 0. An element
read is `defined` for the type checker; natively it is one load into a C number. An element read from a plain `int a[]` may be undefined: it is
`TC022` where a defined value is needed (8.10b) - `defined int a[]`, `a[i] ?? 0` or a local variable that was checked (`var n = a[i]; if (n != undefined) ...`).

**A defined array and a plain declaration** (since 23.12.2026, [DEFINED_LITERALS](DEFINED_LITERALS.md) section 7; before, an array that went into a
`defined` declaration became defined in place, for everybody who held it). An array never becomes another one for somebody who holds it:

- A defined array given to a plain declaration (`int y[] = e`, a field, a static field, a return type) is **copied**; the copy is the plain array
  and belongs to where it is stored. Nothing is reported, the copy changes nothing for anybody.
- A plain array given to a `defined` declaration is refused: `TC057` where the type checker sees a named array, otherwise an `ArgumentException`
  (`An array of int cannot be stored where a defined array of int is declared: it would change for everyone who holds it - 'copy x' makes a copy
  that becomes the defined array.`). `defined int d[] = copy b` is the way: `b` stays as it is.
- An array that is nobody else's changes in place, without a copy: a literal, `new int[n]`, what a call gives (a statement temporary), a fresh
  argument, an array of the returning call itself.
- **Parameters**: a defined array is copied into an `int[]` parameter like into a variable. The copy is left out where the method is proven only to
  read the array (element reads, `Length`/`Count`/`length`, `foreach` - no store, no passing on); where the method writes into the parameter the call warns
  (`TC059`): the method changes its copy, not the caller's array. A method that is meant to change the caller's array declares `defined int p[]`.
- **What a method or a property gives**: `defined int[] Made()` (also `defined Dog[]`, `defined float[32][]`) - the brackets
  follow the type, there is no name to put them after (as in a type argument, `List<defined int[]>`, 5.8). The elements of the result are `defined` for the type checker.

Byte and word buffers have no `defined`; arrays of rank 2 and more keep the rule of before (an inner array that goes into a `defined` declaration
becomes defined in place).

**Array literals and `var`** ([DEFINED_LITERALS](DEFINED_LITERALS.md)). The literal of a `var` is typed by its values where it is made, and it is
a **defined** array when every element is certainly a defined value, for every element type (`var a = [1, 2]`: a `defined int[]`; `var d = [new
Dog()]`: a `defined Dog[]`; `var u = [1, undefined]`: an `int[]`). A `var` is typed once, at its statement: when `undefined`, or a value that is
not certainly defined, is stored through the variable anywhere in its scope (`a[i] = x`, `a = other`, `&a`, a `ref` argument), the array is a plain
one from the statement on - nothing changes in the order of the source. The same holds for a single value: `var x = 5` is "may be undefined" from
its statement on when `x = undefined` (or a value that is not certainly defined) is assigned anywhere in the scope, and `TC022` is reported at every
use that needs a defined value, also at those before the assignment. A literal with a typed target is the array its target declares (`int b[] = [1,
2]` stays a plain array); a literal that goes anywhere else without a typed target (`any x = [1, 2]`, an argument of `any`) is the array without an
element type it was. A literal whose values are known not to fit its typed target is an error (`int a[] = ['a']`, `int bad[] = [1, "z"]`, `Dog d[] = [new Dog(), "rex"]`:
`TC001`, as for `string s[] = [true]`).

**`byte` declarations hold byte buffers** (8.10), not typed arrays: `byte x[16]` (variable, field, static field, global) is
`new byte[16]` (16 zeros), and an array stored in a `byte` declaration - the initializer (`byte x[] = [1, 2, 3]`), a later
assignment to the variable or field (`x = [4, 5]`, `obj.data = list.ToArray()`) - is replaced by a **new buffer with its
elements** (a copy: the array itself stays an array; `any p = [1]; byte x[] = p!byte[]` makes `x` a buffer and leaves `p` alone).
Only an array without an element type (a literal) is converted so, and each element must fit (since December 2026, [TYPING](TYPING.md) 4.1, phase 3):
an `int` from 0 to 255 is stored, `undefined` becomes 0, another int is an `ArgumentException` that names the cutting copy (`An element of a byte
buffer must be an int from 0 to 255, not 300 (element 2) - 'copy$byte[] x' cuts the elements.`), any other value too (`An element of a byte buffer
must be an int, not String.`). An array made with an element type (`new int[n]`, `list.ToArray()` of a `List<int>`) is no buffer: the type
checker refuses it (`TC001`, "nothing is converted inside a container: write 'copy!byte[] x' ... or 'copy$byte[] x'"), and through `any` it is the
`ArgumentException` (`An array of int cannot be stored where a byte buffer is declared - no conversion inside a container: 'copy!byte[] x' converts
it (checked).`). A literal the checker sees is typed by the buffer when each element is proven to fit (`byte x[] = [1, 2, 255]`; `[1, 300]` is
`TC001`). A buffer stored there stays as it is.
Multidimensional `byte` declarations (`byte m[3][4]`, `byte m[][] = [[1], [2, 3]]`) make the innermost arrays buffers (an
array of buffers). The buffer belongs to the owner of the array it replaces (the scope of a literal, the object of a field,
the outer array for an inner one). A parameter is a declaration like a variable: `byte data[]` converts an array given to it into a new buffer (what the method writes
does not reach the array - TC032 warns for an array of a variable or a field), a buffer and `undefined` pass, any other value is an
`ArgumentException` (`A byte buffer is declared here, not String.`; the same for every `byte`/`word` declaration). What a buffer can do differently from an array:
`length`/`Length`, `Count`, `[i]`, `foreach`, `copy`/`flat` (byte by byte), `is generic IEnumerable`/`is of IReadOnlyList<byte>` and passing it to natives work the
same; an element is always an `int` 0..255 - it cannot be `undefined` (a new buffer holds zeros), writing a non-int
(`x[0] = "a"`, `x[0] = undefined`) is an `ArgumentException`; an int the type checker does not prove to fit is `TC001` (`x[0] = n!byte` checks,
`n$byte` cuts), one of type `any` and one stored through a buffer whose type is not known are checked like `!` (an `OverflowException`), and so is a compound assignment
(`x[0] += 10`, `x[0]++`); `x[0]$ += 10` cuts. `print(x)` shows `<buffer 3 bytes>`
(an array: `<array>`), JSON writes a buffer as base64 (`{"$buffer":"..."}`, a field declared `byte data[]`: the base64
string), and the buffer has the methods of 8.10 (`ToString()`, `littleEndian`, ...). `ref x[i]` gives a pointer to a byte.
The VM and the native backend behave the same (`bufFromArray`, fire_rt.h).

**`word` declarations hold buffers of machine words** (8.10a), the same way: `word w[8]` (variable, field, static field,
global, the innermost arrays of `word m[2][3]`) is `new word[8]` (eight zero words), and an array stored in a `word`
declaration becomes a new buffer of words with its elements (an array without an element type, as for bytes) - an `int` that fits a word
(not negative), a `word` as it is, `undefined` 0, anything else an `ArgumentException` (`An element of a word
buffer must be an int or a word, not String.`; a negative int names `copy$word[] x`, which cuts: `-1` the largest word). An element read is a `word`; a write takes a `word`, an int literal that fits,
or a cast (`n!word`, `n$word`), and yields the stored word; `length` counts words; `foreach`, `copy`/`flat`, `++` work as for bytes; `print` shows `<buffer 8
words>`. A word buffer is no bytes: the natives that read or fill bytes refuse it (`... expects bytes (a byte buffer or an
array of ints from 0 to 255), not a word buffer.`), `ref w[i]` is an `ArgumentException`, and JSON writes it as an array of
numbers (unsigned; a field declared `word data[]` reads one back into a word buffer). The words lie in memory in the byte
order of the machine, each `Word.Bits / 8` bytes wide - **the size of a word buffer in bytes depends on the target** (2, 4 or
8 bytes per word): what is written to a file or the network from its memory is platform dependent, as in C.

**Bytes as arguments of natives.** A native of a package that **reads** bytes (writing a file or a stream, sending over
the public network or a bus, hashing, compressing, a queued `Spi.Sim.Reply`, ...) accepts everything that is bytes: a byte
buffer, and an array of ints from 0 to 255 (copied for the call). A native that **fills** a buffer the caller passes
(`stream.Read(buffer, ...)`, receiving, `TransferInto`) needs a real buffer: an array is an `ArgumentException` (`IO.Stream.Read
expects a byte buffer (new byte[n]), not an array.`). Any other value (a string, an object, a number, `undefined`) and an
element that is no int from 0 to 255 is an `ArgumentException` (`IO.Stream.Write: element 1 of the array is 256 - a byte is
an int from 0 to 255.`) - the same text in the VM and natively (docs/packages/natives.md, `bytesArg`/`bufferArg`).

The native backend stores a typed array **packed**: one C number per element (`int8_t` ... `int64_t`, `float`,
`double`, a byte for `bool`, two bytes for `char`) instead of a 16-byte value - an `int[8] a[100000]` needs 100 KB
instead of 1.6 MB. `undefined` is kept as a rarely used value of the type (`INT8_MIN` ..., a NaN with a fixed payload,
`0xFFFF` for `char`): only when that value is stored as a real number is a bit set in a mask of
the array, which is allocated then - so a read looks at the mask only when it finds that value. When a native function
of a package asks for the elements as values, the array is unpacked once (its type stays).

### 8.5 `IEnumerable`/`IEnumerator` & `interface`

**Implemented.** Since `IEnumerable`/`IEnumerator` must be implementable by several otherwise
independent classes (e.g. `List` should be
able to be enumerable, while other classes have entirely different base classes),
the existing single inheritance is not sufficient. For this
there is the lean **`interface` construct** in addition to `class`:

```
interface IEnumerator {
    bool MoveNext()
    class GetCurrent()
}

interface IEnumerable {
    generic IEnumerator GetEnumerator()
}

class List : IEnumerable<any> {
    // ...
    generic IEnumerator GetEnumerator() { ... }
}
```

- **`foreach` over an array, a buffer and a `List` counts an index** (since 25.12.2026): there is no enumerator and no call per element. The number of elements is
  read once, at the start (`Count` at that moment); the array is read for every element, through the field of the list - a list that grows in the loop replaces its
  array and the loop goes on with the new one, over the elements it had at the start. Places the loop reaches after a `RemoveAt` or a `Clear` are what the array holds
  there (`undefined`), an index behind a new, shorter array is the `IndexOutOfBoundsException`; a collection destroyed in the loop is the `DestroyedException`
  at the next element. A class derived from `List` that overrides `operator[]` or `GetEnumerator` (`class Doubled : List<int> { public override int operator[](int i) { ... } }`)
  is enumerated by its `GetEnumerator` - that of `List` reads a derived class through `operator[]`, so `foreach` calls the override as `d[i]` does; any other derived
  class is read like a `List`. Over a `List<T>` with a `T` that is not
  `any` each element is checked like `T x = element` (5.8, "Type arguments in declarations"): what an override of `operator[]` or a raw list put there
  that is no `T` is the exception of that declaration.
- **`[RawList "count"]`** (since 25.12.2026) gives a class of your own the same loop: the attribute stands before the array field that holds the elements, `"count"`
  names the field with their number; `[RawList]` without a name: all elements of the array.

  ```fire
  class Stack<T> : IEnumerable<T> {
      [RawList "count"] private T items[]        // the first `count` elements
      private defined int count = 0
      construct() { this.items = new T[16] }
      public undefined Push(T v) { this.items[this.count] = v; this.count++ }
      public IEnumerator<T> GetEnumerator() { return new StackEnumerator<T>(this.items, this.count) }
  }
  class StackEnumerator<T> : IEnumerator<T> {
      any items
      defined int count
      defined int at = -1
      construct(any items, defined int count) { this.items = items; this.count = count }
      public bool MoveNext() { this.at++; return this.at < this.count }
      public T GetCurrent() { return this.items[this.at]!T }
  }
  ```

  The attribute is a **promise** of the class: `GetEnumerator` gives the same elements in the same order. It stays necessary - `any`, linq and interfaces use it.
  - `foreach` takes the index where the static type of the collection is the class or one derived from it, and the object says at run time that it fits: a derived
    class with a `GetEnumerator` or an `operator[]` of its own is enumerated by its `GetEnumerator`, and so is an object without a living array. An actor, and an object of the
    main program that a thread reaches outside a section, take the call of `GetEnumerator` too: it runs where every method of theirs runs. Behind `any` and an interface nothing changes.
  - The field is an array of the object with one dimension (not `static`, no array of arrays: `E3201`), nothing else carries the attribute (`E3200`), and it carries it once (`E3199`).
    The argument is one text (`E3202`).
  - A class has at most one (`TC064`). Its elements have the type of the `IEnumerable<T>` the class implements, with width and unit (`TC065`, also without an
    `IEnumerable<T>`); a `defined int data[]` gives the elements of an `IEnumerable<int>`.
  - The name is a field `defined int` (no unit, no width, not `static`) of the same class (`TC066`).
  - The linkage changes nothing: a class of a library, of the program or of a plugin is read by the index in each of them.
- **`[RawAdd]`** (since 25.12.2026) stands before the method that appends an element, in a class with `[RawList "count"]`: `[RawAdd] public undefined Add(T value)`. `List.Add` has it.
  At a call the runtime puts the value behind the last element itself and counts `count` up when
  1. the value can have no owner: a number, a `bool`, a string or `undefined`,
  2. it fits the array as it is (type and unit; `3cm` into a list of `int:cm`, not `2m`), and
  3. there is room behind `count`.

  In every other case the body runs: a full array, objects, arrays, lambdas, a value of a wrong type or one that has to be converted. Ownership, `Owns.Values`, exceptions and stack traces are those of
  the body. The result of the call is `undefined` both ways.
  - The attribute is a **promise**: for such values the body does nothing else. The compiler checks the place, the parameter and the `[RawList "count"]`, not the body. When the body
    runs although the runtime could have stored the value is not specified.
  - It stands before a method of the object (`E3203`, `E3204`), takes nothing behind its name (`E3205`), and the method has one parameter (`E3206`) that is no `ref` (`E3207`).
  - The class itself has a `[RawList "count"]` with the name of the count (`TC067`); the parameter has the type of the elements of that array, with width, unit and `defined`, and the method returns
    `undefined` (`TC068`).
  - It is not inherited: a derived class that overrides the method runs its own, also behind `any`, an interface and a method reference. It counts for the specializations of the method
    (`Add<int>`, 5.8.1).
  - An actor, and an object of the main program in a thread, run the body where every method of theirs runs. A destroyed object is the `DestroyedException` of every call.
  - The debugger does not step into an `Add` the runtime did, and a breakpoint in its body is not reached by it.
- A class still has at most **one** base class (`class Foo : Bar`),
  but can additionally implement **several** interfaces
  (`class Foo : Bar, IEnumerable, IComparable`) – the inheritance model remains
  single, only interfaces can be implemented multiple times.
- An `interface` only declares method and property signatures (no fields, no
  constructor, no code), similar to `extern`, just for class-internal contracts instead of
  native functions.
- **Properties in interfaces:** `int Limit { get; set; }`, `string Host { get; }` (or `{ set; }`), with a unit like in a class (`float Delay : ms { get; }`) - the
  accessors without bodies, the type is required (`E3162`; a body is `E3161`). A class implements it with a **property** of that name (an auto-property or one
  with its own `get`/`set`, also inherited from the base class) that has at least the accessors of the interface: a read-only member may be implemented by a
  read-write property. A field of the same name does not count (`E4065`), nor do methods `get_Limit()`/`set_Limit(v)`; a missing property or accessor is
  `E4064`, a non-public one `E4063`, a type that does not fit `E4066`: value types and units must be the same (`string` for `int`, `int : s` for
  `int : ms`); for classes, interfaces, enums, arrays, type arguments, lambdas (the number of parameters) and `defined` the accessors decide - what
  the getter gives must fit the interface's type (`Dog A { get; }` for `Animal A { get; }`, `defined int` for `int`, `IEnumerable<Dog>` for `IEnumerable<Animal>` - the type arguments by their
  declared variance, invariant without one: `List<Dog>` is no `List<Animal>`),
  what the interface lets a caller set must fit the property's type (`Animal A { set; }` for `Dog A { set; }`), so `get; set;` means the same type.
  `any` in the interface and an untyped property are not compared. What the written names do not say - the `T` of `IBox<int>`, the signature of a
  lambda, `byte[]` and `int[]`, the type arguments through another interface - is the error `TC041`. Through a value of the interface type the property has the declared type and unit (`l.Limit = "x"` is `TC001`), and writing a property the
  interface declares without `set` is `TC016` (also in lax mode - even if the class of the object has a setter). At run time nothing is special: `x.Limit`
  calls `get_Limit` of the object's class, as for any property (VM and native alike).
- **Declared variance** (since December 2026, [TYPING](TYPING.md) 3.2): a type parameter of an interface may be declared `out T` (it only gives values of
  `T` out: a return value, a read-only property `{ get; }`, the parameter of a lambda parameter, a type argument of an `out` parameter of another interface,
  a base interface) or `in T` (it only takes them in: a parameter, a write-only property `{ set; }`). A `T` that stands where its variance does not let it -
  `interface I<out T> { undefined Put(T v) }`, an `out T` in a `get; set;` property or in an array `T[]` (read and written) - is `TC052` (an error in lax mode
  too). Only an interface declares a variance (`class Box<out T>` is `E3183`). The variances are kept in the program (flag 32 of the program file,
  [BYTECODE](BYTECODE.md)), where the run time compares by them (below). The standard library declares `IEnumerable<out T>`, `IEnumerator<out T>` and `IReadOnlyList<out T> : IEnumerable<T>`
  (`int Count { get; }`, `T operator[](int index)` and `foreach`), which `List<T>` implements, and arrays, buffers and strings are one of their element type
  (since 21.12.2026, 8.4.2): a method that only reads a list or an array takes an `IReadOnlyList<T>`.
  **The relation** (since phase 2 of TYPING): a type argument of an `out T` goes up (`IEnumerable<Circle>` into `IEnumerable<Shape>`), of an `in T`
  down (`ISink<Shape>` into `ISink<Circle>`), of a parameter without variance - and of every class - nowhere (`IStore<Circle>` is no `IStore<Shape>`);
  for value kinds an `out`/`in` argument still needs the same type (`IEnumerable<int>` is no `IEnumerable<float>`). An interface that extends one maps
  its type arguments to it (`interface ISource<out T> : IEnumerable<T>`: an `ISource<Circle>` is an `IEnumerable<Shape>`), a class through the
  interfaces it implements and its base classes. The run time follows the same rule where a value's type is not known (a parameter, a field, a cast,
  `is of`), in the VM and natively.
- **The indexer in an interface:** `T operator[](int index)` (read) and `undefined operator[](int index, T value)` (write) without a body - the class has an
  `operator[]` with that many parameters; through a value of the interface type `x[i]` has the declared type. Other operators are no member of an interface (`E3186`).
- **Interface inheritance:** `interface IConnection : IO.IStream, IOther { ... }` - an interface extends one or more interfaces (only interfaces: a class there
  is `E4067`; a cycle `IA : IB`, `IB : IA` is `E4068`; reaching the same interface on two ways - a diamond - is fine). A class that implements `IConnection`
  must implement every member of it and of the interfaces it extends (`E4010`/`E4064`), and **is of** each of them: `x is of IO.IStream`, the cast
  `x!IO.IStream`, a `catch (IO.IStream e)`, overload resolution and `where T is of IO.IStream` all see them. A value of type `IConnection` goes to an
  `IO.IStream` variable or parameter without a cast, and its members include the inherited ones. (The compiler puts the whole closure into the interface list
  of the class; reflection's `Type.Interfaces` stays the list the class names.)
- `catch (IName e)` with an interface catches an exception whose class implements it.
- **The signature of an implementation:** a class that implements an interface (names it itself, or one that extends it) has, for every method of
  it, a method of the name and number of parameters - its own or inherited - whose parameters take what the interface's take, per parameter: the same
  type, compared as for an override (5.4.3) by fully qualified name for a class, an interface or an enum, by its kind for a number (`int`, `float`,
  `word`; the unit is not compared), with the interface's type arguments put in (`Put(int value)` for `undefined Put(T value)` of `IBox<int>`);
  for an array, a lambda and type arguments what the interface's type can be assigned to (since 24 December 2026: a `List<string>` is no `List<int>`, a
  `lambda<string>` no `lambda<int>`, an `any[]` or a `byte[]` no `int[]`; an `IEnumerable<int>` takes a `List<int>`); a `ref` parameter has the same type in
  both, a `lambda expression<...>` stands for one; or a parameter of `any`, without a type or of a type parameter in the class, which takes everything. An
  interface's `any` (or a parameter without a type) wants one of those in the class: `Handle(int)` and `Handle(string)` together implement no
  `Handle(any x)` (a float through the interface would find no method at run time), and no class type counts either. The
  result of the method fits the interface's (a class derived from it, with type arguments that fit; anything for an interface's
  `undefined` or `any`; since 26 December 2026 the other way round is an error: `any H()` does not implement `int H()`, nor `override any F()` an `int F()` -
only a method **without** a written return type is not compared) and has its unit: `float:cm W()` does not implement `float:m W()` (declare `float:m`; a `return`
of centimetres converts by itself), and an `int` of another width is another type. Nothing converts a result on its way through the interface: what a declaration would convert does not fit here - an `int` or a
  `bool` is no `string` result, a `char` no `int`, an `int` no `float` (write `float` and return the `int`: a `return` converts it). Without
  such a method the class is the compile error `TC041` (in lax mode too). Where the interface's result is never undefined
  (`defined int`, a `T`), the method's may not be one that can be (`int`, `undefined T`): `TC041` as well, and the same for an override of a method of the
  base class (since 24 December 2026; for a written `defined int` an error in lax mode too since 26 December 2026). An override and a
  method that replaces one of `class extends IFoo<T>` follow the same rule for the result (5.1, 5.5.2). A parameter may also be **more general** than the
  interface's (contravariance): a class or an interface the interface's class derives from or implements - directly or through a chain of bases
  (`Take(Circle)` of the interface, `Take(Shape)` in the class, `Circle : Round`, `Round : Shape`); a class that only shares a base with it
  (`Take(Rock)`, `Rock : Shape`) or a more specific one does not implement it. The result goes the other way (a class derived from the
  interface's result type, covariance). More methods of the name with more specific types may
  stand next to it. (Properties: `E4066`, above.)
- **Which overload a call through an interface runs (current behaviour):** `h.Handle(x)` with `IHandler h` is a call of the name on the object, and
  among the overloads of its class the values choose at run time, as for a call on the class (5.4.3) - with `Handle(any x)` and `Handle(int x)`,
  `h.Handle(1)` runs `Handle(int x)` and `h.Handle(2.5)` `Handle(any x)`, in the VM and in native code alike.
- The methods of an interface are **public**: the method that implements one (found by name and number of parameters, the nearest in the base-class chain) must be
  written public - `private`/`protected` and no modifier (a member without one is private, 5.1.1) is the compile error `E4063`, also in a derived class of an implementing class (it would hide the public one). A public method
  inherited from the base class counts; other methods of the name (another number of parameters) may be private. A call through a value of an interface type is
  therefore always allowed: neither the compiler nor the run time checks it.
- An `interface` may be **generic** (`interface ICommand<T> { Execute(T context) }`) and stand next to a non-generic one of the same name (as with classes,
  see 5.8); a class names it with type arguments (`class Command<T> : ICommand<T>`). As everywhere, only the name and the NUMBER of type arguments count.
  Likewise a **base class** may carry type arguments: `class Home : Command<IDevice>` inherits from the generic class `Command<T>`. An interface is also allowed as the **type of a
  parameter** (`Use(IShape s)`).
- **`Command`, `Command<T>`, `ICommand`, `ICommand<T>`** (part of the prelude): a command as an object. `Command` has the lambda field `Command` and `Execute()`, which
  calls it; `Command<T>` has a `any lambda<T> Command` and `Execute(T context)`. You assign the lambda (`c.Command = d => { ... }`), pass it to the constructor
  (`new Command<IDevice>(d => ...)`) or derive and override `Execute` (`class Home : Command<IDevice> { Execute(IDevice context) { ... } }`). Without a lambda `Execute` does nothing
  (returns `undefined`), otherwise it returns its result. `Device.DoCommand`/`DoCommands` (8.16) execute such commands with the device as the context.
  (A class of your own named `Command` collides with the prelude class.)
- **Arrays, byte buffers and strings are `IEnumerable`:** (an `IEnumerable<T>` of the element type, `byte`, `char`) `arr.GetEnumerator()` returns an enumerator (`ListEnumerator`), `arr is of IEnumerable` is true, and everything that processes an `IEnumerable` (`foreach`, `Linq.From`, your own methods) accepts them.
- `foreach (x in collection)` (SPEC 5) over anything but an array and a class with `[RawList]` runs via `GetEnumerator()`/
  `MoveNext()`/`GetCurrent()` – purely by NAME dispatch, so it also works
  on any other class with the same three methods, not only on
  `IEnumerable` instances in the formal sense. An **array** (`[1, 2, 3]`,
  `new string[3]`) and a **byte buffer** can also be iterated directly
  (`foreach (x in arr)`).
- `IEnumerable`/`IEnumerator`/`List`/`ListEnumerator` as well as
  `IndexOutOfBoundsException` are part of the **prelude**
  (`native/tables/prelude.fire`), which is written in fire and precedes every program. `List` internally uses a fixed-size array
  that is doubled when needed (a classic dynamic array); an
  invalid index throws `IndexOutOfBoundsException`.

### 8.6 `readonly` (constants)

```
readonly var PI = 3.14159
readonly int MAX_SIZE = 100

class Circle {
    readonly float radius

    construct(float radius) {
        this.radius = radius
    }
}
```

`readonly` is an optional prefix before any variable or field
declaration. A `readonly` variable (local or global) MUST have an
initializer (or an array size, `readonly int arr[10]`) and can
never be assigned again afterwards – every later `=` assignment is a
compile error, also in a `fire` block. Neither goes to a `ref` parameter (5.4.2). A `readonly` field can only be assigned inside a constructor
**of its class or of a class derived from it** (since 1.1.2027: a derived constructor may set what it
inherits, also what the base constructor has set already; C# allows only the declaring class), as
`this.field = ...` or by its bare name - not in other methods, not in a lambda, not for
another object (`other.field = ...`) and not from outside. So a field is open while its object is
constructed and immutable afterwards.

The check is static (`E4052`): it needs the class of the object. Where that is not known (`any`), the write is an error only when every
instance member of that name in the program is a `readonly` field; else nothing detects it, also not at run time.

### 8.7 `enum`

An enum is a type of its own: its values print their names, and `c!int` and `n!Color` convert. See
[Enums](../language/10-enums-and-namespaces.md#enums); overloads with enums: 5.4.3.

### 8.8 Properties

```
class Circle {
    public float radius

    construct(float radius) {
        this.radius = radius
    }

    public float Diameter {
        get { return this.radius * 2 }
        set { this.radius = value / 2 }
    }

    float Area {
        get { return this.radius * this.radius * 3 }   // no 'set' -> read-only
    }
}

var c = new Circle(5.0)
print(c.Diameter)      // 10 - calls the getter
c.Diameter = 20.0       // calls the setter, 'value' is implicitly 20.0
print(c.radius)         // 10
```

C#-style properties: `Type Name { get { ... } set { ... } }`, at least
one of `get`/`set` must be present (a read-only property leaves out
`set`, a write-only property leaves out `get`). In the setter body
`value` implicitly stands for the assigned value, as in C#. `get`, `set`
and `value` are deliberately NOT reserved keywords - purely
context-dependent identifiers, with a special meaning only inside a property body (or the
setter body for `value`); elsewhere in the program
they can still be used as normal names (variables, methods, ...).

#### Auto-properties

```
class Person {
    string Name { get; set; }
    int Age { get; }

    construct(string name, int age) {
        this.Name = name
        this._AutoAge = age   // backing field directly, since 'Age' has no setter
    }
}
```

An auto-property can have an initial value like a field: `int Count { get; set; } = 5` (it initializes the backing field; a property
with explicit accessors only has none).

`get;`/`set;` (without a body of their own, with `;` instead of `{ ... }`) are a
short form that automatically creates a **backing field** together with a trivial getter/
setter - pure parser sugar, desugared completely to exactly the form
one would also write by hand. The backing field is called
`_AutoName` (`_Auto` + property name) and is a **perfectly normal field**
of the class, without a special status - code inside the class (including the
constructor) can access it directly at any time (`this._AutoName`),
for example to initialize a get-only auto-property anyway, since
it has no setter via the property itself. Explicit and
automatic accessors may be mixed (`get { ... } set;`). Since the
backing field comes about by a naming convention, not by a guaranteed
unique mechanism: a field you declare yourself with the same name
(`_AutoName`) would collide - this is not specially checked, just
avoid it (the `Auto` infix makes an accidental collision with a
"normal" `_name` field considerably less likely than a plain
underscore prefix).

**Resolution is purely name-based** (like `[]` operator overloading via
`GetIndex`/`SetIndex`, SPEC 8.4): a property `Name` internally creates two
ordinary methods `get_Name`/`set_Name`. `obj.Name` (reading) or
`obj.Name = x` (writing) first try a REAL field named `Name` -
only if none exists, `get_Name()`/`set_Name(x)` is called. A
property therefore practically always needs a field with a DIFFERENT name as
backing store (`radius`, not `Diameter`) - a field and a property with
the same name would otherwise be ambiguous (the field wins).

**Error cases**: assigning to a read-only property (`get` without `set`)
is a clear run-time error (no silent field creation - that
would otherwise permanently shadow the property with a field of the same name).
Reading a write-only property is likewise a clear
error.

### 8.9 Format strings (`$"..."`)

```
var name = "World"
var x = 255
print($"Hello, {name}!")                    // Hello, World!
print($"Hex: {x:X}, Binary: {x:B}")         // Hex: FF, Binary: 11111111
print($"Padded: {x:D5}")                    // Padded: 00255
print($"Pi ≈ {3.14159:F2}")                 // Pi ≈ 3.14
print($"Escaped braces: {{like these}}")    // Escaped braces: {like these}
```

A `$"..."` string works like a normal string literal, but may contain
`{expression}` or `{expression:Format}` - replaced at run time by the
(possibly formatted) value of the expression. `{{`/`}}` produce a
literal `{`/`}`. Inside `{...}` ANY expression is allowed (also
method calls, object fields, further string literals, ...), not only
simple variable names.

A `{...}` section is lexed and parsed anew on its own (not part
of the outer grammar) - as a result this feature needs no expression parser
of its own running in parallel. A restriction follows from this: a `:`
INSIDE the expression itself (e.g. the unit coercion `x : km`) is
ONLY recognized if it is inside parentheses of its own - a
`:` at the top level always separates expression and format specifier.
If the expression itself needs an unparenthesized `:`, it must be put in
parentheses: `{(x : km)}` instead of `{x : km}`.

**Format specifiers** (after a `:`, optional):

| Specifier | Meaning | Type | Example |
|---|---|---|---|
| `X`/`x` | Hexadecimal (upper/lower case) | `int` | `{255:X}` → `FF` |
| `B` | Binary | `int` | `{5:B}` → `101` |
| `D` | Decimal, padded with `0` | `int` | `{5:D3}` → `005` |
| `F` | Fixed point | `int`/`float` | `{3.14159:F2}` → `3.14` |
| `E` | Scientific notation | `int`/`float` | `{1234.5:E2}` → `1.23E+003` |

A number directly behind the letter is the width or the number of decimals: `X4`, `F2`, `D5`. The output is that of .NET's
number formats. A
format specifier on a value of the wrong type (e.g. `X` on a
`float`) is the catchable `ArgumentException` "Format specifier 'D3' expects Int/Word, not Float."; a specifier that is not one - an unknown letter
(`{x:Q9}`), anything but digits after the letter (`{x:X4Z}`, `{f:F2x}`), a width or a number of decimals above 99 - is the `ArgumentException` that
names the part that is wrong: "Invalid format specifier 'X4Z': 'Z' is not a width or a number of decimals (only digits may follow the letter) (known:
...)." (VM and native the same, `formatValue` of the runtime).

**Implementation**: `$"..."` becomes a chain of `+` concatenations; a format specifier
converts its value before (the opcode `FormatValue`).

### 8.10 Byte buffers (`new byte[n]`) & string/char conversion

```
var buf = new byte[4]      // a byte buffer
buf[0] = 0x48
buf[1] = 0x69
print(buf.ToString())      // "Hi" (ASCII decoding)

var bytes = "Hi".ToBytes()             // string -> buffer (ASCII, 1 byte/character)
var wide = "Hi".ToUnicode(2)           // string -> buffer (fixed 2 bytes/character)
print(wide.ToUnicode())                // "Hi" (decoded with the same width)
```

A `byte` buffer is a run-time type of its own: one byte per element, for binary data
(serial, network, files).

`byte` as a **scalar type** (e.g. `byte b = 5`), on the other hand, is no kind of
its own, but another way to write an unsigned `int[8]` (`0`...`255`; an
explicit bit width directly after `byte` is therefore an error, it would be
redundant) - a single element of a buffer (`buf[i]`) is thus
simply a perfectly normal `int` value with this width, no
special representation. Unlike `int[8]`, a `byte` is raw data **without a unit**
(8.2): a unit at it is `TC017`, a stored value loses its unit (`x!byte` too).

**`new byte[n]`** creates the buffer (deliberately only one-dimensional - unlike
normal arrays there is no `new byte[n][m]`), with `n` bytes initialized to `0`
and the host byte order as the default (see below).
Index access reading/writing works as with arrays (`buf[i]`/
`buf[i] = value`, the same opcodes `ArrayGet`/`ArraySet`, the same catchable
`IndexOutOfBoundsException` for an invalid index). `buf.length` (int) and
`buf.littleEndian` (bool) are readable fields.

**Conversion methods** (method calls on primitive values - see
"Primitive methods" below):

| Call | Result | Meaning |
|---|---|---|
| `string.ToBytes()` | `buffer` | ASCII, 1 byte/character (lowest byte of the `char` value) |
| `char.ToByte()` | `byte` (= `int[8]`) | likewise, a single character |
| `buffer.ToString()` | `string` | ASCII decoding, 1 character/byte |
| `byte.ToChar()` | `char` | likewise, a single byte (lowest 8 bits of the `int` value) |
| `string.ToUnicode(int len)` | `buffer` | fixed width `len` bytes/character (typically 2, "Unicode" in the Windows sense/UTF-16 width) |
| `char.ToUnicode(int len)` | `buffer` | likewise, a single character |
| `buffer.ToUnicode()` / `buffer.ToUnicode(int len)` | `string` | fixed-width decoding (default `len=2` if omitted) |
| `buffer.ToUnicodeChar()` / `buffer.ToUnicodeChar(int len)` | `char` | likewise, reads only the FIRST `len` bytes |

"Unicode" here explicitly does NOT mean a complete Unicode library
(no normalization, no surrogate pair handling) - since a `char`
in this language is only a single 16-bit code unit anyway, the
encoding is simply "each character as `len` bytes of its ordinal value,
according to the current byte order" (freely selectable width instead of a hard-coded
UTF-16/UTF-32). `ToBytes`/`ToUnicode(len)` always create the buffer
with the HOST byte order.

**Endianness**: a buffer carries its byte order (little/big) - pure
metadata, the stored bytes themselves never change on their own.
`buffer.ToLittleEndian()`/`buffer.ToBigEndian()` return a copy: if
the target order already matches the current one, an unchanged copy
(no byte swap); otherwise a copy mirrored with the WHOLE buffer as ONE
contiguous block (not element by element in
fixed width - for a single multi-byte field, e.g. a 4-byte `int`, that is
exactly the right meaning). An explicit order at creation
is deliberately not offered as syntax of its own - `new byte[n].ToLittleEndian()`
achieves the same directly afterwards.
A buffer of machine words (`word a[]`, 8.10a) is different: `ToLittleEndian()`/`ToBigEndian()` give a **byte** buffer with
every word in that order (word by word, the words stay where they are - their serialized form), and `ToString()`, `ToUnicode()`
and `ToUnicodeChar()` read all its bytes (`length` words of `Word.Bits / 8` bytes).

The HOST byte order is that of the machine the program runs on.

**Primitive methods**: `target.Method(...)` also works on strings, chars, numbers and buffers: the
built-in methods of the kind and those of an extension class (5.5.1).

### 8.10a The machine word (`word`)

```
word w = (-1)$word      // the largest word of the target: 18446744073709551615 on the desktop, 4294967295 on the ESP32
word h = w / 2 + 1      // 9223372036854775808 - unsigned, all 64 bits
print(h > 5)            // True (an unsigned comparison)
print(Word.Bits)        // 64, 32 or 16: the width on the target the program is built for
word regs[4]            // a buffer of machine words (8.4.2)
#if word32
print("a 32-bit machine")
#endif
```

`word` is the **machine word of the target**, **unsigned** and raw data **without a unit** (8.2). Its width is the
target's: 16 bits (AVR, DOS real mode, Win16 - targets that do not exist yet, the mechanism is there), 32 bits (ESP32,
FreeRTOS boards such as Cortex-M, wasm, DOS with DPMI, Win9x), 64 bits (x86-64 and ARM64: the targets `windows`, `linux`,
`macos`). A target of `fire.native.json` sets it with `"wordWidth": 16|32|64` (default: that of the target it extends);
`#if word16` / `#if word32` / `#if word64` and `Word.Bits` (an `int`, a static field of the class `Word` of the prelude)
see it. The VM follows the target of the build: `forge run` is the machine itself (64 bits; a target other than the machine
is always built natively). There is no `word[16]`: a fixed width is `int[16]`, `int[32]` or `int`.

`word` is a contextual word: it is the type where a type can stand - a declaration (`word x`, `word* p`: at the start of a
statement a pointer declaration, never a product), `new word[n]`, a coercion `x!word`, `word.Bits` and a generic argument - and a name everywhere
else (`var word = 4`, a field or a parameter `word`). `word.Bits` is the type even where a variable `word` is visible (an exception to 4.1.1);
`word[16] w` stays the error that names the missing width.

**Representation.** A word is a value of its own kind (`ValueKind.Word` in the VM, `K_Word` natively) that keeps the bits
of the word (zero above the width) - with 64 bits really all 64 bits, read as an unsigned number: `print`, `ToString`,
`$"{w}"`, comparisons, division, modulo, `>>` and the conversion to a float are unsigned. An `int` is never a word:
the operations on ints are not slowed down by words (a word always takes the slow path of the generic operations, which
compute on words - Value.WordOp, fire_rt.h wordOp), and the type checker knows `word` as a type of its own.

**Rules.**

* **A word on one side makes it an operation on words** (like C's usual conversions for an unsigned type of the rank of
  `int` or above): `word op word` and `word op int` / `int op word` (`+ - * / % ^ & | # << >>`) give a word - the int is
  taken as a word (cut to the width in two's complement: `-1` is the largest word), the result is cut to the width (it
  wraps: the largest word + 1 is 0). `/` and `%` are unsigned (by 0: `DivideByZeroException`), `>>` is a logical shift, a
  shift by the width or more gives 0, `-w` and `~w` wrap. A negative int exponent (`w ^ -1`) gives a float, like `int ^ int`.
* **A float on one side makes it a float operation**: the word as its unsigned value (`w * 1.5`, `w < 3.5`).
* **Comparisons** `< <= > >= == !=` of a word with an int or a word are unsigned (the int taken as a word: `-1 < w` is
  false for every word, `w == -1` is true for the largest one); with a float by value.
* **An int with a unit and a word** in one operation is a `UnitMismatchException` (a word has no unit); anything that is
  no number an `ArgumentException`, as with ints.
* **Conversions** (3.1; `!` checks and `$` cuts, [TYPING](TYPING.md) 4.2.1): `x!word` - an int that is not negative and
  fits the width, a float rounded to a whole number in that range, a char its code, `undefined` stays `undefined`, a unit dropped; a value
  outside the range (`(-1)!word`, `1e30!word`) is an `OverflowException`, anything else an `ArgumentException`. `x$word` - an int cut to the width (two's complement:
  `(-1)$word` is the largest word), a float to a whole number (NaN is 0). `w!int` - the value when it fits an int (a 64-bit word above 2^63-1
  throws), `w$int` the same bits as a signed int (a 64-bit word above 2^63 is negative, a 32-bit word stays positive in a 64-bit int: the bits are
  zero-extended, like a cast in C; with `#intwidth 32` they are cut to 32). `w!float` - the unsigned value. `w!byte`, `w!int[16]` check like an
  int, `w$byte`, `w$int[16]` cut. `w is of word` is true. (`-1!word` is `-(1!word)`: the cast binds tighter than the sign.)
* **Declarations**: `word` and `int` meet only by a cast (owner, TYPING 4.2, phase 3): `word w = n` of an `int` is `TC001` ("an 'int' goes into a
  'word' only by a cast ... - write 'n!word' (throws for a negative or too large value) or 'n$word' (its bits)"), a literal that fits needs none
  (`word w = 5`; `word w = -1` is the error that names `(-1)$word`); `int i = w`, `float f = w` and `byte b = w` want `w!int`, `w!float`,
  `w!byte`/`w$byte`. A float into a word wants a cast too. A value whose type is not known (`any`) is converted at run time with the check of `!`
  (a negative int is the `OverflowException`, a float or a text the `ArgumentException`, also with `#lax`); a compound assignment (`w -= 1` at 0) is an
  `OverflowException`, `w$ -= 1` wraps like `w - 1`.
* A word is an index too (`a[w]`, `buffer[w]`, `text[w]`): its bits as an int.
* Where a word is wanted - a declaration, a parameter, an element, an operand beside a word, `x$word`, `x!word` - a decimal literal goes up to 2^64-1
  (`word w = 18446744073709551615`). As an `int` a decimal literal ends at 2^63-1, behind a minus at 2^63 (`-9223372036854775808`): from there on it is the error
  `TC070` (since 27.12.2026; before it was silently the negative number with the same bits). A hexadecimal or binary literal is a bit pattern and may fill
  all 64 bits: `0xFFFFFFFFFFFFFFFF` is the int `-1` (and `0xFFFFFFFF` an `int[32]` of -1, 1.1a). A literal with more than 64 bits is an error in every notation.
* `$"{w:X}"`, `D`, `B`, `F`, `E` format a word unsigned; JSON writes it as a number (a `word` field reads one up to
  2^64-1); a word is a key of a `Dictionary` (equal to an int with the same bits).

A word passed to a native function of a package arrives as a word (`K_Word`; through the C ABI of the VM `FIRE_WORD`). A
native reads machine words from an argument with `wordsArg` (a word buffer without a copy, an array of ints copied -
docs/packages/natives.md). Natively the generator writes word arithmetic, comparisons and the elements of buffers it made
itself out in C (`uintN_t` arithmetic on the bits; NATIVE_BACKEND.md).

### 8.10b Values that are never undefined (`defined`) and `trust`

```
class Counter {
    defined int count                              // starts at 0, never undefined
    defined float : m length                       // starts at 0m
    defined int Count { get { return this.count } set { this.count = value } }
    public static defined int Mix(defined int a, defined int b, defined int c) { return a * 31 + b * 7 + c }
}
int s = 0
for (int i = 0; i < 10; i++) { s = Counter.Mix(s, i, 3) }   // quiet: s holds what it was given, a number
int u                                                      // undefined
Counter.Mix(u, 1, 2)        // TC022 (a warning): u may be undefined - at run time: ArgumentException
Counter.Mix(trust u, 1, 2)  // TC073 (an error): u certainly is undefined here - the `trust` would always throw
int list[] = [4, 5]
Counter.Mix(trust list[0], 1, 2)   // no warning: the developer vouches for the element; were it undefined, the `trust` would throw
defined int d               // a variable: starts at 0, every value stored is checked
```

A declaration of a value type - `int` (any width, `byte`), `float` (any width), `bool`, `word`, `char` - normally holds
its kind **or `undefined`** (a parameter that is not passed, a field that was never set, 8.2). With the word `defined` in
front of the type it **never holds `undefined`**: a parameter, a field, a property, a return value or a variable.

* **What goes in is checked**, like any declared kind (an `int` into a `float` becomes a float, another kind is an
  `ArgumentException`) - and `undefined` is an `ArgumentException` too ("Parameter 'a' is an int and never undefined.").
  A value of an **enum** becomes its number - in a plain `int` declaration as well (`any v = Color.Blue; int n = v` holds 2, `n is of int`; where the checker knows the value is an enum, `int n = Color.Blue` is the error `TC001`: a cast `Color.Blue!int` is meant).
* **A field, a property's field and a variable without an initializer start at zero** in the unit they demand (`0`, `0.0`,
  `False`, the word 0, the char 0).
* **While an object is made** (owner, 26.12.2026) every `defined` field of a value type (a number, a `bool`, a `char`, a `word`, a string, an enum) has its first value from
  the very beginning: before the constructor of a base class runs, also when that calls a method the class overrides, and also when the field has an initializer (which runs
  later). The VM and a native build do the same.
  A `defined` **object** has no first value, so it needs one before anybody can look (owner, 29.12.2026: "Dann ist die Klasse ab beginn des konstruktors sicher").
  A field or an auto property `defined Dog dog` therefore has an **initializer** - or **every constructor sets it in its first statements**
  (`this.dog = d`, `dog = try take d`, one after the other, nothing in between). Both run **before the constructor of the base class**, first the initializers in the
  order of the fields, then the statements; the arguments of `: base(...)` are evaluated before that. So neither can use the object itself (`this`, `base`, a field, a
  method that is not static). From there on the field always holds an object: a method the base class calls, `this` handed on, a destructor - nobody finds it empty, and no
  read is checked. An auto property is set through its field here, not through a setter that overrides it. All of this is `E4000`:

```fire
class Dog { public string Name; construct(string n) { this.Name = n } }
class Animal {
    public string Name
    construct(string name) { this.Name = name; this.Greet() }
    public undefined Greet() { }
}
class Pet : Animal {
    public defined Dog Friend = new Dog("Rex")      // runs before Animal's constructor
    public defined Dog Mother
    string note = "x"                               // runs after it, as ever: may use `this`
    construct(Dog mother, string name) : base(name) {
        this.Mother = try take mother               // the first statements: before Animal's constructor, too
        this.note = "y"                             // from here on the ordinary body
    }
    public override undefined Greet() { print(this.Friend.Name + " " + this.Mother.Name) }
}
var mother = new Dog("Bella")
var pet = new Pet(mother, "Max")                    // Rex Bella
```

  Statements behind the first other one are too late, also in a branch or a loop. What such a statement or initializer throws, `resume` cannot skip: it throws again (7.5).
  In a generic class the same statements give a field `T v` its value (5.8).
* **What can never fit is an error where it is written** (owner, 26.12.2026), in lax mode too: an initializer or a default value that is a constant of another type, out of
  the range, of another unit, or `undefined` where `defined` is declared (`byte b = 300`, `F(byte a = 300)`, `float:m f = 3s`, `defined int d = undefined`; `TC001`, `TC006`) -
  of a field, a parameter of a method, a constructor, an interface's method or a lambda.
* **A return value**: every `return` is checked, and the end of the body (which returns `undefined`) is the exception.
* **Through a pointer or a `ref`** (`&obj.n`, a `ref int` parameter given `obj.n`) the field keeps it too: what is written through it is
  converted into the field's unit and checked like an assignment (undefined is the `ArgumentException`).
* **JSON and reflection** keep the promise: `Json.Deserialize` leaves a `defined` field that is not in the text at zero (reading JSON runs no
  initializers) and a `null` for it is an `ArgumentException` (`$.n is an int and never undefined.`); `Reflect.Set` checks like an assignment, the width of the field too (300 in a `byte`: `OverflowException`).
* **Strings, enums and objects** (`defined string name`, `defined Color c`, `defined Dog pet`, `defined IShape s`, a frozen object) are never undefined
  the same way, with the same messages ("Field 'pet' is of type Dog and never undefined."): at a parameter, a field, a property, a return value, a
  variable, through reflection and in JSON. A string without an initializer starts at `""`, an enum at its first value. An **object has none**: a field or an auto property needs an
  initializer or is set in the first statements of every constructor (above), a static field and a local variable need their value (`defined Dog d` alone is
  the error `E4000`). `Json.Deserialize` has no constructor to run: a `defined Dog` field
  the text does not give, or gives as `null`, is an `ArgumentException` (`$.pet is of type Dog and never undefined.`). `defined any`, `defined var`
  and a lambda are errors (they name no type). A string or an object that may be undefined going into one is TC022, like a number.
* `defined` stands in front of the type and its width (`defined int[16] x`, `defined byte b`, `defined float : m len`); it is
  a word of its own only there (a variable may still be called `defined`). Of an array (`defined int a[]`) it says that
  the elements are never undefined (8.4.2); not for a pointer. In front of a type argument it says it of what the object holds
  (`List<defined int>`, 5.8). `int!` is an error that names `defined int`. Overloads do not differ by `defined` alone.
* **`undefined` in front of a type** (`undefined T x`, `undefined int M()`) says that the value may be undefined: the type is the same
  one, a `T` loses the `defined` of its type argument (5.8), and the type checker reports `TC022` where such a value goes into a `defined` declaration.
  `undefined Name(...)` is the method without a result, `undefined lambda<...>` the lambda without one.
* **Derived for fields** (in a debug build exactly as in a release build; `FIRE_NO_DERIVE=1` switches all derivation off): a field of a
  class of the program declared `int`, `float` or `bool` without `defined` is compiled as a `defined` one when every write the type checker sees
  gives a number (or the result of a method, a parameter or another field that is derived itself) and none can write it unseen (`&`, a `ref`
  argument, `with`, `Json.Deserialize` in the program). With a number literal as initializer it keeps it; one without an initializer only when its `undefined` cannot
  be seen: every constructor of its class sets it among its first plain statements - before any call, `this` handed out or read of
  it - and the program does not ask for it (`== undefined`, `is of`, `?.` on the name), and nothing reaches it before: the constructors of the base classes
  (which run first, also without `: base(...)`) and what they call of their own use no member that the class or a class derived from it declares (an
  override could read the field) and do not hand out `this`; the field initializers of the derived classes call nothing and do not read it; it starts at 0 then. `FIRE_INFER_UNINITIALIZED_DEFINED=0` leaves out the fields without an initializer.
  **JSON and reflection** can write a field or call a method past what the checker sees: a program that reads JSON into objects
  (`Json.Deserialize`, also in a package it uses) derives no field, one that uses reflection (`reflection`, also through `ui`, `data`, ...) no field
  and no parameter, and a method whose name is in a string keeps its parameters as declared - unless the class says otherwise with
  **`[InferDefined]`** (before the class, also a class of a package - there only its fields). Its fields and parameters are derived as above, and
  what comes from outside is checked: `Reflect.Set` and `Reflect.Call` check the declared kind as always (strictly) and `undefined` as for `defined`,
  and the `ArgumentException` says so ("Field 'count' (derived as never undefined: nothing in the program stores undefined in it) is an int and
  never undefined."); `Json.Deserialize` leaves a derived field that is not in the text at 0 (reading JSON runs no initializers - not the
  initializer's value) and a `null` for it is an `ArgumentException` with the same note. A package that fills objects by reflection (`data`: a
  `NULL` column) then gets that exception too.

**The type checker** (docs/spec/TYPES.md) knows what is certainly defined - a literal, what an operator computes (an
undefined operand throws), a `defined` declaration, a call of a method with a `defined` return value - and what may be
`undefined` as far as the code says: a parameter, a field or a property declared without `defined`, **an element read from a plain array** (`a[i]`,
the variable of a `foreach` over it; numbers, `bool`, `char`, enums, as for a field; not an element of a `defined` array or of a
byte or word buffer), **an element of a list or a dictionary** (`list[i]`, `dict[k]`, the variable of a `foreach` over a `List` or an `IReadOnlyList`,
the `Value` of an entry of a dictionary, also in a class derived from them; the result of an `operator[]` of the program declared without `defined`;
nothing is said for the enumeration of an `IEnumerable` or of a query, and for `First()`, `Pop()`; not of a `List<defined int>` or another object whose type
argument is `defined`), what a method declared `undefined T` gives (`Receive()`, `Dictionary.Get(k)`), a variable without an initializer, the literal `undefined`. **A variable is as defined as what it was given** (in the order of the code): `int s = 0`
is defined until something that may be undefined goes in. Such a value going where `defined` is declared is **`TC022`**, a
warning (an error with `#strict`): it is checked at run time all the same.

**The check for undefined counts** (owner, 23.12.2026: "Setze die 4 Punkte bitte um"). Where `n != undefined` is true or `n == undefined` is false,
a local variable or a parameter `n` counts as defined. The places are those of `is of` narrows ("**`is of` narrows**"): the `then` or the `else` of an `if`, the rest of the
block after an `if` that leaves (`return`, `throw`, `break`, `continue`), the right side of `&&` and `||`, the branches of `c ? a : b`, the body of a
`while` and of a `for`. In addition: after `if (n == undefined) n = x` (also as the last statement of a block) with a defined `x`. It ends with the statement
that assigns `n` a value not certainly defined, or passes it to a `ref` parameter; in a loop that contains such an assignment (one the
checker cannot see to be defined without types: anything but literals, `n` itself, arithmetic of these, `x ?? 0`, `trust x`) it ends before the loop. A
lambda has its own copy of `n`: the check holds in its body too, unless the body assigns `n`. Not covered: fields, properties, elements (`a[i]`, `list[i]`)
and calls - each read may give another value -, a variable whose address is taken (`&n`), a global variable that a method or a lambda assigns.
Only the checks of the type checker see it; the run time still checks what goes into a `defined` declaration.

**`trust x`** says the developer has checked that `x` is defined: no `TC022`. It is a word of its own only in front of an
operand on the same line (`trust u`, `trust this.n`). It is checked once, right there, in the VM and natively, for a value of every type: an `undefined`
is the `ArgumentException` `'trust u': 'u' is undefined.` (owner, 29.12.2026). So what comes out of `trust` is never undefined, and nothing behind it has to
be checked again.

Whether the promise is true is up to the developer. Where it certainly is not, it is an error (`TC073`, in both modes; owner, 29.12.2026): `x` is a local variable, a
parameter or a global variable, and it was declared without a value, last given `undefined` (or another variable that is), or a test around it says
`x == undefined`. That ends with any assignment to `x`, for the whole of a loop that has one; a variable whose address is taken and a global variable
that a method, a lambda or a thread assigns are never certain, nor is a field or an element.

**Natively** (docs/spec/NATIVE_BACKEND.md, "Parameter und Rückgaben als C-Typen") a method with `defined int`/`float`/`word`
parameters or a `defined` return value has a body with C types: a direct call passes C numbers and takes one back, without
packing them into Values.

### 8.11 Streams (`#import "io"`) and files (`#import "filesystem"`)

`#import "io"` unlocks the namespace `IO` with the streams (the package `fire-io`: its prelude and the C of `packages/io/native/fire_bridge_io.h`; in the VM a library built
from it, like `graphics`/`devices`: native functions `__IO...` plus a fire prelude). `#import "filesystem"` (the package `fire-filesystem`, fire only, on the natives of `io`)
adds the file system to the same namespace: `IO.FileStream`, `IO.File`, `IO.Directory`, `IO.Path`, `IO.FileMode`, `IO.FileAccess`, `IO.SearchOption` - named like
System.IO in .NET ([Files, directories and paths](../stdlib/filesystem.md)). Everything lives in `namespace IO`, so that it does not collide with your own classes such as `File` or `Stream`; an enum in a
namespace is reachable **fully qualified** (`IO.FileMode.Create`) - by its short name only from inside the namespace itself.

Structure: streams (`IO.MemoryStream`, your own streams; with `filesystem` also `IO.FileStream`), text (`IO.TextReader`, `IO.TextWriter`, `IO.Utf8`), standard
input/output (`IO.Stdio`); with `filesystem` the file/directory API (`IO.File`, `IO.Directory`, `IO.Path`) - all described below.

```
#import "filesystem"

var w = new IO.FileStream("out.bin", IO.FileMode.Create)   // without access: Open->Read, Append->Write, otherwise ReadWrite
w.Write("Hello".ToBytes())          // Write(buffer) / Write(buffer, offset, count) -> number of bytes
w.WriteByte(33)
w.Close()                           // a second Close() has no effect

var r = new IO.FileStream("out.bin")             // IO.FileMode.Open, IO.FileAccess.Read
var head = r.ReadBytes(3)           // up to 3 bytes as a new buffer (shorter at the end)
var b = r.ReadByte()                // 0..255, -1 at the end
r.Seek(-1, IO.SeekOrigin.End)       // -> new position;  r.Position = 0 works too
var rest = r.ReadAll()              // everything up to the end as a buffer
```

| Member | Meaning |
|---|---|
| `Read(buffer[, offset, count])` | reads into a buffer, returns the count (0 = end) |
| `Write(buffer[, offset, count])` | writes from a buffer, returns the count |
| `ReadByte()` / `WriteByte(v)` | a single byte (`ReadByte` returns -1 at the end) |
| `ReadBytes(n)` / `ReadAll()` / `CopyTo(target)` | helpers built on `Read`/`Write` |
| `Position`, `Length` | property (read/set); only with `CanSeek` |
| `Seek(offset, origin)` | `IO.SeekOrigin.Begin/Current/End`, returns the new position |
| `CanRead`/`CanWrite`/`CanSeek`, `IsClosed` | capabilities |
| `Flush()`, `Close()` | |
| `MemoryStream.ToBuffer()` | the entire content as a buffer; `new IO.MemoryStream(buffer)` starts with a copy |
| `FileStream.Name` | the path as given |

`IO.FileMode`: `Open` (must exist), `Create` (create/truncate), `CreateNew` (must be
new), `OpenOrCreate`, `Append`. `IO.FileAccess`: `Read`, `Write`, `ReadWrite`.

**File and directory API (`#import "filesystem"`).** Static methods, always written with the namespace
(`IO.File.Exists(...)`; a static access is resolved via the written name - by a short name only inside the class's own namespace and its outer ones,
not through `#using`). The names are those of .NET ([Files, directories and paths](../stdlib/filesystem.md) has the full list).

```
#import "filesystem"
var f = IO.Path.Combine("data", "notes.txt")
IO.Directory.CreateDirectory("data")
IO.File.WriteAllText(f, "Greetings\nsecond line")
foreach (line in IO.File.ReadAllLines(f)) { print(line) }   // a List<string> (.Count, [i])
print(IO.File.Size(f) + " bytes, modified " + IO.File.GetLastWriteTime(f))   // a DateTime (local time)
IO.File.Copy(f, "backup.txt", true)
foreach (name in IO.Directory.GetFiles("data", "*.txt")) { print(IO.Path.GetFileName(name)) }
```

| Class | Methods |
|---|---|
| `IO.File` | `Exists`, `Size`, `GetLastWriteTime`/`GetLastWriteTimeUtc` (DateTime), `Delete` (a missing file is not an error), `Copy(source, target, overwrite = false)`, `Move(source, target, overwrite = false)`, `Open(path, mode, access)`, `OpenRead`, `OpenWrite`, `Create`, `OpenText`, `CreateText`, `AppendText`, `ReadAllBytes`, `WriteAllBytes`, `AppendAllBytes`, `ReadAllText`, `WriteAllText`, `AppendAllText`, `ReadAllLines` (returns a `List<string>`), `WriteAllLines`, `AppendAllLines` (List or array) |
| `IO.Directory` | `Exists`, `CreateDirectory` (also intermediate directories, an existing one is not an error), `Delete(path, recursive = false)`, `Move`, `GetFiles(path, pattern = "*", searchOption)`, `GetDirectories(...)`, `GetFileSystemEntries(...)` (full paths as a sorted `List`; `IO.SearchOption.AllDirectories` or `true` for the subdirectories), `GetParent`, `GetDirectoryRoot`, `GetLogicalDrives`, `GetLastWriteTime`, `GetCurrentDirectory`, `SetCurrentDirectory`, `GetHomeDirectory` |
| `IO.Path` | `Combine(a, b[, c[, d]])` (an absolute part discards everything before it), `GetFileName`, `GetFileNameWithoutExtension`, `GetExtension` (with the dot), `HasExtension`, `ChangeExtension`, `GetDirectoryName`, `GetFullPath`, `GetRelativePath`, `GetPathRoot`, `IsPathRooted`, `IsPathFullyQualified`, `GetTempPath`, `GetTempFileName`, `DirectorySeparatorChar` |
| `IO.Utf8` (`io`) | `GetBytes(text)`, `GetString(buffer[, offset, count])` |

Text is **UTF-8** (`string.ToBytes()`, on the other hand, is ASCII only): written without a byte order mark,
read with removal of a BOM, invalid sequences become U+FFFD. `WriteAllLines` terminates every
line with `\n`, `ReadAllLines` recognizes `\n`, `\r\n` and `\r` (a trailing line break
does not produce an empty last line). The host is asked about every path before access (`fire_host.io_allow`; reading:
`Exists`/`Size`/`GetLastWriteTime`/`Copy` source; writing: `CreateDirectory`/`Copy` target/`Move` target;
deleting: `Delete`/`Move` source; listing: `GetFiles`/`GetDirectories`); a rejected access
is an `IO.PermissionException` (code 6), also for `Exists` - a query must not reveal what
exists outside the permitted area. `IO.Path` itself is pure text processing without
file access. `Copy`/`Move` onto an existing target without `overwrite` throws
`IO.FileExistsException`, a missing directory `IO.DirectoryNotFoundException`.

**Text (`IO.TextReader`, `IO.TextWriter`).** UTF-8, line by line, on streams - files come from `IO.File` (`filesystem`):

```
var out = IO.File.CreateText("log.txt")            // overwrites; IO.File.AppendText appends
out.WriteLine("Greetings")
out.Write("Value: ")
out.Write(42)                                      // numbers etc. are written as text
out.Close()

foreach (line in IO.File.OpenText("log.txt")) { print(line) }   // line by line

var reader = IO.File.OpenText("log.txt")
var first = reader.ReadLine()                      // undefined at the end
var rest = reader.ReadAll()                        // the rest as one string
reader.Close()
```

`new IO.TextReader(stream[, leaveOpen])` / `new IO.TextWriter(stream[, leaveOpen])` read/write on a
**stream** (`IO.IStream`) and **close it as well**, unless `leaveOpen` is true (a path is an `IO.IOException`:
use `IO.File.OpenText`/`CreateText`/`AppendText`). Lines end with
`\n` or `\r\n` (the `\r` is not part of the line), `\n` is written. `TextReader`: `ReadLine()`,
`ReadAll()`, `ReadLines()` (List), `EndOfStream`, `foreach`. Both close themselves in `destruct()`
and throw `IO.StreamClosedException` if you carry on after `Close()`.

**Standard input/output (`IO.Stdio`).** `IO.Stdio.Write(x)`, `WriteLine(x)`, `ErrorWrite(x)`,
`ErrorLine(x)`, `Flush()`, `ReadLine()` (undefined at the end), `ReadAll()`; `In()`/`Out()`/`Err()`
return them as a stream (e.g. `new IO.TextWriter(IO.Stdio.Out(), true)`), `Close()` on them changes
nothing. **Where** this leads is decided by the host: the real console (default, `IoStdio.SystemConsole`)
or callback functions (`IoStdio.Custom(output, error, input)` - the editor routes them into its
output window, the input is empty there). Output always runs as UTF-8; with the `Custom` target it is passed on
line by line, an incomplete line stays until the line break or `Flush()`.
`ReadLine`/`ReadAll` read buffered - do not mix with raw reads on `In()`. (Unlike
`print`, there is no automatic line break here.)

**Cleaning up:** `NativeStream.destruct()` closes the handle when the owner scope ends
(see 2 and 5.3) - a forgotten `Close()` does not stay open.

**Custom streams:** `IO.IStream` (`Read`, `Write`, `Flush`, `Close`) is the smallest
interface; it is more convenient to derive from `IO.Stream` and override `Read`/`Write` (and
`CanRead`/`CanWrite`/`Position`/... whatever is supported) - `ReadByte`, `ReadBytes`, `ReadAll`,
`CopyTo` then work automatically.

**Errors** are catchable exceptions, all deriving from `IO.IOException` (`Message`, the field `Code`):
`IO.FileNotFoundException` (3), `IO.DirectoryNotFoundException` (4), `IO.FileExistsException`
(7), `IO.StreamClosedException` (2), `IO.PermissionException` (5 = operating system, 6 =
host policy), otherwise `IO.IOException` (1 invalid argument, 8 not supported,
9 other). The names deliberately avoid `AccessDeniedException`, which the VM itself throws for
access modifiers.

**Security: the HOST decides.** The script cannot restrict or relax anything:
the host is asked before every access. `fire` and a native build allow everything; the sandbox of a host ([SANDBOX](SANDBOX.md)) can deny
reading and writing, and a target of a native build can decide itself (`FIRE_IO_POLICY`). Every path is fully normalized before opening
(without `..`) and checked; a rejected access
becomes `IO.PermissionException`. Symbolic links are not resolved (a link inside
a permitted directory that points outward leads out). `MemoryStream` is not affected by the
policy.

**Threads:** the handle table is thread-safe, every access to a stream is
locked; the error state (`__IOLastError`) applies per thread. Reading blocks the calling
VM thread (use `fire { ... }` for background work).

### 8.12 Strings and characters: `Length`, search, substrings

A `string` is an **immutable** sequence of 16-bit characters (`char`); all positions count in
such units, comparisons and searches are **ordinal** (case counts, no culture).

The methods are in the **prelude** as an extension of the base type (`class extends string { ... }`, 5.5.1)
and each call the **one** native function `__StringCall(id, text, arguments...)`; for `char` likewise
`__CharCall(id, char)`. The method is selected via its **ID** (`StringMethod`/`CharMethod` in
`fire.Standard`, fixed numbers), not via the name - no string comparison in the VM. The fire text
`class extends string { ... }` is part of `native/tables/prelude.fire`, so the IDs are fixed numbers there and in the VM (`native/vm`). Without the prelude these methods do not exist.

Not in the prelude, but provided by the VM itself, are the properties `Length` (also on arrays and
buffers; `length` is an alias), `Count` (the same value - what `IReadOnlyList<char>` reads, [TYPING](TYPING.md) 3.4) and the indexing `s[i]`
(returns a `char`; assignment is an error).
A property cannot be defined by an extension (5.5.1).

```
string s = "Hello, World, again"
print(s.Length)                 // 19   (`s.length` is an alias)
print(s.IndexOf("o"))           // 4    -1 if nothing is found
print(s.IndexOf("o", 5))        // 8    search from position 5
print(s.LastIndexOf(","))       // 12   from the back
print(s.Substring(7, 5))        // "World";  Substring(14) = "again"
print(s[1])                     // 'e'
foreach (p in "a,b,c".Split(",")) { print(p) }
```

| `string` | Meaning |
|---|---|
| `IndexOf(x[, start])` | first position of `x` (string or char) from `start`, otherwise -1 |
| `LastIndexOf(x[, start])` | last position of `x`; with `start` the backward search begins there (`0 <= start < Length`) |
| `Substring(start[, count])` | substring; without `count` up to the end (`Substring(Length)` = `""`) |
| `CharAt(i)` / `s[i]` | the character at position `i` |
| `Contains(x)`, `StartsWith(x)`, `EndsWith(x)` | `bool` |
| `ToUpper()`, `ToLower()` | invariant upper/lower case |
| `Trim()`, `TrimStart()`, `TrimEnd()` | remove whitespace |
| `Replace(old, new)` | replaces all occurrences (an empty `old` leaves the string unchanged) |
| `Split(separator)` | array of strings (empty separator: the whole string as the only element) |
| `PadLeft(width[, fill])`, `PadRight(...)` | pad to a minimum width (default: spaces) |

| `char` | Meaning |
|---|---|
| `IsDigit()`, `IsLetter()`, `IsLetterOrDigit()`, `IsWhiteSpace()`, `IsUpper()`, `IsLower()` | Unicode classification of the single 16-bit unit, `bool` |
| `ToUpper()`, `ToLower()` | invariant, returns a `char` |
| `ToString()`, `ToInt()` | as a string or as the numeric value of the code unit |

(`ToByte()` and `ToUnicode(n)` on `char`, `ToBytes()`/`ToUnicode(n)` on `string` and `ToChar()` on `int`
remain the built-in conversions from 8.10.)

**A number from a text**. `int`, `float` and `word` have two static methods:

| | |
|---|---|
| `int.Parse(text)`, `float.Parse(text)`, `word.Parse(text)` | the number, a `defined int : any` (`defined float : any`, `defined word`); an `ArgumentException` if the text is none (`'abc' is not a whole number.`) or `undefined` |
| `int.TryParse(text)`, `float.TryParse(text)`, `word.TryParse(text)` | the number, or `undefined` if the text is none or `undefined` - no `ref`, no `out` |

The **whole** text is the number: spaces, tabs and line breaks at its ends, a sign (`+`, `-`), `_` between two digits; `int` and `word` also `0x` and `0b`, `float` a fraction and an exponent (`2.5`, `.5`, `5.`, `1e3`). Behind the number of an `int` or a `float` a **unit** may stand
(`"5mm"`, `"2.5 km/h"`: a unit of fire or one the program declares, also with a prefix or as a combination), and the result carries it: `Parse` gives a `defined int : any` (`float : any`),
so a field, a parameter or a return value that is an `int` without a unit throws a `UnitMismatchException` for `int.Parse("5mm")`, `int:cm x = int.Parse("50mm")` converts. A `word` has no unit. Anything else behind the number makes it none. A number out of the range of the type is none (`int`: the width of the program's int, 8.2.2; `word`: from 0 on; `float`: `"1e999"`), nor is `nan` or an infinity. The language of the machine plays no part: `"1,5"` is no number.
They are methods like others, so also values (4.2.2): `int lambda<string> f = int.Parse`. A type name in front of a dot has only these two members (`E4000`; `word.Bits` as before). `byte` has none.

The methods `ToInt()`, `ToFloat()`, `TryToInt()` and `TryToFloat()` of a text are the same: `"5mm".ToInt()` is `int.Parse("5mm")`, `text.TryToFloat()` is `float.TryParse(text)`, with the same results, the same
exceptions and the same range (`"1e999".ToFloat()` throws).

A position outside the permitted range throws `IndexOutOfBoundsException` (the text begins with
"String index"). The result of `Split` is an array and can therefore be iterated with `foreach`.
The editor knows these methods from the prelude (and also the user's own extensions): `text.`
suggests them, and the types of the results (`Trim()` → string, `Split()` → string[], `IndexOf()` → int,
…) run through method chains.

### 8.13 Reflection (`#import "reflection"`)

Classes and their members can be described at run time and used via their **name**. The library is pure fire source text over a few native functions
(`packages/reflection`; the natives of the VM: `native/vm/vm_reflect.c`); programs without the import incur no overhead, and the compiler only writes the type metadata (`ClassMeta`)
when it needs it.

```
#import "reflection"

var t = Type.Of(circle)                 // or Type.Of("Circle"); Type.Named("Nope") returns undefined instead of throwing
print(t.Name + " : " + t.Base.Name)     // Circle : Shape
foreach (m in t.All) { print(m.Kind + " " + m.Access + " " + m.TypeName + " " + m.Name) }

Reflect.Get(circle, "radius")           Reflect.Set(circle, "Diameter", 20.0)      // fields AND properties
Reflect.Call(circle, "Scale", [2.0, 1]) Reflect.New("Circle", [5.0])
Reflect.Has(circle, "Area")
t.Find("radius").Get(circle)            // Member.Get/Set/Call(obj, ...)
```

- **`Type`**: `Name`, `Base` (a `Type` or `undefined`), `IsActor`, `Interfaces` (names), `All` (all `Member`s, also inherited ones; a derived class hides same-named ones of the base, constructors only its own),
  `Fields()`/`Properties()`/`Methods()`/`Constructors()`, `Find(name)`/`Has(name)`, `IsSubclassOf(type)`, `New(args)`; `Type.Of(x)`, `Type.Named(name)`, `Type.Names()`.
- **`Member`**: `Name`, `Kind` (`"field"`, `"property"`, `"method"`, `"constructor"`), `TypeName` (the declared type as in the source, for methods the return type, `""` if not given), `Access` (`"public"`/`"private"`/`"protected"`),
  `IsStatic`, `IsReadonly`, `CanRead`/`CanWrite` (properties), `Unit` (required unit), `DeclaredIn`, `ParamNames`/`ParamTypes`, `ParamCount()`, `Attributes` (list of `Attribute`: `Name`, `Args`, `ArgTexts`, `ArgCount()`), `FindAttribute(name)`/`HasAttribute(name)`, plus `Get(obj)`, `Set(obj, value)`, `Call(obj, args)`.
- **Rules:** Reflection bypasses nothing, it runs through the same paths as normal code. `private`/`protected` apply to the code that **called** the library (from a method of the class itself `Reflect.Get(this, "secret")`
  is allowed, from outside not: `AccessDeniedException`; in `Performance` mode the check is omitted as everywhere); a `readonly` field cannot be assigned; units are checked (`UnitMismatchException`); property accessors
  run as normal methods (an exception in them runs to the outer `catch`); for objects of the globals the section rules apply (THREADING_DESIGN.md section 7).
- **Errors** are catchable **`ReflectionException`**s (`Message`): unknown or unreadable/unwritable member, wrong number of arguments, not an object, unknown class.
- **Limits:** Static members appear in the description, but cannot be read/written/called via `Reflect`. `Reflect.New` builds via a nested execution: if a constructor throws an exception, that is an
  internal error instead of a catchable exception. An object has only the fields its class declares (writing another one through `any` is a `MissingMemberException`, `Reflect.Set` of it a `ReflectionException`).

#### Selectors: `lambda member<T> name` (and `field`, `property`, `method`, `selector`)

A parameter with a selector type accepts a lambda that **selects** a member; in the body the parameter then holds the **reflection of the selected member** (a `Selector`), not the lambda:

```
class Watch {
    static Show(lambda member<Circle> sel, Circle c) {
        print(sel.Name + " = " + sel.Get(c))       // radius = 5
        sel.Set(c, 3.0)
        print(sel.Describe(c).TypeName)             // float (the `Member`)
    }
}
Watch.Show(c => c.radius, myCircle)
```

A selector is an ordinary lambda instead of a name as text (`"radius"`), so that the compiler checks the name and the editor finds and renames it. The kind stands at the parameter;
the conversion into the `Selector` happens on entry into the function.

Five kinds, depending on what the lambda may select:

| Type | allowed |
|---|---|
| `lambda field<T>` | only a **field** |
| `lambda property<T>` | only a **property** |
| `lambda member<T>` | a field **or** a property |
| `lambda method<T>` | only a **method** |
| `lambda selector<T>` | **anything**: field, property and method |

`T` is the class name against which the resolver checks (`lambda selector<>` without a type also works); the instance is not checked against `T` at run time. If the selected member does not match the kind, that is a `ReflectionException`
("'P' is a property, expected (lambda field<...>): a field") - as soon as there is an object (`Get`/`Set`/`Call`/`Describe`/`Probe`).

`Selector`: `Name` (the selected member), `Path` (all names, for `p => p.address.city`: `address`, `city`), `Kind` (the kind of the parameter type), `Parent(obj)`, `ActualKind(obj)` (`"field"`, `"property"`, `"method"`), `Get(obj)`, `Set(obj, value)`,
`Call(obj, args)` (only for a method, i.e. with `method<T>` or `selector<T>`), `Describe(obj)` (the `Member`), `Probe`/`Silence` (not for methods). `Get`/`Set` on a method are a `ReflectionException` (use `Call` for that). A method is selected without a call: `x => x.Twice`.
The lambda must have exactly one parameter, and its body may only be a **member chain on this parameter**; anything else is a `ReflectionException` ("The lambda is not a selector ..."). If an already converted selector is passed on to another
selector parameter, it remains unchanged (and keeps the kind of the first parameter). Without `#import "reflection"` every selector type is an error.

### 8.14 `probe` and `silence`

A `probe` attaches a handler to **write accesses to a member of an object** - also from outside, without changing the class. `silence` removes probes again. Neither needs an import.

```
var h = probe cfg.volume changed { print(name + ": " + old + " -> " + value) }   // block: implicit names sender, name, old, value
probe cfg.volume changing (old, new) => new <= 100                              // false aborts the write
probe player.stats.hp changed (o, v) => ui.Refresh(v)                           // path: object = player.stats, member = hp
probe cfg.volume changed handlerLambda                                          // any lambda value
probe cfg.* changed (s, n, a, b) => print(n + " " + a + "->" + b)               // all members

silence h                // handle (int) -> exactly this probe
silence cfg.volume       // all probes of this member
silence cfg.*            // all probes of the object (likewise: silence cfg)
```

- **Target:** `probe a.b.c ...` evaluates `a.b` **once**; the probe is attached to **this object**, not to the variable or the slot (if `a.b` is replaced later, it stays on the old object). The member must exist (field, property or method),
  otherwise it is an error when registering. `probe ...` is an expression and returns the handle (`int`), as a statement it is discarded. `silence x` with an object removes all of its probes; an already removed handle is not an error.
- **Handler:** the block and `=> expression` receive the four names `sender` (the object), `name` (the member), `old`, `value`; a lambda with a parameter list receives, depending on the **number**, 0 nothing, 1 `(new)`, 2 `(old, new)`,
  3 `(object, old, new)`, 4 `(object, name, old, new)` (more than 4 is an error). It may capture local values (4.2.1).
- **When:** `changing` runs **before** the write, so that it can stop it; if a handler returns `false`, nothing is written (the assignment expression still evaluates to the assigned value), the remaining ones no longer run. A new object, array or lambda that was made for the refused assignment - or given with `take` - ends with the statement, like one a setter does not keep; what already has an owner stays there. `changed` runs **after** the
  write and only if the value has really changed (comparison like `==`, objects by reference). Several probes run in the order of their registration.
- **What is observed:** write accesses to the member (`=`, `++`, `+=`, via reflection) - for properties before/after the call of the setter (old value = result of the getter, if there is one); if the setter itself writes fields, their
  probes fire as well. **Not** observed: changes *inside* an object (`obj.list.Add(...)`, array elements) and write accesses from `sync` write-backs.
- **Computed properties** (a `get` without `set`): a `changed` probe on one follows its **sources** - the fields and settable properties of the object that its getter reads (`this.x`,
  `x` without `this.`, also through the other getters and methods of the object it calls). When one of them is written, the getter runs again, and the handlers fire if its value is another
  than before (`old` is the value of the last evaluation). What the getter reads through other objects (`this.player.name`) is not followed. A `changing` probe on a computed property is an
  error (`ArgumentException`: there is no write to stop); a probe on a member that does not exist is a `MissingMemberException`.
- **Flow:** synchronously on the thread of the writer (for objects of the globals inside the section). If a handler writes the same member of the same object, nothing fires again for it. An exception in the handler runs to
  the writer: with `changing` the value stays unchanged, with `changed` it has already been written. Probes live with the object (its end removes them).
- **Cost:** only objects with a probe take the slow write path (their mark switches the fast paths of the fields off); all others keep the fast paths unchanged.
- **Keywords:** `probe`, `silence`, `changed`, `changing` are context-dependent (`probe`/`silence` only if an identifier or `this` follows directly) - they remain usable as variable names.
- **With reflection** (`#import "reflection"`, 8.13): `Reflect.Probe(obj, "name", "changed"|"changing", handler)`, `Reflect.ProbeAll`, `Reflect.Silence(obj, "name")`, `Reflect.SilenceAll(obj)`, `Reflect.SilenceHandle(h)`, `Member.Probe(obj, kind, handler)`
  and `Selector.Probe(obj, kind, handler)`/`Selector.Silence(obj)` - e.g. `Watch(c => c.volume, cfg)` with `lambda member<Cfg> sel` and `sel.Probe(cfg, "changed", ...)`.

### 8.15 `DateTime`, `TimeSpan` and `Sleep` (`#import "time"`)

Time is counted in **ticks** of 100 ns (as in .NET); `DateTime` counts from 0001-01-01. The classes are written in fire (`packages/time`) over a few native functions of that package; errors are catchable **`TimeException`**s.

```
#import "time"

var duration = TimeSpan.FromSeconds(90)           // also FromMilliseconds/FromMinutes/FromHours/FromDays/FromTicks, Zero(); new TimeSpan(h, m, s) / (d, h, m, s) / (d, h, m, s, ms)
print(duration)                                   // 00:01:30
print(duration.TotalMinutes + " " + duration.Seconds)   // 1.5 30
var w = TimeSpan.Of(250ms)                        // from a value with a time unit, a number (ms) or a TimeSpan
var limit = TimeSpan.LimitOf(20s)                 // 20000: a time limit as the packages take it (the same three, undefined: -1, no limit; int[64])
var length = TimeSpan.LengthOf(2s)                // a TimeSpan: a length as the packages take it (the same three; undefined, a text or another unit: an exception)

var now = DateTime.Now                            // UtcNow, Today (properties, like in .NET); new DateTime(2024, 3, 15) / (y, m, d, h, mi, s) / (..., ms)
var tomorrow = now + TimeSpan.FromDays(1)
print(tomorrow.ToString("dd.MM.yyyy HH:mm"))
print(DateTime.Parse("2024-12-24 18:00") - now)   // a TimeSpan
Sleep(500ms)                                      // or Sleep(duration), Sleep(250) (milliseconds)
```

- **`TimeSpan`**: factories (see above), `Of(value)`; components `Days`/`Hours`/`Minutes`/`Seconds`/`Milliseconds` (integer), `Total...` (decimal numbers), `Ticks`; arithmetic `+`, `-`, `* number`, `/ number` (also `Add`/`Subtract`/`Multiply`/`Divide`/`Negate`/`Abs`),
  comparisons `< <= > >= == != ##`, `CompareTo`, `Equals`, `GetHashCode` (`TimeSpan` and `DateTime` are `IEquatable`: equal ones are the same key of a `Dictionary` or `HashSet`); `ToString()` returns `[-][d.]hh:mm:ss[.fffffff]`.
- **`DateTime`**: components `Year`/`Month`/`Day`/`Hour`/`Minute`/`Second`/`Millisecond`/`DayOfWeek` (0 = Sunday)/`DayOfYear`/`Ticks`/`Kind`, `DayName()`/`MonthName()`, `Date()`, `TimeOfDay()`; arithmetic `dt + timespan`, `dt - timespan` (a `DateTime`),
  `dt - dt` (a `TimeSpan`), `AddDays`/`AddHours`/`AddMinutes`/`AddSeconds`/`AddMilliseconds`/`AddTicks`/`AddMonths`/`AddYears`; comparisons as for `TimeSpan`; `ToString()` (`yyyy-MM-dd HH:mm:ss`) and `ToString(format)` with the .NET time formats (invariant culture);
  `Parse(text)` (throws `TimeException`), `TryParse(text)` (undefined), `DaysInMonth`, `IsLeapYear`, `FromUnixSeconds`/`ToUnixSeconds`. **`Kind`** is `"local"` (`Now`, `Today`, constructors, `Parse`) or `"utc"` (`UtcNow`, `FromUnixSeconds`); `ToUtc()`/`ToLocal()` convert. Comparisons and
  differences require the same kind. Time zones beyond local/UTC do not exist.
- **`Sleep(time)`** puts the thread to sleep. `time` is a `TimeSpan`, a value with a time unit (`500ms`, `2s`, `1.5min`) or a number (milliseconds). It never ends early (`terminate`, a cancelled token and an exception a handler throws end it): on Linux, macOS and Windows the end is looked at with a clock finer than a millisecond; on the other platforms
  it is as exact as their clock steps. Sleeping is **not deaf**: in short slices, whatever otherwise runs at the safe points runs - `leave`/`terminate` end
  it immediately, delivered fire-thread exceptions are handled, and in the main program the **automatic processing of the queue** works (sections of the fire threads, `fire global` jobs, host callbacks, see THREADING_DESIGN.md section 7; in the modes `safepoints` and `sleep` of `#globaljobs`, with `sync`/`#nosync` only at `sync globals`).
  `Sleep(0)` is such a point too. A new entry in the queue wakes the sleep up earlier. In a destructor, a job, a host callback or a `catch threads`/`catch terminate` handler the sleep does not process the queue.

**`ToString()` on output and concatenation.** If an object has a parameterless method `ToString()`, it is used by `print(object)`, `"text" + object`, `object + "text"` (if the class has an `operator+`, that applies, `DateTime`/`TimeSpan` handle a string there themselves) and `$"{object}"`. An
exception in `ToString()` runs to the enclosing `catch`. Without `ToString()` the old representation (`<object ...>`) remains - also as the result of
`obj.ToString()`, which every object has. A value stored where `string` is declared becomes this text too (section 1, DECISIONS D14).

### 8.16 Devices (`#import "devices"`)

The device framework is fire code (the package `fire-devices`; [Devices](../devices/README.md)): every device is a `Device` with `Read()`/`Write(data)` - a device that cannot do one
throws `NotSupportedException` - and comes from a `Driver`. `DeviceManager` holds the drivers of the program and finds devices by their identifier `driver:name`:

```
#import "devices"
#import "gpio"
DeviceManager.AddDriver(new SerialDriver())       // serial ports and the loopback device (also the default when no driver was added)
DeviceManager.AddDriver(new GpioDriver())         // GPIO ports gpioa, gpiob, ... (#import "gpio"); I2cDriver, SpiDriver likewise
var port = DeviceManager.Get("gpio:gpioa")         // or DeviceManager.Get("gpioa"); DeviceNotFoundException if there is none
int levels = port.Read()                           // all lines of the port at once (or NotSupportedException)
foreach (d in DeviceManager.Devices()) { print(d.Identifier()) }
```

Drivers of the standard libraries: `SerialDriver` (`serial:COM3`, `loopback:echo`; the C of `packages/devices/native/fire_bridge_devices.h`, which in the VM asks the host's device
manager through the callbacks of the package ABI), `GpioDriver` (`gpio:gpioa`, `gpio:sim`; Read/Write the whole port as an int, `PinAt(n)` for one line), `I2cDriver` (the buses `i2c:i2c-1`,
`i2c:sim` - Read/Write are NotSupported - and the devices on them `i2c:i2c-1/0x48`, made with `bus.At(0x48)` or by `Get`), `SpiDriver` (`spi:spidev0.0`, `spi:sim`; `Transfer`, `WriteRead`).
A driver of your own derives from `Driver` (`Refresh` adds its devices with `Add`, `Find` may make one on demand) and its devices from `Device`.

What the host of the program offers comes in through `DeviceManager.Host` (a `DeviceHost`): `DefaultIdentifier()` (the editor's default device; a native build: `FIRE_DEFAULT_DEVICE`),
`Trace(device, sent, data)` (the packets of the GPIO, I2C and SPI devices; the host's serial devices are traced by the host itself) and `DevicesChanged(list)`. A program may set its own.
`Device.Default` / `DeviceManager.Default` is the device whose identifier the host chose, `Device.HasDefault` / `DeviceManager.HasDefault` whether there is one.

You work at the **command level**: send text and bytes, wait for certain characters, execute commands as objects.

```
#import "devices"
#timeout 10s                                 // default wait time of the wait functions (otherwise 30 seconds)

var d = Device.Default.EnsureConnected()     // the host's default device, connects if necessary
d.DoCommand("M105")                          // send a line
if (d.WaitForString("ok\n")) {               // waits for the end of the reply, cuts the buffer behind it
    print(d.ReadString())                    // whatever came after it
}

d.WriteString("G28")                         // without a line ending
d.Write(bytes)                               // raw bytes (a byte buffer)
d.WaitFor(bytes, 2s)                         // wait for these bytes, at most 2 seconds

var home = new Command<IDevice>(dev => { return dev.WriteString("G28\n") })
d.DoCommand(home)                            // runs home.Execute(d)
d.DoCommands([home, home])                   // several, stops at the first one that returns false
```

| Member | Meaning |
|---|---|
| `Device.Default` (static property) | the default device chosen by the host; throws `DeviceNotFoundException` if none is chosen (e.g. in a standalone program) |
| `Device.HasDefault` (static property) | is a default device chosen? |
| `IsConnected` (property; the method `IsConnected()` remains) | connected? |
| `IsShared` (property) | does the device belong to a shared manager (the editor's)? |
| `Connect()` / `Disconnect()` | connect (`bool`) / disconnect |
| `EnsureConnected()` | connects only if necessary; throws `DeviceConnectionException` if that fails; returns the device itself (chainable) |
| `DoCommand(command)` | a text goes out as a line (with a line ending, in the device's encoding); `false` if not connected. A command object (`Command<IDevice>`, derived from it, or any object with `Execute(device)`) is executed with `command.Execute(device)`; the result is `false` if `Execute` returns `false`, otherwise `true` |
| `DoCommands(commands)` | array, `List` or anything usable with `foreach`: executes in order, stops at the first `false`; `true` if all ran |
| `HasData()` | is received material available? |
| `ReadString()` | the next received packet as text, one character per byte (Latin1); `""` if nothing is there |
| `Read()` | the same as a `byte` buffer (empty if nothing is there) |
| `WriteString(text)` | writes exactly these characters, WITHOUT a line ending (one character = one byte, Latin1; for UTF-8 use `text.ToBytes()` and `Write`); `false` if not connected |
| `Write(buffer)` | writes raw bytes; `false` if not connected |
| `WaitForString(text, timeout)` / `WaitFor(buffer, timeout)` | see below |
| `Identifier()`, `Name`, `PortName()`, `Availability()`, `TestAvailability()` | identifier, name within the driver, port, availability (0 = unavailable, 1 = unchecked, 2 = available) |
| `DeviceManager` | `AddDriver(d)`, `RemoveDriver(d)`, `Drivers()`, `Devices()`, `Refresh(fastScan)`, `Get(id)`, `Has(id)`, `Default`, `HasDefault`, `Host`, `IsShared()` |
| `IDevice` | the interface that `Device` fulfills (type argument and parameter type for `Command<IDevice>`) |

**`WaitForString` / `WaitFor`.** Wait until the characters or bytes are in the receive buffer - even if they arrive in several packets - and cut the buffer BEHIND the first match: everything before it and the match
are consumed, whatever came after stays (readable with `ReadString()`/`Read()`). If the same sequence arrives twice, the same call therefore succeeds twice in a row. An empty sequence counts as found immediately. The result is `true` if the
sequence arrived, `false` after the wait time has expired, if the device is (or becomes) disconnected, or if the program ends (`leave`/`terminate` act immediately, waiting is not deaf like `Sleep`; the main program's queue keeps running).
`timeout` is optional: a `TimeSpan`, a time value (`5s`, `500ms`) or a number in milliseconds (as with `Sleep`); if omitted, the program's `#timeout` applies, otherwise 30 seconds. An invalid value is a `DeviceArgumentException`.

**`#timeout value`** (top-level directive like `#nosync`, applies to the whole program): sets the default wait time of the wait functions. `value` is a time value (`10s`, `500ms`, `2min`) or a number in milliseconds; the expression is evaluated right at the start
of the program (so it may not use variables) and also applies in the fire threads. A new program starts with 30 seconds again.

**`#globaljobs safepoints|sleep|sync`** (top-level directive, applies to the whole program; `#nosync` is the old name of `#globaljobs sync`): when the main program processes
its queue by itself - the `fire global` jobs, the sections of its fire threads (a write to a global, `sync global { }`, a method of a shared object) and the host callbacks
(THREADING_DESIGN.md section 7). The VM and a native build process it at exactly the same points:

| Mode | The queue is processed at |
|---|---|
| `safepoints` (default) | the **jump back of a loop** (`while`, `do`, `for`, `foreach`: after each pass), **`Sleep`** (also `Sleep(0)`) and the **wait functions** (`WaitFor`, `WaitForString`, while they wait), `sync globals`, the end of the program |
| `sleep` | `Sleep` and the wait functions, `sync globals`, the end of the program |
| `sync` | only `sync globals` and the end of the program |

The other waits of the main program count as wait functions: a channel's receive, `await`, a `Completion`, the reply of an actor, the wait for a socket (a
read or an accept of `Net`, `Http`) - and `Process.WaitForExit`, `IO.FileWatcher.WaitForChanges` wait with loops and `Sleep`. The host callbacks are
the lambdas a library calls from a thread of its own (the handlers of `IO.FileWatcher`) and the services of the libraries (the cycles of a started
`WindowManager`).
No safe point for the queue: a call (of a function, method, constructor, lambda), a return, a native function (`print`, `Window.Tick`, a device read, a native of
a package such as `IO.Directory.Exists`), a single statement.
`leave`/`terminate` of other threads and the exceptions of fire threads (`catch threads`) still act at a call too. Inside a **destructor**, a running **job** or **host
callback** (each runs for itself: the next one never starts inside it) and a `catch threads`/`catch terminate` handler the queue is not processed automatically; inside a
property, an operator, a lambda called by a library function (`Where`, `Sort`) or an actor's message it is (their loops and `Sleep` are safe points as usual). `sync globals`
always processes everything that is queued and returns how many entries that were. The mode applies to whoever posted the entry (the main program itself, a fire thread, a host
thread). Several directives: the last one counts. Precedence (as for `#floatwidth`): `--global-jobs` on the command line, then the project's `globalJobs`, then `#globaljobs`/
`#nosync` in the source, then `"globalJobs"` in fire.native.json (a native build), then `safepoints`. An unknown mode is `E3160`.

**Shared devices.** If a script runs in the editor, its serial devices are those of the editor's common manager (`DeviceManager.IsShared()`): devices and open connections survive the run, several scripts one after the other work with
the same devices. A script can destroy neither the manager nor a shared device (there is no function for it; `DeviceManager.Dispose()` has no effect on a shared manager, only the owner tears it down via `Shutdown()`).
A standalone program (or `forge run`) gets an own, non-shared manager with the built-in drivers, which is released (devices disconnected) after the run. Receive hooks of a run are released at the end.

**Default device.** The host sets `DeviceManager.DefaultIdentifier`; in the editor by right-click in the device tree ("Set as Default Device") or via the selection in the toolbar (kept across restarts).

**Packet trace.** The manager attaches to `IDevice.OnRawDataSent`/`OnRawDataReceived` and reports every packet via `DeviceManager.PacketCaptured` (`PacketRecord`: time, device, direction, bytes) - no matter whether the script or the host sent it.
`PacketLog` stores logs as a text file `.fplog` (header line `# fire-packetlog 1`, one line per packet: UTC time, `H2D`/`D2H`, identifier, hex bytes, separated by tabs; lossless).

### 8.17 Documentation comments (`///`)

Lines that start with `///` directly above a **class, interface, field, property or method** document it (constructors included). The editor shows the text as a tooltip when the symbol is selected in the completion list, when the caret rests on its name, and when the mouse hovers over it. For the compiler they are ordinary comments.

```
/// A circle with a radius.
class Circle {
    /// The radius, in millimeters.
    float radius

    /// <summary>Scales the circle.</summary>
    /// <param name="factor">What the radius is multiplied by.</param>
    /// <returns>The new radius.</returns>
    float Scale(float factor) {
        this.radius = this.radius * factor
        return this.radius
    }
}
```

- While you type the arguments of a call, the tooltip stays visible until the closing `)`. After `new Foo(` it shows the documentation of the constructor (the overload whose parameter count fits the arguments typed so far).
- The `///` lines must be contiguous and directly above the declaration - a blank line or an ordinary `//` comment in between means "no documentation".
- Plain text is the summary: the lines of a paragraph are joined, a blank line starts a new paragraph.
- Like in Visual Studio, the XML-style tags `<summary>`, `<param name="...">`, `<returns>` and `<remarks>` are recognized (also `<c>`, `<para>` and `<see cref="..."/>`, which are shown as plain text); other tags are dropped and the entities `&lt; &gt; &amp; &quot; &apos;` are resolved.
- Declarations in files pulled in with `#include` are not covered (the editor only looks at the document itself and the built-in libraries).

### 8.18 Imports of packages (`ember`)

Besides the libraries of the compiler, `#import "name"` also finds the imports of **installed packages**: a package (`.fpk`, a zip with a `package.json`) brings a prelude in fire
and/or natives as C or C++ source for the native backend, and is installed for the machine with the package manager `ember` (also in the editor). An unknown import is an error
that points to `ember`. The natives of a package are C or C++ ([Writing the natives of a package (C or C++) and connecting them to the prelude](../packages/natives.md)): a native build puts the source into the generated file, the virtual machine calls a shared library that the compiler builds from it for the machine. See [Packages and ember](../packages/README.md).

### 8.19 Random numbers (`#import "random"`)

`PseudoRandom` is a pseudo random number generator written in fire (the package `fire-random`, no natives): xoshiro128** with four 32-bit words computed in `int[64]`, so the same seed gives the
same numbers in the virtual machine, in a native build, on every platform and with every `#intwidth` (`Next()`, `NextUInt32()` and `NextInt()` give an `int[64]`, `Next(max)` an `int`). It brings `time` along: `new PseudoRandom()` starts from the clock (`DateTime.UtcNow.Ticks`; two generators made within the same
100 ns tick get the same sequence - give them seeds then), `new PseudoRandom(seed)` from a number.

- `Next()`: 0 .. 2147483646 (like .NET); `Next(max)`: 0 .. max - 1 (any `max` above 0, also above 2^32); `Next(min, max)`: min .. max - 1. The values are unbiased (no modulo skew). A `max` that is not above 0 (or `max <= min`) throws `RandomException`.
- `NextUInt32()`: 32 random bits (0 .. 4294967295); `NextInt()`: any `int` (63 bits and the sign); `NextFloat()`: 0.0 up to (not including) 1.0 with 53 random bits; `NextBool()`.
- `Pick(list)`: a random element (`undefined` for an empty list); `Shuffle(list)`: mixes the list in place (Fisher-Yates) and returns it; `Seed(seed)` starts the sequence again.

Not for secrets: the sequence can be predicted from a few outputs.

### 8.19a JSON (`#import "json"`)

`Json.Serialize(value[, options])` writes objects, arrays, lists, numbers (with their units), strings, chars and buffers as JSON; `Json.Deserialize<T>(text)` (or
`Json.Deserialize(text, "TypeName")`) reads them back without running constructors and calls `OnDeserialized()` afterwards; `Json.Parse(text)` reads JSON without
classes into `JsonObject`s. Shared objects and cycles are kept with `"$id"`/`"$ref"`, the class travels as `"$type"` where the declared type does not give it, a
field can be left out (`[NonSerialized]`) or renamed (`[JsonName "x"]`). Errors are a `JsonException` with line and column or the path of the value
(`$.path[1].x`). The same text in the VM and in native builds; the details are in [JSON](../stdlib/json.md).

### 8.19b Circuit simulation (`#import "circuits"`)

The package `fire-circuits` ([Circuits](../circuits/README.md) is the reference), written in fire: `Circuits.Circuit` holds parts with ports (`Resistor`, `Capacitor`, `Inductor`,
`VoltageSource`, `SineSource`, `SquareSource`, `CurrentSource`, `Switch`, `Ground`, own parts derived from `Part`/`TwoTerminal`) and nested circuits with ports of their
own; `port.Connect(other)` joins two ports into one node. `Step()`/`Run(duration)` solve the circuit in time steps (modified nodal analysis, trapezoidal rule for `C` and
`L`). `Scope`, `Multimeter` and `Fft` measure. The first step after a change compiles the circuit into a plan that a C++ kernel of the package runs (a sparse
LU factorization with a fixed list of operations, many steps per call); parts written in fire (`StampStep`, `Commit`) step in fire around it. The package declares the units `V`, `A`, `Ohm`, `F`, `H` and `Hz` (with prefixes); every value can also be a plain number in
SI units. A circuit can be drawn instead: `circuit.Schematic` holds elements on a grid (each between two points, as in Falstad's simulator) that make the parts and connect
them by where their pins are; a `.biscuit` file (JSON) is compiled - like `.fxml` - into one class deriving from `Circuits.Circuit` with a field per named element. The package
`fire-circuits.ui` (`#import "circuits.ui"`) brings `UI.CircuitView`, the live schematic as a control of the UI library, editable unless `readOnly`.
`Circuits.Attached` is a part made of fire code (pins it reads and drives every step in `Update`); `GpioLine`, `I2cAdc`, `I2cDac`, `SpiShiftOut` and `SpiShiftIn` are
attached parts at the simulated devices of `gpio`, `i2c` and `spi` (the package imports them), and `circuit.RunAlongside()` makes a circuit run in real time next to the
program through `Simulation` of the package `devices` (every access to a simulated device first catches the simulation up with the time).

### 8.20 Network (`#import "net"`)

The package `fire-net` ([Networking](../networking/README.md) is the reference): `Net.TcpClient` (an `IO.Stream` and a `Net.IConnection`, the interface of network connections that `Tls.Stream` implements too), `Net.TcpListener`, `Net.UdpSocket` and `Net.Dns`, written in fire over C++ natives on the sockets of the platform (BSD sockets, Winsock, lwIP). It needs
`io` and `time`. Every call that waits takes a time limit; waiting polls the natives and sleeps 1 to 10 ms between the attempts, so `terminate` and the other threads work while a program waits for the network. Errors are `Net.NetException` (with a `code`) and subclasses;
the host can restrict the network with a `NetPolicy` (a refused access is a `Net.PermissionException`). A platform without a network throws `NetException` (code 9).

### 8.21 HTTP (`#import "http"`)

The package `fire-http` ([Networking](../networking/README.md) is the reference): `Http.Client` (GET/POST/..., redirects, chunked bodies), `Http.Server` (routes, one connection after the other) and the classes around them, written in fire on the `net` package.
Errors are `Http.HttpException` (with a `Code`) and the exceptions of `net`.

### 8.22 TLS (`#import "tls"`)

The package `fire-tls` ([Networking](../networking/README.md) is the reference): `Tls.Stream` (an `IO.Stream` over a `Net.TcpClient`), `Tls.Server`, `Tls.Options`; SChannel (Windows), OpenSSL or mbedTLS underneath. `#import "http"` brings it along for `https://`. Errors are
`Tls.TlsException` and `Tls.CertificateException` (both `Net.NetException`s).

### 8.23 GPIO (`#import "gpio"`)

The package `fire-gpio` ([Networking](../networking/README.md) is the reference): `Gpio.Pin` (input with pull and edge events, output, read/write/toggle), `Gpio.Board` (the chips of the machine) and `Gpio.Sim` (the simulated chip `"sim"` that every platform has); the character device of Linux or
ESP-IDF underneath. It needs `time`. Nothing blocks: edges are collected and handed out by `TakeEdge`/`WaitEdge`/`Poll`. Errors are `Gpio.GpioException` (with a `Code`) and subclasses.

### 8.24 I2C (`#import "i2c"`)

The package `fire-i2c` ([Networking](../networking/README.md) is the reference): `I2c.Bus` (write, read, write-then-read with a repeated start, register helpers, probe, scan), `I2c.Board` (the buses of the machine) and `I2c.Sim` (devices on the simulated bus `"sim"` that every platform has);
`/dev/i2c-N` of Linux or the master driver of ESP-IDF underneath. Transfers are done in the call; errors are `I2c.I2cException` (with a `Code`) and subclasses, `I2c.NoAckException` when no device answers.

### 8.25 SPI (`#import "spi"`)

The package `fire-spi` ([Networking](../networking/README.md) is the reference): `Spi.Device` (a bus with one chip select: full-duplex `Transfer`, `Write`, `Read`, `WriteRead`, mode/speed/bit order), `Spi.Board` (the devices of the machine) and `Spi.Sim` (the simulated device `"sim"`: loopback or
queued answers, a log of what was sent); `/dev/spidevB.C` of Linux or the SPI master driver of ESP-IDF underneath. Transfers are done in the call; errors are `Spi.SpiException` (with a `Code`) and subclasses.

### 8.26 WiFi (`#import "wifi"`)

The package `fire-wifi` ([Networking](../networking/README.md) is the reference): `WiFi.Station` (scan, join, state, address), `WiFi.AccessPoint`, `WiFi.Board` (the radios of the machine) and `WiFi.Sim` (the simulated radio `"sim"` that every platform has); the WiFi driver of ESP-IDF underneath, "not
supported" where the operating system owns the network. It needs `time`; scanning and joining poll the natives and sleep between the questions. Errors are `WiFi.WiFiException` (with a `Code`) and subclasses (`AuthException`, `NotFoundException`, `TimeoutException`, ...).

### 8.27 Audio (`#import "audio"`)

The package `fire-audio` ([Sound](../audio/README.md) is the reference): `Audio.Output` (a sound device that plays 16 bit samples: `Write`/`Offer`, `Tone`, `Beep`, `Play(sound)`, `Drain`, `Stop`, volume), `Audio.Sound` (PCM in memory, read from a WAV file or generated), `Audio.Board` (the devices of the
machine) and `Audio.Sim` (the simulated device `"sim"` that every platform has and that records what is played). PulseAudio or ALSA (whichever is there, loaded at run time) on Linux, winmm on Windows, Audio Queue Services on macOS, Web Audio in the browser, PWM on a GPIO pin that the program chooses (`new Audio.Output(25)`) on an ESP32. It needs `time`:
`Write` and `Drain` sleep between the questions, so a program stays abortable. Errors are `Audio.AudioException` (with a `Code`) and subclasses.

### 8.28 Tracker modules (`#import "tracker"`)

The package `fire-tracker` ([Tracker modules](../audio/tracker.md) is the reference): `Tracker.Song` (a ProTracker `.mod` module with 4 to 32 channels: its score, its instruments and the state of the replayer; `Render` mixes 16 bit samples into a buffer, `ToSound` renders the whole song,
`Seek`, `Mute`, `Separation`, `Interpolate`, `Gain`, `Loop`), `Tracker.Player` (a song on an `Audio.Output`: `Pump()` feeds the output without waiting, `Play()` plays to the end) and `Tracker.Note`. The replayer and the mixer are C++ (the VM calls them through the package ABI, a native build compiles them in; both render the
same samples). It needs `audio` and `time`. Errors are `Tracker.TrackerException` (with a `Code`), `Tracker.BadFormatException` (8) and `Tracker.UnsupportedException` (6).

### 8.28b USB (`#import "usb"`)

The package `fire-usb` ([USB devices](../devices/usb.md) is the reference): `Usb.Bus` (`Available()`, `Devices()`, `Find(vendorId, productId)`), `Usb.Device` (opened by id or by vendor and product id: `Endpoints()`,
`ClaimInterface`, control transfers `Control`/`ControlIn`/`ControlOut`, `BulkRead`/`BulkWrite`, `InterruptRead`/`InterruptWrite`, `ClearHalt`, `Close`) and `Usb.UsbStream` (the bulk endpoints of an interface as an
`IO.Stream`: `device.OpenStream()`). libusb-1.0 (loaded at run time) on Linux and macOS, WinUSB on Windows; every platform has the simulated loopback device `"sim"`. Transfers wait in slices of 20 ms, so a
program stays abortable. Errors are `Usb.UsbException` (with a `code`) and subclasses (`TimeoutException`, `StallException`, `NotFoundException`, ...).

### 8.28a Fonts for text at pixel positions (`#import "graphics"`)

`Renderer.DrawText(x, y, text, foreground, background = undefined, font = undefined, size = 0)` draws in the console font of the renderer (the built-in 8x14 or 8x8 bitmap font) or, given a `Font`, in one of the built-in
bitmap fonts (`"8x8"`, `"8x14"`/`"14x8"`, `"8x16"`) or in a TrueType font, `size` pixels high (a bitmap font without a size: its own; the console font in another size is drawn from the built-in one that fits best). `Fonts.Get(name)` finds a font by name - the built-in ones, then the ones added with `Fonts.Add(new Resource("x.ttf"), alias = "")` (by alias,
file name, family or full name), then the fonts installed on the system (the font folders and `FIRE_FONT_DIRS`), otherwise the console font; `Fonts.Has`, `Fonts.FromBytes`, `Font.Name/IsBitmap/Release`, `Renderer.TextWidth/TextHeight/TextAscent`.
The glyphs are rasterised by libschrift (ported to C, `packages/graphics/native/fire_gfx_ttf.h`: the same pixels in the VM and natively). Every `UI.Element` has `Font` and `FontSize` (inherited, then `theme.font`/`theme.fontSize`). Reference: [Fonts: bitmap and TrueType text](../graphics/fonts.md).

### 8.28b 3D scenes (`#import "scene3d"`)

The package `fire-scene3d` ([3D scenes](../graphics/3d.md) is the reference; it needs `graphics`): a `Scene` holds `Object`s (from `Template.Box/Sphere/Cylinder/Cone/Plane`, from a `Model` or OBJ text, or empty with `AddTriangle`), `Camera`s, `Light`s and `Texture`s, each with an optional key (`scene.Add(item, "key")`, `scene.Get("key")`; the lists are `Objects`, `Cameras`, `Lights`, `Textures`). A `Camera` is made for a framebuffer (`new Camera(fb)`), has a position, a rotation (`LookAt`), a field of view, and `Render()` draws the scene into the framebuffer. Lengths take a unit of length (`1m`, `20cm`, `3mm`), angles `deg` or `rad`; a plain number is a `Scene3DException`. An object has a position, an anchor (the point of the object that sits at the position), a rotation, and outer dimensions `Width`/`Height`/`Depth` that set the scale of an axis; its look is a colour or a `Texture` (with its own size, position and rotation on the object) and a `Material`. The renderer is software (C, a perspective camera, a depth buffer, per-pixel Blinn-Phong lighting): the VM and a native build give the same pixels. `scene.Renderer = RenderMode.Hardware` lets the GPU draw instead (Vulkan, loaded at run time; without a GPU the software renderer draws, `camera.LastRenderer` says who did); `camera.DirectDrawing = true` puts its pictures straight into the window that shows the framebuffer (the framebuffer becomes the overlay).

### 8.29 Projects and solutions

A program can be given to the compiler as a **project** (`name.fireproj`, JSON) or a **solution** (`name.firesln`) instead of a list of files ([Projects and solutions](../tools/projects.md) is the reference). A project names its files (default: all `*.fire` of its
folder), its type (`exe`, or `library` without an entry point - a statement at the top level is an error), its build settings, and its references (projects of the solution, installed packages). A reference makes a library available;
`#import "Name"` in the source turns it on, exactly as for a package, and the library's files are processed before the files of the project. The files of a project are part of the program without an `#include` (UI markup files, `.fxml`, as the script generated from them); an `#include` of such a file adds nothing. A project may have C++ natives in its folder `native/`: each `inline Value name(Value ...)` there is the native function `__name`, built like the natives of a package. A library is packed with `fire build Core.fireproj` into an ordinary `.fpk`.
Build settings are taken from the project first, then from the solution, then from the tags in the source (`#debug`, `#name "..."`, `#floatwidth 32`, `#noconsole`, ...), then the defaults; `#if` symbols of all levels are added up; options on the command line go before the project.
