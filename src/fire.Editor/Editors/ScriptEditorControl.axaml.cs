using fire.Tooling;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.Threading;
using AvaloniaEdit;
using AvaloniaEdit.CodeCompletion;
using AvaloniaEdit.Document;
using AvaloniaEdit.Rendering;

namespace fire.Editor
{
    /// <summary>A self-contained, reusable editor control:
    /// AvalonEdit TextEditor + syntax highlighting + auto-completion +
    /// Ctrl+click navigation + clickable breakpoint margin + live diagnostics -
    /// EXACTLY ONE source text per instance. Used both by the old single-file window
    /// (MainWindow, one instance) and by the tabbed project window
    /// (ProjectWindow, one instance PER open tab), so that editing
    /// logic does not have to be maintained twice.
    ///
    /// On AvaloniaEdit (the Avalonia version of AvalonEdit; see EditorRendering.cs for
    /// the new rendering building blocks): the old approach (highlighting = rebuilding and swapping
    /// the COMPLETE FlowDocument debounced while
    /// typing) was the root of almost all bugs of several debug rounds - selection/
    /// cursor collapsed on the swap, race between typing and
    /// background highlighting, a genuine feedback loop, scroll
    /// position jumped for long files. AvalonEdit has its own
    /// TextDocument model with REAL character offsets (GetOffset/GetLocation)
    /// instead of WPF's TextPointer/Paragraph class hierarchy, and highlighting
    /// runs purely when DRAWING (DocumentColorizingTransformer) - the
    /// document itself is never touched for it, which eliminates this whole
    /// class of bugs structurally, instead of patching it case by case.
    ///
    /// Deliberately NO knowledge of its own about DebugSession/compiling/running -
    /// that remains the business of the respective host window (see MainWindow/
    /// ProjectWindow), which orchestrates this instance (query breakpoints,
    /// set HighlightedLine, call GetText() when compiling, ...).
    ///
    /// LINE COUNTING: outwardly (public interface) UNCHANGED as
    /// with the old RichTextBox version - SetCaretByLineColumn takes a
    /// 0-based line, ScrollToLine/HighlightedLine/Breakpoints/
    /// GetCaretLine are 1-based (matching Chunk.MarkLine/
    /// GetLocation) - so MainWindow/ProjectWindow remain usable
    /// unchanged. AvalonEdit itself counts INTERNALLY everywhere 1-based
    /// (Caret.Line, DocumentLine.LineNumber, ...) - the conversion at the
    /// 0-based SetCaretByLineColumn boundary is the only place that
    /// has to take that into account.</summary>
    public partial class ScriptEditorControl : UserControl, IDocumentView
    {
        /// <summary>The file path of this editor, if it has been
        /// saved/opened once - `null` for a new, unsaved
        /// document. Only needed for relative `#include` path resolution in
        /// Ctrl+click navigation (see TryResolveAcrossIncludes/
        /// OpenFileViewer) - the control itself NEVER reads/writes
        /// from/to the disk on its own, that remains the business of the host
        /// window (see GetText/SetText).</summary>
        private string? _filePath;
        public string? FilePath { get => _filePath; set { _filePath = value; _conditionalSymbols = null; } }

        private readonly HashSet<int> _breakpoints = new();

        /// <summary>The current breakpoint lines (1-based, as in the
        /// rest of the editor) - READ-ONLY; to change use ToggleBreakpointAtCaret/
        /// ClearBreakpoints (which automatically raises BreakpointsChanged
        /// and updates margin + line background).</summary>
        public IReadOnlySet<int> Breakpoints => _breakpoints;

        /// <summary>Fires whenever the breakpoint set has changed
        /// (margin click/ToggleBreakpointAtCaret/ClearBreakpoints) - the host
        /// usually has to react to it with DebugSession.UpdateBreakpoints.</summary>
        public event Action? BreakpointsChanged;

        /// <summary>The live diagnostics currently shown in the editor (see LiveDiagnostics) - READ-ONLY, recomputed in the background after the text changed (see
        /// RequestDiagnostics). The line of an error of this document is where its text is NOW: a result that was computed for the text of a moment ago is carried through the
        /// changes since (EditLog), the squiggles move with the text. A diagnostic of an `#include`d file carries its file.</summary>
        public IReadOnlyList<Diagnostic> Diagnostics
        {
            get
            {
                var document = Editor.Document;
                var result = new List<Diagnostic>(_diagnostics.Count);
                foreach (var d in _diagnostics)
                    result.Add(_marks.TryGetValue(d, out int offset) ? d with { Line = document.GetLineByOffset(Math.Min(offset, document.TextLength)).LineNumber } : d);
                return result;
            }
        }

        /// <summary>How the diagnostics are computed: called on the UI thread with the text when a check is about to start (after the pause in typing), it takes what it needs
        /// (the other open documents, the project) and returns the analysis itself, which runs in the background (one analysis at a time, LiveDiagnostics.Gate). Default: the
        /// document alone (LiveDiagnostics.Analyze); a host with projects (MainWindow) knows the other files of the project.</summary>
        public Func<string, Func<CancellationToken, List<Diagnostic>>> DiagnosticsJob { get; set; }

        /// <summary>The pause in typing after which the document is checked again.</summary>
        public static TimeSpan DiagnosticsDelay { get; set; } = TimeSpan.FromMilliseconds(400);

        /// <summary>The check of this document is waiting or running (its result has not come yet).</summary>
        public bool IsChecking => _check.IsBusy;

        /// <summary>Directory of this document (for relative `#include`
        /// paths) - `null` as long as it has never been saved/opened (then the
        /// working directory applies).</summary>
        public string? BaseDirectory => FilePath == null ? null : Path.GetDirectoryName(Path.GetFullPath(FilePath));

        /// <summary>True as soon as the text has been changed since loading/the last save
        /// (for the asterisk in the tab title and the prompt when
        /// closing).</summary>
        public bool IsModified { get; private set; }
        public bool IsReadOnly => false;

        /// <summary>Fires when IsModified has changed.</summary>
        public event Action? ModifiedChanged;

        /// <summary>The host has saved the current text.</summary>
        public void MarkSaved() => SetModified(false);

        private void SetModified(bool value)
        {
            if (IsModified == value) return;
            IsModified = value;
            ModifiedChanged?.Invoke();
        }

        private bool _loading;

        /// <summary>Fires whenever Diagnostics has changed - the
        /// host usually shows that in a list of its own.</summary>
        public event Action? DiagnosticsChanged;

        /// <summary>Fires on EVERY cursor movement with the new 1-based
        /// line - for a status bar display in the host.</summary>
        public event Action<int>? CaretLineChanged;

        /// <summary>The line currently halted by the debugger (highlighted
        /// yellow), `null` if none - set by the host (see
        /// MainWindow/ProjectWindow after every step/stop). Unlike
        /// before, ONLY sets the background renderer and triggers
        /// a repaint (TextView.Redraw) - NO document rebuild
        /// needed any more, see the class documentation.</summary>
        public int? HighlightedLine
        {
            get => _highlightedLine;
            set
            {
                _highlightedLine = value;
                _lineBackground.HighlightedLine = value;
                Editor.TextArea.TextView.Redraw();
            }
        }
        private int? _highlightedLine;

        // Highlighting and the live error analysis run in the background after a pause in typing (BackgroundCheck: the newest request wins, a stale result never
        // overwrites a newer one); what they computed for the text of a moment ago is carried into the current text through the changes since (_edits). Until the
        // new highlighting comes, the old one moves with the text (HighlightingColorizer.Spans are shifted on every change), so a keystroke itself costs no lexing.
        private readonly BackgroundCheck<(List<HighlightSpan> Spans, long Version)> _highlight;
        private readonly BackgroundCheck<(List<Diagnostic> Found, long Version, string Text, string? Shape, List<(int Start, int End)>? Inactive)> _check;
        private readonly EditLog _edits = new();
        private List<Diagnostic> _diagnostics = new();
        /// <summary>Where the diagnostics of this document are now (an offset in the line, carried through every change): the squiggles, the margin and the lines of Diagnostics.</summary>
        private Dictionary<Diagnostic, int> _marks = new(ReferenceEqualityComparer.Instance);

