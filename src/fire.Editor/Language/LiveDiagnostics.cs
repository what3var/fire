using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using fire.Tooling;

namespace fire.Editor
{
    /// <summary>
    /// How spark checks its documents in the background (M3: the analyses are forge serve's - `diagnose`, also for every file of a whole project
    /// in the context of its plan; the logic of the analysis is native/forge/serve_diag.c): the gate of the analyses (one at a time, the document typed in first), and the results
    /// remembered by their inputs.
    /// </summary>
    public static class LiveDiagnostics
    {
        /// <summary>The analyses of the editor run one at a time (whatever the number of open documents): the checks of the documents share this gate (BackgroundCheck) - the
        /// document the user types in first (<see cref="ActivePriority"/>), then the other open ones, then the checks of whole projects.</summary>
        public static readonly CheckGate Gate = new();

        public const int ActivePriority = 0, OpenPriority = 1, ProjectPriority = 2;

        private static long _epoch;

        /// <summary>Forgets the remembered results (the installed packages or the workspace changed: the same texts may have other errors now).</summary>
        public static void Invalidate() => Interlocked.Increment(ref _epoch);

        private sealed record CachedResult(string Source, IReadOnlyList<(string Path, string Text)> Inputs, string Settings, long Epoch, List<Diagnostic> Result);

        private static readonly Dictionary<string, CachedResult> Results = new(StringComparer.Ordinal);

        /// <summary>How often a remembered result was used / computed anew (the timing log, the tests).</summary>
        public static int CacheHits, CacheMisses;

        private static bool SameInputs(IReadOnlyList<(string Path, string Text)> a, IReadOnlyList<(string Path, string Text)> b)
        {
            if (a.Count != b.Count) return false;
            for (int i = 0; i < a.Count; i++)
                if (!string.Equals(a[i].Path, b[i].Path, StringComparison.Ordinal) || !string.Equals(a[i].Text, b[i].Text, StringComparison.Ordinal)) return false;
            return true;
        }

        /// <summary>The result of `compute` for these inputs: remembered under `key` (a document, a project) and given again as long as the source, every input text and the settings
        /// are the same - opening a tab again, an undo back to the checked text, a check of all open documents after a change elsewhere that does not concern them cost nothing.</summary>
        public static List<Diagnostic> Remembered(string key, string source, IReadOnlyList<(string Path, string Text)> inputs, string settings, Func<List<Diagnostic>> compute)
        {
            long epoch = Interlocked.Read(ref _epoch);
            lock (Results)
            {
                if (Results.TryGetValue(key, out var known) && known.Epoch == epoch && string.Equals(known.Source, source, StringComparison.Ordinal)
                    && string.Equals(known.Settings, settings, StringComparison.Ordinal) && SameInputs(known.Inputs, inputs))
                {
                    CacheHits++;
                    return new List<Diagnostic>(known.Result);
                }
                CacheMisses++;
            }
            var result = compute();
            lock (Results) Results[key] = new CachedResult(source, inputs, settings, epoch, result);
            return new List<Diagnostic>(result);
        }

        /// <summary>What an analysis with `plan` depends on besides the document and the other files: the files of the libraries, and the settings.</summary>
        public static (List<(string Path, string Text)> Libraries, string Settings) PlanInputs(fire.Projects.BuildPlan? plan)
        {
            var libraries = new List<(string, string)>();
            if (plan == null) return (libraries, "");
            foreach (var library in plan.Libraries.Values.OrderBy(l => l.ImportName, StringComparer.OrdinalIgnoreCase))
                foreach (var file in library.Sources) libraries.Add((file.Path, file.Text));
            string settings = $"{plan.Settings?.TypeChecking}|{plan.Type}|{plan.Project.Project.ImportName}|{string.Join(",", plan.Packages.Select(p => p.Package + "@" + p.Version))}";
            return (libraries, settings);
        }

