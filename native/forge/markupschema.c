/* native/forge/markupschema.c - port of src/fire.UI.Markup/MarkupSchema.cs (commit 7a594769): PropertyKind, PropertyDef, ChildMode, EventDef,
 * ElementDef and MarkupSchema (the elements of the library `ui`, the converters, the UIRoot.* properties, the reserved names, the patterns).
 * The definitions are constant tables; the elements with their properties (the common ones first) are made once per context (FcCtx.markupSchema). */

typedef enum FmPropKind {
    PK_Int, PK_Number, PK_Bool, PK_Text, PK_Color, PK_Orientation, PK_Pen, PK_Thickness, PK_Enum, PK_Image, PK_Geometry,
    PK_StyleRef, PK_TemplateRef, PK_DataTemplateRef, PK_ViewRef, PK_Collection, PK_Code,
    PK_Parse    /* a class with `static T Parse(string)` (or TryParse): the text of the attribute becomes `T.Parse("text")` (docs/ROADMAP_FXML.md phase 6) */
} FmPropKind;

/* PropertyDef (Field: NULL for the name itself; Choices: NULL-terminated) */
typedef struct FmPropDef {
    const char* name;
    FmPropKind kind;
    const char* field;
    const char* enumType;
    const char* const* choices;
    const char* method;
    const char* def;
    const char* const* aliases;   /* derived (markupderive.c): pairs old name, member - the enum's members with the value of an earlier member; NULL: the table of fmEnumAliases */
    const char* typeName;         /* derived: the qualified type of the member when it is a class (what an object given as a property element must be; PK_Parse: the type that is parsed) */
    const char* itemType;         /* derived: a `List<T>` member: T (the elements of a property element are added to it) */
    const char* parse;            /* derived, PK_Parse: the static method that makes the value from the text: "Parse" (throws) or "TryParse" (undefined for a text that is no value); both: "Parse" (the name shown) */
    bool hasParse, hasTryParse;   /* derived, PK_Parse: which of the two the class has (the binding mode of the markup decides, fireuigenerator.c fmConvert) */
    bool context;                 /* derived: the data context of the element (set by SetDataContext; a binding to it follows the context of the parent) */
} FmPropDef;
static const char* fmFieldName(const FmPropDef* p) { return p->field ? p->field : p->name; }

typedef enum FmChildMode { CM_None, CM_Elements, CM_Single, CM_Parts } FmChildMode;

/* EventDef (Args and ArgTypes NULL-terminated; ArgTypes NULL: `any` for all). `ret`: the fire type the handler gives back (NULL: nothing - `undefined`),
 * `retDefault` what the generated handler returns; `field`: the field of the lambda (NULL: the name) */
typedef struct FmEventDef { const char* name; const char* const* args; const char* const* argTypes; const char* ret; const char* retDefault; const char* field; } FmEventDef;
static const char* fmEventField(const FmEventDef* e) { return e->field ? e->field : e->name; }
static const char* fmArgType(const FmEventDef* e, int index) {
    int n = 0;
    if (!e->argTypes) return "any";
    while (e->argTypes[n]) n++;
    return index < n ? e->argTypes[index] : "any";
}
static int fmArgCount(const FmEventDef* e) { int n = 0; while (e->args && e->args[n]) n++; return n; }

/* ElementDef */
typedef struct FmElementDef {
    const char* tag;
    const char* cls;
    FmChildMode children;
    const char* create;
    FcList* properties;        /* const FmPropDef* */
    FcList* events;            /* const FmEventDef* */
    const char* addCall;
    const char* styleKey;
    const char* const* partTags;
    const char* const* partOf;
    const char* const* addCalls;   /* pairs container tag, call; NULL-terminated */
    int maxChildren;               /* at most this many elements inside (0: no limit; SplitPanel: 2) */
    const char* package;           /* derived (markupderive.c): the package the class comes from (NULL: ui, or the table: fmElementImport) */
    bool custom;                   /* derived: a class of the project or of a library of it (markupbind.c: found by prefix only, its tag is the qualified class name) */
    const FmPropDef* textProp;     /* derived: where the text between the tags goes when there is no `Text` (the [Content] member of type string) */
} FmElementDef;

static int fmCount(const char* const* l) { int n = 0; while (l && l[n]) n++; return n; }
static bool fmIsPart(const FmElementDef* d) { return fmCount(d->partOf) > 0; }
static const char* fmStyleTarget(const FmElementDef* d) { return d->styleKey ? d->styleKey : d->tag; }
static const FmPropDef* fmProperty(const FmElementDef* d, const char* name) {
    int i;
    for (i = 0; i < d->properties->count; i++) if (fmIEq(((const FmPropDef*)d->properties->items[i])->name, name)) return (const FmPropDef*)d->properties->items[i];
    return NULL;
}
static const FmEventDef* fmEvent(const FmElementDef* d, const char* name) {
    int i;
    for (i = 0; i < d->events->count; i++) if (fmIEq(((const FmEventDef*)d->events->items[i])->name, name)) return (const FmEventDef*)d->events->items[i];
    return NULL;
}
static const char* fmAddCallIn(const FmElementDef* d, const char* parentTag) {
    int i;
    if (d->addCalls) for (i = 0; d->addCalls[i]; i += 2) if (strcmp(d->addCalls[i], parentTag) == 0) return d->addCalls[i + 1];
    return d->addCall;
}

/* ---- MarkupSchema ---- */

static const char* const fmChoicesHAlign[] = { "Fill", "Start", "Center", "End", NULL };
static const char* const fmChoicesVAlign[] = { "Fill", "Start", "Center", "End", NULL };
/* the names of earlier versions (pairs: old, new): still read, no longer offered (fmEnumChoice) */
static const char* const fmEnumAliases[] = { "UI.HAlign", "Stretch", "Fill", "UI.HAlign", "Left", "Start", "UI.HAlign", "Right", "End",
    "UI.VAlign", "Stretch", "Fill", "UI.VAlign", "Top", "Start", "UI.VAlign", "Bottom", "End", NULL };
/* The member of the enum named by the text of the markup (OrdinalIgnoreCase): one of the choices or an alias of one; NULL if there is none. */
static const char* fmEnumChoice(const FmPropDef* property, const char* text) {
    int i;
    for (i = 0; property->choices && property->choices[i]; i++) if (fmIEq(property->choices[i], text)) return property->choices[i];
    if (property->aliases) {
        for (i = 0; property->aliases[i]; i += 2) if (fmIEq(property->aliases[i], text)) return property->aliases[i + 1];
        return NULL;
    }
    for (i = 0; property->enumType && fmEnumAliases[i]; i += 3)
        if (strcmp(fmEnumAliases[i], property->enumType) == 0 && fmIEq(fmEnumAliases[i + 1], text)) return fmEnumAliases[i + 2];
    return NULL;
}
static const char* const fmChoicesDock[] = { "Left", "Top", "Right", "Bottom", NULL };
static const char* const fmChoicesScroll[] = { "Disabled", "Auto", "Visible", NULL };
static const char* const fmChoicesStretch[] = { "None", "Fill", "Uniform", "UniformToFill", NULL };
static const char* const fmChoicesBackdrop[] = { "None", "Mica", "Acrylic", "Blur", "Transparent", NULL };
static const char* const fmChoicesStartupPosition[] = { "Default", "ParentCenter", "ScreenCenter", "Minimized", "Maximized", NULL };
static const char* const fmChoicesSelectionMode[] = { "Single", "Multiple", NULL };
static const char* const fmChoicesColumnKind[] = { "Auto", "Text", "Number", "Integer", "Bool", NULL };

