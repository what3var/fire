# Examples that are run

Good: the text, a remark behind it, a loop, a remark alone, an exception that the comment names:

```fire
print(1 + 1)                // 2 - a sum
print(1.0 / 3)              // 0.333...
for (int i = 3; i > 0; i--) { print(i) }     // 3, 2, 1
print("x")                  // (any text)
var a = [1]
print(a[3])                 // IndexOutOfBoundsException
```

Wrong, line 17:

```fire
print("a // b")             // a // c
```

An exception that nobody expects, line 24:

```fire
var a = [1]
print(a[1 + 2])
```

It never ends, and nobody runs it:

```fire norun
while (true) { print("again") }
```