        /// <summary>What a project check of `project` asks the server: the solution with the project's name when it is a member of one (the solution's settings count), else
        /// its project file.</summary>
        public static (string Target, string? Name) CheckTarget(fire.Projects.Workspace workspace, fire.Projects.LoadedProject project) =>
            project.InSolution && workspace.Solution?.FilePath is { } solution ? (solution, project.Name) : (project.FilePath, null);

        /// <summary>The files a generator made source of in the last project check of a key (`.fsm` of a package's generator, ...) that the plan of spark does not list:
        /// their time stamps belong to the inputs of the remembered result (<see cref="GeneratorInputs"/>).</summary>
        private static readonly Dictionary<string, List<string>> GeneratedFrom = new(StringComparer.Ordinal);

        /// <summary>The inputs of a remembered project check besides spark's plan: the files of the last check that only the server knew (a package generator's input), by
        /// their size and time of writing.</summary>
        public static List<(string Path, string Text)> GeneratorInputs(string key)
        {
            List<string>? paths;
            lock (GeneratedFrom) GeneratedFrom.TryGetValue(key, out paths);
            var result = new List<(string, string)>();
            foreach (var path in paths ?? new List<string>())
            {
                try { var info = new FileInfo(path); result.Add((path, info.Exists ? $"{info.Length}@{info.LastWriteTimeUtc.Ticks}" : "-")); }
                catch (Exception) { result.Add((path, "?")); }
            }
            return result;
        }

        /// <summary>Did the last check of a project name this file as one that the server checked and spark's plan does not list (the input of a package's generator)?</summary>
        public static bool IsGeneratorInput(string path)
        {
            string full;
            try { full = Path.GetFullPath(path); } catch (Exception) { return false; }
            lock (GeneratedFrom) return GeneratedFrom.Values.Any(l => l.Contains(full, fire.Projects.ProjectFiles.PathComparer));
        }

        /// <summary>The errors of all the files of a project (each with its file; the generators' diagnostics with the file and line of their input): one `checkProject` of
        /// forge serve when it can (the server makes the plan as the build does - also the files of package generators -, the open documents with their texts), else every
        /// file with `diagnose` (<see cref="AnalyzeProjectFiles"/>). Null: forge serve could not be asked. `files`: the files of spark's plan (what the server checked beyond
        /// them is remembered for <see cref="GeneratorInputs"/> under `key`).</summary>
        public static List<Diagnostic>? CheckProjectFiles(string target, string? name, string projectFile, fire.Projects.BuildPlan plan, IReadOnlyList<(string Path, string Text)> files,
            string? key = null, CancellationToken cancel = default, ServeClient? server = null)
        {
            if (ServeDocuments.CheckProject(target, name, server) is { } check)
            {
                var folders = new List<string> { Path.GetDirectoryName(Path.GetFullPath(projectFile))! };
                foreach (var library in plan.Libraries.Values.Distinct()) if (library.Project.Project.Directory is { } dir) folders.Add(dir);
                var all = new List<Diagnostic>();
                var inputs = new List<string>();
                foreach (var d in check.All(projectFile))
                {
                    // a generator that failed on a source of the plan: the plan's problem "<file>: line 3: ...; line 5: ..." - as diagnostics of that file at those lines
                    if (d.Code == "PLAN" && FileOfPlanProblem(d.Message, folders) is { } problem)
                    {
                        inputs.Add(problem.Path);
                        all.AddRange(problem.Items);
                    }
                    else all.Add(d);
                }
                if (key != null)
                {
                    var known = new HashSet<string>(files.Select(f => f.Path), fire.Projects.ProjectFiles.PathComparer);
                    foreach (var s in plan.Sources) known.Add(Path.GetFullPath(s.Path));
                    var extra = check.Files.Select(f => f.Path).Concat(inputs).Where(p => !known.Contains(p)).Distinct(fire.Projects.ProjectFiles.PathComparer).ToList();
                    lock (GeneratedFrom) GeneratedFrom[key] = extra;
                }
                var found = new List<Diagnostic>();
                var seen = new HashSet<string>(StringComparer.Ordinal);
                foreach (var d in all)
                    if (seen.Add($"{d.File}|{d.Line}|{d.Column}|{d.Code}|{d.Message}")) found.Add(d);
                return found.OrderBy(d => d.File ?? "", StringComparer.Ordinal).ThenBy(d => d.Line).ToList();
            }
            return AnalyzeProjectFiles(plan, files, cancel, server);
        }