#define FM_P(n, k) { n, k, NULL, NULL, NULL, NULL, NULL, NULL }
#define FM_PF(n, k, f) { n, k, f, NULL, NULL, NULL, NULL, NULL }
#define FM_PE(n, t, ch) { n, PK_Enum, NULL, t, ch, NULL, NULL, NULL }
#define FM_PM(n, k, m) { n, k, NULL, NULL, NULL, m, NULL, NULL }
#define FM_PD(n, k, d) { n, k, NULL, NULL, NULL, NULL, d, NULL }

static const FmPropDef fmCommon[] = {
    FM_P("Left", PK_Int), FM_P("Top", PK_Int), FM_P("Width", PK_Int), FM_P("Height", PK_Int),
    FM_P("Visible", PK_Bool), FM_P("Enabled", PK_Bool), FM_P("HasFocus", PK_Bool),
    FM_P("Margin", PK_Thickness),
    FM_PE("HorizontalAlign", "UI.HAlign", fmChoicesHAlign),
    FM_PE("VerticalAlign", "UI.VAlign", fmChoicesVAlign),
    FM_P("MinWidth", PK_Int), FM_P("MinHeight", PK_Int), FM_P("MaxWidth", PK_Int), FM_P("MaxHeight", PK_Int),
    FM_P("Background", PK_Color), FM_P("Foreground", PK_Color), FM_P("Pen", PK_Pen),
    FM_P("Font", PK_Text), FM_P("FontSize", PK_Int), FM_P("ToolTip", PK_Text),
    FM_P("Style", PK_StyleRef), FM_P("Template", PK_TemplateRef),
    FM_PF("Grid.Row", PK_Int, "GridRow"), FM_PF("Grid.Column", PK_Int, "GridColumn"),
    FM_PF("Grid.RowSpan", PK_Int, "GridRowSpan"), FM_PF("Grid.ColumnSpan", PK_Int, "GridColumnSpan"),
    { "DockPanel.Dock", PK_Enum, "Dock", "UI.Dock", fmChoicesDock, NULL, NULL, NULL },
};

/* StateProperties */
static const FmPropDef fmStateProperties[] = { FM_P("Hover", PK_Bool), FM_P("Pressed", PK_Bool), FM_P("Focused", PK_Bool) };

static const FmPropDef fmStackProperties[] = {
    FM_PF("Orientation", PK_Orientation, "Horizontal"), FM_P("Horizontal", PK_Bool), FM_P("Spacing", PK_Int), FM_P("Padding", PK_Int),
};
static const FmPropDef fmPanelLook[] = { FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool) };
static const char* const fmItemParts[] = { "Item", NULL };
static const FmPropDef fmListSources[] = {
    FM_P("ItemsSource", PK_Collection), FM_P("ItemTemplate", PK_DataTemplateRef), FM_PM("View", PK_ViewRef, "SetView"),
};

static const FmPropDef fmCollectionViewProps[] = {
    FM_P("Source", PK_Collection), FM_PF("SortBy", PK_Text, "sortBy"), FM_P("Descending", PK_Bool), FM_P("Filter", PK_Code), FM_P("Comparer", PK_Code),
};

