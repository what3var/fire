# Extensions: `class extends`

`class extends Name { ... }` adds members to a class that already exists - also to classes of the standard library and to the base types. It creates
no new class and no inheritance: the members become part of `Name`, as if they had been written there.

## Extending a class

```fire
class Animal {
    string name
    construct(string name) { this.name = name }
}

class extends Animal {
    public int Age
    public string Describe() { return this.name + " (" + this.Age + ")" }
}

var a = new Animal("Tom")
a.Age = 3
print(a.Describe())         // Tom (3)
```

- Fields, methods and properties can be added.
- The class must exist in the program (or its standard library). Several `class extends` blocks for the same class are merged, also from other files.
- A member that the class already has with the same name and number of parameters is a duplicate definition, not a replacement.
- A generic class is extended with names for its type parameters: `class extends List<T> { T Last() { return this[this.Count - 1] } }`. The names
  are the extension's own (`class extends List<E>` is the same), as many as the class has; `class extends List { ... }` is an error that shows the form.
- A class of another namespace is named in full or found through the current namespace and `#using`: `class extends Api.Device { ... }`.
- In a fire plugin ([Native code](18-native-code.md#fire-plugins)) an extension of a class of a library or of a base type may add methods and properties
  with bodies only (no fields, constructors or operators): the objects are made by the program that loads the plugin.

## Extending base types

`string`, `char`, `int`, `float`, `bool` and arrays (`T[]`) can get methods too. Inside them `this` is the value itself.

```fire
class extends string {
    public string Shout() { return this.ToUpper() + "!" }
    public bool IsBlank() { return this.Trim().Length == 0 }
}
class extends int {
    public bool IsEven() { return this % 2 == 0 }
}
class extends char {
    public bool IsVowel() { return "aeiou".Contains(this) }
}
class extends T[] {
    public T Last() { return this[this.length - 1] }
    public int Hits(bool lambda<T> pred) {
        int n = 0
        foreach (x in this) { if (pred(x)) { n++ } }
        return n
    }
}

print("hello".Shout())      // HELLO!
print("   ".IsBlank())      // True
print(21.IsEven())          // False
print('e'.IsVowel())        // True
int nums[] = [1, 2, 3]
print(nums.Last())                      // 3
print(nums.Hits((int n) => n > 1))      // 2 - `T` is `int` here
string names[] = ["Ann", "Bo"]
print(names.Hits((string s) => s.Length == 2))   // 1 - and `string` here
```

Rules for base types:

- **Only instance methods**: a value has no place for fields, so fields, properties, constructors, `static` methods and operators are a compile error.
- **Arrays: `class extends T[]`.** The extension is for every array, and `T` names the element type of the array a method is called on - the
  name is free (`class extends E[]`). Inside the block `this` is a `T[]`, an element a `T`, and the methods use `T` in their parameters and results
  (`bool lambda<T> pred`, `T First()`, `List<T> ToList()`), like the methods of `class extends List<T>`. On an `int[]` `T` is `int`, on a `Dog[]`
  `Dog`, on an array of arrays the type of the inner arrays (`int[]` on an `int[][]`: `grid.Where((int row[]) => row.length > 1)`), on a
  `List<int>[]` `List<int>`; on an array without an element type (`any a[]`) it is `any`. A value that is only known as `any` binds `T` at run time,
  from the element type the array carries. There is one extension of arrays: `class extends int[]` (only the arrays of ints) does not exist, and the
  old spelling `class extends array` is an error that shows the new one.
- A method for arrays can ask something of the element type: `public float Total() where T is of float { ... }`. `[1.5, 2.5].Total()` runs, the call on
  a `string[]` is a compile error (`E4013`); on an `any[]` it is not checked.
- `byte` is an `int` at run time: extend `int`. A buffer (`byte b[]`, `word w[]`) has the methods of `class extends T[]` too, with `T` = `byte`
  or `word`.
- The methods of strings and characters of the standard library (`ToUpper`, `Split`, ...) are such extensions themselves, and `#import "linq"` adds
  its queries by extending `IEnumerable<T>` (below).

## Extending interfaces

`class extends IEnumerable<T>` gives a method to everything that implements the interface: a `List`, a `Dictionary`, a `HashSet`, an array, a string,
your own classes - and to a variable declared as the interface.

```fire
class extends IEnumerable<T> {
    public T Middle() {
        var all = new List<T>()
        foreach (x in this) { all.Add(x) }
        return all[all.Count / 2]
    }
}

class Countdown : IEnumerable<int> {
    List<int> left = new List<int>()
    construct(int from) { for (int i = from; i > 0; i--) { this.left.Add(i) } }
    public IEnumerator<int> GetEnumerator() { return this.left.GetEnumerator() }
}

print([1, 5, 9].Middle())           // 5
print("abc".Middle())               // b
print(new Countdown(3).Middle())    // 2
```

- `T` is what the class gives for it: `int` for a `Countdown`, `char` for a string, `KeyValuePair<K, V>` for a `Dictionary<K, V>`.
- Interfaces of your program work the same way: `class extends IShape { public bool IsBigger(IShape o) { return this.Area() > o.Area() } }`. The
  methods use what the interface declares (and other extension methods of it).
- Only instance methods are allowed. A method the class has itself (same name, same number of arguments) comes first; no `override` is needed. Its result fits the one
  of the extension (`TC041`, as for an override).
- The operators of [linq](19-standard-library.md) are such a block: `#import "linq"` and every sequence has `Where`, `Select`, `OrderBy`, ...

## When to use it

- To add helpers to classes you cannot or do not want to change (the standard library, a package).
- To split a large class over several files.
- To give base types small convenience methods (`"x".IsBlank()`, `n.IsEven()`).

For a new kind of object with its own behaviour, derive a class instead ([Classes](08-classes.md#inheritance)).

## Exercises

1. Add `float Average()` to `int[]` (`class extends int[]`) and call it on `[2, 4, 9]`.
2. Add `string Repeat(int n)` to `string`.
3. Add a method `Reverse()` to every list (`class extends List<T>`) that reverses the list in place.
4. Try to add a field to `int` - read the error message.
