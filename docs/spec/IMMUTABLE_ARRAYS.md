# Unchangeable arrays (`record int xs[]`)

**Status: proposal of 1 January 2027, nothing of it is built. Section 9 holds the points the owner decides.** The owner asked for it on 01.01.2027 ([DECISIONS](../DECISIONS.md): "immutables standen ja eigentlich noch als todo auf der
liste. wenn wir da schon einen ansatz haben, ist das ja ein guter startpunkt"). The start is the [record](../language/08-classes.md#records); this page adds the arrays it lacks.

## 1. Today (tried 01.01.2027, VM)

| What | Today |
|---|---|
| A record with a field `int A[]`, `List<int> L`, `IReadOnlyList<int> L` or an object of a class | `TC027`: a record holds only what does not change |
| `readonly int xs[] = [1, 2]`, then `xs[0] = 9` | works: `readonly` protects the variable, not the elements |
| `IReadOnlyList<int> ro = a`, then `any back = ro; int w[] = back!int[]; w[0] = 9` | works: `a[0]` is 9. The interface is a view for reading, the array behind it stays writable |
| `a == b` of two arrays with the same elements | `False`: arrays compare by identity, so none is a useful key of a `Dictionary` |
| `Dog dogs[]` into `Animal all[]` | `TC001`: arrays are invariant, since a `Cat` could be stored |
| `Dog dogs[]` into `IReadOnlyList<Animal>` | works |

So reading an array of a derived class is solved already. What is missing is an array of which everybody knows that it never changes.

## 2. The rule

**`record` in front of an array type makes the array a record: its elements are given when it is made, never change afterwards, and it is compared by its content.**

```fire outline
record int primes[] = [2, 3, 5, 7]
print(primes[1])                        // 3
print(primes.Length)                    // 4
foreach (int p in primes) { print(p) }
primes[0] = 9                           // error: an unchangeable array

record Polygon {
    public string Name
    public record float Xs[]
    construct(string name, record float xs[]) { this.Name = name; this.Xs = take xs }
}
```

- The word is the one of the record, with the same meaning in both places. It stays a word only in front of a type: a variable may be called `record` as today. `record int xs[]` and `record P ps[]` are syntax errors
  today, so no program changes. (`record Pair<int> ps[]` begins like the declaration of a generic record; the parser looks past the `>`: a name follows there, `{` or `:` does not.)
- It is a type and goes wherever one goes: a variable, a field, a parameter, a return type (`record int[] Load()`), a type argument (`Dictionary<record int[], string>`), a cast (`x!record int[]`), a test
  (`x is of record int[]`).
- `defined`, widths and units stay what they are: `record defined int[8] xs[]`, `record float:m xs[]`.
- `record` is about the array, `readonly` about the variable: `record int xs[] = a` may get another array later, `readonly record int xs[] = [1, 2]` is a full constant.

## 3. What the elements may be

What a record may hold: numbers, texts, chars, bools, enums, records, lambdas without captures, `undefined` (without `defined`) - and now unchangeable arrays. In `record int grid[][]` the rows are unchangeable too.

`record Dog dogs[]` of a **class** `Dog` is an error like `TC027`. The array would be fixed, the dogs in it would not, and comparing by content or using it as a key would break as soon as a dog changes. For objects of a class
`IReadOnlyList<Dog>` stays the answer.

A record may then have a field `record int A[]`. `int A[]` stays `TC027`; its message names the new spelling.

## 4. Making one

| From | Spelling | Cost |
|---|---|---|
| A literal | `record int xs[] = [1, 2, 3]` - the target decides, as for `float g[] = [1, 2]` | none extra |
| An array | `record int xs[] = copy!record int[] a` - the typed copy of SPEC 2.4 | one copy |
| A list | `copy!record int[] list` - new: today a typed copy takes an array or a buffer only (`TC050`) | one copy |
| Back again | `int b[] = copy!int[] xs` | one copy |

There is no silent conversion in either direction: `record int xs[] = a` and `int b[] = xs` are `TC001`, and the message names the copy. An array whose elements are computed is filled as an `int[]` and copied at the end.

Turning an array unchangeable **in place**, without the copy, is left out on purpose: other variables may still know the array as an `int[]`, and their writes would start to throw. It can come later if the copy shows up in a
measurement.

A changed copy has no spelling of its own in the first version: copy to an `int[]`, change it, copy back.

## 5. What fits where

- **Reading:** a `record T[]` is an `IReadOnlyList<T>` and an `IEnumerable<T>`. `foreach`, `Length`, indexes, `is of class` and linq work as for every array.
- **A method that takes `int a[]`** does not take a `record int[]`: it could write. One that only reads declares `IReadOnlyList<int>` and takes both. A loop over a million elements, run 50 times, took 0.37 to 0.40 s with
  `int[]` and 0.38 to 0.43 s with `IReadOnlyList<int>` (native, gcc, four runs), so this spelling costs little.
- **Covariance:** a `record Circle[]` goes where a `record Shape[]` is declared when `Circle` is a record derived from `Shape`, and a `record defined int[]` where a `record int[]` is. That is safe because nobody can store
  anything. It holds for records only, since classes are no elements (section 3). Widths and number kinds stay exact (`record int[8][]` is no `record int[]`): the elements lie packed in memory.
- **Through `any`:** `any o = xs; o[0] = 9` is the `AccessDeniedException`, as for the field of a record. `o!int[]` is the `ArgumentException`, so the way around the reader in section 1 is closed here.
- **Extensions:** a `class extends T[]` does not apply, its methods could write; one of `IEnumerable<T>` does.
- **Natives and `unsafe`:** natives that write into an array (sorting, moving, reading into a buffer) refuse it. A pointer to its data is not given out for writing.

## 6. Equality, copies, owners, threads

- `==` and the hash go by length and elements, elements compared as the fields of a record are. The declared type does not count: a `record Circle[]` equals a `record Shape[]` with the same circles.
- `copy` and `flat` make an equal array. Copying an object that holds one copies the array with it, as today for a record.
- **Owners stay as they are.** An unchangeable array belongs to an owner like every array and every record: who keeps it takes it (`this.Xs = take xs`), otherwise it dies with its scope and the next access is the
  `DestroyedException`. Values without an owner, like strings, would be more comfortable, but they would have to come for records at the same time. That is a topic of its own.
- **Threads:** `fire taking xs` copies as today. Nobody can write, so sharing would be free of races, but the array could still be destroyed by its owner while the thread reads. This gain too depends on the owners.

## 7. How it would be built

- **Run time:** one flag on the array (`ArrTyped`) and one on the buffer. A store into a declared `int a[]` needs **no new check**: a `record int[]` never gets into such a declaration, and the check of the element type at its
  border sees the flag. Only stores that do not know the array type (`any`, an array without an element type) look at it, where they look at the element type already.
- **Type checker:** "unchangeable" becomes a part of the array type; the relation of [TYPING](TYPING.md) gets the rules of section 5; `TC027` allows the new type; one new error for a store into an element.
- **VM:** the flag in the element type of the bytecode, with a new feature level. VM and native behave the same.
- **Around it:** parser, formatter, completion and hover, the grammar for highlighting, JSON (reads and writes such a field like an array), documentation.
- **Later, on its own:** an unchangeable array made of constants could stay in flash on an ESP32 instead of being built in RAM: nothing ever writes to it, and `ArrTyped` already tells data it has to free from data it does not.

Order: (1) parser and type checker, (2) VM and native with literals and `copy!`, (3) fields of records, equality and hash, (4) buffers (`record byte data[]`), lists as the source of a copy, JSON, (5) tools and documentation,
(6) flash, after a measurement.

## 8. Lists and dictionaries

**No unchangeable `List<T>`.** A list is an array that grows; one that does not grow is the array of this page, and `copy!record int[] list` makes it. A second list type would double every method signature without allowing
anything new.

An unchangeable `Dictionary` would be new (a fixed table of names, compared by content). Nothing has asked for it so far; it can follow with the same word.

## 9. Open points for the owner

1. **The word.** Recommended: `record int xs[]`. Instead: a new word such as `frozen int xs[]` (says it more directly, but is a second word for what `record` means).
2. **`readonly int xs[]`.** Recommended: stays as it is and protects the variable only. Instead: it makes the array unchangeable too. That would be a second meaning of `readonly`, and a `readonly` field that its class fills
   later would stop working.
3. **Classes as elements.** Recommended: not allowed (section 3). Instead: allowed, with only the array fixed and compared by identity; then `record Dog[]` would also go where `record Animal[]` is declared for classes.
4. **Lists.** Recommended: no type of their own (section 8).
