# Frozen arrays (`frozen int xs[]`)

**Status: decided on 1 January 2027 (section 9), not built yet.** The word was `record` before; the owner chose `frozen` for classes and arrays. The owner asked for it on 01.01.2027 ([DECISIONS](../DECISIONS.md): "immutables standen ja eigentlich noch als todo auf der
liste. wenn wir da schon einen ansatz haben, ist das ja ein guter startpunkt"). The start is the [frozen class](../language/08-classes.md#frozen-objects); this page adds the arrays it lacks.

## 1. Today (tried 01.01.2027, VM)

| What | Today |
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
foreach (int p in primes) { print(p) }
primes[0] = 9                           // error: an unchangeable array

frozen Polygon {
    public string Name
    public frozen float Xs[]
    construct(string name, frozen float xs[]) { this.Name = name; this.Xs = take xs }
}
```

- The word is the one of a frozen class, with the same meaning in both places. It stays a word only in front of a type: a variable may be called `frozen`. `frozen int xs[]` and `frozen P ps[]` are syntax errors
  today, so no program changes. (`frozen Pair<int> ps[]` begins like the declaration of a generic frozen class; the parser looks past the `>`: a name follows there, `{` or `:` does not.)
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
| A list | `copy!frozen int[] list` - new: today a typed copy takes an array or a buffer only (`TC050`) | one copy |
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
- **Extensions:** a `class extends T[]` does not apply, its methods could write; one of `IEnumerable<T>` does.
- **Natives and `unsafe`:** natives that write into an array (sorting, moving, reading into a buffer) refuse it. A pointer to its data is not given out for writing.

## 6. Equality, copies, owners, threads

- `==` and the hash go by length and elements, elements compared as the fields of a frozen object are. The declared type does not count: a `frozen Circle[]` equals a `frozen Shape[]` with the same circles.
- `copy` and `flat` make an equal array. Copying an object that holds one copies the array with it, as today for a frozen object.
- **Owners stay as they are.** An unchangeable array belongs to an owner like every array and every frozen object: who keeps it takes it (`this.Xs = take xs`), otherwise it dies with its scope and the next access is the
  `DestroyedException`. Values without an owner, like strings, would be more comfortable, but they would have to come for frozen objects at the same time. That is a topic of its own.
- **Threads:** `fire taking xs` copies as today. Nobody can write, so sharing would be free of races, but the array could still be destroyed by its owner while the thread reads. This gain too depends on the owners.

## 7. How it would be built

- **Run time:** one flag on the array (`ArrTyped`) and one on the buffer. A store into a declared `int a[]` needs **no new check**: a `frozen int[]` never gets into such a declaration, and the check of the element type at its
  border sees the flag. Only stores that do not know the array type (`any`, an array without an element type) look at it, where they look at the element type already.
- **Type checker:** "unchangeable" becomes a part of the array type; the relation of [TYPING](TYPING.md) gets the rules of section 5; `TC027` allows the new type; one new error for a store into an element.
- **VM:** the flag in the element type of the bytecode, with a new feature level. VM and native behave the same.
- **Around it:** parser, formatter, completion and hover, the grammar for highlighting, JSON (reads and writes such a field like an array), documentation.
- **Later, on its own:** an unchangeable array made of constants could stay in flash on an ESP32 instead of being built in RAM: nothing ever writes to it, and `ArrTyped` already tells data it has to free from data it does not.

Order: (1) parser and type checker, (2) VM and native with literals and `copy!`, (3) fields of frozen classes, equality and hash, (4) buffers (`frozen byte data[]`), lists as the source of a copy, JSON, (5) tools and documentation,
(6) flash, after a measurement.

## 8. Lists and dictionaries

**No unchangeable `List<T>`.** A list is an array that grows; one that does not grow is the array of this page, and `copy!frozen int[] list` makes it. A second list type would double every method signature without allowing
anything new.

An unchangeable `Dictionary` would be new (a fixed table of names, compared by content). Nothing has asked for it so far; it can follow with the same word.

## 9. Decided by the owner, 01.01.2027

1. **The word** is `frozen`, for arrays and for classes (`frozen Point { ... }`, before: `record`) - clearer than a second meaning of `record`.
2. **`readonly int xs[]`** stays as it is and protects the variable only.
3. **Objects of ordinary classes** are no elements (section 3).
4. **Lists** get no type of their own (section 8).
