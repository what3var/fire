using System.Text.Json.Nodes;
using fire.Projects;

namespace fire.Tooling
{
    /// <summary>
    /// The templates of spark's dialogs from forge (docs/tools/templates.md, ROADMAP_IDE E11: spark and the command line have the same templates): the list is
    /// `forge templates --json`, a new file, project or solution is `forge new ... --json` (native/forge/tools/templates.c). The program's own folder is the one spark
    /// ships (`Templates/` next to it, the repository's `templates/`), given to forge as FIRE_TEMPLATES, so both read the same data. When forge cannot be run the
    /// C# model does the same (TemplateCatalog, TemplateInstaller of fire.Project) - the fallback, and what the tests compare with.
    /// </summary>
    public static class ForgeTemplates
    {
        /// <summary>Set false to read and make templates with fire.Project only (the tests of the fallback).</summary>
        public static bool UseForge { get; set; } = true;

        /// <summary>The environment of forge for the templates: the program folder of spark when it has one.</summary>
        private static Dictionary<string, string> Env(string? builtinRoot)
        {
            var env = new Dictionary<string, string>();
            if (builtinRoot != null) env["FIRE_TEMPLATES"] = builtinRoot;
            else if (Directory.Exists(TemplateCatalog.BuiltinRoot) && System.Environment.GetEnvironmentVariable("FIRE_TEMPLATES") is not { Length: > 0 }) env["FIRE_TEMPLATES"] = TemplateCatalog.BuiltinRoot;
            return env;
        }

        private static bool Available => UseForge && Forge.Locate(out _) != null;

        /// <summary>The list as `forge templates --json` gives it; null when forge cannot be run or said something else. `more`: options (`--no-user`, `--no-packages`).</summary>
        public static TemplateCatalog? LoadFromForge(string? builtinRoot = null, IEnumerable<string>? more = null)
        {
            if (!Available) return null;
            try
            {
                var args = new List<string> { "templates", "--json" };
                if (more != null) args.AddRange(more);
                var (code, output, _) = Forge.Run(args, timeoutMs: 60000, environment: Env(builtinRoot));
                if (code != 0) return null;
                return Parse(output);
            }
            catch (Exception ex) when (ex is IOException or InvalidOperationException or System.ComponentModel.Win32Exception or System.Text.Json.JsonException) { return null; }
        }

        /// <summary>The templates of the answer of `forge templates --json`.</summary>
        public static TemplateCatalog Parse(string json)
        {
            var list = new List<FireTemplate>();
            static List<string> Strings(JsonNode? n) => (n?.AsArray() ?? new JsonArray()).Select(x => x?.GetValue<string>() ?? "").ToList();
            foreach (var node in JsonNode.Parse(json)?["templates"]?.AsArray() ?? new JsonArray())
            {
                if (node is not JsonObject t) continue;
                list.Add(new FireTemplate
                {
                    Scope = t["scope"]?.GetValue<string>() == "project" ? TemplateScope.Project : TemplateScope.Code,
                    Title = t["title"]?.GetValue<string>() ?? "",
                    Id = t["id"]?.GetValue<string>(),
                    Description = t["description"]?.GetValue<string>(),
                    Directory = t["directory"]?.GetValue<string>() ?? "",
                    IconPath = t["icon"]?.GetValue<string>(),
                    IconKey = t["iconKey"]?.GetValue<string>() ?? "file",
                    Source = t["source"]?.GetValue<string>() ?? "Local",
                    PackageName = t["package"]?.GetValue<string>(),
                    PackageVersion = t["version"]?.GetValue<string>(),
                    DefaultName = t["defaultName"]?.GetValue<string>() ?? "New",
                    Extension = t["extension"]?.GetValue<string>() ?? "",
                    Empty = t["empty"]?.GetValue<bool>() ?? false,
                    Order = t["order"]?.GetValue<int>() ?? 100,
                    Type = t["type"]?.GetValue<string>(),
                    References = Strings(t["references"]),
                    AddPackageReference = t["addPackageReference"]?.GetValue<bool>() ?? false,
                    Open = Strings(t["open"]),
                    Files = Strings(t["files"]),
                });
            }
            return TemplateCatalog.Of(list);
        }

