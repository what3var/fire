using System.Text.Encodings.Web;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace fire.Projects
{
    public enum OutputType
    {
        /// <summary>A program: its files run one after the other, the entry file last.</summary>
        Exe,
        /// <summary>A library: classes, functions and namespaces without an entry point (no statements at the top level); other projects reference it, and it can be packed as a package (`.fpk`).</summary>
        Library,
    }

    /// <summary>A reference of a project to something it uses: another project of the solution (a library) or a package that is installed (see `ember`).</summary>
    public sealed class ProjectReference
    {
        /// <summary>The project file of a library (relative to the project file).</summary>
        public string? Project { get; set; }
        /// <summary>The name of a package (`fire-http`).</summary>
        public string? Package { get; set; }
        /// <summary>The version a package has to have at least (`1.2`); not set: any.</summary>
        public string? Version { get; set; }

        [JsonIgnore] public bool IsProject => !string.IsNullOrEmpty(Project);
        [JsonIgnore] public string Display => IsProject ? Path.GetFileNameWithoutExtension(Project!) : Package ?? "";
    }

    /// <summary>
    /// The C++ natives of a project (docs/tools/projects.md): the sources live in the folder `native/` of the project. The project's functions are found in the source - every
    /// `inline Value name(Value a, ...)` becomes the native `__name` (a last parameter `OwnList* list` says that the function allocates its result); `functions` describes the ones that
    /// need more (and replaces the finding for the same C++ name). The rest is as in a package (docs/packages/natives.md).
    /// </summary>
    public sealed class ProjectNative
    {
        public static readonly string[] DefaultSources = { "native/**/*.{h,hpp,hh,c,cc,cpp,cxx}" };

        /// <summary>Files and patterns relative to the project file, in this order; not set: everything in `native/` - the headers first. An entry can have a build order
        /// (`{ "file": "native/x.h", "order": -10 }`, for a pattern: each of its files), see <see cref="fire.Projects.NativeSourceList"/>.</summary>
        public fire.Projects.NativeSourceList? Sources { get; set; }
        /// <summary>`c` or `c++` (the default), see PackageNative.Language.</summary>
        public string? Language { get; set; }
        /// <summary>More files for one platform or target (the key as in a package).</summary>
        public Dictionary<string, fire.Projects.NativeSourceList>? PlatformSources { get; set; }
        public List<string>? Platforms { get; set; }
        public Dictionary<string, List<string>>? LinkLibraries { get; set; }
        public List<fire.Projects.PackageNativeFunction>? Functions { get; set; }
        /// <summary>The natives of the display (graphics, windows): see <see cref="fire.Projects.PackageNative.Bridge"/>.</summary>
        public List<fire.Projects.PackageNativeFunction>? Bridge { get; set; }
        public List<string>? Exceptions { get; set; }
        /// <summary>The natives may be called by several fire threads at once: a native build takes no lock of the package around them (PackageNative.ThreadSafe).</summary>
        public bool? ThreadSafe { get; set; }
        public string? Reset { get; set; }
        /// <summary>Imports whose platform layer the natives build on (ROADMAP 13.3b; see PackageNative.Uses).</summary>
        public List<fire.Projects.NativeUse>? Uses { get; set; }
        /// <summary>Files (patterns) the sources include that are not sources of every build (see PackageNative.Headers).</summary>
        public fire.Projects.NativeSourceList? Headers { get; set; }
        /// <summary>false: only the `functions` named here are natives - the `inline Value` functions of the sources are not looked for (the standard libraries name all of theirs).</summary>
        public bool? Discover { get; set; }
    }

    /// <summary>
    /// A project (`name.fireproj`, JSON): the files that make up a program or a library, what it references and the build settings that apply to it (docs/tools/projects.md).
    ///
    /// The files are `files` - paths and patterns (`*`, `**`, `?`) relative to the project file, in this order; none given: every fire file (`*.fire`, `*.script`, `*.fi`, `*.fic`) below the project folder
    /// (`bin`, `obj` and the folders of other projects are left out), by name. `exclude` takes files out again. A program runs its files one after the other, so declarations in the files before
    /// are known when the entry file runs: `entry` (default: the last file) is always put last.
    /// </summary>
    public sealed class FireProject
    {
        public const string Extension = ".fireproj";
        public const int CurrentFormat = 1;
        public static readonly string[] DefaultFiles = { "**/*.{fire,script,fi,fic,fxml,biscuit,fdata}" };
        /// <summary>The files that are compiled: scripts, the markup of user interfaces (`.fxml`), schematics of circuits (`.biscuit`) and data models (`.fdata`) - the last three compiled to the script that is
        /// generated from them, no `#include` needed.</summary>
        public static readonly string[] SourceExtensions = { ".fire", ".script", ".fi", ".fic", ".fxml", ".biscuit", ".fdata" };
        
        public static bool IsSourceFile(string path) => SourceExtensions.Contains(Path.GetExtension(path), StringComparer.OrdinalIgnoreCase);
        /// <summary>A file that is compiled as the script generated from it: the markup of a user interface (`.fxml`) or the schematic of a circuit (`.biscuit`).</summary>
        public static bool IsMarkupFile(string path) => fire.UI.Markup.MarkupFiles.IsGenerated(path);
        public static bool IsUiMarkupFile(string path) => fire.UI.Markup.MarkupFiles.IsUiMarkup(path);
        public static bool IsCircuitFile(string path) => fire.UI.Markup.MarkupFiles.IsBiscuit(path);

        public int Format { get; set; } = CurrentFormat;
        public string Name { get; set; } = "";
        public OutputType Type { get; set; } = OutputType.Exe;
        /// <summary>The import name of a library (`#import "name"`); default: the project name (characters that are not allowed become `_`).</summary>
        public string? Import { get; set; }
        public List<string> Files { get; set; } = new();
        /// <summary>What a new project leaves out: build output (`code`) and binaries. It is written into every project file, so the user can take entries out; a file that has
        /// `exclude` keeps exactly its list when it is loaded (also an empty one).</summary>
        public static readonly string[] DefaultExclude = { "**/code", "**/*.exe", "**/*.dll" };
        public List<string> Exclude { get; set; } = new(DefaultExclude);
        public string? Entry { get; set; }
        public List<ProjectReference> References { get; set; } = new();
        public ProjectSettings Settings { get; set; } = new();
        /// <summary>The C++ natives of the project (folder `native/`); null: none.</summary>
        public ProjectNative? Native { get; set; }
        /// <summary>A standard library of fire (the projects of `Source/Packages.firesln`, docs/packages/README.md): its import may have a name of the compiler (`time`, `io`, ...).</summary>
        public bool Standard { get; set; }
        /// <summary>A library with device drivers (docs/devices/README.md): the classes of the device framework it offers (`UsbDriver`, `Gpio.MyDriver`), each made with
        /// `new Class()`. The IDE loads the drivers of the installed packages and lists their devices in its device manager. null: none.</summary>
        public List<string>? Drivers { get; set; }
        /// <summary>The parts this model does not read - `generators` and `spark` (docs/spec/GENERATORS.md: forge reads them) - kept as they are, so that saving the project does not drop them.</summary>
        [JsonExtensionData]
        public Dictionary<string, JsonElement>? Extra { get; set; }
        /// <summary>The folder of the notes (docs/tools/notes.md), relative to the project file; null: `notes/`.</summary>
        public string? Notes { get; set; }
        /// <summary>A library whose classes cannot be written to or read from JSON (`"serializable": false`, docs/stdlib/json.md), e.g. the elements of `ui`; null: they can.</summary>
        public bool? Serializable { get; set; }
        /// <summary>What builds and publishing do with files (docs/tools/projects.md, "Build actions"): a path or a pattern (relative to the project file) -> `build`, `ignore`, `copy`
        /// (next to the program when newer) or `copyAlways`. A file no entry names: a source is compiled, the rest is content (see <see cref="FileBuildActions"/>). null: none.</summary>
        public Dictionary<string, string>? BuildActions { get; set; }
        /// <summary>How the project is published (Publish in spark): on or off, the target folders, the engine and the mode; null: not published.</summary>
        public PublishSettings? Publish { get; set; }
        /// <summary>Folders (paths or patterns relative to the project file) that are part of the project even without code in them (docs/tools/projects.md, "Folders"); null: none named -
        /// a folder with code is included anyway, one without is undecided.</summary>
        public List<string>? IncludedDirectories { get; set; }
        /// <summary>Folders (paths or patterns) the project leaves out: not compiled, not content, not watched by spark - wins over `includedDirectories` and over code. null: none.</summary>
        public List<string>? ExcludedDirectories { get; set; }
        /// <summary>"Sync .gitignore" (null: on): what spark excludes also goes into the `.gitignore` (and out again), and folders a `.gitignore` ignores count as excluded.</summary>
        public bool? SyncGitignore { get; set; }
        [JsonIgnore] public bool SyncsGitignore => SyncGitignore != false;

        /// <summary>Where the project was read from (null: not saved yet); not part of the file.</summary>
        [JsonIgnore] public string? FilePath { get; set; }
        [JsonIgnore] public string? Directory => FilePath == null ? null : Path.GetDirectoryName(Path.GetFullPath(FilePath));

        private static readonly JsonSerializerOptions Options = new()
        {
            PropertyNamingPolicy = JsonNamingPolicy.CamelCase,
            PropertyNameCaseInsensitive = true,
            WriteIndented = true,
            ReadCommentHandling = JsonCommentHandling.Skip,
            AllowTrailingCommas = true,
            DefaultIgnoreCondition = JsonIgnoreCondition.WhenWritingNull,
            Encoder = JavaScriptEncoder.UnsafeRelaxedJsonEscaping,
            Converters = { new JsonStringEnumConverter(JsonNamingPolicy.CamelCase) },
        };

        public static FireProject Parse(string json)
        {
            try { return JsonSerializer.Deserialize<FireProject>(json, Options) ?? throw new ProjectException("The project file is empty."); }
            catch (JsonException ex) { throw new ProjectException("The project file is not valid: " + ex.Message); }
        }

        public static FireProject Load(string path)
        {
            string full = Path.GetFullPath(path);
            string text;
            try { text = File.ReadAllText(full); }
            catch (IOException ex) { throw new ProjectException($"Cannot read '{full}': {ex.Message}"); }
            catch (UnauthorizedAccessException ex) { throw new ProjectException($"Cannot read '{full}': {ex.Message}"); }
            var project = Parse(text);
            project.FilePath = full;
            if (string.IsNullOrWhiteSpace(project.Name)) project.Name = Path.GetFileNameWithoutExtension(full);
            return project;
        }

        public string ToJson()
        {
            // an empty settings object and empty lists are left out of the file
            var copy = new FireProject
            {
                Format = Format, Name = Name, Type = Type, Import = Import, Entry = Entry,
                Files = Files, Exclude = Exclude, References = References, Settings = Settings, Native = Native, Standard = Standard, Drivers = Drivers, Notes = Notes, Serializable = Serializable,
                BuildActions = BuildActions, Publish = Publish, IncludedDirectories = IncludedDirectories, ExcludedDirectories = ExcludedDirectories, SyncGitignore = SyncGitignore,
            };
            return JsonSerializer.Serialize(new SaveShape(copy), Options);
        }

        public void Save(string? path = null)
        {
            path ??= FilePath ?? throw new ProjectException("The project has no file name.");
            string full = Path.GetFullPath(path);
            System.IO.Directory.CreateDirectory(Path.GetDirectoryName(full)!);
            File.WriteAllText(full, ToJson() + Environment.NewLine);
            FilePath = full;
        }

        // The shape that is written: what is empty is not written.
        private sealed class SaveShape
        {
            public SaveShape(FireProject p)
            {
                Format = p.Format; Name = p.Name; Type = p.Type; Import = p.Import; Entry = p.Entry;
                Files = p.Files.Count > 0 ? p.Files : null;
                Exclude = p.Exclude;   // always written, also empty: otherwise loading would bring back the defaults the user took out
                References = p.References.Count > 0 ? p.References : null;
                Settings = p.Settings.IsEmpty ? null : p.Settings;
                Native = p.Native;
                Standard = p.Standard ? true : null;
                Drivers = p.Drivers is { Count: > 0 } ? p.Drivers : null;
                Notes = string.IsNullOrWhiteSpace(p.Notes) ? null : p.Notes;
                Serializable = p.Serializable == false ? false : null;
                BuildActions = p.BuildActions is { Count: > 0 } ? p.BuildActions : null;
                Publish = p.Publish is { IsEmpty: false } ? p.Publish : null;
                IncludedDirectories = p.IncludedDirectories is { Count: > 0 } ? p.IncludedDirectories : null;
                ExcludedDirectories = p.ExcludedDirectories is { Count: > 0 } ? p.ExcludedDirectories : null;
                SyncGitignore = p.SyncGitignore == false ? false : null;
            }
            public int Format { get; }
            public string Name { get; }
            public OutputType Type { get; }
            public string? Import { get; }
            public List<string>? Files { get; }
            public List<string> Exclude { get; }
            public string? Entry { get; }
            public List<ProjectReference>? References { get; }
            public ProjectSettings? Settings { get; }
            public ProjectNative? Native { get; }
            public bool? Standard { get; }
            public List<string>? Drivers { get; }
            public string? Notes { get; }
            public bool? Serializable { get; }
            public Dictionary<string, string>? BuildActions { get; }
            public PublishSettings? Publish { get; }
            public List<string>? IncludedDirectories { get; }
            public List<string>? ExcludedDirectories { get; }
            public bool? SyncGitignore { get; }
        }

        /// <summary>The name a library is imported by: `import`, else the name of the project with every character that a name cannot have replaced by `_`;
        /// its dots stay (`Raser.Core` is imported as `Raser.Core`), and a part that does not start with a letter gets an `L` before it.</summary>
        public string ImportName
        {
            get
            {
                if (!string.IsNullOrWhiteSpace(Import)) return Import!;
                return DeriveImportName(Name);
            }
        }

        /// <summary>The import name derived from the name `name` of a project (see ImportName).</summary>
        public static string DeriveImportName(string name)
        {
            var parts = name.Split('.', StringSplitOptions.RemoveEmptyEntries).Select(part =>
            {
                string s = new string(part.Select(c => char.IsLetterOrDigit(c) && c < 128 || c == '_' ? c : '_').ToArray());
                return s.Length == 0 || !char.IsLetter(s[0]) ? "L" + s : s;
            }).ToList();
            return parts.Count == 0 ? "L" : string.Join(".", parts);
        }

        /// <summary>All problems of the description itself (empty: fine); the files are checked when they are resolved (see ProjectFiles).</summary>
        public IReadOnlyList<string> Validate()
        {
            var problems = new List<string>();
            if (Format != CurrentFormat) problems.Add($"Unknown format {Format} (this version reads {CurrentFormat}).");
            if (string.IsNullOrWhiteSpace(Name)) problems.Add("'name' is missing.");
            else if (Name.IndexOfAny(Path.GetInvalidFileNameChars()) >= 0) problems.Add($"The name '{Name}' has characters that a file name cannot have.");
            problems.AddRange((Settings ?? new ProjectSettings()).Validate());
            problems.AddRange(FileBuildActions.Validate(this));
            if (Publish != null) problems.AddRange(Publish.Validate());
            if (Type == OutputType.Library)
            {
                string import = ImportName;
                if (!fire.Projects.PackageManifest.ImportNamePattern.IsMatch(import)) problems.Add($"The import name '{import}' is not a name (letters, digits and '_', starting with a letter; parts may be joined by dots).");
                else if (!Standard && fire.Projects.PackageManifest.ReservedImportNames.Contains(import)) problems.Add($"The import name '{import}' belongs to the compiler; set 'import' to another name.");
            }
            foreach (var r in References ?? new List<ProjectReference>())
            {
                if (r.IsProject == !string.IsNullOrEmpty(r.Package)) problems.Add("A reference names either a 'project' or a 'package'.");
            }
            return problems;
        }
    }

    public sealed class ProjectException : Exception
    {
        public ProjectException(string message) : base(message) { }
    }
}