        private static readonly System.Text.RegularExpressions.Regex PlanProblem = new(@"^(?:[^:]+: )?(?<file>[^\s:/\\]+\.[A-Za-z0-9]+): (?<rest>.+)$",
            System.Text.RegularExpressions.RegexOptions.Singleline);
        private static readonly System.Text.RegularExpressions.Regex LinePart = new(@"line (?<line>\d+): (?<message>.*?)(?=; line \d+: |$)",
            System.Text.RegularExpressions.RegexOptions.Singleline);

        /// <summary>A problem of the plan that names a source a generator could not make source of (the plan says `[Library: ]name.fsm: line 3: ...; line 5: ...`, the file by
        /// its name only): the file found in the folders of the project and its libraries, and a diagnostic for each line (line 0 when it names none). Null: no such file.</summary>
        public static (string Path, List<Diagnostic> Items)? FileOfPlanProblem(string problem, IReadOnlyList<string> folders)
        {
            var m = PlanProblem.Match(problem);
            if (!m.Success) return null;
            string fileName = m.Groups["file"].Value, rest = m.Groups["rest"].Value;
            string? path = null;
            foreach (var folder in folders)
            {
                try
                {
                    if (!Directory.Exists(folder)) continue;
                    if (File.Exists(Path.Combine(folder, fileName))) { path = Path.GetFullPath(Path.Combine(folder, fileName)); break; }
                    path = Directory.EnumerateFiles(folder, fileName, SearchOption.AllDirectories).Select(Path.GetFullPath).OrderBy(p => p.Length).FirstOrDefault();
                    if (path != null) break;
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
            }
            if (path == null) return null;
            var items = new List<Diagnostic>();
            if (rest.StartsWith("line ", StringComparison.Ordinal))
                foreach (System.Text.RegularExpressions.Match part in LinePart.Matches(rest))
                    items.Add(new Diagnostic(int.Parse(part.Groups["line"].Value), part.Groups["message"].Value.Trim(), DiagnosticSeverity.Error, "GEN", path));
            if (items.Count == 0) items.Add(new Diagnostic(0, rest.Trim(), DiagnosticSeverity.Error, "GEN", path));
            return (path, items);
        }

        /// <summary>The errors of all the files of a project (each with its file), so that the files that are not open in the editor show their errors in the error list
        /// too: every file analysed by forge serve in the context of the plan (`AnalyzeInProject` - what the editor does for an open document), its errors with its
        /// path, the warnings of the libraries once. Null: forge serve could not be asked.</summary>
        public static List<Diagnostic>? AnalyzeProjectFiles(fire.Projects.BuildPlan plan, IReadOnlyList<(string Path, string Text)> files, CancellationToken cancel = default,
            ServeClient? server = null)
        {
            var found = new List<Diagnostic>();
            var seen = new HashSet<string>(StringComparer.Ordinal);
            foreach (var (path, text) in files)
            {
                if (cancel.IsCancellationRequested) break;
                var others = files.Where(f => !string.Equals(f.Path, path, StringComparison.Ordinal)).ToList();
                var items = ServeDocuments.AnalyzeInProject(server ?? ServeClient.Shared, path, text, Path.GetDirectoryName(path), plan, others);
                if (items == null) return null;
                foreach (var d in items)
                {
                    var withFile = d.File == null ? d with { File = path } : d;
                    if (seen.Add($"{withFile.File}|{withFile.Line}|{withFile.Column}|{withFile.Code}|{withFile.Message}")) found.Add(withFile);
                }
            }
            return found.OrderBy(d => d.File ?? "", StringComparer.Ordinal).ThenBy(d => d.Line).ToList();
        }
    }
}
