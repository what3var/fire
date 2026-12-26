# Markdown (`#import "markdown"`)

The standard library `markdown` (package `fire-markdown`, project `packages/markdown`) reads Markdown - CommonMark 0.30 with the extensions of GitHub (tables,
task lists, `~~strikethrough~~`, the autolinks `www.x.org` and `https://x.org`) - into a tree, writes HTML of it, and shows it in an interface with the theme of
`ui`: the control `Markdown.MarkdownView`. spark's help and the documentation use it.

![The roadmap in a MarkdownView, dark](../images/ui-markdown.png)

## The tree

```fire
#import "markdown"

var doc = Markdown.Parser.Parse("# Title\n\nSome *text* and `code`.\n\n- [x] done\n- open\n")
print(doc.Dump())                         // Document / Heading 1 / Text "Title" / Paragraph / ...
print(Markdown.Html.Render(doc))          // <h1>Title</h1> <p>Some <em>text</em> and <code>code</code>.</p> ...
foreach (h in doc.Headings()) { print(h.Level + " " + h.PlainText() + " #" + h.Anchor()) }
```

A `Markdown.Node` has a `Kind` (`Markdown.NodeKind`): the blocks `Document`, `Paragraph`, `Heading` (`Level`), `BlockQuote`, `List` (`Ordered`, `Start`,
`Tight`), `ListItem` (`Task`: -1, 0 for `[ ]`, 1 for `[x]`; with `Markdown.Parser.ParseWith(text, true)` also 2 for `[/]` and 3 for `[#]`), `CodeBlock` (`Text`, `Language` - the first word of the info string -, `Info`, `Fenced`),
`ThematicBreak`, `Table`, `TableRow` (`Header`), `TableCell` (`Alignment`), and the inlines `Text`, `Emphasis`, `Strong`, `Strikethrough`, `Code`, `Link`
and `Image` (`Url`, `Title`), `SoftBreak`, `HardBreak`, `Html`. Blocks know their lines in the source (`Line`, `EndLine`, from 0). `Children` belong to
the node, `Parent` is a reference; `PlainText()`, `Anchor()` (the anchor GitHub gives a heading), `Headings()`, `Dump()`.

The parser is the algorithm of the reference implementation commonmark.js: the blocks line by line with the open containers, link reference definitions,
then the inlines with the delimiter stack (the rules of `*` and `_`, links and images inline, by reference, collapsed and shortcut, code spans, entities,
backslash escapes, hard breaks). Tabs are expanded to columns of 4 first. Raw HTML stays text: an inline tag is an `Html` node (the view hides it, `<br>` is a
break), an HTML block is a paragraph. `Markdown.Parser` has the switches `Tables`, `TaskLists`, `Strikethrough`, `Autolinks` (all on) and `TaskMarks` (off: `ParseWith(text, true)` turns it on - the todo marks of spark, see `MarkdownView.TaskMarks`).

Checked against examples of the specifications (CommonMark 0.30 and GFM: thematic breaks, ATX and setext headings, indented and fenced code, paragraphs,
reference definitions, block quotes, list items and lists with tight and loose, tables, task lists, code spans, emphasis, links, images, autolinks, breaks,
entities and escapes): `forge test packages/markdown/markdown.fireproj`, also natively; every document under `docs/` is parsed there as well (3 MB in about
5 s in the VM).

## `MarkdownView`

```fire
#import "markdown"
#import "filesystem"

var fb = new Framebuffer(800, 600)
var win = new Window(fb, "Help")
var ui = new UI.Root(fb, win)
var view = new Markdown.MarkdownView(IO.File.ReadAllText("docs/ui/README.md"))
view.BasePath = "docs/ui"
view.OnLink = (url) => print("link: " + url)
ui.Add(view)
ui.Run()
```

| Member | Meaning |
|---|---|
| `Text` | the Markdown; setting it shows the new document from the top (`Document`: its tree) |
| `BasePath` | the folder relative image paths start from (`""`: only `ImageLoader` gives images) |
| `ImageLoader` | `(url) => ...` gives a `Framebuffer` for an image (the view keeps it, and asks once per address) or `undefined` (the alternative text is shown in a frame) |
| `AddFlow(line, content, width, height, right)` | an element of your own in the text, in front of the block that starts at or after `line`; the text goes around it - at the left, with `right: true` at the right. Without a `height` it is as high as it wants. `ClearFlows()` takes them out |
| `OnLink(url)` | a link was clicked; without a handler a link to `#anchor` scrolls to its heading |
| `Padding`, `HighlightCode` | the space around the document; colours for fire code blocks (```` ```fire ````, the lexer and palette of [ui.code](code.md)) |
| `TaskMarks` | off by default: the task lists of GitHub. On, the todo lists of spark ([notes](../tools/notes.md)): `[ ]`, `[/]` (in progress), `[#]` (blocked) and `[x]` are tasks with rounded boxes (a ground a little darker than the page; `[/]` filled up to the diagonal and its text in the accent colour, `[#]` red, `[x]` filled with its text dimmed and struck through) |
| `Bordered` | on by default: the 1 pixel frame around the view; off for a view that is a part of a bigger picture (the canvas of spark draws containers with it) |
| `ScrollToAnchor(anchor)`, `ScrollToLine(line)`, `ScrollOffset` | move to a heading, to the block of a line of the source, to a pixel row |
| `HeightAt(root, width)`, `LinkAt(root, px, py)` | the height the whole document takes at a width (`root`: for its fonts); the address of the link at a point (`""`: none) |
| `Select(from, to)`, `SelectAll()`, `SelectedText`, `Copy()`, `PlainText` | the selection over the text of the document (Ctrl+A, Ctrl+C, dragging, a double click selects a word) |

The look comes from the theme: the text colour, the accent for links, a background a little off the text field's for code, rules and the head of tables in
between, a bar for quotes; headings are bold and larger (2, 1.5, 1.25, 1, 0.875 times the text; levels 1 and 2 with a rule). With a TrueType font the bold
and italic faces of the family are used when the system has them (`DejaVu Sans Bold`, `... Oblique`), code uses a monospaced font (`DejaVu Sans Mono`,
`Cascadia Mono`, `Consolas`, `Menlo`, ...); with the console font bold is drawn twice. Code blocks wrap at the edge; table columns get their natural
width and shrink when there is not enough room (the cells wrap); a task list shows check boxes instead of bullets.

**Long documents.** The view keeps a box per block of the document. A block is laid out only when it comes into view (and half a screen around it); the
others have an estimated height from their lines in the source. When a block above the view gets its real height, the view moves with it, so the text
under the pointer stays where it is. Drawing takes only the blocks in view. A document of 108 blocks opens at a heading in the middle in
about 0.2 s in the VM.

In markup (the root binds `namespace:md="Markdown"`): `<md:MarkdownView Text="..." BasePath="docs" OnLink="Follow"/>` ([Markup](markup.md)).

Tests: `packages/markdown/testing/view_tests.fire` - pictures against `testing/images/*.png` (light, dark, scrolled to the end, a selection, images), the
virtual layout, selection and copy, links and anchors, the image loader, the wheel.
