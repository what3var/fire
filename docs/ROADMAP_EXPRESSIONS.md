# Roadmap: expression trees (`lambda expression<T>`)

**Built.** A lambda with an expression body that is passed to a parameter of type `lambda expression<T>` arrives as a tree of nodes (what it reads, compares and
calls) together with its compiled form. How to use it: [Lambdas, "Expression trees"](language/12-lambdas.md#expression-trees-lambda-expressiont). The code: the
parser and the type checker in `native/forge` (the tree rules are `TC030`), the construction of the tree in `native/forge/compilertrees.c`, the node classes in
`native/tables/prelude.fire`. The query builder of `Data` ([docs/data](data/README.md#queries-with-expression-trees)) is its first user.

## Decisions that hold

- A tree assigned to a `lambda` (variable, argument, return) is its compiled lambda; a lambda is not a tree. A call through `any` gets only the lambda, and the
  method throws an `ArgumentException`.
- What does not depend on a parameter is **a value**: it is evaluated when the call evaluates its arguments (an object is copied, as with `taking`) and becomes a
  `CapturedExpression`. The translators rely on that rule: the tree never refers to variables of the caller.
- `x == undefined` is a `BinaryExpression` with a constant `undefined` - no special node.
- The builder is ordinary code (`new BinaryExpression(...)` and so on), so the native backend builds the same trees as the VM.
- A function that makes tree nodes keeps the classes and members it names, like the literal names of reflection: they are found at stripping 3 as well.
- Overloads: a lambda with an expression body goes to `lambda expression<T>`; a block, a variable and `any` go to `lambda<T>`. LINQ on lists keeps its plain
  lambdas: a tree only costs there.

## Open

- The static part of a tree is not a constant per call site yet: the nodes are made at each call (a translator caches by `Equals`, which compares the shape).
