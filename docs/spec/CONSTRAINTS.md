# Conditions of type parameters (`where`): what is open

**Status: proposal, for the owner to decide.** The conditions themselves are built (23 December 2026, [SPEC](SPEC.md) 5.8 and 5.5.1,
[DECISIONS](../DECISIONS.md) Nachtrag 22.12.2026 (3), point 3): compared by the type relation, checked at `new`, at a base, at the call of a generic
method and at the call of a method of `class extends T[]`. The five points below were left out on purpose; each one says what happens today, an
example and a recommendation. The examples use:

```fire
class Animal { }
class Dog : Animal { }
class Kennel<T> where T is of Animal { public T resident }
```

## 1. A declared type is not checked

```fire
Kennel<string> k = undefined        // compiles today; no object of this type can exist: `new Kennel<string>()` is E4013
```

The same holds for a parameter, a field, a return type, a cast, `is of` and a type argument (`List<Kennel<string>>`).

**Recommendation: check it, as the error `E4013`.** Such a declaration can only ever hold `undefined`; it is a mistake, and it is found at the place
where it is written instead of at the first `new`. A type parameter counts as at `new`: `Kennel<U> k` needs `where U is of Animal` around it.

## 2. `is of IEnumerable` and arrays

```fire
class Reader<T> where T is of IEnumerable { }
var a = new Reader<List<int>>()     // fine
var b = new Reader<int[]>()         // E4013 today, though an int[] is an IEnumerable<int>; `string` too
```

With type arguments the condition takes them (`where T is of IEnumerable<int>` takes `int[]`), and a method that finds `T` itself takes them too
(`static int Count<T>(T xs) where T is of IEnumerable`, called with `[1, 2]`), because the run time does. Everywhere else in the language the name
of a generic interface without type arguments is written `generic IEnumerable`; in a condition `generic` is an error today.

**Recommendation:** (a) `is of IEnumerable` and `is of IReadOnlyList` take arrays, buffers and strings at `new`, at a base and for the `T` of a
`T[]` as well - one rule everywhere. (b) A condition is written like every other type: `is of generic IEnumerable`, and the form without `generic`
becomes the error `TC045` that names it. (a) is a pure improvement; (b) breaks source code that has such a condition, so it is a question of taste.

## 3. `where` on the `T` of the class in a method of an ordinary generic class

```fire
class Bag<T> {
    public T Sum() where T is of float { ... }     // E3017 today: 'where T' does not refer to a declared type parameter
}
class extends List<T> { public T Sum() where T is of float { ... } }     // the same
```

A method of `class extends T[]` can say this since 23 December 2026.

**Recommendation: allow it**, with the same rule: the call `bag.Sum()` on a `Bag<string>` is `E4013`, a receiver whose type argument is not known is
not checked, the condition takes no part in the choice of an overload or in `override`. Without it linq can restrict `Sum()` for arrays, but not for
`List<T>` and `Query<T>`.

## 4. `int` for `is of float`

```fire
class Stats<T> where T is of float { public T Mean(T a, T b) { return (a + b) / 2 } }
var s = new Stats<int>()            // E4013 today
```

A value `3` goes into a `float` parameter, but the type `int` is no `float`: a `Stats<int>` would calculate with whole numbers, and inside a container
nothing is converted (a `List<int>` is no `List<float>`).

**Recommendation: leave it.** Who wants both writes `where T is of float, is of int`. If that is written often, a word for "a number" would be better than
an exception in the relation.

## 5. A check at run time where the type is only known as `any`

```fire
class extends T[] { public float Total() where T is of float { ... } }
any names = ["Ann"]
print(names.Total())                // runs the method; it fails somewhere inside, or not at all
```

A generic method already checks its parameters at run time (`Parameter 'a' is of type T (is of Animal), not String.`). What is not checked: the element
type of an array behind `any`, and the parts of a condition the run time does not know (`is of int[]`, the `<int>` of `is of List<int>`, `is of A`).

**Recommendation: build it for the element type of an array, when one of the points above is built.** The array carries its element type, so one test
at the start of a method that has such a condition is enough; the rest is worth it only if a program needs it. It changes the bytecode (a feature level).
