# Generic array extensions (`class extends T[]`)

**Status: built on 22 December 2026 (sections 2-4, 6 and the decisions of section 7), with the differences listed under "As built" below; section 5
(overload ranking by element type) was replaced by [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md), built on the same day.** The rule as it holds is SPEC 5.5.1; the text from section 1 on is the proposal as it was
decided. The owner asked for it on 21.12.2026
([DECISIONS](../DECISIONS.md), Nachtrag (5), "Nachfrage 3a": "Die Erweiterung, wie du sie beschreibst, wäre schön."). The points marked
**Open** in section 7 are for the owner to decide before it is built.

## As built (22.12.2026)

- `class extends T[]`, the error for `class extends array`, for `class extends int[]` (and `class extends Dog[]` of a type declared in the same
  file) and for `class extends T[][]`; buffers have the methods (`T` = `byte` or `word`); linq's array methods are typed
  (`Where(bool lambda<T> pred)`, `Query<T>`, `T First()`, `List<T> ToList()`); VM and native agree (`native/5650`, `5651`, `types/3208`-`3212`).
- **As section 3 since the same day (DECISIONS Nachtrag 22.12.2026 (2), the owner: "Ja, bitte. Das grid sollten wir korrigiert bekommen."):**
  arrays of arrays, of lambdas and of generic objects carry their whole element type at run time (TYPES "Arrays of arrays ... carry their whole
  element type"), so `T` is `int[]` for an `int[][]`, a lambda type for an array of lambdas and `List<int>` for a `List<int>[]` - for the type
  checker and at run time; `grid.Where((int row[]) => ...)` and `grid.Where(row => ...)` work, a result is an `int[]` (`native/5652`, `5653`,
  `types/3212`). Left as it was: a width or a unit of the numbers is no part of `T` (an `int[8] a[]` gives `int`, an `int[8] g[][]` `int[]`) -
  no type argument names a width (TYPING 4.1) -, and an array no declaration has typed (`any a[]`) gives no `T`.
- **Added:** a call on an array of a known element type types the receiver in place, like passing it to an `int a[]` parameter - otherwise an
  array literal that no declaration has typed (`var a = [1, 2]`) would bind nothing at run time while the type checker bound `int`.
- **Different from section 4:** through `any` on an array that carries no element type, a `lambda<T>` parameter is not checked at the call (the
  lambda checks what it is called with) - not the `ArgumentException` of `lambda<any>`: the same array may be an `int[][]` whose call the type
  checker has passed. A width is not kept (`int[8] a[]` gives `int`); a generic class keeps its type arguments since Nachtrag 22.12.2026 (2).
- **Different from section 3 (pre-existing):** a typed lambda that does not fit a `lambda<...>` parameter is the run time's `ArgumentException`
  at the call, not TC002 - for every method, not only these.
- **Not built here:** section 5. Overloads by the element type (`F(int[])` beside `F(string[])`) came with
  [ARRAY_OVERLOADS](ARRAY_OVERLOADS.md) (22.12.2026, SPEC 5.4.3).

- **Since 23 December 2026** linq has no `class extends T[]` of its own any more: one `class extends IEnumerable<T>` (SPEC 5.5.2) gives its methods
  to arrays, strings, Lists and every other sequence. A width is kept: `T` is `int[8]` for an `int[8] a[]`.

## 1. The problem

An extension of arrays is written `class extends array { ... }` today (SPEC 5.5.1). It applies to every array, but it cannot name the element
type: inside it, an element is `any`. So linq's array methods take `lambda<any>`:

```fire
class extends array {
    public Query<any> Where(bool lambda<any> pred) { return Linq.From(this).Where(pred) }
}
```

Since 21.12.2026 a `lambda<any>` takes only a lambda whose parameter is untyped or `any` (DECISIONS Nachtrag (4)). So code like
`int nums[] = [1, 2, 3]; nums.Where((int n) => n > 1)` is an error now. Its writer has to fall back to `(any n)` and narrow by hand, or go through
`Linq.From(nums)`. Arrays already have an element type (`int[]`, `Dog[]`, `int[8][]`), but the extension can't see it.

`List` has no such problem. `class extends List { ... }` reopens the generic class, so its methods see the class's `T`
(`Where(bool lambda<T> pred)`).

## 2. The rule

```fire
class extends T[] {
    public Query<T> Where(bool lambda<T> pred) { return Linq.From(this).Where(pred) }
    public Query<R> Select<R>(R lambda<T> fn) { return Linq.From(this).Select(fn) }
    public T First() { return Linq.From(this).First() }
}

int nums[] = [1, 2, 3]
print(nums.Where((int n) => n > 1).Count())    // 2 - 'T' is 'int', the lambda fits
Dog dogs[] = [new Dog("Rex")]
dogs.Where((Dog d) => d.Name == "Rex")          // 'T' is 'Dog'
```

- `class extends T[] { ... }` declares an extension of every array. It also declares the type parameter `T`, which stands for the
  element type of the array the method is called on. The name is free (`class extends E[]` is the same thing). Like a class's type parameter, it
  must not be the name of a known type (`class extends int[]` is no type parameter, see 7.2).
- Inside the block, `this` is of type `T[]`. An element (`this[i]`, `foreach (var x in this)`) is a `T`. The methods may use `T` in their
  parameters, their return type and their own type parameters (`Select<R>(R lambda<T> fn)`), just as the methods of `class extends List` use
  the `T` of `List`.
- The rules of SPEC 5.5.1 stay: only instance methods, no field, no property, no constructor, no `static` method, no operator.
  Several blocks are merged, also from other files and packages.

## 3. The type checker

- **Binding `T`:** at a call `a.M(...)`, `T` is the element type of `a`'s static type. For `int[]` it is `int`, for `Dog[]` it is `Dog`,
  for `int[8][]` it is `int[8]`, and for `int[][]` it is `int[]`. An array of `any` (`any[]`, a literal kept as `any[]`) binds `any`. After
  that, the call is checked like a call of a method of `List<int>` with `T` replaced. A typed lambda whose parameter is the element type fits,
  and a narrower or unrelated one is TC002 (`nums.Where((string s) => ...)`).
- **Arrays stay invariant** (SPEC 8.4). `T` is exactly the element type, and a `Dog[]` does not call the method as an `Animal[]`. A lambda
  that takes more (`(Animal a) => ...` for a `Dog[]`) fits by the parameter rule (parameters are `in`, TYPING phase 2).
- **A receiver of type `any`:** the method is looked up at run time as today (`MissingMemberException` if there is none).
- **Overloads:** `Where(bool lambda<T>)` of the array extension and a user's own `Where` of the same parameter count are a duplicate
  definition, as today.

## 4. The run time

- An array knows its element type for life (SPEC, typed arrays, decision of 13.12.2026): `new int[3]`, `new Dog[2]`, an array typed by its
  declaration. At a call through `any`, `T` is bound to that element type. An untyped array (a literal never typed by a declaration,
  `new any[3]`) binds `any`.
- The lambda checks of DECISIONS Nachtrag (5) apply unchanged: a `lambda<T>` parameter is checked against the bound `T` (the `t:` descriptor
  tokens). The check is emitted only where the type checker has not proven the lambda fits (owner, Nachtrag (5): "Da wo es bewiesen ist, sparen
  wir uns natürlich die prüfungen"). A call on a statically typed array with a fitting lambda therefore carries no run-time check. Through `any`:
  a typed `(int n)` lambda on an untyped array is the `ArgumentException` of `lambda<any>`, and on an `int[]` it passes.
- A width at run time: since 23.12.2026 a number as a type argument keeps its width (`List<byte>`, SPEC 5.4.3). An `int[8][]`'s `T` is
  `int[8]` for the type checker and for the run-time check; read as an `IEnumerable<int>` it still fits (the plain kind).

## 5. Overload ranking by element type

TYPING lists as open that the overload ranking sees an array only as "an array" (`k:array`), not by its element type. With `T[]` in signatures,
the two belong together. **Proposal:** overloads that take arrays rank them by the same relation as everything else (TYPING phase 2):
`F(int[])` and `F(string[])` are chosen by the element type, an exact element type ranks before `any[]`, and a call with an `any`-typed array
argument keeps today's run-time choice.

## 6. Migration

- `packages/linq`: `class extends array` becomes `class extends T[]`, with `lambda<T>`, `Query<T>`, `T` and `T[]` where it has `any` today
  (the same shape as its `class extends List`).
- Callers that wrote `(any n)` because of the strict `lambda<any>` (guide 07, the cases of 21.12.2026) can go back to the typed parameter.
  `Linq.From(a)` keeps working.
- **What a sum gives** (owner, 23.12.2026): `Sum()` and `Sum(fn)` of integers narrower than `int` (`byte`, `int[8]`, `int[16]`; `int[32]` where the
  program's `int` has 64 bits) - arrays, buffers, lists, queries - compute in `int` and give an `int`: `[200, 100]` as a `byte[]` is 300 (before: an
  `ArgumentException`, 300 is no `byte`). Every other element type stays: an `int[64]` sum is an `int[64]`, one of `float[32]` is computed in
  `float` and rounded to a `float[32]` once, at the end. linq marks the methods with the attribute `[__Sum]`, which only the standard packages use: the type
  checker gives the call the type (typechecker3.c, `ComputedType`), and the check of the return value lets the `int` pass (`GuardTopType` with `\x05` in front
  of its spec).
- **Units** (owner, 23.12.2026): `Sum()` and `Average()` (with a lambda too) of numbers with a unit have the unit: `[1m, 2m].Sum()` is `3m`,
  `[1m, 2m].Average()` is `1.5m`, statically too (`int m : m = [1m, 2m].Sum()` needs no cast). The sum begins with the first element, so elements of
  different dimensions are the `UnitMismatchException` of `+`. `Sum()` of an empty sequence is 0 in the unit of its type (`int a[] : m = []` gives `0m`),
  a 0 without a unit where the type is not known. `Average()` stays a `defined float`; of an empty sequence it stays the `LinqEmptyException`. The attribute is
  `[__Average]`. Not covered: a literal with several units of one dimension (`[1m, 50cm]`) has the element type `int` without a unit, and every method of linq
  refuses its elements - declare the array (`int a[] : m = [1m, 50cm]`).
- The guide (07, 12) and SPEC 5.5.1 get the new form. errors.md gets the codes for the new errors (section 7).

## 7. Open points (owner)

**Decided 21.12.2026** ([DECISIONS](../DECISIONS.md), Nachtrag (5)): (1) `class extends array` becomes an error that names `class extends T[]`;
(2) no concrete element types for now; (3) `class extends T[]` applies to buffers too (`T` = `byte`/`word`); (4) constraints on the methods
are queued together with the TYPING item "constraints compare by names"; (5) built together with point 5 of Nachtrag (6) (type arguments are
required, `class extends List<T>`). The text below is the proposal as it was asked.

1. **What becomes of `class extends array`?**
   - (a) It stays and means `class extends any[]`: the element type is not visible, and the methods see `any` as today.
   - (b) It becomes an error that names the new form (proposal: (b), since linq is its only user in the repo).
2. **Concrete element types:** should `class extends int[]` / `class extends Dog[]` also exist, an extension of only the arrays of that element
   type? It is natural with the syntax, and the type checker binds nothing. Proposal: **not in this step**. It brings overlap questions
   (`class extends Animal[]` vs. `T[]` for a `Dog[]`), and arrays are invariant, so `class extends Animal[]` would not apply to a `Dog[]`.
3. **Buffers** (`byte[]`, `word[]`): SPEC 5.5.1 says buffers cannot be extended. Should `class extends T[]` also apply to a buffer, with `T` =
   `byte` / `word` (a byte buffer already is an `IReadOnlyList<byte>`, SPEC 8.4)? Proposal: **yes**, so `bytes.Where((byte b) => ...)`
   works the same way. Otherwise linq on a buffer stays `Linq.From(buf)`.
4. **Constraints:** `Sum()`, `Average()`, `Min()` without a lambda only make sense for numbers. Should a method of the extension be able to have
   its own constraint on `T` (`public T Sum() where T is of float`), so that `names.Sum()` on a `string[]` is a compile error instead of a run-time
   one? Proposal: **later**, together with the open TYPING item that constraints compare by names. Until then `Sum()` stays as it is.
   *Built on 23.12.2026: a method of the block can say `where T is ...` (SPEC 5.5.1, cases `types/3241`, `3242`); the methods of linq have no condition yet.*
5. **Point 5 of Nachtrag (6)** (type arguments are required, "Bei allen Objekten"): if it is built, `class extends List` probably becomes
   `class extends List<T>`. Then `class extends T[]` and `class extends List<T>` read alike. The two should be built in that order or together.
