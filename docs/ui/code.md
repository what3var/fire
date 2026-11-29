# The code editor (`#import "ui.code"`)

`ui.code` is a code editor control on top of `ui`: `UI.Code.CodeEditor` is an element like any other (in a panel, a grid, the document area of a
`DockManager`). It knows nothing about a language by itself - what a language brings comes from outside:

* the **colours** from a lexer (`UI.Code.ILexer`; `UI.Code.FireLexer` is the one of fire, `UI.Code.PlainLexer` colours nothing),
* the **diagnostics**, the **folding regions**, the **completion items** and the **hover texts** from the program (for fire from `forge serve`:
  its answers `diagnose`, `folding`, `complete` and `hover`).

```fire
#import "ui.code"

var ui = new UI.Root(new Framebuffer(900, 600), new Window(...))
var editor = new UI.Code.CodeEditor(IO.File.ReadAllText("main.fire"), 0, 0, 900, 600)
editor.Lexer = new UI.Code.FireLexer()
editor.SetFolding([2, 6], [11, 9])                 // pairs of first and last line (from 0)
editor.AddDiagnostic(14, 0, 14, 4, 1, "'prnt' is not known")
editor.OnCompletion = func (int offset) on editor => {
    var items = new List<UI.Code.CompletionItem>()
    items.Add(new UI.Code.CompletionItem("print", "builtin"))
    this.ShowCompletion(items)                      // filtered by what is typed while it is open
}
ui.Add(editor)
ui.SetFocus(editor)
ui.Run()
```

![The editor with colours, a breakpoint, the line of the debugger, a folded region, places found and diagnostics](../../packages/ui.code/testing/images/editor.png)

In markup ([Markup](markup.md)) the editor is the element `CodeEditor`; the generated class imports `ui.code` by itself:

```xml
<CodeEditor Name="code" Language="fire" ShowLineNumbers="true" TabSize="4" FontSize="13"
            OnChange="Edited" OnCaret="Moved" OnCompletion="Complete" OnHover="Hover"/>
```

The handlers get the editor and the arguments of the event: `undefined Complete(any sender, int offset)`, `undefined Hover(any sender, int offset,
int line, int column)`; they answer with `this.code.ShowCompletion(...)` / `ShowHover(...)`. `Language` is the name of a language (`fire`; anything
else: no colours) - a lexer of another language is set from code with `Lexer`.

## The text

The text is a `UI.TextBuffer` (of `ui`, the same as in `UI.TextArea`): a **piece table** - the text it started with and what was added since are
strings that never change, the text is a list of pieces of them, and an edit splits pieces and adds one; it never copies the whole text - with an
**index of the lines in blocks** of 512 lines (an edit renumbers one block and moves the starts of the blocks behind it). An edit costs about the
same in a file of 10 MB as in one of 10 KB, and only the lines that can be seen are lexed and drawn.

| Member | |
| --- | --- |
| `Text` | the whole text (put together once per edit and kept); setting it is `SetText` |
| `SetText(text)` | a new text: the undo history is cleared, the caret goes to the start |
| `Buffer` (`buffer`) | the `UI.TextBuffer`: `Length`, `LineCount`, `LineStart(line)`, `LineEnd(line)`, `LineOf(offset)`, `GetLine(line)`, `Sub(start, count)`, `CodeAt(offset)`, `IndexOf(text, from)`, `Replace(start, count, text)`, `Version` |
| `LineCount`, `GetLine(line)`, `LineOf(offset)`, `ColumnOf(offset)`, `OffsetOf(line, column)` | lines and columns count from 0 |
| `Replace(start, count, text)` | an edit by the program: one step of the undo history (or a part of the open group); every caret moves with the text |
| `InsertText(text)`, `PasteText(text)`, `DeleteAtCarets(back, byWord)`, `NewLine()`, `Indent(back)` | what the keys do, at every caret |
| `OnChange` / `TakeChanged()` | after every edit |
| `ReadOnly`, `TabSize` (4), `InsertSpaces` (true), `AutoIndent` (true) | |

Line breaks are `"\n"`; `"\r\n"` and `"\r"` from outside become `"\n"`.

## Carets and selections

The editor has one or more selections; each has an anchor and a caret (equal: a caret without a selection). The **primary** one is the last one
added: the view follows it, the completion and the input method work there.

| Member | |
| --- | --- |
| `Caret`, `CaretLine`, `CaretColumn`, `SelectionStart`, `SelectionLength`, `SelectedText` | of the primary selection (`SelectedText`: all of them, one per line, in order) |
| `SetCaret(offset, anchor = -1)`, `Select(start, length)`, `SelectAll()` | one selection again |
| `AddCaret(offset, anchor = -1)`, `CaretCount`, `CaretAt(i)`, `AnchorAt(i)` | more carets; selections that meet are joined |
| `SelectColumn(line0, x0, line1, x1)` | a rectangle: one selection per row between the two lines, from x0 to x1 (pixels from the start of the text) |
| `GoTo(line, column)` | the caret there; the folds around it open, it is scrolled into view |
| `OnCaret` | after a caret moved |

