using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Dock.Model.Avalonia.Json;
using Dock.Model.Controls;
using Dock.Model.Core;
using fire.Tooling;
using fire.Projects;
using DockDocument = Dock.Model.Avalonia.Controls.Document;
using DockTool = Dock.Model.Avalonia.Controls.Tool;

namespace fire.Editor
{
    /// <summary>The main window of the editor: SEVERAL documents in tabs (Dock.Avalonia document area) - fire scripts (ScriptEditorControl),
    /// Markdown documents (MarkdownEditorControl) and packet traces next to each other, each in a tab of its own.
    ///
    /// All functions (run/debug, breakpoints, error list, build settings, save, status bar) act on the ACTIVE document only; likewise only the text of the active script
    /// belongs to the sources of the compiler - to translate several files together, include them with #include (relative paths refer to the folder of the active file).
    ///
    /// This window is only the ORCHESTRATION (file menu, run, hotkeys, output window); the controls (ScriptEditorControl, MarkdownEditorControl, the debugger panels)
    /// know neither each other nor DebugSession/compiling. It is split into several files: layout and documents (this one), run/debug (MainWindow.Run.cs),
    /// files (MainWindow.Files.cs), build and settings (MainWindow.Build.cs).</summary>
    public partial class MainWindow : Window
    {
        private readonly DebugSession _session = new();
        private readonly EditorDeviceService _devices = new();
        private readonly DebuggerPanels _debugger;

        private readonly OutputPanelControl _output = new();
        private readonly BuildLogPanelControl _buildLog = new();
        private readonly ErrorListPanelControl _errorList = new();
        private readonly ThreadsPanelControl _threadsPanel = new();
        private readonly ScopePanelControl _scopePanel = new();
        private readonly StackPanelControl _stackPanel = new();
        private readonly DevicesPanelControl _devicesPanel = new();
        private readonly SolutionExplorerControl _solutionPanel = new();
        private readonly PropertiesPanelControl _propertiesPanel = new();
        private readonly RuntimePanelControl _runtimePanel = new();

        private AssemblyInfo _scriptAssemblyInfo = new();

        // The documents (tabs) and the layout of the docking areas.
        private readonly SparkFactory _factory;
        private readonly Dictionary<string, DockTool> _tools = new();
        private string _defaultLayout = "";
        private bool _layoutLoaded;

        private static readonly Dictionary<string, string> PanelTitles = new()
        {
            ["output"] = "Output", ["buildlog"] = "Build Log", ["errors"] = "Error List", ["threads"] = "Threads", ["scope"] = "Scope", ["stack"] = "Stack", ["devices"] = "Devices", ["solution"] = "Solution Explorer", ["git"] = "Git", ["tests"] = "Test Explorer", ["todo"] = "Todo", ["properties"] = "Properties",
            ["toolbox"] = "Toolbox", ["runtime"] = "Runtime",
        };

        /// <summary>What kind of document a tab holds.</summary>
        private enum DocumentKind
        {
            /// <summary>A fire script.</summary>
            Script,
            /// <summary>A Markdown document.</summary>
            Markdown,
            /// <summary>A packet trace (recorded live or loaded from a .fplog file).</summary>
            PacketLog,
            /// <summary>The markup of a user interface (.fxml, docs/ui/markup.md) with its design view.</summary>
            UiMarkup,
            /// <summary>A text file that is no fire code: the C++ of natives, notes, data.</summary>
            Text,
            /// <summary>A picture (a resource of a project), to look at.</summary>
            Image,
            /// <summary>A picture in the pixel editor (palette of 256 colours or true colour).</summary>
            Pixel,
            /// <summary>Any file as bytes in the hex editor.</summary>
            Hex,
            /// <summary>The schematic of a circuit (.biscuit, docs/circuits/README.md), edited and simulated live.</summary>
            Circuit,
            /// <summary>A model of blocks (.fblocks, docs/graphics/models.md) in the block editor.</summary>
            Blocks,
            /// <summary>A model of corners and faces (.fmesh, docs/graphics/models.md) in the CAD editor.</summary>
            Mesh,
            /// <summary>A data model (.fdata, docs/data/designer.md) in the data designer.</summary>
            DataModel,
            /// <summary>The statistics of a native build (.stats.json, BuildStatsViewerControl), to look at.</summary>
            BuildStats,
            /// <summary>The profile of a run (ProfileViewerControl), to look at.</summary>
            Profile,
            /// <summary>The Repository view of git (GitRepositoryView): branches, the commit graph, rebase, reset, ... (docs/tools/git.md).</summary>
            GitRepository,
        }

        /// <summary>An open tab. `Layout` is the docking element that shows the view (the view - the editor control - stays the same when the layout is rebuilt).</summary>
        private sealed class OpenDocument
        {
            public required string Id { get; init; }
            public required IDocumentView View { get; init; }
            public required DocumentKind Kind { get; init; }
            public required int Number { get; init; }

            /// <summary>Name as long as there is no file (instead of "Untitled N"), e.g. "Packets serial:COM3".</summary>
            public string? UntitledName { get; init; }
            public DockDocument Layout { get; set; } = null!;

            /// <summary>Files shown in this tab by following links in a read-only Markdown document (back/forward with Alt+Left/Right).</summary>
            public List<string> History { get; } = new();
            public int HistoryIndex { get; set; }

            public bool IsMarkdown => Kind == DocumentKind.Markdown;
            public ScriptEditorControl? Script => View as ScriptEditorControl;
            public MarkdownEditorControl? Markdown => View as MarkdownEditorControl;
            public PacketTraceControl? Trace => View as PacketTraceControl;
            public MarkupEditorControl? Design => View as MarkupEditorControl;

            /// <summary>The file was deleted on disk (a git command, another program): the tab says so until it is saved or the file comes back.</summary>
            public bool DeletedOnDisk { get; set; }

            /// <summary>File name or "Untitled N" (Markdown: with .md).</summary>
            public string DisplayName => View.FilePath != null
                ? Path.GetFileName(View.FilePath)
                : UntitledName ?? (IsMarkdown ? $"Untitled {Number}.md" : $"Untitled {Number}");
        }

        private readonly List<OpenDocument> _documents = new();
        private int _documentCounter;

        // The document that was active last - the source of "the current document" (see ActiveDocument).
        private OpenDocument? _active;

        // The documents whose unsaved changes were already asked about (closing them goes through).
        private readonly HashSet<OpenDocument> _closeApproved = new();

        private OpenDocument? ActiveDocument
        {
            get
            {
                if (_active != null && _documents.Contains(_active)) return _active;
                var selected = DocumentDock?.ActiveDockable;
                return _documents.FirstOrDefault(d => ReferenceEquals(d.Layout, selected)) ?? _documents.FirstOrDefault();
            }
        }

        /// <summary>The active document, if it is a fire script.</summary>
        private ScriptEditorControl? ActiveScript => ActiveDocument?.Script;

        private static readonly HashSet<string> ImageExtensions = new() { ".png", ".bmp", ".gif", ".jpg", ".jpeg" };
        private static readonly HashSet<string> TextExtensions = new() { ".txt", ".json", ".xml", ".csv", ".ini", ".cfg", ".yaml", ".yml", ".html", ".htm", ".css", ".js", ".log", ".tsv", ".toml", ".cmake", ".mk", ".sh", ".bat", ".cs" };

        private static readonly HashSet<string> ScriptExtensions = new() { ".fire", ".script", ".fi", ".fic", "" };

