# Notes: todo lists and project overviews

IDEs know projects and solutions, but not the notes that belong to them. spark keeps two kinds of notes next to a project (or a solution), as plain Markdown files that
live in the repository with the code:

- a **todo list** (`notes/todo.md`), shown and edited in the tool window **Todo**,
- a **project overview** (`notes/overview.xmd`), a canvas: a surface with text, containers, drawings and lines (**Project → Overview** opens it, and makes it
  when it does not exist yet).

Both are Markdown that any other program shows sensibly: what spark needs on top of Markdown is written so that other renderers (GitHub, other editors) hide it. A canvas
has the extension `.xmd`, so that spark knows it at once; its content is Markdown all the same.

Status: spark has the todo list and the canvas in part; where it differs from the text below, the last section says so: see [spark in fire](#spark-in-fire-what-is-there-and-what-is-not).

## The folder `notes/`

The notes of a project are in the folder **`notes/`** next to its `.fireproj`; the notes of a solution in `notes/` next to its `.firesln`. The folder does not exist at first: it is made
when the first entry is written (the first task in the Todo window, the first overview). The Solution Explorer always shows the folder of a project (and, before the projects, that of the solution, unless a project has the same folder): before it
exists as a pale row; a double click on it opens the overview (`notes/overview.xmd`) and so makes the folder and the canvas.

```
App/
  App.fireproj
  main.fire
  notes/
    todo.md
    overview.xmd
All.firesln
notes/
  todo.md            the todo list of the solution
```

`"notes": "docs/notes"` in the `.fireproj` (or the `.firesln`) puts the folder somewhere else; the path is relative to that file. Markdown files are not code, so the notes are
content of the project ([Projects and solutions](projects.md)): they are not compiled and change nothing in a build.

## Todo lists

### The format

A todo list is a Markdown task list. Headings group the tasks, indented tasks are subtasks:

```markdown
# Todo

## Circuits
- [ ] Show the probe values in a tooltip
- [/] Falstad import: group linked pots
  - [x] Parser
  - [ ] Dialog
- [#] Tube models: waiting for real measurements
- [x] RC sample

## Docs
- [ ] CIRCUITS.md in English
```

| Mark | State | In spark (the Todo window and the Markdown preview) |
|---|---|---|
| `[ ]` | open | an empty box |
| `[/]` | in progress | a box filled up to the diagonal; the text in the accent colour |
| `[#]` | blocked (a stopper) | a red box; in the Todo window a red row, first in its group |
| `[x]` | done | a filled box; the text dimmed and struck through (`[X]` is read as done, too) |

The boxes have rounded corners and a filling a little darker than their outline. `[ ]` and `[x]` are the task lists of GitHub; `[/]` and `[#]` are shown there as text
in front of the task, which stays readable.

A task is a list item (`-`, `*`, `+` or `1.`, `1)`) that starts with one of the marks. A heading of level 2 or deeper starts a group; the heading of level 1 is the title of the
list. Everything else in the file - paragraphs, notes below a task, list items without a mark, code blocks - belongs to the file and is kept as it is; the Todo window does not
show it.

### Writing back

The Todo window changes the file **only where something changed**, so the file can be edited by hand, too:

- a new state changes the character between the brackets, nothing else;
- a changed text replaces the text of that one line;
- a new task goes below the last task of its group (a group that does not exist yet is added at the end of the file, a list without groups gets the task at its end);
- deleting a task deletes its line and the lines of its subtasks and notes (the lines that are indented below it).

The line endings of the file are kept (`\n` or `\r\n`). When the first task is written, the file is made with a title: `# Todo` followed by the task.

spark watches the files: a change from outside (a `git pull`, another editor) is read again at once.

### The Todo window

**View → Todo** (and **Project → Todo List**) shows the todo list of the **active project**: the window follows the project of the active document. The box at the top of the
window chooses otherwise: **Active project** (the first entry: follow the active document), the **solution** (for what concerns all projects) or a project by name. A project
that is chosen stays until *Active project* is chosen again - it does not follow the active document then. **Todo List** from the notes row of a project (or of the solution)
in the Solution Explorer chooses that project (or the solution) the same way, and shows it in the box; **Project → Todo List** goes back to following the active project.

- A click on the mark of a task moves it on: open → in progress → done → open (a blocked task becomes open). **Blocked** is set in the context menu (so that it is not set by
  mistake), as are the other states.
- A double click on the text edits it in place; Enter keeps the change, Esc throws it away.
- The box at the bottom adds a task to the group of the selected task (or to the end of the list).
- The context menu deletes a task and opens `todo.md` as a document.
- Keys on the selected task: **Space** moves it on like a click, **F2** edits it, **Delete** deletes it, **Up**/**Down** select another one.

When `todo.md` is open as a document, the window works on its text: a change in the window shows up in the document at once. While the document has unsaved changes, the
window only shows the list (it says why) - save the document to change the list in the window again.

Blocked tasks are shown first in their group, so that they stand out; the order in the file stays as it is.

## Project overviews

### What it is

An overview is a surface on which you write and draw. Its text is anchored at the top left. On top of it lie **containers** at fixed places: each holds text, drawings and
further containers - or, instead, another document (the todo list, another overview, a `.biscuit`, a picture), shown live. **Lines** connect containers and follow them when
they move.

### The format

An overview is a Markdown file. What only spark understands is written as Markdown **link reference definitions** - `[label]: <destination> "title"` - which Markdown never
shows. The label says what it is, the destination (between `<` and `>`) holds its attributes, the title (optional) is its name:

```markdown
# Fuzz pedal

Goal: a distortion that runs on the ESP32.

[container]: <x=420 y=180 w=300 src="todo.md"> "todos"

[container]: <x=40 y=180 w=340> "signal"
## Signal path
Input → Clipper → Tone → Out

[container]: <x=16 y=110 w=260> "inner"
Nested text

[/]: <>

[sketch]: <>
[rect]: <0 90 300 60 stroke=#147AD0>
[path]: <M 20 120 L 280 120 stroke=#ff4070 width=2 arrow=end>
[/]: <>
[/]: <>

[line]: <from=signal to=todos arrow=end> "open"
```

| Element | Meaning |
|---|---|
| text outside of containers | the text of the overview, anchored at the top left, flowing in a default width |
| `[container]: <x= y= w= [h=]> "name"` … `[/]: <>` | a container at x/y, w wide; without `h` it grows with its content. Inside: Markdown, sketches, containers |
| `[container]: <x= y= w= src="file"> "name"` | a container that shows another document; it has no content and no end |
| `[container]: <dock=left w=280>`, `[container]: <flow w=200>` | a container at an edge, or in the text: see [Pages](#pages-docking-flow-and-trees) |
| `[tree]: <…> "name"` … `[/]: <>` | a container that shows the nested list in it as a tree |
| `[sketch]: <>` … `[/]: <>` | drawings: one shape per line (`rect`, `ellipse`, `path` in SVG path syntax, `text`), coordinates relative to the sketch's container |
| `[line]: <from=name to=name arrow=end> "label"` | a line between two named containers; it follows them when they move |
| `[/]: <>` or `[/container]: <>` | ends the innermost open container or sketch; with a label spark checks that it ends what it says |

The name (the title in `"…"`) is optional; it may also be written in `'…'` or `(…)`. Lines need names to refer to. Attributes are `key=value`, a value with spaces in `"…"`.

**Shapes of a sketch** (numbers without a key are taken in this order; every one can also be given with its key):

| Shape | Numbers | More attributes |
|---|---|---|
| `[rect]: <x y w h …>` | position and size | `radius` (default 4) |
| `[ellipse]: <x y w h …>` | the box around it | |
| `[path]: <M 20 120 L 280 120 …>` | the words without a key are the path data (SVG syntax), or `d="…"` | `arrow=end`, `start`, `both` |
| `[text]: <x y …> "text"` | position; the title is the text | `size` (default 13), `color` |

All shapes take `stroke` (a colour like `#ff4070`, or `none`), `fill`, `width` (of the stroke, default 1.5) and `dash=true`. Lines between containers take `stroke`, `width`,
`dash=true` and `arrow`.

The shapes of a sketch may stand in a code fence (```` ``` ````): other programs then show them as code instead of hiding them - spark reads them either way.

**What other programs show.** A container's content is ordinary Markdown, so GitHub shows its text and headings in the order of the file. Content that should appear as code
elsewhere is put into a fenced code block (```` ``` ````); a sketch consists only of definitions, so it is not shown at all.

**Rules that keep it invisible elsewhere** (spark writes files that keep them, and warns when a hand-written file breaks them):

- a definition stands on a line of its own, after an empty line - or directly after a heading or another definition (otherwise it belongs to the paragraph or list item above it
  and is shown as a link);
- at most 3 spaces in front of it (4 make it a code block): nested containers are not indented;
- no `<` or `>` inside `<…>` (`\<` and `\>` if needed).

### Positions

Positions are **absolute**, in pixels at a zoom of 100 %, measured from the top left corner of the **container the element is in** (the overview itself for the outermost ones).
Moving a container changes its own line only - not the lines of what it holds - so diffs stay small and merges rarely conflict. What is written later lies on top. Zoom and
*Fit to View* only change the view, never the file.

### Pages: docking, flow and trees

A plain Markdown page can have parts beside and in its text. The file stays a `.md` that every other program shows as text and lists - this is a page with its contents at the left:

```markdown
[tree]: <dock=left w=280 target=content> "Contents"

- [First steps](tools/first-steps.md)
- Language
  - [Types](language/02-types.md)

[/]: <>

# The page

[container]: <flow dock=right w=200> "Note"
This stands in the text, at the right.

[/]: <>

The text goes around the note.
```

| Attribute | Meaning |
|---|---|
| `dock=left`, `right`, `top`, `bottom` | the container takes this edge of the page (or of the container it is in), in the order of the file; what is left belongs to the text. Only the size across the edge counts: `w` at the sides, `h` at the top and the bottom (without `h` it is as high as its content). Each docked container scrolls by itself |
| `flow` (a word without a value) | the container stands where it is written in the text, and the text goes around it: at the left, with `dock=right` at the right |
| neither | the container lies at its `x`/`y` on the surface, as above |
| `target=page`, `content`, `container`, `new` | where the links in it open |

A **`[tree]`** shows the nested list in it: an item with a link opens it, an item without one only opens and closes; the item of the page that is shown is marked. It can be docked, flow, or lie at `x`/`y`.

The **target** stands at the container, so the links stay ordinary links:

| `target` | A click on a link |
|---|---|
| `page` (without `target`) | replaces the page, with all its containers |
| `content` | replaces the text of the page, the containers stay - for a list of contents |
| `container` | shows the file in this container |
| `new` | opens the file in a tab of its own: a sample in the code editor, a `.fireproj` or `.firesln` in the Solution Explorer |

A link in the text of a page with docked containers replaces the content. Back and forward work for `page` and `content`, not for `container`. Files that are no Markdown, and links in the views
*Surface* and *Text*, always open in a tab of their own.

### Canvases and views

A **canvas** is a `.xmd` file - or a Markdown file that has something at a place: a `[container]` or `[tree]` with `x`/`y`, a `[sketch]` or a `[line]`. A `.md` that has only docked and flowing
containers is a page and opens in *Preview*. Every Markdown document (`.md` and `.xmd`) is shown in one of
four views, chosen in the box of its tool bar:

| View | What it shows |
|---|---|
| **Surface** (a canvas opens in it) | the surface alone, edited there: the text of a plain Markdown file is the text at the top left, edited by a double click |
| **Text and Preview** | the text and, beside it, the surface of a canvas (edited there, too) or the page of plain Markdown |
| **Text** | the text alone |
| **Preview** | the surface or the page alone, only to look at (read only) |

(A key that toggles between the views is not built yet.)

The tools of a canvas (in Surface and Split) make a Markdown document a canvas: the first time one is chosen, spark asks whether the extension should become `.xmd`. *Yes*
renames `name.md` to `name.xmd`, *No* draws and keeps `.md`, *Cancel* leaves the document as it is (a document that was never saved stays as it is until it is saved).

### Showing

The surface shows the text at the top left, the containers at their places with their names on the top edge, the lines on top; it scrolls both ways. **Ctrl+mouse
wheel** zooms (25 % to 400 %), **Fit** zooms so that everything fits into the window. What is wrong in the file - a definition that sticks to a paragraph, a container without a width, a line to a name that does not exist, an end
too many or one missing - is listed above the surface with its line.

The text of the overview and of every container is shown as **Markdown** (headings, lists, code, tables, links, the boxes of a todo list), in the colours of the editor.

A container with `src=` shows its document:

- Markdown (`.md`, `.xmd`) and text as its page - a todo list therefore as the boxes of its tasks (a click on a box ticks the task off in that file, see *Editing*); another overview shows its text, not
  a surface of its own; a document that shows itself shows only its text, so it cannot nest;
- a picture (`.png`, `.jpg`, `.gif`, `.bmp`, `.webp`) as the picture;
- any other file (a `.biscuit`, ...) as a link that opens it; a file that is not there is shown as *missing*.

The file is read when the surface is laid out (a change of the file shows when the document is shown again, or the surface changes).

### Editing

The surface edits the overview; every change goes into the text of the document - only into the lines it concerns - as one step that **Ctrl+Z** takes back (and
**Ctrl+Y** brings again); **Ctrl+S** saves it, as any other change.

- A click selects a container: its outline turns to the accent colour and it gets its handles. **Dragging** it moves it; the handle at the lower right corner changes its size
  (width and height: a container with a height cuts off what does not fit), its right edge only its width. Positions and sizes snap to a raster of 10; with **Alt** held down
  they do not. The line of the container gets the new `x`/`y` or `w`/`h` - in their place, a new attribute at the end. Lines between containers follow at once.
- A **double click** edits the text of the container in place: it turns into a Markdown editor over the text area of the container (at least 48 high), with the colours of
  the Markdown editor and the **format buttons and shortcuts** of the Markdown editor (Bold, Italic, headings, lists ... work on the field, Ctrl+Z takes back inside the field);
  the cursor stands at the start of the block (heading, paragraph, item) that was double clicked. A click outside or **Esc** ends editing and writes the text; the change is one undo
  step. A changed text replaces the own text of the container; the elements in it follow after the text (in their order), then the lines between containers that stood there.
  (The containers and sketches inside are covered by the field while it is open; a half-opacity view of them is not built.)
- A double click on the text of the overview edits that text the same way (the containers then come after it in the file); on a text of a sketch or the label of a line it opens a
  one-line field (Enter keeps it, Esc drops it).
- A double click on a container that shows a document (`src=`) opens the document.
- **Esc** clears the selection; a click on the empty surface does, too. **Delete** deletes the selected container with everything in it.
- A **todo list shown in a container** (`src="todo.md"`, any Markdown file): a click on the box of a task moves it on as in the Todo window - open, in progress, done,
  open; a blocked one becomes open - and **writes that file**: only the mark of the line changes, the line endings stay. The overview itself does not change;
  Ctrl+Z and Ctrl+Y in it take the click back in that file and do it again, as long as the task there is still as the click left it (else nothing changes and the
  status bar says so). It also works in the view *Preview* and in an overview
  that is read only. When the file is open as a document, the document follows at once; while that document has unsaved changes nothing is written and the status bar
  says *... has unsaved changes in its document: save it first, then it can be changed from here.* When the file is not as it is shown any more (another program
  changed it), nothing is written either: the surface reads it again (*... changed meanwhile: it was read again.*). The Todo window follows when it shows the same file.
  The boxes of a canvas shown inside (`src="….xmd"`) are only shown.

### Drawing

The tool bar of a canvas has a tool for each element; after it has made one, it goes back to **Select** (the pen stays, for the next stroke). What is drawn goes into the
container it starts in - a container that shows a document does not count - or into the overview itself:

| Tool | Mouse | What is written |
|---|---|---|
| **Container** | drag a frame (a click: 300 wide) | `[container]: <x y w>` and its end; the height follows the text (at least 56) - the corner handle fixes it. Double click to write into it |
| **Rect**, **Ellipse** | drag a frame | `[rect]` / `[ellipse]` into the first sketch of the container (a new sketch if there is none) |
| **Arrow** | drag from the start to the tip | `[path]: <M … L … arrow=end>` |
| **Pen** | draw | `[path]` with the points of the stroke |
| **Text** | click, type, Enter (Esc drops it) | `[text]: <x y> "…"` |
| **Connect** | drag from one container to another | `[line]: <from to arrow=end>`; a container without a name gets one (`box`, `box2`, ...) |
| **Embed...** | choose a file (a file dialog) | `[container]: <x y w=300 src="…">` with the path relative to the document, at the top left of the visible part of the surface |
| **Fit** | | zooms the whole canvas into the window |

Rectangles and positions of containers snap to the raster of 10 (Alt: free).

**Color** in the tool bar chooses the colour of what is drawn next (`stroke=`, for a text `color=`, for a line `stroke=`); *Default* leaves it out. **Fill** chooses
the filling of the next rect or ellipse (`fill=`); *Default* means none. The tools are only shown in *Surface* and *Text and Preview* of a canvas, **Fit** in every view that
shows the surface.

### Changing shapes and lines

With **Select**, a click on a shape selects it - a shape without filling is hit at its outline, a path near its stroke, a text anywhere on it. It gets a dashed frame;
a rect or an ellipse also gets a handle at its lower right corner.

- **Dragging** a shape moves it (on the raster of 10, Alt: free): a rect, an ellipse or a text gets its new `x y`, a path gets all its absolute coordinates moved.
- The **handle** changes the size of a rect or an ellipse (`w h`).
- **Delete** deletes the shape; the last shape of a sketch takes the sketch with it.
- **Color** gives the selected shape its colour, **Fill** its filling (*Default* takes them out again; a text has no filling).
- A **double click** on a text edits it in place: Enter keeps it, Esc drops the change; an empty text deletes it.

A line between containers is selected by a click near it (it is drawn thicker, in the accent colour): **Delete** deletes it, **Color** colours it.

Every change goes into the line of the shape or line only, as one undo step.

## Steps

1. **Todo** (built): the folder `notes/`, the format with four states, writing back only what changed, the Todo window for projects and solutions, editing in place.
2. **Overview, viewing** (built): reading containers, sketches and lines; showing them in the preview; Markdown in the containers; containers with documents (pages, pictures,
   links; no ticking off, no nested surface); zoom.
3. **Overview, editing** (built): selecting, moving and resizing on a raster, the text field in place with the format tools (no half-opacity view of the inner elements), undo,
   the surface alone.
4. **Drawing** (built): the tool bar of a canvas, `.xmd`, the four views; containers, shapes, pen, text, lines between containers, embedding; selecting, moving,
   sizing, deleting and colouring shapes and lines.
5. **Fit to View** (built).

## spark in fire: what is there and what is not

The notes are a feature of spark in fire since F5 ([ROADMAP_IDE](../ROADMAP_IDE.md) "Stand F5: Notizen, Todo, Beispiele"). The format, the parsing and the line-wise
changes are in `Spark.Services` without a user interface (`44_notes.fire` the folder and the todo list, `46_overview.fire` the canvas, `47_overview_source.fire` its changes;
tests `notes_tests.fire`, `overview_tests.fire`); the windows are on top of them. The canvas is **not an editor of its own**: it is the Markdown editor
(`tools/spark/ext/markdown`) with the surface in `canvas.fire` and a few hooks in `markdown.fire`.

| Part | Built | Not built yet |
|---|---|---|
| Folder `notes/` | resolved next to the `.fireproj`/`.firesln`, the setting `"notes"`; the Solution Explorer shows it as a row of every project and, before the projects, one for the solution (pale while the folder does not exist; a double click makes it and opens the overview; its menu: *Open Overview*, *Todo List*); symbols for the notes folder, `todo.md` and `.xmd` | |
| Todo list | the window **Todo** (*View > Todo*, *Project > Todo List*; it sits with Properties, hidden at first): the box at the top chooses *Active project* (follows the active document), the solution or a project; the four states, a click on the box moves a task on, a double click or F2 edits the text in place (Enter keeps, Esc drops, a changed line is not overwritten), the context menu (*Edit Text*, *Move On*, *Blocked*, *Delete*, *Open todo.md*), Space/F2/Delete, a change of the file from outside is read at once, an open `todo.md` with unsaved changes makes the window read-only; the boxes of the four marks in the Markdown preview of `todo.md` | |
| Views | every Markdown document (`.md`, `.xmd`) has the views *Text*, *Text and Preview*, *Preview*, *Surface* (the box in its tool bar); a canvas opens in *Surface*; in a canvas the surface stands where the preview of plain Markdown does: beside the text in *Text and Preview*, alone and read only in *Preview*; the plain Markdown document in *Surface* shows its text at the top left | the toggle button Ctrl+Shift+V of the C# spark |
| Canvas | **Project > Overview** makes `notes/overview.xmd` (with a title) and opens it in *Surface*; a `.md` that has a container, sketch or line opens as a canvas; the surface shows the text and the containers (nested, with names) as Markdown, the shapes of sketches (rect, ellipse, path with arrows, text) and the lines between containers; text is **edited in place** (double click: a Markdown field with the format buttons and shortcuts; one-line field for sketch text and line labels); a click selects a container, a shape or a line; dragging moves, the corner handle sizes (raster 10, Alt: free); Delete; the tools *Container*, *Rect*, *Ellipse*, *Arrow*, *Pen*, *Text*, *Connect* (names `box`, `box2`, ... for containers without one), *Embed...*, *Color*, *Fill*; containers with `src=` show a page, a picture or a link; Ctrl+wheel zoom 25-400 %, the wheel scrolls, *Fit*; every change is one undo step and touches only its lines; a double click on a container with `src=` opens the document; a click on the box of a task of a todo list that a container shows with `src=*.md` writes that file (22.12.2026) | the editor of a container does not open at once after the Container tool drew it (a double click does); the half-opacity view of the inner elements while editing; a nested surface for `src="….xmd"` (it shows the page); a change of a `src=` file shows only when the surface is laid out again |
| Making a canvas | the first tool chosen in a Markdown document asks whether to change the extension from .md to .xmd: *Yes* renames `name.md` to `name.xmd` (`IEditorHost.RenameDocument`: the open document, the project files and the debugger follow; the text and the undo steps stay), *No* goes on with the tool in the `.md`, *Cancel* does nothing; a document that was never saved becomes a canvas in memory and is saved as `.xmd`: *Save As* suggests the extension `.xmd` with a hint (`IEditorHost.SuggestSave`) | |
| Samples | *Help > Samples...* ([templates](templates.md#samples-help--samples)) | |

A `.xmd` opens in the Markdown editor (`spark.markdown` takes `*.md`, `*.markdown`, `*.mdown`, `*.xmd`). Open the text of a canvas with the view *Text* to edit what the surface does not (a double click on an element edits its text on the surface).

Next ideas: showing `.xmd` as Markdown on GitHub (it shows the extension as plain text).
