using System.Text.RegularExpressions;

namespace fire.UI.Markup
{
    /// <summary>The type of a property, which decides how its value in the markup is read.</summary>
    public enum PropertyKind
    {
        /// <summary>A whole number (`12`, `-3`, `0x1F`) or an enum member / constant (`{Enum Colors.Red}`).</summary>
        Int,
        /// <summary>A number with a fraction (`0.5`, `-2`, `100`), for a `float` field (Slider.Minimum, Value, ...).</summary>
        Number,
        /// <summary>`true` or `false`.</summary>
        Bool,
        /// <summary>A text.</summary>
        Text,
        /// <summary>A colour: `#RRGGBB`, a whole number (the raw colour value, see `UI.Color`) or `{Enum ...}` - the field of the element is a brush, the script makes a `SolidBrush` of it.</summary>
        Color,
        /// <summary>`Horizontal` or `Vertical` (stored in the bool field `horizontal`).</summary>
        Orientation,
        /// <summary>A pen: `#RRGGBB` or `#RRGGBB,3` (colour and width); the script makes a `Pen` of it.</summary>
        Pen,
        /// <summary>A margin or padding: `4`, `4,2` (horizontal, vertical) or `1,2,3,4` (left, top, right, bottom).</summary>
        Thickness,
        /// <summary>One of the names of an enum of the library (`Left`, `Center`, ...), see <see cref="PropertyDef.Choices"/>.</summary>
        Enum,
        /// <summary>The path of an image file: the script embeds the file as a resource (docs/stdlib/resources.md) and loads it.</summary>
        Image,
        /// <summary>A vector symbol: the name of one of `UI.Icons` (`Up`, `Home`, ...) or path data (`M 8 1 L 15 8 L 1 8 Z`, see UI.Geometry.Parse).</summary>
        Geometry,
        /// <summary>The key of a `Style` of the `Resources`.</summary>
        StyleRef,
        /// <summary>The key of a `ControlTemplate` of the `Resources`.</summary>
        TemplateRef,
        /// <summary>The key of a `DataTemplate` of the `Resources` (`itemTemplate`).</summary>
        DataTemplateRef,
        /// <summary>The key of a `CollectionView` of the `Resources` (`view`).</summary>
        ViewRef,
        /// <summary>A list (`itemsSource`, `source`): only `{Binding ...}` or `{Expr ...}`, no plain value.</summary>
        Collection,
        /// <summary>Any value that only code can make (a filter or comparer lambda): only `{Expr ...}`.</summary>
        Code,
    }

    /// <summary>A property of an element of the markup: its name in the markup (PascalCase: `Width`, `HorizontalAlign`), the field of the fire class it sets
    /// (the same name, unless given: `Grid.Row` sets `GridRow`) and its type.</summary>
    public sealed record PropertyDef(string Name, PropertyKind Kind, string? Field = null)
    {
        public string FieldName => Field ?? Name;
        /// <summary>For <see cref="PropertyKind.Enum"/>: the enum in fire (`UI.HAlign`) and the names it has.</summary>
        public string? EnumType { get; init; }
        public string[]? Choices { get; init; }
        /// <summary>A method of the element that takes the value (`SetRows`), instead of a field that is assigned.</summary>
        public string? Method { get; init; }
        /// <summary>For a part that has no object of its own: the fire code of the value when the attribute is missing.</summary>
        public string? Default { get; init; }
    }

    /// <summary>What an element can contain.</summary>
    public enum ChildMode
    {
        /// <summary>Nothing.</summary>
        None,
        /// <summary>Elements (not parts), added with `AddCall`.</summary>
        Elements,
        /// <summary>Exactly one element (`Border`, `ScrollViewer`).</summary>
        Single,
        /// <summary>Only the parts named in <see cref="ElementDef.PartTags"/> (`<Item>` in a list, `<TreeNode>` in a tree, ...).</summary>
        Parts,
    }

    /// <summary>An event of an element: the field of the fire class (a lambda) and the parameters the lambda gets, which the handler method gets after `sender`.</summary>
    public sealed record EventDef(string Name, string[] Args)
    {
        /// <summary>The field of the fire class (a lambda): the same name (`OnClick`), unless given (`OnClose` of a ToolWindow sets `onClose`).</summary>
        public string FieldName => Field ?? Name;
        public string? Field { get; init; }
        /// <summary>The fire type the handler gives back (`bool` for OnClosing, OnCommit: false refuses); null: nothing (`undefined`).</summary>
        public string? Returns { get; init; }
        /// <summary>What the generated (empty) handler gives back.</summary>
        public string? ReturnDefault { get; init; }
        /// <summary>The fire types of <see cref="Args"/>, the parameters of the lambda of the field (`int`, `UI.DrawingCanvas`); null: `any` for all.</summary>
        public string[]? ArgTypes { get; init; }
        public string ArgType(int index) => ArgTypes != null && index < ArgTypes.Length ? ArgTypes[index] : "any";
        public EventDef(string name) : this(name, Array.Empty<string>()) { }
    }

    /// <summary>An element of the markup and the class of the library `ui` it stands for.</summary>
    public sealed record ElementDef(string Tag, string Class, ChildMode Children, string Create, IReadOnlyList<PropertyDef> Properties, IReadOnlyList<EventDef> Events)
    {
        /// <summary>How an element is added to its container; `{p}` is the container, `{e}` the element, `{name}` the value of a property of a part that has no object.</summary>
        public string AddCall { get; init; } = "{p}.Add({e})";
        /// <summary>The key of the implicit style of this kind (`StyleKey()` of the class), when it is not the tag.</summary>
        public string? StyleKey { get; init; }
        public IReadOnlyList<string> PartTags { get; init; } = Array.Empty<string>();
        /// <summary>Only inside the elements named here (a part).</summary>
        public IReadOnlyList<string> PartOf { get; init; } = Array.Empty<string>();
        /// <summary>For a part inside different containers: container tag to the add call.</summary>
        public IReadOnlyDictionary<string, string>? AddCalls { get; init; }
        /// <summary>At most this many elements inside (0: no limit; SplitPanel: 2).</summary>
        public int MaxChildren { get; init; }

