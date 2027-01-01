# The code editor (`#import "ui.code"`)

`ui.code` is a code editor control on top of `ui`: `UI.Code.CodeEditor` is an element like any other (in a panel, a grid, the document area of a
`DockManager`). It knows nothing about a language by itself - what a language brings comes from outside:

* the **colours** from a lexer (`UI.Code.ILexer`; `UI.Code.FireLexer` is the one of fire, `UI.Code.PlainLexer` colours nothing),
* the **diagnostics**, the **folding regions**, the **completion items** and the **hover texts** from the program (for fire from `forge serve`:
  its answers `diagnose`, `folding`, `complete` and `hover`).

```fire
#import "filesystem"
#import "ui.code"

var fb = new Framebuffer(900, 600)
var ui = new UI.Root(fb, new Window(fb, "Editor"))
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

In markup ([Markup](markup.md)) the editor is the element `CodeEditor` of the namespace `UI.Code`: the root binds it (`namespace:code="UI.Code"`) and the generated class imports `ui.code` by itself:

```xml
<code:CodeEditor Name="code" Language="fire" ShowLineNumbers="true" TabSize="4" FontSize="13" WordWrap="true" WrapColumn="100"
            OnChange="Edited" OnCaret="Moved" OnCompletion="Complete" OnHover="Hover" OnSignatureHelp="Signature"/>