/* the own properties of the elements (each after the common ones) */
static const FmPropDef fmDockOwn[] = { FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool), FM_P("LastChildFill", PK_Bool) };
static const FmPropDef fmWrapOwn[] = { FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool), FM_P("Vertical", PK_Bool), FM_P("ItemWidth", PK_Int), FM_P("ItemHeight", PK_Int) };
static const FmPropDef fmFlowOwn[] = { FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool), FM_P("LineSpacing", PK_Int) };
static const FmPropDef fmRunOwn[] = { FM_P("Text", PK_Text), FM_P("Color", PK_Color) };
static const FmPropDef fmGridOwn[] = { FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool), FM_PM("Rows", PK_Text, "SetRows"), FM_PM("Columns", PK_Text, "SetColumns") };
static const FmPropDef fmBorderOwn[] = { FM_P("Padding", PK_Thickness), FM_P("Thickness", PK_Int), FM_P("CornerRadius", PK_Int) };
/* the title bar of a window that draws its own (UI.TitleBar, a DockPanel with the buttons of the window) */
static const FmPropDef fmTitleBarOwn[] = {
    FM_P("ShowBorder", PK_Bool), FM_P("Filled", PK_Bool), FM_P("LastChildFill", PK_Bool), FM_P("ShowButtons", PK_Bool), FM_P("ShowMinimize", PK_Bool),
    FM_P("ShowMaximize", PK_Bool), FM_P("ButtonWidth", PK_Int), FM_P("MakeFrameless", PK_Bool), FM_P("ResizeBorder", PK_Int),
    FM_P("CanMinimize", PK_Bool), FM_P("CanMaximize", PK_Bool), FM_P("CanClose", PK_Bool), FM_P("ButtonRule", PK_Text), FM_P("BarHeight", PK_Int),
    FM_P("KeepDesktopFrame", PK_Bool),
};
static const FmPropDef fmScrollOwn[] = { FM_PE("VerticalScrollMode", "UI.ScrollMode", fmChoicesScroll), FM_PE("HorizontalScrollMode", "UI.ScrollMode", fmChoicesScroll) };
static const FmPropDef fmLabelOwn[] = { FM_P("Text", PK_Text), FM_P("Color", PK_Color), FM_P("WordWrap", PK_Bool) };
static const FmPropDef fmButtonOwn[] = { FM_P("Text", PK_Text), FM_P("Icon", PK_Geometry), FM_P("Image", PK_Image), FM_P("IconSize", PK_Int), FM_P("WordWrap", PK_Bool) };
static const FmPropDef fmCheckOwn[] = { FM_P("Text", PK_Text), FM_P("IsChecked", PK_Bool) };
static const FmPropDef fmTextBoxOwn[] = { FM_P("Text", PK_Text), FM_P("MaxLength", PK_Int), FM_P("ReadOnly", PK_Bool), FM_P("UndoLimit", PK_Int), FM_P("Hint", PK_Text) };
static const FmPropDef fmTextAreaOwn[] = {
    FM_P("Text", PK_Text), FM_P("MaxLength", PK_Int), FM_P("ReadOnly", PK_Bool), FM_P("WordWrap", PK_Bool),
    FM_P("AcceptsReturn", PK_Bool), FM_P("AcceptsTab", PK_Bool), FM_P("TabSize", PK_Int), FM_P("UndoLimit", PK_Int),
};
static const FmPropDef fmSuggestOwn[] = { FM_P("Text", PK_Text), FM_P("MaxLength", PK_Int), FM_P("MaxSuggestions", PK_Int), FM_P("DisplayMember", PK_Text) };
static const FmPropDef fmListBoxOwn[] = {
    FM_P("DisplayMember", PK_Text), FM_P("SelectedIndex", PK_Int),
    FM_P("ItemsSource", PK_Collection), FM_P("ItemTemplate", PK_DataTemplateRef), FM_PM("View", PK_ViewRef, "SetView"),
};
static const FmPropDef fmComboOwn[] = { FM_P("DisplayMember", PK_Text), FM_P("SelectedIndex", PK_Int), FM_P("MaxDropDownItems", PK_Int), FM_P("ItemsSource", PK_Collection) };
static const FmPropDef fmTreeOwn[] = { FM_P("Indent", PK_Int), FM_PE("SelectionMode", "UI.SelectionMode", fmChoicesSelectionMode) };
static const FmPropDef fmRadioOwn[] = { FM_P("Header", PK_Text), FM_P("Horizontal", PK_Bool), FM_P("Spacing", PK_Int), FM_P("SelectedIndex", PK_Int) };
static const FmPropDef fmSliderOwn[] = {
    FM_P("Minimum", PK_Number), FM_P("Maximum", PK_Number), FM_P("Value", PK_Number), FM_P("Step", PK_Number),
    FM_P("LargeStep", PK_Number), FM_P("ShowValue", PK_Bool), FM_P("Decimals", PK_Int),
};
static const FmPropDef fmStepperOwn[] = { FM_P("DisplayMember", PK_Text), FM_P("SelectedIndex", PK_Int), FM_P("Wrap", PK_Bool), FM_P("ItemsSource", PK_Collection) };
static const FmPropDef fmImageOwn[] = { FM_P("Source", PK_Image), FM_PE("Stretch", "UI.Stretch", fmChoicesStretch) };
static const FmPropDef fmShapeOwn[] = { FM_P("Fill", PK_Color), FM_P("Stroke", PK_Pen) };
static const FmPropDef fmLineOwn[] = { FM_P("X1", PK_Int), FM_P("Y1", PK_Int), FM_P("X2", PK_Int), FM_P("Y2", PK_Int), FM_P("Stroke", PK_Pen) };
static const FmPropDef fmPathOwn[] = { FM_PM("Data", PK_Text, "SetData"), FM_P("Fill", PK_Color), FM_P("Stroke", PK_Pen) };
static const FmPropDef fmCanvasOwn[] = { FM_P("Continuous", PK_Bool) };
static const FmPropDef fmItemOwn[] = { FM_PD("Text", PK_Text, "\"\"") };
static const FmPropDef fmColumnOwn[] = { FM_PD("Header", PK_Text, "\"\""), FM_PD("Member", PK_Text, "\"\""), FM_PD("Width", PK_Int, "100") };
static const FmPropDef fmTreeNodeOwn[] = { FM_P("Text", PK_Text), FM_P("Expanded", PK_Bool) };
static const FmPropDef fmMenuOwn[] = { FM_P("Header", PK_Text), FM_P("ToolTip", PK_Text), FM_P("Enabled", PK_Bool) };
static const FmPropDef fmMenuItemOwn[] = { FM_P("Header", PK_Text), FM_P("ToolTip", PK_Text), FM_P("Shortcut", PK_Text), FM_P("Icon", PK_Geometry), FM_P("Checkable", PK_Bool), FM_P("IsChecked", PK_Bool), FM_P("Enabled", PK_Bool) };
/* the workbench (docs/ui/workbench.md) */
static const FmPropDef fmProgressOwn[] = {
    FM_P("Minimum", PK_Number), FM_P("Maximum", PK_Number), FM_P("Value", PK_Number), FM_P("IsIndeterminate", PK_Bool), FM_P("ShowText", PK_Bool),
    FM_P("IndeterminateWidth", PK_Int), FM_P("Speed", PK_Int),
};
static const FmPropDef fmSplitOwn[] = {
    FM_PF("Orientation", PK_Orientation, "Horizontal"), FM_P("Horizontal", PK_Bool), FM_P("MinFirst", PK_Int), FM_P("MinSecond", PK_Int),
    FM_P("Position", PK_Int), FM_P("Ratio", PK_Number), FM_P("KeepRatio", PK_Bool), FM_P("SplitterSize", PK_Int),
};
static const FmPropDef fmTabControlOwn[] = {
    FM_P("SelectedIndex", PK_Int), FM_P("AllowReorder", PK_Bool), FM_P("Shortcuts", PK_Bool), FM_P("MostRecentOrder", PK_Bool), FM_P("ShowBorder", PK_Bool),
    FM_P("MaxTabWidth", PK_Int),
};
static const FmPropDef fmTabItemOwn[] = { FM_P("Header", PK_Text), FM_P("ToolTip", PK_Text), FM_P("CanClose", PK_Bool), FM_P("IsDirty", PK_Bool) };
static const FmPropDef fmPropertyGridOwn[] = { FM_P("NameWidth", PK_Int), FM_P("Categorized", PK_Bool), FM_P("SelectedObject", PK_Collection) };
static const FmPropDef fmDataGridOwn[] = { FM_P("SelectedIndex", PK_Int), FM_P("RowHeight", PK_Int), FM_P("ItemsSource", PK_Collection) };
static const FmPropDef fmDataGridColumnOwn[] = {
    FM_P("Header", PK_Text), FM_P("Member", PK_Text), FM_P("Width", PK_Int), FM_P("MinWidth", PK_Int), FM_P("ReadOnly", PK_Bool), FM_P("Sortable", PK_Bool),
    { "Type", PK_Enum, "Kind", "UI.ColumnKind", fmChoicesColumnKind, NULL, NULL, NULL },
};
/* the docking (docs/ui/docking.md) */
static const FmPropDef fmDockManagerOwn[] = {
    FM_P("LeftSize", PK_Int), FM_P("TopSize", PK_Int), FM_P("RightSize", PK_Int), FM_P("BottomSize", PK_Int),
    FM_P("SeparateWindows", PK_Bool),
};
static const FmPropDef fmToolWindowOwn[] = {
    FM_P("Title", PK_Text), FM_P("Icon", PK_Geometry), { "Side", PK_Enum, "DockSide", "UI.Dock", fmChoicesDock, NULL, NULL, NULL }, FM_P("Group", PK_Text),
    FM_P("Floating", PK_Bool), FM_P("Hidden", PK_Bool), FM_P("CanClose", PK_Bool), FM_P("CanFloat", PK_Bool),
    FM_P("FloatX", PK_Int), FM_P("FloatY", PK_Int), FM_P("FloatWidth", PK_Int), FM_P("FloatHeight", PK_Int),
};
static const FmPropDef fmDocumentsOwn[] = { FM_P("EmptyText", PK_Text), FM_P("Horizontal", PK_Bool), FM_P("Shortcuts", PK_Bool) };
static const FmPropDef fmDocumentOwn[] = {
    FM_P("Title", PK_Text), FM_P("Path", PK_Text), FM_P("ToolTip", PK_Text), FM_P("IsDirty", PK_Bool), FM_P("CanClose", PK_Bool), FM_P("Group", PK_Int),
};
static const FmPropDef fmToolStripOwn[] = {
    FM_P("Text", PK_Text), { "Side", PK_Enum, "DockSide", "UI.Dock", fmChoicesDock, NULL, NULL, NULL }, FM_P("Row", PK_Int),
    FM_P("ShowGrip", PK_Bool), FM_P("CanOverflow", PK_Bool),
};
static const FmPropDef fmStripButtonOwn[] = {
    FM_P("Text", PK_Text), FM_P("ToolTip", PK_Text), FM_P("Icon", PK_Geometry), FM_P("Checkable", PK_Bool), FM_P("IsChecked", PK_Bool),
    FM_P("ShowText", PK_Bool), FM_P("Spring", PK_Bool), FM_P("Enabled", PK_Bool),
};
static const FmPropDef fmStripLabelOwn[] = { FM_P("Text", PK_Text), FM_P("ToolTip", PK_Text), FM_P("Spring", PK_Bool) };
static const FmPropDef fmStripProgressOwn[] = { FM_P("Value", PK_Int), FM_P("Maximum", PK_Int), FM_P("Width", PK_Int) };