        /// <summary>Does the file start with bytes that no text has (a zero byte in the first 8 KB)? A file that cannot be read is not binary (opening it reports the problem).</summary>
        private static bool LooksBinary(string path)
        {
            try
            {
                using var stream = File.OpenRead(path);
                var buffer = new byte[8192];
                int n = stream.Read(buffer, 0, buffer.Length);
                return buffer.AsSpan(0, n).Contains((byte)0);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { return false; }
        }

        private static DocumentKind KindOfPath(string path)
        {
            if (path.EndsWith(".stats.json", StringComparison.OrdinalIgnoreCase)) return DocumentKind.BuildStats;
            string ext = Path.GetExtension(path).ToLowerInvariant();
            if (ext is ".md" or ".xmd" or ".markdown" or ".mdown") return DocumentKind.Markdown;   // .xmd: a canvas (docs/tools/notes.md)
            if (ext == fire.Device.Manager.DeviceManager.PacketLog.FileExtension) return DocumentKind.PacketLog;
            if (ext == ".fxml") return DocumentKind.UiMarkup;
            if (ext == ".biscuit") return DocumentKind.Circuit;
            if (ext == fire.Tooling.BlockModel.Extension) return DocumentKind.Blocks;
            if (ext == fire.Tooling.MeshModel.Extension) return DocumentKind.Mesh;
            if (ext == ".fdata") return DocumentKind.DataModel;
            if (ImageExtensions.Contains(ext)) return DocumentKind.Image;
            if (TextExtensions.Contains(ext) || CppHighlighter.IsCppFile(path)) return DocumentKind.Text;
            if (!ScriptExtensions.Contains(ext) && LooksBinary(path)) return DocumentKind.Hex;   // data that is no text: bytes
            if (!ScriptExtensions.Contains(ext) && LiveDiagnostics.IsGeneratorInput(path)) return DocumentKind.Text;   // (a package generator's input, `.fsm`: not fire)
            return DocumentKind.Script;
        }

        /// <summary>A file whose extension is no script's that a diagnostic names (a package generator's input the project check has not listed yet): opened as text.</summary>
        private static bool OpensAsTextFromDiagnostic(string path) => KindOfPath(path) == DocumentKind.Script && !ScriptExtensions.Contains(Path.GetExtension(path).ToLowerInvariant());

        public MainWindow()
        {
            InitializeComponent();
            EditorTiming.StartWatchdog();
            fire.Projects.PackageStore.RecheckInterval = TimeSpan.FromSeconds(1);   // (the analyses ask the store for every #import: the package folders are looked at once a second)
            Opened += (_, _) =>
            {
                UpdateRunButtons();   // (Stop is grey while nothing runs)
                tbBuildStats.IsChecked = _settings.BuildStats;
                tbProfile.IsChecked = _settings.Profile;
                ShowQuickBuild();
            };
            // our caption buttons (see SparkDecorations in MainWindow.axaml): set explicitly, since the decorations do not see Window.Resources
            WindowDecorationsTheme = (Avalonia.Styling.ControlTheme)Resources["SparkDecorations"]!;

            _factory = new SparkFactory(
                new()
                {
                    ("output", PanelTitles["output"], _output),
                    ("buildlog", PanelTitles["buildlog"], _buildLog),
                    ("errors", PanelTitles["errors"], _errorList),
                    ("threads", PanelTitles["threads"], _threadsPanel),
                    ("scope", PanelTitles["scope"], _scopePanel),
                    ("stack", PanelTitles["stack"], _stackPanel),
                },
                new() { ("solution", PanelTitles["solution"], _solutionPanel), ("git", PanelTitles["git"], _gitPanel), ("tests", PanelTitles["tests"], _testExplorer), ("todo", PanelTitles["todo"], _todoPanel), ("devices", PanelTitles["devices"], _devicesPanel) },
                new() { ("properties", PanelTitles["properties"], _propertiesPanel), ("runtime", PanelTitles["runtime"], _runtimePanel) },
                new() { ("toolbox", PanelTitles["toolbox"], _toolboxPanel) });
            var layout = _factory.CreateLayout();
            _factory.InitLayout(layout);
            DockHost.Factory = _factory;
            DockHost.Layout = layout;
            CollectTools();
            HookFactory();
            // (the Runtime panel shows itself while a program runs: hidden until then - MainWindow.Run.cs UpdateRuntimePanel)
            if (_tools.TryGetValue("runtime", out var runtimeTool)) _factory.HideDockable(runtimeTool);

            _strips = new ToolStripManager(this, DockArea, DockHint, trayTop, trayBottom, trayLeft, trayRight);
            _strips.Adopt();
            BuildToolbarsMenu();
            BuildLanguageHelpMenu();
            _defaultStrips = _strips.Save();

            RegisterToolchainPrompts();
            Opened += (_, _) => OnFirstShown();
            InitCircuitUi();

            // The hotkeys: a handler that sees the key BEFORE the controls (tunnelling) and also when a control already handled it, so that F5/F10 reach us wherever the focus is.
            AddHandler(KeyDownEvent, Window_KeyDown, RoutingStrategies.Tunnel, handledEventsToo: true);
            // The mouse back/forward buttons navigate like Alt+Left/Right in read-only Markdown tabs.
            AddHandler(PointerPressedEvent, (_, e) =>
            {
                if (ActiveDocument is not { Markdown.IsReadOnly: true } d) return;
                var props = e.GetCurrentPoint(this).Properties;
                if (props.IsXButton1Pressed) { NavigateHistory(d, -1); e.Handled = true; }
                else if (props.IsXButton2Pressed) { NavigateHistory(d, +1); e.Handled = true; }
            }, RoutingStrategies.Tunnel);
            AddHandler(DragDrop.DragOverEvent, Window_DragOver);
            AddHandler(DragDrop.DropEvent, Window_Drop);

            InitProjects();
            InitGit();
            InitGitPanel();
            InitGitStatus();
            InitReload();
            InitTests();
            InitNotes();

            _debugger = new DebuggerPanels(_threadsPanel, _scopePanel, _stackPanel);
            _debugger.AttachSession(_session);
            _debugger.ThreadSelected += OnThreadSelected;
            _debugger.StatusMessage += UpdateStatus;

            // The shared DeviceManager of the editor: all scripts use it together (see EditorDeviceService).
            _session.DeviceManager = _devices.Manager;
            _devicesPanel.Attach(_devices);
            _devicesPanel.StatusMessage += UpdateStatus;
            _devicesPanel.OpenTraceRequested += OpenTrace;
            _devicesPanel.OpenTerminalRequested += OpenTerminal;
            _devices.Manager.DevicesChanged += () => Dispatcher.UIThread.Post(RefreshDefaultDeviceCombo);
            _devices.Manager.DefaultChanged += () => Dispatcher.UIThread.Post(RefreshDefaultDeviceCombo);
            mnuLoopback.IsChecked = _devices.LoopbackEnabled;
            RefreshDefaultDeviceCombo();

            _errorList.CountChanged += (errors, warnings) =>
            {
                if (_tools.TryGetValue("errors", out var tool))
                    tool.Title = errors == 0 && warnings == 0 ? PanelTitles["errors"] : warnings == 0 ? $"{PanelTitles["errors"]} ({errors})" : $"{PanelTitles["errors"]} ({errors}, {warnings} warning{(warnings == 1 ? "" : "s")})";
                // (the status bar, too: the tab of the list is often behind the output)
                ErrorsText.IsVisible = errors > 0 || warnings > 0;
                ErrorsText.Text = $"\u2716 {errors}   \u26A0 {warnings}";
                ErrorsText.Foreground = errors > 0 ? EditorTheme.ErrorMark : warnings > 0 ? EditorTheme.WarningMark : EditorTheme.TextDim;
            };
            ErrorsText.PointerPressed += (_, _) => RevealTool("errors");
            _errorList.ItemActivated += item => ShowLocation(item.Path, item.File, item.Line);
            _buildLog.LocationActivated += (file, line) => ShowLocation(null, file, line);
            _output.LocationActivated += ShowTraceLocation;

            _session.OutputWritten += OnScriptOutput;
            // IMPORTANT: Post (non-blocking), NOT Invoke - these handlers can fire from the OWN background thread of a fire thread that is just starting/pausing while the
            // UI thread ITSELF sits synchronously in a "run to the end" of the main thread (e.g. RunToCompletion) that in turn waits for a message from exactly this fire
            // thread (e.g. via `process`) - a blocking Invoke would deadlock then (the fire thread waits for the UI thread, the UI thread transitively for the fire thread).
            _session.ThreadAdded += ctx => Dispatcher.UIThread.Post(() =>
            {
                _debugger.Refresh(BreakpointDescriptions());
                if (!ctx.IsMain) _runtimePanel.ThreadStarted(ctx.Name);
            });
            _session.ThreadPaused += ctx => Dispatcher.UIThread.Post(() =>
            {
                // Only when the thread that is SHOWN (the active one) is affected, the details (highlight/scope/stack) have to be rebuilt - another fire thread that continues
                // automatically and e.g. reaches a breakpoint just updates its own entry in the thread list.
                _debugger.Refresh(BreakpointDescriptions());
                if (ReferenceEquals(ctx, _session.ActiveThread))
                {
                    _isBusy = false;
                    AfterStep(!ctx.IsFinished);
                }
                if (ctx.RuntimeError != null) _runtimePanel.Event($"error{(ctx.IsMain ? "" : " in " + ctx.Name)}: {ctx.RuntimeError}");
                else if (ReferenceEquals(ctx, _session.ActiveThread) && !ctx.IsFinished) _runtimePanel.Event("paused");
                if (ctx.RuntimeError != null) _ = ReportRuntimeErrorAsync(ctx);   // the main program or any thread: the program stands still, the user decides
            });

            // Runs CONTINUOUSLY - output can arrive at any time, even in the middle of a long run, and should become visible soon, only bundled instead of one by one.
            _outputFlushTimer = new DispatcherTimer(TimeSpan.FromMilliseconds(80), DispatcherPriority.Normal, (_, _) => FlushPendingOutput());
            _outputFlushTimer.Start();

            UpdateExecutionModeSelection(_session);
            UpdateStatus("Ready.");
        }

        private void OnFirstShown()
        {
            // The solution explorer, the test explorer, the todo list and the devices start collapsed (pinned to the right edge; the explorer opens when a project is opened) - before the default layout is saved.
            foreach (var id in new[] { "solution", "git", "tests", "todo", "devices" })
                if (_tools.TryGetValue(id, out var collapsed))
                {
                    try { _factory.PinDockable(collapsed); }
                    catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex); }
                }
            _defaultLayout = SerializeLayout();
            LoadLayout();
            LoadToolStrips();
            RefreshCircuitUi();
            _nativeTargetChoice = _settings.NativeTarget;
            RefreshTargetCombo();
            RefreshEngineMenu();

