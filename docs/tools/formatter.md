# Formatting code

forge puts the indentation and the blanks of `.fire` and `.fxml` files in order. The rules are fixed; there are no options.

```
forge format main.fire Window.fxml       formats the files
forge format app.fireproj                every .fire and .fxml file of the project (a solution: of its projects)
forge format app.fireproj --check        changes nothing, lists what would change
```

In spark: *Edit > Format Document* (`Shift+Alt+F`) and *Edit > Format Selection* (`Ctrl+Shift+Alt+F`: the lines of the selection), also in the right-click menu of the code editor and
of the text of the markup editor. It is one step of undo; the caret and the breakpoints stay with their text. For other documents both are disabled.

| Exit code | Meaning |
|---|---|
| 0 | done; with `--check`: everything is formatted |
| 1 | a file was left as it is (it has a syntax error); with `--check` also: a file is not formatted |
| 2 | the command line is wrong |

## Only white space changes

After formatting, forge compares the result with the source: the same tokens, comments and directives, and the same syntax tree. If anything differs, the file stays as it is
and forge says so. A file with a syntax error is not touched either (`main.fire(12): not formatted: ...`). Formatting a second time changes nothing.

The line breaks are yours: no line is broken or joined. What is inside a string, a raw string, an interpolation, a comment or an inline C body stays
as it is. Line ends (`\n` or `\r\n`), a byte order mark, and a missing or present line break at the end are kept.

## The rules for `.fire`

**Indentation**

- 4 blanks per level; tabs become blanks.
- The content of `{ }`, and of a `(`, `[` or `{` that ends its line, is one level further in; the closing bracket stands at the level of the line that opened it.
- `case` is one level inside `switch`, its statements one level further.
- The body of an `if`, `else`, `for`, `foreach` or `while` without braces on the next line: one level.
- A line that continues a statement keeps its distance to the first line of the statement, at least 4 blanks. After an open bracket that is followed by a value, the lines keep their place
  below that value.
- Directives (`#if`, `#import`, ...) keep their own indentation. The branches of `#if` are laid out independently.

**Blanks**

- One around operators (`a + b`, `x = 1`, `class A : B`, `=>`, `? :`), after `,` and `;`, after `if`, `for`, `while`, `switch`, `catch`, `return` and the like, before `{`, and inside `{ }` on one line.
- None between a name and its `(`, inside `( )` and `[ ]`, after a sign or `!` in front of a value, around `.`, in type arguments (`List<int>`).
- Units stay as they are written (`float:m/s`); they mean something else with blanks.
- Blanks at the end of a line go away. At most two blank lines in a row stay.

**Columns that you aligned stay aligned**

- A comment behind code keeps its distance to the code.
- In consecutive lines, pieces that begin (numbers also: end) in the same column, with at least two blanks in front of one of them, are a column and stay one:

  ```fire
  int  a   = 1    // the comments of consecutive
  int  bcd = 22   // lines stay aligned
  ```

- Several wider gaps after commas on one line are groups and stay: `[1, 2,   3, 4,   5, 6]`.
- A line with only a comment goes with the line below it, or stays in the column of the comment behind the code above it.

## The rules for `.fxml`

- 2 blanks per level of elements.
- Attributes on lines of their own stand below the first attribute; when the first one is on a line of its own as well, two levels in.
- The blanks between attributes on one line stay (they are often columns).
- A [switch](../ui/markup.md#switches) stays one: `Docked` does not become `Docked="true"`, nor the other way round.
- Text content, comments and `CDATA` are not changed.

## For tools

`forge serve` has the request `format` for a document or a part of it: [FORGE_SERVE](../spec/FORGE_SERVE.md).