Typing, Backspace/Delete, Tab, pasting go to every caret at once (one step of the history). Pasting as many lines as there are carets gives each
caret one line.

## Undo in groups

`Undo()` (Ctrl+Z) takes back a step, `Redo()` (Ctrl+Y, Ctrl+Shift+Z) does it again; `CanUndo`, `CanRedo`. Typing is one step per word (while it goes
on within a second at the same place), deleting characters one by one likewise. Everything between `BeginGroup()` and `EndGroup()` (they nest) is
**one** step, however many edits it makes - a replace-all, typing with several carets, indenting a block, a refactoring of the program. A step
remembers the selections before and after it.

## Colours: the lexer

```fire
interface ILexer {
    defined int StartState()
    defined int Lex(string line, defined int state, UI.Code.Spans spans)
}
```

A lexer works line by line: given the state at the start of a line (a number it chooses - inside a block comment, inside a string over several
lines ...) and the line, it fills `spans` with pieces (`spans.Add(start, length, kind)`, kinds of `UI.Code.TokenKind`: `Keyword`, `Type`, `Number`,
`String`, `Comment`, `Preprocessor`, `Operator`, `Name`, `Constant`, `Invalid`; what no span covers is `Plain`) and gives the state at the start of the
next line. The editor keeps the state of every line in the buffer (an edit forgets the states of the lines it touches) and lexes **incrementally**:
from the first line it does not know, until a state it computes agrees with the one the line had before - from there on the old states hold, up to
the next line an edit touched. It never lexes further than the last line it shows (`highlighter.Lexed` counts the lines lexed).

`UI.Code.FireLexer` knows the keywords and type words of fire, numbers (with units, `0x..`, `0b..`, `1_000`), strings (`"..."`, `$"...{x}..."`,
`'c'`), comments (`//`, and `/* */` over several lines: state 1), directives (`#import`, `#if`, ...) and operators.

