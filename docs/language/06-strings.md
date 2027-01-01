# Strings and characters

A `string` is an **immutable** text of 16-bit characters; a `char` is one such character. Strings are values: assigning one copies it, and no method changes
a string - every method returns a new one.

## Literals

```fire
string s = "Hello"
char c = 'H'
print("Quote: \"x\", tab:\there")
print("line1\nline2")
```

Escapes in `"..."` and `'...'`: `\n` (new line), `\r`, `\t`, `\0`, `\\`, `\"`, `\'` (see [Basics](01-basics.md#literals)).

## Joining

`+` joins texts. As soon as one side is a `string`, the other side is converted to text - from left to right:

```fire
print("abc" + 1 + 2)    // abc12
print(1 + 2 + "abc")    // 3abc - 1 + 2 is calculated first
var n = 5
string msg = "n = " + n
msg += "!"
print(msg)
```

Every value can be converted: numbers (with their unit: `"" + 5mm` is `"5mm"`), `bool` (`True`/`False`), `char`, `undefined`, objects (their
`ToString()` if the class has one).

**`ToString()`** gives that text as a method: every value has it - `5.ToString()` is `"5"`, `5m.ToString()` `"5m"`, `Color.Blue.ToString()`
`"Blue"`, `true.ToString()` `"True"`, `[1, 2].ToString()` `"<array>"`, `"x".ToString()` the string itself - and every object (its class's own
`ToString()`, otherwise `"<object Name>"`, a frozen object too). `x.ToString()` and `"" + x` give the same text; only a byte buffer differs:
`buffer.ToString()` is its bytes as characters, `"" + buffer` is `<buffer n bytes>`. `undefined` has no methods (`"" + undefined` is `"undefined"`).
A value that goes into a `string` declaration becomes this text (see [Types](02-types.md#string-holds-a-text)): `string s = 5` holds `"5"`.

`+=` in a loop copies the whole text every time. For many pieces, collect them and join them once: `separator.Join(items)` joins the elements of
a `List` or an array (each converted like `"" + x`), and a `StringBuilder` collects pieces with `Append`:

```fire
print(", ".Join([1, 2, 3]))         // 1, 2, 3
var sb = new StringBuilder()
for (int i = 0; i < 5; i++) { sb.Append(i) }
sb.AppendLine("!")
sb.Append("end")
print(sb.ToString())                // 01234! and end on the next line
print(sb.Length)                    // 10
```

`StringBuilder`: `Append(value)`, `AppendLine(value)`, `Length`, `Clear()`, `ToString()`.

A `StringBuilder` keeps its text in one growing buffer of characters (it doubles when it is full): `Append` copies the characters of the value
into it - a number is written there digit by digit, without a string of its own - and `ToString()` makes the text once. `Clear()` empties it and
keeps the buffer. Use it wherever a text is built from many pieces; `"" + a + b` is fine for a few.

## Format strings: `$"..."`

A string with a leading `$` may contain `{expression}` and `{expression:format}`:

```fire
var name = "World"
print($"Hello, {name}!")
print($"{255:X} {5:B} {5:D3} {3.14159:F2} {1234.5:E2}")    // FF 101 005 3.14 1.23E+003
print($"{{braces}}")                                         // {braces}
var d = 2km
print($"{(d:m)}")                                            // 2000m
```

| Format | Meaning | For | Example |
|---|---|---|---|
| `X`, `x` | hexadecimal (upper/lower case) | `int` | `{255:X}` → `FF` |
| `B` | binary | `int` | `{5:B}` → `101` |
| `Dn` | decimal with at least `n` digits | `int` | `{5:D3}` → `005` |
| `Fn` | fixed point with `n` decimals | `int`, `float` | `{3.14159:F2}` → `3.14` |
| `En` | scientific | `int`, `float` | `{1234.5:E2}` → `1.23E+003` |

After the letter only digits may follow - the width or the number of decimals, 0 to 99. Anything else is an `ArgumentException` that names the part that
is wrong (`{x:Q9}`: "'Q' is not a format letter", `{x:X4Z}`: "'Z' is not a width or a number of decimals"), as is a letter on a value of the wrong kind
(`{3.5:X}`).

Inside the braces any expression is allowed. A `:` at the top level starts the format - a unit conversion needs parentheses: `{(d:m)}`.
`{{` and `}}` write a single brace.

## Length and characters

```fire
string s = "Hello, World"
print(s.Length)         // 12 (s.length and s.Count are the same)
print(s[0])             // H - a char
foreach (c in "abc") { print(c) }
```

`s[i]` reads a character; strings cannot be changed, so `s[i] = 'x'` is an error. A string is an `IReadOnlyList<char>` (`Count`, `[i]`,
`foreach`), so a method that takes an `IReadOnlyList<char>` or an `IEnumerable<char>` takes a string. An index outside the text throws an
`IndexOutOfBoundsException`.

## Methods of `string`

| Method | Result |
|---|---|
| `IndexOf(x)`, `IndexOf(x, start)` | first position of `x` (a string or a char), `-1` if not found |
| `LastIndexOf(x)`, `LastIndexOf(x, start)` | last position; with `start` the search goes backwards from there |
| `Substring(start)`, `Substring(start, count)` | part of the text |
| `CharAt(i)` | the same as `s[i]` |
| `Contains(x)`, `StartsWith(x)`, `EndsWith(x)` | `bool` |
| `ToUpper()`, `ToLower()` | upper/lower case |
| `Trim()`, `TrimStart()`, `TrimEnd()` | remove spaces, tabs and line breaks at the ends |
| `Replace(old, new)` | replaces every occurrence |
| `Split(separator)` | `string[]` |
| `PadLeft(width)`, `PadLeft(width, fill)`, `PadRight(...)` | fill up to a minimum width |
| `ToBytes()` | a byte buffer, one byte per character |
| `ToUnicode(n)` | a byte buffer, `n` bytes per character |
| `ToInt()`, `ToFloat()` | the number in the text, with its unit if one follows (`"5mm"`): the same as `int.Parse(text)`, `float.Parse(text)`; an `ArgumentException` if it is none. The result type is `int : any` / `float : any`: `float x : mm = "5cm".ToFloat()` converts, a parameter declared without a unit checks for a unitless value |
| `TryToInt()`, `TryToFloat()` | the number (with its unit), or `undefined` if the text is none |
| `CompareTo(other)` | `-1`, `0` or `1`: the order of the two texts (ordinal) |
| `EqualsIgnoreCase(other)`, `CompareIgnoreCase(other)` | the same without regard to case: `bool`, and `-1`, `0` or `1` (ordinal ignore-case, see below) |
| `Join(items)` | the elements of a list or an array as text, with this text between them |

Searching and comparing are **ordinal**: case matters, there is no culture - except in `EqualsIgnoreCase` and `CompareIgnoreCase`.

```fire
string s = "Hello, World, again"
print(s.IndexOf("o"))           // 4
print(s.IndexOf('o', 5))        // 8
print(s.LastIndexOf(","))       // 12
print(s.Substring(7, 5))        // World
print(s.Substring(14))          // again
print(s.Contains("World"))      // True
print("  x  ".Trim() + "|")     // x|
print("a-b-c".Replace("-", "+"))
foreach (part in "a,b,c".Split(",")) { print(part) }
print("7".PadLeft(3, '0'))      // 007
```

### Numbers from text

`int.Parse(text)` gives the number a text is, `int.TryParse(text)` gives `undefined` when it is none; `float` and `word` have the same two:

```fire
defined int port = int.Parse("8080")
print(port + 1)                         // 8081
int count = int.TryParse("many")        // undefined
print(int.TryParse("many") ?? 0)        // 0
print(float.Parse(" 2.5 "))             // 2.5
print(word.Parse("0xFF"))               // 255
try { int.Parse("12a") } catch (ArgumentException e) { print(e.Message) }   // '12a' is not a whole number.
```

- `Parse` returns a `defined int` (`float`, `word`), of an `int` or a `float` with the unit the text names, and throws an `ArgumentException` for a text that is no number and for `undefined`; `TryParse` returns `undefined` for both.
- The whole text is the number. Allowed are spaces, tabs and line breaks at its ends, a sign, `_` between two digits, for `int` and `word` also `0x` and `0b`, for `float` a fraction and an exponent (`.5`, `5.`, `1e3`).
- No number: anything behind it but a unit (below), a comma (`"1,5"`), a number that does not fit the type (`"9223372036854775808"`, `"-1"` as a `word`, `"1e999"`). The language of the machine plays no part.
- They are functions like others and go where a lambda is wanted: `int lambda<string> read = int.Parse`.

The methods of a text do the same: `text.ToInt()` is `int.Parse(text)`, `text.ToFloat()` is `float.Parse(text)`, `text.TryToInt()` and `text.TryToFloat()`
are the two `TryParse`.

A **unit** may follow the number of an `int` or a `float` (a `word` has none); the result carries it (see [Units](05-units.md)):

- a unit of fire, also with a prefix (`"5mm"`, `"2 l"`, `"3hl"`), or a unit the program declares, by its symbol or its name, a `prefixed` one also
  with a prefix (`"5in"`, `"2 Inch"`, `"3mV"`, `"1013 hPa"`);
- a combination of them with `*`, `/` and powers `^n`, as in a declaration (`"2.5 km/h"`, `"9.81m/s^2"`, `"4 m^-1"`); a unit with an offset or
  conversion functions (`C`, `dB`) only alone;
- spaces between the number and the unit are allowed (`"5 mm"`), not inside the unit (`"5 m s"` is no number);
- an unknown word is no unit here: `"5apples"` and `"12a"` are no numbers (a literal `5apples` makes an own unit, a text does not);
- a text that is a number as a whole stays that number: `"0x1F".ToInt()` is `31`, not `0x1` with the unit `F`.

```fire
print("42".ToInt() + 1)             // 43
print(" -17 ".ToInt())              // -17
print("0xFF".ToInt())               // 255
print("2.5".ToFloat() * 2)          // 5
print("abc".TryToInt())             // undefined
try { "12a".ToInt() } catch (ArgumentException e) { print(e.Message) }   // '12a' is not a whole number.
print("5mm".ToFloat() + 1cm)        // 15mm
int:cm width = int.Parse("50 mm")   // converted: 5cm
print(width)
int count = 1
try { count = int.Parse("5mm") } catch (UnitMismatchException e) { print(e.Message) }   // Expected unit 'unitless', got: mm.
print("2.5 km/h".ToFloat())         // 2.5km/h
print("3 l".ToInt():ml)             // 3000ml
print("5apples".TryToFloat())       // undefined
```


## Methods of `char`

| Method | Result |
|---|---|
| `IsDigit()`, `IsLetter()`, `IsLetterOrDigit()`, `IsWhiteSpace()`, `IsUpper()`, `IsLower()` | `bool` |
| `ToUpper()`, `ToLower()` | `char` |
| `ToInt()` | the number of the character (`'A'.ToInt()` is `65`) |
| `ToString()` | a string with this character |
| `ToByte()`, `ToUnicode(n)` | as byte / as byte buffer |

`int.ToChar()` goes the other way: `66.ToChar()` is `'B'`.

```fire
print('a'.IsLetter())       // True
print('A'.ToLower())        // a
print('A'.ToInt())          // 65
print(66.ToChar())          // B
print('a' < 'b')            // True - characters can be compared
```

## Comparing

`==` and `!=` compare texts character by character. `<`, `>`, `<=`, `>=` and `CompareTo` order texts **ordinally** - by the codes of their
characters, so `"Z" < "a"` (upper case comes first) and `"abc" < "abd"`; a shorter text that is the start of a longer one comes first.

```fire
print("apple" < "banana")           // True
print("b".CompareTo("a"))           // 1
```

`EqualsIgnoreCase` and `CompareIgnoreCase` compare without regard to case, **ordinal** as well (C#'s `StringComparison.OrdinalIgnoreCase`): every
character is taken as its upper case (`ToUpper()` of the one character, the letters of ASCII, Latin-1, Greek and Cyrillic) and then
compared by its code - no culture, and no character becomes two (`"straße"` is not `"STRASSE"`). So `"a_"` comes after `"aB"` (`_` is 95, `B` 66).
`EqualsIgnoreCase(undefined)` is `false`; `CompareIgnoreCase(undefined)` is an `ArgumentException`, like `CompareTo`.

```fire
print("Hello".EqualsIgnoreCase("hELLO"))        // True
print("apple".CompareIgnoreCase("BANANA"))      // -1 (CompareTo gives 1: 'a' comes after 'B')
var names = new List<string>(["delta", "Alpha", "charlie", "Bravo"])
names.Sort((x, y) => x.CompareIgnoreCase(y))    // Alpha, Bravo, charlie, delta
```

## Bytes and text

`ToBytes()` turns a text into a byte buffer (one byte per character), `buffer.ToString()` back. `ToUnicode(2)` uses two bytes per character and
`buffer.ToUnicode()` reads them back. See [Arrays and lists](07-arrays-and-lists.md#byte-buffers).

```fire
var buf = "Hi".ToBytes()
print(buf.length)           // 2
print(buf[0])               // 72
print(buf.ToString())       // Hi
```

## Your own string methods

`class extends string { ... }` adds methods to every string (see [Extensions](11-extensions.md)):

```fire
class extends string {
    public string Shout() { return this.ToUpper() + "!" }
}
print("hello".Shout())      // HELLO!
```

## Exercises

1. Count the vowels of a text with `foreach` and `Contains`.
2. Reverse a string (build a new one from the last character to the first).
3. Split `"3,5,8"` with `Split` and print every part padded to width 4 with `PadLeft`.
4. Print a table of the numbers 0 to 15 in decimal, hexadecimal and binary with a format string.
5. Write `class extends string` with a method `bool IsPalindrome()`.