/* the code editor of the package ui.code (UI.Code.CodeEditor) */
static const FmPropDef fmCodeEditorOwn[] = {
    FM_P("Text", PK_Text), FM_P("Language", PK_Text), FM_P("ReadOnly", PK_Bool), FM_P("ShowLineNumbers", PK_Bool), FM_P("ShowMarkers", PK_Bool),
    FM_P("ShowFolding", PK_Bool), FM_P("TabSize", PK_Int), FM_P("InsertSpaces", PK_Bool), FM_P("AutoIndent", PK_Bool), FM_P("AutoComplete", PK_Bool),
    FM_P("HighlightCurrentLine", PK_Bool), FM_P("MatchBrackets", PK_Bool), FM_P("HoverDelay", PK_Int),
    FM_P("WordWrap", PK_Bool), FM_P("WrapColumn", PK_Int), FM_P("FindBar", PK_Code),
};
/* the find bar of ui.code (UI.Code.FindBar): Target="{Expr this.code}" - the editor it searches in */
static const FmPropDef fmFindBarOwn[] = { FM_P("Target", PK_Code), FM_P("MatchCase", PK_Bool), FM_P("WholeWord", PK_Bool), FM_P("UseRegex", PK_Bool) };
static const char* const fmArgsOffset[] = { "offset", NULL };
static const char* const fmTypesOffset[] = { "int", NULL };
static const char* const fmArgsHover[] = { "offset", "line", "column", NULL };
static const char* const fmTypesHover[] = { "int", "int", "int", NULL };
static const FmEventDef fmEvOnCaret = { "OnCaret", NULL, NULL }, fmEvOnCompletion = { "OnCompletion", fmArgsOffset, fmTypesOffset },
    fmEvOnHover = { "OnHover", fmArgsHover, fmTypesHover }, fmEvOnSignatureHelp = { "OnSignatureHelp", fmArgsOffset, fmTypesOffset }, fmEvOnFindClose = { "OnClose", NULL, NULL },
    fmEvOnCtrlClick = { "OnCtrlClick", fmArgsOffset, fmTypesOffset };
/* the document view of the package markdown (Markdown.MarkdownView) and the view of a program in another process of ui.host (UI.Host.HostView) */
static const FmPropDef fmMarkdownViewOwn[] = { FM_P("Text", PK_Text), FM_P("BasePath", PK_Text), FM_P("Padding", PK_Int), FM_P("HighlightCode", PK_Bool) };
static const FmPropDef fmHostViewOwn[] = { FM_P("Program", PK_Text), FM_P("Arguments", PK_Text), FM_P("WorkingDirectory", PK_Text), FM_P("AutoStart", PK_Bool) };
static const char* const fmArgsUrl[] = { "url", NULL };
static const char* const fmArgsLine[] = { "line", NULL };
static const char* const fmArgsCode[] = { "code", NULL };
static const char* const fmTypesString[] = { "string", NULL };
static const char* const fmTypesInt[] = { "int", NULL };
static const FmEventDef fmEvOnLink = { "OnLink", fmArgsUrl, fmTypesString }, fmEvOnMessage = { "OnMessage", fmArgsLine, fmTypesString },
    fmEvOnExited = { "OnExited", fmArgsCode, fmTypesInt };
/* the elements that come from a package of their own: the import the generated code needs for them (pairs tag, import; NULL-terminated) */
static const char* const fmElementImports[] = {
    "CodeEditor", "ui.code", "FindBar", "ui.code", "MarkdownView", "markdown", "HostView", "ui.host",
    "DockManager", "ui.docking", "ToolWindow", "ui.docking", "Documents", "ui.docking", "Document", "ui.docking", "ToolStrip", "ui.docking", "StatusBar", "ui.docking",
    "ToolStripButton", "ui.docking", "ToolStripSeparator", "ui.docking", "ToolStripLabel", "ui.docking", "ToolStripProgressBar", "ui.docking",
    NULL,
};
static const char* fmdElementImport(const char* tag);   /* markupderive.c: the package of a derived element (NULL: not derived mode, or ui) */
static bool fmdActive(void);
static const char* fmElementImport(const char* tag) {
    int i;
    if (fmdActive()) return fmdElementImport(tag);
    for (i = 0; fmElementImports[i]; i += 2) if (fmIEq(fmElementImports[i], tag)) return fmElementImports[i + 1];
    return NULL;
}

static const char* const fmArgsCanvas[] = { "canvas", NULL };
static const char* const fmTypesCanvas[] = { "UI.DrawingCanvas", NULL };
static const char* const fmArgsXYB[] = { "x", "y", "button", NULL };
static const char* const fmTypesXYB[] = { "int", "int", "int", NULL };
static const char* const fmArgsXY[] = { "x", "y", NULL };
static const char* const fmTypesXY[] = { "int", "int", NULL };
static const char* const fmArgsTab[] = { "tab", NULL };
static const char* const fmTypesTab[] = { "UI.TabItem", NULL };
static const char* const fmArgsFromTo[] = { "from", "to", NULL };
static const char* const fmArgsItem[] = { "item", NULL };
static const char* const fmTypesItem[] = { "UI.PropertyItem", NULL };
static const char* const fmArgsRowColumn[] = { "row", "column", NULL };
static const char* const fmTypesRowColumn[] = { "any", "UI.DataGridColumn", NULL };
static const char* const fmArgsRowColumnValue[] = { "row", "column", "value", NULL };
static const char* const fmTypesRowColumnValue[] = { "any", "UI.DataGridColumn", "any", NULL };
static const char* const fmArgsColumnDescending[] = { "column", "descending", NULL };
static const char* const fmTypesColumnDescending[] = { "UI.DataGridColumn", "bool", NULL };
static const FmEventDef fmEvOnClick = { "OnClick", NULL, NULL }, fmEvOnChange = { "OnChange", NULL, NULL }, fmEvOnEnter = { "OnEnter", NULL, NULL },
    fmEvOnChosen = { "OnChosen", NULL, NULL }, fmEvOnSelect = { "OnSelect", NULL, NULL }, fmEvOnActivate = { "OnActivate", NULL, NULL },
    fmEvOnPaint = { "OnPaint", fmArgsCanvas, fmTypesCanvas }, fmEvOnMouseDown = { "OnMouseDown", fmArgsXYB, fmTypesXYB },
    fmEvOnMouseMove = { "OnMouseMove", fmArgsXY, fmTypesXY }, fmEvOnMouseUp = { "OnMouseUp", fmArgsXYB, fmTypesXYB },
    fmEvOnSelectionChanged = { "OnSelectionChanged", NULL, NULL }, fmEvOnSplitterMoved = { "OnSplitterMoved", NULL, NULL },
    fmEvOnClosing = { "OnClosing", fmArgsTab, fmTypesTab, "bool", "true", NULL }, fmEvOnClosed = { "OnClosed", fmArgsTab, fmTypesTab },
    fmEvOnReorder = { "OnReorder", fmArgsFromTo, fmTypesXY }, fmEvOnChanged = { "OnChanged", fmArgsItem, fmTypesItem },
    fmEvOnCellEdited = { "OnCellEdited", fmArgsRowColumn, fmTypesRowColumn },
    fmEvOnCommit = { "OnCommit", fmArgsRowColumnValue, fmTypesRowColumnValue, "bool", "true", NULL },
    fmEvOnSort = { "OnSort", fmArgsColumnDescending, fmTypesColumnDescending }, fmEvOnClose = { "OnClose", NULL, NULL };