        private readonly HighlightingColorizer _colorizer = new();
        private readonly ErrorSquiggleRenderer _errorSquiggles = new();
        private readonly LineBackgroundRenderer _lineBackground = new();
        private readonly BreakpointMargin _breakpointMargin = new();

        private CompletionWindow? _completionWindow;

        public ScriptEditorControl()
        {
            InitializeComponent();

            // over `forge serve` (docs/spec/FORGE_SERVE.md); without a server no diagnostics
            DiagnosticsJob = source => { string? dir = BaseDirectory; string path = ServeDocuments.PathOf(FilePath, this); return _ => ServeDocuments.Analyze(path, source, dir) ?? new List<Diagnostic>(); };
            void Post(Action action) => Dispatcher.UIThread.Post(action, DispatcherPriority.Background);
            _highlight = new BackgroundCheck<(List<HighlightSpan>, long)>(Post) { DeliverSuperseded = true };
            _highlight.Completed += (r, _) => OnHighlighted(r.Spans, r.Version);
            _check = new BackgroundCheck<(List<Diagnostic>, long, string, string?, List<(int, int)>?)>(Post, LiveDiagnostics.Gate) { DeliverSuperseded = true, Priority = () => CheckPriority?.Invoke() ?? 0 };
            _check.Completed += (r, _) => { OnChecked(r.Found, r.Version, r.Text, r.Shape); OnInactive(r.Inactive, r.Version, r.Text); };
            _check.Failed += (ex, _) => EditorTiming.Log("diagnostics failed: " + ex.Message);

            Editor.TextArea.TextView.LineTransformers.Add(_colorizer);
            Editor.TextArea.TextView.BackgroundRenderers.Add(_lineBackground);
            Editor.TextArea.TextView.BackgroundRenderers.Add(_errorSquiggles);
            // Index 0 = far left, thus before the line-number column
            // (inserted automatically by ShowLineNumbers="True") - breakpoint dot,
            // then line number, then text, as is common in most IDEs.
            Editor.TextArea.LeftMargins.Insert(0, _breakpointMargin);
            _breakpointMargin.LineClicked += ToggleBreakpoint;

            Editor.TextChanged += Editor_TextChanged;
            Editor.Document.Changed += (_, e) => OnDocumentChanged(new TextEdit(e.Offset, e.RemovalLength, e.InsertionLength));
            Editor.TextArea.Caret.PositionChanged += (_, _) => CaretLineChanged?.Invoke(GetCaretLine());
            Editor.TextArea.TextEntered += Editor_TextEntered;
            // tunnelling handlers: they see the event before the editor does (and may mark it as handled)
            Editor.AddHandler(PointerPressedEvent, Editor_PointerPressed, RoutingStrategies.Tunnel);
            Editor.AddHandler(KeyDownEvent, Editor_KeyDown, RoutingStrategies.Tunnel);

            _searchPanel = AvaloniaEdit.Search.SearchPanel.Install(Editor);
            EditorTheme.Apply(Editor, _searchPanel);
            Editor.ContextMenu = BuildContextMenu();


            // Documentation tooltips (`///` comments): a short pause with the caret on a symbol, or the mouse resting on one.
            _caretTipTimer = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(500) };
            _caretTipTimer.Tick += (_, _) =>
            {
                _caretTipTimer.Stop();
                ShowCaretDocTip();
            };
            Editor.TextArea.Caret.PositionChanged += (_, _) => OnCaretOrTextChanged();
            Editor.TextArea.TextView.PointerHover += TextView_PointerHover;
            Editor.TextArea.TextView.PointerHoverStopped += (_, _) =>
            {
                if (_docTipKind == DocTipKind.Hover) CloseDocTip();
            };
            // Scrolling moves the text under a tooltip: a call tooltip is placed again, the others are closed.
            Editor.TextArea.TextView.ScrollOffsetChanged += (_, _) =>
            {
                if (_docTipKind == DocTipKind.Call) { _callTipKey = null; UpdateCallTip(); }
                else CloseDocTip();
            };
            Editor.LostFocus += (_, _) =>
            {
                _caretTipTimer.Stop();
                CloseDocTip();
            };
            DetachedFromVisualTree += (_, _) =>
            {
                _caretTipTimer.Stop();
                CloseDocTip();
            };

            SetText(string.Empty);
            IsModified = false;
        }

        // -----------------------------------------------------------
        // Documentation tooltips: the `///` comment above a class, field, property or method is shown as a tooltip
        // when the caret rests on its name, when the mouse hovers over it, and next to the completion list
        // (see FireCompletionData). Where a symbol is declared and what it is comes from NavigationEngine.
        // -----------------------------------------------------------

        private readonly DispatcherTimer _caretTipTimer;
        private Popup? _docTip;

        /// <summary>Why the tooltip is open: while the arguments of a call are typed (stays until the call is closed),
        /// because the caret rested on a symbol, or because the mouse hovers over one.</summary>
        private enum DocTipKind { None, Call, Rest, Hover }
        private DocTipKind _docTipKind;
        private (int ParenOffset, string Header)? _callTipKey;

        /// <summary>Counts the changes of any script (and of the project): the symbols that come from other files of the project are looked up again after one.</summary>
        public static int TextVersion { get; private set; }

        /// <summary>Counts the changes of the workspace (projects, their files, the disk): which files belong to the project of a document.</summary>
        public static int WorkspaceVersion { get; private set; }

        public static void NoteProjectChanged() { TextVersion++; WorkspaceVersion++; }

        /// <summary>The TextVersion at which what this document knows of the other files (ContextFiles, ColorizedMembers) was taken. A change of this document's own
        /// text keeps it valid (it says nothing new about the others): typing does not make every keystroke ask the project for its files again.</summary>
        private int _projectStamp = -1;
        private string? _contextKey;
        private List<(string Path, string Text)>? _contextFiles;

        /// <summary>The other files of the project and the files `source` includes - what the symbol index knows besides the document; taken again only when the project (or
        /// another document) changed, or the `#import`/`#include` lines of the document did.</summary>
        private List<(string Path, string Text)> ContextFiles(string source)
        {
            string key = string.Join("\n", ImportedPreludes.FindImportNames(source)) + "\0" + string.Join("\n", IncludeLines(source));
            if (_contextFiles != null && _projectStamp == TextVersion && _contextKey == key) return _contextFiles;
            using var timing = EditorTiming.Measure("context files (project, includes)");
            _contextFiles = (ProjectFilesProvider?.Invoke() ?? Array.Empty<(string, string)>()).Concat(IncludedScripts(source)).ToList();
            _contextKey = key;
            if (_projectStamp != TextVersion) _memberColors = null;
            _projectStamp = TextVersion;
            return _contextFiles;
        }

        private static readonly System.Text.RegularExpressions.Regex IncludeLine = new("^\\s*#include\\s+\"([^\"]+)\"", System.Text.RegularExpressions.RegexOptions.Multiline | System.Text.RegularExpressions.RegexOptions.Compiled);

        private static IEnumerable<string> IncludeLines(string source) => IncludeLine.Matches(source).Select(m => m.Groups[1].Value);

        private HashSet<string>? _projectPaths;
        private int _projectPathsVersion = -1;

