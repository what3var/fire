# JSON (`#import "json"`)

`#import "json"` turns fire objects into JSON text and back. The format is plain JSON, so other programs can read and write it; a few members that start with `$`
carry what plain JSON cannot express (the class of an object, shared objects and cycles, units). The same program writes the same text in the virtual machine and in a
native build.

```fire
#import "json"

class Point {
    float x : cm
    float y : cm
    construct(float x : cm, float y : cm) { this.x = x; this.y = y }
}

class Person {
    public string Name
    public int Age
    public Person Friend
    public List<Point> Path
    [NonSerialized]
    int secret
    [JsonName "nick"]
    string nickname
    construct() { }
}

var ann = new Person()
ann.Name = "Ann"
ann.Age = 41
ann.Path = new List<Point>()
ann.Path.Add(new Point(1.5cm, 2cm))
var bob = new Person()
bob.Name = "Bob"
bob.Friend = ann
ann.Friend = bob

string text = Json.Serialize(ann)
// {"$type":"Person","$id":1,"Name":"Ann","Age":41,"Friend":{"Name":"Bob","Age":null,"Friend":{"$ref":1},"Path":null,"nick":null},
//  "Path":[{"x":1.5,"y":2.0}],"nick":null}

Person back = Json.Deserialize<Person>(text)
print(back.Friend.Friend == back)   // True: the cycle is back
```

## The API

| | |
|---|---|
| `Json.Serialize(value)` | the value as JSON text on one line |
| `Json.Serialize(value, options)` | with `JsonOptions`: `Indented` (line breaks, two spaces per level), `TypeNames` (default `true`; `false` leaves out every `"$type"`) |
| `Json.Deserialize<T>(text)` | reads the text into a value of type `T` (`Json.Deserialize<Person>(text)`, `Json.Deserialize<List<Point>>(text)`) |
| `Json.Deserialize(text, typeName)` | the same with the type given by its name (`"Person"`, `"Box<int>"`) |
| `Json.Parse(text)` | JSON without classes: objects become `JsonObject`s, arrays arrays, the rest numbers, strings, `bool` and `undefined` (`null`) |
| `Json.Parse(text, options)`, `Json.Deserialize<T>(text, options)` | with `JsonReadOptions` (below): comments and trailing commas |
| `JsonNode` | JSON as a tree, read strictly or leniently and written in a fixed format (below) |
| `JsonObject` | `Get(key)`, `Set(key, value)`, `Has(key)`, `Remove(key)`, `Keys()`, `Count` - members in the order of the text |
| `JsonException` | a text that cannot be read (with line and column: `Expected ',' or ']' in an array (line 1, column 6).`) or a value that does not fit its type (`$.Age: expected a whole number, found 1.5.`) |

`new JsonOptions(true)` is the indented form.

## JSON as a tree: `JsonNode`

`Json.Serialize` and `Json.Deserialize` map JSON to objects. For JSON written by and for other programs - configuration files, the files of a package
manager, the answers of a web API - `JsonNode` keeps the text as a tree and writes it back in a **fixed format**: the compact and the indented form of
System.Text.Json, byte for byte (ember writes its `package.json`, lock file and index with it).

```fire
#import "json"

var text = "{ // the package\n  \"name\": \"kit\", \"tags\": [\"a\", \"b\",], }"
try { JsonNode.Parse(text) } catch (JsonException e) { print(e.Message) }
// '/' stands where the name of a member in '"' or a '}' is expected (line 1, column 3).
var node = JsonNode.Parse(text, new JsonReadOptions(true))     // comments and trailing commas allowed
print(node.Get("name").AsString())                              // kit
node.Put("version", JsonNode.MakeText("1.0.0"))
print(node.ToJson())                                            // {"name":"kit","tags":["a","b"],"version":"1.0.0"}
print(node.ToJson(new JsonWriteOptions(true)))                  // (indented: two spaces, "name": value, one member per line)
```