The colours are a `UI.Code.Palette` (`Palette`; by default `Palette.For(theme)`: light or dark after the background of the theme's text fields): a
brush per kind (`Kind(kind)`) and the brushes of the gutter, the selection, the markers, the diagnostics and the highlights - each can be changed.

## The gutter: line numbers and markers

Left of the text: the **markers** (`ShowMarkers`), the **line numbers** (`ShowLineNumbers`) and the **glyphs of the folding** (`ShowFolding`).

| Member | |
| --- | --- |
| `markers` | a `UI.Code.Markers`: bits per line - `Markers.Breakpoint()` (a red dot), `Markers.BreakpointDisabled()` (a ring), `Markers.Bookmark()`; `Set(line, kind, on)`, `Toggle`, `Has`, `At(line)`, `LinesWith(kind)`, `Clear(kind)` |
| `ToggleBreakpoint(line)` | what a click on the markers of a line does; `OnMarker(line, kind, on)` hears it |
| `SetDebugLine(line)`, `DebugLine` | the line where the debugger stands (-1: none): an arrow in the gutter and its background; it is scrolled into view |

Markers move with their lines when lines are inserted or deleted above them. A click on the line numbers selects the line.

## Diagnostics

`AddDiagnostic(line, column, endLine, endColumn, severity, message)` (severity 1 error, 2 warning, 3 information; the end is exclusive),
`ClearDiagnostics()`, `diagnostics` (a `UI.Code.Diagnostics`: `Count`, `Get(i)`, `Worst(line)`, `MessageAt(line, column)`). A diagnostic draws a
**squiggle** under its part of the text and a mark in the gutter; when the pointer rests on it and there is no `OnHover`, its message is shown.
Diagnostics move with their lines like markers until the program sets new ones (for the text as it is then).

## Folding

The regions come from outside: `SetFolding(starts, ends)` with the first and the last line of each (serve's `folding` answer: `startLine`/`endLine`).
A collapsed region hides its lines after the first; the line shows a box with `...` behind it. Regions that start on the same line as before keep
their state when they are set again (after every edit, when serve answers anew), and they move with the text in between.

| Member | |
| --- | --- |
| `ToggleFold(line)`, `Fold(line, collapsed)`, `FoldAll(collapsed)` | a click on the glyph toggles; Ctrl+Shift+[ folds and Ctrl+Shift+] opens the region around the caret |
| `folding` | a `UI.Code.Folding`: `Count`, `At(line)`, `IsCollapsed(line)`, `IsHidden(line)`, `RowOfLine(line)`, `LineOfRow(row)`, `RowCount(lines)` |
| `OnFold(line, collapsed)` | after the user folded or opened one |

The carets never stay in hidden lines; Left/Right step over a folded region, Up/Down go by the rows that are shown; finding a place or `GoTo` opens
the regions around it.

## Completion and hover

The editor asks, the program answers:

* `OnCompletion(offset)` is called at Ctrl+Space, after a typed `.` and at the first letter of a word (`AutoComplete`, true). The program answers
  - then or later, when serve answered - with `ShowCompletion(items, start)`: a `List<UI.Code.CompletionItem>` (`Label`, `Detail` at the right,
  `Insert` - "" is the label -, `Kind` and `Data` for the program) and where the word starts that they complete (-1: the word at the caret). The
  list shows the items that start with what is typed after `start`, then those that contain it (case does not matter), and follows the typing; it
  closes when the caret leaves the word. Up/Down/Page Up/Page Down choose, Enter or Tab (or a click) takes the item, Escape closes;
  `CompletionOpen()`, `CloseCompletion()`, `AcceptCompletion()`.
* `OnHover(offset, line, column)` is called when the pointer rested `HoverDelay` milliseconds (500, the clock of the root) on the text; the program
  answers with `ShowHover(text, offset)` (several lines separated by `"\n"`; the signature of a call works the same way). The box closes when the
  pointer moves, a key comes or a click lands. `HoverAt(x, y)` asks at once.

## Find and replace

| Member | |
| --- | --- |
| `Find(text, matchCase, wholeWord, useRegex)` | every place of the text (or of a pattern of the `regex` package, [regex](../stdlib/regex.md)): they are highlighted, the first at or after the caret is selected; the number of places (`SearchError`: why a pattern could not be read) |
| `FindNext()`, `FindPrevious()` | F3 / Shift+F3: the next/previous place, around the end |
| `ReplaceCurrent(replacement)` | replaces the selected place and goes to the next one |
| `ReplaceAll(replacement)` | every place - **one** step of the history; with a pattern `$0`/`$&`, `$1` ... `$99`, `${name}`, `$$` in the replacement |
| `MatchCount`, `CurrentMatch`, `ClearSearch()` | |

The places follow the text: after an edit they are looked for again when they are drawn. The search box itself is the program's (a `TextBox` and
the calls above).

## Keys and mouse

| | |
| --- | --- |
| arrows, Home/End, Page Up/Down, Ctrl+Home/End | as in a `TextArea`; Home goes to the indentation first, then to the start of the line; with Shift they select |
| Ctrl+Left/Right, Ctrl+Backspace/Delete | by words |
| Enter | a line break with the indentation of the line - one level more after `{` (a `}` right behind the caret goes onto a line of its own) |
| Tab, Shift+Tab | spaces to the next tab stop; with a selection over several lines every line one level in or out |
| Backspace in the indentation | back to the previous tab stop |
| Ctrl+A/C/X/V, Ctrl+Z/Y | select all, the clipboard, undo/redo |
| Alt+click, Ctrl+Alt+Up/Down | another caret there / on the row above or below |
| Alt+drag, Alt+Shift+arrows, Alt+Shift+click | a rectangular selection |
| Escape | closes the completion; several carets: only the primary one stays |
| double/triple click | a word / the line (dragging then goes by words/lines) |
| Ctrl+Space, F3/Shift+F3, Ctrl+Shift+[ / ] | completion, the next/previous place found, fold/unfold |

`MatchBrackets` (true) marks the bracket at the caret and its partner, `HighlightCurrentLine` (true) the line of the caret.

## Input methods

An input method (Chinese, Japanese, Korean, accents by dead keys on some systems) sends its **composition** before the finished text
(`EventType.TextEditing`, which `UI.Root` now hands to the element with the focus as `TextEditing(root, text, cursor, length)`). The editor shows it
at the primary caret, underlined, the rest of the line moved aside, and tells the window where the caret is (`Root.SetTextInputArea`), so that the
input method shows its candidates there; the finished text comes as `TextInput` and replaces the composition. `Composition` is what is being
composed. (Tested headless; with real input methods - IMM, ibus/fcitx, macOS - it still has to be tried.)

## Tests

`forge test packages/ui.code/ui.code.fireproj` (also `--engine native`): the buffer against a plain string with random edits, undo groups and
several carets, folding, markers and diagnostics that move with their lines, the incremental lexer (how many lines it lexes again), find and
replace; and the editor in a root without a window driven by `Dispatch` - keys, the mouse in the gutter and the text, rectangular selection, the
completion list and the hover box, the input method - with pictures of the root compared against `packages/ui.code/testing/images/*.png`
(`FIRE_UPDATE_IMAGES=1` writes them anew; a picture that differs is written next to it as `<name>.actual.png`).
