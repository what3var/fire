# FXML - roadmap

**Phases 0 to 8 are built, and phase 9 up to its last step.** Own classes are elements of the markup, any element can be the root, and the schema (elements, properties, events,
enum values) is derived from the annotated classes - there is no table by hand. How to write it is in [markup](ui/markup.md), every element in
[the generated reference](ui/markup_reference.md), the messages in [errors](tools/errors.md) (`E8xxx`). This page keeps the design in short, the decisions and what is open. Comments in the
code name its sections and phases.

## 2. How it is built

`.fxml` goes through three steps in `native/forge`:

| Step | File | What |
|---|---|---|
| **Parse** | `markupparse.c` | one tolerant parser with positions: it always gives a tree and a list of problems (`E8001`-`E8012`); the compiler, serve and the designer read the same tree |
| **Bind** | `markupbind.c` | names and types against the declarations, problems with code, line and column; it never throws, an element that cannot be bound is left out |
| **Emit** | `fireuigenerator.c` | fire code without reflection at run time |

The declarations come from an index of the sources (`declindex.c`), from which the schema is derived in memory (`markupderive.c`); the sources of a project are read twice, first the
code, then the markup (`project/workspace.c`). The boilerplate of a window or view is in `UI.Markup.Window` and `UI.Markup.View` (`packages/ui/94_markup.fire`).

### 2.7 Value kinds: from the type of the member, not from a table row

The kind of a value is read from the **declared type** of the member (`FmPropKind` in `markupdefs.c`):

| type of the member (qualified) | kind | written as | emitted as | checked in Bind |
|---|---|---|---|---|
| `bool` | Bool | `true`, `false` | literal | yes |
| `int`, `long`, `byte`, ..., with or without `defined` | Int | `12`, `-3`, `0x1F`, `{Enum ...}` | literal | yes |
| `float`, `double` | Number | `0.5`, `-2` | literal | yes |
| `string` | Text | any text, `{I18n d:k}` | quoted literal / `I18n.Bind` | - |
| an `enum` E | Enum | member name, case-insensitive, aliases | `E.Member` | yes: members from the index; **members with the value of an earlier member are aliases** (`Stretch = 0` after `Fill = 0`): read, not offered |
| `Brush` | Color | `#RRGGBB`, `#RGB`, number, `[Type args]`, `{Expr}` | `new SolidBrush(UI.Color.Rgb(...))` | yes |
| `Pen` | Pen | `#RRGGBB`, `#RRGGBB,3` | `new Pen(...)` | yes |
| `UI.Thickness` | Thickness | `4`, `4,2`, `1,2,3,4` | `new UI.Thickness(...)` | yes |
| `UI.Geometry` | Geometry | an icon name (the static methods of `UI.Icons`) or path data | `UI.Icons.Up()` / `UI.Geometry.Parse("...")` | yes |
| `Framebuffer` | Image | a path | `Framebuffer.FromResource(new Resource("..."))` | path not empty |
| `UI.Style`, `UI.ControlTemplate`, `UI.DataTemplate`, `UI.CollectionView` | reference | key of a `Resources` entry | `this.fxStyle_Key` ... | key exists (as `fmCheckReference`) |
| `List`, `List<T>` | Collection | `{Binding}`, `{Expr}`, `[Type args]` | - | - |
| `lambda<...>` (not `On...`) | Code | `{Expr func ...}` | the expression | - |
| a class `T` with `public static T Parse(string)` | Converter | any text | `T.Parse("text")` | the method exists and takes a string (Bind); the *text* is checked at run time |
| any other class | Object | `[Type args]`, `{Expr}`, `{Binding}`, `{Static}`; property element | the expression | type name resolves |

The built-in kinds are C code: there text becomes an object *at compile time with validation*. A type of the program brings a `Parse`; that text is checked when the program runs.

### 3.5 What stays by hand

`markupdefs.c`: the language (`Window`, `View`, `Resources`, `Converter`, `Style`, `Setter`, `Trigger`, `Condition`, `ControlTemplate`, `DataTemplate`, `CollectionView`), the built-in kinds and the parts that
are no classes (`Item`, `Suggestion`, `Column`, `Menu`, `MenuSeparator`, `ContextMenu`). Nothing for other libraries: they use the annotations only.

### 3.6 The golden test of the schema

`tests/ide/markup-schema` compares `forge markup-schema` with a file that is checked in. A new public member of a `[Markup]` class, a renamed field or a removed enum member shows up as a
difference that someone must accept.

## 5. Phases