```

The handlers get the editor and the arguments of the event: `undefined Complete(any sender, int offset)`, `undefined Hover(any sender, int offset,
int line, int column)`, `undefined Signature(any sender, int offset)`; they answer with `this.code.ShowCompletion(...)` / `ShowHover(...)` /
`ShowSignature(...)`. `Language` is the name of a language (`fire`; anything else: no colours) - a lexer of another language is set from code with
`Lexer`: `editor.Lexer = new UI.Code.FireLexer()` and `editor.Lexer = take lexer` give the lexer to the editor (it goes with the editor, and when another lexer or `Language` replaces it - also in a running window); a lexer that the program keeps in a variable (`editor.Lexer = mine`)
stays the program's ([ownership](README.md#a-setter-that-keeps-an-object)). A find bar of the window is the element `FindBar` (below): `<code:FindBar Name="find" Target="{Expr this.code}"/>` after the editor, or
`FindBar="{Expr this.find}"` on the editor after the bar - either ties the two (`{Expr ...}` is evaluated where the element is made, so the other one
must come first).

## The text

The text is a `UI.TextBuffer` (of `ui`, the same as in `UI.TextArea`): a **piece table** - the text it started with and what was added since are
strings that never change, the text is a list of pieces of them, and an edit splits pieces and adds one; it never copies the whole text - with an
**index of the lines in blocks** of 512 lines (an edit renumbers one block and moves the starts of the blocks behind it). An edit costs about the
same in a file of 10 MB as in one of 10 KB, and only the lines that can be seen are lexed and drawn.

| Member | |
| --- | --- |
| `Text` | the whole text (put together once per edit and kept); setting it is `SetText` |
| `SetText(text)` | a new text: the undo history is cleared, the caret goes to the start |
| `Buffer` | the `UI.TextBuffer`: `Length`, `LineCount`, `LineStart(line)`, `LineEnd(line)`, `LineOf(offset)`, `GetLine(line)`, `Sub(start, count)`, `CodeAt(offset)`, `IndexOf(what, from)`, `Replace(start, count, value)`, `Version` |
| `LineCount`, `GetLine(line)`, `LineOf(offset)`, `ColumnOf(offset)`, `OffsetOf(line, column)` | lines and columns count from 0 |
| `Replace(start, count, value)` | an edit by the program: one step of the undo history (or a part of the open group); every caret moves with the text |
| `InsertText(value)`, `PasteText(text)`, `DeleteAtCarets(back, byWord)`, `NewLine()`, `Indent(back)` | what the keys do, at every caret |
| `OnChange` / `TakeChanged()` | after every edit |
| `ReadOnly`, `TabSize` (4), `InsertSpaces` (true), `AutoIndent` (true) | |

**`AutoIndent`** (with one caret): Enter keeps the indentation of the line, one level more after a `{`; with a `}` right behind the caret that goes onto a line of its own. A `}` typed as the first character of a line goes to the indentation
of the line that opened its block. With a lexer of a language (`Language="fire"`) also: `(` and `[` are treated like `{`; one level more after `=>` and after a `case ...:`; the `:` of a `case` or `default` puts it into its `switch`; Enter in a
`///` comment goes on with `/// ` (on a line of it without text it ends the comment); several lines pasted at the start of a line (only blanks before the caret) go as a block to the indentation of the place. Each is one step of the history.

Line breaks are `"\n"`; `"\r\n"` and `"\r"` from outside become `"\n"`.

## Carets and selections

The editor has one or more selections; each has an anchor and a caret (equal: a caret without a selection). The **primary** one is the last one
added: the view follows it, the completion and the input method work there.

| Member | |
| --- | --- |
| `Caret`, `CaretLine`, `CaretColumn`, `SelectionStart`, `SelectionLength`, `SelectedText` | of the primary selection (`SelectedText`: all of them, one per line, in order) |
| `SetCaret(caret, anchor = -1)`, `Select(start, length)`, `SelectAll()` | one selection again |
| `AddCaret(caret, anchor = -1)`, `CaretCount`, `CaretAt(i)`, `AnchorAt(i)` | more carets; selections that meet are joined |
| `SelectColumn(line0, x0, line1, x1)` | a rectangle over the lines line0 to line1 (with word wrap every row of them), from x0 to x1 (pixels from the start of each row) |
| `SelectRows(row0, x0, row1, x1)` | a rectangle in the rows as they are shown: one selection per row between them, from x0 to x1 (pixels from the start of each row) |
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
`String`, `Comment`, `Preprocessor`, `Operator`, `Name`, `Constant`, `Invalid`, `Char`, `Added` (an added line of a diff), `ClassName`; what no span covers is `Plain`) and gives the state at the start of the
next line. The editor keeps the state of every line in the buffer (an edit forgets the states of the lines it touches) and lexes **incrementally**:
from the first line it does not know, until a state it computes agrees with the one the line had before - from there on the old states hold, up to
the next line an edit touched. It never lexes further than the last line it shows (`Highlighter.Lexed` counts the lines lexed).

`UI.Code.FireLexer` knows the keywords and type words of fire, numbers (with units, `0x..`, `0b..`, `1_000`), strings (`"..."`, `$"...{x}..."`,
`'c'`), comments (`//`, and `/* */` over several lines: state 1), directives (`#import`, `#if`, ...) and operators. The names of
classes, interfaces and enums (`ClassName`) it takes from where they stand - behind `class`, `new`, `is of`, as a base, before a name, in type arguments and casts,
in front of a member (`Math.Round`) -, for it sees one line and knows no declarations; a static field in the middle of a chain (`Shelf.Last.Top`) can be taken for one.

The colours are a `UI.Code.Palette` (`Palette`; by default `Palette.For(theme)`: light or dark after the background of the theme's text fields, and again when the theme changes; one you set yourself stays; a theme
with `Theme.CodeColors` gives its own colours, as [the look of spark](styling.md#the-look-of-spark) does): a brush per kind (`Kind(kind)`) and the brushes of the gutter, the selection, the markers, the diagnostics and the highlights - each can be changed.

## The gutter: line numbers and markers

Left of the text: the **markers** (`ShowMarkers`), the **line numbers** (`ShowLineNumbers`) and the **glyphs of the folding** (`ShowFolding`).

| Member | |
| --- | --- |
| `Markers` | a `UI.Code.Markers`: the kinds of each line, a flag enum `UI.Code.MarkerKind` - `Breakpoint` (a red dot), `BreakpointDisabled` (a ring), `BreakpointConditional` (with a breakpoint: an "=" in it - a condition or a hit count), `BreakpointLog` (with a breakpoint: a diamond instead of the dot - a tracepoint), `Bookmark`, `AnyBreakpoint` (the kinds of a breakpoint); `Set(line, kind, enabled)`, `Toggle`, `Has`, `At(line)` (`None` for a line without one, `.HasFlag(kind)`), `LinesWith(kind)`, `Clear(kind)` (without a kind: all) |
| `ToggleBreakpoint(line)` | what a click on the markers of a line does: a breakpoint of any kind goes, else a plain one comes; `OnMarker(line, kind, on)` hears it |
| `OnGutterMenu(line, holder)` | a right click in the gutter: the program adds the rows of the menu of the line to `holder` (none: no menu; in the text the edit menu stays) |
| `OnEditMenu(holder)` | a right click in the text: the program adds its rows to `holder`, after the edit menu (Undo ... Select all) and a separator |
| `SetDebugLine(line)`, `DebugLine` | the line where the debugger stands (-1: none): an arrow in the gutter and its background; it is scrolled into view |
| `SetDebugFrameLine(line)`, `DebugFrameLine` | the line of the outer frame of the call stack that is looked at (-1: none): a background of its own |

Markers move with their lines when lines are inserted or deleted above them. A click on the line numbers selects the line.

## Diagnostics

`AddDiagnostic(line, column, endLine, endColumn, severity, message)` (severity 1 error, 2 warning, 3 information; the end is exclusive),
`ClearDiagnostics()`, `Diagnostics` (a `UI.Code.Diagnostics`: `Count`, `Get(i)`, `Worst(line)`, `MessageAt(line, column)`). A diagnostic draws a
**squiggle** under its part of the text and a mark in the gutter; when the pointer rests on it and there is no `OnHover`, its message is shown.
Diagnostics move with their lines like markers until the program sets new ones (for the text as it is then).

## Word wrap

`WordWrap` (false) breaks a line that is longer than the view into **rows**: after the last space that fits (the spaces stay at the end of the row), a
word longer than a row where the row is full. `WrapColumn` (0) breaks at that many characters (of the width of `0`) when that is less than the view.
There is no horizontal scroll bar then.

* The gutter shows the line number, the markers and the glyph of the folding on the **first** row of a line; the rows after it have an arrow (the wrap
  indicator) there.
* The carets go by rows: Up/Down to the row above/below at the same x, Home to the start of the row first (on the first row: the indentation, then the
  start of the line), End to the end of the row first, then to the end of the line. A click past the end of a row that goes on puts the caret before
  its last character (the offset at the break is the start of the next row). Selections, the places found, the brackets and the squiggles are drawn
  per row. A **rectangular selection** is one of rows too: Alt+drag, Alt+Shift+click and Alt+Shift+arrows go from row to row as Up/Down do, and x
  counts from the start of each row - a line that takes three rows has a piece of the rectangle in each of them (the row's columns x0 to x1), not one
  piece at the line's columns. A row that goes on ends before its last character for the rectangle as for a click.
* The rows of every line are measured when the width changes (a line that fits in the console font costs nothing but its length), and for the lines an
  edit touches: `UI.Code.Wrapping` keeps the rows per line with sums per block of 256 lines, so the row of a line and the line of a row need no walk over
  the text. An edit within a line costs one block; one that adds or removes lines renumbers the blocks behind it. Folding works with it: a collapsed
  region takes the rows of its first line.
* `RowCount()`, `RowOf(offset)`, `RowOfLine(line)`, `LineOfRow(row)`, `RowsOfLine(line)`, `SubStart(line, sub)`/`SubEnd(line, sub)` (where the row k of a
  line starts and ends), `Wrapping()` (the rows are measured: after the first layout).

`UI.TextArea` has its own `WordWrap` (controls.md).

## Folding

The regions come from outside: `SetFolding(starts, ends)` with the first and the last line of each (serve's `folding` answer: `startLine`/`endLine`).
A collapsed region hides its lines after the first; the line shows a box with `...` behind it. Regions that start on the same line as before keep
their state when they are set again (after every edit, when serve answers anew), and they move with the text in between.

| Member | |
| --- | --- |
| `ToggleFold(line)`, `Fold(line, collapsed)`, `FoldAll(collapsed)` | a click on the glyph toggles; Ctrl+Shift+[ folds and Ctrl+Shift+] opens the region around the caret |
| `Folding` | a `UI.Code.Folding`: `Count`, `At(line)`, `IsCollapsed(line)`, `IsHidden(line)`, `RowOfLine(line)`, `LineOfRow(row)`, `RowCount(lines)` |
| `OnFold(line, collapsed)` | after the user folded or opened one |

The carets never stay in hidden lines; Left/Right step over a folded region, Up/Down go by the rows that are shown; finding a place or `GoTo` opens
the regions around it.

## Regions that #if leaves out

`SetInactiveRegions(starts, ends)` (pairs of first and last line, from 0) greys the lines that the conditions of `#if`/`#elif`/`#else` leave out (the
colours of the lexer are not used there); `IsInactive(line)`, `InactiveCount`. They move with their lines until they are set anew. `forge serve`
answers them: the request `inactive` gives `[{"start","end"}]` (lines from 1) for a VM run on this machine - the symbols of the host (`linux`, `posix`,
`windows`, `macos`, `vm`, `word64`) and the `#define`/`#undef` of the file above the line (FORGE_SERVE.md).

## Completion and hover

The editor asks, the program answers:

* `OnCompletion(offset)` is called at Ctrl+Space, after a typed `.` and at the first letter of a word (`AutoComplete`, true). The program answers
  - then or later, when serve answered - with `ShowCompletion(items, start)`: a `List<UI.Code.CompletionItem>` (`Label`, `Detail` at the right,
  `Insert` - "" is the label -, `Kind` and `Data` for the program) and where the word starts that they complete (-1: the word at the caret). The
  list shows the items that start with what is typed after `start`, then those that contain it (case does not matter), and follows the typing; it
  closes when the caret leaves the word. Up/Down/Page Up/Page Down choose, Enter or Tab (or a click) takes the item, Escape closes;
  `CompletionOpen()`, `CloseCompletion()`, `AcceptCompletion()`.
* `OnHover(offset, line, column)` is called when the pointer rested for `HoverDelay` (500 ms, the clock of the root; a time value - `0.5s`, a `TimeSpan` - or milliseconds, it reads as milliseconds) on the text; the program
  answers with `ShowHover(text, offset)` (several lines separated by `"\n"`). The box closes when the pointer leaves the word and the box, a key comes or a click lands.
  `HoverAt(px, py)` asks at once.
* `ShowHovers(items, selected, offset)` answers with all the overloads of a method: a `List<UI.Code.SignatureItem>` (`Label`, `Parameters`, `Documentation`; the box keeps copies). The box shows one of them, with
  `2/3` between two arrows before it; Up/Down, the wheel over the box and a click on an arrow show the others, around the ends.
* `OnCtrlClick(offset)` (code only, not in markup) is called after a click with Ctrl (Cmd on macOS, `UI.Keyboard.Shortcut`) on the text: the caret
  is put there first, nothing is selected - a program goes to the definition of the name (spark). Without a handler Ctrl+click is an ordinary click.

## Signature help

A box of its own (`UI.Code.SignatureBox`), not the hover: it floats **above** the line of the caret (below it when there is no room) and stays while
the caret is in the brackets of the call.

* `OnSignatureHelp(offset)` is called after a typed `(` and `,`, at Ctrl+Shift+Space, and - while the box is open - after every edit and every move of the
  caret inside the call (so that the active parameter follows the typing). The program answers with
  `ShowSignature(label, parameters, active, documentation = "")`: the label (`"Draw(int x, int y, Brush brush)"`), the parameters as they are written
  in it (each is looked for after the one before), the one being typed (from 0) - drawn in colour and underlined - and lines of documentation below.
  `""` closes it.
* `ShowSignatures(items, selected, active)` answers with all the overloads, as `ShowHovers` does: `selected` is the one that fits what is typed. Up/Down, the wheel over the box and its arrows
  switch; an overload chosen so stays (by its label) while the caret is in the call, also when the program answers again. With one signature Up/Down move the caret as always.
* The box closes when the caret leaves the call (a `)` typed, a click elsewhere), at Escape, or when the program answers `""`. `SignatureOpen()`,
  `CloseSignature()`.
* For the program: `CallAt(offset)` - the `(` of the call whose brackets hold the offset (brackets in strings and comments do not count) - and
  `ArgumentAt(paren, offset)` - which argument the offset is in (commas inside inner brackets, strings and comments do not count). serve's `signature`
  answer has `paren` and `active` as well.

## Find and replace

| Member | |
| --- | --- |
| `Find(text, matchCase, wholeWord, useRegex)` | every place of the text (or of a pattern of the `regex` package, [regex](../stdlib/regex.md)): they are highlighted, the first at or after the caret is selected; the number of places (`SearchError`: why a pattern could not be read) |
| `FindNext()`, `FindPrevious()` | F3 / Shift+F3: the next/previous place, around the end |
| `ReplaceCurrent(replacement)` | replaces the selected place and goes to the next one |
| `ReplaceMany(starts, lengths, values)` | many replacements at once (offsets in the text as it is, ascending) - one step of the history, one `OnChange`; the selections and the marks of the lines go with their text |
| `ReplaceAll(replacement)` | every place - **one** step of the history; with a pattern `$0`/`$&`, `$1` ... `$99`, `${name}`, `$$` in the replacement |
| `MatchCount`, `CurrentMatch`, `ClearSearch()` | |

The places follow the text: after an edit they are looked for again when they are drawn.

### The find bar

`UI.Code.FindBar` is the bar of these calls: a field for the text, the switches **Aa** (match case), **W** (whole word) and **.\*** (a pattern),
how many places there are ("3 of 12", "No results", "Error" for a pattern that cannot be read), previous/next, close, and in the replace mode a field
for the replacement with **Replace** and **All**. Every place is highlighted while it is open; the text is looked for as it is typed.

* **Ctrl+F** in the editor opens it (the selection - one line - or the word at the caret goes into the field, selected), **Ctrl+H** with the
  replacement. Without a bar of the program the editor makes its own and shows it over its top right corner (it follows the editor when it moves).
* Keys in the bar: Enter / Shift+Enter (F3 / Shift+F3) the next/previous place, Enter in the replacement replaces the current place, Ctrl+Alt+Enter
  replaces all (one step of the undo history), Alt+C / Alt+W / Alt+R the switches, Ctrl+F / Ctrl+H the other mode, **Escape** closes it: the places are
  no longer highlighted and the focus goes back to the editor (Escape in the editor closes it as well).
* A bar of the program: `new UI.Code.FindBar(target)` (or `editor.FindBar = bar`, or `bar.Target = editor`) placed anywhere - Escape hides it
  (`Visible`), Ctrl+F shows it again. In markup: `<code:FindBar Name="find" Target="{Expr this.code}" MatchCase="true" OnClose="Closed"/>`.
* Members: `Open(replacing, text)`, `Close()`, `Search()`, `Next()`, `Previous()`, `ReplaceOne()`, `ReplaceEvery()`, `FindText`, `ReplaceText`,
  `MatchCase`, `WholeWord`, `UseRegex`, `ReplaceMode`, `CountText`, `OnClose`; the editor: `FindBar`, `OpenFind(replacing)`, `FindOpen()`.

![The editor's own find bar over its corner, the places highlighted](../../packages/ui.code/testing/images/findbar.png)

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
| Ctrl+F, Ctrl+H, Ctrl+Shift+Space | the find bar, with the replacement; the signature of the call |

`MatchBrackets` (true) marks the bracket at the caret and its partner, `HighlightCurrentLine` (true) the line of the caret. Brackets in strings and
comments (the kinds the lexer gives them) do not count, and a bracket in a string or a comment has no partner; with `PlainLexer` every bracket counts.
`KindAt(offset)` gives the `TokenKind` of a character.

## Input methods

An input method (Chinese, Japanese, Korean, accents by dead keys on some systems) sends its **composition** before the finished text
(`EventType.TextEditing`, which `UI.Root` hands to the element with the focus as `TextEditing(root, text, cursor, length)`). The editor shows it
at the primary caret, underlined, the rest of the line moved aside, and tells the window where the caret is (`Root.SetTextInputArea`), so that the
input method shows its candidates there; the finished text comes as `TextInput` and replaces the composition. `Composition` is what is being
composed. (Tested headless; with real input methods - IMM, ibus/fcitx, macOS - it still has to be tried.)

## Tests

`forge test packages/ui.code/ui.code.fireproj` (also `--engine native`): the buffer against a plain string with random edits, undo groups and
several carets, folding, markers and diagnostics that move with their lines, the incremental lexer (how many lines it lexes again), find and
replace, the rows of word wrap; and the editor in a root without a window driven by `Dispatch` - keys, the mouse in the gutter and the text,
rectangular selection (also in the rows of word wrap: `wraprect.png`), the completion list and the hover box, the input method, word wrap (rows, carets, folding, partial repaints), the find bar,
signature help, brackets in strings, regions of `#if` - with pictures of the root compared against `packages/ui.code/testing/images/*.png`
(`FIRE_UPDATE_IMAGES=1` writes them anew; a picture that differs is written next to it as `<name>.actual.png`).