        public bool IsPart => PartOf.Count > 0;
        public bool IsContainer => Children == ChildMode.Elements;
        public string StyleTarget => StyleKey ?? Tag;

        public PropertyDef? Property(string name) => Properties.FirstOrDefault(p => string.Equals(p.Name, name, StringComparison.OrdinalIgnoreCase));
        public EventDef? Event(string name) => Events.FirstOrDefault(e => string.Equals(e.Name, name, StringComparison.OrdinalIgnoreCase));
        public string AddCallIn(string parentTag) => AddCalls != null && AddCalls.TryGetValue(parentTag, out var call) ? call : AddCall;
    }

    /// <summary>What the markup knows: the elements of the library `ui` (docs/ui/README.md) with their properties and events, and the converters that come with the library.</summary>
    public static class MarkupSchema
    {
        private static PropertyDef Enum(string name, string type, params string[] choices) => new(name, PropertyKind.Enum) { EnumType = type, Choices = choices };

        private static readonly PropertyDef[] Common =
        {
            new("Left", PropertyKind.Int), new("Top", PropertyKind.Int), new("Width", PropertyKind.Int), new("Height", PropertyKind.Int),
            new("Visible", PropertyKind.Bool), new("Enabled", PropertyKind.Bool),
            new("Margin", PropertyKind.Thickness),
            Enum("HorizontalAlign", "UI.HAlign", "Stretch", "Left", "Center", "Right"),
            Enum("VerticalAlign", "UI.VAlign", "Stretch", "Top", "Center", "Bottom"),
            new("MinWidth", PropertyKind.Int), new("MinHeight", PropertyKind.Int), new("MaxWidth", PropertyKind.Int), new("MaxHeight", PropertyKind.Int),
            new("Background", PropertyKind.Color), new("Foreground", PropertyKind.Color), new("Pen", PropertyKind.Pen),
            // the font of the text: a name for Fonts.Get ("" = that of the surrounding element) and the height of the letters in pixels (0 = that of the surrounding element)
            new("Font", PropertyKind.Text), new("FontSize", PropertyKind.Int),
            // the text that appears when the pointer rests on the element
            new("ToolTip", PropertyKind.Text),
            new("Style", PropertyKind.StyleRef), new("Template", PropertyKind.TemplateRef),
            // attached properties of the containers
            new("Grid.Row", PropertyKind.Int, "GridRow"), new("Grid.Column", PropertyKind.Int, "GridColumn"),
            new("Grid.RowSpan", PropertyKind.Int, "GridRowSpan"), new("Grid.ColumnSpan", PropertyKind.Int, "GridColumnSpan"),
            new PropertyDef("DockPanel.Dock", PropertyKind.Enum, "Dock") { EnumType = "UI.Dock", Choices = new[] { "Left", "Top", "Right", "Bottom" } },
        };

        /// <summary>The elements that come from a package of their own: the import the generated code needs for them (tag, import).</summary>
        public static readonly IReadOnlyDictionary<string, string> ElementImports = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["CodeEditor"] = "ui.code",
            ["DockManager"] = "ui.docking", ["ToolWindow"] = "ui.docking", ["Documents"] = "ui.docking", ["Document"] = "ui.docking",
            ["ToolStrip"] = "ui.docking", ["StatusBar"] = "ui.docking", ["ToolStripButton"] = "ui.docking", ["ToolStripSeparator"] = "ui.docking",
            ["ToolStripLabel"] = "ui.docking", ["ToolStripProgressBar"] = "ui.docking",
            ["FindBar"] = "ui.code",
            ["MarkdownView"] = "markdown", ["HostView"] = "ui.host",
        };

        /// <summary>The properties that a trigger can test besides the ones of an element: the state the library tracks.</summary>
        public static readonly IReadOnlyList<PropertyDef> StateProperties = new PropertyDef[]
        {
            new("Hover", PropertyKind.Bool), new("Pressed", PropertyKind.Bool), new("Focused", PropertyKind.Bool),
        };

        private static ElementDef Define(string tag, ChildMode children, string create, PropertyDef[] own, params EventDef[] events) =>
            new(tag, "UI." + tag, children, create, Common.Concat(own).ToArray(), events);

        private static ElementDef Define(string tag, bool container, string create, PropertyDef[] own, params string[] events) =>
            Define(tag, container ? ChildMode.Elements : ChildMode.None, create, own, events.Select(e => new EventDef(e)).ToArray());

        private static readonly PropertyDef[] StackProperties =
        {
            new("Orientation", PropertyKind.Orientation, "Horizontal"), new("Horizontal", PropertyKind.Bool),
            new("Spacing", PropertyKind.Int), new("Padding", PropertyKind.Int),
        };

        private static readonly PropertyDef[] PanelLook = { new("ShowBorder", PropertyKind.Bool), new("Filled", PropertyKind.Bool) };

        private static readonly string[] ItemParts = { "Item" };