            // Files passed on the command line; without any the editor starts empty (new files come from the welcome window or File > New).
            foreach (var arg in (Environment.GetCommandLineArgs()).Skip(1))
                if (File.Exists(arg)) OpenFile(arg);
            _ = _devices.RefreshAsync(fastScan: true); // list the devices (fast); the availability check is done by "Search"
            bool fromCommandLine = _documents.Count > 0;
            // the welcome window, once the splash is gone (not when files were given on the command line)
            // (the setup wizard first, at the first start: MainWindow.Setup.cs)
            _ = ShowWelcomeAfterSplash(!fromCommandLine && _settings.ShowWelcome);
            // the MCP server for AI tools, when the user switched it (or the assistant) on
            StartMcpServerIfWanted();
            fire.Tooling.BackgroundWork.Changed += () => Dispatcher.UIThread.Post(UpdateWorkStatus);   // (packages built while nothing else shows it)
            UpdateWorkStatus();
            StartAssistantIfWanted();
        }

        private async Task ShowWelcomeAfterSplash(bool welcome)
        {
            await App.SplashClosed;
            await RunFirstStartSetup();
            if (welcome) await ShowWelcome();
        }

        private void UpdateStatus(string text) => StatusText.Text = text;

        // -----------------------------------------------------------
        // Docking areas: the View menu and the saved layout
        // -----------------------------------------------------------

