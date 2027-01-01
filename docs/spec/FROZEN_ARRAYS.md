# Frozen arrays (`frozen int xs[]`)

**Status: built on 1 January 2027** (`frozen int xs[]` in the VM and natively, with type arguments, lambda types and JSON). Not built: section 10. The word was `record` before; the owner chose `frozen` for classes and arrays
([DECISIONS](../DECISIONS.md), section 9). The start was the [frozen class](../language/08-classes.md#frozen-objects); this page adds the arrays it lacked. How to use them:
[Arrays and lists](../language/07-arrays-and-lists.md#frozen-arrays).

## 1. Before (tried 01.01.2027, VM)

| What | Before |
|---|---|
| A frozen class with a field `int A[]`, `List<int> L`, `IReadOnlyList<int> L` or an object of a class | `TC027`: a frozen object holds only what does not change |
| `readonly int xs[] = [1, 2]`, then `xs[0] = 9` | works: `readonly` protects the variable, not the elements |
| `IReadOnlyList<int> ro = a`, then `any back = ro; int w[] = back!int[]; w[0] = 9` | works: `a[0]` is 9. The interface is a view for reading, the array behind it stays writable |
| `a == b` of two arrays with the same elements | `False`: arrays compare by identity, so none is a useful key of a `Dictionary` |
| `Dog dogs[]` into `Animal all[]` | `TC001`: arrays are invariant, since a `Cat` could be stored |
| `Dog dogs[]` into `IReadOnlyList<Animal>` | works |

So reading an array of a derived class is solved already. What is missing is an array of which everybody knows that it never changes.

## 2. The rule

**`frozen` in front of an array type freezes the array: its elements are given when it is made, never change afterwards, and it is compared by its content.**

```fire outline
frozen int primes[] = [2, 3, 5, 7]
print(primes[1])                        // 3
print(primes.Length)                    // 4
foreach (p in primes) { print(p) }
primes[0] = 9                           // error TC026: the elements of a 'frozen int[]' never change

frozen Polygon {
    public string Name
    public frozen float Xs[]
    construct(string name, frozen float xs[]) { this.Name = name; this.Xs = take xs }
}
```

- The word is the one of a frozen class, with the same meaning in both places. It stays a word only in front of a type: a variable may be called `frozen`. `frozen int xs[]` and `frozen P ps[]` were syntax errors
  before, so no program changes. (`frozen Pair<int> ps[]` begins like the declaration of a generic frozen class; the parser looks past the `>`: a name follows there, `{` or `:` does not.)
- It is a type and goes wherever one goes: a variable, a field, a parameter, a return type (`frozen int[] Load()`), a type argument (`Dictionary<frozen int[], string>`), a cast (`x!frozen int[]`), a test
  (`x is of frozen int[]`).
- `defined`, widths and units stay what they are: `frozen defined int[8] xs[]`, `frozen float:m xs[]`.
- `frozen` is about the array, `readonly` about the variable: `frozen int xs[] = a` may get another array later, `readonly frozen int xs[] = [1, 2]` is a full constant.

## 3. What the elements may be

What a frozen object may hold: numbers, texts, chars, bools, enums, frozen objects, lambdas without captures, `undefined` (without `defined`) - and now unchangeable arrays. In `frozen int grid[][]` the rows are unchangeable too.

`frozen Dog dogs[]` of a **class** `Dog` is an error like `TC027`. The array would be fixed, the dogs in it would not, and comparing by content or using it as a key would break as soon as a dog changes. For objects of a class
`IReadOnlyList<Dog>` stays the answer.

A frozen class may then have a field `frozen int A[]`. `int A[]` stays `TC027`; its message names the new spelling.

## 4. Making one

| From | Spelling | Cost |
|---|---|---|
| A literal | `frozen int xs[] = [1, 2, 3]` - the target decides, as for `float g[] = [1, 2]` | none extra |
| An array | `frozen int xs[] = copy!frozen int[] a` - the typed copy of SPEC 2.4 | one copy |
| A list | `copy!frozen int[] list`; every typed copy to an array takes a list now (`copy!int[] list`) | one copy |
| Back again | `int b[] = copy!int[] xs` | one copy |

There is no silent conversion in either direction: `frozen int xs[] = a` and `int b[] = xs` are `TC001`, and the message names the copy. An array whose elements are computed is filled as an `int[]` and copied at the end.

Turning an array unchangeable **in place**, without the copy, is left out on purpose: other variables may still know the array as an `int[]`, and their writes would start to throw. It can come later if the copy shows up in a
measurement.

A changed copy has no spelling of its own in the first version: copy to an `int[]`, change it, copy back.

## 5. What fits where

- **Reading:** a `frozen T[]` is an `IReadOnlyList<T>` and an `IEnumerable<T>`. `foreach`, `Length`, indexes, `is of class` and linq work as for every array.
- **A method that takes `int a[]`** does not take a `frozen int[]`: it could write. One that only reads declares `IReadOnlyList<int>` and takes both. A loop over a million elements, run 50 times, took 0.37 to 0.40 s with
  `int[]` and 0.38 to 0.43 s with `IReadOnlyList<int>` (native, gcc, four runs), so this spelling costs little.
- **Covariance:** a `frozen Circle[]` goes where a `frozen Shape[]` is declared when `Circle` is a frozen class derived from `Shape`, and a `frozen defined int[]` where a `frozen int[]` is. That is safe because nobody can store
  anything. It holds for frozen classes only, since classes are no elements (section 3). Widths and number kinds stay exact (`frozen int[8][]` is no `frozen int[]`): the elements lie packed in memory.
- **Through `any`:** `any o = xs; o[0] = 9` is the `AccessDeniedException`, as for the field of a frozen object. `o!int[]` is the `ArgumentException`, so the way around the reader in section 1 is closed here.
- **Extensions:** a `class extends T[]` does not apply (`TC026`), its methods could write; one of `IEnumerable<T>` does. Called through `any` it runs, and its first store throws.
- **Natives:** natives that write into an array refuse it with the `AccessDeniedException`. `&xs[0]` does not exist for any array.
- **Overloads:** `F(int a[])` and `F(frozen int a[])` are two methods; the type of the argument chooses.

**As a type argument and in a lambda type** (owner, 01.01.2027: "Wichtig ist auch einwandfreie, typisierte übergabe als lambdaparameter oder typargument") a `frozen int[]` is a type of its own, at compile time and at run time:

```fire
var rows = new List<frozen int[]>()
rows.Add([1, 2])                                  // a literal becomes one
var names = new Dictionary<frozen int[], string>()
names.Add([1, 2], "pair")
frozen int key[] = [1, 2]
print(names[key])                                 // pair - found by its content
int lambda<frozen int[]> first = xs => xs[0]      // xs is a frozen int[]
print(first(rows[0]))                             // 1
any o = rows
print(o is of List<int[]>)                        // False
```

- `List<frozen int[]>` and `List<int[]>` do not fit each other (type arguments are invariant); both are an `IReadOnlyList<IReadOnlyList<int>>`. `copy!List<int[]> rows` and `copy!List<frozen int[]> plain` convert, with new rows.
- Adding an `int[]` that someone holds to a `List<frozen int[]>` is `TC002`, through `any` the `ArgumentException`.
- `T` = `frozen int[]` makes `T[]` a writable array of frozen rows: a slot takes another row, no row takes another number. Messages write it `(frozen int[])[]`; in a declaration it is reached only through `T`.
- A lambda with a parameter `frozen int xs[]` is an `int lambda<frozen int[]>` and not an `int lambda<int[]>`, and the other way round; one with a parameter `IReadOnlyList<int>` goes into both.
- `List<frozen defined int[]>`, `List<frozen int[][]>` and `List<frozen Pair<T>[]>` in a generic class work the same way.

## 6. Equality, copies, owners, threads

- `==` and the hash go by length and elements, elements compared as the fields of a frozen object are. The declared type does not count: a `frozen Circle[]` equals a `frozen Shape[]` with the same circles.
- `copy` and `flat` make an equal array. Copying an object that holds one copies the array with it, as today for a frozen object.
- **Owners stay as they are.** An unchangeable array belongs to an owner like every array and every frozen object: who keeps it takes it (`this.Xs = take xs`), otherwise it dies with its scope and the next access is the
  `DestroyedException`. Values without an owner, like strings, would be more comfortable, but they would have to come for frozen objects at the same time. That is a topic of its own.
- **Threads:** `fire taking xs` copies as today. Nobody can write, so sharing would be free of races, but the array could still be destroyed by its owner while the thread reads. This gain too depends on the owners.

## 7. How it is built

- **Run time:** one flag on the element type of the array (`TU_FROZEN` of `ArrTyped`), set once on an array nobody else knows yet. A store into a declared `int a[]` has **no new check**: a `frozen int[]` never gets into such
  a declaration. Only stores that do not know the array type (`any`, an array without an element type) look at the flag, where they look at the element type already.
- **Type checker:** `frozen` is part of the array type; `TC026` a store into an element, `TC027` an element that may change, `TC001`/`TC002` the missing copy. Parser: `E3221` to `E3226`.
- **Bytecode:** the bit `0x80` of the element code and the mark `~` in the text of a type argument (`int~[]`), feature level 26 ([BYTECODE](BYTECODE.md)).
- **`frozen` and `defined`:** a frozen array none of whose elements is `undefined` passes as a `frozen defined` one at run time: no later store can change that.
- **JSON** writes a frozen array like an array and freezes what it reads, as a field and as a type argument.

## 8. Lists and dictionaries

**No unchangeable `List<T>`.** A list is an array that grows; one that does not grow is the array of this page, and `copy!frozen int[] list` makes it. A second list type would double every method signature without allowing
anything new.

An unchangeable `Dictionary` would be new (a fixed table of names, compared by content). Nothing has asked for it so far; it can follow with the same word.

## 9. Decided by the owner, 01.01.2027

1. **The word** is `frozen`, for arrays and for classes (`frozen Point { ... }`, before: `record`) - clearer than a second meaning of `record`.
2. **`readonly int xs[]`** stays as it is and protects the variable only.
3. **Objects of ordinary classes** are no elements (section 3).
4. **Lists** get no type of their own (section 8).

## 10. Not built

- **Buffers:** `frozen byte data[]` and `frozen word data[]` are `TC027`. A buffer is raw memory that natives write into.
- **`frozen T xs[]`** with a type parameter as the element is `TC027`: `T` may be a class whose objects change. `T` itself may be a `frozen int[]`.
- **A changed copy** in one step and **freezing in place** (section 4).
- **Constants in flash** on an ESP32: an array made of constants could stay there instead of being built in RAM, since nothing ever writes to it. To be measured first.