| # | Phase | Built |
|---|---|---|
| 0, 1 | spikes; Parse | 5722 broken variants of the files: no crash; 100 000 nested elements take 0.1 s |
| 2 | the index of the declarations | `forge declindex` |
| 3 | the derived schema | `forge markup-schema`, the annotations in `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` |
| 4 | Bind and Emit | own elements by prefix (`local:`, bound namespaces) |
| 5 | any root | visual inheritance, cycles are `E8037`, the data context per element |
| 6 | property elements, converters, style chains | also binding mode lax/strict, `ElementName`/`RelativeSource`, `DataType`, broken bindings |
| 7 | serve and the designer | the classes of a project and of installed packages in the markup context, the code-behind nested in the explorer, placeholders |
| 8 | the table by hand is gone | the generated reference page |
| 9 | code at design time and at run time | [below](#phase-9-code-at-design-time-and-at-run-time) |

### Stand phase 7b: installed packages in the markup context (13.12.2026)

A namespace of an installed package can be bound to a prefix; its `[Markup]` classes are elements, found in the sources the package brings. The binding is the import.

## 7a. Decisions taken

The owner's answers (12./13.12.2026):

1. **Opt-in per class**: a class is a markup element only with `[Markup]`. The four annotation names are accepted: `Markup`, `NoMarkup`, `Content`, `MarkupCreate`.
2. **Converters**: `public static T Parse(string)` on the type (throws) **and** `public static T TryParse(string)` (gives `undefined` when the text is no value); both found structurally, no annotation.
3. **Roots**: the names `Window` and `View` stay reserved roots. The concrete class is **never generated**: `Class` always names a class written by hand. When a `.fxml` file is created (spark, `forge new`), the file `xyz.fxml.fire` with the plain implementation is created with it. In the project explorer it is **nested under the markup file**: the `.fxml` node has two children, *Designer* and `xyz.fxml.fire`; a double click on the `.fxml` still opens the designer. The boilerplate of a window/view (framebuffer, window, `UIRoot`, `Run`/`Show`/`Open`/`Attach`, ...) **moves into generally available classes under `UI.Markup`** (for example `UI.Markup.Window` and `UI.Markup.View`, names to be chosen in Phase 5), so that hand-written code can use them without markup too.
4. **Compile-time source**: the in-memory scan of the sources (variant 1); a JSON per package only as a measured cache.
5. **ROADMAP section 22 first**: `ui.docking` is renamed before Phase 3; no stop-gap `[Markup "CanClose"]`.
6. **Element namespaces**: the root namespace of the elements is defined on the root element and is `ui` by default; everything else (docking, code, host, markdown) comes in through namespace tags (`namespace:dock="UI.Docking"`). The automatic import of the other standard namespaces ends for new documents; the 26 existing files are migrated (a warning first).
7. **Order of delivery**: **no hybrid**. Custom elements come in at the time of the switch (Phase 4); no intermediate solution.
8. **Events** (the attribute for the parameter names is called `Names`, not `Parameters`: it would clash with the test runner): two generic attributes (several attributes per declaration are allowed by the language, their arguments are any constants): `[Names "url", "index"]` names the parameters of a `lambda` member (readable names for the generated handler instead of `a1..aN`; also for tools such as completion and signature help, not only markup), and `[Default true]` gives the value a handler with a result returns when nobody overrides it. Without them: `a1..aN` and the default of the type. (`[Default ...]` may be used for other defaults later.)
9. **Alignment values**: `Auto` **stays and is the default** (as built): it behaves like `Fill`, except in the main direction of a `Stack`, where the element keeps its wanted size (like `Start`). The values are `Fill`, `Start`, `Center`, `End`, `Auto`.
10. **Design view**: placeholders for classes of the code now; running the project's classes in the preview process goes on the roadmap (later).
11. **Data context**: it is defined **per element**. When an element is added to a parent, it is checked whether it has a data context; if not, it takes the one of the parent (the new child's context is set equal to the parent's own). So the context flows down from the window when nothing is set and is easy to override. (Phase 5/6 work item: what happens when the parent's context changes later - re-propagate to the children that took it - to be fixed in the design of that phase.)
12. **Messages**: codes `E8xxx` and `file(line,column)` positions: agreed.

**Broken bindings (decision of 13.12.2026).** The binding mode (`Binding="lax|strict"`, Phase 6b) also steers what a binding that cannot be resolved does:

* An `undefined` **on the way** of a path (no data context yet, nothing selected, a `Player` set to `undefined`, an `ElementName` or `RelativeSource` element that is not there *yet*) stays allowed **in both modes**: it is a normal state, the value is `undefined` and the property gets its default (as documented in `docs/ui/markup.md`, "A broken path"). No diagnostic.
* A path step that names a **member the object does not have** (a typo, `{Binding Nmae}`) is a **bug**: in **`lax`** it stays silent as today (the binding is broken like an `undefined` path); in **`strict`** it is an **error** - at compile time where the type of the source is known (the data context of a typed view, `Self`, `Ancestor:<Type>`, `ElementName`; only when the class is completely known, no false alarms for dynamic members), and a runtime `MissingMemberException` where it is only known at run time.
* Unknown names (`ElementName`, a converter, a style) and wrong syntax are errors in both modes already (`E8053`, `E8051`).
* The same split - "a state that can happen" is allowed, "a thing that can never be right" is an error in `strict` - is the rule for further binder checks (unknown attributes, enum texts).

What a binding does today is in [the markup page](ui/markup.md) ("Broken bindings: what happens").

**A style reaches the classes that derive from its target**, applied in the order of the chain, base first: the more derived class wins (the order of CSS specificity).

## Phase 9: code at design time and at run time

Decisions of the owner (13/14.12.2026); the design of the sandbox with the inventory of the natives is [SANDBOX.md](spec/SANDBOX.md).

**The problem.** Running the classes of a project in the design view means running their constructors and initializers. Not every project keeps productive code apart
from design code: a database access, a file write or a network call in a constructor would run whenever the file is opened in the designer.

**Four layers.**

1. **The sandbox (the default, opt-out).** The designer runs the classes of the project by default, in a **sandbox** that denies the natives with side effects. The natives
   are sorted into **capability categories** (`file-read`, `file-write`, `network`, `database`, `process`, `shell`, `library`, `thread`, `sleep`, `console`, `clipboard`,
   `window`, `device`, `audio`, `ai`; [the table](spec/SANDBOX.md#capability-categories)), a **policy** is the set of denied categories (`design` = everything except
   reading files and one window), a host sets it for a run (`fire --sandbox=<spec>`, `FIRE_SANDBOX`, `forge run --sandbox`, `HostView.Sandbox`). A denied call throws
   **`SandboxException`** (message: category and native); the designer shows the class as a placeholder **with the reason**. The sandbox is a general mechanism: other previews and
   tools can use it. **Circuits keep working:** `device` and `audio` are categories of their own that a policy can allow, and a class asks for them with
   `[DesignAllow "device", "audio"]` (the circuit classes carry it, so a circuit view in a designer keeps its devices and its sound).
2. **Attributes.** `[RuntimeOnly]` (class, method, constructor): not executed in the designer - a method returns `undefined` (the default of a `defined` return type), a class
   or a class with such a constructor is shown as a placeholder. `[DesignOnly]` (method): executed only in the designer (sample data), a no-op at run time. Both are in the
   reflection tables of the VM and of native builds (they are ordinary attributes of the class, method and - new - constructor, kept wherever the member is kept at every stripping level, [reflection in native builds](language/16-probes-and-reflection.md#reflection-in-native-builds); they do not make a member `[Keep]`). The compiler lowers `[RuntimeOnly]` and `[DesignOnly]` into a first statement of the body that tests `UI.Design.Active` (below), so VM and native build behave the same and a native build keeps `UI.Design` because the guard names it. Where they may stand is checked by the compiler (`E3168`-`E3176`).
3. **A query.** `UI.Design.Active` (the `ui` package, `UI.Design`, PascalCase public members) is `true` in a design host (the generated script of the design view sets it): the escape hatch
   for a block in the middle of a method.
4. **Sample data (last).** With a declared `DataType` ([markup](ui/markup.md#a-declared-data-type)) the designer takes its data context from a `[DesignData]` static method
   of that type; without `DataType` nothing changes.

**The consumer.** The design view of an `.fxml` runs real project classes inside the sandbox wherever it can. Placeholders stay for classes that fail to compile into the script,
are `[RuntimeOnly]`, or throw `SandboxException` (or any other exception) while they are made. Inlining the markup class `Title.fxml` into the page that uses it falls out of running
the class if its generated code runs; if it does not, it is reported.

### Stand phase 9 (14.12.2026)

Built: the attributes with `UI.Design.Active`, the sandbox in the VM, and the design view that runs the classes of the project in it. A class that throws, that never returns (5 s,
`markup.designSeconds`) or that is `[RuntimeOnly]` is a placeholder with the reason; when the files of the project change, the list starts anew. Details: [SANDBOX.md](spec/SANDBOX.md#stand), the designer
with the mouse: [spark](tools/spark.md#the-markup-designer).

Limits: which class failed is the one made last (the error of a setter after a child was made names the child); a change of a file nobody has open, in a folder without an open document, is not
seen; on Windows and macOS the VM of a class that never returns is not killed with forge. Decided: no path policy for `file-read`.

## Open

* **Phase 9, step 4:** sample data - the designer takes its data context from a `[DesignData]` static method of the `DataType`.
* The sandbox in native builds (the check exists in the VM only).
* **Designer:** a drop between the elements of a list's `Items`; margin guides (a gap to a sibling) and the baseline of text; moving several elements with the arrow keys; a placeholder has
  no size of its own when the element sets none.
* **`DataType`:** renaming a member (the refactoring of serve) does not look into the paths; the `[Type ...]` object of an inner `DataContext` ends the check instead of giving its class; without a
  project the type cannot be looked up, and nothing is checked.
* **`#include "X.fxml"` of a script without a project** finds the classes of `local:` in the including file only, not in the files it includes.
* **Cycles** (`E8037`) are seen through bases and markup; a cycle that only code makes is a recursion at run time.
* `Orientation`, `Rows` and `Columns` are markup names for `Horizontal`, `SetRows` and `SetColumns`, no real properties of the classes; a decision, if they are wanted.
* The binding mode could steer more places of the binder (an unknown attribute, an enum text); whether it is worth it is open.
* Four tool strip items have no tag: `ToolStripComboBox`, `ToolStripSplitButton`, `ToolStripTextBox`, `ToolStripTreeComboBox`.
