# `x is temporary` - proposal

**Status: proposal of 22 December 2026, not built.** The owner asked for it on 22.12.2026 ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026
(3): "Dann sollten wir aber is temporary einbauen, um andere fälle abfangen zu können."). The points in section 4 are for the owner to decide.

## 1. Today

A value nobody has claimed belongs to the **statement temporaries** of the scope that made it and dies at the end of the statement
([SPEC](SPEC.md) 2.1). A fresh *argument* (`f(new X())`) belongs to the call of `f` and dies when the call ends. Either one survives when
the callee keeps it.

`try x.TakeTo(obj)` moves `x` only when the running call owns it, and says so with `true`/`false`. That covers a fresh argument. It does
not cover a fresh *receiver*: in `[3, 1, 2].OrderBy(k)` the array belongs to the caller's temporaries, not to the call of `OrderBy`, so the
test is `false` there (measured for linq, 22.12.2026). linq gets by with a field (what hangs on a returned object travels with it), but a
method that does not return an object holding the receiver has no way to find out.

## 2. The rule

`x is temporary` is a `bool`: **true when `x` is a value that will die at the end of the running statement or call unless somebody keeps
it.** That is:

- it belongs to the statement temporaries of any scope - the caller's included (a fresh receiver, the result of a call passed straight on);
- or it is an argument that belongs to the running call (the caller passed a fresh value).

It is false for a value a variable, a field, an element of an array or the global scope owns, for a destroyed value and for `undefined`.
`this is temporary` asks it of the receiver.

```fire
class extends T[] {
    public Holder Keep() {
        var h = new Holder(this)
        if (this is temporary) { this.TakeTo(h) }    // a fresh array now lives as long as h
        return h
    }
}
```

`TakeTo` without `try` moves whoever the owner is, so the pair "test, then take" works for both kinds of temporary.

## 3. What it is not

- No new ownership rule: nothing is moved by the test, and nothing changes for code that does not use it.
- `temporary` is a word only after `is`; a variable may still be called `temporary`.
- VM and native answer alike; the answer is a run-time fact (the owner slot of the value), not something the type checker derives.

## 4. Open points (owner)

1. **A fresh argument:** does it count as temporary (proposed: yes - one test for "dies unless kept"), or only statement temporaries, with
   `try x.TakeTo` staying the test for arguments?
2. **Values without an owner** (numbers, bools, chars, strings): a compile error where the type is known and `false` behind `any`
   (proposed), or always `false`?
3. **A shorthand:** should `try x.TakeTo(obj)` itself also take a temporary of the caller, so existing code such as `Linq.From` covers
   receivers without a new test? Proposed: no - `try` keeps its meaning "only what the running call owns"; `is temporary` is the explicit way.

## 5. Decided on 22 December 2026 (DECISIONS, Nachtrag 22.12.2026 (4))

1. **A fresh argument is not temporary.** It belongs to the scope of the call (a local scope) and `try x.TakeTo` takes it already;
   `x is temporary` is `false` for it. So `is temporary` is true exactly for a value that belongs to the statement temporaries of a scope
   (the caller's included). This replaces the second bullet of section 2.
2. **Values without an owner:** a compile error where the type is known, `false` behind `any`.
3. **`try x.TakeTo(obj)` also takes a temporary:** besides what the running call owns, it moves a value that belongs to statement
   temporaries (a fresh receiver, the result of a call passed straight on) and gives `true`. So `Linq.From` and every
   `construct(source) { try source.TakeTo(this) }` keep a fresh receiver without a new test. This replaces point 3 of section 4.

Decided too (22.12.2026, "Beide mitbauen"), to be built with `is temporary`: `x is local` (true for a value a scope of the running call owns - a local, a fresh argument) and
`x is global` (true for a value the global scope owns). Values without an owner as in point 2. Today's ownership tests are `is from`,
`is under` and `is alive` (SPEC 6).