        /// <summary>Whether the file at `path` is one of the files this document is checked with (another file of its project, a file of a library it imports): a change of it
        /// may change the errors here. Taken again after the workspace changed.</summary>
        public bool DependsOn(string path)
        {
            if (_projectPaths == null || _projectPathsVersion != WorkspaceVersion)
            {
                _projectPaths = new HashSet<string>((ProjectFilesProvider?.Invoke() ?? Array.Empty<(string, string)>()).Select(f => f.Path), fire.Projects.ProjectFiles.PathComparer);
                _projectPathsVersion = WorkspaceVersion;
            }
            return _projectPaths.Contains(path);
        }

        /// <summary>The other files of the project the document belongs to (path and text), and the libraries it imports: their classes, enums and namespaces are known here without
        /// `#include`, as they are to the build. null: the document stands alone.</summary>
        public Func<IReadOnlyList<(string Path, string Text)>>? ProjectFilesProvider { get; set; }

        private Dictionary<string, int>? _memberColors;

        /// <summary>The members with `[Colorize ...]` in the other files of the project and in the files this one includes (a circuit generated from a `.biscuit`
        /// colors its ports): name -> 0xRRGGBB. Looked up again after the project changed.</summary>
        private Dictionary<string, int> ColorizedMembers(string source)
        {
            var files = ContextFiles(source);   // (taken again when the project changed: then the colors are collected again, too)
            if (_memberColors != null && ReferenceEquals(_memberColorsFiles, files)) return _memberColors;
            using var timing = EditorTiming.Measure("colorized members");
            var colors = new Dictionary<string, int>(StringComparer.Ordinal);
            try
            {
                // the other files of the project, and #include "Amp.biscuit" (or a .fire file) next to this one
                foreach (var (_, text) in files) ColorizeAttributes.Collect(text, colors);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { }
            _memberColors = colors;
            _memberColorsFiles = files;
            return colors;
        }

        private List<(string Path, string Text)>? _memberColorsFiles;

        private static readonly Dictionary<string, (DateTime Written, string Text)> IncludedScriptCache = new(StringComparer.Ordinal);

        /// <summary>The files that `source` takes in with `#include "..."` (next to this one), as script: a markup file (`.fxml`, `.biscuit`) as the script
        /// generated from it, as the build sees it. A file that is missing, unreadable or broken markup is left out. Read again when it was written.</summary>
        private List<(string Path, string Text)> IncludedScripts(string source)
        {
            var result = new List<(string, string)>();
            foreach (System.Text.RegularExpressions.Match m in System.Text.RegularExpressions.Regex.Matches(source, "^\\s*#include\\s+\"([^\"]+)\"", System.Text.RegularExpressions.RegexOptions.Multiline))
            {
                try
                {
                    string path = Path.GetFullPath(Path.Combine(BaseDirectory ?? "", m.Groups[1].Value));
                    if (!File.Exists(path)) continue;
                    var written = File.GetLastWriteTimeUtc(path);
                    string text;
                    lock (IncludedScriptCache)
                        if (IncludedScriptCache.TryGetValue(path, out var known) && known.Written == written) { result.Add((path, known.Text)); continue; }
                    text = File.ReadAllText(path);
                    if (fire.UI.Markup.MarkupFiles.IsGenerated(path))
                    {
                        try { text = fire.UI.Markup.MarkupFiles.GenerateScript(path, text); }
                        catch (fire.UI.Markup.MarkupException) { continue; }
                    }
                    lock (IncludedScriptCache) IncludedScriptCache[path] = (written, text);
                    result.Add((path, text));
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException or NotSupportedException) { }
            }
            return result;
        }

        /// <summary>`now` is `before` with only the identifier that ends at `caret` changed (typed on, shortened, replaced by another one).</summary>
        internal static bool OnlyWordAtCaretDiffers(string before, string now, int caret)
        {
            static bool IsWord(char c) => char.IsLetterOrDigit(c) || c == '_';
            if (caret < 0 || caret > now.Length) return false;
            int start = caret;
            while (start > 0 && IsWord(now[start - 1])) start--;
            int suffix = now.Length - caret;
            int middle = before.Length - start - suffix;
            if (middle < 0) return false;
            if (string.CompareOrdinal(before, 0, now, 0, start) != 0) return false;
            if (string.CompareOrdinal(before, before.Length - suffix, now, caret, suffix) != 0) return false;
            for (int i = start; i < start + middle; i++) if (!IsWord(before[i])) return false;
            return true;
        }

        private bool TryGetDoc(int offset, out string header, out DocComment doc)
        {
            string source = CurrentText();
            // over `forge serve`
            var (_, symbol) = ServeDocuments.Hover(ServeDocuments.PathOf(FilePath, this), source, offset, ContextFiles(source));
            if (symbol?.Documentation is { } found)
            {
                header = symbol.Header;
                doc = found;
                return true;
            }
            header = string.Empty;
            doc = null!;
            return false;
        }

        private void ShowDocTip(DocTipKind kind, string header, DocComment doc, double x, double y)
        {
            CloseDocTip();
            var tip = DocToolTip.Create(header, doc);
            tip.PlacementTarget = Editor.TextArea.TextView;
            tip.Placement = PlacementMode.BottomEdgeAlignedLeft;
            tip.PlacementRect = new Rect(x, y, 1, 1);
            tip.IsOpen = true;
            _docTip = tip;
            _docTipKind = kind;
        }

        private void CloseDocTip()
        {
            _callTipKey = null;
            _docTipKind = DocTipKind.None;
            if (_docTip == null) return;
            _docTip.IsOpen = false;
            _docTip = null;
        }

        /// <summary>Caret moved or text changed: keep (or update) the tooltip of an open call, otherwise close a resting-caret tooltip
        /// and start waiting for the caret to rest on a symbol.</summary>
        private void OnCaretOrTextChanged()
        {
            bool inCall = UpdateCallTip();
            if (_docTipKind == DocTipKind.Rest) CloseDocTip();
            _caretTipTimer.Stop();
            if (!inCall) _caretTipTimer.Start();
        }

        /// <summary>While the arguments of `Foo(` / `new Foo(` are typed the documentation of the called method or constructor stays open (above the line, so it does
        /// not cover the completion list) until the call is closed with `)`. Returns whether the caret is inside a call at all.</summary>
        private bool UpdateCallTip()
        {
            if (!Editor.IsKeyboardFocusWithin && _docTipKind != DocTipKind.Call) return false;
            string source = CurrentText();
            var call = NavigationEngine.FindOpenCall(source, Editor.CaretOffset);
            if (call == null)
            {
                if (_docTipKind == DocTipKind.Call) CloseDocTip();
                return false;
            }

            var (_, symbol) = ServeDocuments.Signature(ServeDocuments.PathOf(FilePath, this), source, Editor.CaretOffset, ContextFiles(source));
            if (symbol?.Documentation is not { } doc)
            {
                if (_docTipKind == DocTipKind.Call) CloseDocTip();
                return true;
            }

            var key = (call.ParenOffset, symbol.Header);
            if (_docTipKind == DocTipKind.Call && _callTipKey == key) return true; // same call, same overload: leave it alone

            var textView = Editor.TextArea.TextView;
            var line = Editor.Document.GetLineByOffset(call.ParenOffset);
            var nameLocation = Editor.Document.GetLocation(Math.Max(line.Offset, call.ParenOffset - 1));
            var lineTop = textView.GetVisualPosition(new TextViewPosition(nameLocation), VisualYPosition.LineTop) - textView.ScrollOffset;
            var lineBottom = textView.GetVisualPosition(new TextViewPosition(nameLocation), VisualYPosition.LineBottom) - textView.ScrollOffset;

            ShowDocTip(DocTipKind.Call, symbol.Header, doc, lineTop.X, lineTop.Y);
            if (_docTip != null)
            {
                _docTip.Placement = PlacementMode.TopEdgeAlignedLeft;
                _docTip.PlacementRect = new Rect(lineTop.X, lineTop.Y, 1, Math.Max(1, lineBottom.Y - lineTop.Y));
            }
            _callTipKey = key;
            return true;
        }

        private void ShowCaretDocTip()
        {
            if (!Editor.IsKeyboardFocusWithin || _completionWindow != null || Editor.SelectionLength > 0) return;
            if (!TryGetDoc(Editor.CaretOffset, out string header, out DocComment doc)) return;

            var textView = Editor.TextArea.TextView;
            var below = textView.GetVisualPosition(Editor.TextArea.Caret.Position, VisualYPosition.LineBottom) - textView.ScrollOffset;
            ShowDocTip(DocTipKind.Rest, header, doc, below.X, below.Y + 2);
        }

        private void TextView_PointerHover(object? sender, PointerEventArgs e)
        {
            var textView = Editor.TextArea.TextView;
            var position = Editor.GetPositionFromPoint(e.GetPosition(Editor));
            if (position == null) return;

            // on a squiggled line: what is wrong there (the squiggle alone does not say it)
            if (DiagnosticsOnLine(position.Value.Line) is { Count: > 0 } here)
            {
                ShowDiagnosticsTip(here, e.GetPosition(textView));
                return;
            }

            // The identifier under the mouse, and only if the mouse really is over its text (not in the empty space behind the line).
            int offset = Editor.Document.GetOffset(position.Value.Location);
            var (start, end) = IdentifierAround(offset);
            if (start >= end) return;
            var startPos = new TextViewPosition(Editor.Document.GetLocation(start));
            var endPos = new TextViewPosition(Editor.Document.GetLocation(end));
            var left = textView.GetVisualPosition(startPos, VisualYPosition.LineTop) - textView.ScrollOffset;
            var right = textView.GetVisualPosition(endPos, VisualYPosition.LineTop) - textView.ScrollOffset;
            var bottom = textView.GetVisualPosition(startPos, VisualYPosition.LineBottom) - textView.ScrollOffset;
            var mouse = e.GetPosition(textView);
            if (mouse.X < left.X || mouse.X > right.X || mouse.Y < left.Y || mouse.Y > bottom.Y) return;

            if (!TryGetDoc(start, out string header, out DocComment doc)) return;
            ShowDocTip(DocTipKind.Hover, header, doc, mouse.X + 8, mouse.Y + 18);
        }

        private void ShowDiagnosticsTip(List<Diagnostic> diagnostics, Point mouse)
        {
            CloseDocTip();
            var panel = new StackPanel { MaxWidth = 560 };
            foreach (var d in diagnostics.Take(6))
                panel.Children.Add(new TextBlock
                {
                    Text = (d.IsError ? "error " : "warning ") + (d.Code.Length > 0 ? d.Code + ": " : "") + d.Message,
                    Foreground = d.IsError ? EditorTheme.ErrorMark : EditorTheme.WarningMark,
                    TextWrapping = Avalonia.Media.TextWrapping.Wrap,
                    Margin = new Thickness(0, 1, 0, 1),
                });
            var tip = new Popup
            {
                Child = new Border { Background = EditorTheme.DarkSurface, BorderBrush = EditorTheme.Border, BorderThickness = new Thickness(1), Padding = new Thickness(8, 6, 8, 6), Child = panel },
                IsLightDismissEnabled = false,
                Focusable = false,
                PlacementTarget = Editor.TextArea.TextView,
                Placement = PlacementMode.BottomEdgeAlignedLeft,
                PlacementRect = new Rect(mouse.X + 8, mouse.Y + 18, 1, 1),
            };
            tip.IsOpen = true;
            _docTip = tip;
            _docTipKind = DocTipKind.Hover;
        }

        /// <summary>Start and end offsets of the identifier that contains or touches `offset` (start == end: none).</summary>
        private (int Start, int End) IdentifierAround(int offset)
        {
            var document = Editor.Document;
            bool IsIdent(char c) => char.IsLetterOrDigit(c) || c == '_';
            int start = offset, end = offset;
            while (start > 0 && IsIdent(document.GetCharAt(start - 1))) start--;
            while (end < document.TextLength && IsIdent(document.GetCharAt(end))) end++;
            return (start, end);
        }

        // -----------------------------------------------------------
        // Text-Zugriff
        // -----------------------------------------------------------

        public string GetText() => CurrentText();

        private string? _textCache;
        private long _textCacheVersion = -1;

        /// <summary>The text, taken from the document once per change: the call tooltip, the completion, the checks and the host (OpenTexts) all ask for it after a keystroke - each
        /// Editor.Text built the whole string anew (a file of 60 000 characters: a large object for the garbage collector every time).</summary>
        private string CurrentText()
        {
            if (_textCache == null || _textCacheVersion != _edits.Version)
            {
                _textCache = Editor.Text;
                _textCacheVersion = _edits.Version;
            }
            return _textCache;
        }

        public void SetText(string text)
        {
            Editor.Text = text;
            _edits.Reset();   // (a result for the text before cannot be carried into this one: it is dropped, the new check follows)
            _marks = new Dictionary<Diagnostic, int>(ReferenceEqualityComparer.Instance);
            RecomputeHighlighting();
            RequestDiagnostics(TimeSpan.FromMilliseconds(50));
        }

        /// <summary>Resets the editor text and also discards
        /// breakpoints/diagnostics/highlighting - for "new file"/"another
        /// file opened" in the host (unlike SetText, which deliberately discards NOTHING
        /// of that).</summary>
        public void ResetTo(string text, string? filePath)
        {
            FilePath = filePath;
            _breakpoints.Clear();
            _check.Cancel();
            _diagnostics = new List<Diagnostic>();
            _marks = new Dictionary<Diagnostic, int>(ReferenceEqualityComparer.Instance);
            UpdateMarkLines();
            _highlightedLine = null;
            _lineBackground.HighlightedLine = null;
            RefreshBreakpointDisplay();
            _loading = true;
            try { SetText(text); }
            finally { _loading = false; }
            SetModified(false);
            BreakpointsChanged?.Invoke();
            DiagnosticsChanged?.Invoke();
        }

        /// <summary>A check found that what the other files can see of this one changed (DeclarationShape: a declaration, a signature, an `#import`, not only the body of a
        /// function): the host checks the files that depend on it again (MainWindow). Not raised for the first check of the text (nothing changed for the others).</summary>
        public event Action? DeclarationsChanged;

        /// <summary>The place of this document's checks at the gate of the analyses (LiveDiagnostics.ActivePriority, ...); asked when a check gets to it.</summary>
        public Func<int>? CheckPriority { get; set; }

        /// <summary>The document was closed: no check of it runs or delivers any more.</summary>
        public void CancelChecks()
        {
            _check.Cancel();
            _highlight.Cancel();
        }

        // what the other files see of the text as the last check found it (DeclarationShape; null: not known yet)
        private string? _shape;

        private void Editor_TextChanged(object? sender, EventArgs e)
        {
            using var timing = EditorTiming.Measure("text changed (handler)");
            // (this document's own change says nothing new about the other files: what it knows of them stays valid)
            bool fresh = _projectStamp == TextVersion;
            TextVersion++;
            if (fresh) _projectStamp = TextVersion;
            if (_docTipKind == DocTipKind.Hover) CloseDocTip();
            OnCaretOrTextChanged();
            if (!_loading) SetModified(true);
            if (!_loading)
            {
                RequestDiagnostics(DiagnosticsDelay);
                RequestHighlighting(TimeSpan.FromMilliseconds(120));
            }

            // Runs on EVERY text change, also deletion (Backspace/Del) -
            // TextEntered (see below) fires ONLY for text
            // actually inserted, so it does not see deletions at all. Recompute an already
            // open popup here EXPLICITLY and close it if necessary,
            // instead of relying on AvalonEdit's own internal "filter while
            // typing on" logic - exactly THAT was
            // presumably the cause of the list often neither opening
            // reliably nor closing reliably again.
            if (_completionWindow != null)
                ShowOrUpdateCompletion(closeIfEmpty: true);
        }

        // -----------------------------------------------------------
        // Auto-completion (IntelliSense) - see ScriptSymbolIndex/
        // CompletionEngine for the actual logic, here only the UI
        // connection to AvalonEdit's CompletionWindow. Keyboard control
        // (arrow keys/Enter/Tab/Escape) in the open window is handled
        // entirely by AvalonEdit itself - the continuous narrowing of the
        // list while typing on, however, NOT reliably enough (see
        // Editor_TextChanged), which is why everything is explicitly
        // recomputed on every change: Editor_TextEntered opens (only at the start of an
        // identifier or after '.'), Editor_TextChanged keeps an already
        // open popup in sync with the current text and closes it as soon as
        // nothing matches any more.
        // -----------------------------------------------------------

        private void Editor_KeyDown(object? sender, KeyEventArgs e)
        {
            // Ctrl+Space: trigger completion manually, also without a
            // preceding '.' (general identifier completion).
            EditorTiming.KeyIn(TopLevel.GetTopLevel(this));
            if (e.Key == Key.Escape) CloseDocTip();
            if (e.Key == Key.Space && e.KeyModifiers == KeyModifiers.Control)
            {
                ShowOrUpdateCompletion(closeIfEmpty: true);
                e.Handled = true;
            }
            else if (e.Key == Key.F12 && e.KeyModifiers == KeyModifiers.None)
            {
                GoToDefinition();
                e.Handled = true;
            }
            else if (e.Key == Key.C && e.KeyModifiers == (KeyModifiers.Control | KeyModifiers.Shift)) // layout-independent (Ctrl+/ does not exist on German keyboards)
            {
                ToggleComment();
                e.Handled = true;
            }
        }

        private void Editor_TextEntered(object? sender, TextInputEventArgs e)
        {
            // An already open popup is updated by Editor_TextChanged
            // (which fires for EVERY change, also this
            // insertion here - computing twice for the same character is
            // thereby avoided).
            if (_completionWindow != null) return;
            if (string.IsNullOrEmpty(e.Text)) return;

            char c = e.Text[^1];
            bool isIdentifierChar = char.IsLetter(c) || c == '_';
            if (c != '.' && !isIdentifierChar) return;

            if (isIdentifierChar)
            {
                // Trigger only at the START of an identifier (the character before it
                // is itself not an identifier character) - otherwise every
                // further letter in the middle of an already fully typed
                // word would tear open a popup again.
                int before = Editor.CaretOffset - 2;
                if (before >= 0)
                {
                    char prev = Editor.Document.GetCharAt(before);
                    if (char.IsLetterOrDigit(prev) || prev == '_') return;

                }
            }

            ShowOrUpdateCompletion(closeIfEmpty: true);
        }

        private void ShowOrUpdateCompletion(bool closeIfEmpty)
        {
            using var timing = EditorTiming.Measure("completion");
            string source = CurrentText();
            int offset = Editor.CaretOffset;

            // Already typed prefix (identifier characters immediately before
            // the cursor) - AvalonEdit is to REPLACE that, not only
            // insert behind it (the same prefix logic as before in AcceptCompletion).
            int start = offset - 1;
            while (start >= 0 && (char.IsLetterOrDigit(source[start]) || source[start] == '_')) start--;
            start++;

            // The list was open and the word ended (a blank, an operator, `;`): it closes - a new list of everything for no word at all (built anew with all its items for
            // every such key, 30 ms each) helps nobody. After `.` (the members), `(` and `,` (the named arguments) it is built for the new place.
            if (_completionWindow != null && start == offset && !(offset > 0 && source[offset - 1] is '.' or '(' or ','))
            {
                _completionWindow.Close();
                return;
            }

            List<CompletionItem>? items;
            // over `forge serve` (the server keeps the document's index and the indexes of the other files); without a server no suggestions
            using (EditorTiming.Measure("  suggestions (forge serve)")) items = ServeDocuments.Complete(ServeDocuments.PathOf(FilePath, this), source, offset, ContextFiles(source));
            items ??= new List<CompletionItem>();

            if (items.Count == 0)
            {
                if (closeIfEmpty) _completionWindow?.Close();
                return;
            }

            // the list is open for this word and still has something for it: the list narrows itself as the word is typed on (CompletionList filters its items) - a new popup
            // with all the items for every letter cost 20-40 ms of every keystroke
            if (_completionWindow is { } open && open.StartOffset == start && offset >= start) return;

            items = items.OrderByDescending(i => i.Score).ToList();

            _completionWindow?.Close();
            var window = new CompletionWindow(Editor.TextArea) { StartOffset = start, EndOffset = offset };
            window.CompletionList.ListBox.Background = EditorTheme.DarkSurface;
            window.CompletionList.ListBox.Foreground = EditorTheme.Text;
            foreach (var item in items)
                window.CompletionList.CompletionData.Add(new FireCompletionData(item));

            if (items[0].Score > 0.6f)
                window.CompletionList.SelectedItem = window.CompletionList.CompletionData[0];

            window.Closed += (_, _) =>
            {
                if (_completionWindow == window) _completionWindow = null;
            };
            _completionWindow = window;
            window.Show();
        }

        // -----------------------------------------------------------
        // Syntax highlighting/error squiggles - see
        // EditorRendering.HighlightingColorizer for the actual
        // character logic, here only trigger recomputing + redrawing.
        // -----------------------------------------------------------

        private ISet<string>? _conditionalSymbols;

        /// <summary>More symbols of `#if` (those that the settings of the project add), asked whenever the symbols are computed; null: none.</summary>
        public Func<IReadOnlyList<string>?>? ExtraDefines { get; set; }

        /// <summary>The symbols of `#if` for the configuration this script is built with (the nearest fire.native.json: engine, target, defines; without one the VM on this machine) -
        /// the branches that are not taken are greyed out. Cached; <see cref="InvalidateConditionalSymbols"/> after the settings changed.</summary>
        private ISet<string> ConditionalSymbolsForView()
        {
            if (_conditionalSymbols != null) return _conditionalSymbols;
            try
            {
                var config = FilePath != null ? fire.Tooling.NativeConfig.FindFor(FilePath) : new fire.Tooling.NativeConfig();
                bool native = string.Equals(config.Engine, "native", StringComparison.OrdinalIgnoreCase);
                var target = config.ResolveTarget();
                _conditionalSymbols = native
                    ? fire.Tooling.ConditionalSymbols.For(target, "native", target.FloatWidth, target.Native.Defines)
                    : fire.Tooling.ConditionalSymbols.For(null, fire.Tooling.ConditionalSymbols.DefaultEngine, null, target.Native.Defines);
            }
            catch (Exception)
            {
                _conditionalSymbols = fire.Tooling.ConditionalSymbols.For(null);   // an unreadable configuration: the build reports it, the editor assumes the defaults
            }
            if (ExtraDefines?.Invoke() is { Count: > 0 } extra)
            {
                var all = new HashSet<string>(_conditionalSymbols);
                foreach (var d in extra) all.Add(d);
                _conditionalSymbols = all;
            }
            return _conditionalSymbols;
        }

        /// <summary>Checks the script again now (after the installed packages or the project changed: what was remembered of earlier checks does not count).</summary>
        public void Revalidate()
        {
            LiveDiagnostics.Invalidate();
            ServeDocuments.Invalidate();
            _contextFiles = null;
            RequestDiagnostics(TimeSpan.FromMilliseconds(50));
        }

        /// <summary>Checks the script again after `delay` (another file it depends on changed).</summary>
        public void ScheduleDiagnostics(TimeSpan delay) => RequestDiagnostics(delay);

        public void InvalidateConditionalSymbols()
        {
            _conditionalSymbols = null;
            if (!UsesHostSymbols()) _inactive = null;   // (another configuration: forge serve's lines do not count, spark's own rule greys)
            RecomputeHighlighting();
        }

        /// <summary>The highlighting of the whole text, now (opening a file, other `#if` symbols); while typing it comes from the background (RequestHighlighting).</summary>
        private void RecomputeHighlighting()
        {
            using var timing = EditorTiming.Measure($"highlighting {Path.GetFileName(FilePath)}");
            string text = CurrentText();
            var spans = SyntaxHighlighter.Highlight(text, ConditionalSymbolsForView(), InactiveLinesNow());
            ColorizeAttributes.Apply(spans, text, ColorizedMembers(text), ColorizeAttributes.Collect(text));
            _highlight.Cancel();   // (one that was asked for before is older than this)
            _colorizer.Spans = spans;
            Editor.TextArea.TextView.Redraw();
        }

        private void RequestHighlighting(TimeSpan delay)
        {
            _highlight.Request(() =>
            {
                // (on the UI thread, once per pause: the text, the symbols of `#if` and the colors of the project; the lexing itself runs in the background)
                string text = CurrentText();
                long version = _edits.Version;
                var symbols = ConditionalSymbolsForView();
                var inactive = InactiveLinesNow();
                var colors = ColorizedMembers(text);
                string? name = Path.GetFileName(FilePath);
                return _ =>
                {
                    using var timing = EditorTiming.Measure($"highlighting {name} (background)");
                    var spans = SyntaxHighlighter.Highlight(text, symbols, inactive);
                    ColorizeAttributes.Apply(spans, text, colors, ColorizeAttributes.Collect(text));
                    return (spans, version);
                };
            }, delay);
        }

        // ---- the lines `#if` leaves out (forge serve's `inactive`) ----------------------------------------------------------------------------------------------------

        /// <summary>Where the lines are that forge serve said `#if` leaves out (from the start of the first to the end of the last line of each range, carried through every
        /// change); null: the server did not say (none, an old one, another configuration) - the highlighter's own rule (ConditionalSymbols.InactiveLines) greys then.</summary>
        private List<(int Start, int End)>? _inactive;

        /// <summary>The lines forge serve greys now (1-based, both included) - the tests and the screenshots.</summary>
        public IReadOnlyList<(int Start, int End)>? InactiveLines
        {
            get
            {
                if (_inactive == null) return null;
                var document = Editor.Document;
                return _inactive.Select(r => (document.GetLineByOffset(Math.Min(r.Start, document.TextLength)).LineNumber,
                    document.GetLineByOffset(Math.Min(r.End, document.TextLength)).LineNumber)).ToList();
            }
        }

        /// <summary>Is the configuration of `#if` of this script the one forge serve's `inactive` answers for (the VM on this machine, no defines of a target or of the
        /// project)?</summary>
        private bool UsesHostSymbols()
        {
            var symbols = ConditionalSymbolsForView();
            return symbols.SetEquals(fire.Tooling.ConditionalSymbols.For(null));
        }

        /// <summary>Serve's inactive lines for the text of the document now (0-based flags per line), null when the highlighter decides itself.</summary>
        private bool[]? InactiveLinesNow()
        {
            if (_inactive == null || !UsesHostSymbols()) return null;
            var document = Editor.Document;
            var lines = new bool[document.LineCount];
            foreach (var (start, end) in _inactive)
            {
                int first = document.GetLineByOffset(Math.Min(start, document.TextLength)).LineNumber, last = document.GetLineByOffset(Math.Min(end, document.TextLength)).LineNumber;
                for (int l = first; l <= last && l <= lines.Length; l++) lines[l - 1] = true;
            }
            return lines;
        }

        /// <summary>A check brought serve's inactive lines of `text` (null: none known): kept where that text is now; the highlighting is asked again when they changed.</summary>
        private void OnInactive(List<(int Start, int End)>? lines, long version, string text)
        {
            if (!_edits.CanMap(version)) return;
            List<(int, int)>? ranges = null;
            if (lines != null)
            {
                var lineStarts = new List<int> { 0 };
                for (int i = 0; i < text.Length; i++) if (text[i] == '\n') lineStarts.Add(i + 1);
                ranges = new List<(int, int)>();
                int length = Editor.Document.TextLength;
                foreach (var (first, last) in lines)
                {
                    if (first < 1 || last < first || first > lineStarts.Count) continue;
                    int start = lineStarts[first - 1];
                    int end = last < lineStarts.Count ? lineStarts[last] - 1 : text.Length;   // (the end of the last line, without its line break)
                    ranges.Add((Math.Clamp(_edits.MapOffset(start, version), 0, length), Math.Clamp(_edits.MapOffset(Math.Max(start, end), version), 0, length)));
                }
            }
            bool same = (ranges == null && _inactive == null) || (ranges != null && _inactive != null && ranges.SequenceEqual(_inactive));
            _inactive = ranges;
            if (!same) RequestHighlighting(TimeSpan.Zero);
        }

        private void OnHighlighted(List<HighlightSpan> spans, long version)
        {
            if (!_edits.CanMap(version)) return;   // (the text was replaced since: its own highlighting is there)
            using var timing = EditorTiming.Measure("highlighting shown");
            _colorizer.Spans = _edits.MapSpans(spans, version);
            Editor.TextArea.TextView.Redraw();
        }

        /// <summary>Every change of the text: the highlighting, the squiggles and the places of the diagnostics move with it (until the next results come from the background).</summary>
        private void OnDocumentChanged(TextEdit edit)
        {
            _edits.Add(edit);
            // (in place: the list of a long file is not copied for every keystroke; the colorizer reads it on this thread only)
            if (_colorizer.Spans is List<HighlightSpan> spans && spans.Count > 0) EditLog.ShiftInPlace(spans, edit);
            if (_inactive is { Count: > 0 } inactive)
                for (int i = 0; i < inactive.Count; i++) inactive[i] = (EditLog.Map(inactive[i].Start, edit), EditLog.Map(inactive[i].End, edit));
            if (_marks.Count > 0)
            {
                foreach (var d in _marks.Keys.ToList()) _marks[d] = EditLog.Map(_marks[d], edit);
                UpdateMarkLines();
            }
        }

        /// <summary>Asks for a check of the document after `delay` (a pause in typing): the newest request wins (BackgroundCheck); the text and what the host needs are taken
        /// on the UI thread when the check starts, the analysis runs in the background.</summary>
        private void RequestDiagnostics(TimeSpan delay)
        {
            _check.Request(() =>
            {
                string text = CurrentText();
                long version = _edits.Version;
                Func<CancellationToken, List<Diagnostic>> job;
                using (EditorTiming.Measure($"diagnostics {Path.GetFileName(FilePath)}: snapshot")) job = DiagnosticsJob(text);
                string? name = Path.GetFileName(FilePath);
                // the lines `#if` leaves out, from forge serve (with the diagnostics: the server has this text now) - only for the configuration it knows: the VM on this machine
                string servePath = ServeDocuments.PathOf(FilePath, this);
                bool askInactive = UsesHostSymbols();
                return token =>
                {
                    using var timing = EditorTiming.Measure($"diagnostics {name} (background)");
                    var found = job(token);
                    var inactive = !askInactive ? null : text.IndexOf('#') < 0 ? new List<(int, int)>() : ServeDocuments.Inactive(servePath, text);
                    return (found, version, text, DeclarationShape.Of(text), inactive);
                };
            }, delay);
        }

        /// <summary>A check is done: its diagnostics are shown where their text is now. A diagnostic of another file (an `#include`d one) is listed with its file, not squiggled here.</summary>
        private void OnChecked(List<Diagnostic> found, long version, string text, string? shape)
        {
            if (!_edits.CanMap(version)) return;   // (the text was replaced since: the check of the new text follows)
            // what the other files see of this one changed: they are checked again (not for the first check: the host checked them with this text already)
            bool declarationsChanged = shape != null && _shape != null && !string.Equals(shape, _shape, StringComparison.Ordinal);
            if (shape != null) _shape = shape;
            using var timing = EditorTiming.Measure("diagnostics shown");
            var lineStarts = new List<int> { 0 };
            for (int i = 0; i < text.Length; i++) if (text[i] == '\n') lineStarts.Add(i + 1);
            string? own = null;
            try { if (FilePath != null) own = Path.GetFullPath(FilePath); } catch (Exception) { }
            var marks = new Dictionary<Diagnostic, int>(ReferenceEqualityComparer.Instance);
            var shown = new List<Diagnostic>(found.Count);
            int length = Editor.Document.TextLength;
            foreach (var d in found)
            {
                if (!IsOwnFile(d.File, own)) { shown.Add(d); continue; }
                var here = d.File != null ? d with { File = null } : d;
                shown.Add(here);
                if (here.Line < 1 || here.Line > lineStarts.Count) continue;
                // the place: where the text of the line begins (or the column of the error) - carried through the changes since the check took the text
                int start = lineStarts[here.Line - 1], end = here.Line < lineStarts.Count ? lineStarts[here.Line] : text.Length, at = start;
                while (at < end && (text[at] == ' ' || text[at] == '\t')) at++;
                if (here.Column > 1) at = Math.Max(at, Math.Min(end, start + here.Column - 1));
                marks[here] = Math.Clamp(_edits.MapOffset(at, version), 0, length);
            }
            _diagnostics = shown;
            _marks = marks;
            UpdateMarkLines(force: true);
            DiagnosticsChanged?.Invoke();
            if (declarationsChanged) DeclarationsChanged?.Invoke();
        }

        private static bool IsOwnFile(string? file, string? own)
        {
            if (file == null) return true;
            if (own == null) return false;
            try { return fire.Projects.ProjectFiles.PathComparer.Equals(Path.GetFullPath(file), own); }
            catch (Exception) { return false; }
        }

        /// <summary>The lines with an error / a warning for the squiggles and the margin, from where the diagnostics are now.</summary>
        private void UpdateMarkLines(bool force = false)
        {
            var document = Editor.Document;
            var errors = new HashSet<int>();
            var warnings = new HashSet<int>();
            foreach (var (d, offset) in _marks)
            {
                int line = document.GetLineByOffset(Math.Min(offset, document.TextLength)).LineNumber;
                if (d.IsError) errors.Add(line); else warnings.Add(line);
            }
            warnings.ExceptWith(errors);
            // (a keystroke that moves no squiggle to another line draws nothing again: a Redraw throws away every visual line of the view, all of them laid out anew)
            if (!force && errors.SetEquals(_errorSquiggles.ErrorLines) && warnings.SetEquals(_errorSquiggles.WarningLines)) return;
            _errorSquiggles.ErrorLines = errors;
            _errorSquiggles.WarningLines = warnings;
            _breakpointMargin.ErrorLines = errors;
            _breakpointMargin.WarningLines = warnings;
            _breakpointMargin.RedrawMargin();
            Editor.TextArea.TextView.InvalidateLayer(_errorSquiggles.Layer);
        }

        /// <summary>The messages of the diagnostics on a line (1-based) - the tooltip of a squiggled line.</summary>
        private List<Diagnostic> DiagnosticsOnLine(int line)
        {
            var document = Editor.Document;
            return _marks.Where(m => document.GetLineByOffset(Math.Min(m.Value, document.TextLength)).LineNumber == line).Select(m => m.Key).ToList();
        }

        // -----------------------------------------------------------
        // Ctrl+click navigation to definitions/includes (see
        // NavigationEngine for the actual resolution, FileViewerWindow
        // for showing ANOTHER file) - unchanged compared to the
        // old version, only the offset determination now uses AvalonEdit's
        // own, reliable GetPositionFromPoint/GetOffset instead of
        // TextPointer contortions.
        // -----------------------------------------------------------

        private void Editor_PointerPressed(object? sender, PointerPressedEventArgs e)
        {
            var point = e.GetCurrentPoint(Editor);
            // a right click puts the caret under the mouse for the context menu
            if (point.Properties.IsRightButtonPressed) { _contextOffset = Editor.PlaceCaretForContextMenu(e); return; }

            // Only Ctrl+click navigates - a normal click must still be able
            // to set the cursor/select text quite normally, without
            // accidentally jumping away.
            if (!point.Properties.IsLeftButtonPressed || (e.KeyModifiers & KeyModifiers.Control) == 0) return;

            var pos = Editor.GetPositionFromPoint(e.GetPosition(Editor));
            if (pos == null) return;

            int offset = Editor.Document.GetOffset(pos.Value.Location);
            if (GoToDefinitionAt(offset)) e.Handled = true;
        }

        /// <summary>Where a jump to the definition at `offset` would lead, null = nowhere.</summary>
        private NavigationTarget? FindDefinitionAt(int offset)
        {
            string source = CurrentText();
            // over `forge serve` (the server knows the other files of the project and the #included scripts)
            var (_, target) = ServeDocuments.Definition(ServeDocuments.PathOf(FilePath, this), source, offset, ContextFiles(source));
            return target;
        }

        /// <summary>Jumps to the definition of the symbol under the cursor (F12, menu "Go to definition").</summary>
        public void GoToDefinition() => GoToDefinitionAt(Editor.CaretOffset);

        /// <summary>Is there a definition for the symbol under the cursor? (for the menu)</summary>
        public bool CanGoToDefinition() => FindDefinitionAt(Editor.CaretOffset) != null;

        private bool GoToDefinitionAt(int offset)
        {
            var target = FindDefinitionAt(offset);
            if (target == null) return false;

            if (target.PreludeName != null)
            {
                ShowPreludeSource(target.PreludeName, target.Line);
                return true;
            }

            if (target.FilePath == null)
            {
                SetCaretByLineColumn(target.Line - 1, 0);
                ScrollToLine(target.Line);
                Editor.Focus();
                return true;
            }

            OpenFileViewer(target.FilePath, target.Line);
            return true;
        }

        // -----------------------------------------------------------
        // Context menu (right click)
        // -----------------------------------------------------------

        private int _contextOffset;

        private ContextMenu BuildContextMenu()
        {
            var entries = new List<EditorCommands.Entry?>
            {
                new() { Header = "Go to _Definition", Gesture = "F12 / Ctrl+Click", Execute = () => GoToDefinitionAt(_contextOffset), Enabled = () => FindDefinitionAt(_contextOffset) != null },
                null,
            };
            entries.AddRange(EditorCommands.StandardEntries(Editor, Find));
            entries.Add(null);
            entries.Add(new() { Header = "Toggle _Comment", Gesture = "Ctrl+Shift+C", Execute = ToggleComment });
            entries.Add(new() { Header = "Toggle _Breakpoint", Gesture = "F9", Execute = ToggleBreakpointAtCaret });
            return EditorCommands.BuildMenu(entries);
        }

        /// <summary>Toggles `//` in front of the lines of the selection (or the cursor line) on or off.</summary>
        public void ToggleComment()
        {
            var doc = Editor.Document;
            var lines = Editor.SelectedLines();
            var texts = lines.Select(l => doc.GetText(l.Offset, l.Length)).ToList();
            var filled = Enumerable.Range(0, lines.Count).Where(k => texts[k].Trim().Length > 0).ToList();
            if (filled.Count == 0) return;

            bool allCommented = filled.All(k => texts[k].TrimStart().StartsWith("//"));
            int indent = filled.Min(k => texts[k].Length - texts[k].TrimStart().Length);

            doc.BeginUpdate();
            try
            {
                for (int k = lines.Count - 1; k >= 0; k--)
                {
                    if (!filled.Contains(k)) continue;
                    int lead = texts[k].Length - texts[k].TrimStart().Length;
                    if (allCommented)
                    {
                        int len = texts[k].Substring(lead).StartsWith("// ") ? 3 : 2;
                        doc.Remove(lines[k].Offset + lead, len);
                    }
                    else
                    {
                        doc.Insert(lines[k].Offset + indent, "// ");
                    }
                }
            }
            finally { doc.EndUpdate(); }
            Editor.Focus();
        }

        /// <summary>Shows a built-in prelude (standard library or that of an extension switched on via
        /// `#import`, see ScriptSymbolIndex.PreludeSourceOf) in a
        /// read-only window, scrolled to `line` - for "go to definition" on
        /// `List`/`Framebuffer`/etc., which are NOT in the current document itself. There is
        /// only ONE window per prelude, further jumps reuse it.</summary>
        private void ShowPreludeSource(string preludeName, int line) =>
            FileViewerWindow.ShowPrelude(preludeName, line, Dialogs.WindowOf(this));

        /// <summary>Opens `pathFromTarget` (either already absolute - from the
        /// includes fallback above - or still the RAW relative path directly
        /// from an `#include` line, see NavigationTarget documentation) in a
        /// new FileViewerWindow popup, scrolled to `line`.</summary>
        /// <summary>A jump leads into ANOTHER file (e.g. via `#include`): the host opens it
        /// in a tab and jumps to the line (parameters: full path, 1-based line).
        /// Without a subscriber a read-only window shows the file.</summary>
        public event Action<string, int>? OpenFileRequested;

        private void OpenFileViewer(string pathFromTarget, int line)
        {
            string resolved = pathFromTarget;
            if (!Path.IsPathRooted(resolved))
            {
                if (FilePath == null)
                {
                    _ = Dialogs.Message(Dialogs.WindowOf(this), "This file has to be saved before '#include' paths can be resolved.", "Cannot jump");
                    return;
                }
                string? dir = Path.GetDirectoryName(FilePath);
                resolved = Path.GetFullPath(Path.Combine(dir ?? ".", pathFromTarget));
            }

            if (OpenFileRequested != null)
            {
                OpenFileRequested.Invoke(resolved, line);
                return;
            }

            var viewer = new FileViewerWindow();
            viewer.LoadFile(resolved, line);
            if (Dialogs.WindowOf(this) is { } owner) viewer.Show(owner); else viewer.Show();
        }

        // -----------------------------------------------------------
        // Cursor/scroll - AvalonEdit counts internally everywhere 1-based
        // (Caret.Line, DocumentLine.LineNumber); the 0-based line at
        // SetCaretByLineColumn is the only conversion point (see
        // the class documentation at the very top).
        // -----------------------------------------------------------

        public int GetCaretLine() => Editor.TextArea.Caret.Line;

        // (IDocumentView: the selection for the tools of an assistant)
        public bool ReplaceLines(int first, int last, string text)
        {
            if (IsReadOnly) return false;
            var doc = Editor.Document;
            if (first < 1 || first > doc.LineCount + 1 || last < first - 1 || last > doc.LineCount) return false;
            int start = first > doc.LineCount ? doc.TextLength : doc.GetLineByNumber(first).Offset;
            int end = last < first ? start : doc.GetLineByNumber(last).EndOffset + doc.GetLineByNumber(last).DelimiterLength;
            if (last >= first && last == doc.LineCount && !text.EndsWith("\n")) end = doc.GetLineByNumber(last).EndOffset;
            if (first > doc.LineCount && doc.TextLength > 0 && !doc.Text.EndsWith("\n")) text = "\n" + text;
            doc.Replace(start, end - start, text);
            Editor.TextArea.Caret.Line = Math.Min(first, doc.LineCount);
            return true;
        }
        public string GetSelectedText() => Editor.SelectedText;
        public (int First, int Last) GetSelectionLines()
        {
            int caret = Editor.TextArea.Caret.Line;
            if (Editor.SelectionLength == 0) return (caret, caret);
            var doc = Editor.Document;
            return (doc.GetLineByOffset(Editor.SelectionStart).LineNumber, doc.GetLineByOffset(Editor.SelectionStart + Editor.SelectionLength).LineNumber);
        }
        public int GetCaretColumn() => Editor.TextArea.Caret.Column;
        public bool ReplaceSelection(string text)
        {
            if (IsReadOnly) return false;
            int start = Editor.SelectionLength > 0 ? Editor.SelectionStart : Editor.CaretOffset;
            Editor.Document.Replace(start, Editor.SelectionLength, text);
            Editor.Select(start + text.Length, 0);
            return true;
        }

        public void SetCaretByLineColumn(int line, int column)
        {
            if (Editor.Document.LineCount == 0) return;
            int docLine = Math.Max(1, Math.Min(line + 1, Editor.Document.LineCount));
            var lineObj = Editor.Document.GetLineByNumber(docLine);
            int col = Math.Max(0, Math.Min(column, lineObj.Length));

            Editor.TextArea.Caret.Line = docLine;
            Editor.TextArea.Caret.Column = col + 1; // AvalonEdit columns are 1-based
            Editor.TextArea.Caret.BringCaretToView();
        }

        public void ScrollToLine(int line) => Editor.ScrollToLine(line);

        public void FocusEditor() => Editor.Focus();

        // -----------------------------------------------------------
        // Edit (menu of the main window, context menu)
        // -----------------------------------------------------------

        private AvaloniaEdit.Search.SearchPanel? _searchPanel;

        public bool CanUndo => Editor.Document.UndoStack.CanUndo;
        public bool CanRedo => Editor.Document.UndoStack.CanRedo;
        public bool HasSelection => Editor.SelectionLength > 0;
        public int LineCount => Editor.Document.LineCount;

        public void Undo() { Editor.Undo(); Editor.Focus(); }
        public void Redo() { Editor.Redo(); Editor.Focus(); }
        public void Cut() { Editor.Cut(); Editor.Focus(); }
        public void Copy() { Editor.Copy(); Editor.Focus(); }
        public void Paste() { Editor.Paste(); Editor.Focus(); }
        public void Delete() { Editor.Delete(); Editor.Focus(); }
        public void SelectAll() { Editor.SelectAll(); Editor.Focus(); }
        public void GoToLine(int line) => Editor.GoToLine(line);

        public void FindReplace()

        {

            if (_searchPanel != null) _searchPanel.IsReplaceMode = true;

            Find();

        }


        public void Find()
        {
            Editor.Focus();
            _searchPanel?.Open();
        }

        public void FindNext() => _searchPanel?.FindNext();
        public void FindPrevious() => _searchPanel?.FindPrevious();

        // -----------------------------------------------------------
        // Breakpoints (margin click or F9 in the host, see
        // ToggleBreakpointAtCaret)
        // -----------------------------------------------------------

        public void ToggleBreakpointAtCaret() => ToggleBreakpoint(GetCaretLine());

        private void ToggleBreakpoint(int line)
        {
            if (!_breakpoints.Remove(line))
                _breakpoints.Add(line);
            RefreshBreakpointDisplay();
            BreakpointsChanged?.Invoke();
        }

        public void ClearBreakpoints()
        {
            if (_breakpoints.Count == 0) return;
            _breakpoints.Clear();
            RefreshBreakpointDisplay();
            BreakpointsChanged?.Invoke();
        }

        private void RefreshBreakpointDisplay()
        {
            _lineBackground.Breakpoints = _breakpoints;
            _breakpointMargin.Breakpoints = _breakpoints;
            _breakpointMargin.RedrawMargin();
            Editor.TextArea.TextView.Redraw();
        }
    }
}