        private static string LayoutFilePath =>
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "fire", "editor-layout.json");

        private IRootDock? RootDock => DockHost.Layout as IRootDock;

        private IDock? DocumentDock => RootDock == null ? null : _factory.Find(RootDock, d => d.Id == SparkFactory.DocumentsId).OfType<IDock>().FirstOrDefault();

        /// <summary>Collects the tools of the current layout by id (after loading a layout the elements are new ones).</summary>
        private void CollectTools()
        {
            _tools.Clear();
            foreach (var tool in AllTools(RootDock))
                if (tool.Id != null) _tools[tool.Id] = tool;
        }

        /// <summary>All tools of a layout: the docked ones, the hidden ones and the ones pinned to an edge (a search through the visible dockables does not find the latter two).</summary>
        private IEnumerable<DockTool> AllTools(IRootDock? root)
        {
            if (root == null) yield break;
            var found = new HashSet<DockTool>();
            foreach (var tool in _factory.Find(root, _ => true).OfType<DockTool>()) if (found.Add(tool)) yield return tool;
            foreach (var list in new[] { root.HiddenDockables, root.LeftPinnedDockables, root.RightPinnedDockables, root.TopPinnedDockables, root.BottomPinnedDockables })
                if (list != null)
                    foreach (var tool in list.OfType<DockTool>()) if (found.Add(tool)) yield return tool;
        }

        private void HookFactory()
        {
            _factory.ActiveDockableChanged += (_, e) => OnDockableActivated(e.Dockable);
            _factory.FocusedDockableChanged += (_, e) => OnDockableActivated(e.Dockable);
            _factory.DockableClosing += (_, e) =>
            {
                if (e.Dockable is DockTool tool)
                {
                    // the close button of a tool window hides it (it comes back with the View menu)
                    e.Cancel = true;
                    Dispatcher.UIThread.Post(() => _factory.HideDockable(tool));
                }
                else if (FindDocument(e.Dockable) is { } doc && !_closeApproved.Contains(doc) && doc.View.IsModified)
                {
                    e.Cancel = true;
                    _ = ConfirmThenClose(doc);
                }
            };
            _factory.DockableClosed += (_, e) =>
            {
                if (FindDocument(e.Dockable) is { } doc) OnDocumentClosed(doc);
            };
        }

        private OpenDocument? FindDocument(IDockable? dockable) =>
            dockable == null ? null : _documents.FirstOrDefault(d => ReferenceEquals(d.Layout, dockable));

        private void OnDockableActivated(IDockable? dockable)
        {
            if (FindDocument(dockable) is { } doc && !ReferenceEquals(_active, doc))
            {
                _active = doc;
                RefreshActiveUi();
                McpStateChanged();
            }
        }

        private async Task ConfirmThenClose(OpenDocument doc)
        {
            if (!await ConfirmClose(doc)) return;
            _closeApproved.Add(doc);
            _factory.CloseDockable(doc.Layout);
        }

        private string SerializeLayout()
        {
            // the open documents belong to the session, not to the layout: they are taken out of the document area for a moment
            var dock = DocumentDock as Dock.Model.Avalonia.Controls.DocumentDock;
            var held = dock?.VisibleDockables?.ToList() ?? new List<IDockable>();
            var active = dock?.ActiveDockable;
            if (dock != null) foreach (var d in held) dock.VisibleDockables!.Remove(d);
            try { return new AvaloniaDockSerializer().Serialize(DockHost.Layout!); }
            finally
            {
                if (dock != null)
                {
                    foreach (var d in held) dock.VisibleDockables!.Add(d);
                    dock.ActiveDockable = active;
                }
            }
        }

        /// <summary>Replaces the layout by the one stored in `json` and puts the panels and the open tabs back into it.</summary>
        private void ApplyLayout(string json)
        {
            var layout = new AvaloniaDockSerializer().Deserialize<IRootDock?>(json) ?? throw new InvalidDataException("empty layout");
            _toolboxSynced = false;   // the new layout: the toolbox follows the active document again

            // the panels get their content again by id (a layout stores only the ids), the documents go back into the document area
            var contents = new Dictionary<string, Control>
            {
                ["output"] = _output, ["buildlog"] = _buildLog, ["errors"] = _errorList, ["threads"] = _threadsPanel, ["scope"] = _scopePanel, ["stack"] = _stackPanel, ["devices"] = _devicesPanel, ["solution"] = _solutionPanel, ["git"] = _gitPanel, ["tests"] = _testExplorer, ["todo"] = _todoPanel, ["properties"] = _propertiesPanel,
                ["toolbox"] = _toolboxPanel, ["runtime"] = _runtimePanel,
            };
            MakeObservable(layout, new HashSet<IDockable>());
            _factory.InitLayout(layout);
            foreach (var tool in AllTools(layout).ToList())
            {
                if (tool.Id != null && contents.TryGetValue(tool.Id, out var content))
                {
                    tool.Content = content;
                    tool.Title = PanelTitles[tool.Id];
                }
            }
            EnsureBuildLogTool(layout, contents["buildlog"]);
            EnsureTool(layout, "tests", contents["tests"], "solution");
            EnsureTool(layout, "git", contents["git"], "solution");
            EnsureTool(layout, "todo", contents["todo"], "solution");
            EnsureTool(layout, "properties", contents["properties"], "solution");
            EnsureTool(layout, "runtime", contents["runtime"], "properties");
            EnsureLeftTool(layout, "toolbox", contents["toolbox"]);
            DockHost.Layout = layout;

            var documentDock = DocumentDock as Dock.Model.Avalonia.Controls.DocumentDock
                ?? throw new InvalidDataException("the layout has no document area");
            foreach (var doc in _documents)
            {
                doc.Layout = NewDockDocument(doc);
                documentDock.AddDocument(doc.Layout);
            }
            CollectTools();
            if (!contents.Keys.All(_tools.ContainsKey)) throw new InvalidDataException("the layout is incomplete");
            if (ActiveDocument is { } active) Activate(active);
            RefreshActiveUi();
        }

        /// <summary>The serializer creates plain lists; the docking controls only follow changes of observable ones (a tab added later would not show up). Replaces every list of the tree.</summary>
        private static void MakeObservable(IDockable dockable, HashSet<IDockable> seen)
        {
            if (!seen.Add(dockable)) return;
            static ObservableCollection<IDockable>? Wrap(IList<IDockable>? list) =>
                list == null ? null : list is ObservableCollection<IDockable> o ? o : new ObservableCollection<IDockable>(list);

            if (dockable is IRootDock root)
            {
                root.HiddenDockables = Wrap(root.HiddenDockables);
                root.LeftPinnedDockables = Wrap(root.LeftPinnedDockables);
                root.RightPinnedDockables = Wrap(root.RightPinnedDockables);
                root.TopPinnedDockables = Wrap(root.TopPinnedDockables);
                root.BottomPinnedDockables = Wrap(root.BottomPinnedDockables);
                foreach (var pinned in new[] { root.HiddenDockables, root.LeftPinnedDockables, root.RightPinnedDockables, root.TopPinnedDockables, root.BottomPinnedDockables })
                    if (pinned != null) foreach (var d in pinned) MakeObservable(d, seen);
            }
            if (dockable is IDock dock)
            {
                dock.VisibleDockables = Wrap(dock.VisibleDockables);
                if (dock.VisibleDockables != null) foreach (var child in dock.VisibleDockables.ToList()) MakeObservable(child, seen);
            }
        }

        private void LoadLayout()
        {
            if (_layoutLoaded) return;
            _layoutLoaded = true;
            if (!File.Exists(LayoutFilePath)) return;
            try { ApplyLayout(File.ReadAllText(LayoutFilePath)); }
            catch (Exception ex)
            {
                // A damaged or too old layout must not make the editor unusable.
                System.Diagnostics.Debug.WriteLine(ex);
                RestoreDefaultLayout();
            }
        }

        private void SaveLayout()
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(LayoutFilePath)!);
                File.WriteAllText(LayoutFilePath, SerializeLayout());
            }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine(ex); // cannot be saved (e.g. a read-only profile): no reason to disturb the closing
            }
        }

        private void RestoreDefaultLayout()
        {
            try { ApplyLayout(_defaultLayout); }
            catch (Exception ex)
            {
                System.Diagnostics.Debug.WriteLine(ex);
                UpdateStatus("The layout could not be reset.");
            }
        }

        private bool _closeConfirmed;

        protected override void OnClosing(WindowClosingEventArgs e)
        {
            base.OnClosing(e);
            if (e.Cancel) return;
            if (!_closeConfirmed && _documents.Any(d => d.View.IsModified))
            {
                // unsaved tabs: ask for each one; "Cancel" stops the closing of the window (the questions are asynchronous, so the closing is repeated afterwards)
                e.Cancel = true;
                _ = ConfirmAllThenClose();
                return;
            }
            // a build that runs is cancelled first (its compilers end, nothing half-built is kept); the window closes when it has stopped
            if (_buildJob is { } running)
            {
                e.Cancel = true;
                _closeAfterBuild = true;
                CancelBuild(running);
                return;
            }
            // a native program of a run ends with spark; the layout is saved with the stack panel as the user left it (not hidden for the native engine)
            StopNativeRun();
            // the program of the debug session ends too - a VM program, also one that was only compiled (Check, Step) and waits before its first line: its
            // threads are foreground threads, the process would stay alive without a window (App/ExitGuard.cs ends it at the latest)
            _session.Reset();
            if (_stackHiddenForNative) ApplyEngineToPanels(false);
            SaveLayout();
            SaveToolStrips();
            StopAssistant();
            StopMcpServer();
            _strips.CloseFloatingWindows();
            _devices.Shutdown(); // disconnects the devices; only the owner may take down the shared manager
        }

        private async Task ConfirmAllThenClose()
        {
            foreach (var doc in _documents.ToList())
                if (!await ConfirmClose(doc)) return;
            _closeConfirmed = true;
            Close();
        }

        private void ResetLayout_Click(object? sender, RoutedEventArgs e)
        {
            RestoreDefaultLayout();
            try { File.Delete(LayoutFilePath); } catch (IOException) { }
            ResetToolStrips();
        }

        // -----------------------------------------------------------
        // The tool strips: arrangement saved next to the layout of the docking areas, View > Toolbars
        // -----------------------------------------------------------

        private readonly ToolStripManager _strips;
        private readonly string _defaultStrips;

        private static string ToolStripsFilePath =>
            Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "fire", "editor-toolbars.json");

        private void LoadToolStrips()
        {
            if (!File.Exists(ToolStripsFilePath)) return;
            try { _strips.Load(File.ReadAllText(ToolStripsFilePath)); }
            catch (Exception ex)
            {
                // a damaged file must not make the editor unusable
                System.Diagnostics.Debug.WriteLine(ex);
                ResetToolStrips();
            }
        }

        private void SaveToolStrips()
        {
            try
            {
                Directory.CreateDirectory(Path.GetDirectoryName(ToolStripsFilePath)!);
                File.WriteAllText(ToolStripsFilePath, _strips.Save());
            }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex); }
        }

        private void ResetToolStrips()
        {
            try { _strips.Load(_defaultStrips); }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex); }
            try { File.Delete(ToolStripsFilePath); } catch (IOException) { }
        }

        private void BuildToolbarsMenu()
        {
            foreach (var strip in _strips.Strips)
            {
                var item = new MenuItem { Header = strip.Title, Tag = strip.Id, ToggleType = MenuItemToggleType.CheckBox };
                item.Click += (_, _) => _strips.SetVisible(strip, !strip.IsVisible);
                mnuToolbars.Items.Add(item);
            }
            mnuToolbars.Items.Add(new Separator());
            var reset = new MenuItem { Header = "_Reset Toolbars" };
            reset.Click += (_, _) => ResetToolStrips();
            mnuToolbars.Items.Add(reset);
        }

        private void ToolbarsMenu_SubmenuOpened(object? sender, RoutedEventArgs e)
        {
            foreach (var item in mnuToolbars.Items.OfType<MenuItem>())
                if (item.Tag is string id && _strips.Find(id) is { } strip) item.IsChecked = strip.IsVisible;
        }

        private void ViewMenu_SubmenuOpened(object? sender, RoutedEventArgs e)
        {
            mnuViewToolbox.IsVisible = ActiveCircuit != null;
            foreach (var item in mnuView.Items.OfType<MenuItem>())
                if (item.Tag is string id && _tools.TryGetValue(id, out var tool))
                    item.IsChecked = IsToolVisible(tool);
        }

        private bool IsToolVisible(DockTool tool) => RootDock?.HiddenDockables?.Contains(tool) != true;

        private void ViewPanel_Click(object? sender, RoutedEventArgs e)
        {
            if (sender is not MenuItem { Tag: string id } item || !_tools.TryGetValue(id, out var tool)) return;

            if (RootDock != null && _factory.IsDockablePinned(tool, RootDock))
            {
                // collapsed (pinned to the edge): the menu takes it out and docks it
                _factory.UnpinDockable(tool);
                _factory.SetActiveDockable(tool);
            }
            else if (IsToolVisible(tool)) _factory.HideDockable(tool);
            else
            {
                _factory.RestoreDockable(tool);
                _factory.SetActiveDockable(tool);
            }
            item.IsChecked = IsToolVisible(tool);
        }

        private void OnThreadSelected(DebugThreadContext chosen)
        {
            // A step still pending of the PREVIOUSLY active thread would leave _isBusy set forever (its ThreadPaused event fires later with a ctx that is no longer the active one) -
            // so always reset it when the thread changes, otherwise the step buttons stay locked.
            _isBusy = false;
            ShowDebugLocation(chosen.IsFinished ? null : chosen.Thread.CurrentLocation);
            _debugger.Refresh(BreakpointDescriptions());
            UpdateStatus(chosen.IsFinished
                ? $"{chosen.Name}: finished."
                : $"{chosen.Name}: paused at line {chosen.Thread.CurrentLocation.Line}.");
        }

        // -----------------------------------------------------------
        // Error list
        // -----------------------------------------------------------

        /// <summary>The errors and warnings of the last build (null: there was none yet in this session).</summary>
        private IReadOnlyList<ErrorListItem>? _buildItems;
        private string _buildItemsSource = "";

        /// <summary>What the error list shows now (also for the MCP tools).</summary>
        private IReadOnlyList<ErrorListItem> _errorItems = Array.Empty<ErrorListItem>();

        /// <summary>
        /// The error list: the live analysis of every open script (the active one first) - each a check of its own in the background, so the list follows the typing in any of them -,
        /// for the files of the solution that are not open the checks of their projects (ProjectChecks), and of the last build what neither covers (the files it reported that are
        /// neither open nor checked, the errors without a file: the linker, the native toolchain). Before, the list showed the last build until the next build - live errors that
        /// came after it (or in another file than the active one) were not in it at all.
        /// </summary>
        private void UpdateErrorPanel()
        {
            using var timing = EditorTiming.Measure("error list");
            var items = new List<ErrorListItem>();
            var active = ActiveDocument;
            var scripts = _documents.Where(d => d.Script != null).OrderBy(d => ReferenceEquals(d, active) ? 0 : 1).ToList();
            var covered = new HashSet<string>(scripts.Select(FullPathOf).OfType<string>(), ProjectFiles.PathComparer);
            // (the same error of a library file can come from the checks of several documents that import it: once in the list; an open file reports its own errors)
            var listed = new HashSet<(string?, int, string, string)>();
            foreach (var doc in scripts)
            {
                string? path = FullPathOf(doc);
                foreach (var d in doc.Script!.Diagnostics)
                {
                    if (d.File != null && Path.IsPathRooted(d.File) && covered.Contains(d.File) && !(path != null && ProjectFiles.PathComparer.Equals(d.File, path))) continue;
                    var item = ToItem(d, doc.DisplayName, path);
                    if (listed.Add((item.Path ?? item.File, item.Line, item.Code, item.Description))) items.Add(item);
                }
            }
            var checkedFiles = new HashSet<string>(ProjectFiles.PathComparer);
            foreach (var (files, found) in _projectErrors.Values)
            {
                checkedFiles.UnionWith(files);
                foreach (var d in found)
                    if (d.File is { } file && !covered.Contains(file))
                        items.Add(new ErrorListItem(d.IsError ? "Error" : "Warning", d.Code, d.Message, Path.GetFileName(file), d.Line, file));
            }
            if (_buildItems != null)
                foreach (var item in _buildItems)
                    if (item.Path == null || (!covered.Contains(item.Path) && !checkedFiles.Contains(item.Path))) items.Add(item);
            string source = _documents.Any(d => d.Script != null) || _projectErrors.Count > 0 ? "Live" : "";
            if (_buildItems != null) source = source.Length > 0 ? $"{source} + {_buildItemsSource.ToLowerInvariant()}" : _buildItemsSource;
            _errorList.SetSource(source);
            if (items.SequenceEqual(_errorItems)) return;   // (nothing new: the list is not built again)
            _errorItems = items;
            _errorList.SetItems(items);
        }

        private bool _errorPanelQueued;

        /// <summary>The error list is brought up to date once the results that arrive together are in (several documents and projects can finish one after the other).</summary>
        private void ScheduleErrorPanel()
        {
            if (_errorPanelQueued) return;
            _errorPanelQueued = true;
            Dispatcher.UIThread.Post(() => { _errorPanelQueued = false; UpdateErrorPanel(); }, DispatcherPriority.Background);
        }

        private static ErrorListItem ToItem(Diagnostic d, string? defaultFile, string? defaultPath) =>
            new(d.IsError ? "Error" : "Warning", d.Code, d.Message, d.File == null ? defaultFile ?? "" : Path.IsPathRooted(d.File) ? Path.GetFileName(d.File) : d.File, d.Line,
                d.File == null ? defaultPath : Path.IsPathRooted(d.File) ? d.File : null);   // (a file of its own that is not a path: no path, not the document's)

        /// <summary>Opens the file (when it is not open yet) and puts the caret on the line: a double click in the error list or in the build log. Without a file it is the active script.</summary>
        /// <summary>A line of a stack trace in the output (docs/spec/STACKTRACE.md): its file is relative to the folder of the program's first source - an open
        /// document whose path ends with it, else the file next to the active document (or the project), else by its name.</summary>
        private void ShowTraceLocation(string file, int line)
        {
            string tail = file.Replace('/', Path.DirectorySeparatorChar);
            var open = _documents.FirstOrDefault(d => FullPathOf(d) is { } p && (p.EndsWith(Path.DirectorySeparatorChar + tail, StringComparison.Ordinal) || p == tail));
            if (open != null) { ShowLocation(FullPathOf(open), null, line); return; }
            foreach (var dir in new[] { ActiveDocument is { } a && FullPathOf(a) is { } ap ? Path.GetDirectoryName(ap) : null, Directory.GetCurrentDirectory() })
                if (dir != null && File.Exists(Path.Combine(dir, tail))) { ShowLocation(Path.Combine(dir, tail), null, line); return; }
            ShowLocation(null, Path.GetFileName(tail), line);
        }

        private void ShowLocation(string? path, string? file, int line)
        {
            OpenDocument? doc = null;
            string? full = path;
            if (full == null && file != null)
            {
                if (Path.IsPathRooted(file)) full = file;
                else doc = _documents.FirstOrDefault(d => d.DisplayName == file || (FullPathOf(d) is { } p && Path.GetFileName(p) == file));
            }
            if (doc == null && full != null && File.Exists(full))
            {
                string fullPath = Path.GetFullPath(full);
                // (the input of a package's generator - `.fsm`, ... - named by a diagnostic is text, not a script that would be analysed as fire)
                doc = _documents.FirstOrDefault(d => FullPathOf(d) is { } p && ProjectFiles.PathComparer.Equals(p, fullPath))
                    ?? OpenFile(fullPath, forceKind: OpensAsTextFromDiagnostic(fullPath) ? DocumentKind.Text : null);
            }
            doc ??= ActiveDocument;
            if (doc != null && doc.Script == null && line >= 1)
            {
                // the markup, a circuit, the data model, a text: their own way to a line
                if (!ReferenceEquals(doc, ActiveDocument)) Activate(doc);
                doc.View.GoToLine(line);
                return;
            }
            if (doc?.Script is not { } script || line < 1) return;
            if (!ReferenceEquals(doc, ActiveDocument)) Activate(doc);
            script.ScrollToLine(line);
            script.SetCaretByLineColumn(Math.Max(0, line - 1), 0);
            script.Focus();
        }

        /// <summary>A layout saved before the build log existed has no such panel: it goes next to the output.</summary>
        private void EnsureBuildLogTool(IRootDock layout, Control content)
        {
            if (AllTools(layout).Any(t => t.Id == "buildlog")) return;
            var dock = _factory.Find(layout, d => d is IToolDock td && td.VisibleDockables != null && td.VisibleDockables.Any(x => x.Id == "output")).OfType<IToolDock>().FirstOrDefault();
            if (dock == null) return;
            var tool = new DockTool { Id = "buildlog", Title = PanelTitles["buildlog"], Content = content, CanClose = true, CanFloat = true };
            _factory.AddDockable(dock, tool);
        }

        /// <summary>A layout saved before a panel existed does not have it: it goes next to the panel `besideId`.</summary>
        private void EnsureTool(IRootDock layout, string id, Control content, string besideId)
        {
            if (AllTools(layout).Any(t => t.Id == id)) return;
            var dock = _factory.Find(layout, d => d is IToolDock td && td.VisibleDockables != null && td.VisibleDockables.Any(x => x.Id == besideId)).OfType<IToolDock>().FirstOrDefault()
                ?? _factory.Find(layout, d => d is IToolDock).OfType<IToolDock>().FirstOrDefault();
            if (dock == null) return;
            var tool = new DockTool { Id = id, Title = PanelTitles[id], Content = content, CanClose = true, CanFloat = true };
            _factory.AddDockable(dock, tool);
        }

        /// <summary>Brings a panel to the front (also one that was closed or collapsed).</summary>
        private void RevealTool(string id)
        {
            if (!_tools.TryGetValue(id, out var tool)) return;
            if (RootDock != null && _factory.IsDockablePinned(tool, RootDock)) _factory.UnpinDockable(tool);
            else if (!IsToolVisible(tool)) _factory.RestoreDockable(tool);
            _factory.SetActiveDockable(tool);
        }

        // -----------------------------------------------------------
        // Documents: create, open, activate, close
        // -----------------------------------------------------------

        private OpenDocument NewScript(string text) => CreateDocument(DocumentKind.Script, text, null);

        private OpenDocument NewMarkdown(string text) => CreateDocument(DocumentKind.Markdown, text, null);

        private OpenDocument CreateDocument(DocumentKind kind, string text, string? path, string? untitledName = null,
            MarkdownViewMode mode = MarkdownViewMode.Edit)
        {
            IDocumentView view = kind switch
            {
                DocumentKind.Markdown => new MarkdownEditorControl { Mode = mode },
                DocumentKind.PacketLog => new PacketTraceControl(),
                DocumentKind.UiMarkup => new MarkupEditorControl(),
                DocumentKind.Text => new TextFileEditorControl(),
                DocumentKind.Image => new ImageViewerControl(),
                DocumentKind.Pixel => new PixelEditorControl(),
                DocumentKind.Hex => new HexEditorControl(),
                DocumentKind.Circuit => new CircuitEditorControl(),
                DocumentKind.Blocks => new BlockEditorControl(),
                DocumentKind.Mesh => new MeshEditorControl(),
                DocumentKind.DataModel => new DataModelEditorControl(),
                DocumentKind.BuildStats => new BuildStatsViewerControl(),
                DocumentKind.Profile => new ProfileViewerControl(),
                DocumentKind.GitRepository => new GitRepositoryView(),
                _ => new ScriptEditorControl(),
            };

            var doc = new OpenDocument
            {
                Id = Guid.NewGuid().ToString("N"),
                View = view,
                Kind = kind,
                Number = path == null ? ++_documentCounter : 0,
                UntitledName = untitledName,
            };

            view.ResetTo(text, path);
            view.ModifiedChanged += () => UpdateTitle(doc);
            view.CaretLineChanged += line =>
            {
                if (ReferenceEquals(ActiveDocument, doc)) CaretText.Text = $"Line {line}";
            };

            if (doc.Markdown is { } md)
                md.OpenFileRequested += (p, anchor, newTab) => HandleMarkdownLink(doc, p, anchor, newTab);

            if (doc.Design is { } design)
                design.ShowScriptRequested += () => ShowGeneratedScript(doc);

            if (view is ProfileViewerControl profileView) profileView.OpenLineRequested += OpenProfileLine;

            if (view is ImageViewerControl viewer)
                viewer.EditRequested += () => { if (viewer.FilePath != null) OpenFile(viewer.FilePath, forceKind: DocumentKind.Pixel); };

            if (doc.Script is { } script)
            {
                AttachProjectSupport(script);
                // Ctrl+click on an #include or on a symbol of an included file: open the file in a tab.
                script.OpenFileRequested += (target, line) =>
                {
                    if (OpenFile(target) is { } opened)
                        // only after the first layout of the (possibly new) tab, otherwise the editor cannot scroll yet
                        Dispatcher.UIThread.Post(() => opened.View.GoToLine(line), DispatcherPriority.Loaded);
                };
                // (every open script: the error list shows them all)
                script.DiagnosticsChanged += ScheduleErrorPanel;
                // (what the other files see of it changed: they are checked again - not on every keystroke, not for a change inside a body)
                script.DeclarationsChanged += () => OnDeclarationsChanged(doc);
                script.CheckPriority = () => ReferenceEquals(ActiveDocument, doc) ? LiveDiagnostics.ActivePriority : LiveDiagnostics.OpenPriority;
                script.BreakpointsChanged += () =>
                {
                    if (TakesPartInRun(doc)) _session.UpdateBreakpoints(BreakpointLocations());
                    _debugger.Refresh(BreakpointDescriptions());
                };
            }

            doc.Layout = NewDockDocument(doc);
            _documents.Add(doc);
            if (path != null) RememberDocumentFile(path);   // (what the file is like now: a change on disk is noticed against it)
            if (DocumentDock is Dock.Model.Avalonia.Controls.DocumentDock dock) dock.AddDocument(doc.Layout);
            UpdateTitle(doc);
            Activate(doc);
            return doc;
        }

        private static DockDocument NewDockDocument(OpenDocument doc) =>
            new() { Id = "doc:" + doc.Id, Title = TabTitle(doc), Content = doc.View, CanClose = true, CanFloat = true };

        /// <summary>The name, with a star for unsaved changes and "(deleted)" when the file is gone from disk.</summary>
        private static string TabTitle(OpenDocument doc) => doc.DisplayName + (doc.View.IsModified ? "*" : "") + (doc.DeletedOnDisk ? " (deleted)" : "");

        private void Activate(OpenDocument doc)
        {
            _active = doc;
            if (doc.Layout.Owner is IDock owner)
            {
                _factory.SetActiveDockable(doc.Layout);
                _factory.SetFocusedDockable(owner, doc.Layout);
            }
            RefreshActiveUi();
            Dispatcher.UIThread.Post(doc.View.FocusEditor, DispatcherPriority.Loaded);
        }

        private void OnDocumentClosed(OpenDocument doc)
        {
            doc.Script?.CancelChecks();
            if (doc.Script != null) ServeDocuments.Close(ServeDocuments.PathOf(doc.Script.FilePath, doc.Script));   // (forge serve forgets its copy)
            OnScriptClosed(doc);
            if (ReferenceEquals(_highlightedDoc, doc)) _highlightedDoc = null;
            doc.Trace?.Detach();
            _documents.Remove(doc);
            _closeApproved.Remove(doc);
            if (FullPathOf(doc) is { } closedPath && !_documents.Any(d => FullPathOf(d) is { } p && fire.Projects.ProjectFiles.PathComparer.Equals(p, closedPath))) _baselines.Forget(closedPath);
            if (ReferenceEquals(_active, doc)) _active = null;
            if (ReferenceEquals(_debugDocument, doc))
            {
                // The tab of the running program was closed: end the run.
                _session.Reset();
                _isBusy = false;
                _debugDocument = null;
            }
            RefreshActiveUi();
        }

        /// <summary>Tab title: the name, with a star for unsaved changes.</summary>
        private void UpdateTitle(OpenDocument doc)
        {
            doc.Layout.Title = TabTitle(doc);
            if (ReferenceEquals(doc, ActiveDocument)) UpdateWindowTitle(WindowTitle(doc));
        }

        private static string? WindowTitle(OpenDocument? doc) =>
            doc == null ? null : $"{doc.DisplayName}{(doc.View.IsModified ? "*" : "")}{(doc.View.IsReadOnly ? " (read-only)" : "")}{(doc.DeletedOnDisk ? " (deleted on disk)" : "")}";

        private void UpdateWindowTitle(string? subtitle) => Title = subtitle != null ? $"spark • {subtitle}" : "spark";

        /// <summary>Updates everything that depends on the active document: window title, line display, error list, breakpoints in the debugger panel.</summary>
        private void RefreshActiveUi()
        {
            var doc = ActiveDocument;
            AttachProperties(doc);
            RefreshCircuitUi();
            UpdateWindowTitle(WindowTitle(doc));
            CaretText.Text = doc == null ? "" : $"Line {doc.View.GetCaretLine()}";
            UpdateErrorPanel();
            UpdateSaveCommands();
            RefreshProjectUi();
            RefreshTargetCombo();   // (RefreshProjectUi shows the start project and its engine)
            _debugger.Refresh(BreakpointDescriptions());
            if (!ReferenceEquals(doc, _testsActiveDocument)) { _testsActiveDocument = doc; ScheduleTestDiscovery(activeDocumentChanged: true); }
            RefreshTodo();
        }

        // the document the tests were last looked for with (the explorer follows the active document)
        private OpenDocument? _testsActiveDocument;

        /// <summary>Save, Save As and the Save tool bar button are disabled for read-only documents; Save All when nothing is saveable.</summary>
        private void UpdateSaveCommands()
        {
            bool canSave = ActiveDocument is { View.IsReadOnly: false };
            mnuSave.IsEnabled = mnuSaveAs.IsEnabled = btnSave.IsEnabled = canSave;
            mnuSaveAll.IsEnabled = _documents.Any(d => !d.View.IsReadOnly);
        }

        // -----------------------------------------------------------
        // Edit menu (acts on the active document)
        // -----------------------------------------------------------

        private async void EditMenu_SubmenuOpened(object? sender, RoutedEventArgs e)
        {
            var view = ActiveDocument?.View;
            mnuUndo.IsEnabled = view?.CanUndo == true;
            mnuRedo.IsEnabled = view?.CanRedo == true;
            mnuCopy.IsEnabled = view?.HasSelection == true;
            mnuCut.IsEnabled = mnuDelete.IsEnabled = view?.HasSelection == true && !view.IsReadOnly;
            mnuGoToDefinition.IsEnabled = ActiveScript?.CanGoToDefinition() == true;
            mnuToggleComment.IsEnabled = ActiveScript != null;
            mnuPaste.IsEnabled = view is { IsReadOnly: false } && await EditorCommands.ClipboardHasText(this);
        }

        private void Undo_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Undo();
        private void Redo_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Redo();
        private void Cut_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Cut();
        private void Copy_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Copy();
        private void Paste_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Paste();
        private void Delete_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Delete();
        private void SelectAll_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.SelectAll();
        private void Find_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.Find();
        private void FindReplace_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.FindReplace();
        private void FindNext_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.FindNext();
        private void FindPrevious_Click(object? sender, RoutedEventArgs e) => ActiveDocument?.View.FindPrevious();

        private void GoToDefinition_Click(object? sender, RoutedEventArgs e)
        {
            if (ActiveScript is { } script) script.GoToDefinition();
            else UpdateStatus("Go to Definition is only available in script tabs.");
        }

        private void ToggleComment_Click(object? sender, RoutedEventArgs e) => ActiveScript?.ToggleComment();

        private async void GoToLine_Click(object? sender, RoutedEventArgs e)
        {
            if (ActiveDocument is not { } doc) return;
            string? text = await Dialogs.Input(this, $"Line number (1 - {doc.View.LineCount}):", "Go to Line", doc.View.GetCaretLine().ToString());
            if (int.TryParse(text?.Trim(), out int line)) doc.View.GoToLine(line);
        }

        private void ToggleMarkdownPreview_Click(object? sender, RoutedEventArgs e)
        {
            ActiveDocument?.Markdown?.TogglePreview();
            ActiveDocument?.Design?.TogglePreview();
        }

        /// <summary>Opens the script that is generated from a markup in a new tab (to look at; the script of a markup is never stored, `#include "x.fxml"` generates it on the fly).</summary>
        private void ShowGeneratedScript(OpenDocument markup)
        {
            if (markup.Design is not { } design) return;
            bool ok = design.TryGenerate(out string script);
            if (!ok)
            {
                UpdateStatus("The markup has mistakes: " + script);
                _ = Dialogs.Message(this, script, "UI markup");
                return;
            }
            string name = Path.GetFileNameWithoutExtension(markup.DisplayName) + ".generated";
            var generated = CreateDocument(DocumentKind.Script, script, null, untitledName: name);
            UpdateStatus($"Generated script of {markup.DisplayName}.");
        }

        // -----------------------------------------------------------
        // Devices (menu, default device selection, packet trace)
        // -----------------------------------------------------------

        private void DevicesSearch_Click(object? sender, RoutedEventArgs e) => _ = _devicesPanel.SearchAsync();
        private void DevicesConnect_Click(object? sender, RoutedEventArgs e) => _ = _devicesPanel.ConnectSelectedAsync();
        private void DevicesDisconnect_Click(object? sender, RoutedEventArgs e) => _ = _devicesPanel.DisconnectSelectedAsync();
        private void DevicesSetDefault_Click(object? sender, RoutedEventArgs e) => _devicesPanel.SetSelectedAsDefault();
        private void DevicesClearDefault_Click(object? sender, RoutedEventArgs e) => _devicesPanel.ClearDefault();
        private void DevicesTrace_Click(object? sender, RoutedEventArgs e) => _devicesPanel.OpenTraceForSelected();

        private void DevicesLoopback_Click(object? sender, RoutedEventArgs e)
        {
            _devices.LoopbackEnabled = mnuLoopback.IsChecked;
            UpdateStatus(_devices.LoopbackEnabled ? "Simulated device 'loopback:echo' enabled." : "Simulated device removed.");
        }

        // Prevents the programmatic filling of the selection from setting the default device again.
        private bool _updatingDefaultUi;
        private const string NoDefaultText = "(none)";

        /// <summary>Fills the default device selection of the tool bar: "(none)", all devices found and - if it is not (any more) found - the chosen default device.</summary>
        private void RefreshDefaultDeviceCombo()
        {
            _updatingDefaultUi = true;
            try
            {
                string? current = _devices.Manager.DefaultIdentifier;
                var items = new List<string> { NoDefaultText };
                items.AddRange(_devices.Manager.GetSlots().Select(s => s.Identifier));
                if (current != null && !items.Contains(current)) items.Add(current);
                cmbDefaultDevice.ItemsSource = items;
                cmbDefaultDevice.SelectedItem = current ?? NoDefaultText;
            }
            finally { _updatingDefaultUi = false; }
        }

        private void cmbDefaultDevice_SelectionChanged(object? sender, SelectionChangedEventArgs e)
        {
            if (_updatingDefaultUi || cmbDefaultDevice.SelectedItem is not string chosen) return;
            _devices.Manager.DefaultIdentifier = chosen == NoDefaultText ? null : chosen;
        }

        /// <summary>Opens the packet trace of the device `identifier` in a tab (one that is already open is only brought to the front).</summary>
        private readonly Dictionary<string, DeviceTerminalWindow> _terminals = new();

        /// <summary>Opens the terminal of a device (or brings it to the front).</summary>
        private void OpenTerminal(string identifier)
        {
            if (_terminals.TryGetValue(identifier, out var open)) { open.Activate(); return; }
            var window = new DeviceTerminalWindow(_devices.Manager, identifier);
            _terminals[identifier] = window;
            window.Closed += (_, _) => _terminals.Remove(identifier);
            window.Show(this);
        }

        /// <summary>The standard packages are installed (App, in the background): the device drivers of the packages start.</summary>
        /// <param name="changed">Packages were installed (the standard packages changed): the checks that ran meanwhile saw a store that was being filled - wrong errors (an
        /// import that is not there yet) in every file of the solution, which stayed in the error list until something else checked the files again. They are checked again now.</param>
        public void OnStandardPackagesReady(bool changed = false)
        {
            Setup.SetupSteps.StartupInstalled.Set();   // (the package step of the setup wizard waits for it)
            // (a design view that could not draw while the packages were missing draws now - after a change every one)
            Dispatcher.UIThread.Post(() => { foreach (var doc in _documents) doc.Design?.PackagesInstalled(changed); });
            if (changed)
                Dispatcher.UIThread.Post(() =>
                {
                    LiveDiagnostics.Invalidate();
                    foreach (var doc in _documents) doc.Script?.Revalidate();
                    ScheduleAllProjectChecks(TimeSpan.FromSeconds(1));
                });
            _ = _devices.StartPackageDriversAsync().ContinueWith(_ => Dispatcher.UIThread.Post(() =>
            {
                if (_devices.PackageDriverStatus.Length > 0) UpdateStatus(_devices.PackageDriverStatus);
                _devicesPanel.Refresh();
            }));
        }

        private void OpenTrace(string identifier)
        {
            var existing = _documents.FirstOrDefault(d => d.Trace is { } t && t.DeviceIdentifier == identifier);
            if (existing != null)
            {
                Activate(existing);
                return;
            }

            var doc = CreateDocument(DocumentKind.PacketLog, "", null, untitledName: $"Packets {identifier}");
            doc.Trace!.Attach(_devices.Manager, identifier);
            UpdateStatus($"Packet trace for {identifier} started.");
        }

        // -----------------------------------------------------------
        // Hotkeys
        // -----------------------------------------------------------

        /// <summary>Deliberately registered as a tunnelling handler with handledEventsToo (see the constructor): the keys must reach us wherever the focus is, also when the
        /// text editor or a menu has already handled them (F10 would otherwise only activate the menu bar on some systems).</summary>
        private void Window_KeyDown(object? sender, KeyEventArgs e)
        {
            bool ctrl = (e.KeyModifiers & (KeyModifiers.Control | KeyModifiers.Meta)) != 0;
            bool shift = (e.KeyModifiers & KeyModifiers.Shift) != 0;
            bool alt = (e.KeyModifiers & KeyModifiers.Alt) != 0;

            // Ctrl+^ (the key left of 1, on every layout): pokes the assistant (docs/ai/assistant.md)
            if (ctrl && !alt && e.PhysicalKey == PhysicalKey.Backquote)
            {
                PokeAssistant();
                e.Handled = true;
                return;
            }

            // Ctrl+Break: cancels the build that runs (Shift+F5 does too, see Stop_Click)
            if (BuildProgressWindow.IsCancelGesture(e) && _buildJob != null)
            {
                CancelBuild();
                e.Handled = true;
                return;
            }
            switch (e.Key)
            {
                case Key.Left when alt && ActiveDocument is { Markdown.IsReadOnly: true } mdDoc:
                    NavigateHistory(mdDoc, -1); e.Handled = true; break;
                case Key.Right when alt && ActiveDocument is { Markdown.IsReadOnly: true } mdDoc:
                    NavigateHistory(mdDoc, +1); e.Handled = true; break;
                case Key.F5 when ctrl && shift:
                    Restart_Click(this, e); e.Handled = true; break;
                case Key.F5 when ctrl:
                    StartWithoutDebugging_Click(this, e); e.Handled = true; break;
                case Key.B when ctrl && shift:
                    BuildSolution_Click(this, e); e.Handled = true; break;
                case Key.F5 when shift:
                    Stop_Click(this, e); e.Handled = true; break;
                case Key.F5:
                    Run_Click(this, e); e.Handled = true; break;
                case Key.F10:
                    Step_Click(this, e); e.Handled = true; break;
                case Key.F11 when shift:
                    StepOut_Click(this, e); e.Handled = true; break;
                case Key.F11:
                    StepInto_Click(this, e); e.Handled = true; break;
                case Key.F8 when shift:
                    IgnoreError_Click(this, e); e.Handled = true; break;
                case Key.F8:
                    Continue_Click(this, e); e.Handled = true; break;
                case Key.F9:
                    ToggleBreakpoint_Click(this, e); e.Handled = true; break;
                case Key.N when ctrl && shift:
                    NewMarkdown_Click(this, e); e.Handled = true; break;
                case Key.N when ctrl:
                    NewScriptDialog_Click(this, e); e.Handled = true; break;
                case Key.O when ctrl:
                    Open_Click(this, e); e.Handled = true; break;
                case Key.S when ctrl && shift:
                    SaveAll_Click(this, e); e.Handled = true; break;
                case Key.S when ctrl:
                    Save_Click(this, e); e.Handled = true; break;
                case Key.G when ctrl:
                    GoToLine_Click(this, e); e.Handled = true; break;
                case Key.R when ctrl && !shift:
                    TestsRunAll_Click(this, e); e.Handled = true; break;
                case Key.F12 when ActiveScript != null && !shift && !ctrl:
                    GoToDefinition_Click(this, e); e.Handled = true; break;
                case Key.W when ctrl:
                    CloseDocument_Click(this, e); e.Handled = true; break;
                case Key.V when ctrl && shift && (ActiveDocument?.Markdown != null || ActiveDocument?.Design != null):
                    ToggleMarkdownPreview_Click(this, e); e.Handled = true; break;
            }
        }

        // Drag files from the file manager onto the window: each one opens in a tab of its own.
        private void Window_DragOver(object? sender, DragEventArgs e)
        {
            if (e.DataTransfer.Formats.Contains(DataFormat.File))
            {
                e.DragEffects = DragDropEffects.Copy;
                e.Handled = true;
            }
        }

        private void Window_Drop(object? sender, DragEventArgs e)
        {
            var files = e.DataTransfer.GetItems(DataFormat.File);
            if (files == null) return;
            foreach (var path in files.Select(f => f.TryGetFile()?.TryGetLocalPath()).Where(p => p != null && File.Exists(p)))
                OpenFile(path!);   // (a project or a solution file opens the workspace)
            e.Handled = true;
        }

        private void Exit_Click(object? sender, RoutedEventArgs e) => Close();
    }
}
