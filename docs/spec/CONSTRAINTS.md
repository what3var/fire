# Conditions of type parameters (`where`): what is open

**Status: built, 23 December 2026; the places inside lambda types and type arguments on 24 December 2026.** What a condition means, where the type checker compares it and what the run time checks: [SPEC](SPEC.md) 5.8 and
5.5.1. The questions and the owner's answers: [DECISIONS](../DECISIONS.md), "Nachtrag 23.12.2026: Bedingungen von Typparametern (`where`), die
offenen Punkte". An `int` does not satisfy `is of float` - decided, it stays so; who wants both writes `where T is of float, is of int`.

## Where the run time finds the type argument

A call through `any` does not name its type arguments. Where the receiver or a written type argument does not say what `T` is, the parameters do:

| the parameter | what is asked |
|---|---|
| `T x`, `ref T x` | the value |
| `T a[]`, `List<T> l` | the element type, the type argument of the object |
| `List<List<T>> l`, `Dictionary<string, List<T>> d`, `List<T[]> l`, `IEnumerable<IEnumerable<T>> s` | the type argument that stands there, however deep. A `List<any>` inside is `T` = `any`, which satisfies no condition - as a `List<any>` for a `List<T>` |
| `R lambda<T> f` | the type the lambda writes for that parameter: is there a `T` that satisfies the condition and that this lambda takes? `(Animal a) => 1` fits `where T is of Dog` (`T` is `Dog`), `(string s) => 1` does not |
| `T lambda<> f` | the type of the result: `() => new Animal()` does not fit `where T is of Dog`, because `T` would have to be `Animal` or wider |

What a lambda does not say (a parameter without a type, a result that is not known) passes, as everywhere else. At compile time the value of type `any` wants a
cast that satisfies the condition (`TC002`): `x!List<List<Dog>>`, `x!(any lambda<Dog>)`; a `List<List<any>>` wants a copy.

A direct call that writes no type arguments, of a method no parameter of which shows `T`, is a `TC002` as well: `Make()` of `T Make<T>() where T is of Animal` -
write `Make<Dog>()`.

## What is left, and why

- **A type parameter no parameter shows, through `any`.** `any f = ...; f.Make()`: nothing in the call says what `T` is, at compile time the method is not known
  either, so there is nothing to compare and no message. `f.Make<string>()` is checked.
- **`where B is of A` with an `A` only a value shows.** `f.Two(dog, cat)` through `any` passes: the `Dog` value may have been meant as an `Animal`, and then the
  `Cat` fits. Both answers are right for some `A`, so none may throw. An `A` that a `List<A>`, a `List<List<A>>`, an `A a[]` or a written type argument shows is compared.
- **The width of a single number.** A value does not carry it: `is of int[8]` for a `T x` that came as `any` asks whether the number fits 8 bits. For a lambda
  (`(int[8] x) => ...`) only the kind is compared, for the same reason: its types are carried without widths and units.
- **`T` inside the type of a lambda's parameter** (`R lambda<List<T>> f`, `R lambda<T[]> f`) and **a lambda type inside a type argument** (`List<R lambda<T>> l`): not
  looked at. A lambda carries its types as names; the call of the lambda checks its arguments.
- **A `ref` parameter is asked at run time only.** `ref T x` with a condition: the run time looks at what it refers to. A variable of type `any` for it is no `TC002`,
  because a cast is no variable; a `ref int` parameter says nothing about it either.
