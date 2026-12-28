# Lambdas

A lambda is a function as a value: it can be stored in a variable or field, passed to a method and called later.

## Writing a lambda

```fire
var twice = (int x) => x * 2            // one expression
print(twice(4))                         // 8

var add = (int a, int b) => a + b
print(add(2, 3))                        // 5

var hello = () => print("hi")           // (no parameters)
hello()

var sumTo = (int n) => {                // a block: return gives the result
    int sum = 0
    for (int i = 1; i <= n; i++) { sum += i }
    return sum
}
print(sumTo(4))                         // 10

var inc = func (int x) => x + 1         // the long form with 'func'
print(inc(1))
```

- Forms: `x => expr`, `(a, b) => expr`, `() => expr`, each also with `=> { ... }`, and `func (params) => ...`.
- Parameters are written like method parameters: `(int a, int b = 10)` - with types and default values. A parameter without a type is `any`
  (`TC004`) - unless the lambda goes to a typed target, which gives it its types (below).
- A lambda is called like a method: `f(1, 2)`. The wrong number of arguments is an `ArgumentException`; where the type of the lambda is known
  (`any lambda<int> g`, `var f = (int a, int b) => a + b`) it is already the compile error `TC002` - a lambda with default values takes from its
  parameters without one up to all of them. The arguments are checked and converted like
  those of a method (`g("x")` is `TC002`). Through `any` it is checked when it is called.

## Lambda types

The type of a lambda is `lambda`, with the parameter types in angle brackets and the result type in front. The result type is required: a lambda that
gives nothing is `undefined lambda<...>`, one that gives values of different kinds `any lambda<...>` (a declaration without one is the error `TC054`):