        /// <summary>The events of a TabControl and of the Documents: OnClosing gives back whether the page may close.</summary>
        private static readonly EventDef[] TabEvents =
        {
            new EventDef("OnSelect"),
            new EventDef("OnClosing", new[] { "tab" }) { ArgTypes = new[] { "UI.TabItem" }, Returns = "bool", ReturnDefault = "true" },
            new EventDef("OnClosed", new[] { "tab" }) { ArgTypes = new[] { "UI.TabItem" } },
            new EventDef("OnReorder", new[] { "from", "to" }) { ArgTypes = new[] { "int", "int" } },
        };
        private static readonly string[] DockParts = { "DockManager" };
        private static readonly string[] StripItems = { "ToolStripButton", "ToolStripSeparator", "ToolStripLabel", "ToolStripProgressBar" };
        private static readonly string[] StripParents = { "ToolStrip", "StatusBar" };

        private static readonly PropertyDef[] ListSources =
        {
            new("ItemsSource", PropertyKind.Collection), new("ItemTemplate", PropertyKind.DataTemplateRef),
            new("View", PropertyKind.ViewRef) { Method = "SetView" },
        };

        /// <summary>The attributes of a `&lt;CollectionView&gt;` of the Resources (it is no element of the interface: it has no common properties). `sortBy` and `descending` are set together by `SortBy`.</summary>
        public static readonly ElementDef CollectionViewDef = new("CollectionView", "UI.CollectionView", ChildMode.None, "new UI.CollectionView(undefined)", new PropertyDef[]
        {
            new("Source", PropertyKind.Collection), new("SortBy", PropertyKind.Text, "sortBy"), new("Descending", PropertyKind.Bool),
            new("Filter", PropertyKind.Code), new("Comparer", PropertyKind.Code),
        }, Array.Empty<EventDef>());