        /// <summary>The templates for the dialogs: forge's list, else the one of fire.Project.</summary>
        public static TemplateCatalog Load() => LoadFromForge() ?? TemplateCatalog.Load();

        /// <summary>What `forge new --json` made: the project or solution file (null for a code template), the files written, the files to open.</summary>
        public sealed record Made(string? Created, IReadOnlyList<string> Files, IReadOnlyList<string> Open);

        /// <summary>`forge new &lt;id&gt; &lt;folder&gt; --name &lt;name&gt; [--project p] [--solution] --json`; throws ProjectException with forge's message when it made nothing.</summary>
        public static Made New(FireTemplate template, string folder, string name, string? project = null, bool solution = false, string? builtinRoot = null)
        {
            var args = new List<string> { "new", template.Id ?? (template.Scope == TemplateScope.Project ? "Project/" : "Code/") + template.Title, folder, "--name", name, "--json" };
            if (project != null) { args.Add("--project"); args.Add(project); }
            if (solution) args.Add("--solution");
            var (code, output, errors) = Forge.Run(args, timeoutMs: 60000, environment: Env(builtinRoot));
            if (code != 0) throw new ProjectException(errors.Trim().Length > 0 ? errors.Trim() : $"forge new ended with exit code {code}.");
            JsonObject result;
            try { result = JsonNode.Parse(output) as JsonObject ?? throw new ProjectException("forge new said nothing."); }
            catch (System.Text.Json.JsonException) { throw new ProjectException("forge new answered no JSON: " + output.Trim()); }
            static List<string> Strings(JsonNode? n) => (n?.AsArray() ?? new JsonArray()).Select(x => Path.GetFullPath(x?.GetValue<string>() ?? "")).ToList();
            string? created = (result[solution ? "solution" : "project"]?.GetValue<string>()) is { } c ? Path.GetFullPath(c) : null;
            return new Made(created, Strings(result["made"]), Strings(result["open"]));
        }

        /// <summary>A template that forge can make: forge is there and the template came from its list.</summary>
        private static bool ByForge(FireTemplate template) => template.Id != null && Available;

        /// <summary>A project after a template in `parentFolder/name` (TemplateInstaller.CreateProject): the path of its project file.</summary>
        public static string CreateProject(FireTemplate template, string parentFolder, string name)
        {
            if (!ByForge(template)) return TemplateInstaller.CreateProject(template, parentFolder, name);
            if (ProjectTemplates.CheckName(name) is { } problem) throw new ProjectException(problem);
            if (template.Empty) throw new ProjectException("The empty template has no project.");
            return New(template, parentFolder, name).Created ?? throw new ProjectException("forge new made no project.");
        }

        /// <summary>A solution `folder/name.firesln` with a project after the template (TemplateInstaller.CreateSolution): the path of the solution file.</summary>
        public static string CreateSolution(FireTemplate template, string folder, string name)
        {
            if (!ByForge(template)) return TemplateInstaller.CreateSolution(template, folder, name);
            if (ProjectTemplates.CheckName(name) is { } problem) throw new ProjectException(problem);
            return New(template, folder, name, solution: true).Created ?? throw new ProjectException("forge new made no solution.");
        }

        /// <summary>The files of a code template in `target` (TemplateInstaller.Instantiate and FilesToOpen): the files made and those to open.</summary>
        public static (IReadOnlyList<string> Made, IReadOnlyList<string> Open) Instantiate(FireTemplate template, string target, string name, string? project)
        {
            if (!ByForge(template))
            {
                var values = new TemplateValues(name, project);
                var made = TemplateInstaller.Instantiate(template, target, values);
                return (made, TemplateInstaller.FilesToOpen(template, target, values, made));
            }
            var result = New(template, target, name, project);
            return (result.Files, result.Open);
        }
    }
}
