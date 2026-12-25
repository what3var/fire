# Good and bad examples

```fire
class Dog { public string Name = "Rex" }
```

It goes on from the block before it, so it is good:

```fire
print(new Dog().Name)
```

Not known anywhere, line 16:

```fire
var a = 1
print(cat)
```

A warning, line 21:

```fire
any v = "x"; int n = v
```

The marks that are right:

```fire fragment
cat.Purr()
```

```fire outline
class Cat { construct(string name) { ... } }
```

```fire error TC001
int n = "x"
```

A fragment with a mistake that is no missing name, line 41:

```fire fragment
cat.Purr(..)
```

A fragment that is a program, line 47:

```fire fragment
print(1)
```

Another code than the named one, line 53; an unknown word, line 57:

```fire error E4027
int n = "x"
```

```fire fragmnet
print(1)
```