static const char* const fmPartsSuggestion[] = { "Suggestion", NULL };
static const char* const fmPartsListView[] = { "Column", "Item", NULL };
static const char* const fmPartsTree[] = { "TreeNode", NULL };
static const char* const fmPartsMenuBar[] = { "Menu", NULL };
static const char* const fmPartsMenu[] = { "MenuItem", "MenuSeparator", NULL };
static const char* const fmPartOfItem[] = { "ListBox", "ListView", "RadioButtons", "ComboBox", "Stepper", NULL };
static const char* const fmPartOfSuggestion[] = { "AutoSuggestBox", NULL };
static const char* const fmPartOfColumn[] = { "ListView", NULL };
static const char* const fmPartOfTreeNode[] = { "TreeView", "TreeNode", NULL };
static const char* const fmPartOfMenu[] = { "MenuBar", NULL };
static const char* const fmPartOfMenuItem[] = { "Menu", "MenuItem", "ContextMenu", NULL };
/* "*": a part of any element that is no part itself (the context menu of an element) */
static const char* const fmPartOfAny[] = { "*", NULL };
static const char* const fmAddCallsTreeNode[] = { "TreeView", "{p}.AddNode({e})", "TreeNode", "{p}.Add({e})", NULL };
static const char* const fmPartsTabControl[] = { "TabItem", NULL };
static const char* const fmPartOfTabItem[] = { "TabControl", NULL };
static const char* const fmAddCallsTabItem[] = { "TabControl", "{p}.Add({e})", NULL };
static const char* const fmPartsDataGrid[] = { "DataGridColumn", NULL };
static const char* const fmPartOfDataGridColumn[] = { "DataGrid", NULL };
static const char* const fmAddCallsDataGridColumn[] = { "DataGrid", "{p}.InsertColumn({e})", NULL };
static const char* const fmPartsDockManager[] = { "ToolWindow", "Documents", "ToolStrip", "StatusBar", NULL };
static const char* const fmPartOfDockManager[] = { "DockManager", NULL };
static const char* const fmAddCallsToolWindow[] = { "DockManager", "{p}.Place({e})", NULL };
static const char* const fmAddCallsDocuments[] = { "DockManager", "{p}.SetContent({e})", NULL };
static const char* const fmAddCallsToolStrip[] = { "DockManager", "{p}.PlaceStrip({e})", NULL };
static const char* const fmAddCallsStatusBar[] = { "DockManager", "{p}.SetStatusBar({e})", NULL };
static const char* const fmPartsDocuments[] = { "Document", NULL };
static const char* const fmPartOfDocument[] = { "Documents", NULL };
static const char* const fmAddCallsDocument[] = { "Documents", "{p}.Open({e})", NULL };
static const char* const fmPartsToolStrip[] = { "ToolStripButton", "ToolStripSeparator", "ToolStripLabel", "ToolStripProgressBar", NULL };
static const char* const fmPartOfStripItem[] = { "ToolStrip", "StatusBar", NULL };

/* one element of the table: Define (the common properties, then the own ones) or an ElementDef of its own (a part: only its own) */
typedef struct FmElementSpec {
    const char* tag;
    const char* cls;        /* NULL: "UI." + tag */
    FmChildMode children;
    const char* create;
    bool common;
    const FmPropDef* own;
    int ownCount;
    const FmEventDef* events[6];
    const char* addCall;    /* NULL: "{p}.Add({e})" */
    const char* styleKey;
    const char* const* partTags;
    const char* const* partOf;
    const char* const* addCalls;
    int maxChildren;
} FmElementSpec;