| Type | Meaning |
|---|---|
| `undefined lambda` | a lambda without parameters that gives nothing |
| `undefined lambda<int>` | one `int` parameter, gives nothing |
| `int lambda<int, int>` | two `int` parameters, returns an `int` |
| `undefined lambda<ref int>` | gets the variable of the caller and may change it ([`ref` parameters](#ref-parameters)) |
| `any lambda<int[]>`, `any lambda<List<int>>`, `any lambda<int[16]>` | an array, a generic class, a width - written as for a parameter |
| `int lambda<int lambda<string>>` | a lambda type as parameter type, with its own parameters and result |
| `undefined lambda<float:m>`, `List<undefined lambda<float:m>>` | a number with a unit: a length in another unit is converted, a time is an error |
| `List<int lambda<int>[]>`, `int lambda<int>[] Steps()` | an array of lambdas as a type argument or as the result of a method (a variable: `int lambda<int> fs[]`) |
| `List<int> lambda<int>`, `Dictionary<string, int> lambda`, `int[] lambda<string>` | the result is a whole type: with type arguments, an array |
| `float:m lambda<int>`, `float:any lambda<string>`, `int:cm[] lambda` | the result has a unit, as the result of a method |
| `int lambda<int> lambda<string>` | the result is a lambda type: takes a string, gives an `int lambda<int>` |

A lambda that gives a value also fits an `undefined lambda<...>`: the value is discarded, a call through that type gives `undefined` - like a
method call whose result is not used. So a handler may be written `x => count = count + x` without caring what the expression gives:

```fire error TC019
undefined lambda<int> log = x => x * 2          // fits: what it gives is discarded
log(3)                                          // a statement: nothing is used
any r = log(3)                                  // warning TC019: 'log(...)' gives nothing - 'log' is an 'undefined lambda': the value here is 'undefined'
print(r)                                        // undefined
```

What does not fit is a `return` statement with a value in a block lambda written for such a declaration - as in a method declared
`undefined`, it is the error `TC003`: `undefined lambda<int> log = (int x) => { return x * 2 }`.

Using the result of a call that gives nothing is reported wherever a value stands - `print(log(3))`, `1 + log(3)`, `if (log(3))`, `$"{log(3)}"`,
`return log(3)` of a method with a result - for a method declared `undefined` just the same (`TC019`: a warning, an error in strict mode). The
value there is `undefined`.

The result of a lambda type is written like every type, also with type arguments, as an array, or as a lambda type again:

```fire
List<int> lambda<int> upTo = (int n) => { var l = new List<int>(); for (var i = 0; i < n; i++) { l.Add(i) } return l }
int[] lambda<string> lengths = (string s) => { int r[] = [s.Length]; return r }
int lambda<int> lambda<int> adder = (int a) => { return (int b) => (taking a) + b }
print(upTo(3).Count)                            // 3
print(adder(2)(5))                              // 7
any f = upTo
var back = f!(List<int> lambda<int>)            // the cast, and 'f is of (List<int> lambda<int>) g' as a test
```

A number as the result can have a unit. The call gives the value in that unit; a result in a unit of another dimension, or without one, is the error `TC006`:

```fire
float:m lambda<int> width = (int n) => n * 30cm
print(width(4))                                 // 1.2m
float:any lambda<string> parse = s => s.ToFloat()
print(parse("5kg"))                             // 5kg - ':any' takes every unit
// float:m lambda<int> wrong = n => 3s          // error TC006: a value in 's' does not fit the return value in 'm'
// float:km lambda<int> far = width             // error TC001: the unit belongs to the type - write a lambda: n => width(n)
```

The unit of a **parameter** belongs to the type at run time too: a `List<undefined lambda<float:s>>` is no `List<undefined lambda<float:m>>`, and a lambda with `(float:s x)` that
comes through `any` does not go into an `undefined lambda<float:m>` (`UnitMismatchException`). A lambda whose parameter names no unit takes every unit.

For a lambda that came through `any`, `is of (float:km lambda<int>)` and the cast accept every unit of the same dimension: the call converts. A width (`int[32]`) has no place in a
result - it says how a number is stored, so it is written at the variable or the field (`E3208`).

```fire
int lambda<int, int> mul = (a, b) => a * b      // a and b are ints, from the declaration
print(mul(6, 7))                                // 42

class Runner {
    public int Apply(int lambda<int> f, int x) { return f(x) }
}
print(new Runner().Apply(n => n * 3, 5))        // 15
```

A lambda that goes to a typed parameter, field or variable takes its parameter types from there. The number of parameters is also checked at run time.
A parameter typed this way is the same as one written with that type: `int lambda<string> g = s => s.length` is `(string s) => s.length`, so `g(12345)`
makes the number its text (`5`), an `int` parameter takes no `float` and a class parameter no other object (`ArgumentException`), an `int` of the signature
is unitless like `(int x)`, and a type argument brings its unit (`Box<float : cm>`) and its width (`Box<int[16]>`, `Box<byte>`, `Box<float[32]>`). This
holds for every target with a lambda type - a variable, a field, a parameter, a return value, an assignment, an element of `List<int lambda<string>>`, an
element of an array literal (`int lambda<int> steps[] = [x => x + 1, x => x * 2]`), a type argument - and for every parameter type of the signature:

- an array: `any lambda<int[]>` is `(int a[])` - the elements are converted or checked (`lambda<Point[]>`: every element a `Point`);
- a generic class: `any lambda<List<int>>` is `(List<int> l)` - a `List<string>` is an `ArgumentException`;
- a lambda type: `int lambda<any lambda<int>> n = g => g(3)` is `(any lambda<int> g) => g(3)` - the lambda passed must take one parameter (a plain `lambda`
  is one without parameters, as everywhere);
- a type parameter of the place: inside `class Box<T>` (or a method `Run<T>`), `undefined lambda<T> f = x => ...` is `(T x) => ...` and is checked
  against the type argument the object (or the call) got. A `T` of another class or method, and a lambda bound with `on`, stay as they are.

**Which lambda fits which type.** A lambda type is `<in P..., out R>`: a lambda of `(P) -> R` goes where `(P') -> R'` is declared when it takes the
same number of parameters, takes at least what a caller gives (every `P'` fits `P`) and gives no more than is promised (`R` fits `R'`). So a lambda
that feeds any animal can feed dogs, and one that makes dogs makes animals - not the other way:

```fire
class Animal { public string Name = "animal" }
class Dog : Animal { }
undefined lambda<Animal> feedAny = a => print("feeding " + a.Name)
undefined lambda<Dog> feedDog = feedAny          // fine: it takes every animal, so every dog
feedDog(new Dog())                               // feeding animal
Dog lambda make = () => new Dog()
Animal lambda makeAnimal = make                  // fine: a dog is an animal
print(makeAnimal().Name)                         // animal
// undefined lambda<Animal> wrong = feedDog      // error TC001: parameter 1 is 'Dog', the target's 'Animal' -
//                                               //   a lambda takes at least what its target is called with
```

A method used as a value follows the same rule (`TC038`, [Methods as values](#methods-as-values)). Through `any` the type checker cannot see the
lambda's type: the run time checks the number of its parameters and the types they were written with, by the same rule.

`lambda<any>` passes every value, so only a lambda whose parameter takes every value fits: one without a type or with `any` (narrow it inside).
A typed parameter - `int`, `string`, a class - does not, also through `any` at run time (`ArgumentException`):

```fire
class Tools {
    public static int Twice(int x) { return x * 2 }
    public static any Run(any lambda<any> f, any v) { return f(v) }
}
any lambda<any> f = (any x) => {
    if (x is of int n) { return n * 2 }
    return x
}
print(f(21))                                     // 42
print(Tools.Run(v => v, "a"))                    // a
int lambda<int> twice = Tools.Twice              // a typed lambda goes where its type is declared
print(twice(4))                                  // 8
// any lambda<any> g = (int x) => x * 2          // error TC002: 'any' passes every value, a parameter of type 'int' does not take them all
// any lambda<any> h = Tools.Twice               // error TC038: the same for a method
```

The names in a lambda type are resolved like every other type at that place: inside `namespace Geo`, `lambda<Point>` and `Point lambda<int>` mean
`Geo.Point`, and `#using` works for them too.

At an overloaded call the lambda takes the types of the one overload that can take a lambda at that position (its parameter has a lambda type, the
others an `int`, a `string`, a class, ...): whichever overload the run time picks for a lambda is that one. If another overload could take it as well
(`any`, no type, a type parameter, a second lambda type), the parameters stay untyped (`TC004`). Where two overloads declare lambda types of the
same number of parameters (`L(int lambda<int> f)` next to `L(string lambda<string> f)`), a lambda that writes the types of its parameters chooses
(`L((int x) => x)`); one that does not is the error `TC056` ([Overloading by type](08-classes.md#overloading-by-type)).

**A lambda knows its types at run time.** It carries the types of its parameters and of its result - those it declares, those its target gave
it, for a method reference those of its method. So everything that tests a lambda that came through `any` tests its signature:

```fire error TC004
any f = (int x) => x * 2
print(f is of (int lambda<int>))        // True
print(f is of (string lambda<string>))  // False
print(f is of (float lambda<int>))      // True - an int is a float; 'any lambda<int>' and 'undefined lambda<int>' take it too
any g = x => x                          // no types: fits every lambda type with one parameter
print(g is of (string lambda<string>))  // True
```

The cast (`f!(string lambda<string>)` throws: "The lambda takes 'int' as parameter 1, its declaration passes 'string' ..."), a store into a
lambda declaration, a `List<int lambda<int>>` (which is no `List<string lambda<string>>`) and the choice of an overload work the same way. The
result of a lambda the compiler does not know (an array, a value of type `any`) is checked when the lambda is called, as before.

The lambdas of `await on`, `fire on` and `fire global` get the values of their arguments themselves: their parameters have the static types of the
arguments, with no conversion at run time (there is no type to write for them).
An optional callback is declared `any` (or `undefined lambda` and checked for `undefined`).

### A lambda from `any`

A lambda whose type is not known (`any`) goes into a lambda type as an object goes into a class: with a cast. Without one the type checker warns in
lax mode and stops in strict mode (`TC001`/`TC002`/`TC003`). The cast checks at run time the number of parameters and that each takes what the
declaration passes - and so does every store into a lambda type the compiler cannot prove: an assignment to a variable, a field, a property, an element
of an array or a `List`, a `with`, a `return`, an argument of a parameter typed by a type parameter (`List<undefined lambda<string>>.Add`) and an
argument of `: base(...)` or `base.M(...)`. A lambda the compiler proved to fit (a lambda literal, a value of a fitting lambda type) is not checked again.

The cast has three forms:

| Cast | Its type |
|---|---|
| `raw!lambda` | the whole type of the declaration it goes to (`int lambda<int> d = raw!lambda`) |
| `raw!lambda<int>` | these parameters, the result type of the declaration it goes to |
| `raw!(int lambda<int>)` | the whole type as written - also where no lambda declaration takes the value |

`raw!lambda` and `raw!lambda<int>` need a lambda declaration to go to: `var v = raw!lambda` or an `any` parameter is the error `TC055`. The test is
`raw is of lambda<int> l` or, with the result type, `raw is of (int lambda<int>) l`.

```fire
class Box<T> {
    public any lambda<T> f
    construct(any lambda<T> g) { this.f = g }
}
any raw = (int x) => x * 2
int lambda<int> twice = raw!lambda               // checked: one parameter that takes an int
print(twice(4))                                  // 8
var again = raw!(int lambda<int>)                // the whole type written: 'var' needs it
print(again(5))                                  // 10
if (raw is of lambda<string> s) { print("no") }  // false: it takes no string
var ints = new Box<int>(raw!lambda)
print(ints.f(5))                                 // 10
// new Box<string>(raw!lambda)                   // ArgumentException: the lambda takes 'int' as parameter 1, its declaration passes 'string'
// twice = raw                                   // warning TC001 (error in strict mode): write 'raw!lambda'
// var bad = raw!lambda                          // error TC055: no lambda declaration to take the type from
```

`lambda<T>` is checked against the type argument of `T` where the code runs - of the object, of its base class, of the call: a `Box<string>` takes no
`(int x)` lambda, a `Box<any>` (and a `generic Box`) only one whose parameter takes every value, as `lambda<any>`. A generic method whose type
argument the compiler found from the other arguments (`Apply(f, v)`) checks the lambda at the call, against what `T` is there (`any` for a value of
type `any`). The result of a lambda from `any` is checked at each call where its type names one (`int lambda<int>`: `The result of the lambda 'twice' is
a string, not Int.`; a number with a unit, `1m`, is the `UnitMismatchException`). A lambda written where its type stands is checked by the compiler: `int lambda<int> k =
(int x) => 3m` is the error `TC006` (a unit that the compiler does not know is still found at the call).

## Captured values

A lambda can use local variables of the method it is created in. A word where the variable is used says how the lambda gets it:

```fire
class Box {
    public int V = 0
    construct(int v) { this.V = v }
}
class Demo {
    static any lambda Counter() {
        var box = new Box(0)
        return () => { (handover box).V++; return box.V }   // the lambda owns the box: every call gets the same one
    }
    public static undefined Run() {
        var limit = 3
        var over = (int x) => x > (taking limit)    // a copy of limit: 3
        limit = 10
        print(over(5))                              // True - the lambda still sees 3
        var next = Counter()
        print(next() + " " + next())                // 1 2
    }
}
Demo.Run()
```

| Where it is used | What the lambda gets |
|---|---|
| `(taking x)` | a **copy** of `x` (objects and arrays deep), made when the lambda is made. Every **call** starts with a copy of it of its own: what a call changes is gone when it ends. |
| `(handover x)` | `x` **itself**: it moves into the lambda, `x` is `undefined` outside afterwards and every other reference to it from before is dead. The lambda owns it, every call gets the same instance (lent). `take x` in the body passes it on - after that the lambda has none (`undefined`). |
| no word | like `taking`, with the warning `TC023`: a copy of it - a change does not reach the variable outside, a later change outside is not seen. A copy the body only reads is lent to the calls (no copy per call). |

- One word per variable is enough: every other use of it in the lambda means the same copy (or the moved instance).
- Assigning to a captured variable inside the lambda is allowed: it changes the call's copy.
- A name the lambda declares itself (a local variable, a loop or `catch` variable, a parameter) is its own from the declaration to the end of its block
  and captures nothing, even when a variable outside has the same name. Before the declaration and in other blocks the name means the variable outside:

  ```fire
  class Hidden {
      public static undefined Run() {
          var n = 1
          var f = (bool own) => {
              if (own) { var n = 5; return n }    // the lambda's own n
              return (taking n)                   // the n outside: captured
          }
          print(f(true) + " " + f(false))         // 5 1
      }
  }
  Hidden.Run()
  ```
- There is no loop trap: in `for (...) { fs.Add(() => (taking i)) }` every lambda gets the value of `i` of its round.
- **Global variables** (including the variables of the top-level code) are not captured: the lambda always sees their current value. `(taking g)` gives
  it a copy; `handover` of a global is an error - it belongs to the program.
- `take` into a variable that was captured without a word is the warning `TC024`: what it gets dies with the copy.
- A captured object is copied **deep**, with everything it owns: what the lambda gives back of it (`(x) => self.Get("a")`) belongs to the copy and
  dies with it - also when the copy is lent to the calls. A copy of an object that keeps a resource by its number (a mesh, a texture) frees that
  resource when it dies. To use the object itself, give it to the lambda as a parameter, use a global, or bind it with `on`.
- `this` is not captured; bind it with `on` (below). `this`, `base` or a member of the class around used without `this.` (a field, a property, a
  method) in a lambda without `on` is a compile error (`E4082`, `E4083`, `E4084`) - also in a field initializer and in a lambda inside a lambda
  with `on`: a nested lambda does not see the binding of the one around it, it needs its own `on`. A lambda written directly before `on`
  (`(() => n++) on counter`) is bound there and may use them.

```fire
var fs = new List<any lambda>()
for (int i = 0; i < 3; i++) { fs.Add(() => (taking i)) }
foreach (g in fs) { print(g()) }        // 0 1 2
```

### Using a list without copying it: sorting by keys

Capturing is by value: a comparator that reads a list of the code around it (`index.Sort((a, b) => orders[a] - orders[b])`) gets a **deep copy**
of `orders` when the lambda is made (`TC023`). The copy is lent to the calls (it is only read), so it is made once per lambda, not per comparison -
but it costs the time and memory of copying the whole list (and of what its elements own) every time such a lambda is made, and a change of
`orders` after that is not seen. This is the rule, not a slip: a lambda never refers to a local of its caller, so it can outlive it, go to a thread
or into a field.

To use the list itself, bind it with `on` - the lambda then refers to the object, nothing is copied:

```fire
var orders = new List<int>([30, 10, 20])
var index = new List<int>([0, 1, 2])
index.Sort(func (int a, int b) on orders => this[a] - this[b])   // `this` is the bound list
print(", ".Join(index))                                          // 1, 2, 0
```

For more than one value, put them into an object (a small class with the lists as fields, or the object the method belongs to: `on this`) and bind
that, or pass the list as a parameter of a lambda you call yourself. A lambda bound with `on` must not outlive the object it is bound to (the call of
`Sort` does not). Globals (the variables of the top-level code) are not captured at all, so a lambda there reads them as they are.

### A lambda has an owner

A lambda belongs to an owner like an object (see [Ownership](13-ownership.md)): the scope of the variable it is assigned to first, the object or the list it is
stored in, or the statement when nobody takes it. What it captured belongs to the lambda and dies with it. When its owner ends, the lambda is destroyed:
calling it is a `DestroyedException` ("Access to a destroyed lambda."). A lambda that has to outlive its scope is passed on with `take` (`list.Add(take f)`,
`button.OnClick = take f`) or returned. `copy f` gives a lambda with copies of what it captured, `a on obj` (below) as well. A lambda can go to a thread
(`taking`, `handover`); one bound with `on` then still runs where its target lives (see [Threads](15-threads-and-actors.md#lambdas-in-threads)).

**Who keeps a handler?** Whatever keeps a lambda - an event (`button.OnClick`), a constructor (`new UI.MenuItem("Save", ...)`), a method
(`server.Route(...)`) - takes over what the call owns: a lambda written in the call, a method named there (`this.Save`) or one given with `take f`. A
lambda of a variable, `f` alone, is only referred to and stays with its variable; when the method that declared `f` ends, `f` is gone, and the next
click is a `DestroyedException`. So a local lambda is handed over with `take f`; without `take` it has to live longer than what calls it (a field, a
variable of the top level). A method that keeps a lambda says it with `try take`, and so does one that only passes it on - a plain `h` would leave the
lambda with the call that ends:

```fire
class Item {
    undefined lambda action
    construct(undefined lambda action) { this.action = try take action }
    public undefined Click() { this.action() }
}
class Menu {
    public Item Last
    public undefined Add(undefined lambda action) { this.Last = new Item(try take action) }   // passed on, with its ownership
}
class Program {
    public static undefined Fill(Menu fresh, Menu given, Menu referred) {
        fresh.Add(() => { print("written in the call") })
        var f = () => { print("given with take") }
        given.Add(take f)
        var g = () => { print("never printed") }
        referred.Add(g)              // g stays with Fill and dies with it
    }
}
var a = new Menu()
var b = new Menu()
var c = new Menu()
Program.Fill(a, b, c)
a.Last.Click()                       // written in the call
b.Last.Click()                       // given with take
try { c.Last.Click() } catch (DestroyedException e) { print(e.Message) }   // Access to a destroyed lambda.
```

## `on`: a lambda with an object

`func (...) on obj => ...` binds an object to the lambda: inside, the members of `obj` can be used without `obj.`:

```fire
class Counter {
    public int Count = 0
}
var c = new Counter()
var add = func (int by) on c => { Count = Count + by }
add(2)
add(3)
print(c.Count)                      // 5
```

Unknown names in the body are members of the bound object; local variables, parameters and captured values come first.

`lambda on other` gives a **new** lambda with the same body, bound to another object; the old one stays as it was:

```fire
class Counter {
    public int Count = 0
}
var a = new Counter()
var b = new Counter()
var inc = func () on a => { Count++ }
var incB = inc on b
inc()
incB()
incB()
print(a.Count + " " + b.Count)          // 1 2
```

The value before `on` must be a lambda (otherwise an `ArgumentException`).

`on` is a keyword, and an `on` at the start of a line continues the expression of the line before (as `.` and the binary operators do). A long
lambda can therefore get its binding on the next line - after a lambda literal or after a variable that holds one:

```fire
class Dog {
    public string Name = "Rex"
}
var dog = new Dog()
var h = func () => { print(this.Name) }
    on dog
h()                             // Rex
var other = new Dog()
var again = h
    on other
again()                         // Rex (the Name of other)
```

## Lambdas as fields: callbacks

```fire
class Button {
    string text
    public any OnClick                 // a callback; undefined until one is set
    construct(string text) { this.text = text }
    public undefined Click() {
        if (this.OnClick != undefined) { this.OnClick() }
    }
}
var b = new Button("OK")
b.OnClick = () => print("clicked")
b.Click()
b.OnClick()
```

`obj.Name()` calls the method `Name`; when no class has a method of that name but a field (or property) `Name` can hold a lambda (declared as
`lambda`, `any` or without a type), the lambda in the field is called - also as `OnClick()` inside the class.

Lambdas work well with lists and queries (see [Arrays and lists](07-arrays-and-lists.md#queries-import-linq)) and are the bodies of threads
(see [Threads and actors](15-threads-and-actors.md)).

## `ref` parameters

A lambda can take a variable instead of its value, like a method with a [`ref` parameter](08-classes.md):

```fire
undefined lambda<ref int> grow = (ref int x) => { x = x * 2 }
int size = 21
grow(size)              // no 'ref' at the call
print(size)             // 42
int sizes[] = [1, 2]
grow(sizes[1])          // an element or a field works too
print(sizes[1])         // 4
```

- `ref` stands on both sides or on none, with the **same** type: a `lambda<ref int>` takes no `(int x) => ...`, no `(ref any x) => ...`; a
  `lambda<ref Dog>` no `(ref Animal x) => ...` - the lambda also writes the variable.
- Write `ref` in the lambda: `(ref x) => { x++ }` takes the type from the declaration, `x => { x++ }` is the error `TC002`.
- `grow(5)` throws an `ArgumentException`: there is no variable to change.

## Methods as values

A method named without a call is a function value too: `obj.Method` calls the method on `obj`, `Class.StaticMethod` the static method. Every form
in which a method can be called gives such a reference when the parentheses are left out: a bare `Method` inside its class, `this.Method`,
`obj.child.Method`, an inherited method, a static method through an object (`obj.StaticMethod`), `base.Method`.

```fire
class Window {
    public string Title
    construct(string title) { this.Title = title }
    public undefined OnClick(string who) { print(this.Title + " got " + who) }
    public static int Twice(int x) { return x * 2 }
    public any lambda<string> Handler() { return OnClick }   // the same as this.OnClick
}
class Button {
    List<any lambda<string>> handlers = new List<any lambda<string>>()
    public undefined Subscribe(any lambda<string> h) { this.handlers.Add(try take h) }
    public bool Unsubscribe(any lambda<string> h) { return this.handlers.Remove(h) }
    public undefined Click() { foreach (var h in this.handlers) { h("ok") } }
}
var main = new Window("main")
var button = new Button()
button.Subscribe(main.OnClick)
button.Click()                                  // main got ok
print(button.Unsubscribe(main.Handler()))       // True - an equal reference
int lambda<int> twice = Window.Twice
print(twice(21))                                // 42
int lambda<int> alsoTwice = main.Twice          // the static method: main is not bound
print(twice == alsoTwice)                       // True
```

- **It needs a lambda type to go to** - a variable, field, parameter or return value declared with one. That type chooses the overload: the method
  a call with as many arguments reaches whose parameter types take the type's and whose result fits - the one with exactly the type's parameter
  types first, then one with exactly as many parameters, then one that is not generic. `var f = obj.M`, `any f = obj.M`, `print(obj.M)` or a type
  that fits no overload or several of them equally are the error `TC038`. At an **overloaded call** (`L(int lambda<int> f)` next to
  `L(string lambda<string> f)`) the reference chooses the overload whose lambda type its method fits: `S.L(S.Twice)` with `int Twice(int x)`
  calls the first; an overloaded method that fits several of them is `TC056`, a method that fits none `TC038`.
- The reference calls **exactly the overload chosen there** - also when the values would choose another one at run time (a `lambda<any>` that chose
  `Show(any)` calls it with an int too); an override of that overload in the object's class is called.
- **Default values:** a method whose last parameters have defaults fits a type with fewer parameters - the reference fills in the defaults. Such a
  reference is another function than one to the whole method: the two are not equal.
  **Generic methods** get their type parameters from the type (`int lambda<int> f = obj.Id` calls `Id<int>`); when the type does not give them all:
  `TC038`. A method with a **`ref` parameter** fits a type that writes `ref` there, with the same type:
  `undefined lambda<ref int> f = counter.Bump` (see [below](#ref-parameters)).
- An array and a string work as `obj` too, with the methods of their extensions and their own: `string lambda first = names.Head`,
  `int lambda<string> index = text.IndexOf`. So do a number, a `char`, a `bool`, a `word` and an enum value: `int lambda<> twice = 5.Twice` (with `class extends int`), `bool lambda<> digit = c.IsDigit`,
  `string lambda<> text = n.ToString`. The reference keeps the value it was made with, whatever the variable gets later; two are equal when the method, the value and its type are equal.
- The static methods of the number types are values as well: `int lambda<string> read = int.Parse` ([Strings](06-strings.md#numbers-from-text)).
- `obj.M` is bound to the object like a lambda with `on` (`func (string who) on main => this.OnClick(who)`): the object is not kept alive - a call
  after it is destroyed is a `DestroyedException` - and an override of its class is called. `base.M` is bound to `this` and calls the base class's
  method (not the override), as `base.M()` does. A static method through an object binds nothing: `obj.Twice` equals `Window.Twice`.
- When `obj` is `undefined` or already destroyed, making `obj.M` throws right there - the exception that `obj.M()` would throw (a
  `MissingMemberException`, a `DestroyedException`).
- Two references are equal (`==`, `List.Remove`, a `Dictionary` key) when they refer to the same method on the same object - so a handler is
  unsubscribed with the same expression it was subscribed with (or another form of it: `OnClick` and `this.OnClick`). The method is compared by its
  fully qualified name and parameter types, so an override that writes `Geo.Point` where its base wrote `Point` is the same method (for calls too:
  it overrides, it is no other overload), and so is a method that implements an interface's method with loosely typed parameters (`Handle(any x)`
  for `Handle(int x)`): `obj.Handle` equals `handler.Handle` when `handler` is `obj` seen as the interface. A lambda written by hand is equal only to
  itself.
- When a field or property of the name exists, `obj.Name` is the field. `Class.InstanceMethod` is an error (`E4057`): an instance method needs its
  object. A private method can be referenced only where it could be called (`TC012`).

## Expression trees: `lambda expression<T>`

A parameter of the type `lambda expression<T>` does not get the lambda alone: it gets a **tree** of what the body does - what it reads, compares and
calls - next to the compiled code. A library can translate the tree (a query of a database), show it or run it:

```fire
class Person {
    public int Age
    public string Name
    construct(int a, string n) { this.Age = a; this.Name = n }
}
class Probe<T> {
    public string Show(lambda expression<T> condition) { return condition.ToString() }
    public any Run(lambda expression<T> condition, T x) { return condition.Invoke(x) }
}
var probe = new Probe<Person>()
var min = 18
print(probe.Show(p => p.Age >= min && !(p.Name == undefined)))   // p => ((p.Age >= min) && !(p.Name == undefined))
print(probe.Run(p => p.Age >= min, new Person(20, "Anna")))         // True
```

- In the method the parameter is a `LambdaExpression`: `Parameters`, `Body`, `ResultType`, `Invoke(...)` (the compiled lambda), `Compile()`.
  `lambda expression<A, B>` takes two parameters; `bool lambda expression<T>` fixes the result type.
- The nodes (classes of the prelude, all with `Kind` and `Type`, the type the type checker found): `LambdaExpression`, `ParameterExpression`,
  `MemberExpression` (`IsField`, `IsProperty`), `ConstantExpression` (a literal), `CapturedExpression`, `UnaryExpression`, `BinaryExpression` (`Op` as
  written: `==`, `&&`, ...), `ConditionalExpression`, `CallExpression` (`Target` undefined for a static method of `DeclaringType`), `NewExpression`,
  `IsTypeExpression`, `IndexExpression`, `ConvertExpression` (`x!int`). A nested lambda (`p => p.Orders.Any(o => o.Total > 10)`) is a tree too.
- Everything that does not depend on a parameter is a value: a variable, a member of it (`filter.MinAge`), a call (`Util.Limit()`) becomes a
  `CapturedExpression` with its `Name` (the text) and its `Value` **when the tree is made** (an object as a copy). `tree.Captures()` gives them in order.
- `ToString()` is the body in fire syntax - the same in the VM and in a native program. A visitor walks the tree: derive from `ExpressionVisitor` and
  override `VisitBinary`, `VisitMember`, ... (by default each visits the children); `tree.Accept(visitor)`.
- `Equals` compares the **shape** (kinds, types, operators, names, constants, parameters by their place): a captured value counts by its name, not
  its value - `p => p.Age > min` equals `x => x.Age > min` with another `min`. `GetHashCode` fits it, so a translator can keep what it made of a
  shape in a `Dictionary<LambdaExpression, string>` (an `Expression` is an `IEquatable`).
- Combining: `Expression.And(a, b)` / `Expression.Or(a, b)` (`b`'s parameters become `a`'s; the same number of parameters, else an
  `ArgumentException`), `Expression.Not(a)` - their `Invoke` runs the compiled lambdas (`&&`/`||` short-circuit). `Expression.Replace(tree, part,
  replacement)` gives a new tree in which every part equal to `part` is a copy of `replacement`; derive from `ExpressionRewriter` and override
  `Rewrite(e)` for more (`base.Rewrite(e)` copies a node with its children rewritten). A rewritten tree has no compiled code: its `Invoke` is an
  `ArgumentException`.

```fire
#import "linq"
class Order { public int Total; construct(int t) { this.Total = t } }
class Customer {
    public int Age
    public List<Order> Orders = new List<Order>()
    construct(int a) { this.Age = a }
}
class Trees<T> { public LambdaExpression Keep(lambda expression<T> condition) { return condition } }
var trees = new Trees<Customer>()
var adult = trees.Keep(c => c.Age >= 18)
var hasOrders = trees.Keep(c => c.Orders.Any(o => o.Total > 0))
var both = Expression.And(adult, hasOrders)
print(both.ToString())    // c => ((c.Age >= 18) && c.Orders.Any(o => (o.Total > 0)))
var anna = new Customer(30)
anna.Orders.Add(new Order(5))
print(both.Invoke(anna))  // True
print(adult.Equals(trees.Keep(x => x.Age >= 18)) + " " + adult.Equals(trees.Keep(c => c.Age > 18)))   // True False
```
- Only a lambda written at the call with an expression body goes there (`x => ...`), or a tree that is already made: a parameter
  `lambda expression<T>` of the calling method or a `LambdaExpression` is passed on as it is (`string Show(lambda expression<T> e) { return inner.Show(e) }`).
  A lambda in a variable, one with a block, and an assignment, `++` or `take` in it are the error `TC030`.
- A method can be overloaded for both: `Where(bool lambda<T> f)` next to `Where(lambda expression<T> e)`. A lambda written with an expression body
  goes to the tree (`q.Where(p => p.Age > 3)`), a lambda with a block, a lambda in a variable and a call through `any` go to the lambda, a tree that
  is already made (a `LambdaExpression`) to the tree. LINQ on lists keeps its lambdas: a tree would only cost there. The call has to be one the compiler knows: through `any` the method gets only the code - the
  ArgumentException.
- A tree can be given where a lambda is expected: `bool lambda<Person> f = tree` (also as an argument or a return value) takes its compiled lambda
  (`tree.Invoke`). The other way round is not possible - a lambda in a variable has no tree any more.

## Exercises

1. Write a method `static int[] Map(int values[], int lambda<int> f)` that applies `f` to every element.
2. Store three lambdas `+`, `-` and `*` in an array and apply each of them to `6` and `3`.
3. Write a method `Counter(int start)` that returns a lambda that counts up from `start` on every call. (Hint: a `taking` copy is new in every call -
   hand an object over to the lambda.)
4. Build a small event: a class with a `List<undefined lambda>` of handlers and a method `Raise()` that calls all of them.
