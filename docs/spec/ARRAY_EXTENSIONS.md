# Generic array extensions (`class extends T[]`) - proposal

**Status: proposal of 21 December 2026, not built; the open points of section 7 decided by the owner on 21.12.2026 (see there).** The owner asked for it on 21.12.2026
([DECISIONS](../DECISIONS.md), Nachtrag (5), "Nachfrage 3a": "Die Erweiterung, wie du sie beschreibst, wäre schön."). The points marked
**Open** in section 7 are for the owner to decide before it is built.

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
- A width at run time: a `byte` type argument is an `int` at run time today (TYPING, open item). An `int[8][]`'s `T` is `int[8]` for the type
  checker but `int` for the run-time check until that item is built. That is no new gap; it is the one TYPING already lists.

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
5. **Point 5 of Nachtrag (6)** (type arguments are required, "Bei allen Objekten"): if it is built, `class extends List` probably becomes
   `class extends List<T>`. Then `class extends T[]` and `class extends List<T>` read alike. The two should be built in that order or together.