#define FM_OWN(a) a, (int)(sizeof a / sizeof a[0])
static const FmElementSpec fmElementSpecs[] = {
    { "Panel", NULL, CM_Elements, "new UI.Panel(0, 0, 100, 100)", true, FM_OWN(fmPanelLook), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Stack", NULL, CM_Elements, "new UI.Stack(0, 0, 100, 100)", true, NULL, -1, {0}, NULL, "StackPanel", NULL, NULL, NULL },
    { "StackPanel", NULL, CM_Elements, "new UI.StackPanel(0, 0, -1, -1)", true, NULL, -1, {0}, NULL, NULL, NULL, NULL, NULL },
    { "Canvas", NULL, CM_Elements, "new UI.Canvas(0, 0, -1, -1)", true, FM_OWN(fmPanelLook), {0}, NULL, NULL, NULL, NULL, NULL },
    { "DockPanel", NULL, CM_Elements, "new UI.DockPanel(0, 0, -1, -1)", true, FM_OWN(fmDockOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "TitleBar", NULL, CM_Elements, "new UI.TitleBar(0, 0, -1, -1)", true, FM_OWN(fmTitleBarOwn), { &fmEvOnFindClose }, NULL, NULL, NULL, NULL, NULL },
    { "WrapPanel", NULL, CM_Elements, "new UI.WrapPanel(0, 0, -1, -1)", true, FM_OWN(fmWrapOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "FlowPanel", NULL, CM_Elements, "new UI.FlowPanel(0, 0, -1, -1)", true, FM_OWN(fmFlowOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Run", NULL, CM_None, "new UI.Run(\"\")", true, FM_OWN(fmRunOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "LineBreak", NULL, CM_None, "new UI.LineBreak()", true, NULL, 0, {0}, NULL, NULL, NULL, NULL, NULL },
    { "Grid", NULL, CM_Elements, "new UI.Grid(0, 0, -1, -1)", true, FM_OWN(fmGridOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Border", NULL, CM_Single, "new UI.Border(0, 0, -1, -1)", true, FM_OWN(fmBorderOwn), {0}, "{p}.SetChild({e})", NULL, NULL, NULL, NULL },
    { "ScrollViewer", NULL, CM_Single, "new UI.ScrollViewer(0, 0, -1, -1)", true, FM_OWN(fmScrollOwn), {0}, "{p}.SetContent({e})", NULL, NULL, NULL, NULL },
    { "ToolBar", NULL, CM_Elements, "new UI.ToolBar(0, 0, -1, -1)", true, FM_OWN(fmPanelLook), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Label", NULL, CM_None, "new UI.Label(\"\", 0, 0)", true, FM_OWN(fmLabelOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Button", NULL, CM_None, "new UI.Button(\"\", 0, 0)", true, FM_OWN(fmButtonOwn), { &fmEvOnClick }, NULL, NULL, NULL, NULL, NULL },
    { "CheckBox", NULL, CM_None, "new UI.CheckBox(\"\", 0, 0)", true, FM_OWN(fmCheckOwn), { &fmEvOnChange }, NULL, NULL, NULL, NULL, NULL },
    { "TextBox", NULL, CM_None, "new UI.TextBox(\"\", 0, 0)", true, FM_OWN(fmTextBoxOwn), { &fmEvOnChange, &fmEvOnEnter }, NULL, NULL, NULL, NULL, NULL },
    { "TextArea", NULL, CM_None, "new UI.TextArea(\"\", 0, 0)", true, FM_OWN(fmTextAreaOwn), { &fmEvOnChange }, NULL, NULL, NULL, NULL, NULL },
    { "AutoSuggestBox", NULL, CM_Parts, "new UI.AutoSuggestBox(\"\", 0, 0, 160, 24)", true, FM_OWN(fmSuggestOwn), { &fmEvOnChange, &fmEvOnEnter, &fmEvOnChosen }, NULL, NULL, fmPartsSuggestion, NULL, NULL },
    { "ListBox", NULL, CM_Parts, "new UI.ListBox(0, 0, 160, 120)", true, FM_OWN(fmListBoxOwn), { &fmEvOnSelect, &fmEvOnActivate }, NULL, NULL, fmItemParts, NULL, NULL },
    { "ComboBox", NULL, CM_Parts, "new UI.ComboBox(0, 0, 140, 24)", true, FM_OWN(fmComboOwn), { &fmEvOnSelect }, NULL, NULL, fmItemParts, NULL, NULL },
    { "ListView", NULL, CM_Parts, "new UI.ListView(0, 0, 240, 140)", true, FM_OWN(fmListBoxOwn), { &fmEvOnSelect, &fmEvOnActivate }, NULL, NULL, fmPartsListView, NULL, NULL },
    { "TreeView", NULL, CM_Parts, "new UI.TreeView(0, 0, 200, 160)", true, FM_OWN(fmTreeOwn), { &fmEvOnSelect, &fmEvOnActivate, &fmEvOnSelectionChanged }, NULL, NULL, fmPartsTree, NULL, NULL },
    { "RadioButtons", NULL, CM_Parts, "new UI.RadioButtons(0, 0)", true, FM_OWN(fmRadioOwn), { &fmEvOnChange }, NULL, NULL, fmItemParts, NULL, NULL },
    { "Slider", NULL, CM_None, "new UI.Slider()", true, FM_OWN(fmSliderOwn), { &fmEvOnChange }, NULL, NULL, NULL, NULL, NULL },
    { "Stepper", NULL, CM_Parts, "new UI.Stepper(0, 0)", true, FM_OWN(fmStepperOwn), { &fmEvOnChange }, NULL, NULL, fmItemParts, NULL, NULL },
    { "MenuBar", NULL, CM_Parts, "new UI.MenuBar(0, 0, -1, -1)", true, NULL, 0, {0}, NULL, NULL, fmPartsMenuBar, NULL, NULL },
    { "Separator", NULL, CM_None, "new UI.Separator()", true, NULL, 0, {0}, NULL, NULL, NULL, NULL, NULL },
    { "Image", NULL, CM_None, "new UI.Image(undefined, 0, 0, -1, -1)", true, FM_OWN(fmImageOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Rectangle", NULL, CM_None, "new UI.Rectangle(0, 0, -1, -1)", true, FM_OWN(fmShapeOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Ellipse", NULL, CM_None, "new UI.Ellipse(0, 0, -1, -1)", true, FM_OWN(fmShapeOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Line", NULL, CM_None, "new UI.Line(0, 0, 0, 0)", true, FM_OWN(fmLineOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "Path", NULL, CM_None, "new UI.Path(undefined, 0, 0)", true, FM_OWN(fmPathOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "DrawingCanvas", NULL, CM_None, "new UI.DrawingCanvas(0, 0, 200, 150)", true, FM_OWN(fmCanvasOwn), { &fmEvOnPaint, &fmEvOnMouseDown, &fmEvOnMouseMove, &fmEvOnMouseUp }, NULL, NULL, NULL, NULL, NULL },
    { "ProgressBar", NULL, CM_None, "new UI.ProgressBar(0.0, 0, 0, -1, -1)", true, FM_OWN(fmProgressOwn), {0}, NULL, NULL, NULL, NULL, NULL },
    { "SplitPanel", NULL, CM_Elements, "new UI.SplitPanel(true, 0, 0, -1, -1)", true, FM_OWN(fmSplitOwn), { &fmEvOnSplitterMoved }, NULL, NULL, NULL, NULL, NULL, 2 },
    { "TabControl", NULL, CM_Parts, "new UI.TabControl(0, 0, -1, -1)", true, FM_OWN(fmTabControlOwn), { &fmEvOnSelect, &fmEvOnClosing, &fmEvOnClosed, &fmEvOnReorder }, NULL, NULL, fmPartsTabControl, NULL, NULL },
    { "PropertyGrid", NULL, CM_None, "new UI.PropertyGrid(0, 0, -1, -1)", true, FM_OWN(fmPropertyGridOwn), { &fmEvOnChanged }, NULL, NULL, NULL, NULL, NULL },
    { "DataGrid", NULL, CM_Parts, "new UI.DataGrid(0, 0, -1, -1)", true, FM_OWN(fmDataGridOwn), { &fmEvOnSelect, &fmEvOnCellEdited, &fmEvOnCommit, &fmEvOnSort }, NULL, NULL, fmPartsDataGrid, NULL, NULL },
    { "DockManager", "UI.Docking.DockManager", CM_Parts, "new UI.Docking.DockManager(0, 0, -1, -1)", true, FM_OWN(fmDockManagerOwn), {0}, NULL, NULL, fmPartsDockManager, NULL, NULL },
    { "CodeEditor", "UI.Code.CodeEditor", CM_None, "new UI.Code.CodeEditor(\"\", 0, 0, -1, -1)", true, FM_OWN(fmCodeEditorOwn), { &fmEvOnChange, &fmEvOnCaret, &fmEvOnCompletion, &fmEvOnHover, &fmEvOnSignatureHelp, &fmEvOnCtrlClick }, NULL, NULL, NULL, NULL, NULL },
    { "FindBar", "UI.Code.FindBar", CM_None, "new UI.Code.FindBar()", true, FM_OWN(fmFindBarOwn), { &fmEvOnFindClose }, NULL, NULL, NULL, NULL, NULL },
    { "MarkdownView", "Markdown.MarkdownView", CM_None, "new Markdown.MarkdownView(\"\", 0, 0, -1, -1)", true, FM_OWN(fmMarkdownViewOwn), { &fmEvOnLink }, NULL, NULL, NULL, NULL, NULL },
    { "HostView", "UI.Host.HostView", CM_None, "new UI.Host.HostView(0, 0, -1, -1)", true, FM_OWN(fmHostViewOwn), { &fmEvOnMessage, &fmEvOnExited }, NULL, NULL, NULL, NULL, NULL },
    /* ---- parts: what the containers above contain (no common properties, no style) ---- */
    { "Item", "", CM_None, "", false, FM_OWN(fmItemOwn), {0}, "{p}.Add({Text})", NULL, NULL, fmPartOfItem, NULL },
    { "Suggestion", "", CM_None, "", false, FM_OWN(fmItemOwn), {0}, "{p}.AddSuggestion({Text})", NULL, NULL, fmPartOfSuggestion, NULL },
    { "Column", "", CM_None, "", false, FM_OWN(fmColumnOwn), {0}, "{p}.AddColumn({Header}, {Member}, {Width})", NULL, NULL, fmPartOfColumn, NULL },
    { "TreeNode", "UI.TreeNode", CM_Parts, "new UI.TreeNode(\"\")", false, FM_OWN(fmTreeNodeOwn), {0}, NULL, NULL, fmPartsTree, fmPartOfTreeNode, fmAddCallsTreeNode },
    { "Menu", "UI.MenuItem", CM_Parts, "new UI.MenuItem(\"\")", false, FM_OWN(fmMenuOwn), {0}, NULL, NULL, fmPartsMenu, fmPartOfMenu, NULL },
    { "MenuItem", "UI.MenuItem", CM_Parts, "new UI.MenuItem(\"\")", false, FM_OWN(fmMenuItemOwn), { &fmEvOnClick }, NULL, NULL, fmPartsMenu, fmPartOfMenuItem, NULL },
    { "MenuSeparator", "", CM_None, "", false, NULL, 0, {0}, "{p}.Add(UI.MenuItem.Separator())", NULL, NULL, fmPartOfMenuItem, NULL },
    { "ContextMenu", "UI.MenuItem", CM_Parts, "new UI.MenuItem(\"\")", false, NULL, 0, {0}, "{p}.SetContextMenu({e})", NULL, fmPartsMenu, fmPartOfAny, NULL },
    /* a part with one element inside: addCall adds that element to the part, addCalls the part to its container */
    { "TabItem", "UI.TabItem", CM_Single, "new UI.TabItem(\"\")", false, FM_OWN(fmTabItemOwn), {0}, "{p}.SetContent({e})", NULL, NULL, fmPartOfTabItem, fmAddCallsTabItem },
    { "DataGridColumn", "UI.DataGridColumn", CM_None, "new UI.DataGridColumn(\"\")", false, FM_OWN(fmDataGridColumnOwn), {0}, NULL, NULL, NULL, fmPartOfDataGridColumn, fmAddCallsDataGridColumn },
    { "ToolWindow", "UI.Docking.ToolWindow", CM_Single, "new UI.Docking.ToolWindow(\"\")", false, FM_OWN(fmToolWindowOwn), { &fmEvOnClose }, "{p}.SetContent({e})", NULL, NULL, fmPartOfDockManager, fmAddCallsToolWindow },
    { "Documents", "UI.Docking.DocumentArea", CM_Parts, "new UI.Docking.DocumentArea(0, 0, -1, -1)", false, FM_OWN(fmDocumentsOwn), { &fmEvOnSelect, &fmEvOnClosing, &fmEvOnClosed, &fmEvOnReorder }, NULL, NULL, fmPartsDocuments, fmPartOfDockManager, fmAddCallsDocuments },
    { "Document", "UI.Docking.Document", CM_Single, "new UI.Docking.Document(\"\")", false, FM_OWN(fmDocumentOwn), {0}, "{p}.SetContent({e})", NULL, NULL, fmPartOfDocument, fmAddCallsDocument },
    { "ToolStrip", "UI.Docking.ToolStrip", CM_Parts, "new UI.Docking.ToolStrip(\"\")", false, FM_OWN(fmToolStripOwn), {0}, NULL, NULL, fmPartsToolStrip, fmPartOfDockManager, fmAddCallsToolStrip },
    { "StatusBar", "UI.Docking.StatusBar", CM_Parts, "new UI.Docking.StatusBar()", false, NULL, 0, {0}, NULL, NULL, fmPartsToolStrip, fmPartOfDockManager, fmAddCallsStatusBar },
    { "ToolStripButton", "UI.Docking.ToolStripButton", CM_None, "new UI.Docking.ToolStripButton(\"\")", false, FM_OWN(fmStripButtonOwn), { &fmEvOnClick }, NULL, NULL, NULL, fmPartOfStripItem, NULL },
    { "ToolStripSeparator", "UI.Docking.ToolStripSeparator", CM_None, "new UI.Docking.ToolStripSeparator()", false, NULL, 0, {0}, NULL, NULL, NULL, fmPartOfStripItem, NULL },
    { "ToolStripLabel", "UI.Docking.ToolStripLabel", CM_None, "new UI.Docking.ToolStripLabel(\"\")", false, FM_OWN(fmStripLabelOwn), {0}, NULL, NULL, NULL, fmPartOfStripItem, NULL },
    { "ToolStripProgressBar", "UI.Docking.ToolStripProgressBar", CM_None, "new UI.Docking.ToolStripProgressBar(100)", false, FM_OWN(fmStripProgressOwn), {0}, NULL, NULL, NULL, fmPartOfStripItem, NULL },
};
/* the context menu may stand in any element, whatever it contains otherwise */
static bool fmIsContextMenuTag(const char* tag) { return tag && fmIEq(tag, "ContextMenu"); }

/* what the context keeps of the schema (made on first use) */
typedef struct FmSchema {
    FcList* elements;          /* FmElementDef* in the order of the table */
    FmElementDef* collectionView;
    FmElementDef* elementTarget;   /* FindTarget("Element") */
    FcList* rootProps;             /* derived: FmPropDef* of the `UIRoot.` settings (NULL: the table fmRootProperties) */
    void* derived;                 /* derived: the FmdState the schema was made from (the index of the classes; NULL: the table) */
} FmSchema;

static void fmAddProps(FcCtx* c, FcList* l, const FmPropDef* p, int n) { int i; for (i = 0; i < n; i++) fcListAdd(c, l, (void*)&p[i]); }

/* one row of the table as a definition */
static FmElementDef* fmBuildDef(FcCtx* c, const FmElementSpec* sp) {
    int i;
    {
        FmElementDef* d = (FmElementDef*)fcAlloc(c, sizeof *d);
        d->tag = sp->tag;
        d->cls = sp->cls ? sp->cls : fcFmt(c, "UI.%s", sp->tag);
        d->children = sp->children;
        d->create = sp->create;
        d->properties = fcListNew(c);
        if (sp->common) fmAddProps(c, d->properties, fmCommon, (int)(sizeof fmCommon / sizeof fmCommon[0]));
        if (sp->ownCount < 0) {
            /* Stack, StackPanel: StackProperties.Concat(PanelLook) */
            fmAddProps(c, d->properties, fmStackProperties, (int)(sizeof fmStackProperties / sizeof fmStackProperties[0]));
            fmAddProps(c, d->properties, fmPanelLook, (int)(sizeof fmPanelLook / sizeof fmPanelLook[0]));
        } else fmAddProps(c, d->properties, sp->own, sp->ownCount);
        d->events = fcListNew(c);
        for (i = 0; i < (int)(sizeof sp->events / sizeof sp->events[0]) && sp->events[i]; i++) fcListAdd(c, d->events, (void*)sp->events[i]);
        d->addCall = sp->addCall ? sp->addCall : "{p}.Add({e})";
        d->styleKey = sp->styleKey;
        d->partTags = sp->partTags;
        d->partOf = sp->partOf;
        d->addCalls = sp->addCalls;
        d->maxChildren = sp->maxChildren;
        return d;
    }
}
static FmSchema* fmdBuildSchema(FcCtx* c);   /* markupderive.c: the schema derived from the sources (FIRE_FXML_SCHEMA=derived) */
static bool fmdWanted(void);
static FmSchema* fmSchema(FcCtx* c) {
    FmSchema* s = (FmSchema*)c->markupSchema;
    size_t k;
    int i;
    if (s) return s;
    if (fmdWanted() && (s = fmdBuildSchema(c)) != NULL) { c->markupSchema = s; return s; }
    s = (FmSchema*)fcAlloc(c, sizeof *s);
    s->elements = fcListNew(c);
    for (k = 0; k < sizeof fmElementSpecs / sizeof fmElementSpecs[0]; k++) fcListAdd(c, s->elements, fmBuildDef(c, &fmElementSpecs[k]));
    (void)i;
    s->collectionView = (FmElementDef*)fcAlloc(c, sizeof *s->collectionView);
    s->collectionView->tag = "CollectionView";
    s->collectionView->cls = "UI.CollectionView";
    s->collectionView->children = CM_None;
    s->collectionView->create = "new UI.CollectionView(undefined)";
    s->collectionView->properties = fcListNew(c);
    fmAddProps(c, s->collectionView->properties, fmCollectionViewProps, (int)(sizeof fmCollectionViewProps / sizeof fmCollectionViewProps[0]));
    s->collectionView->events = fcListNew(c);
    s->collectionView->addCall = "{p}.Add({e})";
    s->elementTarget = (FmElementDef*)fcAlloc(c, sizeof *s->elementTarget);
    s->elementTarget->tag = "Element";
    s->elementTarget->cls = "UI.Element";
    s->elementTarget->children = CM_None;
    s->elementTarget->create = "";
    s->elementTarget->properties = fcListNew(c);
    fmAddProps(c, s->elementTarget->properties, fmCommon, (int)(sizeof fmCommon / sizeof fmCommon[0]));
    s->elementTarget->events = fcListNew(c);
    s->elementTarget->addCall = "{p}.Add({e})";
    s->elementTarget->styleKey = "Element";
    c->markupSchema = s;
    return s;
}

/* MarkupSchema.Find */
static const FmElementDef* fmFindDef(FcCtx* c, const char* tag) {
    FmSchema* s = fmSchema(c);
    int i;
    for (i = 0; i < s->elements->count; i++) if (fmIEq(((FmElementDef*)s->elements->items[i])->tag, tag)) return (const FmElementDef*)s->elements->items[i];
    return NULL;
}
/* MarkupSchema.FindTarget */
static const FmElementDef* fmFindTarget(FcCtx* c, const char* tag) {
    const FmElementDef* d;
    if (fmIEq(tag, "Element")) return fmSchema(c)->elementTarget;
    d = fmFindDef(c, tag);
    return d && !fmIsPart(d) ? d : NULL;
}

/* IconNames, BuiltInConverters (key, class; OrdinalIgnoreCase) */
static const char* const fmIconNames[] = { "Up", "Down", "Back", "Forward", "Home", "Folder", "File", "Close", "Check", "Add", NULL };
static const char* const fmBuiltInConverters[] = { "Not", "UI.NotConverter", "IsEmpty", "UI.IsEmptyConverter", "NotEmpty", "UI.NotEmptyConverter", "Text", "UI.TextConverter", NULL };
static const char* fmBuiltInConverter(const char* key) {
    int i;
    for (i = 0; fmBuiltInConverters[i]; i += 2) if (fmIEq(fmBuiltInConverters[i], key)) return fmBuiltInConverters[i + 1];
    return NULL;
}
/* string.Join(", ", BuiltInConverters.Keys) */
static const char* fmBuiltInConverterKeys = "Not, IsEmpty, NotEmpty, Text";

/* RootProperties (RootPrefix "UIRoot.") */
static const FmPropDef fmRootProperties[] = {
    { "UIRoot.WindowBackdrop", PK_Enum, "WindowBackdrop", "Backdrop", fmChoicesBackdrop, NULL, NULL, NULL },
    { "UIRoot.StartupPosition", PK_Enum, "StartupPosition", "StartupPosition", fmChoicesStartupPosition, NULL, NULL, NULL },
    FM_PF("UIRoot.WindowBackground", PK_Color, "WindowBackground"),
    FM_PF("UIRoot.Dark", PK_Bool, "Dark"),
    FM_PF("UIRoot.Accent", PK_Int, "Accent"),
    FM_PF("UIRoot.Glass", PK_Bool, "Glass"),
    FM_PF("UIRoot.Transparency", PK_Bool, "Transparency"),
};
static const FmPropDef* fmdRootProperty(const char* attribute);
static const FmPropDef* fmRootProperty(const char* attribute) {
    size_t i;
    if (fmdActive()) return fmdRootProperty(attribute);
    for (i = 0; i < sizeof fmRootProperties / sizeof fmRootProperties[0]; i++) if (fmIEq(fmRootProperties[i].name, attribute)) return &fmRootProperties[i];
    return NULL;
}

/* ReservedNames (ordinal) */
static const char* const fmReservedNames[] = { "Framebuffer", "Window", "UIRoot", "View", "DataContext", "SetDataContext", "Run", "Show", "ShowMessage", "OnTick", "Attach", "Open", NULL };
static bool fmIsReserved(const char* name) { int i; for (i = 0; fmReservedNames[i]; i++) if (strcmp(fmReservedNames[i], name) == 0) return true; return false; }

static bool fmAsciiLetter(char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_'; }
static bool fmAsciiAlnum(char ch) { return fmAsciiLetter(ch) || (ch >= '0' && ch <= '9'); }
/* ^[A-Za-z_][A-Za-z0-9_]* from p; returns the end or NULL */
static const char* fmMatchIdent(const char* p) {
    if (!fmAsciiLetter(*p)) return NULL;
    p++;
    while (fmAsciiAlnum(*p)) p++;
    return p;
}
/* Identifier: ^[A-Za-z_][A-Za-z0-9_]*$ */
static bool fmIsIdentifier(const char* text) { const char* e = fmMatchIdent(text); return e && fmRegexEnd(e); }

/* RenamedAttributes (OrdinalIgnoreCase) */
static const char* const fmRenamed[] = { "x", "Left", "y", "Top", "halign", "HorizontalAlign", "valign", "VerticalAlign", "vmode", "VerticalScrollMode", "hmode", "HorizontalScrollMode", NULL };
static const char* fmRenamedAttribute(const char* name) { int i; for (i = 0; fmRenamed[i]; i += 2) if (fmIEq(fmRenamed[i], name)) return fmRenamed[i + 1]; return NULL; }

/* StateProperty */
static const FmPropDef* fmStateProperty(const char* name) {
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < sizeof fmStateProperties / sizeof fmStateProperties[0]; i++) if (fmIEq(fmStateProperties[i].name, name)) return &fmStateProperties[i];
    return NULL;
}

/* DottedName: ^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$ */
/* a key or a domain of I18n: letters, digits, '.', '-', '_' (docs/i18n/README.md) */
static bool fmIsTextKey(const char* text) {
    const char* p;
    if (!text || !text[0]) return false;
    for (p = text; *p; p++) {
        char ch = *p;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_')) return false;
    }
    return true;
}
static bool fmIsDottedName(const char* text) {
    const char* p = fmMatchIdent(text);
    if (!p) return false;
    while (*p == '.' && fmMatchIdent(p + 1)) p = fmMatchIdent(p + 1);
    return fmRegexEnd(p);
}
