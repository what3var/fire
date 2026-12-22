# FXML rework - roadmap

Status (13.12.2026): **Phase 0 (spikes), Phase 1 (Parse), Phase 2 (DeclIndex, [stand phase 2](#stand-phase-2-declindex-12122026)), Phase 3 (derived schema beside the table, [stand phase 3](#stand-phase-3-the-derived-schema-12122026)), Phase 4 (Bind + Emit, `derived` is the default, [stand phase 4](#stand-phase-4-bind-and-emit-13122026)) Phase 5 (any root, `UI.Markup.Window`/`View`, data context per element, [stand phase 5](#stand-phase-5-any-root-and-the-data-context-13122026)) Phase 6 (property elements, converters, style class chains, data context gaps, [stand phase 6](#stand-phase-6-property-elements-converters-style-chains-data-context-13122026)) Phase 6b (binding mode lax/strict, the item as the context of a list row, `Framebuffer`/`View`, [stand phase 6b](#stand-phase-6b-binding-mode-row-context-pascalcase-13122026)), Phase 6c/6d (binding sources, broken bindings) and Phase 6e (a declared data type, [stand phase 6e](#stand-phase-6e-a-declared-data-type-13122026)) are done**, as are Phase 7 (serve and designer, 7a-7e) and Phase 8 (the old path is gone, [stand 8b](#stand-phase-8b-the-old-path-is-removed-13122026)); the rest is plan. The findings of Phase 0 are in [Appendix A](#appendix-a---assumptions-to-check-in-phase-0),
what Phase 1 built and measured in [Appendix C](#appendix-c---phase-1-parse-what-was-built). The text below was written before the spikes; where a spike changed a statement,
the appendix says so. Statements that rest on a guess are marked *Assumption An* and listed in Appendix A. C# tooling (`src/`, including `src/fire.UI.Markup`) was obsolete and
not part of this plan (it was removed with the C# spark on 22.12.2026); everything below is forge-c (`native/forge`), the UI packages (`packages/ui*`, `markdown`) and the users of both
(`tools/spark`, tests, docs).

Request: **(a)** own FXML elements (classes of the own project and of libraries) can be used in `.fxml`; **(b)** any element can be the root (not only
`Window`/`View`; `<Stack Class="Toolbar">` gives `class ToolbarBase : UI.Stack`, the UserControl pattern); **(c)** the markup is processed in three steps -
**Parse** (fault tolerant, with positions, for the designer), **Bind** (names and types resolved against class declarations, errors reported like the
compiler's), **Emit** (fire code without run-time reflection); **(d)** the schema (elements, properties, events, enum values, child relations, attached
properties, content property) is **derived from the code**, hand-kept tables only for what cannot be derived; **(e)** the designer, the completion and
`forge serve` use the same source.

Related: [ROADMAP_IDE.md](ROADMAP_IDE.md#stand-f4-das-markup-schema-und-der-ui-code-12122026) (F4, the earlier "not derivable" finding, now revised here),
[ROADMAP.md](ROADMAP.md) section 14 (missing properties: `Cursor`, drag and drop - they become automatic with this plan) and section 22 (PascalCase of
public members - **interacts with the derivation rules**, see [3.2](#32-what-is-exposed-and-the-annotations) and decision 5), [docs/ui/markup.md](ui/markup.md)
(the language as users see it), [docs/spec/FORGE_SERVE.md](spec/FORGE_SERVE.md), [docs/spec/GENERATORS.md](spec/GENERATORS.md).

## 0. Summary

* Today everything about an element lives in **one C table** (`native/forge/markupschema.c`: 64 element rows, about 280 property rows, 29 field renames, 4
  setter methods, 17 value kinds) that duplicates the UI classes; the generator is a text-to-text function that knows no class of the project; three more
  readers of the same text (strict XML, a tolerant scanner in `serve_markup.c`, a completion scanner) exist.
* The plan splits the work into **Parse** (one tolerant parser with spans), a project-wide **declaration index** (a token scan of the `.fire` sources and
  of the code-only packages, plus the root tags of the `.fxml` files - no type check needed), **Bind** (resolves tags, members, kinds, adders; never
  throws; produces a typed tree and problems with line and column) and **Emit** (the current generator, fed with the bound tree).
* The schema is **derived** from the index: a class with `[Markup]` is an element; its public PascalCase fields/properties are attributes, its
  `public lambda OnXxx` members are events, the base chain is followed, enums give their members (equal values are aliases), the property **type** gives the value kind.
  Annotations are few: `[Markup]`, `[NoMarkup]`, `[Content]`, `[MarkupCreate]` (about 115 one-line annotations for the whole `ui` family, mostly mechanical).
* Of the **184** known deviations of the consistency ratchet **122 disappear without any annotation** (properties with bodies, base-chain gaps, members
  the schema never listed, lowercase fields once ROADMAP section 22 renamed them), **15 are language constructs** (Style, Setter, Trigger, ...) that stay
  in C, **47 need an annotation or a small code change** ([3.6](#36-the-184-deviations-of-the-ratchet)).
* Definitions are made **at compile time from the sources** (not from a JSON file per package): packages are code-only, so the sources are always there,
  every user library is covered, project classes (which a package JSON could never contain) work the same way.
* The generator stays **in C** (it runs inside `#include`, project loading and `forge serve`); self-hosting it in fire would break the generator
  interface (a generator sees only its own file) and the hot path of the designer.
* Nine phases ([5](#5-phases)); old and new generator run **side by side** over all 26 `.fxml` files of the repository until the output is equal, then the
  tables go. Existing `.fxml` and code-behinds keep working.

## 1. Where we are

### 1.1 The pipeline today

```
.fxml text
  -> fmParse         native/forge/markupparser.c:898     strict XML (xml.c, the first XML error stops everything); tags and attributes are looked up in
                                                         the schema while reading (fmReadElement 465); mistakes are collected with their LINE only
  -> fmValidate      markupparser.c:1267                 keys, references, converters
  -> fmUiGenerate    fireuigenerator.c:832               ONE 310-line function; fmEmitElement (368), fmConvert (254, the 17 value kinds), fmEmitResources,
                                                         fmEmitBindings; mistakes -> fmThrow: ONE message "line 3: ...; line 9: ..." (kind FC_ERR_MARKUP, no code)
  -> script text, then
        - `#include "X.fxml"`   preprocessor.c fcProcessFileRecursive: the text is replaced by the generated script, lines map to the #include line
        - project               project/workspace.c pjTryReadSource: PjSource.text = generated script; projectfiles.c pjMarkupFirst sorts markup first
        - `forge ui`, forge serve (`generate`, `markupModel`), spark (through serve)
  -> normal compilation of the script (parser, resolver, type checker): errors in the generated code point at the include line
```

The markup part of forge-c is 4 750 lines: `markupparser.c` 1 317, `markupschema.c` 560, `markupmodel.c` 268, `fireuigenerator.c` 1 152, `xml.c` 616 (shared with the Falstad import),
`serve_markup.c` 839.

### 1.2 Who reads what

| reader | where | what it needs from the schema |
|---|---|---|
| generator | `fireuigenerator.c` | `fmFindDef`, `fmProperty`, `fmEvent`, `fmConvert` (kind -> fire code), `create`, `addCall`/`addCalls`, `fmElementImport`, `fmIsPart` |
| parser / validator | `markupparser.c` | the same, plus `fmRootProperty` (`UIRoot.*`), `fmRenamedAttribute` (`x` -> `Left`), `fmBuiltInConverter`, `fmStateProperty`, `fmIsLibraryClass` (the `UI.`/`SolidBrush`/`Pen`/`Font` prefix test for "safe in the design view") |
| serve | `serve_markup.c`: `smElementsIn`, `smAttributesFor`, `smValuesOf`, `smTargetOf`, `svMarkupAttributes`/`smAttrKind` | the same tables, plus **three scanners of its own**: `smTElements` (tolerant, offsets - the model of the designer), `smSuggest` (state machine at the caret), `smReadInfo` (keys, names, handlers, prefixes by pattern) |
| spark designer | `tools/spark/ext/markup/markup.fire` | only serve (`markupModel`, `markupAttributes`, `markupCompletion`) and its own `MarkupLexer` for colours |
| docs | `docs/ui/markup.md` | the element table is written by hand (a third copy) |
| tests | `tests/ide/markup-schema-consistency` (the ratchet), `serve-markup-model`, `markup-ctrlclick`, `packages/ui/testing/Markup*.fxml` + `markup_tests.fire`, `tree_tests.fire`, `tests/cases/native/markup` (5 files) | |
| amalgamation | `packages/forge/native/libforge.c` (generated by `forge amalgamate`, 93 000 lines, `--check`) | every change of `native/forge` needs it regenerated |

Corpus for comparisons: **26 `.fxml` files** (`packages/ui/testing` 6, `tests/cases/native/markup` 5, `docs/images/src/ui-*` 9, `tools/spark/app/MainWindow.fxml`,
`tests/ide/plan/raser`, `templates/Code/FXML Window` and `FXML View`, `packages/ui.docking/testing` 1, one sample under `src/fire.Project/Samples`).

### 1.3 Where tables duplicate other sources

| table in `markupschema.c` | duplicates | derivable? |
|---|---|---|
| element rows (tag, class) | the classes that derive from `UI.Element` | yes (with `[Markup]`) |
| property rows (name, kind, enum choices) | public fields/properties and their types | yes, except the *intent* of `int`/`string` fields (colour, image, ...) which the **type** (`Brush`, `Pen`, `Framebuffer`) already gives |
| 29 `field` renames | 18 lowercase fields (`canClose`, `floatX`, `leftSize`, `title` of `ui.docking`; `sortBy`) - ROADMAP section 22 removes the reason; 4 attached (`Grid.Row` -> `GridRow`); `Orientation` -> `Horizontal`; 5 `UIRoot.*`; 1 other | yes / annotation |
| 4 setter methods (`SetRows`, `SetColumns`, `SetData`, `SetView`) | methods of the classes | annotation or a property in the class |
| `fmEnumAliases` (6 pairs of `HAlign`/`VAlign`) | `enum HAlign { ... Stretch = 0, Left = 1, Right = 3 }` - **the aliases are in the enum already** (members with the same value) | yes |
| `fmIconNames` (10 names) | the static methods of `UI.Icons` that return `UI.Geometry` | yes |
| `fmElementImports` (12 tag -> package pairs) | the package a class comes from | yes |
| `create` strings (`new UI.Label("", 0, 0)`) | the constructors | yes, except `Panel` and `Stack` (100 x 100 instead of the constructor default -1) |
| event rows (`fmEv...`, argument types and names) | `public lambda<A, B> OnX` | types yes; **names** (`x`, `y`, `button`) no (cosmetic) |
| `addCall`/`addCalls`/`partOf`/`partTags` | the `Add`, `SetChild`, `SetContent`, `AddNode`, ... methods | partly (annotation `[Content]`) |
| `styleKey` | `public override string StyleKey() { return "..." }` in 45 classes | yes (read the literal) |

### 1.4 What blocks the goals today

* (a) Unknown tags are an error (`Unknown element 'X' (known: ...)`, `markupparser.c:465`); the element prefix of XML is ignored; only *values* (`[ns:Type args]`, converters) know prefixes.
* (b) The root must be `Window` or `View` (`markupparser.c:924`); the generated class has a fixed shape (`fmUiGenerateLines`, fields `framebuffer`/`Window`/`UIRoot` or `view`).
* (c) The generator is text-to-text with no project knowledge (`pjTryReadSource`, `fcProcessFileRecursive`, `gxGenerateAny` pass only path and text). Names that are not in the schema can never be checked; the C compiler later
  reports errors of the *generated* code at the include line. Parse stops at the first XML error, which is useless for a half-typed document (so the designer has `smTElements`).
* (d) Two copies of the truth (UI code and table) held together by a ratchet with 184 entries ([Appendix B](#appendix-b---the-184-entries-by-cause)).
* (e) The design view runs the generated script in a separate process (`UI.Host.HostView`, class `FxPreview`) that knows only `ui` and the packages `fmElementImports` names - not the project's classes.

## 2. Target architecture

### 2.1 Pipeline

```
 sources of the project (.fire, .script, ...)   code-only packages (#import)   .fxml files
        |                                              |                          |
        +----------- DeclScan (tokens, no parser) -----+                          |
        |   classes, bases, attributes, members, enums, ctor/adder params         |
        v                                                                          v
   DeclIndex  <---- synthesized classes (XBase, X) from the ROOTS of the .fxml files ---- Parse (tolerant, spans) -> FmNode tree + problems
        |
        v
      Bind (per document; never throws)  ->  BoundDocument: typed elements, assignments, handlers, adders, problems (line + column)
        |                                          |
        v                                          +--> serve: markupModel / markupAttributes / markupCompletion / diagnostics
      Emit (fire text; the code of today's generator, fed by the bound tree)  ->  script  ->  the normal compiler
```

* **Parse** has no schema. It never fails: it returns a tree of what is there plus problems.
* **DeclIndex** is built *before* any markup is bound. It needs only tokens: no resolver, no type check, no generated code. That is what removes the
  chicken-and-egg problem between markup and code in one project ([2.5](#25-own-elements-contract-order-and-cycles)).
* **Bind** is where names and types are checked. Its problems have codes (`E8xxx`, *Assumption A8*: the code range is free) and **line and column**, and travel
  the same road as compiler errors (Error List, Build Log, `forge serve` diagnostics). Today a markup error is a joined message string without a code.
* **Emit** produces text only from a bound tree and cannot fail on names any more (it can still fail on values that Bind did not check; those
  remain compiler errors of the generated line).

### 2.2 Data structures (names are proposals)

```c
typedef struct FmSpan { int start, end; } FmSpan;              /* UTF-16 offsets, like serve's markupModel today */

/* Parse */
typedef struct FmPName { const char* prefix; const char* local; FmSpan span; } FmPName;       /* "local:Toolbar", "Button.Content" (local has a dot) */
typedef struct FmPAttr { FmPName name; const char* value; FmSpan nameSpan, valueSpan; } FmPAttr;
typedef struct FmPNode {
    FmPName tag; FmSpan whole, startTag; int line, column; bool selfClosing, unterminated;
    FcList* attrs;        /* FmPAttr* */
    FcList* children;     /* FmPNode* and text nodes (text is needed: <Button>OK</Button>, FlowPanel runs) */
    struct FmPNode* parent;
} FmPNode;
typedef struct FmProblem { int code; int severity; FmSpan span; int line, column; const char* message; } FmProblem;

/* DeclIndex (one per project; entries cached by content hash, as serve does for SvIndex) */
typedef struct FmClass {
    const char* qname; const char* package;           /* "App.Toolbar", "ui.code"; package NULL: the project */
    FcList* bases;                                    /* qualified names, class first */
    FcList* attributes;                               /* name + argument TEXTS (FcAttributeDecl.argTexts exists already) */
    FcList* members;                                  /* FmMember* */
    FcList* ctors;                                    /* parameter lists with "has default" */
    bool generated; const char* fxml;                 /* made from the root of a .fxml */
    FmSpan decl; int line;
} FmClass;
typedef struct FmMember {
    const char* name; int kind;                       /* field, property, method, lambda field */
    bool isPublic, isStatic; const char* typeQ;       /* qualified type, "lambda<A,B>" kept apart: ret + arg types */
    FcList* params; FcList* attributes; int line;
} FmMember;

/* Bind */
typedef struct FmBoundElement {
    const FmPNode* node; const FmClass* cls;          /* cls NULL: unresolved - problem recorded, subtree still bound where possible */
    const char* field;                                /* from Name=, or NULL */
    FmCreate create;                                  /* constructor arguments: from [MarkupCreate] or "required parameters get the default of their type" */
    FcList* assigns;                                  /* FmAssign: member, kind, value (literal/expression/object/binding/template/text key), code text, span */
    FcList* handlers;                                 /* FmHandlerUse: event member, method name, signature (arg types, return, default return) */
    FcList* children;                                 /* FmBoundChild: element + the adder (method, or the property that is assigned) */
} FmBoundElement;
typedef struct FmBoundDocument {
    int rootKind;                                     /* WINDOW, VIEW, ELEMENT */
    const FmClass* rootType; const char* className; const char* baseName; const char* ns;
    FcList *usings, *imports;                         /* #using for bound namespaces; #import for the packages elements come from */
    FcList *elements, *styles, *templates, *dataTemplates, *views, *converters;
    FcList* problems;
} FmBoundDocument;
```

`FcAttributeDecl` already keeps `argTexts` (`native/forge/ast.h:144`), so attribute arguments are available as text without evaluating them (*checked*).

### 2.3 Name resolution

| written | meaning |
|---|---|
| `<Label>` (no prefix) | in this order: a *meta element* of the context (`Resources`, `Style`, `Setter`, ... - the language, stays in C); a *part* of the parent (`Item`, `Column`, `TreeNode`: [2.6](#26-children-content-property-property-elements-attached-properties)); a class in the **default element namespaces**: `UI`, `UI.Docking`, `UI.Code`, `UI.Host`, `Markdown` (exactly what the 12 `fmElementImports` entries and the `UI.` prefix of `fmSchema` give today). A hit in one of these makes the generator add the `#import` of that package, as today. |
| `<local:Toolbar>` | `local` is the namespace of the markup itself (`namespace="App"` on the root): class `App.Toolbar` |
| `<m:Card>` | `namespace:m="App.Models"` on the root binds the prefix (this syntax exists today for values and converters, it extends to tags) |
| `<Button.Content>` | a property element: the part before the last dot is a type (resolved like a tag, usually the parent), the rest a member ([2.6](#26-children-content-property-property-elements-attached-properties)) |
| `Grid.Row="1"` | an attached property: a member annotated `[Markup "Grid.Row"]` somewhere in the index (`Element.GridRow` today) |
| `UIRoot.Accent="..."` | only on `Window`: members of `UI.Root` marked `[Markup "UIRoot.X"]` |
| attribute `Width` | case-insensitive match against the members of the class chain that are exposed ([3.2](#32-what-is-exposed-and-the-annotations)); the canonical spelling is the member's |
| attribute `OnClick` | a member whose type is `lambda<...>` and whose name starts with `On` |

* **No silent shadowing:** an unprefixed tag never finds a project class (a user class `Button` does not change `<Button>`); project classes need `local:` or a bound prefix.
* A class found in a package the project does not `#import` is an error with the hint "add `#import "pkg"`" - **except** the default element namespaces above (backward compatible: `<CodeEditor>` still pulls in `ui.code`; decision 6).
* A tag that is not found lists the nearest names (edit distance over the candidates of the context) instead of the 50-name list of today.
* `Base`, `Class`, `namespace`, `namespace:prefix`, `Title`, `Width`, `Height` stay as root attributes of `Window`/`View` ([2.4](#24-any-element-as-root)).

### 2.4 Any element as root

The root is resolved by the same rules as any tag. `Window` and `View` stay reserved *meta roots* (they are not classes).

| | `Window` | `View` | any other root `<T Class="C">` |
|---|---|---|---|
| generated class | `CBase` (no base) | `CBase` (no base) | `CBase : T` |
| fields | `framebuffer`, `Window`, `UIRoot` | `view` (`UI.Panel`) | none: the object *is* the element |
| constructor | creates `Framebuffer(Width, Height)`, `Window`, `UI.Root`, applies `UIRoot.*` | creates `UI.Panel(0, 0, W, H)` | `construct() : base(<creation of T>)`, applies the root's attributes to `this` |
| children are added to | `this.UIRoot` | `this.view` | `this`, through the content rule of `T` |
| extra members | `OnTick`, `Run`, `Show`, `ShowMessage`, `Open`, the `onTick` hook | `Attach(container)` | none |
| `Width`/`Height` | size of the framebuffer | size of the panel | ordinary properties of `T` |
| `DataContext`/`SetDataContext` | when there are bindings | when there are bindings | when there are bindings (*inherited* when a generated ancestor class already has them - decision 11) |

Rules for `<T Class="C" Base="B" namespace="N">`:

* `Class` is the name users write (`<local:Toolbar>`, `new Toolbar()`); `CBase` (or `Base="..."`) is the generated class that holds the elements, the handlers (empty, overridable, as today) and the creation code.
* **The concrete class is generated too when no class `C` is declared in the project** (`class C : CBase { }`, marked `[Markup]`): a pure-markup control needs no code-behind file. If a code-behind declares `C`, the generator emits only `CBase`. Both facts come from the DeclIndex, so the answer is the same in the build, in serve and in the designer.
* `T` may itself be a markup-defined class (`<local:Toolbar Class="SearchBar">` gives `SearchBarBase : Toolbar`): visual inheritance, with the cycle check of [2.5](#25-own-elements-contract-order-and-cycles).
* The "creation of `T`" is the same function that creates any element ([2.5](#25-own-elements-contract-order-and-cycles)): `T`'s parameterless-callable constructor. A root whose type has required constructor parameters (`Label`, `Button`) gets the type defaults for them (`""`), as the schema's `create` strings do today.
* Optional, **not required for the goals** (decision 3): move the boilerplate of `Window`/`View` (about 90 emitted lines: `Run`, `Show`, `ShowMessage`, `Open`, `OnTick`, `Attach`) into library classes `UI.MarkupWindow` and `UI.MarkupView` (fire, in `packages/ui`), so that the generated class is `CBase : UI.MarkupWindow` and the generator knows `Window`/`View` only as "root that derives from X". Then user-defined root kinds (`Dialog`) are possible by the same mechanism. The generated *text* changes, the behaviour does not.

### 2.5 Own elements: contract, order and cycles

**The contract** (checked by Bind from the index; the compiler checks it again):

1. The class is marked `[Markup]` (or derives from a class that is, or is generated from a root tag) - [3.2](#32-what-is-exposed-and-the-annotations).
2. It can be created without arguments: some constructor whose parameters all have defaults - or a class without constructor. The creation expression is `new T()`; if the class has required parameters Bind applies the type defaults the way the `create` strings do today (`""`, `0`, `false`, `undefined`), unless `[MarkupCreate args]` (the text of the arguments) is on the class. Anything else is `E8xxx: 'X' cannot be created without arguments - give its constructor defaults or add [MarkupCreate ...]`.
3. It is placed where some container's adder accepts it: for an `Element` the adder of the parent is `Add(Element)` and friends ([2.6](#26-children-content-property-property-elements-attached-properties)); a class that is not an element (`TreeNode`, `MenuItem`, `TabItem`) is a tag only where an adder takes its type.

**Order and cycles inside one project.** The generator has no types, so the order problem is solved by having the declarations **before** binding:

| edge | handled by |
|---|---|
| markup uses a class of the code (`<local:Gauge/>`, `Gauge` in `Gauge.fire`) | the DeclIndex has `Gauge` from the token scan; the compiler resolves the generated `new App.Gauge()` later - the resolver collects all classes before it checks bodies (`resolver.c`: `r->classes`) |
| code derives from generated code (`class Toolbar : ToolbarBase`) | the DeclIndex gets `ToolbarBase` from the *root tag* of `Toolbar.fxml` (Parse only: `Class`, `Base`, root type, namespace; the body is not needed) |
| markup uses markup (`<local:Toolbar>` in `Browser.fxml`) | both roots are in the index; Bind of `Browser.fxml` does not need `Toolbar.fxml` to be *bound*, only its root |
| markup root derives from markup (`SearchBar : Toolbar`) | inheritance edges between generated classes: a cycle is `E8xxx` |
| markup contains itself (A contains B contains A) | Bind runs a depth-first search over *usage edges between generated classes* (code classes cannot be seen through): `E8xxx` with the chain |
| a class of the code and a generated class have the same name | `C`: the concrete class is not generated; `CBase` declared in code too: error |
| declaration order in the compiled program | today markup files come first (`pjMarkupFirst`, "so that their classes are there before the scripts use them", `docs/tools/projects.md`). A generated class that derives from a *code* class breaks "markup first". *Assumption A1:* fire needs the base class before the derived one in program order - if so, the workspace orders files topologically by the base edges of the index; if not, nothing changes. Phase 0 settles it. |

**How the declarations are known before binding** (the pre-scan; this answers "scan the `.fire` files without a full type check?" - **yes**):

* `forge serve` already proves the technique: `declarations` (`serve_nav.c:1100`, `svDeclarations`) walks **tokens**, so strings, comments and nested braces do not matter and a half-typed file still works; `SvIndex` (`serve_index.c`) goes down to members and enum members, with type texts, `lambda` types and access, and calls itself "token based on the real lexer, not the parser (which fails exactly where the user types)". What it lacks for this plan: attributes, constructor parameter lists with defaults, enum values, `[...]` arguments, the `#using` context for every file, and the use outside `serve`.
* Phase 2 **extracts and extends that scanner** into one shared file (`native/forge/declindex.c`, used by `serve_index.c`, `svDeclarations` and the generator). It runs over the preprocessed token stream where the preprocessor has run (build), and over the text with the `inactive` ranges removed in serve (*Assumption A9* for `#if`).
* Input sets: the files of the project (`pjResolveFiles`), the libraries the project imports (`libraries[].files` from `forge plan` / serve's `project` message: the sources are there, packages are code-only), and the `.fxml` roots. A standalone script with `#include "X.fxml"` (no project): the including file's text and its includes (the preprocessor has the raw text) - limitation noted in Phase 4.
* Cost: one token scan per file, cached by content hash (the key serve already uses: FNV-1a over path and text). *Assumption A4:* scanning `packages/ui` + `ui.docking` + `ui.code` + `markdown` + `ui.host` (about 26 000 lines) takes a few milliseconds warm and a few tens cold; Phase 0 measures it. If the cold time hurts, a disk cache of the *index* (not of a schema) keyed by file hash is the fallback.

**Where the build calls it.** `pjTryReadSource` (project/workspace.c) generates each markup file while reading it. It becomes two passes: read all texts, build the DeclIndex, then bind and emit the markup files. `fcProcessFileRecursive` (preprocessor, `#include`) and `gxGenerateAny` (serve) get the index handed in (or build the small standalone one).

### 2.6 Children, content property, property elements, attached properties

All of this comes from the members of the container's class chain, not from a row per element.

* **Content (`[Content]`).** An annotated **method with one parameter** is the way a child is added; the parameter's type decides which tags may go there:
  `Panel.Add(Element)` (all panels inherit it), `SplitPanel.Add(Element)` (at most 2: `[Content 2]`, decision-free detail), `Border.SetChild(Element)`, `ScrollViewer.SetContent`, `TabControl.Add(TabItem)`, `TabItem.SetContent`, `TreeView.AddNode(TreeNode)`, `TreeNode.Add(TreeNode)`,
  `DataGrid.InsertColumn(DataGridColumn)`, the four `DockManager` adders (`Place(ToolWindow)`, `SetContent(DocumentArea)`, `PlaceStrip(ToolStrip)`, `SetStatusBar(StatusBar)`) - the table `addCalls` in the schema is exactly this list. About **16 annotations** in `ui*`.
  An annotated **property** (or field) of an element type is a single content that is assigned; of a `List<T>` type a collection that is added to.
  The nearest `[Content]` in the class chain wins, so a derived class can **redirect** its content (example in [8](#8-worked-example-stack-classtoolbar)). The child-count modes `None/Elements/Single/Parts` of today are the result: no adder = `None`, adder of a single-content kind = `Single`.
* **Parts that are no classes** (`<Item>text</Item>` in `ListBox`, `<Suggestion>`, `<Column Header=".."/>`, `<MenuSeparator/>`, `<Menu>`, `<ContextMenu>`) call a method with plain arguments (`ListBox.Add(any)`, `AddColumn(string header, string member, int width)`) or create a `MenuItem` with another tag name. They are 6 rows of today's schema; **they stay as rows of the small overlay** ([3.5](#35-what-stays-by-hand)) rather than growing an annotation that only they would use. (`Column` could be derived from `AddColumn`'s parameter names and defaults; left for later.)
* **Text content** (`<Button>OK</Button>`): sets `Text` when the element has a `Text` member (today's rule, `markupparser.c`), otherwise the `[Content]` member of type `string`. `FlowPanel` (text and elements mixed, text becomes `Run`) is one overlay row.
* **Property elements** (new): `<Owner.Member>` as a child element of `Owner` (or of a class derived from it) sets a member whose value is too big for an attribute.
  ```xml
  <Border>
    <Border.Background><LinearGradientBrush .../></Border.Background>   <!-- a Brush member set to an object -->
  </Border>
  <local:Chart>
    <local:Chart.Series> <local:Line .../> <local:Line .../> </local:Chart.Series>   <!-- a List<Line> member: each child is added -->
  </local:Chart>
  ```
  One child for a member of an object type (assigned), several children for a `List<T>` member (added; `ListBox.Items` in code is `items`, a list). The children are checked against the member's element type. Needs nothing that the XML-ish grammar lacks (the tolerant parser already accepts dots in names, `smNameChar`). Existing `<ContextMenu>` is the one special case: it stays a child tag.
* **Attached properties.** A member annotated with a dotted name is an attached property of that owner: `[Markup "Grid.Row"] public defined int GridRow` on `Element` (5 annotations: `Grid.Row`, `Grid.Column`, `Grid.RowSpan`, `Grid.ColumnSpan`, `DockPanel.Dock`). A user class can declare its own the same way (`[Markup "Canvas2.Layer"]`). Completion offers an attached name when the parent element is the owner (today: the "layout" category, `smAttributesFor`).
* **Collections of data** (`ItemsSource`, `View`, `Source`): kind from the type: a `List`-typed member accepts only `{Binding}`/`{Expr}`; `CollectionView` is a reference kind (key of a `<CollectionView>` in `Resources`).

### 2.7 Value kinds: from the type of the member, not from a table row

Today `PK_*` is *intent* stored per property. Almost all of it is visible in the **declared type**, which Bind reads from the index:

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
| the bool `Horizontal` of `Stack` | (legacy) | `Orientation="Horizontal"` | `true` | one overlay row or a real `Orientation` property in `Stack` ([3.6](#36-the-184-deviations-of-the-ratchet)) |

* The **built-in kinds** (Brush, Pen, Thickness, Geometry, Image, references) remain C code: they are the one place where text becomes `new SolidBrush(UI.Color.Rgb(...))` *at compile time with validation*. They are keyed by the qualified **type name**, so they apply to every property of that type in every library: a user's `public Brush Glow` in a custom element needs nothing. That is about 11 rows, in the overlay.
* The **converter convention** `static T Parse(string)` is the proposal for user types (decision 2). It is checked structurally at compile time and run at run time (the generator cannot run fire code; a compile-time validation by running `Parse` in the sandbox VM that generators of packages use, `docs/spec/GENERATORS.md`, is possible later, cached by input hash). `UI.Geometry.Parse` and `UI.Track.Parse` already follow the convention. Types of other packages can offer it with an extension method? - no: *keep it simple*, the owner of the type adds `Parse` (adding `Brush.Parse`, `Pen.Parse`, `Thickness.Parse` would let the C table disappear later, with a changed - not byte-equal - emitted code; not planned).
* Units (`2.5mm`) in attribute values: unchanged (only in `[Type args]` arguments, as today).

### 2.8 Events and handlers

* An event is a member of type `lambda<A, B, ...>` (optionally `R lambda<...>`) whose name starts with `On`. Argument types come from the type, the return type likewise.
* The generated handler method is `public R Name(any sender, A a1, B a2) { return <default> }` (empty body, overridden in the derived class), as today. Argument **names** are cosmetic; the overlay keeps today's names (`x`, `y`, `button`, `canvas`, ...: 14 small tables `fmArgs*`) for the existing events, new events get `a1`, `a2`, ... (*Assumption A5*: a derived `override` may name its parameters differently - it does today, `any` for types; to be checked for names). The default return of a non-void handler: `bool` -> `true` (today: `OnClosing`, `OnCommit`), other types -> the type default (decision 8).
* The same member can be the event of a custom element (`public lambda<string> OnNavigate`): `OnNavigate="Navigate"` binds it with no table row.
* Handlers stay *methods named in the markup*, overridden by the code-behind; nothing uses reflection (`func (...) on this => { this.Navigate(this.bar, a1) }`).

### 2.9 Styles, templates, data templates, views, bindings - kept as they are

`Resources` (`Converter`, `Style`, `Setter`, `Trigger`, `Condition`, `ControlTemplate`, `DataTemplate`, `CollectionView`), `{Binding ...}`, `{TemplateBinding ...}`, `{Enum}`, `{Static}`, `{Expr}`, `{I18n}`, `[Type args]`, `Name`, handlers, `UIRoot.*`, the design-view rules (`previewSafe`) are **language constructs**, implemented in C
and unchanged in behaviour. What changes is only where they get facts from: `Setter Property="Background"` looks the property up in the *derived* members of the style's `Target`; `Target="Label"` maps to the class by tag
and to the style key by reading its `StyleKey()` literal (default: the class name; `Stack` says `"StackPanel"`, which is what the `styleKey` column holds today). Custom elements can be style targets (`Target="local:Toolbar"`) if they override `StyleKey()`. `ListBox.ItemsSource`, `View`, and the
data-template rules stay as documented in `docs/ui/markup.md`.

### 2.10 serve and the designer on the same model

* Parse + Bind run for `markupModel` (problems with columns, element types, the resolved class), `markupAttributes` (members of the *resolved* class chain, kinds and choices from the derived definition - also for `local:` elements and for unsaved code of the same project), `markupCompletion` (element names from the index: default namespaces + bound prefixes; attributes; enum members; `[Content]` children), `diagnostics` of the `.fxml` document (Bind problems in the Error List with codes).
* The three scanners of `serve_markup.c` collapse: `smTElements` becomes Parse itself (it already has the spans), `smSuggest` asks Parse's tolerant tree for "which element/attribute is at the caret", `smReadInfo` (keys, names, handlers by pattern) reads the same tree. The JSON of `markupModel` stays compatible (new fields only: `type`, `column`).
* **Design view with custom elements.** The preview script runs in a separate process that has only the library packages. For classes **generated from markup** the preview emits the tree *inlined* (the root's base type plus its children, as if written in place). For classes of the **code** the preview emits the nearest base class that is in a library package plus an outline with the class name (a placeholder, like `{Expr}` values are left out today). Classes of libraries the project imports are real (`#import` goes into the preview script; they are not part of the "safe" `UI.*` test but are run as code of the user - *Assumption A7*: same trust as running the program). Including the project's own classes in the preview process was not planned (decision 10); [phase 9](#phase-9-code-at-design-time-and-at-run-time) does it, in a sandbox.
* Property grid of spark: unchanged protocol (`kind` + `choices`); more kinds only if new ones appear.

### Stand phase 2: DeclIndex (12.12.2026)

`native/forge/declindex.c` (included after `dict.c`, so the preprocessor, the workspace, the generators and serve can call it; the amalgamation `libforge.c` is regenerated).
**Built:** one token scan per file (the real lexer; the real parser for attributes only, so the argument texts are those of `FcAttributeDecl.argTexts`), cached by
the hash of path, text and symbols (`FdxCache`; `fdxGlobalCache()` is the cache of the process), merged into an `FdxIndex` (`fdxIndexAdd`, `fdxClassGet`, `fdxFind`,
`fdxQualified` for qualified type names, `fdxChain` for the base chain). Per class: qualified name, kind (class, interface, enum, flag enum, actor), bases as written,
type parameters, attributes (any name, several, constant arguments as text), members - fields, properties, methods, constructors with parameter lists
(`type name = default`), `lambda` members with return and argument types (the flavours `expression`, `field`, ... are kept) - access, `static`/`override`/`defined`,
enum values with their numbers (the resolver's rule: an int literal, else the previous plus one) and **aliases** (equal value to an earlier member), the file's
`#using`/`#import`/`#include`, the runs `#if` leaves out (same evaluation as serve's `inactive`; `-D` adds symbols). `.fxml` roots are classes: `<Stack Class="Toolbar"
namespace="App">` gives `App.ToolbarBase : UI.Stack`, `Base="..."` renames it, `Window`/`View` have no base (reserved roots), a prefixed root resolves through `local:` and
`namespace:p="..."`; an unprefixed tag is read as `UI.<tag>` and marked `baseGuessed` (the default element namespace; Bind confirms it). **Hooks left for later phases:**
the members of a generated class (the `Name=` fields, the handler methods) need the parsed body (phase 1, `markupparse.c`); `serve_index.c` / `svDeclarations` (the C# port, tied to
`SvIndex` and the language services) are **not yet rewired** onto it - their behaviour is unchanged, and so are all `serve-*` fixtures; the workspace and the preprocessor
do not call it before phase 4.
**Command:** `forge-c declindex <files>` (text dump; `--lines`, `--counts`, `--files`, `--scan` in the format of `scan.awk`, `--stats` with cold/warm times, `-D NAME`).
**Tests:** `tests/ide/declindex` (golden dump of `packages/ui`; the index and `scan.awk` give the same 498 lines for `ui`, `ui.docking`, `ui.code`: **155 classes, 261
public fields, 64 public lambdas** - checked; `HAlign` aliases; attributes on class/field/property/method/lambda; `#if` with and without `-D`; `.fxml` roots; the cache; times).
**Findings:** (A2) attributes cannot stand on enum members (`enum E { [X] a }` is a parse error) - so the legacy `Auto` row stays in the overlay; they cannot stand before a
`construct` either (E3000 "can only stand before a method, a field or a property") - `[MarkupCreate]` is therefore a *class* attribute, as planned. (A3) `[Names "a", false, 1]`,
`[Default true]`, several attributes per declaration and free names already parse and compile (conformance step in `tests/ide/declindex`), **no change to the parser was made**.
The attribute is called `[Names ...]` (decided; `Parameters` was also the test runner's attribute on `[Test]` methods, a different meaning).
(A4) measured with `forge-c declindex --stats` (-O2, includes reading and decoding the files): `ui` + `ui.docking` + `ui.code` + `markdown` (45 files, 28 700 lines) **cold 60 ms, warm 10 ms** (warm = every scan cached, the cost left is reading and hashing the text; serve has its texts in memory); the cold time is one scan per file and can run on all cores later; (A9) `#if` is handled in the scan (the active
text is tokenized, the inactive lines blanked), not by `inactive` ranges of a document - the same evaluator.

### Stand phase 3: the derived schema (12.12.2026)

`native/forge/markupderive.c` (after `markupschema.c`) builds the same `FmElementDef` / `FmPropDef` / `FmEventDef` lists as the table, but from the DeclIndex of the annotated packages
(`windows`, `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown`). **The table stays the source of truth**: `FIRE_FXML_SCHEMA=derived` makes `fmSchema` (serve, the generator, `forge-c markup`)
use the derived schema; without it nothing changes. The sources are found through `FIRE_MARKUP_SOURCES`, else `<native root>/../packages`, else `<base>/Source`, else `./packages`.
**Command:** `forge-c markup-schema [--legacy|--derived] [--sort] [--problems] [files]` dumps either schema as text (one block per element/target, `root` lines for `UIRoot.X`).
**Annotations** (all in `packages/ui*`, `markdown`, `ui.host`): `[Markup]` / `[Markup "Tag"]` on a class makes it a tag (attributes are not inherited: only a class with its own `[Markup]` is one);
`[Markup "-"]` marks a base-only class (its members count for the derived classes, no tag: `Element`, `ItemsControl`, `Shape`, `CollectionView`);
on a member `[Markup "Name"]` renames it, makes it an attached property (`"Grid.Row"`, `"DockPanel.Dock"`), a setting of the root (`"UIRoot.Dark"`) or turns a setter method into a property (`SetRows` as `Rows`);
`[NoMarkup]` hides a public member (state, internals); `[Content]` marks the method that takes child elements (`Add`, `SetChild`, ...), with `[Content N]` (at most N), `[Content "Type"]` (other parameter type) and `[Content "Type", N]`;
`[MarkupCreate args...]` is the argument list of `new X(...)` where the default is wrong (`Panel`, `Stack`, `CodeEditor`); `[Names "a", "b"]` names the parameters of a lambda; `[Default x]` is read (on a lambda: what the generated handler returns - a `bool` result defaults to `true`, decision 8; on a property or field since 14.12.2026: the value the designer shows while the attribute is not given, serve's `markupAttributes` `default`).
Parts (`parts` / `partof` / `addcalls`) come from the content slots whose parameter type is not `UI.Element`. The style key is read from the literal `StyleKey()` returns.
**Overlay rows kept from the table** (not derivable): `Item`, `Suggestion`, `Column`, `Menu`, `MenuSeparator`, `ContextMenu`, `Orientation` on `Stack`/`StackPanel`/`SplitPanel`, the part lists of `MenuItem`.
**Tests:** `tests/ide/markup-schema` (golden dump of the derived schema, contains/lacks for annotation kinds, mutation check: a new public field, a renamed one and a dropped `[Markup]` each change the dump),
`tests/ide/markup-schema-compare` (legacy table against derived: `expected-diff.txt`, reviewed, the removed lines in `expected-removed.txt`, and the generator output of all 30 `.fxml` files is identical with both schemas),
`tests/ide/markup-schema-consistency` (the old ratchet unchanged for the table, plus `expected-derived.txt` for the derived schema: what remains is what the annotations say on purpose),
`tests/ide/declindex` (`expected-ui.txt` now holds the attributes). Package tests of `ui` (109), `ui.docking` (29), `ui.code` (42), `markdown` (28), `ui.host` (3) pass.
**What differs, and why it is wanted** (`expected-diff.txt`): the Element chain is complete (`AllowDrop`, `ClipToBounds`, `Cursor`, `Ligatures`, `OnDragOver/OnDragStart/OnDrop`, the members inherited by every part: `ContentAlign`, `DebugLine`, `Palette`,
`CurrentColumn`, `Format`, `FocusPen`, `Hint`, `PasswordChar`, ...); the alignment lists contain `Auto` (decision "Auto stays default and in the overlay": the derived list is the enum, the table left it out);
`create` strings are shorter (`new UI.Label("")` instead of `("", 0, 0)`; only `Panel`, `Stack`, `CodeEditor` carry `[MarkupCreate]`; the generator ignores the difference, checked on the corpus); `ToolStrip` / `StatusBar` are ordinary
element containers and their items ordinary elements (the table made them parts); `FindBar` takes children; `Document` is a part of `TabControl` as well (derived from `TabItem`'s slot).
**Findings** (stale table, fixed or noted): `Documents.OnReorder` has no lambda in `DocumentArea` (dropped); the table's `CollectionView.SortBy` field `sortBy` is gone, the method `SortBy(string, bool = false)` is used (`[Markup "SortBy"]`);
`DocumentArea.Horizontal` / `Shortcuts`, `FindBar.WholeWord`, `Stepper.ItemsSource` were not `public` although the table listed them (now public: the generated code could not set them, TC012); `DockManager.topSize` is `TopSize` now;
the style key of `Documents` is `DocumentArea`. `ToolWindow` has `DockSide` as the markup attribute `Side` (`[Markup "Side"]`), its property `Side` is `[NoMarkup]`.
**Assumptions taken** are in [Appendix A](#appendix-a---assumptions-to-check-in-phase-0), A16 to A22.
**Not done (later phases):** serve's completion and the designer still read the table unless the variable is set; the table is not generated from the code (phase 4/5 decide when the switch flips).

### Stand phase 4: Bind and Emit (13.12.2026)

`native/forge/markupbind.c` (after `fireuigenerator.c`) is the Bind step: `fmbBind(c, text, n)` runs the tolerant parser (`fmpParse`), turns its tree - problems or not - into the `FcXNode` tree
(`fmpToXmlLoose`: unknown prefixes and duplicate attributes do not stop it) and reads it against the **derived schema** into the same `FmDocument` the old reader makes (`fmParse`, `markupparser.c`). It never
throws: every problem is a `FmDiag` with a code, line and **column** (`E8xxx`, [docs/tools/errors.md](tools/errors.md)), sorted by place; an element that cannot be bound is left out of the tree, the rest is bound as
far as it goes. The Emit step is the unchanged generator (`fireuigenerator.c`): it takes the definition of an element from `FmElement.def` (set by Bind; the legacy reader leaves it empty and the generator looks the tag up,
as before), the package to `#import` from `def->package`. The reading rules (resources, styles, triggers, templates, `{...}` values, names, handlers) are those of the old reader - copied, with codes and columns - and the generator's
own checks of a value (`fmConvert`) are run by Bind for every plain text, so a wrong value is a problem with its place instead of a later error of the generator. The sentences of the messages are those of the old reader
where the old one had them (`tests/cases/native` 4852, 4854 look for them), shortened where it listed everything that is known (a hint at the nearest name instead: `Did you mean 'Button'?`).
**Elements by name.** `<Button>` is an element of the default namespaces (the framework: `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown`; a class of the project is never found without a prefix); `<local:Toolbar>` is the class
`Toolbar` of the namespace of the markup (`namespace="App"` on the root), `<m:Card>` the class of `namespace:m="App.Models"` - a class with its own `[Markup]` (A16: no inheritance of tag-ness; a class without it is `E8032`). A custom element has the
tag `App.Toolbar` (its qualified class name), `new App.Toolbar(...)` as creation, its public members as attributes, `[Content]`, `[Names]`, `[MarkupCreate]` as in the framework.
**Two passes.** `pjReadSources` (`project/workspace.c`) reads the files of a project (and of the libraries it references) twice: first those that are no markup (the project's `.fire`/`.script`), then the markup, with the declarations
of **all** files of the project and its libraries - code and `.fxml` roots - handed to Bind (`fmbSetContext`; `markupderive.c` builds one index for them beside the packages and keeps the last such schema). Only a document with a
prefixed tag uses it; all others are bound against the schema of the packages. The problems of a file are one error each in the plan (`win.fxml(3,4) E8032 ...`).
**The switch** (gone in phase 8: [stand 8b](#stand-phase-8b-the-old-path-is-removed-13122026)). Until then a variable selected the old path (the table, the old reader, the generator with the tag lookup) or Bind and Emit on the derived schema; the derived path needs the sources of the packages (`FIRE_MARKUP_SOURCES`, `<native root>/../packages`, `<forge>/Source`).
**Consumers.** `fmGenerateScript` (the gateway of `forge ui`, `markup --list`, the preprocessor's `#include "X.fxml"`, the workspace), serve's `markupModel` (`problems` have `column` and `code` too), `gxGenerateAny` (`forge generate` and serve's `generate` of a `.fxml`:
diagnostics with column and code `E8xxx` instead of `GEN`). `forge-c ui` prints `File.fxml(line,column) E8034 message`; `markup --parse` has printed the parse problems with their `E8001`-`E8012` since phase 2. The designer of spark (`tools/spark/ext/markup/markup.fire`) reads `line`, `column` and `code` of the problems of `markupModel`: the squiggle under the name at the column, the lists with column and code, the jump to line and column, the hover with code and message ([markup](ui/markup.md#the-editor)).
**Output.** The generator output of all 30 files of `markup --list` (the 27 `.fxml` of the repository and 3 fixtures; the roadmap counted 26) was byte-equal between the old path and the derived one apart from the arguments of `new X(...)` that the table
wrote out (`("", 0, 0)`) - the reviewed difference of phase 3; the files that are errors fail on both sides.
**Tests.** `tests/ide/markup-bind` (the problems with code, line and column, the nearest-name hint, parse problems and Bind problems together, a project with `local:Toolbar` run end to end, the same project wrong in the ways a prefix can be, serve's `column`/`code`,
the legacy comparisons of that time (`markup-schema-compare`, the table half of `markup-schema-consistency`) went with phase 8); `serve-markup-model` updated (the problems carry code and column, a text with a
wrong tag and a cut tag has both; `Auto` is in the alignment choices). Package tests of `ui` (109), `ui.docking` (29), `ui.code` (42), `markdown` (28), `ui.host` (3), `dialogs` (24) and the native markup cases (3217, 3219, 4150, 4408, 4850-4854; VM and native) pass with `derived`.
**Limits (open, see section 7a / the report of the phase):** a document without a project (`forge ui X.fxml`, `#include "X.fxml"` of a script, serve's `generate`) knows the packages only - `local:` and bound prefixes fail there (done in [phase 7a](#stand-phase-7a-the-markup-of-a-project-in-serve-and-on-the-command-line-13122026): serve and `--project` feed it the workspace);
the root must still be `Window` or `View` (any root: done in phase 5); `Target="local:X"` of a style and own classes in `ControlTemplate` targets are not read (phase 5: prefixed targets of the packages work, classes of the project stay open, see the stand of phase 5); the default element namespaces are still the five packages (decision 6 of section 7a - namespace tags instead of auto-import - done afterwards: `E8036`, see the stand of phase 5);
classes of a package outside the `ui` family (`Packages/*.fpk`) are not indexed for a prefix (done in [phase 7b](#stand-phase-7b-installed-packages-in-the-markup-context-13122026)).

### Stand phase 5: any root and the data context (13.12.2026)

**The decisions of Phase 4 (P4.1-P4.5).**
* **P4.1 imports in the `.fxml`:** the auto-import of `ui.docking`, `ui.code`, `ui.host` and `markdown` is over. An element of such a package is written with the prefix of a namespace bound on the root
  (`namespace:dock="UI.Docking"`, `<dock:DockManager>`; the conventional prefixes are `dock`, `code`, `host`, `md`), and the binding *is* the import: the generator writes `#import "ui.docking"` (and the `#using`) for every bound namespace of a package.
  An old file that writes `<DockManager>` gets the error **`E8036`** that names the prefix to write (and the namespace to bind) - an error and not a warning, because there is no warning channel on the plan/build path (`FC_ERR_MARKUP` carries errors only).
  The 3 of the 27 files of the repository that used such elements are migrated (`tools/spark/app/MainWindow.fxml`, `tests/cases/native/markup/Shell4851.fxml`, `packages/ui.docking/testing/WorkbenchSample.fxml`); their generated scripts equal the old ones apart from the added `#using`.
* **P4.2 `[Markup]` is strict:** a class that derives from a `[Markup]` class and has no `[Markup]` of its own stays `E8032`. What forge generates carries the attribute: the class `CBase` generated for an element root is `[Markup] class CBase : T` (the declaration index synthesizes it the same way), and the code-behind that the templates
  **FXML Window** and **FXML View** make (`forge new`, spark's *Add view*, the C# editor's dialog use the same `templates/Code/...`) is `Name.fxml.fire` with `[Markup] class Name : NameBase`; `tests/ide/templates` checks the file and builds the project. Nothing else makes a code-behind (`forge generate`, serve's `generate` only translate a `.fxml`).
  The classes generated for `Window`/`View` are no elements and carry no attribute.
* **P4.3 any root:** `<Stack Class="Toolbar">`, `<local:Toolbar Class="SearchBar">` (visual inheritance), `<Button Class="Title">`: the generated `CBase` derives from the element and *is* it (`this`), no field, `Name` on the root is `E8042`; attributes of the root go on `this` in the constructor
  that calls the element's own (`base(...)` from `[MarkupCreate]`/the constructor); children go through the content rule of the element. `Window` and `View` stay reserved. Cycles (`A` contains `B`, `B` derives from `A`, ...) are **`E8037`** (a depth-first search over bases and the classes that a markup uses; **limit:** what only code
  classes create is not seen - a cycle through them is a run-time recursion, as in any code). A part (`ToolWindow`, `Document`, ...) as the root is `E8033`.
* **P4.4:** `forge ui X.fxml`, `#include "X.fxml"` of a script and serve's `generate` have no project of their own: a `local:` or a bound project prefix fails there. Done in [phase 7a](#stand-phase-7a-the-markup-of-a-project-in-serve-and-on-the-command-line-13122026): serve's `generate`, `markupModel`, `checkProject` and `forge ui|generate --project` bind against the sources of a project; `#include` looks into the including script ([6e](#stand-phase-6e-a-declared-data-type-13122026)).
* **P4.5 gaps:** `Target="dock:DockManager"` (an element of another package, with a bound prefix) is a valid target of styles and control templates now (`tests/ide/markup-bind`). A class *of the project* as a target (`Target="local:Toolbar"`) was open here and is done in Phase 6 ([stand phase 6](#stand-phase-6-property-elements-converters-style-chains-data-context-13122026)). **Classes of `Packages/*.fpk` outside the ui family** for prefixes need the index of the installed packages' sources in the markup context: **Phase 7b** (done: [stand](#stand-phase-7b-installed-packages-in-the-markup-context-13122026)).

**`UI.Markup.Window` and `UI.Markup.View`** (`packages/ui/94_markup.fire`, always there, usable without markup): the boilerplate that every generated window or view had (`framebuffer`, `Window`, `UIRoot`, `OnTick`, `Run`, `Show`, `ShowMessage`, `Open` / `view`, `Attach`) lives there; the generator writes
`class CBase : UI.Markup.Window` with `construct() : base(width, height, "title")` and no longer the boilerplate. The design view (`FxPreview`) stays self-contained. The names were chosen in this phase (`UI.Markup.Window`, not `UI.MarkupWindow`: the namespace keeps them apart from `UI.Window`-like names; inside it the global `Window` is `global.Window`).
**The concrete class is never generated:** `Class` names the hand-written class (`Name.fxml.fire`); the 27 files and the templates already work like that. **Project explorer:** nesting `xyz.fxml.fire` under the `.fxml` is done in [phase 7c](#stand-phase-7c-the-explorer-nests-the-code-behind-13122026).

**Data context per element (decision 11).** `UI.Element` has `DataContext` (own, else the parent's), `SetDataContext(object)` (an own context; `undefined` gives it up again) and `OnDataContextChanged()`; an element that has no context of its own takes the one of the parent **when it is added** (`Panel.Add`, `Border.SetChild`,
`ScrollViewer.SetContent`, `SplitPanel.SetFirst/SetSecond`, `TabControl.Add` call `child.ParentChanged()`) and gives it up when it is removed. **Re-propagation (the open point of decision 11):** a change of a context (own or the one that an ancestor gives) walks the elements below that follow it (`ContextChildren()`: containers override it; the ones with an own context stop the walk)
and calls `OnDataContextChanged()` on each; a generated class with bindings overrides it and connects its bindings to the new object (`fxUnbindAll`/`fxBindAll`) - so a custom element inside a window follows `window.SetDataContext(...)` and every later change. `UI.Markup.Window.SetDataContext` sets the context of the window's root panel; `UI.Markup.View.SetDataContext` that of its panel (a view that is attached to a container follows the container's).
`this.DataContext` stays readable in the code-behind of a window or view. **Limits:** the containers of `ui.docking`, the rows of lists and the `DataContext` attribute of an inner element were open here; they are done in Phase 6 ([stand phase 6](#stand-phase-6-property-elements-converters-style-chains-data-context-13122026)).

**Tests.** `tests/ide/markup-root` (a project with a `Stack` root, a root with a prefixed base - visual inheritance -, a `Button` root, a `View`, `E8037` cycles of all lengths, `E8042`, part roots; the program runs), `tests/ide/markup-bind` (`E8036`, prefixed targets), `tests/ide/templates` (the code-behind with `[Markup]`), package tests `MarkupRootTests` in `packages/ui/testing` (8: the roots without markup too, the data context per element: takes the parent's, follows its change, keeps its own, flows through containers, a view follows its container),
`declindex` goldens (the synthesized root classes, `uses`). The `tests/ide/markup-parse` case fails in a worktree below a folder named `.claude` (its `find` skips hidden folders) - not a result of the changes; run from a path without it it passes.

### Stand phase 6: property elements, converters, style chains, data context (13.12.2026)

Four commits: property elements and converters, the rename `Window`/`DataContext`, the style chain, the data context (see `git log`).

**A. Core.**
* **Property elements** `<Owner.Member>` (also with a prefix: `<local:Chart.Items>`) are children of the element in the Parse tree (`via`/`viaMode`): the member is **assigned** (an object, or a text that is converted like the attribute), **added** (a `List<T>` member: every element of the content is `Add`ed) or **called** (a setter method). The owner is the element or one of its bases. The generated code makes the
  objects with `take` (`p.Member = take e`, `p.List.Add(take e)`), because a local `var e = new X()` belongs to the constructor block ([ownership](language/13-ownership.md)). Problems: **`E8070`** (the tag as such: owner, member, attributes, twice, misplaced) and **`E8071`** (the content: empty, text and elements, more than one element, an element of the wrong class); [errors.md](tools/errors.md).
* **Converters (decision 2):** a type with `public static T Parse(string)` or `public static T TryParse(string)` is a value type of the markup, found structurally in the declaration index (`FmPropDef.parse`, kind `PK_Parse`); the code is `T.Parse("text")`, so a `Parse` that throws throws when the window is made, and `TryParse` gives `undefined`. **Open question reported:** with both, `Parse` is emitted.
* **Text content:** the text of an element goes to a member marked `[Content]` of type text (`FmElementDef.textProp`); a property element of a text member takes its text (trimmed, nothing else is done with it).
* **`Path.Data`** is a real property (`Geometry`, converted by `UI.Geometry.Parse`); `SetData(string)` stays for code. **`Orientation`, `Rows`, `Columns` stay overlay rows** (a stack's `Horizontal` bool; `Grid.SetRows`): the `List<Track>` fields are `[NoMarkup]` and used by other code, and a text like `"60, *, auto"` is not a property element; a decision for you, if the real property is wanted.

**B. Style class chains.** A style (and a control template) is found by the **class** of the element and the classes it derives from: `Target="Stack"` reaches a `Stack` and everything derived from it, `Target="local:Toolbar"` a class of the project (`FmStyle.def`/`FmTemplate.def`), `Target="Element"` every element.
The rules are applied **in the order of the chain, base first, so that the more derived class wins** (`Element.StyleKeys()`, applied by `Element.ApplyImplicitStyles()`; the order is one loop and can be turned round there). WPF has no class chain (it looks at the exact type; inside one style a later setter wins), so there is no model to copy; "derived wins" is the order of CSS specificity and of inheritance.
An explicit `Style="key"` still replaces the implicit ones. **Behaviour changes:** the key is the class name: `Target="Stack"` is key `Stack` and no longer reaches a `StackPanel` (before: key `StackPanel`); `Target="StackPanel"`, `Panel`, `Element` now reach what derives from them. The library classes count by their simple name (`UI.*`, `Markdown.*`), others by the qualified name; the class is read from `"" + this` (`Type.Of` costs 2 ms),
the keys are cached per class, the styles per class and dictionary (`ResourceDictionary.StylesFor`, reset by `AddStyle`/`Merge`). Cost: none without styles, about +10 % for a tree of 1500 elements with two styles (195 ms against 180 ms for `Update()`).

**C. Data context gaps.** `UI.Element.DataContext` is a property with `get` and `set` now (the setter is `SetDataContext`). A `DataContext` attribute of an inner element takes `{Binding path}`, `{Expr}` or `[Type]` (a literal is `E8052`); the generator reads the context of the *parent* for it, writes the new one and connects the bindings that depend on it again; two-way is a generator error; a path that breaks gives back the parent's context.
`ItemsControl` rows and the containers of `ui.docking` (`DockManager`, `DockPane`, `ToolWindow`, `FloatWindow`, `ToolStripPanel`, `DocumentArea`) call `ParentChanged()` after `Parent = ...` and override `ContextChildren()`. **Not done:** the nodes of a `TreeView` are no `Element`s (nothing to pass on); the elements of a control template follow the control; the row of a list did not get the *item* as its context here - done in [phase 6b](#stand-phase-6b-binding-mode-row-context-pascalcase-13122026).

**D. The rename `window`/`dataContext` -> `Window`/`DataContext`** of `UI.Markup.Window`/`View` (request of the coordinator, the Color-Color rule of SPEC.md): generator, `libforge.c`, `94_markup.fire`, `ui.docking`, `ui.host`, spark, tests, docs. `framebuffer`, `view` and `UIRoot` stayed lowercase here (`framebuffer` and `view` follow in [phase 6b](#stand-phase-6b-binding-mode-row-context-pascalcase-13122026)). This breaks decision 1 for code-behinds that wrote `this.window`/`this.dataContext`; the repository was migrated (the native test copies with an own field `window` stay).

**Tests.** `tests/ide/markup-members` (a project: lists, an object, text, converters; a program that throws; the problems `E8070`/`E8071`), `tests/ide/markup-bind` (`Target="local:Toolbar"`, the literal `DataContext`), package tests `packages/ui/testing/style_chain_tests.fire` (11) and `data_context_tests.fire` (4), `packages/ui.docking/testing/context_tests.fire` (3),
the goldens of `markup-schema`, `markup-schema-compare`, `markup-schema-consistency`, `declindex`. `markup-parse` runs by hand in a worktree below `.claude` with a path that ends in a slash.

### Stand phase 6b: binding mode, row context, PascalCase (13.12.2026)

Three commits (see `git log`): the binding mode, the item as the context of a row, `Framebuffer`/`View`.

**A. Binding mode lax/strict for converters.** A converter class (phase 6, kind `PK_Parse`) is called as `Parse` (strict) or `TryParse` (lax); a class with only one of them uses that one, with one rule for bad input:

| mode | `Parse` | `TryParse` only | `Parse` only |
|---|---|---|---|
| strict | `T.Parse("x")` | `Conversion.Required(T.TryParse("x"), ...)`: `undefined` throws `ArgumentException` | `T.Parse("x")` |
| lax | `T.TryParse("x")` when present | `T.TryParse("x")` | `Conversion.Lax(...)`: the exception is caught, the result is `undefined` |

In lax a direct attribute keeps the property's default when the result is `undefined` (`T fxP = ...; if (fxP != undefined) { x.P = take fxP }`); a style setter or a trigger gets the `undefined`. **Where the mode comes from** (first that is set): the root attribute `Binding="lax|strict"` (a bad value is `E8050`), the project setting `markupBinding`, `--types strict|lax`, the project's `typeChecking`, else lax. Class converters exist only inside a project (`local:`), so a file level `#strict`/`#lax` for `#include "x.fxml"` scripts has no use and is not offered; the root attribute covers a single file.
`FmPropDef` carries `hasParse`/`hasTryParse`; the open question of phase 6 (a class with both) is answered by the mode. Built-in kinds (numbers, colors, ...) are still checked while translating (`E8050`); a class converter is not (its text is not known to the generator).
**Proposal, not built:** the same mode could steer other lax/strict places of the binder, for instance an unknown attribute or enum text and a binding path that does not resolve: strict would make them errors while translating, lax would keep today's behaviour. Whether each of them is worth it is open.

**B. The item is the data context of its row.** In every `ItemsControl` (`ListBox`, `ListView`, `DataGrid`) the row element has the item as its `DataContext` (`Element.SetOwnDataContext(any)`: it also holds an `undefined` item, and does not take ownership). A row built from a template follows the item through `{Binding}`; a row without a template is text as before (`ToString`/`DisplayMember`). `SelectedItem` is unchanged. `Add`/`Remove`/`Clear`/`SetItems`/`SetView` and a replaced item (`Poll` sees the same count and another item) rebuild the rows they touch and give them the new contexts; `DataGrid.BeginEdit` gives the cell editor the item. `ComboBox`, `ComboList` and `SuggestList` have no templates (text rows), a `TreeView` node is no `Element`: nothing to do there. `http.pages` used its own copy of the row loop; it calls `PrepareRows`/`MakeRow` now.
**Not done:** a row template cannot reach the context of the *list* (no `ElementName`/`RelativeSource`/`Source` in a data template); the list's own context is behind the row's. (done in [phase 6c](#stand-phase-6c-binding-sources-elementname-and-relativesource-13122026).)

**C. `framebuffer`/`view` -> `Framebuffer`/`View`** (generated `UI.Markup.Window.Framebuffer`, `UI.Markup.View.View`; generator `fireuigenerator.c`, `94_markup.fire`, the preview class, the reserved names of the schema). Like phase 6D this breaks decision 1 for a code-behind that wrote the old names (`this.view`, `win.framebuffer`); the repository was migrated. Unchanged on purpose: `Name="..."` objects, the native test copies that own a field of that name (`3217`, `3219`, `4408`), and the `PageState.framebuffer` of `http.pages`. The 12 `http.pages` native cases imitate a generated view: their field is `View`, because `http.pages` reads `page.View` by name.
The golden `tests/ide/declindex/expected-ui.txt` was stale (MenuItem `ToolTip`) and is regenerated.

**Tests.** `tests/ide/markup-members/modes` (5 projects: lax, `--types`/`typeChecking` strict, `markupBinding` strict, override, bad setting) and `badroot`, `packages/ui/testing/data_context_tests.fire` (8), native case `4856` (VM and native), `markup_roots_tests`, `markup-root`.

### Stand phase 6c: binding sources, ElementName and RelativeSource (13.12.2026)

The gap of phase 6b - a row of a data template cannot reach the context of its list - is closed. Four commits (see `git log`): the runtime, the translator, the tests, the docs.

**A. Syntax.** `{Binding Path, ElementName=name}` is allowed in a `DataTemplate` (the name is an element of the file; unknown = `E8053`), and a new option `RelativeSource=Self | Parent | TemplatedParent | Ancestor:Type[:n]` (the wording `FindAncestor` is not used). The path starts at the found element itself
(`{Binding DataContext.Title, RelativeSource=Ancestor:ListBox}`, `{Binding Width, RelativeSource=Ancestor:ListBox}`). `ElementName` and `RelativeSource` exclude each other (`E8051`). `{Binding}` without a path with a source is the element itself, read only. Works in elements of the markup, data templates and (`ElementName`, `TemplatedParent`, the others) control templates. `Type` is a tag, a prefixed tag or `ItemsControl`; a derived class matches.

**B. Runtime (`packages/ui`).** `UI.Binding` got a relation (`UI.BindingSource.Object | Self | Parent | Ancestor`, `SetRelation`, `Element.Bind(..., relation, relClass, relLevel)`): the source is found at the synchronisation (`Self`: the target; `Parent`: its parent; `Ancestor`: `Element.FindAncestor(key, level)` by the class keys of `StyleKeys()` - no `Type.Of`
in the hot path), and the ancestor again only when `Element.TreeVersion` changed (bumped when an element that is in a window is put into another container). Elements of the markup use probes on the found element; `Element.WatchTree(lambda)` (a counter, so a program without such bindings pays one integer test in `ParentChanged`) binds them again when the element is moved or a context above it changes.
**Cost.** 400 visible rows with an ancestor binding in the second label against 400 with a binding to the item: about 0.6-0.8 s each for build and 20 cycles (`BindingSourceTests.ManyRowsWithAnAncestorCost...`, machine under load); no measurable difference.

**C. Translator.** `markupparser.c` reads the option (shared by the binder: `E8051` for an unknown form, a bad level, both sources); `markupbind.c` resolves `Ancestor:Type` to a class (unknown = `E8053`), `E8054` for `TemplatedParent` outside a control template, `RelativeSource` on a `CollectionView` and `TwoWay` without a path.
**Warnings** are new in the binder (`FmDiag.warning`; printed by `forge ui`, `severity: "warning"` in `markupModel`, they do not stop the build; a project build and the editor show them since phase 6d): no ancestor of that type in a window file; the first step of the path is no member of the class when it is completely known (no unknown base, no generated class; `get_X`/`set_X` count) -
for `Self` and `ElementName` an error `E8053` in the strict mode (`Binding="strict"`, project `markupBinding`, `--types`). `Ancestor` is only a warning (the ancestor may be a class that derives). `fireuigenerator.c`: `local.Bind(..., UI.BindingSource.X, "Key", n)` in templates, `FindAncestor`/`Parent` in the probe code, `fxWatchTree()`. In the lax mode a source that is found at run time is read with
`Reflect.Has` / `UI.M.PathGet` (a typo gives `undefined`, not the `MissingMemberException` of a probe); the strict mode keeps the exception. Serve: completion of `RelativeSource=` (`Self`, `Parent`, `TemplatedParent`, `Ancestor:<Tag>`), the rename leaves such bindings alone (a hint).

**D. Broken bindings.** The behaviour **today** was measured (docs/ui/markup.md, "Broken bindings: what happens"). Finding: the statement "a typo in a path is silent in lax mode" holds for the rows of a data template (`UI.M.PathHas/PathGet`) but **not for the elements of the markup**: their probes throw `MissingMemberException` (`'P' has no member 'Nmae' - no probe can be registered there.`) when the context is set, in both modes;
an unknown `ElementName` member too, when the window is made. Decided (see section 7a) and built in [phase 6d](#stand-phase-6d-broken-bindings-and-the-visibility-of-binder-warnings-13122026): lax silent, strict error.

**Tests.** Package: `BindingSourceTests` (9: ancestor of the list, base classes, Self/Parent, level, moved element, TwoWay, ElementName for rows, TemplatedParent, many rows) and `MarkupSourceTests` (6, `MarkupSources.fxml`: markup with all sources, broken path, move, TwoWay, control template) in `packages/ui/testing`; native cases `4857` (VM and `--engine native`) and `4858` (`E8053`); `tests/ide/markup-bind` (errors, warnings, strict, `markupModel` severity), `serve-markup-model` (completion), `serve-rename-source` (rename); goldens: `declindex/expected-ui.txt`; `markup-schema-compare/parity.sh` leaves the files with `RelativeSource` out (the old reader has none).
**Limits.** `TemplatedParent` is for control templates only; `ElementName` in a control template reads an element of the file; a data template still has no names or handlers. The legacy reader (`FIRE_FXML=legacy`) refuses `RelativeSource` and keeps its old rule for `ElementName` in a template.

### Stand phase 6d: broken bindings and the visibility of binder warnings (13.12.2026)

Built what 7a ("Broken bindings") decided, and found out first what of the visibility of the warnings (decision: build output, Error List, underline) existed.

**A. Broken bindings.** The rule of the table in `docs/ui/markup.md` ("Broken bindings: what happens") holds for every binding: `undefined` on the way is a normal state (both modes); a **typo** (a step that names a member the object does not have) is **silent in lax** and an **error in strict** (`E8053` when translating where the class is exactly known - `Self`, `ElementName`, as before -, else a `MissingMemberException` at run time); unknown names and bad syntax are errors in both (`E8053`, `E8051`); `Ancestor` with a missing member stays a warning in both modes.
Generator (`fireuigenerator.c`): in a lax document every step of a path is guarded with `Reflect.Has` before its probe is registered, the value is read with `UI.M.Step(v, "Name")` (`undefined` for a missing member) and a `TwoWay` write uses `UI.M.PathHas`/`PathGet`; in a strict document the probe and the member access are as before (the probe throws `MissingMemberException`), rows get `Element.Bind(..., strict: true)`. Runtime (`packages/ui`): `UI.M.Step`, `UI.M.PathHas(item, path, strict)`, `UI.Binding.Strict`, the last parameter `strict` of `Element.Bind`. **Behaviour change:** a typo in the path of an element of the markup was a `MissingMemberException` in both modes; it is silent in lax now.
Compile-time errors of strict mode: only where a class is exactly known (`Self`, `ElementName`); the data context is set by the code-behind and has no static type (there is no typed view), so a typo there is the run-time exception. Nothing else was found that is "fully known" - the check could grow with a declared context type (open).

**B. Visibility of the binder warnings** - what existed, what was missing:

| Place | Before | Now |
|---|---|---|
| `forge ui`, `markupModel` of serve (`severity: "warning"`, line, column, code) | there | unchanged |
| project build (`forge build`, `run`, `test`; the text output and `--report json`) | **missing**: the warnings of the binder were dropped when the project was planned | printed as `win.fxml(5,23): warning E8053: ...` (with the column, like the errors of markup) and in the report with `severity`, `code`, `file`, `line`, `column`; the build is not stopped. `FcDiagnostic.showColumn`, `PjSource.warnings`, `pjCollectSourceWarnings` |
| spark Error List, build diagnostics (`--report json`, text of forge run/test) | the list and the squiggles of an open file handle severity and column | the text parser of spark (`DiagnosticText`) reads `file(line,column)` too |
| spark markup editor (`spark.markup`): problems of `markupModel` | **shown as errors** (the editor ignored `severity`: red squiggle, error in the Error List) | a warning is a yellow squiggle and a warning in the Error List (`SparkMarkup.Problem.Warning`) |

The squiggle mechanism (`UI.Code.Diagnostics` of the code editor, red/yellow by severity, hover with code and message, the Error List with the Column) existed for scripts and for markup; nothing new was needed for it.

**Tests.** Package: `LaxBindingTests` (6) and `StrictBindingTests` (5), `packages/ui/testing/broken_binding_tests.fire` with `MarkupBroken*.fxml`; native cases `4859` (lax) and `4860` (strict), VM and `--engine native`; `tests/ide/markup-warnings` (build output, report, lax and strict projects); spark `F4Tests` (a binding warning in the markup editor: yellow squiggle, warning row in the Error List).

### Stand phase 6e: a declared data type (13.12.2026)

The open point of 6d ("the check could grow with a declared context type") is built, by the decision "Das waere auch schoen" (strict mode: a compile-time check of the data context through a declared type). Documented in [docs/ui/markup.md](ui/markup.md#a-declared-data-type).

* **`DataType="<Type>"`** on the root (new root attribute, E8021 lists it) and on a `DataTemplate` (new attribute). The name `DataType` was chosen (nothing in the roadmap or the code named one before); a value is `local:Name`, `m:Name` (bound prefix) or a qualified name (`UI.Label`, `App.Models.Cart`; a class of `ui` may drop `UI.`); it is a class or interface of the declaration index (`E8055` when it is none, an enum, empty).
* **Checks** (`markupbind.c`, `fmbCheckDataTypes`, after the checks of the sources): every binding that reads the data context - the elements below the root, the rows of the data templates, the `Source` of a `CollectionView` - is walked step by step through the declared member types (`fmbWalkPath`; fields, properties, methods, base classes and interfaces; stops without a message at `any`, numbers, texts, generics other than `List<T>`, arrays, classes that are not completely known, a method, a path with `[...]`). The class of the rows of a list is `DataType` of its template, else the element type (`List<T>`, `T[]`) of its `ItemsSource` (or of the `Source` of its `View`); a template that lists disagree on or none uses is not checked (a fixed point over the templates, because a list inside a template can give another template its class). An inner `DataContext="{Binding Path}"` switches the class below it. A miss is **`E8056`** at the attribute: a warning in the lax mode (as the other binder warnings: build output, report, `forge ui`, `markupModel` with `severity`, so the spark editor shows the yellow squiggle at the right column), an error in the strict mode. Without `DataType` nothing changes.
* **A document without the classes of a project** (`forge ui X.fxml` without `--project`; serve's documents of a project have them since [7a](#stand-phase-7a-the-markup-of-a-project-in-serve-and-on-the-command-line-13122026)) cannot look `local:Model` up and then says nothing and checks nothing; the classes of `ui` are known everywhere. New with it: `#include "X.fxml"` of a script that is no part of a project looks the classes of `local:` and `DataType` up in the text of the *including script* (`fmGenerateScriptFrom`, the preprocessor remembers the text it reads) - a first step of the phase 7 item "`#include` gets the declarations" (limit: only the including file, not the files it includes in turn).
* **The given object** (cheap check, done): in the strict mode the generated `OnDataContextChanged` throws an `ArgumentException` when the object that arrives is no instance of the declared class (an `undefined` is fine); the lax mode accepts anything. `this.DataContext = model` / `SetDataContext(model)` are unchanged.
* **Tests.** `tests/ide/markup-datatype` (a project that runs, strict and lax projects with the exact messages, columns and the report, `E8055`, `forge ui` with `UI.*` types, an element root, serve's `markupModel` and `markupAttributes`), native cases `4861` to `4864` (VM and native), package tests `DataTypeTests` (4) in `packages/ui/testing/datatype_tests.fire`; goldens: `markup-schema-consistency` (`DataTemplate.DataType` as a language attribute).
* **Open:** the rename of a member (serve's refactor) does not look into `DataType`d paths; serve's completion offers `DataType` and, since 7a, its values (the prefixes, the classes of a namespace); the `[Type ...]` object of an inner `DataContext` ends the check instead of giving its class.

### Stand phase 7a: the markup of a project in serve and on the command line (13.12.2026)

First item of phase 7 (serve and designer), the part that needs no decision: the editor service and the command line bind a markup file against the **sources of its project**, as the build does, instead of the packages only.

* **serve** (`serve.c` `svMarkupSources`): the files of a project (`project` message: the files and the libraries it lists; the text of an open document is the editor's, `text` of a request wins for its own file) become the context of Bind (`fmbSetContext`) for the duration of a request - `markupModel` (document's project, else `key`), `generate`, `checkProject` (once per check, over its snapshot), `markupCompletion` and `markupAttributes` (new optional `path`, `text`, `key`). The context is process state of the binder (and its schema cache), so it is entered under the lock of the generators (`svMarkupEnter`/`svMarkupLeave`): the check thread and the main thread do not mix their contexts. A document without a project is bound alone as before. Cost: the schema of a project is rebuilt when a source changes (`fmdProjectState` is cached by a hash of all sources) - the same as a build; measured on the test projects about 100 ms per changed text (not measured on a large project).
* **Completion from the index** (item "custom elements from the index"): `<local:Ti` offers the classes of the namespaces the document binds (`local`, `namespace:p="..."`), **not** the base class a markup file generates when its code-behind exists (`TitleBase` when `Title` is there); the attributes of `local:Title` come from its class chain (`markupAttributes`, with `path` for the prefixes); `DataType="` offers the prefixes, `DataType="local:` the classes of the namespace (not enums).
* **Warnings in serve's `generate` and `checkProject`:** the non-fatal problems of the binder (`E8053`, `E8056`) are `warning` items there now (they were only in `markupModel`); `forge generate <file.fxml>` prints them too.
* **Command line:** `forge ui X.fxml --project <file.fireproj>` and `forge generate X.fxml --project <file.fireproj>` bind against the plan of that project (`gxMarkupEnter`: the sources of the plan, no generation of the markup files; a project that cannot be planned: the file is bound alone). `forge ui` without `--project` binds the file alone. `forge generate` without `--project` searches the nearest `.fireproj` upward from the file (decision of 13.12.2026; `tests/ide/markup-generate-nearest`); a file in a folder that is not part of that project is bound against it all the same.
* **Tests.** `tests/ide/serve-markup-project` (markupModel with and without the project, the design view, generate, checkProject, the completions, the attributes of a prefixed tag), `tests/ide/markup-ui-project` (`forge ui|generate --project`). The existing `serve-markup-model`, `serve-check`, `serve-generate-project` are unchanged and pass.
* **Open (phase 7):** the design-view inlining below. (The explorer nesting is 7c. The three scanners of `serve_markup.c` were already down to one parser in phase 1: `smTElements`, `smReadInfo` and `smSuggest` all read the tree of `markupparse.c` - nothing left to remove.)

### Stand phase 7b: installed packages in the markup context (13.12.2026)

The second item of phase 7: `<g:Gauge>` of an installed package that is not of the ui family (`Packages/*.fpk`, a `[Markup]` class in the prelude of one of its imports) is known to the markup of a project that references the package.

* **What is handed to Bind** (`project/linkplan.c` `pjPackageSources`): next to the sources of the project and of its libraries, the prelude files of the imports of the packages the project references - and of the libraries it needs - and of the imports those `requires`, except the **standard** packages (the ui family comes from the package sources as before: `markupderive.c`). References: `name`, `name@version`, `github:owner/repo` (through the lock file, as the link resolves them). The store is the one of the forge in use (`FIRE_PACKAGES`, next to the program); it is read once until its folder changes, the prelude texts once until the file changes (a cache of stamped texts: serve asks with every request).
* **Where:** the build/plan (`pjReadSources` takes the specs of the plan's `packages`), `forge ui|generate --project` (7a), and serve: the `project` message has an optional `packages` (names, `name@version` or the plan's objects; `packages` of its `libraries` are added), spark sends the project's (`PlanProject.ServeParams`). A client that sends none gets the project without the packages: its editor then marks such an element as unknown while the build knows it - the spark change closes that.
* **Class kinds:** the classes of a package are in the context as project classes (`custom`: found by prefix and qualified name, no tag of their own); an `#import "Vendor"` in the program is still needed to link the package, as for any package (the generator writes `#using` for the namespace).
* **A fix on the way:** the tree delete of the build (`nbDeleteTree`, which the conformance runner uses for its folders) followed symbolic links and emptied what they pointed to - a test that links the installed packages into a store wiped them. It removes the link now (the behaviour of .NET's recursive delete).
* **Tests.** `tests/ide/markup-package-classes` (a package `Vendor` with a `[Markup]` element in a store of links: `forge run` of the project, `forge ui` with and without `--project`, serve with `packages`: the model, the completion `v:`, the attributes of `v:Gauge`).

### Stand phase 7c: the explorer nests the code-behind (13.12.2026)

Decision 3 of section 7a: in the project explorer `X.fxml.fire` is **nested under `X.fxml`**, which has two children, *Designer* and the code-behind; a double click on the `.fxml` still opens the designer.

* **Model** (`tools/spark/services/42_explorer.fire`): `ExplorerModel.NestCodeBehind` (a name rule: `A.fxml.fire` belongs to `A.fxml` in the same folder, compared without regard to case) takes the code-behind row out of its folder and puts it under the markup row, after a new row of kind `designer` (value `designer:<path of the .fxml>`, symbol `View`, text from the new parameter `designerText`, in spark `explorer.designer` in the six languages). A code-behind without its markup file stays a file row. The rows are made in `Project` after all files are in (the plan's and those on the disk), before the sort.
* **App** (`tools/spark/app/Explorer.fire`): a `designer:` row opens the markup file (`OpenPath`: the designer), is no file for Delete/Rename (they test `file:`/`dir:`), and a new file goes into its folder. A double click on the `.fxml` row opens the document and opens/closes the row (`TreeView`'s own behaviour: "expands/collapses it and activates it").
* **Tests.** `ExplorerTests.CodeBehindNested` (services: the nesting, the orphan, the values), `ExplorerMenuTests.CodeBehind` (the app: the tree, both rows open, nothing to delete on the designer row, the target folder). Docs: `docs/tools/spark.md`.
* **Rename, move and delete take the pair along** (done 13.12.2026, decision of the owner): see `docs/tools/spark.md`; `Explorer.fire` (`InputDone`, `Confirmed`, `Transfer`), tests `ExplorerMenuTests.CodeBehindPair`, `ExplorerTests.CodeBehindOf`. The class inside is not renamed with the file (a refactoring of its own).

### Stand phase 7d: placeholders in the design view (13.12.2026)

Decision 10: the design view draws the elements of classes of the code as placeholders (inlining or running the project classes stays later).

* **Generator** (`native/forge/fireuigenerator.c`): in the preview an element whose definition is `custom` (a class of the project) becomes a `UI.StackPanel` with a `UI.Label` showing `‹tag›`; of its attributes only those a `UI.Element` has are emitted (position, size, margin, visibility), the rest (own properties, events) is dropped, `itemsSource` sample rows and property elements/parts of a placeholder are skipped, children are added with `Add`. Fields of the preview script use `UI.StackPanel` for them. The real generated code is unchanged.
* **Test.** `tests/ide/serve-markup-project`: `markupModel` with `preview` of a window with two `local:Title` elements has no problems, the script has no `App.Title`, and `forge run` of it prints the layout (`@1 6 6 120 14`: `Width` honoured).
* **Open:** inlining the markup of a markup class (`Title.fxml`) into the design view of the page that uses it; the placeholder has no own size when the element sets none.
* **Known, not from this phase:** a preview with a `View` root fails in the script (`TC008 'FxPreview' has no field or property 'View'`), with or without custom elements.

### Stand phase 7e: the project of a markup file without `key` (13.12.2026)

The designer of spark asks `markupModel`, `markupCompletion` and `generate` about an `.fxml` file with `path` and `text`, without opening the document in serve and without a `key`. So that `local:` classes are known there, a request without an open document and without `key` takes **the first project that has the file among its files (or those of its libraries)** (`svMarkupProjectOf`); a file of no project is bound alone, as before. The property grid of spark's designer sends `path` and `text` with `markupAttributes` now, so the grid of `<local:Title>` shows the attributes of its class (the Designer test of the F4 tests runs unchanged; the project-bound case is covered on the serve side). Test: `tests/ide/serve-markup-project` (a loose copy stays unknown, the project's own file is bound against the project).

### Stand phase 8a: the generated reference page (13.12.2026)

`forge markup-schema --docs` writes the list of all elements with their properties (enum choices in brackets) and events as markdown: `docs/ui/markup_reference.md` (generated, header says so; `tests/ide/markup-reference` regenerates it and diffs it with the file, so a change of the annotations that is not reflected there fails). The hand-written table of `docs/ui/markup.md` stays (it carries the prose: what an element is, how its children are written); it points to the generated page for the complete list. Replacing the hand-written table by the generated one would lose that prose - a decision for the owner (see the report).

### Stand phase 8b: the old path is removed (13.12.2026)

Decision of the owner (variant 1): `derived` is the only path.

* **Removed from forge-c:** the hand-written table (`markupschema.c`: ~64 element rows, ~280 property rows; what was left of it that is no table - the types, the converters, the reserved names, the six overlay rows `Item`, `Suggestion`, `Column`, `Menu`, `MenuSeparator`, `ContextMenu` - is `markupdefs.c`), the old reader (`markupparser.c`: `fmParse`, `fmValidate`, the readers of elements, styles, templates and resources; what Bind and the generator share of it - `fmReadValue` and the bindings, the namespace scope, the XML-tree helpers - is `markupvalue.c`), `fmpToXml` (the strict conversion of the tolerant tree), the switch `FIRE_FXML` (all values), `FIRE_FXML_SCHEMA`, `markup-schema --legacy`, and the fallbacks to the table in `fmdBuild`, `serve_markup.c` (the root settings come from the derived schema now) and `biscuitgenerator.c`. The generator `fmUiGenerate*` is the Emit step and stays.
* **No silent fallback.** Where forge cannot find the sources of the packages (`FIRE_MARKUP_SOURCES` - when set it is the only place -, `packages/` next to `native/`, `Source/` next to forge, `./packages`), the schema is empty and every markup file is the error **`E8090`** (`Name.fxml(1,1) E8090 The sources of the packages windows, ui, ... were not found: put them in Source/ next to forge, or set FIRE_MARKUP_SOURCES ...`) in `forge ui`, `generate`, the build, serve's `markupModel`; `forge markup-schema` exits with 2 ([errors](tools/errors.md), [markup](ui/markup.md#where-forge-reads-the-elements-from)). `E8012` (a prefix without `xmlns:`, of the strict reader) is not issued any more.
* **Tests.** `tests/ide/markup-schema-compare` (legacy against derived) is deleted; `markup-schema-consistency` keeps the derived half as its only check (`expected.txt` is the former `expected-derived.txt`); `markup-bind` lost its legacy steps and `old.fxml`; every `env FIRE_FXML=...` is gone from the steps; new `tests/ide/markup-sources-missing` (E8090 in `forge ui`, `generate`, `build`, serve, `markup-schema`). The suites that run `.fxml` with a forge that has no `Source/` next to it (a test distribution) set `FIRE_MARKUP_SOURCES` to the `packages/` of the checkout, as before.
* **The C# mirror `src/fire.UI.Markup` (decision 13) is not deleted:** it is not obsolete - `fire.Editor` (spark-sharp, published beside spark-fire: `publish.cmd`, `setup-sharp.iss`), `fire.Project`, `fire.Tooling` and `fire.Testing` reference it (see the report of 13.12.2026 below); the mirror holds more than the `.fxml` classes (`BiscuitGenerator`, `DataModelGenerator`, `FalstadImport`, `CircuitSamples`). It is open until spark-sharp goes. *(22.12.2026: spark-sharp went, and `src/fire.UI.Markup` with it.)*
* **(2) `docs/ui/markup.md`:** the hand-written table stays (the prose); the generated page is the complete list - as recommended.

## 3. How the definitions arise

### 3.1 The derivation rules

| input in the code | result in the schema |
|---|---|
| a class with `[Markup]` (or with a `[Markup]` class in its chain) | an **element/part**; tag = class name (`[Markup "Documents"]` renames the tag); package = where the class came from (replaces `fmElementImports`) |
| `class A : B` | **inheritance** of exposed members, events, content, attached properties; `Element` gives `Left Top Width Height Visible Enabled Margin HorizontalAlign VerticalAlign Min/Max Background Foreground Pen Font FontSize ToolTip Style Template` to everything under it - the "common" row group (`fmCommon`) disappears |
| `public T Name` field or property, PascalCase, in a class with `[Markup]` (or the member itself has `[Markup]`) | **attribute** `Name`, kind from `T` ([2.7](#27-value-kinds-from-the-type-of-the-member-not-from-a-table-row)); the default value is not needed |
| `[Markup "Other"]` on a member | the markup name is `Other` (a dotted name: attached property or `UIRoot.` prefix) |
| `[NoMarkup]` on a member | not exposed (the exceptions inside a `[Markup]` class) |
| `public [R] lambda<A,...> OnXxx` | **event** `OnXxx` with those argument and return types |
| `public bool/int/.. lambda` named without `On` | a Code property (`{Expr}`) |
| enum members | `choices`; equal values = aliases (replaces `fmEnumAliases`) |
| `[Content]` on a method/property | the content slot ([2.6](#26-children-content-property-property-elements-attached-properties)) |
| constructor parameters | `create`: required parameters get type defaults, optional ones their defaults; `[MarkupCreate args]` overrides |
| `public override string StyleKey() { return "X" }` | the style key of the element |
| `static T Parse(string)` on a type | the converter of properties of that type |
| `///` doc comment of a member | the `detail`/description in completion and the property grid (a bonus; the infrastructure `DocComments` exists in serve) |

### 3.2 What is exposed, and the annotations

The question "which public members are markup properties" decides how much has to be annotated, and **ROADMAP section 22 (PascalCase of all public members) changes the answer**: today the convention "public + capitalised = API, public + lowercase = internal state shared between UI classes (`parent`, `host`, `cw`, `actualWidth`, `items`)" holds, and the ratchet (`scan.awk`) uses it. Section 22 will rename about 257 such members of `packages/ui` (and 109 of `ui.code`, 85 of `ui.docking`, ...) to PascalCase; after that the capital letter no longer separates a setting from an internal. **A rule that exposes every public PascalCase member would put `ActualWidth`, `Parent`, `Items` into every property grid.**

Recommended rule (decision 1, **option A**): **opt-in by class.**

| annotation | on | meaning |
|---|---|---|
| `[Markup]` | a class | the class is a markup element; its public PascalCase fields/properties and `On*` lambdas are exposed; `[Markup "Tag"]` renames the tag |
| `[Markup]` / `[Markup "Name"]` | a member | exposes that member (also in a class without `[Markup]`: the 7 `UI.Root` settings, setter methods such as `SetRows`), under that name; a dotted name makes it attached |
| `[NoMarkup]` | a member | exclude from a `[Markup]` class (`Element.Hover/Pressed/Focused`, ...) |
| `[Content]` / `[Content N]` | a method or property | the content slot of the class; `N`: at most that many children |
| `[MarkupCreate args]` | a class | the constructor arguments the element is created with (`Panel`, `Stack`: `0, 0, 100, 100`) |

*Why this minimum:* four names, one concept each; a custom-element author writes **one line on the class** (`[Markup]`) and everything public and capitalised works - the same effort as "automatic" - while the framework classes stay safe against section 22 (an unmarked class exposes nothing, and a new internal member in a `[Markup]` class turns the golden test red, see 4). No `[Attached]`/`[Rename]`/`[Event]`/`[MarkupType]`: attached and rename are the same fact (a markup name), events and kinds are read from types, and a type that needs its own conversion gets a `Parse` method, not an annotation on each property. Attributes need no language change (`docs/language/08-classes.md` "Attributes"; `forge test` reads `[Test]`, the editor `[Colorize]`; precedent for compile-time attributes of this kind: `[Remote]`, `[Page]`, `[Keep]`).

Option B (default-on: every `UI.Element` subclass and every public PascalCase member is exposed, `[NoMarkup]` to exclude): fewer annotations today (about 75: no class `[Markup]`, but 24 `[NoMarkup]` classes) and the most "automatic" for authors, but **only as long as section 22 has not made the internals PascalCase**; afterwards it needs about 250 `[NoMarkup]` marks in `ui*`. Option A's cost today is about 115 mechanical one-liners.

The count for option A in `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` (estimate from the schema's rows; a script can write them from the current schema): `[Markup]` on about 58 classes, `[Content]` about 16, `[Markup "..."]` about 25 (5 attached, 7 `UIRoot`, 12 renames from [3.6](#36-the-184-deviations-of-the-ratchet), `Documents`), `[NoMarkup]` about 8, `[MarkupCreate]` 2 - **about 115 lines**, replacing 64 element rows, about 280 property rows, 29 renames, `addCalls` and the import table.

### 3.3 Where the truth lives

In the **annotated UI code**, next to the member it describes. There is no second table for anything that can be derived; the C overlay ([3.5](#35-what-stays-by-hand)) holds only language-level things. The doc table in `docs/ui/markup.md` becomes generated from the schema dump (`forge markup-schema --docs`, Phase 8), so a new property is a one-line change in one place and shows up in the compiler, the completion, the designer and the docs.

### 3.4 When it is derived, and where it is cached

**At compile time, from the sources, in memory.** Reasons:

* Packages are **code-only** (ROADMAP "Packages bleiben Code-only"): `ui`, `ui.code`, user libraries all arrive as sources, so the declarations are always at hand; a library of the user is covered the moment it has `[Markup]` classes. No step to run at `package-dist`, nothing to be stale, no `libforge.c` regeneration per schema change.
* The project's **own** classes (the goal of this plan) can never be in a package JSON; the compile-time index is needed anyway. One mechanism for both.
* The index is the thing `forge serve` already keeps per file by content hash; the generator can use the same cache.

A per-package `markup.schema.json` written by `package-dist` (the earlier draft in ROADMAP_IDE F4) stays an **optimisation** to consider only if Phase 0 shows a cold-start problem: it would be an *index cache*, validated by the hash of the package's files, never a second source of truth.

Invalidation: per file by hash of path and text (as `SvIndex`); the bound result of a document by (its text, the hashes of the files it resolved against). A change in a `.fire` file invalidates the bindings of the open markup documents of the project (serve's `change` already re-plans the other open documents of a project).

### 3.5 What stays by hand

A small file (`native/forge/markupoverlay.c`, about 100 lines, replacing most of the 560 of `markupschema.c`):

* the **language**: meta elements `Window`, `View`, `Resources`, `Converter`, `Style`, `Setter`, `Trigger`, `Condition`, `ControlTemplate`, `DataTemplate`, `CollectionView` with their attributes (15 of the 184 ratchet entries are exactly these), `UIRoot.*` as a prefix, the value extensions;
* the **built-in value kinds** keyed by type (about 11, [2.7](#27-value-kinds-from-the-type-of-the-member-not-from-a-table-row)) and the icon list source (`UI.Icons`);
* the **call parts** that are no classes: `Item`, `Suggestion`, `Column`, `Menu`, `MenuSeparator`, `ContextMenu` (6 rows), `FlowPanel` text runs;
* **legacy**: renamed attributes (`x` -> `Left`, ... 5 pairs), `Orientation` of `Stack`/`SplitPanel` if it is not made a real property, `Auto` hidden in `HAlign`/`VAlign` (*Assumption A2*: attributes on enum members are not supported, so a member cannot say "do not offer me"), event argument names of existing events;
* nothing for third-party libraries: they use annotations only (no plug-in overlay).

### 3.6 The 184 deviations of the ratchet

`tests/ide/markup-schema-consistency/expected.txt` has **184** lines: 62 `extra` (in the schema, no matching public capitalised field), 97 `missing` (public field the schema lacks), 25 `noelement` (an `Element` subclass that is no tag). I classified every line by reading the code (`scan.awk` on the sources: 155 classes, 76 of them derive from `Element`, 261 public fields and 64 public lambdas with capitals). The causes explain far more than the count suggests: a lot of the file records the **scanner's** limits (it sees no properties with bodies, no base chain) and lowercase fields, not real gaps in the schema.

| cause | entries | what happens in the derived model |
|---|---:|---|
| **language constructs**, not class members: `Style.Key/Target/BasedOn`, `ControlTemplate.Key/Target`, `DataTemplate.Key`, `CollectionView.Key`, `Converter.Key/Type`, `Setter.Property/Value`, `Trigger.Property/Value`, `Condition.Property/Value` | 15 | stay in C (overlay); the ratchet knows them as "language", not as deviations |
| **properties with bodies** (the old scanner skips them): `ItemsSource` of 5 lists (`ComboBox`, `DataGrid`, `ListBox`, `ListView`, `Stepper`), `CodeEditor.Text/Language/FindBar`, `FindBar.MatchCase/Target/UseRegex/WholeWord`, `TextArea.Text`, `Document.Title`, `PropertyGrid.SelectedObject` | 15 | **vanish**: the index sees properties |
| **lowercase public fields** of `ui.docking` and `CollectionView.SortBy`: `ToolWindow.CanClose/CanFloat/FloatX/Y/Width/Height/Title` (7), `DockManager.Left/Top/Right/BottomSize` (4), `ToolStrip.CanOverflow/Row/ShowGrip` (3), `ToolStripButton.ShowText/Spring`, `ToolStripLabel.Spring`, `ToolStripProgressBar.Maximum/Value`, `CollectionView.SortBy` | 20 | **vanish when ROADMAP section 22 renames them** (they stop being exceptions: the field *is* `CanClose`); until then 20 stop-gap `[Markup "CanClose"]` on the fields, or do section 22 for `ui.docking` first (decision 5) |
| **the child grammar is not inherited by the old schema** (common properties missing on parts such as `ToolWindow`, `Document`, `ToolStrip*`, `StatusBar`: `Element.Left/Top/Width/.../Style/Template/ToolTip` 21 entries; own base classes not followed: `AutoSuggestBox` <- `TextBox` 5, `FindBar` 5, `StatusBar` 5, `ToolStrip` 4, `ToolBar` 3, `Document` 2, `ToolStripLabel` 2, `ListBox`/`ListView.FocusPen` 2, `Line.Fill`, `Run.WordWrap`) | 51 (21 + 30) | **vanish**: inheritance follows the base chain |
| **members the schema never listed**: `Button.ContentAlign`, `CodeEditor.DebugLine/DebugFrameLine/OnEditMenu/OnGutterMenu/OnMarker/Palette`, `DataGrid.CurrentColumn/SortDescending`, `DataGridColumn.Format`, `Image.SourceConverter`, `MenuItem.Heading/Indent`, `PropertyGrid.EditorFor`, `RadioButtons.DisplayMember`, `TextArea.FadeBottom`, `TextBox.FocusPen/PasswordChar`, `TreeNode.Bold/Color/Faded/Icon/IconOpen`, `TreeView.OnContextMenu/OnNodeDragOver/OnNodeDragStart/OnNodeDrop` (27) and on `Element`: `AllowDrop`, `ClipToBounds`, `Ligatures`, `OnDragStart/OnDragOver/OnDrop`, `Hover/Pressed/Focused` (9) | 36 | **appear automatically** (that is ROADMAP section 14: `AllowDrop` and the drag events; `Cursor` is the lowercase field `cursor`, one rename). Each is a *new attribute*: review the list once; `[NoMarkup]` for `Hover/Pressed/Focused` (state set by the system; they stay usable in `Trigger`), `PropertyGrid.EditorFor`, `CodeEditor.Palette` if wanted |
| **attached properties** under another name: `Element.Dock/GridRow/GridColumn/GridRowSpan/GridColumnSpan` (the schema has `DockPanel.Dock`, `Grid.Row`, ...) | 5 | `[Markup "Grid.Row"]` on the 5 fields |
| **renames / setter methods**: `Orientation` (`Stack`, `StackPanel`, `SplitPanel` -> bool `Horizontal`) 3, `Side` (`ToolStrip`, `ToolWindow` -> `DockSide`) 2 + `DockSide` 3 (the same members seen from the other side), `DataGridColumn.Type` -> `Kind` 2 (extra + missing), `ToolWindow.OnClose` -> `onClose` 1, `Grid.Rows`/`Columns` (`SetRows/SetColumns`) 2, `ListBox/ListView.View` (`SetView(view, own)`) 2, `Path.Data` (`SetData`) 1 | 16 | `[Markup "Side"]` etc. on the members, or small API changes that make the markup name real: a `Rows`/`Columns`/`Data` property with a setter, an `Orientation` property on `Stack`/`SplitPanel` (an enum `Orientation`, additive) - then they vanish too. `View` keeps one overlay detail (it passes `own = false`) |
| **`TabItem.Content`** (the content of a tab) | 1 | `[Content]` |
| **`noelement`**: popups and internals (`ComboList`, `CompletionList`, `DialogButton`, `DialogSymbol`, `DockPane`, `DocumentGroup`, `FloatWindow`, `FluentButton`, `HoverBox`, `LayerPanel`, `MenuPopup`, `PropertyCategoryRow`, `PropertyRow`, `SignatureBox`, `SuggestList`, `ToolTipPopup`, `ToolStripOverflow`, `ToolStripPanel`), abstract bases (`ItemsControl`, `Shape`), strip items without a tag today (`ToolStripComboBox`, `ToolStripSplitButton`, `ToolStripTextBox`, `ToolStripTreeComboBox`) | 24 | option A: **nothing to write** (no `[Markup]` = no tag). Decide whether the four `ToolStrip*` items should become tags (`[Markup]` one line each). Option B would need 24 `[NoMarkup]`. |
| **`DocumentArea`** (tag `Documents`) | 1 | `[Markup "Documents"]` |
| sum | **184** | |

In words: **122 entries (66 %) need no annotation** (15 + 20 + 51 + 36; the 20 depend on section 22 or take stop-gaps), **15 (8 %) are language** (stay in C), **47 (26 %) need an annotation or a tiny code change** (5 + 16 + 1 + 24 + 1; the 24 `noelement` need none under option A, which makes the figure 23 under A). Under option A the whole `ui` family needs about 115 annotation lines in total ([3.2](#32-what-is-exposed-and-the-annotations)) because the schema's `create`, adders and tag/class pairs are not in the ratchet.

**The ratchet changes its job.** Today it compares code to table, which no longer exist as two things. It becomes a **golden test of the derived schema**: `forge markup-schema <project|package> --text` (new, Phase 3) dumps, for each element, its tag, class, package, creation, content slots, attributes with kind and choices, events with signatures; `tests/ide/markup-schema` diffs it against a checked-in golden file. A new public member of a `[Markup]` class, a renamed field (ROADMAP section 22!), a removed enum member all show up as a diff that someone must accept, which is the ratchet's purpose kept. Until the switch, the same dump of the *legacy* table gives the comparison of Phase 3 ([4](#4-migration-and-compatibility)).

## 4. Migration and compatibility

Rules:

1. **Every existing `.fxml` and code-behind keeps working unchanged** (26 files in the repository: `tools/spark/app/MainWindow.fxml`, the samples, the templates, the UI tests, the doc images). Generated class names, field names, handler names and signatures (apart from the cosmetic argument names), `Run/Show/Open/Attach`, `dataContext`, `fx...` private names stay. *Violated since phase 6 and 6b:* `window`/`dataContext` became `Window`/`DataContext` (phase 6), `framebuffer`/`view` became `Framebuffer`/`View` (phase 6b); a code-behind that wrote the old names has to follow.
2. **Old enum names** (`Stretch`, `Left`, `Right`, `Top`, `Bottom`, and `halign`/`valign`/`x`/`y`/`vmode`/`hmode` as attribute names) are still read: the first through enum aliases (equal values), the second through the 5 legacy rows of the overlay.
3. **New generator next to the old one.** Phases 3-4 add the derived schema and Bind/Emit *beside* the table-driven code; `FIRE_FXML=legacy|derived` (environment, default `legacy` until the switch) selects it per process; `forge-c markup --list <files> --out <dir>` (exists: the per-file output harness of `tests/compare-frontend.sh`) writes the outputs of both, so one script compares them.
4. **Comparison criterion.** Per file: byte-equal after a normaliser that rewrites known differences only:
   * `var eN = new T(args)` lines where the derived creation passes fewer arguments than the old `create` (defaults) - **allowlist of the 45 create strings**, each checked once against the constructor;
   * handler parameter names `x,y,button` vs `a1,a2,a3` (until the names are carried over);
   * the new default element namespaces order of `#using`/`#import` lines.
   Anything else is a failure. A **behaviour** check backs it: the layout dump (`FxDump`, as the design view prints it) of all 26 documents, run headless in both modes, must be equal; plus `forge test packages/ui/testing`, `packages/ui.docking`, `tools/spark/app`, `tests/cases/native/markup` in VM and native.
5. **The ratchet turns into the golden test** ([3.6](#36-the-184-deviations-of-the-ratchet)); the `expected.txt` of the old check is kept until Phase 3 ends as the list of what the new schema must still explain (the 15 language entries are carried over).
6. **Intended differences** (reviewed once, documented): the 36 new attributes ([3.6](#36-the-184-deviations-of-the-ratchet)); `HAlign`/`VAlign` choices unless `Auto` is hidden (decision 9); completion order and detail text (type names instead of the fixed words `int`, `bool`); Bind messages with a code and a column instead of `line n: ...; ...`. `tests/ide/serve-markup-model` is updated for these and for nothing else.
7. **Switch** when the comparison is clean over the corpus and two weeks of the spark build use `derived` as default with `legacy` as the fallback; then the tables go (Phase 8). After that `FIRE_FXML` is removed.
8. **Do not keep the C# mirror in sync.** `src/fire.UI.Markup` is obsolete (decision 13 asks only whether to delete it).

## 5. Phases

Effort: S = a day or two, M = three to six days, L = one to two weeks of one person (*Assumption*, not measured). Phases 1 and 2 are independent.

| # | Phase | Result / milestone | Effort | Depends on |
|---|---|---|---|---|
| 0 | **Spikes** | Answers to A1, A2, A4, A5, A9, A14; a timing of the token scan over `ui*`; a hand-made `Toolbar` compiled to see the generated shape | S | - |
| 1 | **Parse** | `native/forge/markupparse.c`: one tolerant parser (spans, line/column, never fails, text nodes, `Prefix:Local` and `Owner.Member` names). `smTElements` and `fcXmlParse` (for `.fxml`) replaced by it; `smSuggest` and `smReadInfo` read its tree. xml.c stays for the Falstad import. **No change in output.** | M | - |
| 2 | **DeclIndex** | `native/forge/declindex.c`: extracted from `serve_index.c`/`svDeclarations`, extended with attributes, constructor parameters with defaults, enum values, lambda signatures, qualified type names, `.fxml` roots as synthesized classes; usable from the build (workspace, preprocessor) and from serve; cached by content hash. `forge-c declindex <files>` dumps it. | L | - |
| 3 | **Derived schema, beside the table** | annotations in `packages/ui*`, `markdown`, `ui.host` (about 115 lines); `native/forge/markupderive.c` builds the `FmElementDef`/`FmPropDef` structures *from the index* so that serve and the generator can use either; `forge markup-schema` dump; the ratchet's `expected.txt` mapped to the golden test; ROADMAP section 22 note for `ui` | L | 2 |
| 4 | **Bind + Emit; switch to derived** (done, [stand](#stand-phase-4-bind-and-emit-13122026)) | `markupbind.c`; `fireuigenerator.c` consumes the bound tree (the 310-line `fmUiGenerateLines` split into collection of facts / printing); two-pass `pjTryReadSource`; error codes `E8xxx` with columns; the `FIRE_FXML` switch (removed in 8); the comparison of [4](#4-migration-and-compatibility) clean over the 27 files (the roadmap counted 26); **custom elements by prefix work here** (`local:`/bound prefixes, `[Markup]` classes of the project and of libraries, `[Content]`, own events and properties) - the first user-visible result | L | 1, 3 |
| 5 | **Any root, generated concrete classes** (done, [stand](#stand-phase-5-any-root-and-the-data-context-13122026)) | `<T Class="C">` for any `T`; default concrete class; visual inheritance; cycle/ordering rules; optional `UI.MarkupWindow`/`MarkupView` (decision 3); new test documents (`packages/ui/testing/MarkupToolbar.fxml`, ...) | M | 4 |
| 6 | **Property elements, user converters, collections** (done, [stand](#stand-phase-6-property-elements-converters-style-chains-data-context-13122026)) | `<Owner.Member>`, `List<T>` members, `static T Parse(string)`, text content rule, `Orientation`/`Rows`/`Data` as real properties (or the overlay rows) | M | 4 |
| 7 | **serve and designer** | `markupModel` (types, columns), `markupAttributes`/`markupCompletion` from the index and Bind for custom elements, `diagnostics` for `.fxml`; the three scanners of `serve_markup.c` removed; design view: inlined markup classes, placeholders for code classes; spark `ext/markup` property grid for custom elements | M | 4 (5, 6 for the new features) |
| 8 | **Drop the tables, docs** (done, [stand 8a](#stand-phase-8a-the-generated-reference-page-13122026), [8b](#stand-phase-8b-the-old-path-is-removed-13122026)) | `markupschema.c` cut to the overlay; `docs/ui/markup.md` table generated (`forge markup-schema --docs`); `forge amalgamate packages/forge/native/libforge.c` (`--check`); remove `FIRE_FXML`; update docs/ROADMAP* | S | 4-7 |
| 9 | **Code at design time and at run time** ([phase 9](#phase-9-code-at-design-time-and-at-run-time)) | a sandbox policy for the VM (denied capability categories, `SandboxException`), `[RuntimeOnly]`/`[DesignOnly]`/`Design.Active`, the designer runs the classes of the project inside the sandbox, placeholders with the reason, `[DesignData]` | L | 7, 6e |

**Tests per phase.**

* 0: findings added to Appendix A.
* 1: `tests/ide/serve-markup-model` unchanged (offsets, `insertAt`, the half-typed cases); new `tests/ide/markup-parse`: mutants of the 26 files (cut at every tag boundary, an unclosed tag, an attribute without quotes, a stray `<`) must give a tree and problems, never a crash; the 26 documents parse without a problem.
* 2: `tests/ide/declindex`: golden dump of `packages/ui` (cross-check with `scan.awk`: 155 classes, 261 public fields, 64 lambdas), enum values and aliases of `HAlign`, attributes on a field/property/method/class, `#if` ranges; existing `declarations` and `serve-*` fixtures unchanged; timing printed.
* 3: `tests/ide/markup-schema` (golden of the derived schema for `ui`, `ui.docking`, `ui.code`, `markdown`, `ui.host`); `tests/ide/markup-schema-compare`: derived vs legacy dump with a reviewed `expected-diff.txt` (the 36 new attributes, the language entries); a mutation check (add a public field, rename one, drop `[Markup]`: the golden fails).
* 4: `tests/ide/markup-parity` (the `markup --list` harness over the 26 files in both modes + normaliser); `forge test` of `packages/ui/testing` (Markup*, `tree_tests`), `ui.docking`, `ui.code`, `tools/spark/app` (F4 tests) in VM **and native**; `tests/cases/native/markup`; new negative cases: unknown element, class without `[Markup]`, no default constructor, wrong content type, usage cycle, unknown prefix, package not imported, with the exact message, code, line and column.
* 5: root `Stack/Border/Label/TextBox`, `Class`/`Base`/`namespace`, a code-behind that declares the concrete class, one that does not, visual inheritance, bindings in a custom element (own `DataContext`, inherited).
* 6: property elements (single, collection, wrong type), `Parse` convention (found, wrong signature, run-time failure text), `Orientation` compatibility.
* 7: `tests/ide/serve-markup-model` extended (types, columns, `local:` completion, attributes of a custom element), spark `F4Tests` (designer on a document with a `local:` element), the design view of an inlined markup class.
* 8: `forge amalgamate ... --check`, the docs build check, `tests/ide/markup-schema` golden current.

## 6. Risks

| risk | why | answer |
|---|---|---|
| Order of compiler phases | the generator runs *before* the parser (`pjTryReadSource`, `fcProcessFileRecursive`) and now needs project declarations; the `#include` form has no project | DeclIndex is token-only and built first; `#include` of an `.fxml` in a script without a project indexes the including file and its includes; documented limitation: custom elements must be declared there. A1 (base before derived) decides whether the workspace sorts files. |
| `#if` and `-D` in the scan | conditional members/classes | scan the preprocessed tokens in the build; use `inactive` in serve; A9. A `conditional` flag exists in `declarations` for exactly this. |
| Fault tolerance in the designer | Bind must give a result for half-typed markup and half-typed code | Bind never throws, unresolved elements stay nodes with a problem; preview emits placeholders; the index tolerates a missing `}` (tokens, brace matching as `svMatchBrace`). |
| Performance | every keystroke in a `.fxml` can ask `markupModel`, `markupAttributes`, `markupCompletion` | per-file index cache by hash; derived defs cached per project generation; Bind of one document is linear; target **less than 5 ms** warm per request (*Assumption*, to be measured in Phase 0/3). |
| native forge-c versus fire | the generator in fire would be nice for self-hosting | **stays C.** (1) It runs in the preprocessor, project loading and `forge serve`; (2) `ISourceGenerator.Generate(path, text, ctx)` (docs/spec/GENERATORS.md) sees one file and its output must depend only on that input (forge caches by hash) - Bind depends on other files; (3) package generators run as separate VM programs, built-in generators go first anyway. A fire generator would need an extended interface with the project's declarations and a persistent process: not worth it for a table that is shrinking to 100 lines. |
| Two copies of forge (`libforge.c`) | every change needs `forge amalgamate` | Phase 8 does it once; each phase's PR runs `--check`; the C# mirror is not touched. |
| Section 22 renames | renaming the 257 internals of `ui` with option B or with an unmarked option A class would expose them | option A + golden test: the rename turns the golden red with exactly the list; the person doing the rename adds `[NoMarkup]` (note in ROADMAP section 22). |
| Exposure of API by accident | `[Markup]` on a big class publishes all its capitalised members | the golden test shows every addition; a class that wants to be careful marks members instead of the class. |
| Annotation churn in `ui*` | about 115 lines in 25 files | scripted from the current schema; the golden test of Phase 3 proves the result equals the legacy table before anything else changes. |
| Design view with custom elements | the preview process does not have the project's classes (A7) | inline markup classes, placeholders for code classes; decision 10. |
| Message format change | `FC_ERR_MARKUP` joins all problems into one message; spark/serve parse "line n: " from it | serve already gets a list (`problems[]`); the build path keeps the format until the switch, then moves to `file(line,column) E8xxx`. |
| `Parse`-convention surprises | a type with an unrelated static `Parse(string)` | it only applies when the type is the type of the *attribute being set*; the generated call is visible in `Generated script`. |

## 7. Open decisions for you

1. **Exposure and annotation names.** Option A (recommended): `[Markup]` on the class opts a class in; four names: `[Markup]`, `[NoMarkup]`, `[Content]`, `[MarkupCreate]`; about 115 mechanical lines in `ui*`, robust against ROADMAP section 22. Option B: every `Element` subclass is a tag and every public PascalCase member an attribute, `[NoMarkup]` to exclude (about 75 lines now, about 250 more after section 22). Do you accept the names (`Markup`/`NoMarkup`/`Content`/`MarkupCreate`; `Content` is WPF's word and generic - alternative `MarkupContent`; `[Test]`-like attributes live in one namespace of names, a flag enum with the same name would change their meaning)?
2. **Converter convention.** `public static T Parse(string)` on the property's type (zero annotations), checked structurally at compile time and run at run time? Or an attribute (`[MarkupParse "Name"]`) so a differently named method can serve, or a compile-time run of `Parse` in the sandbox VM for early errors?
3. **Window root semantics.** Keep `Window`/`View` as reserved roots (decided in this plan) - and do you want their boilerplate moved into `UI.MarkupWindow`/`UI.MarkupView` (fire classes; makes user root kinds possible, changes the generated text, not the behaviour), or leave it in the generator? Is "generate the concrete class `C` when the project does not declare one" what you want, or should `Class` always name a class written by hand?
4. **Compile-time source.** In-memory scan of the sources (recommended) versus a JSON per package written at `package-dist` (the earlier draft). I recommend the first and the JSON only as a measured cache.
5. **ROADMAP section 22 and the markup.** Do section 22 for `ui.docking` *before* Phase 3 (removes the 20 stop-gap renames), and add "mark internals `[NoMarkup]` / check the golden test" to every package's rename step? Or keep stop-gaps `[Markup "CanClose"]` meanwhile?
6. **Default element namespaces.** Keep today's behaviour (unprefixed tags find `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` and import them automatically), or require `#import` for everything but `ui` in new documents (a warning first)?
7. **Order of delivery.** Wait for the switch (Phase 4) before custom elements appear, or ship a hybrid earlier (legacy path for the 64 known tags, derived path for prefixed tags only, right after Phases 2-3)? The hybrid gives goal (a) about a phase earlier at the price of code that is deleted afterwards.
8. **Events.** Argument names for new events (`a1, a2` or a convention, or `[MarkupArgs x, y]`), and the default return of handlers that give back a value (`bool` -> `true`; what for `int`, `string`, objects?). `CodeEditor.OnMarker` returns `bool` already.
9. **New attributes and `Auto`.** Review of the 36 newly exposed members ([3.6](#36-the-184-deviations-of-the-ratchet)) in one pass (I propose `[NoMarkup]` for `Hover`, `Pressed`, `Focused`, `PropertyGrid.EditorFor`), and whether `Auto` (the default value of `HorizontalAlign`/`VerticalAlign`) appears in the choice lists (derived: yes; today: no).
10. **Design view.** Placeholders for classes of the code and inlining of markup classes (proposed), or also run the project's classes in the preview process (a bigger change: the project would have to compile for the design view)?
11. **Data context in custom elements.** Each generated class with bindings has its own `DataContext` (inherited from a generated ancestor when it has one) and nothing flows from the parent element (proposed), or should a data context flow down the tree (a feature of its own)?
12. **Messages.** Codes `E8xxx` (to be added to `docs/tools/errors.md`) and `file(line,column)` positions instead of the joined `line n:` message - agreed?
13. **C# mirror.** Delete `src/fire.UI.Markup` (obsolete) when Phase 8 is done, or leave it untouched? (Phase 8 found it is used by `fire.Editor`, `fire.Project`, `fire.Tooling`, `fire.Testing`: see stand 8b.)

## 7a. Decisions taken

The owner's answers to section 7 (they override the proposals above where they differ):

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
13. **C# mirror** `src/fire.UI.Markup`: delete it after Phase 8.

All decisions of section 7 are taken.

**Broken bindings (decision of 13.12.2026, built the same day: [Stand phase 6d](#stand-phase-6d-broken-bindings-and-the-visibility-of-binder-warnings-13122026)).** The binding mode (`Binding="lax|strict"`, Phase 6b) also steers what a binding that cannot be resolved does:

* An `undefined` **on the way** of a path (no data context yet, nothing selected, a `Player` set to `undefined`, an `ElementName` or `RelativeSource` element that is not there *yet*) stays allowed **in both modes**: it is a normal state, the value is `undefined` and the property gets its default (as documented in `docs/ui/markup.md`, "A broken path"). No diagnostic.
* A path step that names a **member the object does not have** (a typo, `{Binding Nmae}`) is a **bug**: in **`lax`** it stays silent as today (the binding is broken like an `undefined` path); in **`strict`** it is an **error** - at compile time where the type of the source is known (the data context of a typed view, `Self`, `Ancestor:<Type>`, `ElementName`; only when the class is completely known, no false alarms for dynamic members), and a runtime `MissingMemberException` where it is only known at run time.
* Unknown names (`ElementName`, a converter, a style) and wrong syntax are errors in both modes already (`E8053`, `E8051`).
* The same split - "a state that can happen" is allowed, "a thing that can never be right" is an error in `strict` - is the rule for further binder checks (unknown attributes, enum texts).

The inventory of today's behaviour is in `docs/ui/markup.md` ("Broken bindings: what happens"; Phase 6c).

Decision (12.12.2026): the parse problems (now `8001`-`8012`, without `E`) get their `E8xxx` names and entries in `docs/tools/errors.md` only in Phase 4, together with Bind.

## 8. Worked example: `<Stack Class="Toolbar">`

Files in one project (namespace `App`): `Toolbar.fxml`, `Toolbar.fire` (code-behind), `Browser.fxml`, `Browser.fire`.

**`Toolbar.fxml`** - the control, written as markup. The root is a `Stack`, so the control *is* a stack; no `Window`/`View` is involved.

```xml
<Stack Class="Toolbar" namespace="App" Orientation="Horizontal" Spacing="4" Padding="4">
  <Button Name="backButton" Text="Back" OnClick="Back"/>
  <Button Name="forwardButton" Text="Forward" OnClick="Forward"/>
  <Separator/>
  <Stack Name="extra" Orientation="Horizontal" Spacing="4"/>
</Stack>
```

**What `forge ui Toolbar.fxml` generates** (sketch; the exact text is fixed in Phase 5):

```fire
// Generated from Toolbar.fxml - do not edit, change the markup.
#import "ui"
namespace App {
    class ToolbarBase : UI.Stack {                       // the root type is the base class
        public UI.Button backButton                      // Name="..." gives public fields, as today
        public UI.Button forwardButton
        public UI.Stack extra

        construct() : base(0, 0, 100, 100) {             // [MarkupCreate 0, 0, 100, 100] of Stack
            this.Horizontal = true                       // Orientation="Horizontal" (legacy row) ...
            this.Spacing = 4
            this.Padding = 4
            var e0 = new UI.Button("", 0, 0)
            e0.Text = "Back"
            e0.OnClick = func () on this => { this.Back(this.backButton) }
            this.Add(e0)                                 // [Content] Panel.Add(Element), found through the base chain
            this.backButton = e0
            // ... forwardButton, the separator, `extra`
        }
        public undefined Back(any sender) { }            // empty, overridden by the code-behind (as in a Window)
        public undefined Forward(any sender) { }
    }
    [Markup]
    class Toolbar : ToolbarBase { }                      // only when the project declares no class App.Toolbar
}
```

**`Toolbar.fire`** - the code-behind, here with an event, a property and a **content slot of its own**:

```fire
namespace App {
    [Markup]                                              // own public members below become attributes of <local:Toolbar>
    class Toolbar : ToolbarBase {
        public lambda<string> OnNavigate                  // event: OnNavigate="..." (argument types from the lambda type)

        public bool CanGoBack {                           // attribute: CanGoBack="false" (a property with a body: the index sees it)
            get { return this.backButton.Enabled }
            set { this.backButton.Enabled = value }
        }

        [Content]                                         // the content slot of <local:Toolbar>: children go to `extra`,
        public undefined AddExtra(UI.Element item) {      // not to the inherited Panel.Add (the nearest [Content] wins)
            this.extra.Add(item)
        }

        public override undefined Back(any sender) {
            var callback = Handler.Live(this.OnNavigate)
            if (callback != undefined) { callback("back") }
        }
    }
}
```

**`Browser.fxml`** - using it. `local:` is the namespace of the markup (`App`); the unprefixed tags are the `ui` family.

```xml
<Window Class="Browser" namespace="App" Title="Browser" Width="480" Height="320">
  <DockPanel>
    <local:Toolbar Name="bar" DockPanel.Dock="Top" CanGoBack="false" Spacing="8" OnNavigate="Navigate">
      <Button Text="Reload" OnClick="Reload"/>            <!-- goes to Toolbar.AddExtra, because of [Content] -->
    </local:Toolbar>
    <TextArea Name="page" ReadOnly="true"/>
  </DockPanel>
</Window>
```

**What the three steps do with it.**

1. *Parse* reads both `.fxml` files without any schema: tree, spans, no problems. From `Toolbar.fxml` only the **root** is taken for the index: class `ToolbarBase`, base `UI.Stack` (the root tag), namespace `App`, and (no class `App.Toolbar` is declared in code in a variant without `Toolbar.fire`) a concrete class `Toolbar`.
2. *DeclIndex* scans `Toolbar.fire` (token scan, no type check): class `App.Toolbar : ToolbarBase`, `[Markup]`, the lambda `OnNavigate`, the property `CanGoBack` (public, PascalCase, `bool`), the method `AddExtra` with `[Content]` and one parameter `UI.Element`. It already has `ToolbarBase` from step 1 and `UI.Stack` ... `UI.Element` from the `ui` sources.
3. *Bind* of `Browser.fxml`:
   * `local:Toolbar` -> `App.Toolbar` (found, `[Markup]`, creatable without arguments, no required constructor parameters);
   * `DockPanel.Dock` -> the attached member `Element.Dock` (`[Markup "DockPanel.Dock"]`), kind enum `UI.Dock`, `Top` checked against the members;
   * `CanGoBack` -> own member, kind Bool, `"false"` checked; `Spacing` -> `Stack.Spacing` through the base chain (`App.Toolbar` -> `ToolbarBase` -> `UI.Stack`), kind Int;
   * `OnNavigate` -> the lambda member, handler `Navigate(any sender, string a1)` is declared in `BrowserBase`;
   * the child `Button` -> the nearest `[Content]` of `App.Toolbar` is `AddExtra(UI.Element)`, a `UI.Button` is a `UI.Element`: `e1.AddExtra(e2)`;
   * `Name="bar"` -> field `public App.Toolbar bar`.
   A typo (`<local:Toolbr>`) reports `E8xxx: Unknown element 'local:Toolbr' - did you mean 'local:Toolbar'? (Browser.fxml line 3, column 6)`; `CanGoBak` reports the known attributes of `App.Toolbar` and says that a public member that is not exposed (no `[Markup]` on the class) would be listed if it were.
4. *Emit* writes `BrowserBase` with `var e1 = new App.Toolbar()`, `e1.Dock = UI.Dock.Top`, `e1.CanGoBack = false`, `e1.Spacing = 8`, `e1.OnNavigate = func (string a1) on this => { this.Navigate(this.bar, a1) }`, `e1.AddExtra(e2)`, `e0.Add(e1)`, `this.bar = e1` - plain fire, no reflection. The compiler type-checks it like any code.

**The designer and completion.** In spark, `<local:` offers `Toolbar` (and every `[Markup]` class of the project and its libraries, under the prefixes bound on the root); inside the tag the property grid lists `CanGoBack`, `OnNavigate`, the inherited `Spacing`, `Padding`, `Left`, ... with the right editors (a check box for `bool`, a choice list for `UI.Dock`); a click in the design view lands on the element in the text. The design view shows the toolbar by *inlining* `Toolbar.fxml` (the Stack and its buttons), since `Toolbar` is generated from markup.

## Phase 9: code at design time and at run time

Decisions of the owner (13/14.12.2026); the design of the sandbox with the inventory of the natives is [docs/spec/SANDBOX.md](spec/SANDBOX.md). Decision 10 of section 7a ("placeholders for the classes
of the code, running them later") is the starting point; "later" is now.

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
4. **Sample data (last).** With a declared `DataType` ([6e](#stand-phase-6e-a-declared-data-type-13122026)) the designer takes its data context from a `[DesignData]` static method
   of that type; without `DataType` nothing changes.

**The consumer.** The design view of an `.fxml` runs real project classes inside the sandbox wherever it can. Placeholders stay for classes that fail to compile into the script,
are `[RuntimeOnly]`, or throw `SandboxException` (or any other exception) while they are made. Inlining the markup class `Title.fxml` into the page that uses it falls out of running
the class if its generated code runs; if it does not, it is reported.

**Work order** (each step a small commit with tests and docs): 0 inventory and design (this section, SANDBOX.md); 1 attributes, `UI.Design.Active`, reflection, errors;
2 the sandbox mechanism in the VM (and the runtime), `SandboxException`, the policy from the host, tests, the measured cost; 3 the designer runs the classes of the project;
4 `[DesignData]`.

### Stand phase 9 (14.12.2026)

Built: steps 0 to 3 of the work order - the attributes with `UI.Design.Active` (E3168-E3176), the sandbox in the VM ([SANDBOX.md, Stand](spec/SANDBOX.md#stand)), and the consumer:
`markupModel` with `"real": true` makes a script that `#include`s the files of the project (and of its libraries) that hold only declarations (no statement outside of a class;
`.fxml` files too, so the markup classes `Title.fxml` run as real classes), sets `UI.Design.Active`, creates the project's classes and reports a class that throws as
`@fail <class>|<message>` with exit code 3; asked again with `"skip": {class: reason}` the class is a placeholder with the reason in a second label, as is a `[RuntimeOnly]` class.
The answer carries `previewSandbox` (`design` plus the `[DesignAllow]` categories of the classes of the document: the circuit classes bring `device` and `audio`).
spark's design view (`HostView.Sandbox` = `FIRE_SANDBOX`) runs the script under it, asks again for each class that failed (at most 8 times per edit) and falls back to the plain
placeholder script (`"real": false`) when the script with the project's files does not compile. **Time limit (14.12.2026):** a class that never returns is stopped - the script prints `@start`
and `@cur <class>`, spark ends the process it started after `markup.designSeconds` (default 5, counted from `@start`; 60 s for the start itself) and the class named last is a placeholder with
the reason "did not end" (translated); the process that `forge run` starts ends with forge on Linux. **Skip list (14.12.2026):** it (and the fallback) start anew when the files of the project
change - a document saved, a file of an open document's folder changed, a new plan of the explorer (a file added, removed, renamed), a package installed (`IEditorHost.ProjectChanges`,
spark.api 1.6). Limits: which class failed or hung is the one made last (`FxPreview.Current`: the error of a property setter after a child was made names the child); a change of a
file nobody has open in a folder without an open document is not seen; on Windows and macOS the VM of a class that never returns is not killed with forge. Deliberately open: a path
policy for `file-read` (decided: leave it) and the check in native builds (later). Not built: step 4, `[DesignData]`. Details: [SANDBOX.md](spec/SANDBOX.md#stand).

### Stand: the designer with the mouse (14.12.2026)

Built beside the phases: the design view of spark edits the markup with the mouse ([spark.md](tools/spark.md#the-markup-designer)). serve answers
`markupElements` (the elements of the schema with their layout - `stack`, `dock`, `grid`, `wrap`, `flow`, `canvas`, `single`, `parts` or none - taken from the
base chain of the class; the project's `local:` classes first), the **Toolbox** of `spark.markup` lists them (Pointer first), and a click, a drag from the
Toolbox or a drag of an element of the picture puts the element into the text. The rules are fire code in `tools/spark/ext/markup`: `layout.fire` (the hit test
with the edge band of 2 px, a `Placement` per layout: stack, dock, grid, absolute with `Left`/`Top`), `edits.fire` (the changes of the text: put in, taken out,
moved as one change, attributes, free names). Clipboard, Delete and a context menu work on the selected element. Tests: `F4DesignerTests`, `ide/serve-markup-model`.

The absolute container (`Element.Anchor`, `ZIndex`, `Panel.SetBounds`) is connected (14.12.2026): a drop into a `Canvas`/`Panel`/the window puts the element's
corner where the pointer holds it, `Left`/`Top` on a grid (`markup.grid`, 8 px; Alt: off it); a move inside the same container changes only `Left`/`Top`
(`Anchor`, `ZIndex` stay; `Anchor` goes into another kind of container, `ZIndex` into any other container); the selected element has 8 resize handles
(`Width`/`Height`, `Left`/`Top`); the hit test of the picture follows `ZIndex` (`Layout.Above`); *Arrange* writes `ZIndex` in every `UI.Panel` (serve:
`markupElements` `panel`), the order of the markup elsewhere. `[Default v]` on a property or field is now read too: `markupAttributes` passes it as `default`
and the Properties panel shows it for an attribute that is not given (`Anchor`: *Top, Left*). Tests: `F4DesignerTests` (9).

Done (14.12.2026): the absolute containers of the design view show the grid as **dots** (`markup.grid`, only where no child lies, thinned out where dense;
the tool *Grid* / `markup.dots`); **guide lines** (snaplines: edges and middles of the siblings and of the container, `layout.fire` `Snaplines`; within 5 px
they win over the grid; `markup.guides`, Alt: off) while moving and resizing; a **selection of several** (Ctrl/Shift+click, a rubber band on the empty part
of a container): moved together (`Left`/`Top` by the same distance; into another container in their order), Copy/Cut/Delete/Paste and Arrange of all,
the Properties panel with the attributes they share (*(mixed)*), *Align*, *Make Same Size* and *Distribute* (`Arrangement`) - each one change of the text.
Tests: `F4DesignerTests` (15).
Open: a drop between the elements of a list's `Items`; margin guides (a gap to a sibling) and the baseline of text; moving several elements with the arrow keys.

## Appendix A - assumptions to check in Phase 0

| # | assumption | how to check | if wrong |
|---|---|---|---|
| A1 | the compiler or VM needs a base class before its derived class in program order (the reason for "markup first") | a 5-line test with a derived class before its base, VM and native | if no: no ordering work; if yes: the workspace orders files by the base edges of the DeclIndex |
| A2 | attributes cannot sit on enum members (`docs/language/08-classes.md` lists class, method, field, property) | try `[X] Member` in an enum | if they can: `[NoMarkup]` hides `Auto`; the legacy overlay row for `Auto` goes. **Checked (phase 2): they cannot** (parse error), nor before `construct` |
| A3 | (checked) `FcAttributeDecl` keeps `args` and `argTexts`; attributes are kept for classes, fields, properties, methods (`ast.h`, `compiler.c` `AttributeMetas`) | - | - Phase 2: free names, several per declaration and constant arguments (`[Names "a", false, 1]`) compile as they are |
| A4 | the token scan of the `ui` family is fast enough to run per request, cold in the low tens of milliseconds | time `declarations`/`SvIndex` over the packages | disk cache of the index keyed by file hash |
| A5 | an override may use other parameter names than the generated handler (types and count must match) | compile a handler override with other names | keep today's names through the overlay forever, derive only the types |
| A7 | the design-view process may run library classes of imported packages | try a preview with `ui.code` classes (already so today: `CodeEditor`) | placeholders for those too |
| A8 | `E8xxx` is free | `docs/tools/errors.md` has E1-E7 | pick another range |
| A9 | `#if` regions can be skipped by the scan (the preprocessed stream in the build, `inactive` ranges in serve) | compare on `packages/ui` with and without defines | scan both branches, mark members `conditional`. **Done in phase 2** with the preprocessor's own evaluator (`-D` adds symbols; `tests/ide/declindex`); the file keeps `conditional` and the inactive line runs |
| A14 | attributes are **not** inherited (as `[Keep]`) | declare `[Markup]` on a base class, look at the derived one in reflection | then derived classes of a `[Markup]` class are tags automatically (simplifies [3.2](#32-what-is-exposed-and-the-annotations)) |
| A15 | elements derived from other elements need no default constructor with zero parameters in the base chain beyond what the contract says | covered by the compiler on the generated code | Bind hint |
| A16 | a class is a tag only with its own `[Markup]` (no inheritance of tag-ness), `[Markup "-"]` marks a base-only class | **decided in Phase 3** | `Element`, `ItemsControl`, `Shape`, `CollectionView` use `"-"`; `forge-c markup-schema` shows them as `target` |
| A17 | `[Content]` has the variants `[Content]`, `[Content N]`, `[Content "Type"]`, `[Content "Type", N]`; the nearest slot with a parameter type hides the farther ones | **decided in Phase 3** | `DockManager.SetContent` needs `[Content "UI.Docking.DocumentArea", 1]` |
| A18 | "Auto stays default and in the overlay" is read as: the derived `HAlign`/`VAlign` choice lists contain `Auto` (the table omitted it, the enum has it) | **interpretation, to check** | the lists in `expected-diff.txt` change back with one `[NoMarkup]`-like filter | **Confirmed by the user (12.12.2026).**
| A19 | a part is an element whose parent slot takes a non-`UI.Element` type (distance in the base chain decides) | **decided in Phase 3** | `Document` becomes a part of `TabControl` as well as of `Documents` |
| A20 | `ToolStrip`, `StatusBar` and their items become ordinary element containers/elements (no part relation) | **to check**: the designer may want the part lists back | `[Content "ToolStripItem"]`-style slot | **Confirmed by the user (12.12.2026), including `Document` as an additional part of `TabControl`.**
| A21 | `[MarkupCreate]` is needed only where the default arguments of the constructor are wrong; other `create` differences are cosmetic | checked on 30 `.fxml` files: output identical | add `[MarkupCreate]` per class |
| A22 | the derived schema is built once per process, from files on disk (`FIRE_MARKUP_SOURCES`), not from the editor's unsaved text | **limit** of Phase 3 | phase 4 feeds the workspace's texts to the index |

### Findings of Phase 0 (12.12.2026)

Experiments with the forge-c and VM of the repository at the time (sources in the scratch folder of the session, nothing of them is checked in except the
tests of Phase 1). Corpus note: this checkout has **27** `.fxml` files, not 26 (the two templates `FXML Window` and `FXML View` hold `$class$` and
`$namespaceAttr$`, which are not XML before they are filled in).

| # | result | consequence |
|---|---|---|
| A1 | **A derived class may come before its base**: `class Derived : Base1 { ... }` above `class Base1 { ... }`, one file, runs in the VM and as a native program (`3`). | No ordering work for the workspace: the "markup first" rule of `pjMarkupFirst` can stay as it is and a generated class may derive from a class of the code. Not tried: base and derived in two files of a project in the two orders (the compiler collects all classes before it checks bodies, so the same). |
| A2 | **Wrong: attributes cannot sit on enum members.** `enum Kind { Fill = 0, [NoMarkup] Auto = 2 }` is `E3134: Expected an enum member name`. | A member cannot be hidden by an annotation. Not a problem any more: decision 9 keeps `Auto` in the choice list, so the legacy overlay row for `Auto` simply goes away in Phase 3. An attribute on the enum itself (`[Markup] enum E`) was not tried. |
| A4 | **Cold and warm cost of the token scan: about 30 to 50 ms for the whole `ui` family, not a few ms.** `fcTokenize` (the lexer `declarations`/`SvIndex` run on) over `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown`: 47 files, **29 166 lines** (the plan said about 26 000), 1.37 million UTF-16 units, **242 420 tokens**; a loop over the tokens counting `class` added to stand for the declaration walk. Eight runs in one process, `-O2`, on a machine that three other agents were using: 49.96 ms (first), then 40, 34, 33, 31, 33, 29, 28 ms - about **1 microsecond per line**, and the walk that builds members, attributes and parameter lists comes on top. | A full re-scan per request is too slow for `markupModel`/`markupCompletion` (target below 5 ms warm). **The per-file cache by content hash is a must, not a fallback**: a changed file costs its own lines only (a file of 600 lines about 0.6 ms), everything else comes from the cache. The cold start of a project with the whole `ui` family is a tenth of a second, once per server process; the disk cache of the index stays the option if that hurts. |
| A5 | **An override may name its parameters differently**: `public undefined Handle(any sender, int x, int y)` overridden as `Handle(any sender, int px, int py)` runs in the VM and natively (`derived 5`). Types and count must match, as assumed. | The `[Parameters "url", "index"]` names of decision 8 are cosmetic for the generated handlers, as planned; the code-behind may use its own names. |
| A9 | **`#if` can be skipped, the pieces exist; the ui family does not use it.** `declarations` over a file with `#if X ... #else ... #endif` lists the classes of both branches and says `"conditional":true`; `inactive` returns the line runs the preprocessor leaves out (`[{"start":6,"end":6}]`, also with `defines`). **No source of `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` has an `#if`** (only `packages/ui/testing/window_class_tests.fire` and the C header of `ui.host`). | In serve: remove the members of the `inactive` runs after the scan. In the build the same on the lines the preprocessor drops, or scan the preprocessed token stream (not tried here, Phase 2). No risk for the framework packages; a user's library with `#if` around a `[Markup]` class is the case to test then. |
| A14 | **Attributes are not inherited**: `[Markup] class B`, `class D : B` - `Type.Of("B").Attributes.Count` is 1, `Type.Of("D").Attributes.Count` is 0 (`D.Base` is `B`, which has the attribute). | As assumed for the runtime. The rule of 3.1 "a class with a `[Markup]` class in its chain is an element" is therefore a rule of the **DeclIndex** (it follows the base chain and looks for the attribute), not something reflection gives. A user class that derives from a `[Markup]` class needs its own `[Markup]` only if the index does not apply that rule - the plan applies it. |

**A hand-made `Toolbar`** (the shape of [8](#8-worked-example-stack-classtoolbar), written as the generator would): `class ToolbarBase : UI.Stack` with
`construct() : base(0, 0, 100, 100)`, `this.Horizontal = true`, `this.Spacing = 4`, `this.Add(e1)` for the children (found through the base chain), the handler
`e1.OnClick = func () on this => { this.Back(this.backButton) }` and empty virtual handlers; `[Markup] class Toolbar : ToolbarBase` with `public lambda<string> OnNavigate`,
a property with a body (`CanGoBack`), `[Content] public undefined AddExtra(UI.Element item)` and `public override undefined Back(any sender)`. It compiles and runs in the
VM (headless): `bar is of UI.Stack` is true, the toolbar has 3 children (two buttons and `extra`), `bar.AddExtra(reload)` puts the third button into `extra`, the
property sets `backButton.Enabled`, the override is called through the generated handler. Notes: (1) the compiler takes the unknown attributes `[Markup]` and
`[Content]` as they are (it keeps them, nothing evaluates them) - no language change is needed; (2) today's generator writes the handler call without `this.`
(`Back(this.backButton)`), both spellings work; (3) the root's boilerplate (`framebuffer`, `Window`, `UIRoot`, `Run`, `Show`, `Open`) is simply absent for a non-window
root, as 2.4 says; (4) the native build of the same program was started and stopped again (it compiles the whole `ui` package, minutes on the shared machine) - the
VM run is the evidence, native is expected to behave the same as in A1/A5; (5) `UI.Stack` needs the creation arguments `0, 0, 100, 100` in the base call, which is the
`[MarkupCreate]` case of 3.2 - the constructor default (-1) would give a 0-sized control.

## Appendix B - the 184 entries by cause

(`tests/ide/markup-schema-consistency/expected.txt` at the commit of this plan: 62 `extra`, 97 `missing`, 25 `noelement`.)

* `extra` 62 = language constructs 15 + properties with bodies 15 + lowercase fields 20 + renames and setters 12 (`Orientation` x3, `Side` x2, `DataGridColumn.Type`, `ToolWindow.OnClose`, `Grid.Rows/Columns`, `ListBox/ListView.View`, `Path.Data`).
* `missing` 97 = `Element.*` 35 (21 common properties missing on parts, 5 attached names, 9 never listed) + inherited from base classes 30 + never listed 27 + `DockSide` x3 + `DataGridColumn.Kind` + `TabItem.Content`.
* `noelement` 25 = 24 internals, popups, abstract bases, strip items + `DocumentArea` (tag `Documents`).
* The pairs `Side`/`DockSide`, `Type`/`Kind` are the same member seen from both sides and count twice, which is why 16 entries of the table in [3.6](#36-the-184-deviations-of-the-ratchet) are 13 members.

## Appendix C - Phase 1 (Parse): what was built

`native/forge/markupparse.c` (about 750 lines, included after `xml.c`): `fmpParse(ctx, text, length)` returns an `FmpDoc`: the tree (`FmpNode`: element, text, comment, CDATA,
processing instruction, declaration; spans in UTF-16 units, `line`/`col` by the rules of the XML reader, `Prefix:Local` split at the first `:`, `Owner.Member` is a plain
name), the flat list of the elements in document order, the problems (`FmpProblem`: code, span, line, column, message; codes 8001 to 8012, no `E` in front yet - `docs/tools/errors.md`
is not extended before Bind exists) and **where the text ended** (`state`: text, tag name, end tag, between attributes, attribute name, after the name, after `=`, in a
value, inside a comment; the word typed so far; the start tag that is not finished; the elements still open). It never fails and never allocates outside its context. A depth
cap of 2000 open elements (a problem, the rest is added flat) keeps recursion in the readers bounded; 100 000 nested `<a>` or 100 000 `<` take 0.1 s.

Who reads it now: **`fmParse`** (`fmpToXml` makes the `FcXNode` tree `markupparser.c` read before; the first problem of a text is the error, as the first XML error was; `xml.c` is
used only by the Falstad import any more), **`smTElements`** (a projection of the tree; the JSON of `markupModel` is the same), **`smReadInfo`** (keys of the resources, names, handlers,
prefixes and the markup's own namespace are read from the attributes of the tree instead of patterns over the text) and **`smSuggest`** (parses the text up to the caret and reads the
state the parser stopped in instead of its own state machine; the old one is gone). The three scanners of `serve_markup.c` are down to one parser.

`forge-c markup --parse <list-file> [--tree]` prints per file the element and problem counts, the problems and the tree, and checks the rules of every tree (spans inside the text and
inside their parent, in order, no overlap, links, counts): a violation is the line `INVARIANT ...` and exit code 1.

**Tests.** `tests/ide/markup-parse`: the 27 `.fxml` files of the repository (templates with their `$...$` filled in) parse **without a problem**; `mutate.awk` makes **5 748 mutants** of
them (the text cut before every `<`, after every `>`, after the `<` and inside the name, a stray `<` in front of a tag and one as text, a quote, a `>`, an `=`, an end tag less, a value
without its opening quote; big files every k-th tag): all give a tree and (5 722) problems, **no crash, no violated rule**; six hand-made files with exact expectations
(value without quotes, start tag cut by the next tag, `<` in text, CDATA, `Prefix:Local` and `Owner.Member` names, unclosed value, empty text, two roots). 300 random
byte soups, 100 000 nested tags and 100 000 `<` were run once as well (0.26 s, no problem with the rules). `tests/ide/serve-markup-model`, `markup-ctrlclick`,
`markup-schema-consistency`: unchanged and green; the whole group `ide` (39 cases) is green; `tests/cases/native` with `markup` in the name (7 cases, VM) too. With a `dist` built from the current packages and the new forge-c (`package-dist.sh`): `forge test` of `packages/ui` (109 tests, among them `MarkupTests`, `TreeMarkupTests`, the window tests) and `packages/ui.docking` (29, `WorkbenchSample.fxml`) all pass. Not run: `ui.code`, `tools/spark/app` (F4 tests; another agent works there), the native engine of these tests.

**Measured against the old code** (old and new forge-c side by side, same inputs):

* generation (`markup --list`: the script or the error text of `forge ui`) of the 27 originals and the **5 748 mutants: byte-equal** in all 5 775 files. The messages of the strict reader
  are kept where the same mistake is found (unclosed elements, unclosed literal, wrong end tag, `<` in a name or value, unexpected token, duplicate attribute, two roots, `--` in a comment, ...);
* `markupModel` over the same 5 775 files: **equal except 159 mutants**, all of them in `insertAt` only - an attribute value without quotes (`Text=ok`) is now one value of its attribute
  (a problem is reported) and `insertAt` is behind it, the old scanner took the word as an attribute of its own or skipped digits, so its `insertAt` stayed behind the attribute name;
* `markupCompletion` at **63 220 caret positions** (all positions of the 27 originals, a third of the big ones, and 40 mutants): **0 differences in the originals**, 419 in the mutants -
  every one a text with a stray `<` or a start tag that the next `<` interrupts, where the old state machine kept reading inside the broken tag and the parser starts the next one.

**Differences that are intended** (all in text that is not well formed): the cases above; a DOCTYPE with an internal subset ends at its own `>`, not at the first one; an unquoted value is a value;
messages of rare XML details are not reproduced (a numeric reference that is not closed, `]]>` in text, an XML declaration after the first node - they are accepted or have a generic text);
keys, names, handlers and prefixes inside comments, text or other attribute values are no longer found by `smReadInfo` (the patterns found them anywhere in the text). For text that is well
formed nothing changes.

**Questions left open.** (1) Should the parse problems get the `E8xxx` prefix and a place in `docs/tools/errors.md` now (they are internal, only `markup --parse` shows them), or with Bind (Phase 4)?
(2) `insertAt` after an unquoted value (the new behaviour) or as before (after the attribute name)? Nobody can tell the difference in text that is well formed. (3) The roadmap counts 26 `.fxml` files, there are
27 (the repository grew): the number in 1.2 and 5 should be corrected when the next phase touches those sections.

