# Conditions of type parameters (`where`): what is open

**Status: built, 23 December 2026.** What a condition means, where the type checker compares it and what the run time checks: [SPEC](SPEC.md) 5.8 and
5.5.1. The questions and the owner's answers: [DECISIONS](../DECISIONS.md), "Nachtrag 23.12.2026: Bedingungen von Typparametern (`where`), die
offenen Punkte". An `int` does not satisfy `is of float` - decided, it stays so; who wants both writes `where T is of float, is of int`.

What is left is small, and nothing of it is planned:

- **A type parameter no argument shows.** `any f = ...; f.Make()` of `T Make<T>() where T is of Animal`: a direct call without type arguments cannot
  know `T` either; through `any` nothing says what it is, so nothing is checked. `f.Make<string>()` is.
- **A type parameter that shows only in a lambda type or deeper inside a type argument** (`R lambda<T> f`, `List<List<T>> l`): the run time does not look
  there, and the cast (`TC002`) is not asked for a lambda.
- **`where B is of A` with an `A` only a value shows.** `f.Two(dog, cat)` through `any` passes: the `Dog` value may have been meant as an `Animal`, and then
  the `Cat` fits. An `A` that a `List<A>`, an `A a[]` or a written type argument shows is compared.
- **The width of a single number.** A value does not carry it: `is of int[8]` for a `T x` that came as `any` asks whether the number fits 8 bits.
- **A `ref` parameter is asked at run time only.** `ref T x` with a condition: the run time looks at what it refers to; a variable of type `any` for it is no
  `TC002`, because a cast is no variable. Built on the same day after the list above was written: this check, the check that a `T v[]` parameter gets an array
  of its type argument (`f.Total<float>(["Ann"])` through `any`), and `TC002` for an `any[]` or a `List<any>` where the elements have a condition - a cast for
  the array (`a!float[]`), a copy for the list (`copy!List<float> l`: no cast makes one of a `List<any>`).