| | |
|---|---|
| `JsonNode.Parse(text)` | strict JSON (RFC 8259, the default of System.Text.Json): a comment or a trailing comma is a `JsonException` |
| `JsonNode.Parse(text, options)` | with `JsonReadOptions`: `Comments` (`//` and `/* */`, System.Text.Json's `ReadCommentHandling.Skip`), `TrailingCommas` (`AllowTrailingCommas`), `MaxDepth` (64); `new JsonReadOptions(true)` sets both |
| `node.ToJson()` | compact: one line, no spaces (`{"a":1,"b":[true]}`) |
| `node.ToJson(options)` | with `JsonWriteOptions`: `Indented` (System.Text.Json's `WriteIndented`: a member or element per line, `"name": value`, `[]` and `{}` for empty ones), `Indent` (default two spaces), `NewLine` (default `"\n"`), `Escaping` |
| `JsonEscaping.Default` | the default encoder of System.Text.Json: `"` as `\u0022`, everything outside of ASCII and `& ' + < > `` ` `` as `\uXXXX` |
| `JsonEscaping.Relaxed` | `UnsafeRelaxedJsonEscaping`: only `"` (`\"`), `\` and the control characters are escaped |
| `node.kind` | a `JsonKind`: `Null`, `Bool`, `Number`, `String`, `Array`, `Object`, `Raw` (`IsNull`, `IsObject`, `IsArray`, `IsString`, `IsNumber`, `IsBool`) |
| `Get(key)`, `GetIgnoreCase(key)`, `Has(key)` | a member of an object (the last of several of that name, as System.Text.Json reads them), undefined when there is none |
| `Put(key, value)`, `Set(key, value)`, `Push(value)` | add a member (in order), replace or add one, add an element - the node is taken (it belongs to the tree) |
| `Count`, `At(i)`, `KeyAt(i)`, `items`, `keys` | the elements, or the members in the order of the text |
| `AsString()`, `AsInt()`, `AsFloat()`, `AsBool()`, `text` | the value (undefined for `null`, a `JsonException` for another kind); a number keeps its text (`1.50` stays `1.50`) |
| `JsonNode.MakeNull()`, `MakeBool(b)`, `MakeInt(v)`, `MakeNumber(text)`, `MakeText(s)`, `MakeArray()`, `MakeObject()`, `Strings(list)` | new nodes |
| `JsonNode.MakeRaw(json)` | a piece of JSON written as it is (`WriteRawValue`; in an indented array it follows the comma on the same line, as in System.Text.Json) |

The message of a text that cannot be read says what is wrong and where, with the line and the column counted from 1
(`',' or ']' is expected after an element (line 1, column 6).`); a column counts characters, not UTF-8 bytes.

**Lenient reading for objects:** `Json.Parse(text, options)` and `Json.Deserialize<T>(text, options)` take the same `JsonReadOptions`: the comments and trailing
commas they allow are blanked out (lines and columns stay) before the reader of the runtime runs, so its messages keep pointing at the right place. Without
options both stay strict.

## What is written

- **Objects**: a JSON object with the fields in declaration order (base class first). Static fields, lambdas and pointers are left out. Properties are not written:
  their fields are.
- **`[NonSerialized]`** before a field leaves it out; **`[JsonName "x"]`** gives it another name in the text. Reading accepts the name in any case (`"name"` for
  `Name`) when there is no exact match; members the class does not have are ignored.
- **`"$type"`** names the class where the declared type of the slot does not tell it: the root value, a field declared `any`, an object of a derived class in a slot
  of its base class, and a generic object in a slot that does not give its type arguments (`{"$type":"Box<int>","Value":42}`). `typeNames = false` never writes it;
  reading such text needs the classes from the declared types.
- **Shared objects and cycles**: an object, array or buffer that is reached more than once gets `"$id": n` where it is written out and is `{"$ref": n}` everywhere
  else - like `copy`, the graph comes back with the same sharing. It is written out at its owner when its owner is part of the text, otherwise where it occurs
  first. A shared array is `{"$id": n, "$values": [...]}`.
- **`List`** is a JSON array (`{"$type": ..., "$values": [...]}` when it needs a type or an id).
- A **`Dictionary`** is an object of its entries: `{"a": 5, "b": 6}` is what `Json.Deserialize<Dictionary<string, int>>` reads and `Json.Serialize` writes (with
  `"$type"` where the slot does not tell it), nested as deep as you like: `Dictionary<string, List<Point>>`, a list of dictionaries, a field. Every entry is
  checked against the declared type, a name that comes twice gives its last value. The names of a JSON object are texts: a dictionary with other keys (`int`, an enum), or with a key that
  starts with `$`, is `{"$entries": [[key, value], ...]}`, and an object of names read into a `Dictionary<int, ...>` is a `JsonException` that says so. A text written before
  December 2026 (the fields of the table: `keys`, `vals`, `buckets`, ...) is still read.
- **Numbers** keep their kind: an `int` is written without a point, a `float` always with a `.` or an exponent (`2.0`, `1E+30`); `NaN` and the infinities are the
  strings `"NaN"`, `"Infinity"`, `"-Infinity"`. Reading checks the width of the slot: `300` for a `byte Size` is a `JsonException` (`$.Size: expected 'byte', found 300.`),
  also for an element (`List<byte>`, `int[16] a[]`); a number for a `float[32]` is rounded to it.
- **Units**: a number in a field declared with its unit is a plain number (`"x": 1.5` for `float x : cm`); anywhere else a number with a unit is
  `{"$value": 5, "$unit": "m"}`. Reading checks the unit like an assignment to the field, the element or the type argument: `5m` becomes `500cm` in an
  `int v : cm` and in a `Box<int:cm>`; in an `int v` and a `Box<int>` it is a `JsonException` (`$.v: expected 'int', found 'int:m'.`). `: any` takes every unit.
- **`char`** is a one-character string in a field declared `char`, `{"$char": "c"}` in an untyped slot; a **buffer** (`byte data[]`) is base64 text in a field
  declared `byte[]`, `{"$buffer": "..."}` otherwise. Reading also takes a byte array written as numbers (`[1, 2, 3]`).
- An **enum** is its number. Reading takes the number or the member's name (`"Green"`; a flag enum also `"Read, Exec"`) wherever the field, the
  array or the root (`Json.Deserialize<Color>(...)`) is declared with the enum, and gives the enum value (`is of Color`); an unknown name is a
  `JsonException` (`'Pink' is no member of 'Color'`). In an `any` slot the number stays a number. The enum is the one of the running program (as a class
  is): another program in the same process with an enum of the same name - the editor, the tests - does not interfere. An actor cannot be written (a `JsonException`).
- **Classes that are not serializable**: `[NotSerializable]` before a class excludes it and every class derived from it; a package excludes all its classes with
  `"serializable": false` in its project file (the standard package `ui` does: its elements hold windows, renderers and handlers, not data). Writing an object of such a
  class, or reading one (from `"$type"` or the declared type), is an `ArgumentException` - in the VM and natively the same:
  `The class 'Secret' cannot be written to JSON: it is not serializable ([NotSerializable] on it or a base class, or "serializable": false in its package).`,
  `$.shapes[0]: the class 'UI.Label' cannot be read from JSON: ...`.

```fire
#import "json"
[NotSerializable]
class Session { int token = 42 }
class AdminSession : Session { }      // excluded as well
try { Json.Serialize(new AdminSession()) } catch (ArgumentException e) { print(e.Message) }
```

## Reading

`Json.Deserialize<T>` makes the objects without running their constructors: every field the text does not mention stays `undefined`. A `List` it makes
is an ordinary list (its inner state as after `new List<T>()`: `Add` and `Insert` work). A class with a method
`OnDeserialized()` gets it called once the whole text is read (inner objects first), so it can fill in what it computes. The objects belong to the caller
(the root to its scope, the rest to the object or array that contains them), as if the code had made them with `new`.

The class of an object comes from `"$type"`, else from the declared type of the slot. An object without either (an `any` field, `Json.Parse`) becomes a
`JsonObject`. An interface or an abstract base without `"$type"` cannot be made: `$.shape: unknown class 'IShape'.` What is read must fit the declared
type of its slot (the root, a field, an element; [TYPING](../spec/TYPING.md) phase 4): a `"$type"` of another class or list is a `JsonException`
(`$.d: expected 'Dog', found 'Cat'.`, `$.xs: expected 'List<int>', found 'List<string>'.`), and so is an object where a list or a number is declared
(`$: expected 'List<int>', found an object.`) - the VM and native builds alike. In a generic class the type parameters stand for the type arguments of the
object, however deep: a field `List<T> Items`, `List<T> Rows[]` or `Dictionary<string, List<T>> Groups` of a `Box<Dog>` is read as one of `Dog`, and so is
such a field of a base class (`class Kennel : Box<Dog>`).

## Native builds

The native backend ([Natives Backend (AOT): fire -> C](../spec/NATIVE_BACKEND.md)) has the same functions in its runtime (`fire_json.h`, C, included by the program when it uses JSON) and writes a table
of the program's classes for it. It needs exceptions in the runtime (for `JsonException`), not C++ exceptions, so it also works on boards whose compiler has them switched off.

A native build only keeps the classes the program can reach ([Natives Backend (AOT): fire -> C](../spec/NATIVE_BACKEND.md), "Größe des Programms"), and JSON adds what reading can make:

- **Writing** (`Json.Serialize`) adds nothing: the objects it writes exist, so their classes are there.
- **Reading** (`Json.Deserialize<T>`) adds the classes of the declared types: `T`, the types of its fields (transitively), and for each of them the derived classes and the
  classes of an interface - `"$type"` may name any of them. `Json.Parse` adds `JsonObject`.
- As soon as a slot without a class is read - a field declared `any` or without a type, `Json.Deserialize<any>`, `T` of a generic method, the class given as a text
  (`Json.Deserialize(text, "Box<int>")`) - every class of the program is kept.
- Classes that are not serializable are never added.

So a `"$type"` that names a class outside the declared types (a class that is no subclass of the slot's type) is `unknown class 'X'` in a native build when
the class is not kept, while the VM, which knows it, says that it does not fit (`expected 'Dog', found 'Cat'`); both refuse it (`"$type"` is data of the run: a
name in it is not kept like a literal given to reflection). The stripping levels 0-2 (`"stripping"` in
`fire.native.json`, `--stripping`, `--keep-all` for 0) keep every class.