        public static readonly IReadOnlyList<ElementDef> Elements = new[]
        {
            Define("Panel", true, "new UI.Panel(0, 0, 100, 100)", PanelLook),
            Define("Stack", true, "new UI.Stack(0, 0, 100, 100)", StackProperties.Concat(PanelLook).ToArray()) with { StyleKey = "StackPanel" },
            Define("StackPanel", true, "new UI.StackPanel(0, 0, -1, -1)", StackProperties.Concat(PanelLook).ToArray()),
            Define("Canvas", true, "new UI.Canvas(0, 0, -1, -1)", PanelLook),
            Define("DockPanel", true, "new UI.DockPanel(0, 0, -1, -1)", PanelLook.Append(new("LastChildFill", PropertyKind.Bool)).ToArray()),
            // the title bar of a window that draws its own (UI.TitleBar: a DockPanel with the buttons of the window)
            Define("TitleBar", ChildMode.Elements, "new UI.TitleBar(0, 0, -1, -1)", PanelLook.Concat(new PropertyDef[]
            {
                new("LastChildFill", PropertyKind.Bool), new("ShowButtons", PropertyKind.Bool), new("ShowMinimize", PropertyKind.Bool), new("ShowMaximize", PropertyKind.Bool),
                new("ButtonWidth", PropertyKind.Int), new("MakeFrameless", PropertyKind.Bool), new("ResizeBorder", PropertyKind.Int),
            }).ToArray(), new[] { new EventDef("OnClose") }),
            Define("WrapPanel", true, "new UI.WrapPanel(0, 0, -1, -1)", PanelLook.Concat(new PropertyDef[] { new("Vertical", PropertyKind.Bool), new("ItemWidth", PropertyKind.Int), new("ItemHeight", PropertyKind.Int) }).ToArray()),
            Define("FlowPanel", true, "new UI.FlowPanel(0, 0, -1, -1)", PanelLook.Append(new("LineSpacing", PropertyKind.Int)).ToArray()),
            Define("Run", false, "new UI.Run(\"\")", new PropertyDef[] { new("Text", PropertyKind.Text), new("Color", PropertyKind.Color) }),
            Define("LineBreak", false, "new UI.LineBreak()", Array.Empty<PropertyDef>()),
            Define("Grid", true, "new UI.Grid(0, 0, -1, -1)", PanelLook.Concat(new PropertyDef[]
            {
                new("Rows", PropertyKind.Text) { Method = "SetRows" }, new("Columns", PropertyKind.Text) { Method = "SetColumns" },
            }).ToArray()),
            Define("Border", ChildMode.Single, "new UI.Border(0, 0, -1, -1)", new PropertyDef[]
            {
                new("Padding", PropertyKind.Thickness), new("Thickness", PropertyKind.Int), new("CornerRadius", PropertyKind.Int),
            }) with { AddCall = "{p}.SetChild({e})" },
            Define("ScrollViewer", ChildMode.Single, "new UI.ScrollViewer(0, 0, -1, -1)", new PropertyDef[]
            {
                Enum("VerticalScrollMode", "UI.ScrollMode", "Disabled", "Auto", "Visible"), Enum("HorizontalScrollMode", "UI.ScrollMode", "Disabled", "Auto", "Visible"),
            }) with { AddCall = "{p}.SetContent({e})" },
            Define("ToolBar", true, "new UI.ToolBar(0, 0, -1, -1)", PanelLook),
            Define("Label", false, "new UI.Label(\"\", 0, 0)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("Color", PropertyKind.Color), new("WordWrap", PropertyKind.Bool),
            }),
            Define("Button", false, "new UI.Button(\"\", 0, 0)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("Icon", PropertyKind.Geometry), new("Image", PropertyKind.Image), new("IconSize", PropertyKind.Int), new("WordWrap", PropertyKind.Bool),
            }, "OnClick"),
            Define("CheckBox", false, "new UI.CheckBox(\"\", 0, 0)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("IsChecked", PropertyKind.Bool),
            }, "OnChange"),
            Define("TextBox", false, "new UI.TextBox(\"\", 0, 0)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("MaxLength", PropertyKind.Int), new("ReadOnly", PropertyKind.Bool), new("UndoLimit", PropertyKind.Int), new("Hint", PropertyKind.Text),
            }, "OnChange", "OnEnter"),
            Define("TextArea", false, "new UI.TextArea(\"\", 0, 0)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("MaxLength", PropertyKind.Int), new("ReadOnly", PropertyKind.Bool), new("WordWrap", PropertyKind.Bool),
                new("AcceptsReturn", PropertyKind.Bool), new("AcceptsTab", PropertyKind.Bool), new("TabSize", PropertyKind.Int), new("UndoLimit", PropertyKind.Int),
            }, "OnChange"),
            Define("AutoSuggestBox", ChildMode.Parts, "new UI.AutoSuggestBox(\"\", 0, 0, 160, 24)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("MaxLength", PropertyKind.Int), new("MaxSuggestions", PropertyKind.Int), new("DisplayMember", PropertyKind.Text),
            }, new[] { new EventDef("OnChange"), new EventDef("OnEnter"), new EventDef("OnChosen") }) with { PartTags = new[] { "Suggestion" } },
            Define("ListBox", ChildMode.Parts, "new UI.ListBox(0, 0, 160, 120)", new PropertyDef[]
            {
                new("DisplayMember", PropertyKind.Text), new("SelectedIndex", PropertyKind.Int),
            }.Concat(ListSources).ToArray(), new[] { new EventDef("OnSelect"), new EventDef("OnActivate") }) with { PartTags = ItemParts },
            Define("ComboBox", ChildMode.Parts, "new UI.ComboBox(0, 0, 140, 24)", new PropertyDef[]
            {
                new("DisplayMember", PropertyKind.Text), new("SelectedIndex", PropertyKind.Int), new("MaxDropDownItems", PropertyKind.Int),
                new("ItemsSource", PropertyKind.Collection),
            }, new[] { new EventDef("OnSelect") }) with { PartTags = ItemParts },
            Define("ListView", ChildMode.Parts, "new UI.ListView(0, 0, 240, 140)", new PropertyDef[]
            {
                new("DisplayMember", PropertyKind.Text), new("SelectedIndex", PropertyKind.Int),
            }.Concat(ListSources).ToArray(), new[] { new EventDef("OnSelect"), new EventDef("OnActivate") }) with { PartTags = new[] { "Column", "Item" } },
            Define("TreeView", ChildMode.Parts, "new UI.TreeView(0, 0, 200, 160)", new PropertyDef[]
            {
                new("Indent", PropertyKind.Int),
            }, new[] { new EventDef("OnSelect"), new EventDef("OnActivate") }) with { PartTags = new[] { "TreeNode" } },
            Define("RadioButtons", ChildMode.Parts, "new UI.RadioButtons(0, 0)", new PropertyDef[]
            {
                new("Header", PropertyKind.Text), new("Horizontal", PropertyKind.Bool), new("Spacing", PropertyKind.Int), new("SelectedIndex", PropertyKind.Int),
            }, new[] { new EventDef("OnChange") }) with { PartTags = ItemParts },
            Define("Slider", false, "new UI.Slider()", new PropertyDef[]
            {
                new("Minimum", PropertyKind.Number), new("Maximum", PropertyKind.Number), new("Value", PropertyKind.Number), new("Step", PropertyKind.Number),
                new("LargeStep", PropertyKind.Number), new("ShowValue", PropertyKind.Bool), new("Decimals", PropertyKind.Int),
            }, "OnChange"),
            Define("Stepper", ChildMode.Parts, "new UI.Stepper(0, 0)", new PropertyDef[]
            {
                new("DisplayMember", PropertyKind.Text), new("SelectedIndex", PropertyKind.Int), new("Wrap", PropertyKind.Bool), new("ItemsSource", PropertyKind.Collection),
            }, new[] { new EventDef("OnChange") }) with { PartTags = ItemParts },
            Define("MenuBar", ChildMode.Parts, "new UI.MenuBar(0, 0, -1, -1)", Array.Empty<PropertyDef>()) with { PartTags = new[] { "Menu" } },
            Define("Separator", false, "new UI.Separator()", Array.Empty<PropertyDef>()),
            Define("Image", false, "new UI.Image(undefined, 0, 0, -1, -1)", new PropertyDef[]
            {
                new("Source", PropertyKind.Image), Enum("Stretch", "UI.Stretch", "None", "Fill", "Uniform", "UniformToFill"),
            }),
            Define("Rectangle", false, "new UI.Rectangle(0, 0, -1, -1)", new PropertyDef[] { new("Fill", PropertyKind.Color), new("Stroke", PropertyKind.Pen) }),
            Define("Ellipse", false, "new UI.Ellipse(0, 0, -1, -1)", new PropertyDef[] { new("Fill", PropertyKind.Color), new("Stroke", PropertyKind.Pen) }),
            Define("Line", false, "new UI.Line(0, 0, 0, 0)", new PropertyDef[]
            {
                new("X1", PropertyKind.Int), new("Y1", PropertyKind.Int), new("X2", PropertyKind.Int), new("Y2", PropertyKind.Int), new("Stroke", PropertyKind.Pen),
            }),
            Define("Path", false, "new UI.Path(undefined, 0, 0)", new PropertyDef[]
            {
                new("Data", PropertyKind.Text) { Method = "SetData" }, new("Fill", PropertyKind.Color), new("Stroke", PropertyKind.Pen),
            }),
            Define("DrawingCanvas", ChildMode.None, "new UI.DrawingCanvas(0, 0, 200, 150)", new PropertyDef[] { new("Continuous", PropertyKind.Bool) },
                new[]
                {
                    new EventDef("OnPaint", new[] { "canvas" }) { ArgTypes = new[] { "UI.DrawingCanvas" } },
                    new EventDef("OnMouseDown", new[] { "x", "y", "button" }) { ArgTypes = new[] { "int", "int", "int" } },
                    new EventDef("OnMouseMove", new[] { "x", "y" }) { ArgTypes = new[] { "int", "int" } },
                    new EventDef("OnMouseUp", new[] { "x", "y", "button" }) { ArgTypes = new[] { "int", "int", "int" } },
                }),

            // ---- the workbench (docs/ui/workbench.md) ----
            Define("ProgressBar", ChildMode.None, "new UI.ProgressBar(0.0, 0, 0, -1, -1)", new PropertyDef[]
            {
                new("Minimum", PropertyKind.Number), new("Maximum", PropertyKind.Number), new("Value", PropertyKind.Number), new("IsIndeterminate", PropertyKind.Bool),
                new("ShowText", PropertyKind.Bool), new("IndeterminateWidth", PropertyKind.Int), new("Speed", PropertyKind.Int),
            }),
            Define("SplitPanel", ChildMode.Elements, "new UI.SplitPanel(true, 0, 0, -1, -1)", new PropertyDef[]
            {
                new("Orientation", PropertyKind.Orientation, "Horizontal"), new("Horizontal", PropertyKind.Bool), new("MinFirst", PropertyKind.Int), new("MinSecond", PropertyKind.Int),
                new("Position", PropertyKind.Int), new("Ratio", PropertyKind.Number), new("KeepRatio", PropertyKind.Bool), new("SplitterSize", PropertyKind.Int),
            }, new EventDef("OnSplitterMoved")) with { MaxChildren = 2 },
            Define("TabControl", ChildMode.Parts, "new UI.TabControl(0, 0, -1, -1)", new PropertyDef[]
            {
                new("SelectedIndex", PropertyKind.Int), new("AllowReorder", PropertyKind.Bool), new("Shortcuts", PropertyKind.Bool), new("MostRecentOrder", PropertyKind.Bool),
                new("ShowBorder", PropertyKind.Bool), new("MaxTabWidth", PropertyKind.Int),
            }, TabEvents) with { PartTags = new[] { "TabItem" } },
            Define("PropertyGrid", ChildMode.None, "new UI.PropertyGrid(0, 0, -1, -1)", new PropertyDef[]
            {
                new("NameWidth", PropertyKind.Int), new("Categorized", PropertyKind.Bool), new("SelectedObject", PropertyKind.Collection),
            }, new EventDef("OnChanged", new[] { "item" }) { ArgTypes = new[] { "UI.PropertyItem" } }),
            Define("DataGrid", ChildMode.Parts, "new UI.DataGrid(0, 0, -1, -1)", new PropertyDef[]
            {
                new("SelectedIndex", PropertyKind.Int), new("RowHeight", PropertyKind.Int), new("ItemsSource", PropertyKind.Collection),
            }, new[]
            {
                new EventDef("OnSelect"),
                new EventDef("OnCellEdited", new[] { "row", "column" }) { ArgTypes = new[] { "any", "UI.DataGridColumn" } },
                new EventDef("OnCommit", new[] { "row", "column", "value" }) { ArgTypes = new[] { "any", "UI.DataGridColumn", "any" }, Returns = "bool", ReturnDefault = "true" },
                new EventDef("OnSort", new[] { "column", "descending" }) { ArgTypes = new[] { "UI.DataGridColumn", "bool" } },
            }) with { PartTags = new[] { "DataGridColumn" } },
            // ---- the docking (docs/ui/docking.md) ----
            Define("DockManager", ChildMode.Parts, "new UI.Docking.DockManager(0, 0, -1, -1)", new PropertyDef[]
            {
                new("LeftSize", PropertyKind.Int, "leftSize"), new("TopSize", PropertyKind.Int, "topSize"), new("RightSize", PropertyKind.Int, "rightSize"),
                new("BottomSize", PropertyKind.Int, "bottomSize"), new("SeparateWindows", PropertyKind.Bool),
            }) with { Class = "UI.Docking.DockManager", PartTags = new[] { "ToolWindow", "Documents", "ToolStrip", "StatusBar" } },
            // the code editor of the package ui.code (generated code imports it, see ElementImports)
            Define("CodeEditor", ChildMode.None, "new UI.Code.CodeEditor(\"\", 0, 0, -1, -1)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("Language", PropertyKind.Text), new("ReadOnly", PropertyKind.Bool), new("ShowLineNumbers", PropertyKind.Bool),
                new("ShowMarkers", PropertyKind.Bool), new("ShowFolding", PropertyKind.Bool), new("TabSize", PropertyKind.Int), new("InsertSpaces", PropertyKind.Bool),
                new("AutoIndent", PropertyKind.Bool), new("AutoComplete", PropertyKind.Bool), new("HighlightCurrentLine", PropertyKind.Bool),
                new("MatchBrackets", PropertyKind.Bool), new("HoverDelay", PropertyKind.Int),
                new("WordWrap", PropertyKind.Bool), new("WrapColumn", PropertyKind.Int), new("FindBar", PropertyKind.Code),
            },
                new[]
                {
                    new EventDef("OnChange"), new EventDef("OnCaret"),
                    new EventDef("OnCompletion", new[] { "offset" }) { ArgTypes = new[] { "int" } },
                    new EventDef("OnHover", new[] { "offset", "line", "column" }) { ArgTypes = new[] { "int", "int", "int" } },
                    new EventDef("OnSignatureHelp", new[] { "offset" }) { ArgTypes = new[] { "int" } },
                    new EventDef("OnCtrlClick", new[] { "offset" }) { ArgTypes = new[] { "int" } },
                }) with { Class = "UI.Code.CodeEditor" },

            // the find bar of ui.code: Target="{Expr this.code}" - the editor it searches in
            Define("FindBar", ChildMode.None, "new UI.Code.FindBar()", new PropertyDef[]
            {
                new("Target", PropertyKind.Code), new("MatchCase", PropertyKind.Bool), new("WholeWord", PropertyKind.Bool), new("UseRegex", PropertyKind.Bool),
            },
                new[] { new EventDef("OnClose") }) with { Class = "UI.Code.FindBar" },

            // the document view of the package markdown (docs/ui/markdown.md)
            Define("MarkdownView", ChildMode.None, "new Markdown.MarkdownView(\"\", 0, 0, -1, -1)", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("BasePath", PropertyKind.Text), new("Padding", PropertyKind.Int), new("HighlightCode", PropertyKind.Bool),
            },
                new[] { new EventDef("OnLink", new[] { "url" }) { ArgTypes = new[] { "string" } } }) with { Class = "Markdown.MarkdownView" },

            // the view of a program in another process of the package ui.host (docs/ui/host.md)
            Define("HostView", ChildMode.None, "new UI.Host.HostView(0, 0, -1, -1)", new PropertyDef[]
            {
                new("Program", PropertyKind.Text), new("Arguments", PropertyKind.Text), new("WorkingDirectory", PropertyKind.Text), new("AutoStart", PropertyKind.Bool),
            },
                new[]
                {
                    new EventDef("OnMessage", new[] { "line" }) { ArgTypes = new[] { "string" } },
                    new EventDef("OnExited", new[] { "code" }) { ArgTypes = new[] { "int" } },
                }) with { Class = "UI.Host.HostView" },

            // ---- parts: what the containers above contain (no common properties, no style) ----
            new ElementDef("Item", "", ChildMode.None, "", new PropertyDef[] { new("Text", PropertyKind.Text) { Default = "\"\"" } }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "ListBox", "ListView", "RadioButtons", "ComboBox", "Stepper" }, AddCall = "{p}.Add({Text})",
            },
            new ElementDef("Suggestion", "", ChildMode.None, "", new PropertyDef[] { new("Text", PropertyKind.Text) { Default = "\"\"" } }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "AutoSuggestBox" }, AddCall = "{p}.AddSuggestion({Text})",
            },
            new ElementDef("Column", "", ChildMode.None, "", new PropertyDef[]
            {
                new("Header", PropertyKind.Text) { Default = "\"\"" }, new("Member", PropertyKind.Text) { Default = "\"\"" }, new("Width", PropertyKind.Int) { Default = "100" },
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "ListView" }, AddCall = "{p}.AddColumn({Header}, {Member}, {Width})",
            },
            new ElementDef("TreeNode", "UI.TreeNode", ChildMode.Parts, "new UI.TreeNode(\"\")", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("Expanded", PropertyKind.Bool),
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "TreeView", "TreeNode" }, PartTags = new[] { "TreeNode" },
                AddCalls = new Dictionary<string, string> { ["TreeView"] = "{p}.AddNode({e})", ["TreeNode"] = "{p}.Add({e})" },
            },
            new ElementDef("Menu", "UI.MenuItem", ChildMode.Parts, "new UI.MenuItem(\"\")", new PropertyDef[]
            {
                new("Header", PropertyKind.Text), new("Enabled", PropertyKind.Bool),
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "MenuBar" }, PartTags = new[] { "MenuItem", "MenuSeparator" },
            },
            new ElementDef("MenuItem", "UI.MenuItem", ChildMode.Parts, "new UI.MenuItem(\"\")", new PropertyDef[]
            {
                new("Header", PropertyKind.Text), new("Shortcut", PropertyKind.Text), new("Icon", PropertyKind.Geometry), new("Checkable", PropertyKind.Bool), new("IsChecked", PropertyKind.Bool), new("Enabled", PropertyKind.Bool),
            }, new[] { new EventDef("OnClick") })
            {
                PartOf = new[] { "Menu", "MenuItem", "ContextMenu" }, PartTags = new[] { "MenuItem", "MenuSeparator" },
            },
            new ElementDef("MenuSeparator", "", ChildMode.None, "", Array.Empty<PropertyDef>(), Array.Empty<EventDef>())
            {
                PartOf = new[] { "Menu", "MenuItem", "ContextMenu" }, AddCall = "{p}.Add(UI.MenuItem.Separator())",
            },
            // the context menu of an element (any element that is no part, whatever it contains otherwise): PartOf "*"
            new ElementDef("ContextMenu", "UI.MenuItem", ChildMode.Parts, "new UI.MenuItem(\"\")", Array.Empty<PropertyDef>(), Array.Empty<EventDef>())
            {
                PartOf = new[] { AnyElement }, PartTags = new[] { "MenuItem", "MenuSeparator" }, AddCall = "{p}.SetContextMenu({e})",
            },
            // a part with one element inside: AddCall adds that element to the part, AddCalls the part to its container
            new ElementDef("TabItem", "UI.TabItem", ChildMode.Single, "new UI.TabItem(\"\")", new PropertyDef[]
            {
                new("Header", PropertyKind.Text), new("ToolTip", PropertyKind.Text), new("CanClose", PropertyKind.Bool), new("IsDirty", PropertyKind.Bool),
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "TabControl" }, AddCall = "{p}.SetContent({e})", AddCalls = new Dictionary<string, string> { ["TabControl"] = "{p}.Add({e})" },
            },
            new ElementDef("DataGridColumn", "UI.DataGridColumn", ChildMode.None, "new UI.DataGridColumn(\"\")", new PropertyDef[]
            {
                new("Header", PropertyKind.Text), new("Member", PropertyKind.Text), new("Width", PropertyKind.Int), new("MinWidth", PropertyKind.Int),
                new("ReadOnly", PropertyKind.Bool), new("Sortable", PropertyKind.Bool), Enum("Type", "UI.ColumnKind", "Auto", "Text", "Number", "Integer", "Bool") with { Field = "Kind" },
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "DataGrid" }, AddCalls = new Dictionary<string, string> { ["DataGrid"] = "{p}.InsertColumn({e})" },
            },
            new ElementDef("ToolWindow", "UI.Docking.ToolWindow", ChildMode.Single, "new UI.Docking.ToolWindow(\"\")", new PropertyDef[]
            {
                new("Title", PropertyKind.Text, "title"), new("Icon", PropertyKind.Geometry), Enum("Side", "UI.Dock", "Left", "Top", "Right", "Bottom") with { Field = "DockSide" },
                new("Group", PropertyKind.Text), new("Floating", PropertyKind.Bool), new("Hidden", PropertyKind.Bool), new("CanClose", PropertyKind.Bool, "canClose"),
                new("CanFloat", PropertyKind.Bool, "canFloat"), new("FloatX", PropertyKind.Int, "floatX"), new("FloatY", PropertyKind.Int, "floatY"),
                new("FloatWidth", PropertyKind.Int, "floatWidth"), new("FloatHeight", PropertyKind.Int, "floatHeight"),
            }, new[] { new EventDef("OnClose") { Field = "onClose" } })
            {
                PartOf = DockParts, AddCall = "{p}.SetContent({e})", AddCalls = new Dictionary<string, string> { ["DockManager"] = "{p}.Place({e})" },
            },
            new ElementDef("Documents", "UI.Docking.DocumentArea", ChildMode.Parts, "new UI.Docking.DocumentArea(0, 0, -1, -1)", new PropertyDef[]
            {
                new("EmptyText", PropertyKind.Text), new("Horizontal", PropertyKind.Bool), new("Shortcuts", PropertyKind.Bool),
            }, TabEvents)
            {
                PartOf = DockParts, PartTags = new[] { "Document" }, AddCalls = new Dictionary<string, string> { ["DockManager"] = "{p}.SetContent({e})" },
            },
            new ElementDef("Document", "UI.Docking.Document", ChildMode.Single, "new UI.Docking.Document(\"\")", new PropertyDef[]
            {
                new("Title", PropertyKind.Text), new("Path", PropertyKind.Text), new("ToolTip", PropertyKind.Text), new("IsDirty", PropertyKind.Bool),
                new("CanClose", PropertyKind.Bool), new("Group", PropertyKind.Int),
            }, Array.Empty<EventDef>())
            {
                PartOf = new[] { "Documents" }, AddCall = "{p}.SetContent({e})", AddCalls = new Dictionary<string, string> { ["Documents"] = "{p}.Open({e})" },
            },
            new ElementDef("ToolStrip", "UI.Docking.ToolStrip", ChildMode.Parts, "new UI.Docking.ToolStrip(\"\")", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), Enum("Side", "UI.Dock", "Left", "Top", "Right", "Bottom") with { Field = "DockSide" }, new("Row", PropertyKind.Int, "row"),
                new("ShowGrip", PropertyKind.Bool, "showGrip"), new("CanOverflow", PropertyKind.Bool, "canOverflow"),
            }, Array.Empty<EventDef>())
            {
                PartOf = DockParts, PartTags = StripItems, AddCalls = new Dictionary<string, string> { ["DockManager"] = "{p}.PlaceStrip({e})" },
            },
            new ElementDef("StatusBar", "UI.Docking.StatusBar", ChildMode.Parts, "new UI.Docking.StatusBar()", Array.Empty<PropertyDef>(), Array.Empty<EventDef>())
            {
                PartOf = DockParts, PartTags = StripItems, AddCalls = new Dictionary<string, string> { ["DockManager"] = "{p}.SetStatusBar({e})" },
            },
            new ElementDef("ToolStripButton", "UI.Docking.ToolStripButton", ChildMode.None, "new UI.Docking.ToolStripButton(\"\")", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("ToolTip", PropertyKind.Text), new("Icon", PropertyKind.Geometry), new("Checkable", PropertyKind.Bool),
                new("IsChecked", PropertyKind.Bool), new("ShowText", PropertyKind.Bool, "showText"), new("Spring", PropertyKind.Bool, "spring"), new("Enabled", PropertyKind.Bool),
            }, new[] { new EventDef("OnClick") })
            {
                PartOf = StripParents,
            },
            new ElementDef("ToolStripSeparator", "UI.Docking.ToolStripSeparator", ChildMode.None, "new UI.Docking.ToolStripSeparator()", Array.Empty<PropertyDef>(), Array.Empty<EventDef>())
            {
                PartOf = StripParents,
            },
            new ElementDef("ToolStripLabel", "UI.Docking.ToolStripLabel", ChildMode.None, "new UI.Docking.ToolStripLabel(\"\")", new PropertyDef[]
            {
                new("Text", PropertyKind.Text), new("ToolTip", PropertyKind.Text), new("Spring", PropertyKind.Bool, "spring"),
            }, Array.Empty<EventDef>())
            {
                PartOf = StripParents,
            },
            new ElementDef("ToolStripProgressBar", "UI.Docking.ToolStripProgressBar", ChildMode.None, "new UI.Docking.ToolStripProgressBar(100)", new PropertyDef[]
            {
                new("Value", PropertyKind.Int, "value"), new("Maximum", PropertyKind.Int, "maximum"), new("Width", PropertyKind.Int),
            }, Array.Empty<EventDef>())
            {
                PartOf = StripParents,
            },
        };

        /// <summary>PartOf of a part that may stand in any element that is no part itself (the context menu).</summary>
        public const string AnyElement = "*";

        /// <summary>Is the tag the context menu of an element?</summary>
        public static bool IsContextMenu(string tag) => string.Equals(tag, "ContextMenu", StringComparison.OrdinalIgnoreCase);

        public static ElementDef? Find(string tag) =>
            Elements.FirstOrDefault(e => string.Equals(e.Tag, tag, StringComparison.OrdinalIgnoreCase));

        /// <summary>The element a style or template can name as its target: a tag of the schema (not a part), or `Element` (the properties all elements share).</summary>
        public static ElementDef? FindTarget(string tag) =>
            string.Equals(tag, "Element", StringComparison.OrdinalIgnoreCase)
                ? new ElementDef("Element", "UI.Element", ChildMode.None, "", Common, Array.Empty<EventDef>()) { StyleKey = "Element" }
                : Find(tag) is { IsPart: false } def ? def : null;

        /// <summary>The converters of the library `ui` that a binding can name without declaring them: key to class.</summary>
        /// <summary>The ready-made symbols of `UI.Icons` (Button.icon).</summary>
        public static readonly string[] IconNames = { "Up", "Down", "Back", "Forward", "Home", "Folder", "File", "Close", "Check", "Add" };

        public static readonly IReadOnlyDictionary<string, string> BuiltInConverters = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["Not"] = "UI.NotConverter",
            ["IsEmpty"] = "UI.IsEmptyConverter",
            ["NotEmpty"] = "UI.NotEmptyConverter",
            ["Text"] = "UI.TextConverter",
        };

        /// <summary>The prefix of the attributes of `<Window>` that set a property of its UI root (the field `UIRoot`, a `UI.Root`): `UIRoot.WindowBackdrop="Acrylic"`.</summary>
        public const string RootPrefix = "UIRoot.";

        /// <summary>The properties of the UI root of a window that the markup can set on `<Window>` (with <see cref="RootPrefix"/>; the field is the name without it):
        /// the material of the window, its background, and the look the root otherwise takes from the system.</summary>
        public static readonly IReadOnlyList<PropertyDef> RootProperties = new PropertyDef[]
        {
            new PropertyDef(RootPrefix + "WindowBackdrop", PropertyKind.Enum, "WindowBackdrop") { EnumType = "Backdrop", Choices = new[] { "None", "Mica", "Acrylic", "Blur", "Transparent" } },
            new PropertyDef(RootPrefix + "StartupPosition", PropertyKind.Enum, "StartupPosition") { EnumType = "StartupPosition", Choices = new[] { "Default", "ParentCenter", "ScreenCenter", "Minimized", "Maximized" } },
            new(RootPrefix + "WindowBackground", PropertyKind.Color, "WindowBackground"),
            new(RootPrefix + "Dark", PropertyKind.Bool, "Dark"),
            new(RootPrefix + "Accent", PropertyKind.Int, "Accent"),
            new(RootPrefix + "Glass", PropertyKind.Bool, "Glass"),
            new(RootPrefix + "Transparency", PropertyKind.Bool, "Transparency"),
        };

        /// <summary>The property of the UI root that an attribute of `<Window>` names (`UIRoot.WindowBackdrop`), or null.</summary>
        public static PropertyDef? RootProperty(string attribute) =>
            RootProperties.FirstOrDefault(p => string.Equals(p.Name, attribute, StringComparison.OrdinalIgnoreCase));

        /// <summary>The names the generated class uses itself; a named element must not take them.</summary>
        public static readonly IReadOnlySet<string> ReservedNames = new HashSet<string>
        {
            "framebuffer", "window", "UIRoot", "view", "dataContext", "SetDataContext", "Run", "Show", "ShowMessage", "OnTick", "Attach", "Open",
        };

        private static readonly Regex Identifier = new("^[A-Za-z_][A-Za-z0-9_]*$", RegexOptions.Compiled);
        private static readonly Regex DottedName = new(@"^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$", RegexOptions.Compiled);

        public static bool IsIdentifier(string text) => Identifier.IsMatch(text);

        /// <summary>A key or a domain of I18n: letters, digits, '.', '-', '_' (docs/i18n/README.md).</summary>
        public static bool IsTextKey(string text)
        {
            if (text.Length == 0) return false;
            foreach (char ch in text)
                if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_')) return false;
            return true;
        }

        /// <summary>The names the markup had before its attributes were written in PascalCase and got clearer names: old name to new.</summary>
        public static readonly IReadOnlyDictionary<string, string> RenamedAttributes = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
        {
            ["x"] = "Left", ["y"] = "Top", ["halign"] = "HorizontalAlign", ["valign"] = "VerticalAlign", ["vmode"] = "VerticalScrollMode", ["hmode"] = "HorizontalScrollMode",
        };

        /// <summary>A state property a trigger can test (`Hover`, `Pressed`, `Focused`; any case).</summary>
        public static PropertyDef? StateProperty(string? name) => StateProperties.FirstOrDefault(p => string.Equals(p.Name, name, StringComparison.OrdinalIgnoreCase));

        /// <summary>A name that may be dotted (`UI.NotConverter`, `Colors.Red`).</summary>
        public static bool IsDottedName(string text) => DottedName.IsMatch(text);
    }
}
