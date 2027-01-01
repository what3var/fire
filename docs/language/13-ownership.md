# Ownership

fire has no garbage collector. Instead, **every object has exactly one owner** - a scope (a block, a method call, the global scope) or another
object. When the owner ends, everything it owns is destroyed with it, and the destructors run. This makes the end of an object predictable: files
are closed, connections released, exactly when their owner ends.

Arrays and byte buffers have an owner too. Numbers, `bool`, `char` and strings are plain values and have none.

## Who owns a new object?

**A new value belongs to the first slot it lands in.** "New" - *unclaimed* - is what an expression makes right there: `new Foo()`, an array literal,
`new int[n]`, `copy x`/`flat x`, and the result that a call hands back with `return`. `c ? a : b` and parentheses pass it on.

| Where the new value lands | Owner |
|---|---|
| `var x = new Foo()` | the block that declares `x` |
| `x = new Foo()`, `x` declared in an outer block | the block that **declares** `x` |
| `g = new Foo()`, `g` a global variable | the global scope |
| `obj.field = new Foo()`, a field initializer, `field = new Foo()` in a class | the object `obj` / `this` |
| `arr[i] = new Foo()` | the array `arr` |
| `f(new Foo())` - an argument | the call of `f`; `f` keeps it with `take`, `TakeTo` or `try x.TakeTo(this)` |
| `obj.Prop = new Foo()` - a property | the setter, which passes it on to the field it stores it in (see [In setters](#in-setters)) |
| `return new Foo()` | goes on to wherever the call's result lands (with everything that hangs on it) |
| nowhere: `new Foo().Run()`, `print(new Foo())` | nobody: it is destroyed at the **end of the statement** |

```fire
class Item {
    string n
    construct(string n) { this.n = n }
    destruct() { print("destroy " + this.n) }
}
class Bag {
    public Item Content
    construct() { this.Content = new Item("in bag") }      // the bag owns its item
    destruct() { print("destroy bag") }
}
{
    var b = new Bag()
    print(b.Content is from b)         // True
}                                   // destroy bag, destroy in bag
print("after the block")
```

The objects of a scope are destroyed when the scope is left - at the end of the block, at `return`, at `break`, and when an exception passes through.
A thrown exception is an object like the others: it belongs to the scope of the `catch` block that catches it and dies with that (see [Exceptions and ownership](14-exceptions.md#exceptions-and-ownership)). An exception that nothing catches ends the program after the report, and the open scopes and the globals are destroyed first (destructors run) - also a destructor that throws at the normal end of the program: it is reported like that, the other destructors still run, the exit code is 1. The exception of a `fire` thread or job belongs to nobody on its way to the main program and to the scope of the `catch threads` handler there ([Exceptions in threads](14-exceptions.md#exceptions-in-threads)).

## Temporaries die at the end of the statement

A new value that no slot takes is a **temporary**: it lives until the statement is done, then it is destroyed.

```fire
class Item {
    string n
    construct(string n) { this.n = n }
    destruct() { print("destroy " + this.n) }
    public string Name() { return this.n }
}
print(new Item("temp").Name())      // temp, then: destroy temp
print("next statement")             // next statement
```

A method that returns `this` passes the temporary on, so builders work: the last result still counts as new, and the variable takes it.

```fire
class Builder {
    public int Size = 0
    public Builder With(int n) { this.Size = this.Size + n; return this }
    destruct() { print("destroy builder") }
}
var b = new Builder().With(2).With(3)
print(b.Size)                       // 5 - the builder lives on in b
```

The same holds for what hangs on a temporary: `var m = Type.Of(c).Find("radius")` keeps the member, although the type it belongs to dies at the end of the
statement.

The collection of a `foreach` is a temporary of the loop: `foreach (d in Bus.Devices()) { found.Add(d) }` leaves `found` with destroyed devices after the
loop. Keep the collection in a variable when its elements should outlive the loop:

```fire
class Device {
    public int Id
    construct(int id) { this.Id = id }
    public bool Matches() { return this.Id > 1 }
}
class Bus {
    public static List<Device> Devices() {
        var all = new List<Device>()
        for (int i = 0; i < 4; i++) { all.Add(new Device(i)) }
        return all
    }
    public static List<Device> Find() {
        var found = new List<Device>()
        var all = Bus.Devices()
        foreach (d in all) { if (d.Matches()) { found.Add(d) } }
        return found                          // the devices in found go along with the return
    }
}
print(Bus.Find().Count)                       // 2
```

The same for a constructor that keeps an argument in a field: `new Voxelizer(Sample.Make())` with `this.sample = sample` in the constructor leaves the
field with a destroyed object after the statement - the field only refers to the temporary. The type checker says so (warning `TC031`) when the argument
is surely a temporary (`new ...`, an array or a buffer made in the argument - `new byte[0]`, `[1, 2]` -, or a call of a method whose every `return` gives a
new object, array or local of its own) and the constructor stores the parameter (also one declared `any`) plainly; the same for a method
(`h.Set(new Sample())`) and for a static field, an element of a field's array or a field's list as the place it is kept in. Let the constructor take it - it then
keeps what it is given, and leaves a variable of the caller alone:

```fire
class Sample { }
class Voxelizer {
    Sample sample
    construct(Sample sample) { this.sample = try take sample }
}
```

`this.a = take p` is a plain assignment that takes the ownership on top, whoever owned `p`. `this.a = try take p` assigns as well, takes the ownership
only when `p` belongs to the caller ([below](#what-belongs-to-the-caller): something it was given or made, something `this` owns), and **gives whether it did** - a `bool`, not the value:

```fire
class Item { public string n; construct(string n) { this.n = n } }
class Box {
    Item item
    construct(Item i) {
        if (this.item = try take i) { print("the box owns " + i.n) }
        else { print("the box refers to " + i.n) }    // (a variable of the caller stays the caller's)
    }
}
var mine = new Item("mine")
var a = new Box(new Item("fresh"))   // the box owns fresh
var b = new Box(mine)                // the box refers to mine
```

As a statement the result is simply dropped. It is the same for a lambda: a constructor or a method that keeps one writes `this.action = try take action`,
its caller `take f` for the lambda of a variable ([lambdas](12-lambdas.md#a-lambda-has-an-owner)). A parameter that is only passed on goes as `try take p` too
(`base(try take p)`, `new Item(try take p)`): the ownership goes through to who keeps it. A new object (`this.a = new X()`) or a value a call returns with its ownership goes to the target on its
own, without `take`.

When the field gets something made from the parameter (`this.body = Bytes(body)`, which gives the parameter itself for a buffer and a new one for a
text), take the field's value afterwards - `Http.Response` does it this way, so `new Http.Response(202, new byte[0])` keeps its body:

```fire outline
construct(defined int status = 200, any body = undefined) {
    this.body = Http.Response.Bytes(body)
    try this.body.TakeTo(this)
}
```

## Returning objects

A returned object goes on to where the call's result lands - a variable, a field, an element, the next call - together with everything it points to
that belongs to the method:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
}
class Factory {
    public static Item Make(string n) { return new Item(n) }
}
class Box { public Item Content }
var kept = Factory.Make("returned")
var box = new Box()
box.Content = Factory.Make("boxed")   // the box owns it
print(kept.Name + ", " + box.Content.Name)  // returned, boxed
print(box.Content is from box)        // True
```

Arguments count as the method's own (they belong to the call), and a returned lambda takes along what it captured: `return new Wrapper(arg)` and
`return () => list.Count` both keep their values alive at the caller.

A method that returns something that belongs to somebody else - an object's field, a variable of the caller - does not hand it over: the caller
only gets a reference, and the owner stays.

## Assignment moves up to the declaring block

When a value of an inner block (a loop body, an `if`) is assigned to a variable of an outer block, it moves to the block that **declares** the variable
and lives as long as that block:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
    destruct() { print("destroy " + this.Name) }
}
Item last = undefined
for (int i = 0; i < 2; i++) {
    var it = new Item("loop " + i)
    if (i == 1) { last = it }       // "loop 1" moves up to the block of `last`
}                                   // destroy loop 0
print("kept: " + last.Name)
```

It moves only upwards and never out of the method - out of a method a value goes only with `return` or `take`. Objects that are assigned in a loop
collect in the declaring block; use `delete` or `take` when that matters.

## Arrays own what is stored into them

`arr[i] = new Foo()` (or an array literal, a copy, a returned value) gives the new value to the array: it lives as long as the array. Overwriting the
element does not destroy it.

```fire
class Item {
    string n
    construct(string n) { this.n = n }
    destruct() { print("destroy " + this.n) }
}
{
    Item items[2]
    items[0] = new Item("a")
    items[1] = new Item("b")
    items[0] = new Item("c")        // "a" stays: it belongs to the array
    print("end of block")
}                                   // destroy a, destroy b, destroy c - with the array
```

## A reference does not keep anything alive

Storing an object in a field does **not** change its owner. When the owner ends, the object is destroyed even if a field still points to it -
using it then throws a `DestroyedException`. Whoever wants to keep an object takes it over:

| Call | New owner |
|---|---|
| `obj.TakeTo(other)` | the object `other` |
| `obj.TakeLocal()` | the current scope |
| `obj.TakeUpwards()` | the scope around the current owner |
| `obj.TakeGlobal()` | the global scope of the main program - also in a fire thread (see below) |
| `obj.TakeGlobal(true)` | the global scope of the running thread (`currentThread`; in the main program the same as `TakeGlobal()`) |
| `try obj.TakeTo(other)` | only if the caller owns `obj` now, or `obj` is a statement temporary (a fresh receiver such as `[3, 1, 2].Keep()`, see [below](#testing-the-owner)); returns `True`/`False` (a number or a text has no `TakeTo`: `try x??.TakeTo(other)` skips it, see [Conditional access](03-operators.md#conditional-access--and-)) |

### What belongs to the caller

`try x.TakeTo(...)` (and the other `try x.Take...`), `try take x` and `try delete x` act only on what belongs to the **caller** - the code they stand in. It is the same rule for all of them:

- the **running call**: everything its scopes own - its local variables, also those of inner blocks, and the arguments that were handed to it (`f(new X())`, `f(take x)`);
- in an **instance method** always the **object** too: what `this` owns. Constructors, destructors, getters, setters, operators and methods of `class extends X` are instance methods, and in a lambda bound with `on` it is the object it is bound to;
- a static method and a lambda without `on` have no object, only their own scopes. At the top level of the program the global scope belongs to the caller.

What a parameter only borrows, what another object owns (an item of a list, also when the list is in a field of `this`) and what was given away does not belong to the caller. (A statement temporary, a fresh receiver such as `new X()` in `new X().M()`, counts as the caller's: nobody else could miss it.) The tests ask one half each: `x is from this` only the object,
`x is from local` only the running call.

```fire
class Part { }
class Machine {
    Part part = new Part()
    public undefined Show(Part borrowed) {
        var local = new Part()
        print(try delete local)         // True  - of the running call
        print(try delete this.part)     // True  - of the object
        print(try delete borrowed)      // False - of whoever called
    }
}
var mine = new Part()
new Machine().Show(mine)
```

The target of `TakeTo` is an object. Anything else - through `any`: `b.TakeTo(5)` - is the catchable `ArgumentException`
`TakeTo on a value of type Int which is not an object.`; a number or a text has no `Take...` methods at all (`any n = 5; n.TakeLocal()` is the
`MissingMemberException` `'TakeLocal' (0 argument(s)) is not a known built-in method on a value of type Int.`; with `try` the name is `tryTakeLocal`
and the count includes a `Takes` mode). Both are the same in the VM and natively.

`TakeLocal` binds to the **innermost** scope: called in the body of an `if`, a loop, a `{ }` or a `try`, the object belongs to that block and is
destroyed when the block ends - a reference that leaves the block then refers to a destroyed object (a `DestroyedException` where it is used, in
the VM and natively):

```fire error TC035
class Node { }
class Maker {
    static Node Make(Node n, bool local) {
        if (local) {
            n.TakeLocal()           // TC035: n belongs to this if-block now ...
        }
        return n                    // ... and the caller gets a destroyed object
    }
}
```

The type checker says so (`TC035`, a warning in lax and strict mode) when `x.TakeLocal()` stands in an inner block and x leaves it: stored in
a field, an element, a variable or a container from outside the block (`list.Add(x)` takes only what belongs to the call), or used after the
block. A `TakeLocal()` at the top level of a function (or a lambda, or the program) binds x to the function's scope; `return x` hands it to the
caller, as a `return x` inside the block does - neither is reported. Where the object is to live longer, call `TakeLocal()` there, or give it
with `take x` / `x.TakeTo(...)` to what keeps it.

The most common case of this is a new object made in a variable and then stored in a field: `var list = new List<int>()` belongs to its block,
`this.items = list` only refers to it, and at the end of the block (the method) `this.items` holds a destroyed list. The type checker warns
(`TC036`, in lax and strict mode):

```fire error TC036
class Holder {
    List<int> items
    construct() {
        var list = new List<int>()
        list.Add(1)
        this.items = list           // TC036: 'list' holds a new value of its block, and the field 'items' only refers to it ...
        // right: this.items = take list   (or list.TakeTo(this), or this.items = new List<int>() directly)
    }
}
```

It is reported when the variable is declared with a new value (`new ...`, `new T[n]`, `new byte[n]`, `[...]`, or a call that surely hands back a value
of its own - below) and assigned plainly to a field
of `this`, of a parameter, of a variable declared outside the block or of a class (a static field), or to an element of such a field's array.
Not reported: when the variable is given away anywhere in the block (`take x`, `x.TakeTo(...)`, `x.TakeUpwards()`, `x.TakeGlobal()`, `return x`),
handed to a call or a constructor (which may take it: `panel.Add(x)` makes the panel its owner) or gets another value; when the member is a property (its setter may take the value); when the object that holds the field is declared in the
same block (both end together); at the top level of the program (its variables live as long as the program). The check is syntactic, and a
container's `Add` is not followed (a list made with `Owns.Values` takes what it gets).

A value that a method hands back (`var list = Maker.Make()`) counts as new when the declaration of the method decides it: every `return` of the
method gives `new ...`, an array, a buffer, such a call, or a local made with `new` that the method keeps to itself (only its own members are used:
`l.Add(7)` - a local it gives away with `take`, `TakeTo`, as an argument of a call or by storing it comes back as a reference, its owner stays); and
for a method that is not static, every method of a derived class that overrides it does the same (the call may land there). A method of an
interface, a method of a library in C and anything else that cannot be decided from the declaration is not looked at - no warning rather than a
wrong one.

```fire error TC036
class Maker {
    public static List<int> Make() {
        var l = new List<int>()
        l.Add(7)
        return l                    // the caller owns the list
    }
}
class Holder {
    List<int> items
    construct() {
        var list = Maker.Make()
        this.items = list           // TC036, as with `new List<int>()`
    }
}
```

What the rules forbid and only the run time can see is a catchable exception - the same class and text in the VM and natively - and nothing has
moved when it is caught:

| Call | Exception |
|---|---|
| `x.Take...()` of a destroyed object, array, buffer or lambda | `DestroyedException` `A destroyed object cannot change its owner.` (`array`, `buffer`, `lambda`); `try x.Take...()` is `False` |
| `copy x` / `flat x` of a destroyed object | `DestroyedException` `An already destroyed object cannot be copied.` (one handed over to a thread: `An object that was handed over to a thread ('fire handover') cannot be copied.`); of a destroyed array or buffer `Access to a destroyed array.` (`buffer`); a destroyed object *inside* the copied value stays a reference to it |
| `x.TakeUpwards()` when x belongs to the global scope | `ArgumentException` `TakeUpwards: the current scope has no parent scope (already global).` |
| `x.TakeUpwards()` when x belongs to an object | `ArgumentException` `TakeUpwards is only valid if the current owner is a scope.` |
| `a.TakeTo(b)` when b belongs to a (directly or further down), or `a.TakeTo(a)` | `ArgumentException` `TakeTo: cycle detected - the target object is already owned (directly or transitively) by this object.` (an array: `by this array.`) |
| `b.f = take a` / `arr[i] = take a` when the holder belongs to a | `ArgumentException` `take: cycle detected - the holder is already owned (directly or transitively) by this object.` |
| a mode that is no `Takes` value (`any m = 7; x.TakeLocal(m)`) | `ArgumentException` `The mode of Take... must be one of Takes.This, Takes.Children, Takes.Locals, Takes.All.` (also with `try`) |

```fire
class Node {
    Node child
}
var a = new Node()
var b = new Node()
b.TakeTo(a)                 // a owns b
try {
    a.TakeTo(b)             // a would own itself through b
} catch (ArgumentException e) {
    print(e.Message)        // TakeTo: cycle detected - ...
}
print(b is from a)          // True - nothing moved
```

`TakeGlobal()` in a fire thread hands the object to the **main program**: it and everything it owns (its children, their children, ...) belong to the
main program from then on and outlive the thread. The thread keeps its references, but uses the object like any global of the main program - reading
directly, a write in a section, a method call as a job of the main program (see [Threads and actors](15-threads-and-actors.md#global-variables)).
What the object points to without owning it must not be an object of the thread (the main program would reach it): that is the ArgumentException and
nothing moves - `TakeGlobal(Takes.Locals)` (or `Takes.All`) takes such objects along, `TakeGlobal(true)` keeps the object in the thread.

`take x` as an argument or on the right of `=` hands `x` over to the receiver, whoever owned it before:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
}
class Holder {
    public Item Held
    public undefined Keep(Item i) {
        this.Held = i
        try i.TakeTo(this)          // keep it if it was handed over
    }
}
var h = new Holder()
{
    var temp = new Item("kept")
    h.Keep(take temp)               // hand temp over to the call
}
print(h.Held.Name)                     // kept - the holder owns it now
```

Without `take`, `temp` would still belong to the block and die at its end; `try` would not move it, because `Keep` is not its owner.

What a method gets with `take` belongs to that call - like a local of it. If the method does not keep it (`try i.TakeTo(this)`) or hand it on with `take`
again, it dies when the method ends, even when a field or a list still points to it (the same for a constructor: `new Holder(take a)` with
`this.vals = v` leaves `h.vals` destroyed - write `this.vals = take v`):

```fire error TC031
class Item {
    public string Name
    construct(string n) { this.Name = n }
}
class Shelf {
    public generic List Items
    construct() { this.Items = new List<any>() }
    public undefined Put(Item i) { this.Items.Add(take i) }     // hand it on: the list owns it
    public undefined Look(Item i) { this.Items.Add(i) }         // only a reference: it dies with the call
}
var shelf = new Shelf()
shelf.Put(new Item("kept"))
shelf.Look(new Item("lost"))
print(shelf.Items[0].Name)              // kept
try {
    print(shelf.Items[1].Name)
} catch (DestroyedException e) {
    print("lost: destroyed")
}
```

The type checker says so before the run (warning `TC031`) when the argument is `take x` or surely a temporary and the method or constructor it goes
to stores the parameter plainly - in a field, a static field, an element of a field's array, a field's List, Dictionary or HashSet without `Owns.Values`
(`shelf.Look(new Item("lost"))` above), or hands it on with `take` to one that does so; it names the store with `take` as the fix
(`this.items.Add(take i)`, `this.vals = take v`). Taking it in any way (`take`, `TakeTo`, `try ... TakeTo(this)`, returning it) silences it.

In Debug mode (the default in spark, `forge run -m debug`) the VM warns about this when it happens - at the end of the call, not only at the
next use:

```
warning (line 14): an Item is destroyed at the end of the call it belonged to, but the List in the field 'items' of a Shelf still points to it
(it was given only a reference: pass the object on with `take`, e.g. `list.Add(take item)`, or let a longer-living owner take it).
```

It watches the objects that a field or an array is given while they belong to a call (or a block), and reports each place once. Release and
Performance mode and native programs do not check.

`List<T>.Add` keeps objects the same way (`list.Add(new Item("x"))` works); a list, dictionary or set destroys what it owns when it falls out
(`Remove`, `Clear`, overwriting), and one made with `Owns.Values` (or `Owns.Keys`, `Owns.All`) owns everything that comes in (see [Containers and ownership](07-arrays-and-lists.md#containers-and-ownership-owns)). A last argument of the enum `Takes` decides what travels along:
`Takes.This` (only the object), `Takes.Children` (also what it points to directly), `Takes.Locals` (everything reachable that belongs to the current
call), `Takes.All` (everything reachable).

## In property accessors

In the `get` and `set` of a property, an assignment hands on what belongs to the accessor call itself (a local object, array or buffer of it):

| Assignment in `get`/`set` | `it` (a local of the accessor) |
|---|---|
| `this.field = it` / `field = it` (a field of `this`) | `this` owns it |
| `this.Prop = it` / `other.Prop = it` (a property) | goes to the setter like `take it` |
| `this.cache = it; return it` in a getter | goes to the caller - `return` wins |

```fire error TC036
class Item {
    string n
    construct(string n) { this.n = n }
}
class Holder {
    public Item Cache
    public int Count {
        get {
            var it = new Item("cached")
            this.Cache = it             // the holder owns it now
            return 1
        }
    }
}
var h = new Holder()
print(h.Count)
print(h.Cache is from h)            // True - without the rule it would have died with the getter
```

Only fields of `this` take a local of the accessor over (`this.node.child = it` does not). Methods do not do this - there, use `take`/`TakeTo`. An
exception thrown after the assignment does not undo it.

## In setters

`obj.Prop = new Foo()` gives the new value to the **setter**. The setter passes it on at its first assignment of `value` to a field or a property - of
any object - and if it has none, to the first call it passes `value` to:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
    destruct() { print("destroy " + this.Name) }
}
class Shelf {
    Item top
    List<any> log = new List<any>()
    public Item Top {
        get { return this.top }
        set { this.top = value }            // the shelf owns the new item
    }
    public Item Peek {
        get { return this.top }
        set { print("only looked at " + value.Name) }   // (no field, no call: the value dies with the setter)
    }
}
var shelf = new Shelf()
shelf.Top = new Item("kept")
shelf.Peek = new Item("seen")       // only looked at seen, then: destroy seen
print(shelf.Top.Name)                  // kept
print(shelf.Top is from shelf)      // True
```

The compiler decides this for every path through the setter. If the path that runs has no such assignment or call (a branch that is not taken), the
value is destroyed when the setter returns. Only the name `value` counts (`var v = value; this.f = v` does not pass it on). A value that is not new
(`shelf.Top = existing`) stays with its owner; the setter only refers to it.

**A setter that keeps its value writes `try take`.** `this.field = try take value` takes the value when the setter call owns it - a new object written in the assignment
(`shelf.Top = new Item()`) or an object the caller gave with `take` (`shelf.Top = take item`) - and the field's holder owns it from then on. A variable, a field or an object of
somebody else stays with its owner (`shelf.Top = existing`): the field then only refers to it, as long as the owner keeps it. `this.field = take value` takes it whoever owned it
(a variable of the caller as well - the caller's variable stays a valid reference as long as the holder lives), for a setter that always wants the object. A new object is handed
over to the setter like a new object as a parameter or a returned one: **the same holds when a probe watches the property** ([probes](16-probes-and-reflection.md): every property of an
element of a running window has one, the interface watches them for its bindings) - the probes hear of the write with the object still alive, and a setter that does not take it lets
it die once they have. A `changing` probe that says no leaves the object with the statement. The caller writes `obj.Prop = new X()` or `obj.Prop = take x` for what the object is to own and
`obj.Prop = x` for what the program keeps:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
}
class Holder {
    Item kept
    // takes what the call owns; an object the caller keeps stays the caller's
    public Item Held {
        get { return this.kept }
        set { this.kept = try take value }
    }
}
var h = new Holder()
var watched = new Holder()
probe watched.Held changed { var seen = 1 }
var item = new Item("kept")
h.Held = take item
print(h.Held is from h)                     // True - the holder owns it
var mine = new Item("mine")
h.Held = mine
print(h.Held is from h)                     // False - the caller keeps what it does not give away
watched.Held = new Item("fresh")            // a watched property: the new object is handed over all the same
print(watched.Held.Name + " " + (watched.Held is from watched))   // fresh True
```

## `delete`

`delete x` destroys an object, array or buffer at once:

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
    destruct() { print("destroy " + this.Name) }
}
var x = new Item("deleted")
delete x                            // destroy deleted
try {
    print(x.Name)
} catch (DestroyedException e) {
    print("caught: " + e.Message)
}
```

**`try delete x`** destroys `x` only when it [belongs to the caller](#what-belongs-to-the-caller), and gives whether it did - a `bool`, for an `if`, a `return`, or dropped as a statement. It gives `False` and does nothing for
`undefined`, a value that is no object, an object that is destroyed already and one that belongs to somebody else; where `delete x` would throw for the first two, `try delete x` does not. An exception of the destructor comes through as with `delete`:

```fire
class Item { }
class Cache {
    Item last = new Item()
    List<Item> all = new List<Item>()
    construct() { this.all.Add(new Item()) }
    public bool Forget() { return try delete this.last }          // the object owns it
    public bool ForgetFirst() { return try delete this.all[0] }   // the list owns it
}
var cache = new Cache()
print(cache.Forget())               // True
print(cache.Forget())               // False - it is destroyed already
print(cache.ForgetFirst())          // False
```

A destroyed object has no class any more: `x is of Item`, `x!Item`, `throw x` and printing it (`print(x)`, `"" + x`, `$"{x}"`) throw the
`DestroyedException` as well. Only the kind of the value is still known - `x is of class` is `True`; `x == undefined` is `False` (the reference is
still there), and `==` compares the reference.

A declaration with a type is a type check, so it throws the `DestroyedException` for a destroyed object too: a variable `Item i = x`, a parameter, a
field (also `obj.f = x` and a property setter), a return value `Item F()`, an element of `Item items[]`, and a parameter or variable of a type
parameter whose type argument is a class (`List<Item>.Add(x)`, `Box<Item>.Set(x)`). `undefined` stays allowed where the declaration allows it;
`var`, `any` and an untyped declaration take the reference as it is - only a use of it throws:

```fire error TC036
class Item { string n = "" }
class Shelf {
    public Item Top
    public static Item Last
}
class Fill {
    public static undefined Run() { var i = new Item(); Shelf.Last = i }    // `i` dies with the call
}
Fill.Run()
var s = new Shelf()
var stale = Shelf.Last              // fine: an untyped variable
try { s.Top = stale } catch (DestroyedException e) { print("field: " + e.Message) }
try { Item it = Shelf.Last } catch (DestroyedException e) { print("variable: " + e.Message) }
```

### Destroyed objects in containers

The containers keep and hand out what they hold: an element of a `List`, a key or value of a `Dictionary` or an element of a `HashSet` that is
destroyed after it went in stays in. **Holding** a dead object is allowed, **using** it is not:

| | a dead object |
|---|---|
| a field or a return value of a type parameter (`T value`, `T Get()`, also in a `Box<Item>`) | holds and gives the reference as it is - that is what a container keeps |
| a parameter or a variable of a type parameter whose type argument is a class (`List<Item>.Add(x)`, `T x = ...` in a `Box<Item>`) | `DestroyedException`, like `Item i = x` |
| `foreach`, `list[i]`, `dict[key]`, `Keys`/`Values`, `RemoveAt`, `Insert`, a growing table | give and move it as it is |
| a lookup (`Contains`, `ContainsKey`, `ContainsValue`, `IndexOf`, `Remove`) | passes over the dead elements without throwing; a dead object equals only itself, and as the argument it is found by its reference where the parameter takes it (`set.Remove(stale)` of a `HashSet<any>`; `HashSet<Item>.Remove(stale)` is the `DestroyedException` of its parameter) |
| a dead `IEquatable` key | matched by its reference, not by `Equals` (its `Equals` and `GetHashCode` cannot be called): an equal living key does not find its entry |
| `Sort()`, `Sort(compare)` | `DestroyedException` when a comparison gets it (`operator<` of its class, the parameters of `compare`); the list keeps its order |
| its fields, methods, properties, `is of Item`, `!Item`, printing it, `Item i = list[0]` | `DestroyedException` |

In `#performance` nothing is checked (SPEC 2.5).

### `is alive`

`x is alive` is the test that does not throw: `False` for `undefined` and for a destroyed object, array, buffer or lambda (also an object handed over to a
thread), `True` for every other value - a living object, array, buffer or lambda, a number, a text, a bool. It is the guard in front of a use:

```fire
class Item { public string Name; construct(string n) { this.Name = n } }
var items = new List<Item>()
var keep = new Item("keep")
var gone = new Item("gone")
items.Add(keep)
items.Add(gone)
delete gone
foreach (x in items) {
    if (x is alive) { print(x.Name) } else { print("(destroyed)") }
}
any nothing = undefined
print(nothing is alive)             // False
print(42 is alive)                  // True
```

`alive` is a word only after `is` (a variable may be called `alive`). There is no `is not alive` - write `!(x is alive)`; `!` binds tighter than
`is`. While a scope is destroyed its objects are still alive for the destructors of that scope. In `#performance` a native program keeps no
generations, so there only `undefined` is `False` (the VM still answers).

## `replace`

Assigning a field does **not** destroy its old value: `this.d = new Dictionary<string, Node>()` a second time leaves the first dictionary (and
what it owns) alive until the object ends - fire would have to know that nothing else refers to it or to its parts, and destroying is never
implicit. When the object is done with the old value, say so: **`replace`** in front of the assignment destroys the old value after the new one is
stored.

```fire
class Item {
    public string Name
    construct(string n) { this.Name = n }
    destruct() { print("destroy " + this.Name) }
}
class Shelf {
    public Item Top
    public Item Other
    public int Sizes[]
    public static Item Shared = new Item("static 1")
    construct() { this.Top = new Item("one"); this.Sizes = [1, 2] }
}
var shelf = new Shelf()
var mine = new Item("mine")
shelf.Other = mine                      // only a reference: mine belongs to the top level
replace shelf.Top = new Item("two")     // destroy one
var old = shelf.Sizes
replace shelf.Sizes = new int[4]        // the old array is destroyed (old.length: DestroyedException)
replace shelf.Other = new Item("own")   // mine is not the shelf's: nothing is destroyed
print(mine.Name)                           // mine
replace Shelf.Shared = new Item("static 2")   // destroy static 1
```

- **`replace target = value`** is a statement; the target is a field: `this.f`, `f` in a class, `obj.f`, `Class.f` (a static field) or a
  property. A variable is the error `E4080` (its values belong to its scope and go with it - `delete x` and then the assignment); an element
  (`a[i]`), a compound assignment (`+=`) and anything else are parse errors.
- **What goes:** the old value, when it is an object, an array, a buffer or a lambda that the holder **owns directly** (`old is from obj`;
  for a static field: `old is from global` - a static field belongs to the program) - and the field does not hold it again
  (`replace this.f = this.f` keeps it). It is destroyed like with `delete`: its destructor runs, what it owns goes with it (a `List` or a
  `Dictionary` with its contents).
- **What stays:** a value the holder does not own - a reference to something of someone else (`shelf.other = mine`), a value that was taken
  out of the field (`replace this.f = Wrap(take this.f)`: the call owns it now), `undefined`, a number, a text - is just overwritten, without an
  error. `delete` destroys whatever it is given; `replace` is the object cleaning up after itself, so it touches only what is the object's.
- **Order:** the old value is read, then the new value is computed (it may read the old one: `replace this.f = Grow(this.f)`), then stored with
  the ownership of a plain `=` (`new` and other fresh values belong to the object, `take x` moves), and only then the old value is destroyed.
  So the field never refers to a destroyed value, and the destructor of the old value already sees the new one in the field.
- Like `delete`, `replace` does not look for other references to the old value: a variable, an element or a lambda that still points to it
  gets the `DestroyedException` when it is used (the debug watch for such references sees them as it sees those after a `delete`).
- `replace` is a keyword (it cannot be a name); `s.Replace(a, b)` of strings is a method and is unaffected.

## Testing the owner

`obj is from owner` is `True` when `owner` owns `obj` directly, `obj is under owner` when `owner` is anywhere above it. Two scopes can be named as the
owner:

| Test | True when |
|---|---|
| `x is from local` | `x` belongs to a scope of the running call - a local of it, something it made in this statement, or an argument it was handed fresh (`f(new Foo())`) - in the top-level code: to its scope |
| `x is from global` | `x` belongs to the global scope (a global variable, the top-level code) |
| `x is local`, `x is global` | the same two tests, written short |
| `x is temporary` | `x` belongs to the statement temporaries of a scope - nobody holds it and it dies at the end of its statement: a value made in this statement (`new Foo() is temporary`), or in a method the receiver the caller made fresh (`[3, 1, 2].Keep()`, `Make().Keep()`: `this is temporary`). An argument handed fresh is not temporary - it belongs to the call (`x is local`) |

The tests work for objects, arrays, buffers and lambdas; a number, a text or `undefined` belongs to nothing - every test is `False`. (A variable
called `local` or `global` as the owner: `x is from (local)`.) The short forms and `is temporary` say so at compile time: of a number, a `bool`,
a `char`, a text or an enum value they are the error `TC060` (behind `any` they are `False`).

A method that hands back something holding its receiver keeps a fresh receiver with it - by the test, or with `try` alone, which takes what
the running call owns and a statement temporary:

```fire
class Row { public any Cells }
class extends T[] {
    public Row AsRow() {
        var r = new Row()
        r.Cells = this
        if (this is temporary) { this.TakeTo(r) }     // or: try this.TakeTo(r)
        return r
    }
}
int kept[] = [1, 2, 3]
var a = [4, 5, 6].AsRow()       // the fresh array lives as long as the row
var b = kept.AsRow()            // kept stays with its variable
print((a.Cells is from a) + " " + (kept is local))      // True True
```

```fire
class Bag {
    List<any> items = new List<any>()
    public undefined Put(any x) {
        if (x is from local) { print("mine to keep") }
        try x??.TakeTo(this)        // keeps it only if the call owns it; a number has no TakeTo: skipped
        this.items.Add(x)
    }
}
var bag = new Bag()
bag.Put(new Bag())                  // mine to keep
bag.Put([1, 2])                     // mine to keep
bag.Put(5)
```

## Copying: `flat` and `copy`

| Expression | Result |
|---|---|
| `flat x` | a new object with the same field values; objects, arrays and lambdas in it are **shared** |
| `copy x` | a deep copy: everything reachable is copied once (shared parts and cycles stay shared/cyclic in the copy) |

```fire
class Item { string n }
class Bag {
    public Item Content
    construct() { this.Content = new Item() }
}
var bag = new Bag()
var shallow = flat bag
var deep = copy bag
print(shallow.Content == bag.Content)     // True - shared
print(deep.Content == bag.Content)        // False - copied
```

No constructor runs for a copy. The copy has an owner like a new object (the current scope, the object it is assigned to, or the called method when it is
an argument). Be careful with objects that hold an external resource (a file): a `flat` copy shares it.

A class that stands for something that exists only once - a handle, a connection - is marked **`[NoCopy]`**. Its instances are never duplicated: `flat x`
and `copy x` of one, and a `copy` that reaches one through a field or an array element, throw an `ArgumentException` before anything is copied.
The attribute is inherited (a class derived from a resource is still that resource). A `flat` copy of an object that only refers to one is fine - the
reference is shared. `NativeHandle` ([native code](18-native-code.md)) is `[NoCopy]`.

```fire
[NoCopy]
class Connection { int id }
class Client { Connection conn
    construct() { this.conn = new Connection() } }
var client = new Client()
var same = flat client              // fine: same.conn == client.conn
try {
    var twin = copy client
} catch (ArgumentException e) {
    print(e.Message)                // 'Connection' cannot be copied ([NoCopy]) - 'copy' reaches an instance of it ...
}
```

The same holds for the copies that [threads](15-threads-and-actors.md#copies-taking-and-sync) make - no form of `taking` moves an object to the
thread, every one copies it; `handover` moves it instead (the way to give a resource to a thread):

| Form | Copies or shares | With a `[NoCopy]` instance |
|---|---|---|
| `fire taking x { }`, `fire Method(args)` (`this` and every argument that is not a direct `new`) | a copy of everything reachable from `x` (an array too), whoever owns the parts; the copies belong to the thread | refused when `x`, a field or an element reaches one: the `ArgumentException` at the `fire`, nothing is copied, the thread does not start |
| `fire handover x { }` (also `fire Method(args) handover x`, and an argument `fire Method(new X())`) | nothing is copied: `x` and everything reachable from it move to the thread, the variable becomes `undefined`; every other reference to them from before is dead (a `DestroyedException` "... was handed over to a thread") | fine - that is what it is for; the thread owns the instance and its destructor runs there |
| `fire global { } taking x` | an object is copied for the job; an array or a text is handed over as it is | an object that reaches one is refused before the job is queued (the job never runs); an array that holds one is fine |
| `sync x`, `try sync x` | a new object in the copy is copied into the original (case A); an object on both sides stays and is synced field by field (case C) | refused before anything is written back when case A reaches one, or when case C would write one into another instance |
| `sync flat x`, `try sync flat x` | like `sync`, but case C keeps the reference and copies nothing | case A is refused as with `sync`; case C is fine |
| `fire with a`, the global variables (also in `sync global { }`) | shared: the actor or the object itself, no copy | fine |
| a message to an actor `a.M(arg)` | a direct `new` is handed over to the actor's thread; another new value (`copy x`, a call result) belongs to the message and then to the method; a variable or field is passed as a reference | fine - a resource in a global variable is used by the threads in a section |
| a host callback (an event from a thread of the host) while the program runs | shared: it runs in the main program with the real global variables | fine |
| a host callback after the end of the program (VM only, while the host still holds the globals) | an isolated copy of the global variables: an object is copied, an array is shared as it is | refused when a global variable (a field, an element of one of its objects) reaches one: the callback does not run, the host gets the `ArgumentException` as the text of an unhandled exception (`'host callback' would copy ...`). A native program runs no callback after its end, so it copies nothing |

The text names the form: "'Connection' cannot be copied ([NoCopy]) - 'taking' would copy an instance of it, which exists only once." (`'sync' reaches an
instance of it ...` for a field or an element). A resource a thread needs is therefore created in the thread, handed over with `fire handover x`, or kept in a global variable.

### Typed copies: `copy!T`, `flat!T`, `copy$T`

A container never converts its elements by itself: a `List<int>` is no `List<byte>`, a `List<Dog>` no `List<Animal>`, an `int[]` no `byte[]`
([Types](02-types.md#bit-widths), [Interfaces and generics](09-interfaces-and-generics.md#type-arguments-are-invariant)). A **typed copy** makes a
new one of another type and converts every element like a single value: `copy!T x` checks each element (an `OverflowException` for the first number
that does not fit, an `ArgumentException` for a value of another kind), `copy$T x` cuts numbers (`$`, see [Bit widths](02-types.md#bit-widths)). `copy` converts at every level, `flat!T x` / `flat$T x` the
elements of the top level and shares what they refer to. `copy! x` without a type takes it from the variable, field, parameter or return value the
copy goes to (`TC050` where there is none).

```fire
class Animal { public string Name = "animal" }
class Dog : Animal { }
List<int> numbers = new List<int>()
numbers.Add(1)
numbers.Add(300)
var bytes = copy$List<byte> numbers      // cut: 1, 44
print(bytes[1])                          // 44
try {
    var exact = copy!List<byte> numbers  // checked: 300 is no byte
} catch (OverflowException e) {
    print(e.Message)                     // Element 1 of a typed copy is 300 - it does not fit 'byte' ...
}
List<int> wide = copy! bytes             // the type from the declaration; a byte always fits an int
print(wide[1])                           // 44
List<Dog> dogs = new List<Dog>()
dogs.Add(new Dog())
var animals = flat!List<Animal> dogs     // a new List<Animal> with the same dogs
print(animals[0] == dogs[0])             // True
int ints[] = [1, 2, 300]
byte raw[] = copy$byte[] ints            // a new buffer
print(raw[2])                            // 44
```

The target is a `List`, a `Dictionary` or an array (a buffer: `byte[]`, `word[]`; a width: `int[8][]`), with its type arguments. `!` and `$` touch
`copy`/`flat` with no space: `copy !x` is the copy of the negated `x`, `copy ! x` is the error `E3178`.

The elements keep their class: a `List<Dog>` becomes no `List<Cat>` this way (`TC050`). A new object of another class is a [mapping](#mapping-objects-mapt).

## Mapping objects: `map!T`

`copy x` keeps the class of `x`. `map!T x` makes a **new object of another class** from the fields of `x` - the data of a database row for a page, a
model for a file:

```fire
class Address { public string City = ""; public int Zip }
class Person {
    public string First = ""
    public string Last = ""
    [Map Years] public int Age
    public Address Home
    public List<Person> Kids = new List<Person>()
}
class AddressDto { public string City; public int Zip }
class PersonDto {
    public string FullName = ""
    public int Years
    public AddressDto Home
    public List<PersonDto> Kids
}
var p = new Person()
p.First = "Ada"
p.Last = "Lovelace"
p.Age = 36
p.Home = new Address()
p.Home.City = "London"
PersonDto d = map!PersonDto p with { .FullName = p.First + " " + p.Last }
print(d.FullName + ", " + d.Years + ", " + d.Home.City)      // Ada Lovelace, 36, London
```

**Every public field and every settable public property of the target needs a source**, otherwise the `map!` is an error (`TC075`) - never a field that
silently stays empty. Here `with` gives the `FullName`. The `Kids` are mapped as well, and nobody sets theirs: without the initial value `""` in `PersonDto`
the compiler would ask where the `FullName` of a kid comes from.

- **By name.** A field takes the value of the public field or readable property of the same name; inherited ones count, private ones never do. What the
  source has beyond that is left out.
- **`[Map Other]`** before a field or a property gives it another name for mappings. It works in both directions - at the source or at the target, and for
  `map!Person dto` as well as for `map!PersonDto person` - and there may be several: `[Map Years, AgeInYears]`.
- **One source.** When a field of the target could take its value from more than one field, because of the names and the `[Map ...]` of both sides, it is
  the error `TC075`. Its own name has no priority. Take one of the names away or set the field yourself:
- **`with { .Field = value }`** sets fields of the new object; these need no source. A field with an initial value (`public string Note = "-"`) keeps that
  value when it has no source.
- **The types fit as in an assignment**: an `int` goes into a `float`, a length in `m` into one in `cm`; a `string` from an `int` is an error - set it with
  `with`. An `any` is an error as well: the types must be known. A field that is `defined` needs a source that is `defined`.
- **Objects inside** of another class are mapped in turn, and so are the elements of a `List`, a `Dictionary` and an array; `undefined` stays `undefined`.
  Objects of the same class are treated as in a `copy`: what belongs to the source is copied, a reference to an object of someone else stays a reference.
- **The constructor**: the one without parameters. If there is none, or if the class has `readonly` fields, the one whose parameters all find a source by
  their names (`name` takes `Name`). A `frozen` object is made as a whole.
- **Circles** are fine: in a child that knows its parent, `child.Parent` of the result is the new parent. Only through objects that are made as a whole
  (a `frozen` one, or one whose constructor takes the field) there is no way - an exception says so.

A whole list needs no loop, and without a type the mapping takes it from the variable, field, parameter or return value it goes to:

```fire
class Row { public int Id; public string Title = "" }
class Entry { public int Id; [Map Title] public string Text; public string Note = "-" }
List<Row> rows = new List<Row>()
rows.Add(new Row())
rows[0].Id = 7
rows[0].Title = "first"
List<Entry> entries = map! rows
print(entries[0].Id + " " + entries[0].Text + " " + entries[0].Note)      // 7 first -
var back = map!Row entries[0]                                             // `[Map Title]` works this way, too
print(back.Title)                                                         // first
```

The new object is a new value like the one of `new`: it belongs where it goes. A mapping costs what the same assignments written by hand would - the compiler writes
them, nothing is looked up at run time. `map` is a word only directly before the `!`; a variable or a method may be called `map`.

## Destructors

`destruct()` runs once, when the object is destroyed - before the objects it owns are destroyed. For a derived class, the destructor of the derived
class runs first, then those of the base classes. At the normal end of the program (and on `leave`/`terminate`) the global scope is released, so the
destructors of global objects run too. A destructor should not throw.

The things of one scope are destroyed together: the objects in the order they were created, then the arrays and buffers. Until all of them are destroyed, a
destructor can still use the others - an object destroyed before it, an array of the scope, the elements of a `List` (a static `List` too, at the end of the
program). Only afterwards are they dead, and using them throws a `DestroyedException`.

## Exercises

1. Write a class with a destructor and create objects in a block, a loop and a method. Predict the order of the messages, then run it.
2. Write a class `Library` that keeps `Book`s in a `List<Book>` and check that the books die with the library.
3. Make an object in a method, store it in a field of a global object without `TakeTo` - what happens when you use it after the method has ended?
   Fix it.
4. Compare `flat` and `copy` on an object that holds an array. Change an element in the copy and print the original.
