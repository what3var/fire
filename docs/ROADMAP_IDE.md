# Roadmap: die IDE spark von C# nach fire

Status: **F6 erreicht** (22.12.2026: das C#-spark, `src/` und `fire.sln` sind entfernt, im Repository steckt kein .NET mehr - [Phase F6](#phase-f6---ablösung-f-m6-kein-net-mehr));
geschrieben als **Plan, nicht abgestimmt** (28.11.2026) - die offenen Entscheidungen stehen [am Ende](#offene-entscheidungen). Das ist Phase F aus
[ROADMAP_C_PORT.md](ROADMAP_C_PORT.md#phase-f---die-ide-und-ember-nach-fire-ausblick) ("eigener Plan, sobald M3 steht"); M3 ist erreicht (23.11.2026):
spark hat keinen Compiler mehr, forge und die VM sind C, ember gibt es in fire (`tools/ember`). Code ist für diesen Plan nicht geändert worden.

Ziel: **spark ist ein fire-Programm**, gebaut mit forge, mit den Packages `ui`, `ui.docking`, `dialogs` und neuen Packages für das, was fehlt.
Danach steckt kein .NET mehr im Repository. spark bleibt **erweiterbar**: ein Dateityp bekommt seinen eigenen **Editor** (Designer, Pixel, Mesh,
Schaltplan, Datenmodell, neue von Dritten), ein Modell seinen **Generator** (FXML -> fire, Datenmodell -> Code, Modelle -> `.f3d`, neue von Dritten) -
[das Erweiterungsmodell](#das-erweiterungsmodell) ist der Kern der Architektur, die eingebauten Editoren benutzen es selbst.

Es gelten weiter die Leitlinien aus [ROADMAP.md](ROADMAP.md) (Packages bleiben Code-only; neuer nativer Code in C gegen `fire_rt.h`; VM und nativ
verhalten sich gleich) und L4 aus ROADMAP_C_PORT (Werkzeuge sind Prozesse mit Protokoll): die Protokolle, die das C#-spark seit M3 benutzt, sind
dieselben, die das spark in fire benutzt.

## Bestand

### Was spark ist (C#, Stand 2509ce52)

Zeilen mit `wc -l` (mit Leerzeilen, gerundet). spark selbst (`src/fire.Editor`) hat 37 400 Zeilen C# und 1 100 Zeilen AXAML (35 200 ohne
Leerzeilen); dazu die Bibliotheken, die nach M3 in C# geblieben sind:

| Projekt | Zeilen | Inhalt |
|---|---|---|
| `fire.Editor` | 38 500 | spark (Avalonia 12, AvaloniaEdit, Dock.Avalonia, PropertyChanged.Fody, LibGit2Sharp über `fire.Git`, System.IO.Ports über `fire.Device.Manager`) |
| `fire.Tooling` | 11 000 | Wege zu forge/`fire`/ember, die Berichte, die Debugger-Clients, die Kindprozesse der Ansichten, die Modelle der Editoren, die Daten der Toolchains, der Lexer |
| `fire.Project` | 5 400 | Projekt, Solution, Ordnerregeln, Vorlagen, Beispiele, Notizen, MCP-Server, das Paketmodell (Manifest, Store) |
| `fire.UI.Markup` | 5 100 | das Modell der Markup-Editoren (`MarkupParser`, `MarkupModel`, `MarkupSchema`), `DataModelDocument`, Falstad-Import; die Generatoren in C# (der Build nimmt die in C) |
| `fire.Git` | 1 800 | Git über LibGit2Sharp (libgit2 kommt mit spark, git muss nicht installiert sein) |
| `fire.Imaging` | 1 600 | PNG/BMP/GIF lesen und schreiben, Paletten, die Zeichenfläche des Pixel-Editors |
| `fire.Device.Manager` | 1 200 | die Geräte von spark (seriell, Loopback), der Host der Geräte für ein laufendes Programm, die Paketaufzeichnung |
| `fire.Testing` | 9 800 | die Prüfungen von spark (Explorer, Git, Debugger, Vorschau, Schaltplan, Setup, MCP, Hintergrundprüfungen, ...) |

Zusammen **rund 64 000 Zeilen** (ohne die Tests); davon entfällt ein Teil, weil forge-c es schon in C hat (die Generatoren, das Projektmodell,
die Modellwandler).

### Die Bereiche von spark

Je Bereich die C#-Dateien (Zeilen) und womit er spricht. "serve" ist `forge serve` ([FORGE_SERVE.md](spec/FORGE_SERVE.md)), "CLI" ein Befehl von
forge als Kindprozess (`--report json`, [forge.md](tools/forge.md#the-report-for-tools)), "Debug" das [Debug-Protokoll](spec/NATIVE_DEBUG_PROTOCOL.md),
"Host" die Anzeige eines Programms in einem anderen Prozess (`HostDisplayFile`, `FIRE_DISPLAY_SHM`, `native/abi/fire_gfx_host.h`).

| Bereich | C#-Dateien | Zeilen | spricht mit |
|---|---|---|---|
| **Rahmen**: Hauptfenster, Menüs, Befehle, Layout, Sitzung, Neu laden von der Platte | `MainWindow.axaml(.cs)`, `MainWindow.Files/Folders/Reload/Projects/Welcome/Options/BackgroundWork.cs`, `SparkFactory`, `App/*`, `ExitGuard`, `SplashWindow`, `WelcomeWindow`, `AboutWindow` | 5 300 | Dateisystem, `fire.Project` |
| **Docking** | Dock.Avalonia (`SparkFactory`: Fenster, Layout, Zurücksetzen) | (Bibliothek) | - |
| **Werkzeugleisten, Statusleiste** | `ToolStrips/*` (eigene Leisten wie WinForms: Reihen, Griffe, schwebend, Überlauf) | 1 200 | - |
| **Thema, Symbole** | `Theme/*` (Fluent hell/dunkel, Farben des Editors, Dateisymbole) | 600 | - |
| **Einstellungen** | `OptionsDialog`, `SettingsLayout`, `CompilerGrid`, `MainWindow.Options` | 640 | `Toolchain/toolchain.json`, Einstellungen von spark |
| **Code-Editor** | `ScriptEditorControl` (1 260), `TextFileEditorControl`, `EditorCommands`, `IDocumentView`, `Language/*` (1 930: `ServeClient` 600, `BackgroundCheck` 340, `SyntaxHighlighter` 250, `DocComments`, `DocToolTip`, ...), `EditorRendering`; `fire.Tooling`: `Lexer` (805), `Token`, `Conditional` (292) | 5 400 | serve (Vervollständigung, Diagnosen, Hover, Signatur, Definition, Markup-Vervollständigung, Prelude-Quelltext), der Lexer im eigenen Prozess (Syntaxfarben) |
| **Fehlerliste, Ausgabe, Build-Log** | `ErrorListPanelControl`, `OutputPanelControl`, `BuildLogPanelControl`, `BuildLogFeed`, `OutputLocations` | 400 | - |
| **Bauen, Publish, Clean** | `MainWindow.Build/BuildProgress/BuildSolution/Publish/Forge/Native.cs`, `BuildProgressWindow`, `ForgeProcess`, `NativeBuildDialog`; `fire.Tooling`: `Forge`, `ForgeReport`, `BuildMonitor`, `ForgeCommands`, `ProjectBuilder` | 3 900 | CLI (`build`, `publish`, `--overlay`, `--quick`, `--stats`, Abbrechen über stdin, Prozessbaum) |
| **Ausführen, Debugger** (Haltepunkte, Schritte, Threads, Scope, Stack, Ausnahmen) | `MainWindow.Run/CVm.cs`, `Debugging/*`, `Scope/Stack/ThreadsPanelControl`, `DebuggerPanels`; `fire.Tooling/Debugging/*` (2 200: `NativeDebugTarget` 926, `NativeDebugTransport` 319, `DebugJson`, `NativeLaunch`, `CVmLaunch`, `Esp32Launch`, `ChildProcesses`), `ExceptionTrace` | 4 300 | CLI (`bytecode`), `fire` als Kind, Debug (tcp; gerahmt über die serielle Schnittstelle beim ESP32), `idf.py` |
| **Profiler, Laufzeit-Panel** | `ProfileViewerControl`, `ProfileReport`, `RuntimePanelControl` | 530 | Debug (`profile`), Prozessdaten (CPU, Speicher) |
| **Test-Explorer** | `TestExplorerControl`, `MainWindow.Tests`; `TestRunner`, `TestFilter` | 960 | serve (`tests`), CLI (`test --report json`, live) |
| **Solution Explorer** | `SolutionExplorerControl` (1 000), `TreeIcons`, `FileProperties`; `fire.Project`: `Workspace`, `ProjectFolders`, `ProjectFiles`, `ExplorerTree`, ... | 3 000 | Dateisystem, `.gitignore`, Git-Zustand |
| **Projekteinstellungen, Ziele, Toolchains** | `ProjectPropertiesDialog` (705), `AssemblyInfoDialog`, `PackDialog`, `BoardFields`; `fire.Tooling`: `AssemblyInfo`, `NativeConfig`, `TargetProfile*`, `Toolchain*`, `MachineToolchains`, `PeResourceEditor` (464) | 3 500 | `fire.native.json`, `.fireproj`, CLI (`toolchaintest`) |
| **Markup-Designer** (`.fxml`) | `MarkupEditorControl`, `MarkupPreviewControl`, `PropertiesPanelControl` (435); `fire.UI.Markup` (Parser, Modell, Schema, Text); `UiPreview`, `HostDisplayFile` | 3 300 | serve (`markupCompletion`), CLI (`bytecode`), `fire` als Kind über Host |
| **Schaltplan-Editor** (`.biscuit`) | `CircuitEditorControl` (962), `CircuitIcons`, `CircuitDialog`, `CircuitFindDialog`, `MainWindow.Circuit`; `LiveSession`; `FalstadImport`, `BiscuitGenerator` | 2 900 | CLI, `fire` als Kind über Host (die Simulation und `circuits.ui` laufen dort) |
| **Datenmodell-Designer** (`.fdata`) | `DataModelEditorControl` (936), `DataModelDocument`, `DataModelGenerator`; `DataModelTools` | 1 970 | CLI (`run` eines erzeugten Skripts, `data import|diff`) |
| **Block-Editor** (`.fblocks`) | `BlockEditorControl` (817), `BlockPreviewWindow`, `ModelEditorParts` (geteilt); `BlockModel` (641), `BlockPreview` | 1 650 | `fire` als Kind über Host (scene3d zeichnet die Vorschau) |
| **CAD-Editor** (`.fmesh`) | `MeshEditorControl` (1 230); `MeshModel` (650), `ModelConverter` (462) | 2 340 | wie der Block-Editor; `forge model` |
| **Pixel-Editor, Bildansicht** | `PixelEditorControl` (525), `NewImageDialog`, `ImageViewerControl`; `fire.Imaging` | 2 320 | Dateisystem |
| **Markdown** (Ansicht, Editor, Hilfe) | `MarkdownEditorControl` (956), `Markdown/*` (Parser 677, Renderer 301, Farben 174), `LanguageHelp`; `Help/First Steps.md` | 2 140 | - |
| **Kleine Ansichten**: Hex, Paketaufzeichnung (`.fplog`), Build-Statistik, Datei-Ansicht | `HexEditorControl`, `PacketTraceControl`, `BuildStatsViewerControl`, `NativeStats`, `FileViewerWindow` | 1 400 | - |
| **Git** (Panel, Repository-Ansicht, Diff, Zweige, Pull/Push) | `Git/*` (1 030), `MainWindow.Git/GitPanel/GitRepository.cs` (1 050), `GitPanelControl`, `GitDialogs`; `fire.Git` (LibGit2Sharp, `TextDiff`, `GitGraph`) | 4 600 | libgit2 im Prozess |
| **Notizen, Todo** | `Notes/*` (`OverviewView` 1 380, `OverviewParser` 565), `MainWindow.Notes`, `TodoPanelControl`, `TaskMark`; `fire.Project/Notes` | 2 900 | Dateisystem ([notes.md](tools/notes.md)) |
| **Geräte** | `DevicesPanelControl`, `EditorDeviceService`, `DeviceTerminalWindow`; `fire.Device.Manager`; `PackageDriverAgent` (544) | 2 300 | serielle Schnittstellen, der Treiber-Agent (`fire` als Kind), der Geräte-Host eines laufenden Programms |
| **Package Manager** | `PackageManagerDialog`, `Ember.cs` | 340 | ember als Prozess (`find|list --json`, `install|remove`) |
| **Einrichtung, Toolchains laden** | `Setup/*` (1 130, auch die KI-Modelle), `SetupWizardWindow`, `SetupProgressWindow`, `Toolchain*Dialog`, `MainWindow.Setup`; `ToolchainSetup`, `ToolchainInstall`, `DownloadTransfer` | 2 300 | CLI (`install-standard`, `toolchain-setup`), Downloads |
| **Vorlagen, Beispiele** | `TemplateDialog`, `SamplesDialog`, `MainWindow.Templates`; `fire.Project`: `TemplateCatalog`, `TemplateInstaller`, `SampleCatalog`, `ProjectTemplates` | 1 100 | Dateisystem, die Vorlagen der Packages |
| **MCP-Server** | `MainWindow.Mcp`; `fire.Project/Mcp` (`McpServer` 441, `KnowledgeTools` 268) | 1 060 | HTTP auf localhost ([spark-mcp.md](tools/spark-mcp.md)) |
| **Assistent** | `AssistantNative`, `MainWindow.Assistant` | 600 | baut und startet `packages/assistant` (schon fire, 2 600 Zeilen) als eigenes Programm, das über MCP mit spark spricht |

Was spark **nicht** hat, obwohl man es erwarten könnte (wichtig für den Umfang): keine Faltung, keine Referenzsuche, keine Gliederung (serve kann
`folding`, `references`, `symbols` schon - spark benutzt sie nicht), kein Mehrfach-Cursor, kein Terminal-Emulator (das Output-Panel hat eine
Eingabezeile; `DeviceTerminalWindow` ist eine serielle Konsole), kein Watch-Fenster, keine Plugins. Suchen/Ersetzen und Undo kommen von AvaloniaEdit,
große Dateien trägt dessen Rope.

### Was die Packages heute können

Gelesen im Code (nicht nur in der Doku), Stand 2509ce52:

| Bedarf | Package | Stand |
|---|---|---|
| Fenster, Eingaben, Anzeige | `windows` (685 Zeilen fire, 11 700 C) | eigene Plattformschicht für Win32, X11, Wayland, Cocoa, Web, headless ([UI_PLATFORM.md](spec/UI_PLATFORM.md)); mehrere Fenster (`ui.Attach`), DPI als Ereignis, Systemthema, Clipboard (Text, Bild, Dateien), Drop aus anderen Programmen und Drag-out, **IME in der Plattformschicht** (`EventType.TextEditing`, `setTextInputRect`) |
| Zeichnen, Schrift, Bilder | `graphics` (810 fire, 10 400 C) | Software-Renderer mit Antialiasing, Schatten, Blur; TrueType (`fire_gfx_ttf.h`, Port von libschrift: Umrisse, `cmap`, `kern`; seit F0 Spur 5 leichtes Hinting, Gamma/LCD, GSUB/GPOS, Bidi, Rückfallschriften), Bitmap-Schriften; PNG/BMP/GIF lesen, PNG schreiben |
| Oberfläche | `ui` (10 000 Zeilen fire, kein C) | Elemente, Layout (Stack, Dock, Wrap, Grid, Canvas, Border), Stile mit Triggern, Templates, Bindings; Label, Button, CheckBox, RadioButtons, Slider, Stepper, TextBox, **TextArea**, AutoSuggestBox, ComboBox, Image; ListBox/ListView (virtualisiert: nur sichtbare Zeilen werden gebaut, feste Zeilenhöhe), **TreeView**, MenuBar, **Kontextmenüs** (im Code), Popups, Tooltips, Drag & Drop, Formen, `DrawingCanvas`, FlowPanel (Fließtext); Zeichnen nur des Geänderten (Probes) |
| Docking | `ui.docking` (3 100) | DockManager (Werkzeugfenster an vier Rändern, Tabs, Splitter, schwebend **im** Hauptfenster), ToolStrips mit Überlauf, StatusBar; der Mittelbereich ist **ein** Element (`SetContent`) |
| Dialoge | `dialogs` (610) | Öffnen/Speichern/Ordner/MessageBox, gezeichnet mit `ui` (keine Dialoge des Betriebssystems) |
| Prozesse | `process` | `Start` mit Pipes, `OnOutput`/`OnError` zeilenweise über `Pump()`, `StandardInput`, `Kill`, `Run` mit Zeitlimit |
| Dateien | `filesystem` (340) | Pfade, Dateien, Ordner; **kein Beobachter** (Änderungen auf der Platte) |
| JSON, Regex | `json`, `regex` | `JsonNode` mit Format von System.Text.Json (seit ember), Regex-Teilmenge von .NET |
| Netz, HTTP, MCP | `net`, `http`, `mcp` | TCP (für das Debug-Protokoll), HTTP-Client und -Server, MCP-Client **und** -Server (`Mcp.Server`, Streamable HTTP) |
| Compiler und VM im Prozess | `forge`, `script` | übersetzen (Datei, Projekt, Text) mit Diagnosen als Daten, die Befehlszeile von forge im Prozess; ein Skript in der VM im Prozess - **ein Lauf zur Zeit**, `serve` geht nicht über `fire_forge_main` ([EMBED.md](spec/EMBED.md)) |
| Plugins | Sprache (`Library.Load`) | `.fireplugin` (VM) bzw. Shared Library (nativ, Wirt mit linkage `shared`), Prüfung der Schnittstellen über Hashes, eigener Scope, `Unload` ([PLUGINS.md](spec/PLUGINS.md), [18-native-code.md](language/18-native-code.md#fire-plugins)) |
| Schaltpläne, 3D | `circuits`, `circuits.ui` (3 900 fire), `scene3d` | die Simulation und ihre Ansicht (`CircuitView`) sind schon fire; scene3d zeichnet die Modellvorschau |
| Geräte | `devices` | Treiber in C (seriell, Loopback, ...), `DeviceManager` in fire |
| Komprimieren, Hash, Zeit, Zufall | `compression` (Zip, gzip, Tar), `hash`, `time`, `random` (`Guid`) | vorhanden |
| Assistent | `assistant`, `ai`, `mcp` | schon fire |

**Gemessen** (28.11.2026, Linux x64, gcc 13; `UI.TextArea` in einer Wurzel ohne Fenster, 1200 x 800, ein Zeichen in der Mitte tippen samt `Update()`):

| Text | VM: erstes Layout + Zeichnen | VM: je Tastendruck | nativ: erstes Layout + Zeichnen | nativ: je Tastendruck |
|---|---|---|---|---|
| 20 000 Zeilen, 1 MB | 29 ms | 3,4 ms | - | - |
| 100 000 Zeilen, 5 MB | 87 ms | 14,9 ms | 14 ms | 6,4 ms |

Das Zeichnen nur der sichtbaren Zeilen trägt; teuer ist, dass `TextArea` den Text als **einen** String hält und jede Änderung ihn kopiert (linear in
der Größe). Für einen Code-Editor braucht es einen Puffer aus Stücken (Piece Table oder Zeilen in Blöcken) - und nativ ist rund doppelt bis sechsmal
so schnell wie die VM. Das native Programm des Tests ist 3,5 MB groß und baute in 24 s (gcc, geteilt).

### Die Lücken

**Steuerelemente** (in `ui`/`ui.docking` oder neuen Packages):

1. **Code-Editor-Control** - der größte Einzelposten: Puffer aus Stücken mit Zeilenindex; Syntaxfarben aus einem inkrementellen Lexer (Zustand je
   Zeile, nur geänderte Zeilen neu); Randspalte mit Zeilennummern, Haltepunkten, Marke der aktuellen Zeile des Debuggers, Faltung; Unterstreichungen
   und Marken am Rand für Diagnosen; Popup der Vervollständigung, Tooltips für Hover und Signatur; Suchen/Ersetzen (mit `regex`); Undo in Gruppen;
   Rechteckauswahl (Mehrfach-Cursor später); IME (die Plattform kann es, `ui` benutzt `TextEditing` nirgends); Tabulatoren, Einrückung, Klammerpaare;
   große Dateien (10 MB und mehr ohne Stocken).
2. **Dokumentbereich mit Tabs** (der Mittelbereich des DockManagers: Tabs mit Schließen, geändert-Marke, Überlauf, Ziehen in Gruppen nebeneinander) -
   ein allgemeines **TabControl** fehlt ganz.
3. **PropertyGrid** (Eigenschaften des Markups, der Schaltplan-Bauteile, der Dateien, Mehrfachauswahl "(mixed)").
4. **SplitPanel** (zwei Bereiche mit verschiebbarer Grenze außerhalb des Dockings: Markup | Entwurf, Diff links | rechts).
5. **Tabellen/Grid** mit Spalten zum Sortieren und Bearbeiten (Fehlerliste, Compiler-Raster, Datenmodell) - `ListView` hat Spalten, keine Bearbeitung.
6. Kontextmenüs und Tooltips im **Markup** (heute nur im Code; ROADMAP.md 14), ProgressBar außerhalb der Werkzeugleisten.
7. **Markdown-Ansicht** (Parser und Renderer auf `FlowPanel`; die Hilfe, die Notizen, `.md`).
8. **Diff-Ansicht** (zwei Spalten oder vereinheitlicht, auf dem Code-Editor-Control).
9. **Echte Fenster für schwebende Werkzeugfenster** (heute schweben sie im Hauptfenster; ein zweiter Monitor braucht `ui.Attach`).
10. **Barrierefreiheit**: nichts (kein UIA, kein AT-SPI, kein NSAccessibility). Avalonia hat einen Teil davon.

**Plattform und Packages:**

11. Beobachter für Dateien (`filesystem`: inotify, ReadDirectoryChangesW, FSEvents; bis dahin Abfragen in Abständen).
12. Gemeinsamer Speicher für die Host-Seite der Anzeige eines Programms (`HostDisplayFile`: eine Datei, die beide abbilden) - fire kann keine Datei
    abbilden; ein kleines Package in C.
13. Schrift: ~~Hinting, Gamma, Ersatzschriften, Shaping (GSUB/GPOS), Bidi, CFF~~ - erledigt in F0 Spur 5 (oben); offen sind indisches Shaping,
    explizite Bidi-Einbettungen, farbige Emoji, variable Schriften.
14. Dialoge des Betriebssystems (optional; `dialogs` zeichnet eigene).
15. Git: libgit2 kommt heute mit spark; in fire entweder der Prozess `git` oder libgit2 als C-Natives eines Packages ([Entscheidung](#offene-entscheidungen) E9).
16. Bilder: `graphics` liest PNG/BMP/GIF und schreibt PNG; der Pixel-Editor schreibt auch BMP und GIF (`fire.Imaging/ImageEncoder`) - die Encoder fehlen.
17. Serielle Schnittstellen: `devices` hat den Treiber in C, der Geräte-Host eines laufenden Programms ist C# (`DeviceHostServer`).

**forge** (neue Befehle oder Anfragen, damit spark nichts doppelt hält):

18. Das **Projektmodell als Daten**: der Plan einer Solution (Projekte, Bibliotheken, Reihenfolge, Dateien mit Bauaktion, eingeschlossene/ausgeschlossene
    Ordner) - forge-c hat es in C (`native/forge/project`), spark rechnet es heute in `fire.Project` noch einmal.
19. Prüfung ganzer Projekte in serve (heute fragt spark `diagnose` je Datei; [M3, offen](ROADMAP_C_PORT.md#m3-schritte-2-bis-5-umgesetzt-23112026)).
20. **Generatoren** als Daten: welche Dateitypen forge erzeugt, und dieselbe Schnittstelle für Generatoren Dritter ([unten](#generatoren-und-der-build)).
21. Das Modell des Markups für den Designer (Elemente mit Positionen im Text) - als serve-Anfrage statt eines zweiten Parsers in fire.

**Sprache und Laufzeit** (aus dem Härtetest ember, [ROADMAP_C_PORT](ROADMAP_C_PORT.md#phase-f---die-ide-und-ember-nach-fire-ausblick); das meiste ist geschlossen):
was offen bleibt, sind die Fallen eines großen, lange laufenden Programms - Besitz (`take`, TC036), `=` zerstört nie (D1/D16: ohne `replace` wächst ein
Feld, das immer wieder neu belegt wird), Lambdas fangen Kopien (`func () on this => ...` statt einer Kopie), die `DestroyedException` erst zur Laufzeit.

## Leitentscheidungen (Vorschlag)

### I1. spark ist ein natives fire-Programm; die VM ist der Weg beim Entwickeln

Ausgeliefert wird spark **nativ** (`forge build --engine native`, Publish mit gcc/MSVC), mit **linkage `shared`**, damit es Plugins laden kann
([18-native-code.md](language/18-native-code.md#fire-plugins): ein nativer Wirt lädt Plugins nur so). Beim Entwickeln an spark läuft es in der VM
(`forge run tools/spark/spark.fireproj`: kein C-Build, kurze Runden) - VM und nativ verhalten sich gleich, die Tests laufen in beiden.

Begründung: die Messung oben (nativ zwei- bis sechsmal schneller beim Layout und Tippen), der Start (keine Übersetzung beim Start, kein Payload der VM),
und ein großes Programm in der VM ist bisher nicht geprüft. Die Installation bringt spark fertig gebaut mit; was auf der Maschine gebaut wird, sind
nur Plugins (dafür gibt es ohnehin den C-Compiler, den fire voraussetzt, und TinyCC aus der Einrichtung).

### I2. Sprachdienste über `forge serve` als Prozess, Bauen/Testen über die Befehlszeile, Debuggen über das Debug-Protokoll

Wie heute (L4): `forge serve` (stdio, eine JSON-Zeile je Nachricht), `forge build|publish|test|bytecode --report json`, `fire` als Kind mit
`FIRE_DEBUG=tcp:...`, ember als Prozess. Die Clients (`ServeClient` 600, `NativeDebugTarget`/`Transport` 1 250, `ForgeReport` 330, ...) werden nach fire
portiert - reine Logik, ohne Oberfläche, gut zu testen. Ein Absturz von forge oder des Programms reißt spark nicht mit, und die C#-spark und die
fire-spark benutzen in der Übergangszeit **dieselben** Protokolle.

forge im Prozess (Package `forge`, libforge, Phase D Schritte 7/8) nur dort, wo ein Prozess zu schwer ist - heute sieht der Plan keine solche Stelle:
die Syntaxfarben kommen aus einem Lexer in fire (I4), alles andere verträgt einen Prozess. Dagegen spricht im Prozess: libforge sind 82 000 Zeilen C
im Build von spark, eine Übersetzung zur Zeit (`feLock`), `serve` geht dort nicht, ein Fehler in forge trifft die IDE.

### I3. Der Code-Editor ist ein allgemeines Control, kein Teil von spark

Ein neues Package **`ui.code`** (Namespace `UI.Code`): `CodeEditor` mit Puffer, Randspalte, Marken, Faltung, Popup, Suchen - und Schnittstellen für
das, was eine Sprache liefert (Farben, Faltung, Vervollständigung, Hover, Diagnosen), ohne etwas von fire oder forge zu wissen. spark gibt ihm die
Sprache fire (Lexer + serve), andere Programme (ein Konfigurationseditor, das Markup, C in den Natives) andere. Damit ist es testbar ohne spark und
taugt für die Programme der Benutzer.

### I4. Syntaxfarben im eigenen Prozess, alles Semantische über serve

Ein Tastendruck darf nicht auf einen Prozess warten (die Begründung, warum `Lexer` nach M3 in C# blieb). Der Lexer (`fire.Tooling/Lexer` 805 +
`Conditional` 292) wird nach fire portiert, **zeilenweise inkrementell** (Zustand am Zeilenanfang: in einem Kommentar, einem String, einem `#if`), als
Teil des Sprach-Pakets für fire (`spark.lang.fire`, unten). Was der Lexer nicht weiß (Typen, Namen, Fehler), kommt von serve.

### I5. Eine Wahrheit je Sache

* **Projekte und Pläne** rechnet forge (Lücke 18): spark fragt den Plan (`forge plan --json`, neu) und schreibt Änderungen an `.fireproj`/`.firesln`
  mit `json` (`JsonNode`, Format erhalten). `fire.Project` wird nicht nach fire portiert, nur was spark selbst hat (zuletzt geöffnet, Layout).
* **Generatoren** laufen in forge (unten); spark ruft sie, statt sie zu kopieren.
* **Modelle der Editoren** (`BlockModel`, `MeshModel`, Markup, Datenmodell) gehören dem Editor - als fire-Code in dessen Package, mit seinen Tests.
  Wo forge dasselbe Format liest (`.fblocks`/`.fmesh` -> `.f3d`), prüft ein Test beide gegen dieselben Dateien.

## Das Erweiterungsmodell

Jede Erweiterung - eingebaut oder von Dritten - ist ein **Package** (oder eine Bibliothek eines Projekts) mit einem Eintrag `spark` in ihrer
Projektdatei. Vorbild ist der Eintrag `drivers` der Geräte-Packages ([devices](devices/README.md)), mit dem spark schon heute die Treiber der installierten
Packages findet.

### Drei Arten

| Art | Wie | Wofür | Kosten |
|---|---|---|---|
| **A: fire-Plugin im Prozess** (der Normalfall) | Klassen gegen die Schnittstellenbibliothek `spark.api`, gebaut mit `--linkage plugin --host <spark>`, geladen mit `Library.Load` | Editoren, Panels, Befehle, Sprachen, Einstellungen | schnell, teilt Oberfläche und Werte; ein Fehler in C-Natives trifft spark |
| **B: nur Beschreibung** | der Eintrag `spark` ohne Code: Dateitypen, Symbole, Vorlagen, ein Generator, der in forge läuft, Snippets | einfache Erweiterungen, Vorlagen, Dateizuordnungen | nichts |
| **C: eigener Prozess** | ein Programm (fire oder beliebig), das ein JSON-Protokoll über stdio spricht (die Form von `forge serve`); eine Ansicht kommt über die Host-Anzeige (`FIRE_DISPLAY_SHM`, wie heute die Entwurfsansicht und der Schaltplan) | andere Sprachen (ein Sprachserver), Ansichten, die abstürzen dürfen, Werkzeuge mit eigenen Natives | ein Prozess, Bilder über gemeinsamen Speicher |

A und C haben **dieselbe Schnittstelle** (die Methoden von `spark.api`); C ist die Fernsteuerung davon (ein Adapter in spark übersetzt Aufrufe in
Nachrichten). Erst kommen A und B; C gibt es für Vorschauen ohnehin (die Kindprozesse von `UiPreview`, `LiveSession`, `BlockPreview`) und wird später
allgemein.

### Beschreibung und Auffinden

```json
{ "name": "fire-spark-pixel", "type": "library", "import": "spark.pixel",
  "spark": {
    "api": "1",
    "editors":    [ { "id": "pixel", "class": "Pixel.EditorFactory", "files": ["*.png", "*.bmp", "*.gif"], "priority": "default", "title": "Pixel Editor" } ],
    "commands":   [ { "id": "pixel.resize", "title": "Resize Image...", "menu": "Image", "keys": "Ctrl+Alt+R", "when": "editor == pixel" } ],
    "newFiles":   [ { "title": "Image", "template": "templates/image.png", "folderMenu": true } ],
    "settings":   [ { "id": "pixel.grid", "type": "bool", "default": true, "title": "Show the pixel grid", "page": "Editors/Pixel" } ],
    "generators": [ ]
  } }
```

* spark liest beim Start die Einträge aller installierten Packages (der Store, ember installiert sie) und der Bibliotheken der offenen Solution -
  **ohne Code zu laden**: Menüs, Tastenkürzel, Dateitypen und Einstellungsseiten stehen sofort da. Geladen wird ein Plugin erst, wenn es gebraucht
  wird (eine Datei seines Typs öffnet, sein Befehl läuft, sein Panel wird gezeigt).
* **Gebaut** wird ein Plugin auf der Maschine aus seinen Quellen (Packages bleiben Code-only), in einen Cache neben den Einstellungen von spark, nach einem
  Schlüssel aus den Quellen, `spark.api` und spark selbst - wie heute der Assistent (`AssistantNative`) und der Treiber-Agent. Ein Bau, der scheiterte, wird
  für denselben Schlüssel nicht wiederholt; das Panel *Extensions* zeigt den Grund.
* Mehrere Editoren für einen Dateityp: `priority` (`default`, `option`) und *Open With...* im Kontextmenü; die Wahl je Typ merkt sich spark.

### Was eine Erweiterung bekommt (`spark.api`)

Eine kleine Bibliothek von Schnittstellen (Entwurf; Namen offen). Sie ist das, was `IDocumentView` heute im C# ist, nur vollständig und für Dritte:

| Schnittstelle | Seite | Inhalt |
|---|---|---|
| `IEditorFactory` | Erweiterung | `IEditor Create(IDocument doc, IEditorHost host)` |
| `IEditor` | Erweiterung | `UI.Element View`; `Activate`/`Deactivate`; `Save(IDocument)` (Bytes oder Text aus dem Modell), `Reload`; `CanUndo`... nur wenn der Editor eigenes Undo hat; Auswahl als Text (für MCP und Kopieren); `Find` (optional); `Dispose` |
| `IDocument` | spark | Pfad, Art (Text oder Bytes), Version, **dirty**, Lesen/Schreiben des Inhalts, Ereignis "geändert auf der Platte"; **gehört spark** - stirbt ein Editor, bleibt der Inhalt |
| `IUndoStack` | spark | je Dokument: `Push(IUndoStep)` mit `Undo()`/`Redo()`/Titel, Gruppen; die Befehle *Undo/Redo* des Menüs gehen an ihn; "gespeichert bei Schritt n" ergibt dirty |
| `IEditorHost` | spark | Diagnosen melden (`Publish(path, items)` -> Fehlerliste, Unterstreichungen), Statuszeile, Ausgabe, eine Datei öffnen/an eine Stelle springen, die Eigenschaften-Ansicht füllen (`PropertyGrid` mit einem Objekt), `Post(lambda)` (zurück auf den UI-Thread), die Einstellungen der Erweiterung, eine Vorschau starten (Host-Anzeige eines Programms), Dienste von forge (unten) |
| `ICommand`, `IPanel`, `ISettingsPage` | Erweiterung | Befehl (ausführen, aktiv?), Werkzeugfenster (`UI.Element` im DockManager), eigene Seite der Einstellungen, wenn die Beschreibung nicht reicht |
| `ILanguage` | Erweiterung | für den Code-Editor: Lexer (Zustand je Zeile), Faltung, Vervollständigung, Hover, Signatur, Definition, Referenzen, Gliederung - asynchron; fire ist eine solche Sprache (`spark.lang.fire` über serve), C für die Natives eine zweite |
| `IForge` | spark | serve-Anfragen, `build`/`bytecode`/`test`, ein Generator auf einen Text (`generate`, unten), der Plan der Solution - damit eine Erweiterung nicht selbst Prozesse startet |

Regeln: alles, was die Oberfläche anfasst, läuft auf dem UI-Thread; lange Arbeit in einem `fire`-Thread mit `handover`, das Ergebnis über `host.Post`.
Ein Aufruf in eine Erweiterung läuft in `try/catch`: eine Ausnahme schließt den Editor (das Dokument bleibt, mit einer Meldung "der Editor ist
abgestürzt - als Text öffnen?"), die Erweiterung wird nach drei Fehlern für die Sitzung abgeschaltet.

### Generatoren und der Build

Heute in forge-c, fest eingebaut: **Quelltext-Generatoren** beim `#include` und im Projekt (`fmIsGenerated`: `.fxml` -> `fireuigenerator.c`, `.biscuit`
-> `biscuitgenerator.c`, `.fdata` -> `datamodelgenerator.c`; `preprocessor.c`) und **Ressourcen-Wandler** beim Linken (`new Resource("x.gltf"|".fblocks"|".fmesh")`
-> `.f3d`, `model/`); dazu von Hand `forge ui`, `forge model`.

Vorschlag:

* **forge besitzt die Generatoren** - jeder Build, auch ohne spark (`forge build` auf einem Server, CI), erzeugt dasselbe. spark erzeugt nie selbst;
  für eine Vorschau oder die Diagnosen des erzeugten Codes fragt es forge (`forge generate <datei> [--overlay]`, neu, und serve kennt Generatoren für
  `#include` und die Analyse schon - für Dritte muss es das auch).
* Eine **Tabelle der Generatoren** in forge: die eingebauten (C) und die der installierten Packages (aus `spark.generators`, besser `generators` auf
  oberster Ebene des Manifests - es betrifft forge, nicht nur spark):

  ```json
  "generators": [ { "files": ["*.fsm"], "output": "source", "class": "Fsm.Generator" },
                  { "files": ["*.vox"], "output": "resource", "extension": ".f3d", "class": "Vox.Converter" } ]
  ```

* Ein **Generator Dritter** ist fire-Code: eine Klasse mit `string Generate(string path, string text, Forge.GeneratorContext ctx)` (Quelltext) bzw.
  `byte[] Convert(...)` (Ressource) in einer Bibliothek des Packages. forge übersetzt sie einmal zu Bytecode (Cache nach Hash) und lässt sie in der VM
  laufen - im Prozess über libfirevm (forge ist C und kann sie einbetten, L6) oder als Kind `fire` mit einem kleinen Protokoll; die Ausgabe ist
  deterministisch, wird nach dem Hash der Eingabe gemerkt (`obj/`), und ein Fehler ist eine Diagnose mit Datei und Zeile der Eingabe.
* **So läuft derselbe Generator in beiden**: in forge beim Build, in spark über `IForge.Generate` (das wieder forge ist). Ein Editor zeigt das Ergebnis
  (die Entwurfsansicht ist das erzeugte Programm in der Host-Anzeige). Die eingebauten bleiben C (schnell, und forge braucht sie ohne Henne-Ei-Problem).
* Was ein Generator **nicht** darf: Netz, Dateien außer seiner Eingabe und dem, was der Kontext ihm gibt (die Regeln für Dateien und Netz von `fire_embed.h`),
  Zustand zwischen Läufen.

### Die eingebauten Editoren sind Erweiterungen

Damit die Schnittstelle reicht, bevor Dritte sie benutzen, werden die eingebauten Editoren **gegen `spark.api` geschrieben**, jeder als eigenes Package
unter `tools/spark/ext/` (Name je `spark.<x>`):

| Erweiterung | Inhalt | Art |
|---|---|---|
| `spark.lang.fire` | Lexer, serve-Client, Sprache fire für `ui.code` | A |
| `spark.markdown` | Ansicht und Editor von `.md`, die Hilfe | A |
| `spark.hex`, `spark.image`, `spark.stats`, `spark.profile`, `spark.packets` | kleine Ansichten | A |
| `spark.pixel` | Pixel-Editor (+ Encoder BMP/GIF) | A |
| `spark.markup` | `.fxml`: Text + Entwurfsansicht (C: Host-Anzeige) + Eigenschaften | A + C |
| `spark.circuit` | `.biscuit`: `circuits.ui` **im Prozess** (schon fire) oder die Simulation als Kind wie heute (E4) | A (+ C) |
| `spark.datamodel` | `.fdata` | A |
| `spark.blocks`, `spark.mesh` | `.fblocks`, `.fmesh`; Vorschau mit scene3d (im Prozess oder C) | A (+ C) |
| `spark.git`, `spark.notes`, `spark.tests`, `spark.devices`, `spark.packages` | Panels und Befehle | A |

Im Kern von spark bleiben: Rahmen, Docking, Dokumente und Undo, Befehle/Menüs/Tasten, Einstellungen, Solution Explorer, Bauen/Ausführen/Debuggen,
Fehlerliste, Ausgabe, das Laden der Erweiterungen. Am Anfang werden die eingebauten Erweiterungen **statisch** mitgebaut (dieselbe Schnittstelle, kein
`Library.Load`, ein Programm) - das Laden als Plugin kommt in Phase F3 dazu und wird dort an einigen von ihnen geprüft.

### Versionen und Isolation

* **Hashes der Schnittstelle**: `Library.Load` lehnt ein Plugin ab, das gegen eine andere Schnittstelle von `spark.api` (oder einer anderen
  gemeinsamen Bibliothek) gebaut wurde. Weil Plugins ohnehin auf der Maschine aus Quellen gebaut werden, ist die Antwort darauf **neu bauen**, nicht
  Kompatibilität über Versionen: der Cache-Schlüssel enthält den Hash von `spark.api`, nach einem Update von spark baut es die Plugins neu. `"api": "1"`
  im Manifest ist die Hauptversion der Quellen-Schnittstelle: innerhalb einer Hauptversion kommt nur hinzu (neue Schnittstellen, neue Methoden mit
  Standard in einer Basisklasse), was eine Erweiterung schon benutzt, bleibt.
* **Scope und `Unload`**: jedes Plugin hat seinen eigenen globalen Scope (PLUGINS.md). Regel für Erweiterungen: **kein Zustand in statischen Feldern**
  außer Caches; Editor, Panels und Modelle sind Objekte, die spark über die Fabrik bekommt und besitzt (`TakeTo` in den DockManager). Abschalten einer
  Erweiterung = ihre Editoren und Panels schließen (zerstören), dann `Unload`. Der Code bleibt bis zum Ende des Prozesses geladen (so ist `Unload`
  gebaut) - **eine geänderte Fassung derselben Erweiterung lässt sich nicht in denselben Prozess laden** (dieselben Klassen); nach einem Update
  meldet spark "wird beim nächsten Start aktiv". Neu laden während der Entwicklung einer Erweiterung: Art C, oder spark neu starten (Sitzung bleibt).
* **Abstürze**: eine fire-Ausnahme fängt der Rahmen (oben). Ein Absturz in C (Segfault in Natives eines Plugins) beendet spark - dafür ein
  **Journal**: ungesicherte Texte werden alle paar Sekunden in den Ordner der Sitzung geschrieben und beim nächsten Start angeboten; Erweiterungen mit
  eigenen Natives in C sollten Art C sein (der Manager zeigt es an).
* **Threads**: die Oberfläche hat einen Thread (die Wurzel). Erweiterungen dürfen `fire`-Threads starten; was sie der Oberfläche geben, geht über
  `host.Post`. Die Scopes der Plugins gehören zur Domäne der Globals (PLUGINS.md (d)), statische Felder sind damit geteilt.
* Natives in C eines Plugins sind die des Programms (18-native-code.md): eine Erweiterung, deren Package-Natives spark nicht hat, lädt nicht -
  die Meldung nennt das Package. spark muss darum die Natives aller Standard-Packages für Plugins mitbringen (nicht nur die, die es selbst benutzt -
  das Weglassen ungenutzten Codes darf sie nicht entfernen; zu prüfen, was das an Größe kostet).

## Phasen

Arbeiten nach `master` in kleinen Schritten wie beim C-Port; das neue spark liegt als Projekt `tools/spark/spark.fireproj` neben dem C#-spark,
die neuen Packages unter `packages/`. Größen in Zeilen fire (geschätzt, ohne Tests).

### Phase F0 - Steuerelemente und Dienste (parallel, vor allem anderen)

| Arbeit | Wo | Größe | Geprüft mit |
|---|---|---|---|
| `ui.code`: Puffer (Piece Table, Zeilenindex), Zeichnen sichtbarer Zeilen mit Farbspannen, Randspalte, Marken, Unterstreichungen, Faltung, Popup, Suchen/Ersetzen, Undo-Gruppen, Rechteckauswahl, IME (`TextEditing`) | `packages/ui.code` | 4 000 | `forge test` ohne Fenster (Puffer, Undo, Faltung), Wurzel ohne Fenster mit `Dispatch` (Tasten, Maus, Popup), Bilder der Wurzel gegen Referenz-PNGs (`ToPng`), Messung wie oben (10 MB, Tastendruck < 2 ms nativ) |
| Dokumentbereich mit Tabs, `TabControl`, `SplitPanel`, `PropertyGrid`, bearbeitbare Tabellen, ProgressBar | `packages/ui`, `packages/ui.docking` | 2 500 | wie oben; `ui.docking/testing` |
| Markdown (Parser, Ansicht auf `FlowPanel`) | `packages/markdown` (neu) | 1 200 | Fälle Text -> Baum, Bilder |
| Dateibeobachter | `packages/filesystem` (+ C) | 400 | `forge test`, VM und nativ |
| Host-Anzeige (Datei abbilden, Bilder lesen, Ereignisse schreiben; Port von `HostDisplayFile`) | `packages/ui.host` (neu, C + fire) | 400 | gegen ein Programm mit `FIRE_DISPLAY_SHM` |
| forge: `forge plan --json`, `forge generate`, serve: Prüfung ganzer Projekte, Markup-Modell, Generatoren der Packages | `native/forge` | C | `tests/cases`, `forge conformance`, FORGE_SERVE-Tests |
| `spark.api` (Entwurf), Beschreibung `spark`/`generators` im Manifest (ember und forge lesen sie) | `tools/spark/api`, `tools/ember`, `native/forge/project` | 500 | Tests der Beschreibung |

#### Stand F0, Spur 1: Code-Editor-Control (29.11.2026)

**Erledigt** ([docs/ui/code.md](ui/code.md), [controls.md](ui/controls.md#textarea)):

* **`UI.TextBuffer`** (`packages/ui/37_textbuffer.fire`): Piece Table (Ursprungstext und Hinzugefügtes als Strings, die sich nie ändern; getippter Text
  wächst in einem Stück) mit einem Zeilenindex in Blöcken zu 512 Zeilen (Start je Zeile relativ zum Block, Anfänge der Blöcke als Präfix) und zwei Zahlen je
  Zeile für den Benutzer (gemessene Breite, Zustand des Lexers - eine Änderung vergisst sie nur für die berührten Zeilen). `Text()` setzt den Text einmal je
  Änderung zusammen und macht die Stücke danach wieder zu einem String. Ein Test gegen einen einfachen String mit Zufallsänderungen.
* **`UI.TextArea`** auf dem Puffer: die öffentliche Schnittstelle bleibt; `Text` ist jetzt eine **Eigenschaft** (Lesen setzt den Text zusammen, Setzen ersetzt
  ihn und leert die Undo-Historie wie bisher). Unterschied: eine Probe auf `Text` hört nur noch, was das Programm setzt (die Eingaben des Benutzers kommen mit
  `OnChange`). Alle ui-Fälle des Korpus sind richtig (VM und nativ), neu der Fall 3216.
* **Gemessen** (`tests/ui-bench/typing.fire`, Wurzel ohne Fenster 1200 x 800, ein Zeichen in der Mitte tippen samt `Update()`, Linux x64, gcc):

  | Text | VM vorher | VM jetzt | nativ vorher | nativ jetzt | `CodeEditor` VM / nativ |
  |---|---|---|---|---|---|
  | 20 000 Zeilen, 1 MB | 3,6 ms | 1,3 ms | 1,8 ms | 0,8 ms | 0,9 / 0,15 ms |
  | 100 000 Zeilen, 5,8 MB | 15,7 ms | 1,4 ms | 8,5 ms | 0,8 ms | 0,9 / 0,16 ms |
  | 200 000 Zeilen, 11,8 MB | 30,2 ms | 1,5 ms | 28,6 ms | 0,8 ms | 0,9 / 0,17 ms |

  Die Änderung selbst kostet nativ 4-7 µs (VM 40-70 µs) und hängt nicht mehr von der Größe ab; der Rest ist Zeichnen. Ziel (< 2 ms nativ bei 10 MB)
  erreicht. Die `TextArea` zeichnet bei jedem Tastendruck ihren ganzen sichtbaren Bereich (ihre Felder ändern sich, die Proben der Wurzel melden das ganze
  Element), der `CodeEditor` nur die geänderten Zeilen (sein wechselnder Zustand liegt in einem eigenen Objekt).
* **`packages/ui.code`** (Namespace `UI.Code`, 3 500 Zeilen): `CodeEditor` mit Farbspannen aus einem **inkrementellen Lexer** (`ILexer`: Zustand am
  Zeilenanfang + Zeile -> Spannen + Zustand der nächsten Zeile; neu gelext wird ab der ersten unbekannten Zeile, bis ein Zustand mit dem alten übereinstimmt,
  und nie weiter als sichtbar), `FireLexer` als erste Sprache, `Palette` hell/dunkel nach dem Thema; **Randspalte** mit Zeilennummern, Haltepunkten,
  Lesezeichen, Pfeil und Hintergrund der Zeile des Debuggers, Marken der Diagnosen; **Unterstreichungen** der Diagnosen, Meldung beim Verweilen;
  **Faltung** aus Bereichen von außen (`SetFolding` - die Antwort `folding` von serve), Zustand bleibt beim Neusetzen; **Vervollständigung**
  (`OnCompletion` -> `ShowCompletion(items)`, Filter beim Tippen, Tasten, Klick) und **Hover** (`OnHover` -> `ShowHover`); **Suchen/Ersetzen** (Text, ganze
  Wörter, Groß/Klein, Muster von `regex` mit `$1`/`${name}`, Ersetzen aller als ein Schritt); **Undo in Gruppen** (`BeginGroup`/`EndGroup`, Tippen je Wort);
  **mehrere Cursor** (Alt+Klick, Strg+Alt+Auf/Ab) und **Rechteckauswahl** (Alt+Ziehen, Alt+Umschalt+Pfeile); Klammerpaare, Einrückung bei Enter, Tab/Umschalt+Tab
  über Blöcke; Marken, Diagnosen und Faltung wandern mit ihren Zeilen.
* **IME** in `ui`: die Wurzel gibt `EventType.TextEditing` an das Element mit dem Fokus (`Element.TextEditing`), `Root.SetTextInputArea` sagt dem Fenster, wo
  der Cursor steht; `TextArea` und `CodeEditor` zeigen die Komposition am Cursor. Dazu `Element.TakesShiftTab` (Umschalt+Tab für den Editor statt
  Fokuswechsel). Kleine Änderungen in den geteilten Dateien `20_elements.fire` und `90_root.fire`.
* **Tests**: `forge test packages/ui.code/ui.code.fireproj` (VM und `--engine native`, 26 Tests): Puffer, Undo, Cursor, Faltung, Marken, Lexer (wie viele
  Zeilen neu gelext werden), Suchen; die Wurzel ohne Fenster über `Dispatch` (Tasten, Maus in Randspalte und Text, Rechteck, Popups, IME) mit Bildern gegen
  `packages/ui.code/testing/images/*.png`, und ein Test, dass das teilweise Neuzeichnen dasselbe Bild gibt wie ein ganzes.
* Registriert wie die anderen Standardpakete (`Packages.firesln`, die Listen in `native/forge/linker.c` und `project/projectmodel.c`, `tools/ember`).

**Erledigt, zweiter Teil** ([docs/ui/code.md](ui/code.md)):

* **`WordWrap`** im `CodeEditor`: Umbruch an der Breite der Ansicht oder an `WrapColumn` Zeichen (nach dem letzten passenden Leerzeichen, ein zu langes
  Wort, wo die Zeile voll ist); Zeilennummer, Marken und Faltung nur in der ersten Zeile auf dem Schirm, in den folgenden ein Pfeil; Cursor und Auswahl
  gehen nach Zeilen auf dem Schirm (Auf/Ab, Pos1/Ende zuerst an Anfang/Ende der Teilzeile), Klicks treffen die Teilzeile. `UI.Code.Wrapping` hält die
  Teilzeilen je Zeile mit Summen je Block von 256 Zeilen (Zeile -> Teilzeile und zurück ohne Lauf über den Text; eine Änderung in einer Zeile kostet einen
  Block); Faltung wirkt mit. Teilweises Neuzeichnen bleibt (eine Zeile, die eine Teilzeile mehr bekommt, zeichnet alles neu).
* **Suchleiste** `UI.Code.FindBar`: Strg+F / Strg+H im Editor, Weiter/Zurück (Enter, Umschalt+Enter, F3), Groß/Klein, ganzes Wort, Muster, Ersetzen und
  alle Ersetzen (ein Schritt), Zähler ("3 of 12"), alle Treffer hervorgehoben, Escape schließt; ohne eigene Leiste des Programms legt der Editor eine über
  seine obere rechte Ecke, eine Leiste des Programms (`Target`, `editor.FindBar`) wird stattdessen geöffnet. In Markup das Element `FindBar`.
* **Signaturhilfe** als eigenes Popup (`UI.Code.SignatureBox`): `OnSignatureHelp(offset)` nach `(` und `,`, bei Strg+Umschalt+Leertaste und bei jeder
  Änderung im Aufruf, solange es offen ist; `ShowSignature(label, parameters, active, documentation)` über der Zeile des Cursors, der aktive Parameter
  farbig und unterstrichen; schließt bei `)`, Escape oder wenn der Cursor den Aufruf verlässt. `CallAt`/`ArgumentAt` helfen dem Programm.
* **Klammerpaare** überspringen Strings und Kommentare (die Arten des Lexers; `KindAt(offset)`); eine Klammer in einem String hat kein Gegenstück.
* **`#if`-Bereiche grau**: `SetInactiveRegions(starts, ends)`; dazu in forge serve die Anfrage **`inactive`** (`[{"start","end"}]`, Zeilen ab 1, für einen
  Lauf in der VM auf dieser Maschine: die Symbole des Hosts und die `#define`/`#undef` der Datei darüber; `serve_nav.c`, 40 Zeilen).
* **`TextArea`** zeichnet nur noch geänderte Zeilen: ihr wechselnder Zustand (Cursor, Auswahl, Breite, Ziel-x, ...) liegt in `UI.TextAreaState`, die
  Bewegung von Cursor und Auswahl meldet `Poll`, eine Änderung `Splice` (eine Zeile, oder alles ab der Zeile, wenn Zeilen dazukommen oder wegfallen).
  Gemessen (`tests/ui-bench/typing.fire`, 1-12 MB): ein Tastendruck samt `Update()` nativ 0,06-0,09 ms statt 0,85 ms, VM 0,23-0,36 ms statt 1,4 ms.
* **Markup**: `CodeEditor` mit `WordWrap`, `WrapColumn`, `FindBar` (`{Expr ...}`) und `OnSignatureHelp`; das Element `FindBar` (`Target`, `MatchCase`,
  `WholeWord`, `UseRegex`, `OnClose`) - Schema in forge-c und im C#-Spiegel. Fall 3219.
* Tests: `forge test packages/ui.code/ui.code.fireproj` (VM und nativ), dazu `packages/ui/testing/textarea_tests.fire`.

**Offen:** IME mit echten Eingabemethoden (Windows IMM, ibus/fcitx, macOS) prüfen; Schriften mit verschieden breiten Zeichen sind unterstützt, aber nur
mit der Konsolenschrift gemessen; spark-fire muss die Antwort `inactive` von serve noch an `SetInactiveRegions` geben (bei jeder Analyse; das C#-spark
tut es, siehe unten).

**Erledigt, dritter Teil** (29.11.2026): die **Rechteckauswahl mit `WordWrap`** geht nach Zeilen auf dem Schirm: Alt+Ziehen, Alt+Umschalt+Klick und
Alt+Umschalt+Pfeile wandern von Teilzeile zu Teilzeile wie Auf/Ab, x zählt vom Anfang jeder Teilzeile - eine Zeile über drei Teilzeilen hat in jeder ein
Stück des Rechtecks. Neu `SelectRows(row0, x0, row1, x1)`; `SelectColumn(line0, x0, line1, x1)` nimmt alle Teilzeilen der Zeilen. Test
`WrapViewTests.RectangleInRows` mit Bild `wraprect.png` (VM und nativ, 35 Tests).

#### Stand F0, Spur 3: Markdown, Dateibeobachter, Host-Anzeige (29.11.2026)

**Erledigt:**

* **`packages/markdown`** (neues Standardpaket, Namespace `Markdown`, [docs/ui/markdown.md](ui/markdown.md)): Parser nach CommonMark 0.30 (der Algorithmus von
  commonmark.js: Blöcke zeilenweise mit den offenen Containern, Referenzdefinitionen, Inlines mit dem Delimiter-Stack) samt den Erweiterungen von GitHub
  (Tabellen mit Ausrichtung, Aufgabenlisten, Durchstreichen, `www.`/`https://`-Autolinks) zu einem Baum `Markdown.Node` (Zeilen der Quelle je Block,
  `Anchor()` wie GitHub, `Headings()`), HTML des Baums (`Markdown.Html`, womit die Tests gegen die Beispiele der Spezifikationen vergleichen). Rohes HTML
  bleibt Text (Inline-Tags als `Html`-Knoten, HTML-Blöcke als Absätze).
* **`Markdown.MarkdownView`**: zeigt ein Dokument mit dem Thema von `ui` (Überschriften, Code mit den Farben von `ui.code` für fire, Zitate, Listen mit
  Kontrollkästchen, Tabellen, Linien), Links über `OnLink(url)` (ohne Handler scrollt `#anker` zur Überschrift), Bilder über `ImageLoader(url)` oder
  `BasePath`, Auswahl mit der Maus, Doppelklick, Strg+A, Strg+C, Rad und Tasten. **Virtuell**: ein Block wird erst ausgelegt, wenn er ins Bild kommt
  (sonst eine Schätzung aus seinen Zeilen); wächst ein Block über dem Bild, wandert das Bild mit. Die Dokumente unter `docs/` sehen ordentlich aus
  (Bilder im Scratchpad geprüft: `docs/ui/README.md` mit Bild, `ROADMAP_IDE.md` dunkel an einer Überschrift, `packages/natives.md`, `06-strings.md`).
* **Markup**: die Elemente `MarkdownView` (`Text`, `BasePath`, `Padding`, `HighlightCode`, `OnLink(url)`) und `HostView` (`Program`, `Arguments`,
  `WorkingDirectory`, `AutoStart`, `OnMessage(line)`, `OnExited(code)`) - eine Zeile im Schema von forge-c (`markupschema.c`, `fmElementImports`) und im
  C#-Spiegel. Fall 3217.
* **`IO.FileWatcher`** in `packages/filesystem` ([docs/stdlib/filesystem.md](stdlib/filesystem.md#watching-a-folder-iofilewatcher)): Ordner mit oder ohne
  Unterordner, Filter, Ereignisse Created/Changed/Deleted/Renamed, zusammengefasst (dreimal geschrieben ist eine Änderung, angelegt und gelöscht ist nichts)
  und beruhigt (`Delay`). Natives in C: inotify (Linux), kqueue mit Vergleich der Listen (macOS, BSD), Vergleich der Listen (andere POSIX),
  ReadDirectoryChangesW (Windows; mit mingw übersetzt, nicht ausgeführt), ohne Natives vergleicht die fire-Seite selbst. Mit Threads wartet je Beobachter
  ein Thread, die Handler laufen über `hostRequest`/Dienst auf dem Thread des Programms; ohne Threads ruft das Programm `Poll()`. Dafür in forge
  (`build/pkglib.c`): eine C-Paketbibliothek, deren Quellen `hostAddService` aufrufen, exportiert `fire_pkg_service` (bisher nur die von graphics/windows).
* **`packages/ui.host`** (neues Standardpaket, Namespace `UI.Host`, [docs/ui/host.md](ui/host.md)): `DisplayFile` (Port von `HostDisplayFile`: die Datei in
  `/dev/shm` bzw. temporär, `mmap`/`CreateFileMapping` als Natives des Pakets - fire hatte keinen gemeinsamen Speicher -, Bilder lesen, Ereignisse in den Ring)
  und `HostView` (zeigt das Bild, gibt Maus, Tasten, Text und Größe weiter, startet/stoppt/startet neu über `forge run`/`fire run`, Ausgabe zeilenweise).
* Tests: `forge test` von `packages/markdown` (28: Spezifikationsbeispiele, Baum, alle Dokumente, Bilder gegen Referenz-PNGs, virtuelles Layout,
  Auswahl, Links, Bilder), `packages/filesystem` (dazu 5 Beobachter-Tests: nativ, zusammengefasst mit Filter, Polling, Handler, Muster) und `packages/ui.host`
  (Datei; ein Kindprogramm mit `FIRE_DISPLAY_SHM`, ohne Fenster: Bild lesen, Klick senden, das Kind meldet ihn, Ende mit 0) - jeweils VM und nativ.
* Registriert wie die anderen Standardpakete (`Packages.firesln`, `fcStandardBridges`, `projectmodel.c`, `StandardPackages.cs`, `tools/ember`).

**Offen:** kqueue (macOS) und ReadDirectoryChangesW sind übersetzt bzw. nur auf Linux geprüft (die Listen-Variante lief auf Linux); ein nativer Build
ohne fire-Threads ruft die Handler nur aus `Poll()` (die ui-Schleife ruft es nicht von selbst); HTML-Blöcke von CommonMark sind Absätze; die Referenzbilder
von `markdown` folgen der Textdarstellung von `ui` (nach den Änderungen an Hinting/Shaping neu schreiben: `FIRE_UPDATE_IMAGES=1`); `HostView` rechnet in
logischen Pixeln (bei einer Skalierung der Wurzel ungleich 1 nicht geprüft); spark-fire nutzt `MarkdownView` und `HostView` noch nicht.

#### Stand F0, Spur 5: Textrendering (29.11.2026)

**Erledigt** (E3; [docs/graphics/fonts.md](graphics/fonts.md#text-quality), alles in C in `packages/graphics/native`, gleich in der VM und nativ):

* **Gamma und Kontrast**: die Deckung der Glyphen wird über deckenden Pixeln in **linearem Licht** gemischt (sRGB-Tabellen, ein Pixel kommt als er selbst
  zurück); `Renderer.TextContrast` (0..100, Vorgabe 50) hebt die Deckung dunkler Schrift (`c^e`, e < 1, wie ein leichtes Stem Darkening) bis 12 px voll, ab
  32 px zu einem Viertel, und senkt helle Schrift auf dunklem Grund ein wenig. Auf der GPU (mischt in sRGB) wird die Deckung vorher für die Farbe korrigiert
  (wie Skia). **Subpixel (LCD)**: `TextSubpixel` 1 RGB / 2 BGR, drei Proben je Pixel mit dem 5-Tap-Filter von FreeType, je Kanal gemischt - nur über
  deckenden RGBA-Pixeln (durchscheinende, Paletten, GPU: grau); in `ui` als `theme.textSubpixel` (Vorgabe aus), nur solange kein `WindowBackdrop` gezeigt wird.
* **Hinting**: leicht, nur in y, nach Art eines Autohinters (`fire_gfx_hint.h`): Blue Zones aus den Glyphen (Grundlinie, x-Höhe, Versalhöhe, Ober- und
  Unterlänge, flach und rund), die x-Höhe auf ein ganzes Pixel (die vertikale Skala ändert sich dafür ein wenig), waagrechte Kanten und Stämme auf das Raster,
  der Rest linear dazwischen. **Warum nicht der Bytecode**: ein Interpreter der TrueType-Instruktionen ist groß (Grafikzustand, CVT, fpgm/prep, viele Schriften
  ohne oder mit schlechten Instruktionen, CJK fast immer ohne), und was er am besten kann - Stämme waagrecht auf Pixel - ändert die Breiten, was Text an
  Subpixel-Positionen nicht will. Breiten und x bleiben exakt: **Positionen auf ein Viertelpixel** (vier Bilder je Glyphe).
* **Kerning und Shaping** (`fire_gfx_otl.h`): GSUB (einfach, mehrfach, Ligatur, Kontext und verketteter Kontext mit verschachtelten Lookups, Extension;
  Lookup-Flags, Mark Filtering Sets) mit `ccmp`, `locl`, den arabischen Formen `isol`/`fina`/`medi`/`init` nach den Joining-Typen, `rlig` und - abschaltbar
  (`Renderer.TextLigatures`, `Element.Ligatures`; der `CodeEditor` hat sie aus) - `liga`, `clig`, `calt`; GPOS `kern` (Einzel- und Paaranpassung, sonst die
  Tabelle `kern`), `mark`/`mkmk` (Mark-to-Base, -Ligature, -Mark); Diakritika ohne Anker mittig über dem Grundzeichen. Je Lookup ein Digest der Glyphen, an
  denen er anfangen kann (wie HarfBuzz), die Lookups je Skript und Merkmalen gemerkt.
* **Bidi** (UAX #9 für eine Zeile): Absatzrichtung aus dem ersten starken Zeichen, W1-W7, gepaarte Klammern (N0), N1/N2, I1/I2, L1, L2; Klammern in
  RTL-Läufen gespiegelt. Hebräisch und Arabisch (verbunden) stehen richtig.
* **Rückfallschriften**: `Fonts.SetFallback(names, system, enabled)`; Vorgabe Segoe UI, Noto Sans, DejaVu Sans, ..., Microsoft YaHei, PingFang SC, Noto Sans
  CJK SC, WenQuanYi, ..., Segoe UI Symbol, Noto Emoji, Symbola ..., dann die Schriften des Programms, dann jede Systemschrift mit dem Zeichen. Die Systemschriften
  werden einmal **angetastet** (nur Verzeichnis, `cmap` - welche 256er-Seiten - und `name` je Datei), geladen wird nur die Antwort; gemerkt je Codepunkt.
  Dazu **`.ttc`** (für den Rückfall jede Schrift der Sammlung: "Noto Sans CJK SC" aus `NotoSansCJK-Regular.ttc`) und **CFF-Umrisse** (`.otf`, auch
  CID-keyed wie Noto Sans CJK; `fire_gfx_cff.h`), Emoji einfarbig aus Schriften mit Umrissen. `Font.FontFor(text)` sagt, welche Schrift zeichnet.
* **Graphem-Cluster** (UAX #29: Marken, Surrogate, ZWJ-Sequenzen, Hautfarben, Flaggen, Hangul, CR LF): `Graphemes.Next/Previous`; `TextBox`, `TextArea` und
  `CodeEditor` gehen und löschen damit.
* **Glyphen-Cache** je Schrift nach Glyphe, Größe, Subpixel-Phase, Hinting, LCD/BGR: 4096 Plätze (drei Viertel genutzt), 3 MB Bilder je Schrift (ESP32:
  512, 192 KB), dann beginnt er neu; `cmap` und `kern`-Paare in kleinen Tabellen.
* **Gemessen** (`tests/ui-bench/textdraw.fire`: eine Seite Code, 80 x 50 Zeichen DejaVu Sans Mono 13 px, 50-mal gezeichnet; Linux x64, gcc, Container mit
  4 Kernen, andere Jobs liefen mit):

  | | VM vorher | VM jetzt | nativ vorher | nativ jetzt |
  |---|---|---|---|---|
  | Seite zeichnen | 1,12 ms | 1,07 ms | 1,00 ms | 1,02 ms |
  | Seite messen | 0,17 ms | 0,16 ms | 0,14 ms | 0,13 ms |

* **Tests**: `forge test packages/graphics/graphics.fireproj` (VM und nativ, 12 Tests): Kerning, Ligatur an/aus, Marken, Rückfall, Bidi, Cluster; Bilder
  `text-sizes`, `text-options` (jede Option einzeln, alle, LCD), `text-mixed` (Marken, CJK-Rückfall, Hebräisch) mit den synthetischen Schriften
  `packages/graphics/testing/fonts/FireTest*.ttf` (`make_fonts.py`, fontTools), damit keine Schrift der Maschine mitspielt; in `ui`
  `testing/text_tests.fire` (Cursor nach Clustern in TextBox/TextArea/CodeEditor, Ligaturen aus im Editor, Bild `ttf-controls`). Die Referenzbilder von
  `ui`, `ui.docking` und `ui.code` ändern sich nicht: sie zeichnen mit der Konsolenschrift (Bitmap). Der Fall 4780 (TrueType) hat neue Prüfsummen.

**Offen / später** (Tabelle "Fest eingeplant, später"): variable Schriften (CFF2, gvar), Shaping mit Umordnung (indische Schriften, Khmer, Myanmar), explizite Bidi-Einbettungen und Isolates, farbige Emoji (COLR/CBDT),
Klicks mitten in eine Ligatur (der Cursor steht davor oder danach). `packages/forge/native/libforge.c` (aus `native/forge` erzeugt) kennt die sechs neuen
Natives von graphics erst nach dem nächsten Erzeugen.

**Stand Spur 4 (29.11.2026): erledigt** bis auf `spark.api` und das Markup-Modell. In forge-c: `forge plan --json` ([PLAN_JSON.md](spec/PLAN_JSON.md)),
`forge templates`/`forge new` (die Vorlagen liegen jetzt in `templates/` des Repositorys, `package-dist` liefert sie als `Templates/` aus, das C#-spark
kopiert denselben Ordner), die Generatoren von Packages nach E8 ([GENERATORS.md](spec/GENERATORS.md): `Forge.IGenerator` im neuen Standard-Package
`generator`, `generators` auf oberster Ebene des Manifests, einmal zu Bytecode übersetzt und im Kind `fire --sandbox` ausgeführt - nicht in libfirevm, damit
ein Generator, der hängt oder abstürzt, forge und serve nicht mitnimmt -, Ergebnisse nach dem Hash der Eingabe in `obj/generated/`, Fehler als Diagnosen
mit Datei und Zeile der Eingabe; Build, `#include`, Ressourcen, serve), `forge generate`, in serve `checkProject` (alle Dateien eines Projekts in einer
Anfrage) und `generate`. ember und forge lesen und prüfen `generators` und `spark` mit denselben Meldungen. Geprüft mit `forge conformance ide`
(`tests/ide`, damals 8 Fälle, jetzt 10). Dazu (29.11.2026): Grenzen eines Generators für Zeit, Speicher (`RLIMIT_AS`/`RLIMIT_DATA`) und Ausgabe, einstellbar je Deklaration
(`limits`) und über `FIRE_GENERATOR_TIMEOUT`/`_MEMORY`/`_OUTPUT`, eine getroffene Grenze ist eine Diagnose mit dem Namen des Generators; unter Windows
ein Job-Objekt (Speicher, ein Prozess, Ende mit forge, CPU-Zeit) mit Zeit- und Ausgabegrenze (unter Wine geprüft: Zeit und Ausgabe greifen, Wine
setzt Speicher und Prozesszahl eines Jobs nicht durch). `forge serve` beendet keine Anfrage mehr (`params`/`internal`), ein fataler Zustand endet mit
Meldung und Code 70 (tests/ide/serve-errors). Offen: Netz und Dateien unter Windows nur durch Übersetzen und `--sandbox` gesperrt. Erledigt (29.11.2026):
die Zeilen nach einem `#include` sind die der Datei (siehe unten).

**Das C#-spark benutzt die neuen Wege** (29.11.2026, vor dem Stillstand seiner Funktionen; [spark.md](tools/spark.md#live-errors)): die Fehlerliste der
nicht offenen Dateien kommt aus **einem** `checkProject` je Projekt (ein Projekt einer Solution über die Solution; ohne die Fähigkeit wie bisher `diagnose`
je Datei); die Diagnosen der Generatoren stehen mit Datei und Zeile der Eingabe in der Liste, ein Doppelklick öffnet die Eingabe an der Zeile (die
Eingabe eines Package-Generators als Text, nicht als Skript); ein Generator, der an einer Quelle scheitert, ist in serve nur ein Problem des Plans
(`lights.fsm: line 3: ...`) - spark macht daraus die Fehler dieser Datei und Zeile. Die grauen `#if`-Zweige kommen für die VM auf dieser Maschine aus
`inactive` (mit jeder Prüfung), für eine andere Konfiguration (Ziel, Defines des Projekts) bleibt die eigene Regel, weil `inactive` keine Symbole
annimmt. Die Dialoge für neue Dateien, Projekte und Solutions lesen `forge templates --json` und machen mit `forge new --json` (fire.Project, wenn forge
fehlt). Geprüft mit `FIRE_TESTS_ONLY=editorchecks`, `serve`, `projects`. In serve seitdem erledigt: eine Quelle, an der ihr Generator scheitert, steht in
den `files` von `checkProject` (voller Pfad, Diagnosen mit Zeile und Spalte); `inactive` nimmt `target`, `defines` und `symbols`. Ebenfalls erledigt (29.11.2026):
`checkProject` läuft auf einem eigenen **Prüffaden** - die Anfragen an offene Dokumente (Vervollständigung, Hover, Signatur, ...) werden beantwortet,
während ein großes Projekt geprüft wird; die Prüfung sieht die Dokumente, wie sie bei der Anfrage waren, `cancel` beendet sie zwischen zwei Dateien
([FORGE_SERVE.md](spec/FORGE_SERVE.md#transport), tests/ide/serve-check-busy). Und die **Zeilen nach einem `#include`**: der Präprozessor führt eine
Zuordnung der Zeilen (Datei und Zeile jeder Zeile seines Textes), Diagnosen, die Zeilentabellen des Bytecodes (`.fbc`, Stack-Traces, Haltepunkte) und
`#line` nativer Programme nennen die Datei und Zeile, aus der eine Zeile stammt - eine eingefügte `.fire` ist eine Quelle für sich, die Zeilen eines
erzeugten Skripts (`.fxml`, `.fsm`, ...) sind die Zeile des `#include` ([FORGE_C.md](spec/FORGE_C.md#zeilen-nach-include-29112026), tests/ide/include-lines).

#### Stand F0, Internationalisierung (E12, 29.11.2026)

**Erledigt** ([docs/i18n/README.md](i18n/README.md)):

* **`packages/i18n`** (neues Standardpaket, rein fire, ohne Natives): Texte je **Domäne** und Kultur aus JSON-Ressourcen (`<paket>/i18n/<domäne>.<kultur>.json`,
  Schlüssel als feste Kennungen, Englisch als Rückfall, verschachtelte Objekte als `a.b`, Escapes von JSON), eingebettet mit `new Resource` (VM und nativ, ohne
  lose Dateien; `I18n.Loader` für Dateien neben dem Programm). `I18n.Text(domäne, schlüssel)`, `I18n.Format(..., "name", wert, ...)` / mit `Dictionary`
  (benannte Platzhalter `{file}`, `{{`/`}}`), `I18n.Plural(domäne, schlüssel, n)` mit den Regeln von CLDR (en/de, fr mit 0 und 1 als „one“ und „many“ für
  Millionen, es, it, pt, zh/ja/ko, ru/uk/pl, cs/sk). Suchkette Kultur (de-AT) → Sprache (de) → en → der Schlüssel (fehlende in `I18n.Missing()`,
  `I18n.Untranslated` für Übersetzer und Tests). `I18n.Culture` vom System (FIRE_CULTURE, LANGUAGE/LC_ALL/LC_MESSAGES/LANG, Windows
  `GetUserDefaultUILanguage` über `Library.Load`, macOS `CFLocale`), zur Laufzeit umschaltbar mit `I18n.Subscribe`, `I18n.Bind(objekt, "Text", ...)` und
  `I18n.Version`. Formate nach CLDR für en/de/fr/es/zh und abweichende Regionen: Zahlen (1,234.5 / 1.234,5 / 1 234,5 mit U+202F), Prozent, Größen (KB, fr ko),
  Datum kurz/mittel/lang/voll, Uhrzeit.
* **Verdrahtet**: `ui` (Domäne `ui`: Kontextmenü von TextBox/TextArea - neu, mit Rückgängig/Wiederholen/Ausschneiden/Kopieren/Einfügen/Alles auswählen -,
  Knöpfe OK/Abbrechen/Ja/Nein, „Misc“ des PropertyGrid; eine `UI.Root` legt sich nach einem Wechsel neu aus), `ui.docking` (Menü der Dokument-Tabs gebunden,
  neues Menü der Titelleiste eines Fensters: Abdocken/Andocken, Schließen), `ui.code` (Suchleiste gebunden, die Trefferzahl folgt dem Wechsel; der Editor
  bekommt das Bearbeiten-Menü), `dialogs` (Datei- und Ordnerdialoge, Meldungen; Größen und Datum in der Kultur) - je en, de, fr, es. `markdown` hat keine Texte.
* **Markup**: `Text="{I18n ui:button.ok}"`, `{I18n schlüssel}` für die Domäne `app`; der erzeugte Code bindet die Eigenschaft (`I18n.Bind`), forge-c und der
  C#-Spiegel gleich, Vervollständigung, Fehler auf Nicht-Texten; `Hint` von `TextBox` im Schema. Der Linker gibt `ui` das Paket `i18n` mit.
* Tests: `forge test` von `packages/i18n` (Pluralregeln je Sprache, Suchkette, Platzhalter, Loader, Formate, Wechsel, Bindungen, fehlende Schlüssel),
  `ui`, `ui.docking`, `ui.code`, `dialogs` (Texte nach einem Wechsel, Übersetzungen vollständig) - VM und nativ; Fälle 3221 (i18n), 4853 (Markup mit
  i18n-Texten), 4854 (Fehler).

**Offen:** Chinesisch hat Formate und Pluralregel, aber noch keine Übersetzungen; Tastenkürzel in Menüs bleiben „Ctrl+C“ (die Menüs vergleichen Tasten über
den Text); `Library.Load` unter Windows und macOS ist übersetzt, nicht ausgeführt; spark-fire nutzt `{I18n ...}` noch nicht; die Texte einer Domäne gibt es
nur, wenn ihr Paket im Programm ist.

#### Stand F0: Tasten und Codes als Enums (29.11.2026)

Die Pseudo-Enums (Klassen mit `static defined int X() { return n }`) sind echte Enums ([docs/ui/input.md](ui/input.md)): `UI.Keys` (dazu `None`,
`D0`-`D9`, `A`-`Z`, `F1`-`F12`), `flag enum UI.KeyMods` (die Bits der Anzeigen), `UI.Keyboard.Shift/Shortcut/Alt(mod)` statt `UI.Keys.Shift/Shortcut`;
`KeyDown(UI.Root root, UI.Keys key, UI.KeyMods mod)`, `PreviewKey`, `WantsKey`, `HandleKey`, `Root.onKeyPreview` (`lambda<UI.Keys, UI.KeyMods>`),
`Root.modifiers`, `UI.Shortcut.KeyOf/Matches`, `UI.Host.Display.Key` sind typisiert; nur `Root.Dispatch` (und http.pages für die Tasten des Browsers)
wandelt die Zahlen der Anzeige mit `!UI.Keys`/`!UI.KeyMods`. `Net.NetCodes`, `ProcessCodes` (`ProcessException.ThrowLast()` statt `ProcessCodes.Throw()`)
und `UI.Code.MarkerKind` (Marken der Randspalte) sind Enums, `NetException.code`/`ProcessException.code` haben ihren Typ - ein gedruckter Code zeigt seinen
Namen. Der Typprüfer gibt `~` eines Flag-Enums das Enum (wie zur Laufzeit, `tests/cases/types/2800`). Offen: die Codes der Geräte-Packages (usb, gpio,
spi, i2c, wifi, audio, io, ...) sind weiter Zahlen ohne Namen.

#### Stand F0: Erhöht starten, Programmstempel, Werkzeuge für den Assistenten (30.11.2026)

Die Grundlage für den Erststart-Assistenten aus E9 (er selbst kommt mit spark in F1). **`process`**: `Process.RunElevated`/`StartElevated`
(mit `...With(method, ...)` für einen bestimmten Weg), `Process.IsElevated`, `Process.ElevationMethod`, `Process.Which` (`which`/`where`, ohne den
aktuellen Ordner) und `Process.ElevatedCommand` (die Wörter, die laufen würden); neue Codes `ProcessCodes.ElevationUnavailable` und `ElevationDenied`
([docs/stdlib/process.md](stdlib/process.md#elevated-as-root-or-administrator)). Wege: schon erhöht - ein gewöhnlicher Start; Linux/BSD `pkexec`
(ein Arbeitsordner über ein festes `sh -c 'cd "$1" ...' sh <ordner> <programm> <args>`), sonst `sudo -A` nur mit `SUDO_ASKPASS`, sonst
`ElevationUnavailable`; macOS `osascript ... do shell script "..." with administrator privileges` (jedes Wort für sh gequotet, die Zeile als
AppleScript-String; der Exit-Code kommt über eine Marke zurück, -128 ist `ElevationDenied`); Windows `ShellExecuteExW` "runas" mit
`SEE_MASK_NOCLOSEPROCESS` (Warten und Exit-Code über das Handle, keine Ausgabe - `Output`/`Error` sind `undefined`; UAC abgelehnt: `ElevationDenied`).
pkexec 126/127 gilt als abgelehnt. Die Argumente gehen nie als Shell-Zeile aus ungequotetem Text: die Tests schicken Leerzeichen, Anführungszeichen,
`$`, Backticks, `;`, `*`, `&`, `|`, `>` und Backslashes durch gefälschte `pkexec`, `sudo` und `osascript` (dieses liest das AppleScript zurück und
führt die Zeile mit sh aus) und vergleichen die runas-Zeile mit den Regeln der C-Laufzeit. **`filesystem`**: `IO.File.GetTimes` (`IO.FileTimes`:
Änderung auf 100 ns, Erstellung - Windows CreationTime, macOS/FreeBSD birthtime, Linux `statx` btime, sonst ctime, `CreatedFrom` sagt welche),
`GetCreationTime(Utc)`. **`setup`** (neues Standardpaket, nur fire): `Setup.ProgramStamp` (`Current(version)`, `Of`, `Changed`, `ToString`/`Parse`
als `1|<version>|<ticks>|<ticks>` für die Einstellungen - fire hat keine Version im Programm, das Programm gibt seine), `Setup.Tools.Find` (PATH, dann
die typischen Orte, Version über `git --version`), `Setup.Tools.InstallPlan` (winget `Git.Git` oder die Installer-Seite als Daten; apt-get, dnf,
pacman, zypper, apk, pkg nach `os-release` und PATH; brew oder `xcode-select --install`) und `Setup.Tools.Install` (über `RunElevated`, wo nötig);
Werkzeuge und Paketmanager sind Tabellen (`Tools.Define`, `DefineManager` - ein C-Compiler kommt ohne neuen Code dazu), `Setup.HostInfo` macht die
Pläne für ein vorgetäuschtes System prüfbar ([docs/stdlib/setup.md](stdlib/setup.md)). Geprüft mit `forge test` von process, filesystem und setup,
VM und nativ; der Windows-Teil (ShellExecuteEx, Token-Elevation, CreationTime) nur mit MinGW übersetzt, der macOS-Teil (osascript echt, birthtime)
nicht übersetzt. Offen: ein echter Lauf unter Windows und macOS; `sudo -A` meldet ein Abbrechen nur mit seinem Exit-Code 1.

### Phase F1 - Editor (Meilenstein **F-M1: man kann fire in spark-fire schreiben**)

* Rahmen: Hauptfenster mit DockManager, Menüs, Tasten (wie heute), Werkzeugleisten, Statusleiste, Einstellungen (JSON im Ordner von spark),
  Willkommen, zuletzt geöffnet; Thema hell/dunkel aus dem System.
* Ordner/Solution öffnen: Solution Explorer aus `forge plan --json`, Dateien anlegen/umbenennen/löschen, Bauaktionen.
* Code-Editor mit `spark.lang.fire`: Syntaxfarben, Diagnosen beim Tippen (serve), Vervollständigung, Hover, Signatur, Definition (F12), dazu neu
  Referenzen, Gliederung, Faltung (serve kann sie schon); Fehlerliste; Speichern, Undo, Suchen.
* Ausführen in der VM (`forge bytecode`, `fire run`) mit Ausgabe und Eingabezeile; *Stop*.
* Größe: Rahmen 3 500, Explorer 1 200, Sprache fire 2 000 (Lexer 900, serve-Client 700, Hintergrundprüfung 400), Ausgabe/Fehler 500.
* Tests: Clients gegen ein falsches serve (aufgezeichnete Zeilen) und gegen das echte; das Hauptfenster headless (`FIRE_DISPLAY=headless`, Ereignisse
  über `Dispatch`, Bilder); ein Ende-zu-Ende-Lauf in `tests/spark/` (Ordner je Fall mit `steps`, wie `tests/linkage`): Solution öffnen, tippen,
  Diagnose erscheint, Start, Ausgabe.

#### Stand F1, Spur 5: Clients ohne Oberfläche (30.11.2026)

`tools/spark/services` (Bibliothek `spark.services`, Namespace `Spark.Services`, 3 800 Zeilen fire, dazu 900 Zeilen Tests;
[docs/spark/SERVICES.md](spark/SERVICES.md)). Alles läuft auf dem Faden, der pumpt: jeder Client ist ein `IPumped`, der Rahmen hängt sie an einen
`Dispatcher` und ruft `Drain()` aus der Schleife des Fensters - kein Client wartet auf einen Prozess, jeder Handler läuft dort (gebunden mit `on`).
**`ServeClient`**: `forge serve` als Kind, Ids, typisierte Antworten (`CompletionList`, `SymbolInfo`, `SignatureInfo`, `DefinitionInfo`,
`ReferenceList`, `Outline`, `LineRanges` für Faltung und `inactive`, `DocumentDiagnostics`, `ProjectCheck`, `PreludeText`, `TestList`,
`GenerateResult`), `initialize` mit den Fähigkeiten, Dokumente mit Versionen (`Open`, `Change` mit einem Edit, `Edit`, `Close`, `resync` selbst
beantwortet), Projekte (`Project`, aus dem Plan mit `PlanProject.ServeParams`), `Cancel`/`Forget`, Zeitlimits, Neustart nach Exit-Code 70, EOF oder
Absturz mit allen offenen Dokumenten und Projekten (höchstens 5-mal in 60 s), `Shutdown`/`exit`. **`BackgroundCheck`**: Entprellen, das Neueste
gewinnt, eine veraltete Analyse und eine laufende Projektprüfung (`checkProject`) werden auf dem Server abgebrochen, ein altes Ergebnis überschreibt
nie ein neues. **`PlanClient`/`SolutionPlan`**: `forge plan --json` als Modell, neu geladen nach Ereignissen von `IO.FileWatcher` (Projekt- und
Solution-Dateien, neue, gelöschte, umbenannte Dateien; nicht `bin/`, `obj/`); **`Templates`** (`forge templates --json`, `forge new`).
**`Job`**, **`BuildClient`** (`--report json`, `cancel`), **`RunClient`** (`forge bytecode` + `fire run` mit `FIRE_STDOUT_LINES=1` und
`FIRE_PKG_PATH`, Zeilen, Eingabezeile, *Stop*, die unbehandelte Ausnahme), **`TestClient`** (`forge test --report json`), `DiagnosticText` für die
Textform. **`Settings`** (JSON im Ordner von spark, Punkt-Schlüssel, typisiert, `OnChanged`, Reihenfolge und unbekannte Glieder bleiben, kaputte
Datei beiseite), **`RecentList`**, **`FirstStart`** (`Setup.ProgramStamp` in `setup.stamp`, `Setup.Tools.Find("git")`). Geprüft: 32 Tests, VM und
nativ grün - gegen das echte `forge serve` (jede Anfrage von F1, Neustart nach `kill -9`), gegen ein falsches serve (ein fire-Programm mit Regeln je
Test: Exit 70, Aufgeben, Abbruch, Zeitlimit, Reihenfolge, resync, kaputte Zeilen; die Hintergrundprüfung mit einer falschen Uhr), der Plan einer
Solution mit Bibliothek, ein Hallo-Programm in der VM, ein nativer Build, `forge test`, die Einstellungen. Offen: der Plan schreibt die `files` der
Bibliotheken als Pfade, serve liest nur `[{"path"}]` (der Client wandelt um; besser nimmt serve beides); Debug-Client, ember, MCP-Werkzeuge (F2).

#### Stand F1, Spur 6: `spark.api` und der Rahmen (30.11.2026)

**Erledigt** ([docs/spark/API.md](spark/API.md), Bild [voller Modus](images/spark-fire-full-dark-de.png), [kleiner Modus](images/spark-fire-small-dark-de.png)):

* **`spark.api`** (`tools/spark/api`, Import `spark.api`, Namensraum `Spark`, Version 1): `IEditorFactory`, `IEditor` (Basisklasse `EditorBase`),
  `IDocument`, `IUndoStack`/`IUndoStep`, `IEditorHost`, `ISettings`, `ICommand`, `IPanel` (`PanelBase`), `ISettingsPage`, `ILanguage` (`LexerLanguage`),
  `IForge` (JSON-Text hinein und heraus, wie die Protokolle), dazu `Diagnostic`, `Location`, `Symbol`. **Werkzeugleisten als Daten** (`Toolbar`,
  `ToolItem`: Befehle mit Symbol, Tooltip, aktiv, eingeschaltet, Priorität - oder die Kennung eines Befehls von spark, `CommandIds` -, und Auswahlen mit
  Wert und Möglichkeiten): der Rahmen setzt sie im vollen Modus in die eigene Leiste des Editors, im kleinen Modus Auswahlen in die Pille und Befehle in
  die Titelleiste, mit Überlaufmenü. Die **Beschreibung** (`Spark.Description.FromProject`) liest den Eintrag `spark` (editors, commands, newFiles,
  settings wie ember/forge, neu panels, languages, settingsPages) samt Dateimustern.
* **Der Rahmen** (`tools/spark/app`, Solution `tools/spark/spark.firesln`), **im Markup** (`MainWindow.fxml`): Titelleiste des kleinen Modus (Symbol,
  ☰-Menü, Speichern/Rückgängig/Wiederholen, Pille, Werkzeuge, Fensterknöpfe), die Menüs des C#-spark (gleiche Gliederung und Tasten), die vier
  Hauptleisten Datei/Bearbeiten/Ausführen-Debuggen/Bauen mit Symbolen und Tooltips, DockManager mit Solution Explorer, Laufzeit | Geräte,
  Eigenschaften, Ausgabe | Build-Log | Fehlerliste | Threads | Scope, Dokumente, Statusleiste; Willkommen (`MarkdownView`), zuletzt geöffnet,
  Einstellungen als JSON im Ordner von spark, hell/dunkel nach dem System (oder gewählt) mit `UI.SparkTheme` auf Acryl, Kultur umschaltbar
  (Extras > Sprache). Alle Texte über `{I18n spark:...}` (en, de vollständig; fr, es Menüs und Werkzeuge). Dokumente öffnen über `IEditorFactory`;
  der eingebaute Text-/Code-Editor (`CodeEditor`, Sprache fire mit `FireLexer`) ist der erste Editor gegen spark.api; der Wächter schließt einen
  Editor, der wirft, und schaltet eine Erweiterung nach drei Fehlern ab. **Kleiner Modus** (E4, Entwurf des Benutzers): mit einer Datei gestartet.
* **`ui`/`windows`/Markup**: `Window.Minimize/Maximize/Restore/IsMaximized/IsMinimized/BeginResize` (Win32, X11, Wayland, Cocoa, headless; ein neues
  Native `__GRPHWinWindowOp`), `UI.TitleBar` (Ziehen, Doppelklick, Fensterknöpfe), `Root.ResizeBorder`, `Border.CornerRadius`; Menüs ganz mit der
  Tastatur: Zugriffstasten `_Datei` (Alt+Buchstabe, unterstrichen), F10, Links/Rechts zwischen den Menüs, Pos1/Ende; Markup `TitleBar` und
  `CornerRadius` (forge-c, C#-Spiegel, `libforge.c` neu erzeugt).
* **Tests**: `forge test tools/spark/api/spark.api.fireproj` (4) und `FIRE_SYSTEM_THEME=off FIRE_DISPLAY=headless forge test tools/spark/app/spark.fireproj`
  (9: Hauptfenster aus dem Markup mit Bild, Datei im Code-Editor öffnen/tippen/Strg+S, kleiner Modus mit Bild, Kulturwechsel de/en/fr der Menüs und
  Vollständigkeit der Übersetzungen, Menüs mit der Tastatur, Wächter, Einstellungen, Undo-Stapel), VM; `FIRE_SPARK_SHOTS=<ordner>` schreibt die Bilder.

**Offen / nächste Schritte F1:** (`spark.services` angebunden, Dialoge, Layout: Spur 7 unten) Andocken/Snap des eigenen Fensters nur über
`BeginMove` des Desktops. (Erledigt: `Window.Title`
setzbar - der Rahmen heißt `<Datei> - spark`; ein maximiertes randloses Fenster deckt auf allen Systemen den ganzen Monitor samt Taskleiste/Panels/Menüleiste,
so gewollt - docs/ui/windows.md.)

#### Stand F1, Spur 7: `spark.services` im Rahmen (30.11.2026, Meilenstein F-M1)

**Erledigt** (Bilder: [Solution mit Fehler](images/spark-fire-solution-dark-de.png)): **man kann fire in spark-fire schreiben** - in der VM
geprüft. **Nativ gebaut (30.11.2026):** `forge build tools/spark/app/spark.fireproj --engine native [--quick]` - forge-c brauchte vorher mehr als 10 GB
(der Fixpunkt des Generators ließ den Abfall jeder Runde in der Arena), jetzt 1,6 GB Spitze, 47 s bis zum C; gesamt 135 s mit `--quick`, 458 s ohne. Das native
spark läuft (`--picture`, `--play` von `tests/spark/solution`), `forge test tools/spark/app/spark.fireproj --engine native` 19/19. Messwerte und die Schritte
bis unter 100 MB: [NATIVE_BACKEND.md](spec/NATIVE_BACKEND.md), "Speicher von forge-c beim Übersetzen".

* **Ein `Dispatcher`** je Fenster (`tools/spark/app/Services.fire`), geleert aus `Workbench.Cycle` (dem Tick der Wurzel): `ServeClient`,
  `BackgroundCheck`, `PlanClient`, `RunClient`, `BuildClient`, `TestClient`, der Runner des nativen Programms und die Jobs von `IForge.Run`/`Plan`;
  jeder Handler gebunden (`on this`), nichts wartet auf einen Prozess. serve startet erst, wenn eine Sprache es braucht (der kleine Modus startet
  sonst nichts).
* **`spark.lang.fire`** (`Language.fire`, `FireLanguage : Spark.ILanguage`): `serve.Open` beim Laden (mit dem Projekt des Plans als Kontext), jede
  Änderung als eine `serve.Edit` + `check.Changed` (das Neueste gewinnt, eine veraltete Analyse wird auf dem Server abgebrochen), Diagnosen über
  `host.Publish` in die Fehlerliste (Fehler vor Warnungen, Zahl im Titel, Klick springt) und als Kringel (vom Spaltenanfang bis Wortende; Spalte 0:
  die Zeile), Vervollständigung, Hover (Kopf + Doc-Kommentar), Signaturhilfe, Definition (F12, auch in andere Dateien - sie öffnen sich; eine Prelude
  schreibgeschützt aus `preludeSource`, seit 14.12.2026 im Datei-Viewer wie `FileViewerWindow` des C#-spark), Verweise (Shift+F12, Panel *Verweise*), Gliederung (Panel *Gliederung*, folgt dem aktiven Dokument, Doppelklick
  springt), Faltung und `#if`-Bereiche nach jeder Analyse; Save As öffnet unter dem neuen Pfad, ein Dokument ohne Datei bekommt einen Pfad im
  Temp-Ordner. Neustart von serve (`OnReady(n > 1)`): Statusmeldung "Sprachdienste neu gestartet", die Analysen kommen neu.
* **`IForge`** (`Forge.fire`) auf den Clients: `Serve` (rohe Antwort als JSON), `Generate` (über serve), `Run`/`Plan` als Jobs, `Cancel`.
* **Solution Explorer** (`Explorer.fire`): Ordner/Projekt/Solution öffnen (Datei > Projekt oder Solution öffnen, Startargument, zuletzt geöffnet),
  Baum Solution > Projekte > Ordner > Dateien (der Zustand der Knoten bleibt beim Neuladen), neu geladen nach Ereignissen des Dateibeobachters, jedes
  Projekt als `project` an serve (`ServeParams`), die Prüfung des ganzen Projekts (`checkProject`) für die nicht offenen Dateien in der Fehlerliste;
  Leiste: neue Datei aus den Vorlagen (`forge templates`/`forge new`), neuer Ordner, Umbenennen (offenes Dokument folgt), Löschen mit Rückfrage,
  neu lesen; Datei > Neu > Solution/Projekt über `forge new` (mit Solution). Zuletzt geöffnete Dateien **und** Solutions (`RecentList`). Der kleine
  Modus wechselt beim Öffnen eines Projekts in den vollen.
* **Ausführen** (`Runner.fire`): Start (F5) / Stopp (Shift+F5) / Neu starten (Strg+Umschalt+F5) aus Titelleiste, Leiste und Menü (im kleinen Modus
  nehmen die Tasten den Weg über `onKeyPreview`), Konfiguration und Engine aus der Pille bzw. dem Menü (`-m DEBUG|RELEASE|PERFORMANCE`; Native: `forge
  build --engine native`, dann das Programm), vorher werden geänderte Dateien gespeichert; Ausgabe- und Fehlerzeilen im Panel *Ausgabe*, darunter die
  **Eingabezeile** (Enter/Senden an stdin), Exit-Code in Ausgabe, Status und Laufzeit-Panel, Stopp nur aktiv während eines Laufs; Build-Fehler in
  Fehlerliste und Build-Log. **Bauen** (nativ, `BuildClient`) mit Fortschritt in der Statusleiste, Abbrechen; **Testen** (Test > Alle Tests, `TestClient`)
  mit den Ergebnissen im Panel *Tests*.
* **Eigene Dialoge** (`Dialogs.fire`, E10: ein Popup der Wurzel, modal für das Fenster, Escape/Enter): **Einstellungen** (Sprache, Design,
  Schriftgröße und Tabulatorbreite des Editors), Eingabe, Rückfrage, Vorlagen; **Erststart-Assistent** (`FirstStart.ShouldRun`: Sprache, Design, git
  gefunden oder der Plan von `Setup.Tools.InstallPlan("git")` mit "git installieren" über `Setup.Tools.Install`, erhöht; Fertig/Überspringen =
  `Done()`; Hilfe > Einrichtung zeigt ihn wieder).
* **Einstellungen** jetzt auf `Spark.Services.Settings` (`settings.json` in `FIRE_SPARK_HOME`/XDG/APPDATA wie bisher, Punkt-Schlüssel), vom
  Dateibeobachter neu gelesen, wenn ein anderes Programm die Datei ändert (Design, Kultur, Editor folgen); das **Dock-Layout** (Größen der Ränder, je
  Panel versteckt/Rand) als `spark.layout` (`SetJson`), beim Start wiederhergestellt, Ansicht > Layout zurücksetzen.
* **Tests** (`forge test tools/spark/app/spark.fireproj`, VM; die Tests setzen `FIRE_DISPLAY=headless` und `FIRE_SYSTEM_THEME=off` selbst, wenn sie
  fehlen - forge test kennt keine Umgebung je Projekt): 19 - zu den 9 des Rahmens `testing/services_tests.fire`: Solution öffnen (Baum, Projekt an
  serve), Fehler tippen -> Fehlerliste + Kringel, Klick springt, Gliederung; Vervollständigung nach `.`, Signaturhilfe, F12 öffnet `greeter.fire`,
  Shift+F12 Verweise, `kill -9` von serve -> Neustart-Meldung und wieder Vervollständigung; F5 im kleinen Modus (Ausgabe, Exit-Code 0), ein Fehler
  beim Bauen in der Fehlerliste; Eingabezeile und Stopp; Testlauf und nativer Build mit Fehler; Dateien anlegen/umbenennen/löschen mit Rückfrage,
  Vorlage; Einstellungsdialog (Kultur, Schrift, Tab, Escape) und Neu lesen von der Platte; Erststart (kommt, nicht nach `Done`, wieder nach einem
  anderen Stempel); Layout. **Ende-zu-Ende**: `tests/spark/solution` (`forge conformance spark/solution`, Suite wie `tests/linkage`): `spark --play
  play.txt` (`Play.fire`: Schritte `open`, `type`, `key`, `wait-error`, `wait-output`, `input`, ...) in der VM - Solution, Fehler, Vervollständigung,
  F12, F5 mit Eingabe. Bilder: `FIRE_SPARK_SHOTS=<ordner>` schreibt auch `spark-fire-solution-dark-de.png` und `spark-fire-run-small-dark-de.png`.

#### Stand F1, Spur 8: was F-M1 noch fehlte (30.11.2026)

**Erledigt** (jedes mit Tests, `tools/spark/app/testing/f1_tests.fire`, VM; Ende-zu-Ende `tests/spark/f1`):

* **Neu laden von der Platte** (`Disk.fire`, `DiskWatch`): die Ordner der offenen Dokumente werden beobachtet (`IO.FileWatcher`, einer je Ordner,
  ohne Unterordner); ändert ein anderes Programm eine Datei, liest spark sie neu (Ereignis `"disk"` des Dokuments, der Editor lädt neu und sagt es der
  Sprache), ein Dokument mit Änderungen fragt erst (Nein behält sie und fragt erst bei der nächsten Änderung wieder). Das eigene Speichern ist keine
  Änderung (`Document.diskText`).
* **Strg+Klick** geht zur Definition: `ui.code` hat `CodeEditor.OnCtrlClick(offset)` (Strg, auf dem Mac Cmd; nur im Code, nicht im Markup).
* **Die Fehlerliste filtert**: eine eigene Leiste als Daten (`Workbench.errorTools`) - Fehler, Warnungen, Meldungen je mit ihrer Zahl ein/aus und nur
  das aktive Dokument. Nebenbei: die Leisten finden ihren Eintrag beim Klick über die Kennung wieder (vorher bekam der Klick eine Kopie des Eintrags,
  die das Lambda gefangen hatte - ein umschaltbares Werkzeug und eine Auswahl änderten die Leiste selbst nicht).
* **In Klassendateien aufteilen** (Bearbeiten > Refactoring, Kontextmenü im Editor und im Explorer): jede Typdeklaration einer Datei in eine eigene Datei, Enums/Units wählbar zusammengefasst; die neue Anfrage `declarations` von serve (Token-genau), der reine Plan `ClassSplitter` (`tools/spark/services/66_split.fire`, Tests `split_tests.fire`), der Dialog (`tools/spark/app/Refactor.fire`). Dazu die Projekteinstellung `defaultNamespace` (ungesetzt: der Name des Projekts) und `$namespace$`/`$namespaceBegin$`/`$namespaceEnd$` in den Vorlagen: neue Klassen-Dateien liegen im Namespace des Projekts ([projects.md](tools/projects.md#the-default-namespace), [templates.md](tools/templates.md)).
* **Umbenennen eines Symbols** (Bearbeiten > Symbol umbenennen, F2, auch im kleinen Modus): **serve** kann jetzt projektweit - `references` mit
  `"scope":"project"` und die neue Anfrage `rename` (Fähigkeiten `referencesProject`, `rename`; additiv, [FORGE_SERVE.md](spec/FORGE_SERVE.md), geprüft
  von `tests/ide/serve-rename`): die anderen Dateien des Projekts werden wie ein Dokument indiziert, derselbe Name ist dieselbe Deklaration bei gleicher
  Datei, Zeile, gleichem Namen und Besitzer. spark fragt den neuen Namen, zeigt, was sich ändert, und fragt **vor dem Überschreiben**: die offenen
  Dokumente bekommen die Edits im Editor (ein Schritt Rückgängig), die anderen Dateien werden auf der Platte geschrieben; eine Datei, die sich seit
  dem Lesen durch serve geändert hat (an einer Stelle steht nicht mehr der alte Name), wird genannt und nicht angefasst. Verweise suchen (Umschalt+F12)
  sucht jetzt im ganzen Projekt (`ServeClient.ProjectReferences`, `Rename` -> `RenamePlan`).
* **In Dateien suchen** (Bearbeiten > In Dateien suchen, Strg+Umschalt+F; [spark.md](tools/spark.md#find-in-files)): das Panel *Suchergebnisse* mit Groß-/Kleinschreibung,
  ganzem Wort, regulärem Ausdruck, Bereich (Dokument, offene Dokumente, Projekt, Solution, Ordner) und Dateifilter; die Suche läuft in Schritten je Zyklus
  (`Spark.Services.FileSearch`, `tools/spark/services/49_search.fire`, abbrechbar), offene Dokumente mit ihrem ungespeicherten Text; Treffer nach Datei
  gruppiert, Doppelklick öffnet die Stelle. *Alle ersetzen* mit Vorschau, Rückfrage, alles-oder-nichts auf der Platte, offene Dokumente im Editor, eine
  *Refactoring rückgängig* (Tests `find_tests.fire`, `search_tests.fire`).
* **Kontextmenü des Code-Editors** (Gehe zu Definition, Verweise suchen, Umbenennen, Refactoring, Kommentar umschalten, Haltepunkt, Markup öffnen, In
  Dateien suchen, mit Tasten; der Rechtsklick setzt vorher den Cursor) und des Markup-Texts (Kommentar umschalten, Code-Behind, generiertes Skript,
  Ansicht, Eigenschaften). Formatieren und *Bis Cursor ausführen* fehlen noch (kein Formatierer, kein Befehl im Debugger; beide stehen unter *Offen: spätere Punkte*).
* **Klassen und Member in der Leiste des Code-Editors**: eine Baum-Box wie die des Build-Ziels (spark.api 1.10: `ToolItem.Levels`, `Width`), aus der
  Gliederung von serve, folgt dem Cursor, die Wahl setzt den Cursor auf den Namen.
* **Einstellungsseiten der Erweiterungen**: der Dialog hat eine Liste von Seiten - Allgemein, je Seite der deklarierten Einstellungen der
  Beschreibungen (bool, choice, int, float, string; gruppiert nach `page`) und die `ISettingsPage` der Erweiterungen
  (`Workbench.RegisterSettingsPage`); OK prüft erst (keine Zahl, eine Seite sagt nein: die Seite kommt nach vorn, der Dialog bleibt).
* **Solution Explorer**: Kontextmenü passend zum Knoten (Datei/Ordner: Öffnen, Neu, Umbenennen, Löschen; Projekt: Neu, **Als Startprojekt
  festlegen** - `startup` der Solution -, **Verweis hinzufügen** - eine Bibliothek der Solution, relativ, oder ein Paket; Solution: Neues Projekt;
  Neu lesen), `ui`: `TreeView.OnContextMenu(node, holder)` und `NodeAt`. **Ziehen**: eine Datei oder ein Ordner auf einen Ordner, ein Projekt oder
  eine Datei verschiebt dorthin (ein offenes Dokument folgt), Dateien eines anderen Programms werden kopiert. spark schreibt die Projekt- und
  Solution-Dateien mit `JsonNode` (die Reihenfolge bleibt).
  **Markup-Datei und Code-Behind** (`X.fxml` / `X.fxml.fire`): Umbenennen, Löschen (eine Frage, die beide Dateien nennt) und Verschieben nehmen das Paar mit;
  ein vergebener Name (der der Markup-Datei oder des Code-Behind) wird gemeldet, bevor etwas bewegt wird (`ExplorerMenuTests.CodeBehindPair`,
  `ExplorerTests.CodeBehindOf`); Kopieren (Strg) nimmt das Code-Behind nicht mit (offen).
* **Programmargumente** (Ausführen > Programmargumente): je Ziel (Skript, Projekt, Solution) in `spark.runArguments`, getrennt an Leerzeichen,
  `"..."`/`'...'` halten Leerzeichen; die VM und das native Programm bekommen sie. **CPU und Speicher** im Laufzeit-Panel als Text und Verlauf
  (`ProcessStats` in spark.services: alle 500 ms aus `/proc`, `Job.ProcessId`, `RunClient.ProcessId`).
* **Test-Explorer als Baum**: Klassen mit ihren Tests (bestanden von allen; eine Klasse mit einem Fehler klappt auf), eigene Leiste als Daten (alle
  ausführen, die gewählte Klasse oder den gewählten Test erneut - auch Doppelklick, `--filter` -, anhalten, auf-/zuklappen).
* **Fortschritt als Balken** in der Statusleiste (`ToolStripProgressBar`): die Schritte eines Builds (auch des Builds vor einem Lauf) und die
  Ergebnisse eines Testlaufs; versteckt, wenn nichts mit Schritten läuft.
* **Schwebende Panels im Layout**: `spark.layout` hält ein schwebendes Panel mit Ort und Größe seines Rahmens und dem Rand, an den es zurückgeht.
* **Texte** fr/es vollständig (der Test der Kulturen prüft jetzt alle vier Sprachen).
* **Tests**: `forge test tools/spark/app/spark.fireproj` 28 (19 von vorher, 9 neu in `f1_tests.fire`), `tools/spark/services` 33, `packages/ui.code` 39,
  `packages/ui` 34; `forge conformance spark` 2 (neu `spark/f1`), `forge conformance ide` 17 (neu `ide/serve-rename`).

#### Stand F1, Spur 9: die letzten offenen Punkte (30.11.2026)

**Erledigt** (jedes mit Tests; spark: `tools/spark/app/testing/f1b_tests.fire`, VM):

* **Ausnahmen in Handlern** verschwinden nicht mehr: `Spark.Services.HandlerFault` (Quelle, `Klasse: Meldung`, Stack-Trace) an `OnFault` des
  `ServeClient` (Handler einer Antwort, `OnDiagnostics`, `OnReady`, `OnEnded` - ein werfendes `OnEnded` hält den Neustart nicht auf) und des
  `Dispatcher` (was ein `Pump` oder eine gepostete Aktion wirft); der Client und die übrigen Aktionen laufen weiter. spark schreibt es mit dem Trace in
  die *Ausgabe* und einen Hinweis in die Statusleiste ("Interner Fehler in serve: hover - siehe Ausgabe"), auch für seine eigene gepostete Arbeit
  und die Jobs von `IForge`.
* **Lokale Namen** in serve (additiv, Fähigkeit `locals`, [FORGE_SERVE.md](spec/FORGE_SERVE.md) "Lokale Namen", `tests/ide/serve-locals`): lokale
  Variablen, Parameter von Methoden/Konstruktoren/Lambdas und Lambda-Parameter lösen auf das Token ihrer Deklaration auf - `definition` (die
  Zeile), `hover` (`local`, `parameter`, `lambdaParameter` mit Typ), `references` und `rename` (nur im Dokument). Zwei Schleifen mit `var i` sind
  zwei Variablen, `this.n = n` trennt Feld und Parameter (vorher nahm das Umbenennen des Feldes den Parameter mit). In spark: F2, F12, Strg+Klick,
  Umschalt+F12 und neu die **Hervorhebung** der Stellen des Namens am Cursor (`CodeEditor.SetSymbolHighlights`/`ClearSymbolHighlights`, eine Farbe
  der Palette `symbol`; ein Edit löscht sie; spark fragt serve `references` im Dokument, wenn der Cursor auf einen anderen Namen kommt).
* **Überschreibungen und Implementierungen** (Fähigkeit `hierarchy`, `tests/ide/serve-hierarchy`): `rename` und `references` mit `scope` `project`
  nehmen die Familie einer Methode oder Eigenschaft mit - die Wurzeln über ihrer Klasse und alles, was sie trifft (eine Klasse mit zwei Interfaces
  verbindet beide); `"hierarchy": false` gibt das alte Verhalten. Reicht die Familie in eine Prelude, ist `rename` `null`.
* **Kommentare in Projektdateien bleiben**: `json` liest Kommentare nur und schreibt ohne sie, darum `Spark.Services.JsonText` - minimale Edits am
  Text (ein Wert wird an seiner Stelle ersetzt, ein neues Glied oder Element mit der Einrückung seiner Zeile hinter das letzte, ein Kommentar
  hinter dem letzten bleibt auf seiner Zeile). Startprojekt, Verweis hinzufügen und jetzt auch Umbenennen/Verschieben: die `entry` eines Projekts,
  die `projects` der Solution und die `references` der anderen Projekte folgen einer umbenannten Datei bzw. Projektdatei.
* **Die Stelle eines Tests**: `forge test --report json` nennt in `start` und `result` additiv `file` (voller Pfad) und `line` (die Zeile der
  Methode; die Zeile `S` des Treibers trägt beides). `TestCase.File`/`Line`; der Test-Explorer springt mit Doppelklick und *Zum Test gehen* (Leiste)
  dorthin, eine Klasse zu ihrem ersten Test (*Erneut ausführen* bleibt in der Leiste).
* **Gelöschte Dateien**: löscht ein anderes Programm die Datei eines offenen Dokuments (im nächsten Zyklus noch weg - neu schreiben ist kein
  Löschen), fragt spark: behalten (ungespeichert, Speichern schreibt sie neu) oder schließen. Was der Solution Explorer selbst löscht, schließt ohne
  Frage.
* **Layout anderer Fenster**: `spark.layout` hält je schwebendem Panel `group` (sein Rahmen), `tab`, `active` und `window` (ein eigenes Fenster,
  `SeparateWindows`); beim Start schwebt je Gruppe der erste Tab an Ort und Größe des Rahmens bzw. Fensters, die anderen kommen als Tabs dazu, der
  aktive wird gezeigt. `spark.separateWindows` (Einstellung) schaltet eigene Fenster für schwebende Panels ein.
* **`OnCtrlClick(offset)` im Markup-Schema** von `CodeEditor` (forge-c `markupschema.c`, C#-Spiegel, `libforge.c` neu erzeugt; `tests/ide/markup-ctrlclick`).
* **CPU und Speicher unter Windows und macOS**: `Process.CpuTimeOf(pid)`/`MemoryOf(pid)` im Package `process` (Windows `GetProcessTimes` und
  `K32GetProcessMemoryInfo` über `OpenProcess`, macOS `proc_pidinfo` `PROC_PIDTASKINFO` mit `mach_timebase_info`, Linux `/proc`); `ProcessStats`
  nimmt sie unter Windows und macOS, unter Linux bleibt der Weg über `/proc`. **Nur unter Linux gelaufen** (dort lesen dieselben Natives `/proc`, der
  Test vergleicht beide Wege). Windows: mit MinGW übersetzt und gebunden (`forge build -t windows`, `GetProcessTimes`/`OpenProcess` im Import,
  `K32GetProcessMemoryInfo` zur Laufzeit geladen), nicht ausgeführt (kein Wine hier); macOS: geschrieben, hier weder übersetzt noch ausgeführt
  (kein SDK).
* **Tests**: `forge test tools/spark/app/spark.fireproj` 33 (28 + 5; auch `--engine native` 33/33), `tools/spark/services` 38 (33 + 5),
  `packages/ui.code` 40, `packages/ui` 34, `tools/spark/api` 4; `forge conformance ide` 20 (neu `serve-locals`, `serve-hierarchy`,
  `markup-ctrlclick`), `forge conformance spark` 2, `forge conformance types --engine all` 295.

**Was F-M1 noch fehlt:** die Einstellungsseiten kommen seit F3 aus den Erweiterungen (`registry.SettingsPage`, auch aus Plugins: "Stand F3"); CPU und Speicher unter Windows und macOS sind auf diesen Systemen noch nicht gelaufen (siehe oben). Die Globalen eines Skripts und das
Umbenennen über Bibliotheken hinweg kamen mit Spur 10 (unten). Der native Build von spark geht seit dem 30.11.2026 (siehe oben); offen ist dort nur
der Speicher von forge-c unter 100 MB (`docs/spec/NATIVE_BACKEND.md`).

#### Stand F1, Spur 10: Globale, Umbenennen über Bibliotheken (30.11.2026)

* **Globale eines Skripts** in serve (additiv, Fähigkeit `globals`, [FORGE_SERVE.md](spec/FORGE_SERVE.md) "Globale Namen",
  `tests/ide/serve-globals`): ein Name, der im Code außerhalb jeder Funktion und Klasse erklärt wird (auch eine `foreach`-Variable), ist eine
  Globale - keine lokale: sie gilt im Code außerhalb der Funktionen und in den Funktionen des Skripts (nach lokalen Namen und den Mitgliedern
  der Klasse). `definition`, `references`, `hover` (`global`), `rename` und damit die Hervorhebung in spark.
* **Umbenennen über Bibliotheken** (Fähigkeit `renameRefusal`, `tests/ide/serve-rename-libraries`): eine Bibliothek, die ein Projekt der
  eigenen Solution ist (`inSolution` an den `libraries` von `forge plan --json` und der Nachricht `project`), wird mit umbenannt - ihre Dateien, die
  Überschreibungen und Implementierungen (`hierarchy`) und die anderen Projekte, die sie verwenden. Was außerhalb der Solution erklärt ist
  (Packages, die Standardbibliothek, Bibliotheken, die keine Projekte der Solution sind), wird nicht umbenannt: `rename` gibt `refused` mit dem
  Grund, auch für eine Methode, die eine solche überschreibt oder ein Interface von dort implementiert (das Umbenennen würde sie brechen).
  spark zeigt den Grund in der Statusleiste (`rename.refused`; Tests: `tools/spark/app/testing/f1b_tests.fire`,
  `tools/spark/services/testing/serve_tests.fire`).
* **Sprachänderung (Breaking Change, 30.11.2026): Mitglieder ohne Zugriffsmodifizierer sind privat** ([SPEC.md](spec/SPEC.md) 5.1.1, wie C#):
  Felder, Eigenschaften und Methoden (auch statische) ohne Modifizierer sind `private`, Konstruktoren ohne einen `public`; Klassen, Interfaces, Enums
  und die Mitglieder eines Interfaces bleiben öffentlich, Operatoren sind öffentlich. Eine Implementierung eines Interface-Mitglieds schreibt `public`
  (sonst `E4063`), ein `override` schreibt seinen Zugriff, und zwar den des überschriebenen Mitglieds (`E4085` ohne, `E4086` ein anderer); ein privates
  Mitglied kann nicht überschrieben werden (`E4087`). Ohne Warnphase eingeführt: Compiler (Parser, Resolver, Typprüfung, VM, nativer Generator,
  Reflexion, `any` zur Laufzeit), serve (Index, Vervollständigung zeigt private Mitglieder nur in der Klasse), die Generatoren (Markup, Schaltpläne,
  Datenmodelle, Enum-Helfer, der Treiber von `forge test`) und alles migriert: Prelude, Packages, spark, ember, Samples, Vorlagen, Tests, Doku.
  Bindungen, `PropertyGrid` und Spalten lesen öffentliche Mitglieder; `json` und `data` schreiben und lesen die Felder wie bisher unabhängig vom
  Zugriff; der Testtreiber ruft Tests unabhängig vom Zugriff.
  Konformitätsfälle `types/2815`-`2819`, `native/4881`.
* **Offen:** jede Methode ist virtuell, und die Prüfung zur Laufzeit (VM und nativ) vergleicht mit der Klasse, die die gefundene Methode erklärt: ruft
  der Code einer Basisklasse eine `protected` Methode, die eine abgeleitete Klasse überschreibt (`protected override`), wird das verweigert (die
  Basisklasse ist keine Ableitung der überschreibenden). Das war schon vorher so; richtig wäre die Prüfung gegen die erste Deklaration der Familie.
  Darum sind die Handler des Markups und `OnBuilt` öffentlich. Zugriffe in Lambdas mit `on ziel` auf Mitglieder des Ziels prüft der Compiler
  nicht (erst die Laufzeit).

### Phase F2 - Bauen, Debuggen, Testen (F-M2: der Alltag ohne C#-spark)

* Build, Build virtual, Build Solution, Clean, Publish, Pack (`--report json`, Overlays ungesicherter Texte, Abbrechen, Build-Fenster, Hase).
* Debugger: Port der Clients (`NativeDebugTarget`, `NativeDebugTransport`, `DebugJson`, Launch für VM, nativ, ESP32 - 2 000), Haltepunkte in der
  Randspalte, F5/F9/F10/F11, Threads, Scope (aufklappbar), Stack, Ausnahmen; neu: Watch.
* Test-Explorer (`tests`, `forge test --report json`), Profiler-Ansicht, Laufzeit-Panel, nativer Lauf, Projekteinstellungen, Toolchain-Dialoge,
  Einrichtung (`forge install-standard`, `toolchain-setup`).
* Größe: 6 000. Tests: gegen den Schein-Agenten (wie `fire.Testing`) und gegen `fire` mit echtem Programm; Ende-zu-Ende Haltepunkt/Schritt/Fortsetzen.

#### Stand F2: Bauen, Debuggen, Testen (1.12.2026)

**Erledigt** (jedes mit Tests; spark: `tools/spark/app/testing/f2_tests.fire`, spark.services: `tools/spark/services/testing/debug_tests.fire`, VM;
Ende-zu-Ende `tests/spark/debugger`):

* **Der Debug-Client** in spark.services (`55_debug.fire`, [SERVICES.md](spark/SERVICES.md) "DebugClient"): ein Port von `NativeDebugListener`,
  `NativeDebugTarget`, `NativeDebugTransport` und `DebugJson`, aber gepumpt - nichts wartet, jede Antwort und jedes Ereignis kommt aus `Pump` an
  einen Handler. tcp (spark lauscht auf 127.0.0.1, ein Programm mit anderem Token wird verworfen) und gerahmt über stdio (CRC-16, die Konsole
  zwischen den Rahmen); Haltepunkte nach Datei (auch für die Quellen eines Plugins, sofort nach `sources`), continue/step/pause, threads, trace,
  scopes, globals, this, expand, set, resume, terminate, profile, detach, die Hashes von hello (welche Dateien seit dem Bauen geändert sind),
  Zeitlimit je Befehl. **`DebugRun`**: baut für den Debugger (VM: `forge bytecode -m DEBUG`, nativ: `forge build --engine native -m DEBUG
  --debug-info`), startet mit `FIRE_DEBUG`, verbindet; `Attach()` nur die Verbindung für ein Programm, das ein anderer startet.
* **Der Debugger im Rahmen** (`Debugger.fire`): F5 im Modus Debug startet unter dem Debugger (VM oder nativ, aus der Pille bzw. dem Menü), während er
  angehalten ist, setzt F5 fort; F9 und ein Klick in die Randspalte setzen Haltepunkte (sie leben je Datei, auch über das Schließen des Editors
  hinaus, und folgen einer umbenannten Datei), F10/F11/Umschalt+F11 schreiten, vor einem Lauf starten F10/F11 das Programm angehalten an seiner
  ersten Zeile (der Prelude wird übersprungen), Umschalt+F5 hält an, Strg+F5 läuft ohne Debugger, Ausführen > Alle anhalten, Bis zum Ende,
  Fehler übergehen (Umschalt+F8). Die **Zeile des Debuggers** (Pfeil und Hintergrund, `CodeEditor.SetDebugLine`; ihre Datei öffnet sich). Panels:
  **Threads**, **Aufrufstapel** (Doppelklick: die Zeile), **Scope** (die Ebenen der Funktion, `this`, die Globalen; ein Knoten klappt auf und holt
  seine Felder vom Programm; offene Knoten bleiben beim nächsten Halt offen; Kontextmenü *Wert ändern...* über `set`), neu **Watch** (Pfade von
  Namen: `total`, `p.x`, `items[2].name`, `this.count` - je Halt neu ausgewertet; Leiste als Daten) und **Ausnahmen** (bei unbehandelten anhalten
  oder nicht, neu *bei throw anhalten*, übergehen, Liste; Leiste als Daten). Im kleinen Modus stehen Start (wird zu *Weiter*), Neu starten, Stopp,
  Schritt über/hinein/heraus und Haltepunkt in der Titelleiste; F10 öffnet im vollen Modus weiter die Menüs, solange keine Debug-Sitzung besteht
  (die Taste der Menüs), sonst ist es Schritt über (die Regel unten, "F10 im vollen Modus").
* **Protokoll additiv** ([NATIVE_DEBUG_PROTOCOL.md](spec/NATIVE_DEBUG_PROTOCOL.md)): der Befehl `exceptions` mit `thrown` - jeder Thread hält
  auch an einem `throw` an, den ein `catch` nimmt (Grund `thrown`, mit `exception`; weiter geht er zu seinem catch, `resume` gilt nicht); im
  Agenten der Runtime (`fire_debug.h`, `fire_rt.h`) und der VM (`vm_debug.c`). Der Agent leert stdout/stderr, bevor ein Thread anhält.
* **Bauen** (`Runner.fire`): Build (nativ), Build virtual (`--engine vm`), Build Solution (`--all`), Clean (bin/ und obj/ des Projekts bzw. aller
  Projekte), Publish (auch der Solution), Pack (eine Bibliothek: Dialog mit Version und Ordner, die Version kommt ins Projekt, `forge build -p
  <lib> -o <ordner>`), Schnellbuild (`--quick`), Abbrechen. **Ungespeicherte Texte** gehen als `--overlay <datei>=<kopie>` an forge (Build,
  Publish, Start, Debug, Tests) - nichts wird gespeichert (`spark.saveBeforeBuild` schaltet das Speichern wieder ein; eine Markup-Datei wird
  gespeichert, forge nimmt von ihr kein Overlay). Ein einzelnes Skript baut nach `bin/<name>` (virtuell `bin/vm-<modus>/<name>`) neben sich - forge
  allein schriebe `out.exe` in seinen Arbeitsordner. Das **Build-Fenster** ist das Panel *Build-Log* mit seiner Leiste als Daten (Bauen, Abbrechen,
  Leeren) und einer Zeile mit dem Stand; der Fortschritt als Balken in der Statusleiste.
* **Tests im Debugger**: Test-Explorer > *Debuggen* (und Test > Gewählten Test debuggen): `forge test -m DEBUG` mit `FIRE_DEBUG`, die VM der Tests
  verbindet sich (sie erbt die Variable), die Haltepunkte halten im Test. (Ohne `-m DEBUG` nennt die Programmdatei der Tests keine Quellen.)
  Native Tests sind keine Debug-Builds: Debuggen nimmt die VM.
* **Profiler-Ansicht**: Ausführen > Mit Profiler ausführen - das Programm läuft unter dem Debugger und zählt seine Zeilen (`profile`), das Panel
  *Profil* listet die Zeilen der eigenen Dateien nach ihrer Zeit (Treffer, µs, Anteil), eine Zeile springt.
* **Laufzeit-Panel**: nennt das laufende Programm (VM oder nativ, Prozess) - beim nativen Lauf, im Debugger und angehalten.
* **Projekteigenschaften** (Projekt > Eigenschaften, `Setup.fire`): die Einstellungen des Projekts auf Seiten (Allgemein, Build, Nativ &
  Toolchain, Ausführen: version, author, description, license, mode, floatWidth, intWidth, defines, output, engine, target, toolchain, linkage,
  optimize, port, baud, subsystem, globalJobs, arguments), an Ort und Stelle zurückgeschrieben (`JsonText`, neu `RemoveMember`: ein leerer Wert
  geht samt Komma und Zeile, Kommentare bleiben). **Toolchains** (Extras > Toolchains): die C-Compiler der Maschine, die Wahl für Build und
  Veröffentlichen (`toolchain.json` des Benutzers; die portablen Toolchains in `Toolchains/` neben forge), *Testen* (`forge toolchaintest`), eine portable Toolchain holen (`forge toolchain-setup
  tcc|w64devkit|watcom`); **Extras > Standardpakete** (`forge install-standard`); die Ausgabe im Build-Log.
* **Extras > Geänderte Pakete der Lösung installieren...**: die Bibliotheken der geöffneten Lösung gegen den Paketspeicher (`Spark.Services.PackageSources`,
  `68_packages.fire`: nicht installiert, geändert - Hash des Projektordners wie bei `forge install-standard` gegen die Marke des Speichers -, andere Version,
  nicht verglichen, aktuell) in einer CheckList, die fälligen angehakt; *Installieren* packt jede angehakte mit `forge build <Bibliothek> -o <Ordner>` und
  installiert sie mit `forge install` (Reihenfolge des Builds, Schritte eines `SetupRun` im Fortschrittsfenster mit Abbrechen, Zeilen im
  Build-Log); forge markiert den Ordner als aktuell (`.source-stamps.json` im Speicher). Tests `PackageTests.*` (services), `DialogCommandTests.InstallSolutionPackages`.
* **forge install** (`native/forge/project/install.c`, docs/tools/forge.md): eine `.fpk`, ein Bibliotheksprojekt, eine Lösung (`-p`) oder ein Ordner in den
  Paketspeicher - geprüft, gepackt, installiert in einem Schritt (statt `forge build` + `ember install`); `versionAutoIncrement` hebt die Version erst nach
  der Installation an, eine fertige `.fpk` hebt nichts an; Exit-Codes 0/1/2 wie `build` (docs/tools/errors.md). Test `tests/ide/install-package`.
* **Projekt > Bibliothek installieren** und **Extras > Paketdatei installieren (.fpk)...** (vorher "NotYet"): `forge install` für die gewählte Bibliothek
  (Auswahl im Solution Explorer, sonst das Projekt des aktiven Dokuments, sonst die einzige Bibliothek) bzw. die gewählte Datei, mit Fortschrittsfenster, Abbrechen und
  Build-Log wie die Aktion für die Lösung. Tests `InstallTests.*` (`tools/spark/app/testing/install_tests.fire`).
* **Markup-Probleme mit Spalte und Code** (`tools/spark/ext/markup/markup.fire`): `markupModel` liefert `line`, `column` und `code` (`E8xxx`, nur bei den Problemen
  des gebundenen Dokuments; der alte Leser nur `line`); der Designer zeigt die Schlangenlinie **unter dem Namen** an der Spalte (bei einem Fehler im Wert das
  Attribut samt Wert), nicht die ganze Zeile, den Hover mit Code und Text, die Liste unter dem Text mit Zeile, Spalte und Code, die Fehlerliste von spark mit dem Code (und der
  Spalte für den Sprung); der Sprung geht zu Zeile **und Spalte**. Test `F4Tests.ProblemColumns`. Offen: eine Spalte "Sp." im Raster der Fehlerliste (ändert `MainWindow.fxml` und die
  Referenzbilder des Hauptfensters).
* **Warnungen des Markup-Binders sichtbar** (13.12.2026, docs/ROADMAP_FXML.md "Stand phase 6d"): `markupModel` meldete sie schon mit `severity: "warning"`, der Markup-Editor
  (`ext/markup/markup.fire`) zeigte sie aber als **Fehler** (rote Schlangenlinie, Fehler in der Fehlerliste); jetzt gelbe Schlangenlinie und Warnung in der Fehlerliste
  (`SparkMarkup.Problem.Warning`). Der Build eines Projekts (`forge build`/`run`/`test`) gab sie gar nicht aus; jetzt `win.fxml(5,23): warning E8053: ...` im Text und
  mit `severity`/`line`/`column` im Bericht (`--report json`) - also in der Fehlerliste nach einem Build; `DiagnosticText` (services) liest `Datei(Zeile,Spalte)`. Die
  Schlangenlinien selbst (`UI.Code.Diagnostics`, rot/gelb nach Schwere) gab es schon. Test `F4Tests.BindingWarnings`.
* **Projekteigenschaften: `windowClass`** (Seite Ausführen): die Fensterklasse - Standard, `shared` oder `instance` (`Window.DefaultClass`, docs/ui/windows.md) -
  mit Tooltip und Hinweis darunter, wie die anderen Einstellungen an Ort und Stelle gespeichert (Standard nimmt sie aus der Datei); aus (der Wert bleibt, der
  Hinweis nennt den Grund), solange das Ziel keine Desktop-Fenster hat (`wasm`, Boards, DOS/Win3, macOS). Texte in allen sechs Sprachen, Test
  `F2Tests.ProjectWindowClass`.
* **`ui.code`**: `OnMarker`, `DebugLine`, `Markers.LinesWith`/`Clear` öffentlich (die Sichtbarkeit seit der Sprachänderung); `spark.api`: alle
  `CommandIds` öffentlich, neu `Continue`.
* **Ausdrücke im Debugger** (Protokoll additiv, [NATIVE_DEBUG_PROTOCOL.md](spec/NATIVE_DEBUG_PROTOCOL.md) "Ausdrücke", "Bedingte Haltepunkte"): der Befehl
  `evaluate` (ein Ausdruck in einem Rahmen eines angehaltenen Threads; Literale, Namen - Variablen, Parameter, `this`, Felder von `this`, Globale,
  statische Felder -, `a.b`, `a[i]` auf Arrays, Strings, `List`, `Dictionary`, `Count`/`Length`, `-` `!`, Arithmetik, Vergleiche, `==`/`!=`, `&&`/`||`,
  Klammern, `is of Klasse`, `is alive`; Aufrufe, Zuweisungen, `++`, `new`, Lambdas abgelehnt; das Ergebnis ein V mit `ref` zum Aufklappen). Gelesen und
  ausgewertet **im Agenten**: ein kleiner rekursiver Abstieg in `fire_debug.h` ohne Baum und ohne Tabellen, den der Agent der Runtime und der der VM teilen
  (`vm_debug.c` zeigt ihm ihre Rahmen, jetzt mit den Ebenen jedes Rahmens) - dieselben Ergebnisse in beiden, nichts ändert das Programm. Der Generator schreibt
  die Kette jeder Klasse (`DbgClass.isa`) und die statischen Felder (`DbgProgram.statics`). **Bedingte Haltepunkte**: `breakpoints` nimmt `[source, line,
  {condition, hitCount, hitOp, log}]`; der Thread wertet selbst aus (eine falsche Bedingung kostet keine Nachricht), eine Bedingung, die scheitert, hält an
  und nennt den Grund (`conditionError`), ein Ablaufverfolgungspunkt sendet `log` und läuft weiter.
* **spark**: `DebugClient.Evaluate`, `DebugBreakpoint` (Bedingung, Trefferzahl gleich/ab/jeder n-te, Meldung, aktiviert), `OnLog`. Im Rahmen: das
  Kontextmenü der Randspalte (Haltepunkt, bedingter Haltepunkt, Ablaufverfolgungspunkt einfügen; Einstellungen, deaktivieren, löschen) und der Dialog
  (`BreakpointDialog`), eigene Markierungen (`ui.code`: `BreakpointConditional` - ein "=" im Kreis -, `BreakpointLog` - eine Raute -, deaktiviert ein Ring;
  `OnGutterMenu`), das Panel **Haltepunkte** (alle, Einstellungen, an/aus, alle an/aus, löschen, alle löschen; Doppelklick: die Zeile). **Watch** nimmt
  Ausdrücke, das Programm wertet sie bei jedem Halt aus, Objekte klappen auf, ein Wert, der sich seit dem Halt davor geändert hat, ist hervorgehoben
  (`UI.TreeNode.Color`), ein Fehler zeigt seinen Grund. Der **Hover** über einem Namen (einem Pfad wie `p.x`) zeigt angehalten seinen Wert. Die Meldung eines
  Ablaufverfolgungspunkts geht ins Panel Ausgabe. **Haltepunkte und Watches bleiben** je Arbeitsbereich (Solution, Projekt, die Datei des kleinen Modus) in
  den Einstellungen (`spark.debugState`, neben Layout und zuletzt geöffneten Dateien) und kommen beim nächsten Start wieder.
* Ein natives Programm nimmt `FIRE_STDOUT_LINES` jetzt auch (die Runtime: stdout zeilenweise, Windows ungepuffert, wie die VM): seine Ausgabe kommt
  ohne Debugger zeilenweise ins Panel Ausgabe.
* Texte de/en/fr/es vollständig.
* **Tests (Ausdrücke)**: spark.services 53 (49 + 4 in `debug_tests.fire`: ein Agent zum Schein - die Optionen, `evaluate`, `log`, `conditionError` - und
  die echten Agenten: die VM über tcp und gerahmt über stdio und ein nativer Debug-Build - jede Konstruktion von `evaluate`, die Fehler, keine
  Nebenwirkung, bedingter Haltepunkt, Ablaufverfolgungspunkt, Trefferzahl, eine scheiternde Bedingung), spark app 44 (41 + 3 in `f2_debug_tests.fire`:
  Dialog und Panel, Watch und Bedingungen in der VM, das Speichern; auch `--engine native` 44/44), `packages/ui.code` 41 (40 + 1), `packages/ui` 34,
  `tools/spark/api` 4, `packages/process` 17, `forge conformance spark` 3 (`spark/debugger` jetzt auch mit bedingtem Haltepunkt,
  Ablaufverfolgungspunkt, Watch-Ausdrücken und dem Panel Haltepunkte), `forge conformance ide` 22.
* **Tests (vorher)**: `forge test tools/spark/app/spark.fireproj` 41 (34 vorher auf diesem Zweig + 7 in `f2_tests.fire`; auch `--engine native` 41/41),
  `tools/spark/services` 49 (39 + 9 in `debug_tests.fire` + 1 `JsonText.RemoveMember`), `tools/spark/api` 4, `packages/ui.code` 40, `packages/ui`
  34, `packages/process` 17; `forge conformance spark` 3 (neu `spark/debugger`: Haltepunkt mit F9, F5 hält, Aufrufstapel, Fäden, Scope, Watch, F10,
  Umschalt+F11, weiter, Ende), `forge conformance ide` 22, `forge conformance types --engine all` 300.

**Erledigt (der Rest von F2)** (jedes mit Tests):

* **Rahmen**: ein Rahmen, im Aufrufstapel gewählt (Doppelklick), ist der Rahmen von Scope, `this`, Watch, Hover und `evaluate`; seine Zeile hat eine eigene
  Markierung (`ui.code`: `CodeEditor.SetDebugFrameLine`, grüner Hintergrund und Pfeil, wandert mit dem Text), die Zeile des Debuggers bleibt; ein neuer Halt
  geht zurück zum innersten. Protokoll additiv: `scopes` und `this` mit `frame` (Pfade `F:`/`h:`, aufklappen und setzen wie die des innersten).
* **Haltepunkte folgen dem Text sofort**: nach einer Bearbeitung, die ihre Zeilen verschiebt (oder einen nimmt), bekommt das Programm einer laufenden Sitzung
  die neuen Zeilen gleich (`Debugger.TextEdited`), nicht erst beim nächsten Lauf, Speichern oder im Panel. Die Haltepunkte aller Dateien gehen als ein Befehl
  (`FlushBreakpoints`) - vorher ging erst eine leere Liste, und das Programm verlor die Trefferzahlen.
* **Kosten in der VM**: ein Halt und jede Prüfung eines bedingten Haltepunkts machen nur die Kette der Rahmen; Ebenen, Name und Position eines Rahmens entstehen,
  wenn der Agent ihn liest (`vmDbgReady`, `DBG_READY` in `fire_debug.h`). Gemessen (`FIRE_DEBUG_STATS`, Test `DebugTests.Deep`): Rekursion der Tiefe 2000
  mit bedingtem Haltepunkt auf der Zeile jeder Ebene - 2002 Ketten, 4003 gelesene Rahmen (vorher: die Ebenen von rund 2 Millionen Rahmen), der ganze Lauf mit
  Bauen in der VM 0,27 s.
* **Ausdrücke**: Verkettung von Strings mit `+` (der Text der anderen Seite wie im Programm; ein Objekt nicht - `ToString()` ist Code), `is of` einer
  Schnittstelle (`DbgClass.isa` nennt die Schnittstellen der Kette), `is in` (Einheiten), `is from`/`is under` (die Besitzkette), statische Felder über den Namen
  einer abgeleiteten Klasse, Zahlen mit Einheit (`5cm`; Anzeige mit Einheit wie im Scope). Weiter abgelehnt: Aufrufe, Properties und Indexer mit Code,
  Einheiten mit Umrechnungsfunktion. Grammatik in [NATIVE_DEBUG_PROTOCOL.md](spec/NATIVE_DEBUG_PROTOCOL.md) "Ausdrücke".
* **Bei throw anhalten** nimmt auch die Ausnahmen der Runtime (Index, Division durch 0, Zugriff auf `undefined`, zerstörtes Objekt), die ein `catch` nimmt - in
  VM und nativ; eine, die nichts nimmt, hält in der VM nicht mehr zweimal (erst `thrown`, dann `unhandled`), sondern einmal.
* **Native Tests im Debugger**: `forge test --engine native -m DEBUG --debug-info` (additiv: `--debug-info` auch für test), Test-Explorer > *Debuggen* nimmt die
  Engine des Laufs. Behoben dabei (forge, `gen/native.c`): eine einzelne Datei unter `forge test --engine native` gab der Quelle der Datei den Index des
  Testtreibers - Haltepunkte in Tests hielten nie, die Stacktraces nannten die Zeilen des Treibers.
* **F10 im vollen Modus** (die Regel): ohne Debug-Sitzung öffnet F10 die Menüs; mit einer (`Debugger.HasSession`: vom Bauen für den Debugger bis zum Ende,
  auch ein Test im Debugger) ist F10 Schritt über, auch solange das Programm noch baut oder läuft (dann sagt die Statuszeile, dass es nicht angehalten ist);
  ein offenes Menü nimmt F10 immer.
* **Build-Fenster**: die Leiste des Build-Logs hat *Build-Fenster* - das Panel schwebt (ein Rahmen über dem Hauptfenster, mit `spark.separateWindows` ein Fenster
  des Desktops; das Layout behält es), noch einmal: zurück an seinen Rand.
* **`spark.debugState`** behält höchstens 20 Arbeitsbereiche (der zuletzt gespeicherte ans Ende, die ältesten gehen).
* **Projekteigenschaften** mit den Seiten des C#-Dialogs: Symbol & Info (icon, fileVersion, comments), Verweise (eine Zeile je Verweis: `project <pfad>` oder
  `package <name> [<version>]`), Veröffentlichen (enabled, targets, engine, mode, target, toolchain, clean), Ordner (includedDirectories, excludedDirectories,
  exclude, syncGitignore), Notizen, die Solution (Startprojekt, ihre Einstellungen für alle Projekte, Notizen) und Toolchains (`fire.native.json` des Projekts:
  target, toolchain, `toolchains` und `targets` als JSON-Objekte, geprüft); jede Datei an Ort und Stelle zurückgeschrieben (`JsonText`, Kommentare bleiben).
* **ESP32 über UART** (spark.services `56_uart.fire`): `ISerialLink`, `SerialLink` über `Devices.SerialPort`, `DebugUart` (die Rahmen aus Bytes in beliebigen
  Stücken, das Log von ESP-IDF auch vor einem Rahmen in derselben Zeile, der Reset), `DebugEsp32` (forge build `-t esp32`, dann `idf.py -p PORT flash` als
  eigene Build-Aktion, dann die Verbindung). Geprüft gegen ein falsches serielles Paar (das gerahmte stdio der VM, in Stücken von 7 Bytes).
* **C# `NativeDebugTarget`**: `Evaluate` und `SetBreakpointOptions` (Bedingung, Trefferzahl, Meldung) - nur übersetzt, ohne eigenen Test.
* Texte de/en/fr/es vollständig.
* **Tests (Rest von F2)**: spark.services 58 (53 + 5 in `debug_tests.fire`: Deep VM/nativ, RuntimeThrown VM/nativ, UartTransport; die Rahmen und neuen Ausdrücke
  in den bestehenden Evaluate-Tests), spark app 49 (44 + 5: `F2DebugTests` Frames, LinesFollowEdits, F10InTheFullMode, BuildWindow, `F2Tests.DebugTestNative`,
  Persistence und ProjectAndToolchains erweitert; auch `--engine native` 49/49), `packages/ui.code` 42 (41 + 1), `packages/ui` 34, `tools/spark/api` 4,
  `packages/process` 17, `forge conformance spark` 3, `forge conformance ide` 22.

**Remote-Debug über eine serielle Schnittstelle (ESP32, ESP8266, dos16, dos32, bios16)** - umgesetzt, Hardware ungeprüft:

* **Agent**: der Generator schrieb `FIRE_DEBUG_UART`/`FIRE_DEBUG_STDIO`, die Laufzeit prüft `FIRE_DEBUG_TRANSPORT_UART`/`_STDIO` - ein Debug-Build für ESP32, ESP8266 und FreeRTOS hatte
  nie einen Transport (behoben; `tests/linkage/esp8266-project`). Neuer Transport **com** (`native/platform/std/fire_dbg_com.h`, `fire_debug.h` im Modus `DBG_POLLED`): 8250/16550 direkt,
  Empfang per Interrupt in einen Ring, der Agent ohne Thread an den Zeilen-Haken; die Konsole des Programms läuft über dieselbe Leitung (`fire_dbgConsole`). Neuer Befehl `hello`
  (späte Verbindung: ein Programm, das schon läuft). Der ESP8266-Debug-Build wurde gegen das echte ESP8266_RTOS_SDK v3.4 gebaut (kompiliert und linkt; dabei fiel ein Zeigertyp und
  `sizeof` eines Zeigers statt des Puffers beim Token auf). `dos16`, `dos32` (DOSBox-X) und `bios16` (QEMU) laufen end-to-end: `retro/dos16-debug`, `retro/dos32-debug`,
  `retro/bios16-debug` (`tests/retro/tools/dbgclient.py`).
* **spark.services**: `Devices.SerialPort.SetBaudRate` (Linux, macOS, Windows; ein Board und DOS bleiben bei 115200), `SerialLink.Baud`, `DebugClient.AskHello` (und ein `hello` mit `again`
  zählt nicht als Neustart), `DebugUart` mit dem Client eines Laufs, `57_remote.fire` (`RemoteConnections`: Liste der seriellen Ports aus dem Gerätemanager, Baudrate je Schnittstelle,
  Platz für andere Arten - ein Socket -, `RemoteSession`), `DebugRun.Remote` (bauen, bei einem Board `idf.py -p PORT flash`, verbinden; `AttachRemote` nur verbinden).
* **spark (App)**: nach dem Hasen im Build-Streifen, nur für ein Remote-Ziel sichtbar: Combobox **Schnittstelle**, Baudrate, Aktualisieren (nichts erkennt gesteckte oder entfernte
  Ports von selbst), Button **Remote** (Name der Schaltfläche: "Remote"); "Verbindung hinzufügen..." ist ein Platzhalter. Die Auswahl bleibt, wenn der Port verschwindet
  (als "nicht verfügbar" markiert, Remote startet dann nicht), Einstellungen `spark.remoteConnection`/`spark.remoteBauds`; `port`/`baud` des Projekts sind nur der Vorgabewert
  (die Toolbar gewinnt und wird nicht ins Projekt zurückgeschrieben). Texte in 6 Sprachen.
* **Offen**: `win16` hat keinen Transport (Win16-Comm-API mit Nachrichtenschleife; nicht prüfbar, siehe [Old PCs](targets/dos.md)); echte Boards, echte serielle Leitungen und echte PCs;
  ein Upload zum PC (spark kopiert nichts); Reset des Boards über RTS (`Devices.SerialPort` kann RTS/DTR nicht setzen, das Flashen startet das Board neu); `Sleep` auf DOS fragt die Leitung nicht ab;
  Programme mit fire-Threads unter dem COM-Transport; die Verbindung über TCP (die Liste ist dafür vorbereitet: `RemoteConnection.Kind`).

**Was F2 noch fehlt:**

* **ESP32**: nicht auf einem Board geprüft (hier keins, kein QEMU-Lauf des Debuggers): `SerialLink` an einem echten Port, das Flashen, ein Board. `Devices.SerialPort`
  kann RTS und DTR nicht setzen: `SerialLink.Reset` ist false - der Reset über RTS (EN) braucht ein Native in der Brücke von `devices` (posix `TIOCMBIS`/`TIOCMBIC`,
  Windows `EscapeCommFunction`) und im Gerätemanager des Hosts; bis dahin startet das Flashen das Board kurz vor dem Öffnen (ein USB-Seriell-Wandler, der beim
  Öffnen RTS setzt, hält es im Reset). Im Rahmen ist jetzt der Button **Remote** angeschlossen (`DebugRun.Remote`, siehe oben); `DebugEsp32` bleibt als eigenständige Klasse mit Test.
* **Datenhaltepunkte** (anhalten, wenn sich ein Feld oder eine Variable ändert): nicht gemacht. Im nativen Programm schreibt der erzeugte C-Code Variablen und
  Felder direkt (Locals oft in Registern); eine Änderung zu sehen hieße entweder jede Zuweisung im Debug-Build zu instrumentieren (Generator: ein Haken nach
  jedem Store - Größe und Tempo der Debug-Builds) oder bei jedem Zeilenhaken die beobachteten Werte zu vergleichen (zeilengenau, billig bei wenigen Werten, aber
  der Wert braucht eine feste Adresse: ein Feld über das Objekt mit Generation, ein Local nur, solange sein Rahmen lebt). In der VM bewegen sich die Slots von
  Scopes und Globalen beim Wachsen (realloc), ein Zeiger hält nicht; nötig wären Pfade (wie `ref`) je Zeile neu aufgelöst. Machbar wäre also: der Befehl
  `watchpoints` mit Pfaden, Vergleich beim Betreten jeder Zeile in beiden Agenten (Grund `dataChanged`, der alte und der neue Wert), ein Watch, der mit seinem
  Rahmen endet - nicht in diesem Schritt.
* Das Profil gibt es nur über den Debugger und nur als Zeilentabelle (keine Aufrufbäume, kein Profil eines nativen Laufs ohne Debugger).
* Der Erststart-Assistent bietet noch keinen C-Compiler an (nur git).
* Watch, Hover und Bedingungen werten weiter keinen Code aus (Aufrufe, Properties und Indexer mit Code, Einheiten mit Umrechnungsfunktion) - mit Absicht.

### Phase F3 - Erweiterungen laden (F-M3: ein Editor kommt als Plugin)

* `spark.api` Version 1, das Laden (Beschreibung lesen, bauen in den Cache, `Library.Load` bei Bedarf, Fehler, Abschalten, `Unload`), das Panel
  *Extensions*, *Open With...*.
* Die kleinen Editoren als Erweiterungen: Markdown (mit Hilfe-Ansicht), Hex, Bild, Build-Statistik, Profil, Paketaufzeichnung, Pixel - zwei davon als
  echte Plugins geprüft, die anderen statisch.
* Eine Beispiel-Erweiterung eines Dritten als Vorlage (`ember create --template spark-extension`), mit Editor und Generator.
* Größe: 1 500 Laden + 3 500 Editoren. Tests: ein Plugin laden/entladen/neu bauen nach geänderter `spark.api`, ein Plugin, das wirft; VM und nativ.

#### Stand F3: Erweiterungen laden (1.12.2026)

**Erledigt** (jedes mit Tests; spark: `tools/spark/app/testing/f3_tests.fire`, `ext_tests.fire`, VM; Ende-zu-Ende `tests/spark/extensions`;
[API.md](spark/API.md) "Versions and stability", "Registration", "Loading extensions", "The extensions of spark", "A template"):

* **`spark.api` 1.0, eingefroren**: `Spark.Api.Version()` 1, `Revision()` 0, `Text()` "1.0", `Check(api)` - das `"api"` einer Beschreibung gegen diesen
  spark (eine neuere oder ältere Hauptversion, eine Revision, die fehlt, keine Version: der Grund im Klartext, die Erweiterung wird nicht geladen). Die
  Regeln der Stabilität in API.md (innerhalb einer Hauptversion nur hinzufügen; ein Interface, das eine Erweiterung implementiert, bekommt keine neuen
  Mitglieder - die kommen in die Basisklasse). Neu: `IExtension`/`ExtensionBase` und `IRegistry` (`Editor`, `Command`, `Panel`, `SettingsPage`,
  `Language`, `Texts`, `Extension`, `Host`, `Folder`), in der Beschreibung `entry` und `title`, `Description.FromFile`, `Version`, `About`,
  `EditorsFor`, `EditorNamed`. Was die Sprachänderung versehentlich privat gemacht hatte, ist öffentlich (`Description.Languages`/`NewFiles`,
  `LanguageInfo.Matches`, `Toolbar.SetChecked`, `Symbol.EndLine`, `PanelBase.host`/`tools`).
* **Das Laden** (`tools/spark/app/Extensions.fire`): die Beschreibungen beim Start ohne Code (die eingebauten aus der eingebetteten Projektdatei, die
  Ordner aus `FIRE_SPARK_EXTENSIONS`, `<spark-Ordner>/extensions`, `ext/` neben spark bzw. `tools/spark/ext` eines Checkouts); geladen wird bei
  Bedarf - ein Dateityp, *Öffnen mit*, ein Befehl, eine Sprache, eine Einstellungsseite. Ein Plugin baut spark mit `forge build <projekt> --engine
  native --linkage plugin [--host <spark>] -o <cache>/<name>/<name>` (die gemeinsame Bibliothek für einen nativen spark - mit `--host`, wenn
  `<spark>.firehost` neben ihm liegt, spark ist jetzt `"linkage": "shared"` - und der Bytecode für die VM, ein Bau) in `<spark-Ordner>/extensions-cache`
  mit `stamp.json` (Schlüssel, Version von spark.api, Erfolg, Grund) und `build.log`; der Schlüssel ist ein Hash der Dateien der Erweiterung, der
  Quellen von spark.api und des Programms von spark - eine Änderung baut neu, ein gescheiterter Bau wird für denselben Schlüssel nicht wiederholt.
  Geladen wird `<name>.fireplugin` (die VM nimmt den Bytecode, ein nativer spark die Bibliothek daneben), dann `Reflect.New(entry)` und `Register`.
  Sagt `Library.Load` "built against another interface of the module 'spark.api'", baut spark einmal neu und lädt. Solange gebaut wird, zeigt das
  Dokument einen `PendingEditor`, danach den Editor der Erweiterung (oder, wenn es scheiterte, den Texteditor).
* **Fehler nehmen spark nicht mit**: eine Ausnahme beim Laden (Load, Einstiegsklasse, `Register`) schaltet die Erweiterung sofort ab (Meldung in der
  Statusleiste, in der Ausgabe und im Panel; ihre Dateien öffnen als Text); eine in einem Handler - die Aufrufe des Rahmens in den Editor (jetzt alle
  geschützt, auch `Position`, `Tools`, `CanUndo` im Zyklus) und alles, was ihre Elemente bei einem Ereignis oder beim Zeichnen werfen (neu
  `UI.Root.OnFault` im Package `ui`: die Wurzel macht mit dem nächsten Ereignis weiter) - schließt den Editor (das Dokument bekommt den Texteditor, der
  Inhalt bleibt); nach drei Fehlern ist sie für die Sitzung aus.
* **Abschalten/Einschalten, `Unload`**: abgeschaltet schließen ihre Editoren, was sie registriert hat, geht, ein Plugin wird entladen
  (`Library.Unload`); die Einstellungen behalten es (`spark.extensions.disabled`). Eingeschaltet lädt es wieder beim nächsten Bedarf (dasselbe
  Plugin noch einmal mit `Library.Load`). Ein Plugin, das nach dem Laden neu gebaut wurde, kann seine Klassen im Prozess nicht ersetzen: das Panel
  sagt "aktiv nach dem nächsten Start".
* **VM und nativ gleich**: in der VM (Entwicklung, die Tests, `tests/spark`) sind die eingebauten Erweiterungen statisch gelinkt wie im nativen
  spark, und Plugins werden mit demselben forge-Befehl gebaut und im selben Prozess mit `Library.Load` geladen (die VM lädt ihr `.fireplugin`, geprüft
  gegen die Schnittstellen der Module des Programms); nur `--host` fehlt in der VM.
* **Panel Erweiterungen** (Ansicht > Erweiterungen, Extras > Erweiterungen): je Erweiterung Name, Version, Art (static/plugin), Zustand, Meldung;
  darunter Titel, Version, Beschreibung; die Leiste als Daten - Einschalten, Abschalten, Neu bauen, Ordner öffnen, Build-Log.
* **Öffnen mit...** (Datei, Kontextmenü des Explorers): der Texteditor und jeder Editor einer nutzbaren Erweiterung, dessen Muster passt (beide
  Prioritäten); "Immer für .x-Dateien" merkt sich die Wahl je Typ (`spark.openWith`), sonst gilt sie für dieses Öffnen.
* **Einstellungsseiten der Erweiterungen**: `ISettingsPage` aus `registry.SettingsPage` (auch aus Plugins - der Dialog lädt die Erweiterung dafür)
  und die in der Beschreibung erklärten Einstellungen im Einstellungsdialog (wie seit F1, jetzt aus den gefundenen Erweiterungen).
* **Die kleinen Editoren als Erweiterungen** (`tools/spark/ext`, je eine Bibliothek mit Beschreibung, Leiste als Daten und Texten de/en/fr/es):
  `spark.markdown` (Text, Vorschau oder beides; Links in der Vorschau mit Zurück/Vor; die Hilfe: Hilfe > Dokumentation, Strg+F1 - `docs/README.md`),
  `spark.stats` (`.stats.json`), `spark.profile` (`.fireprofile`; neu *Ausführen > Profil speichern* aus dem Panel Profil), `spark.packets` (`.fplog`),
  `spark.pixel` (PNG/BMP/GIF über *Öffnen mit*; Stift, Radierer, Füllen, Pipette, Palette, Zoom, Raster, eigenes Undo, gespeichert als PNG) -
  statisch, dieselbe Registrierung; **`spark.hex`** (Binärdateien, jede Datei über *Öffnen mit*; ein Hex-Zeichen überschreibt ein Halbbyte, Undo,
  Suchen nach Bytes oder `"Text"`, Gehe zu Offset, 8/16/32 je Zeile) und **`spark.image`** (eingepasst oder gezoomt, Größe) als **echte Plugins**,
  gebaut und geladen in den Tests (VM) und im Fall `spark/extensions`. Portiert aus `src/fire.Editor` (die Berichte von Statistik und Profil als
  Markdown, die Kodierer von BMP/GIF des Pixel-Editors nicht). Seit dem 9.12.2026 sind auch `spark.hex` und `spark.image` **eingebaut** (Referenzen von
  `spark.fireproj`, `BuiltIns`): unter Windows mit MSVC wird spark `static` gebunden und `--linkage plugin` lehnt msvc ab - sie ließen sich dort nicht
  bauen; Plugins sind jetzt nur noch die Erweiterungen Dritter (docs/spark/API.md „Built in or a plugin“).
* **Vorlage eines Dritten**: `ember create --template spark-extension <Ordner> [--api ...]` - eine Solution mit der Erweiterung (ein Editor von
  `.fsm` als Plugin, Leiste, Befehl, Einstellung, Texte in vier Sprachen), ihrem Generator (`generators`, forge läuft ihn im Build) und einer Demo;
  `tests/spark/extensions` baut sie, lässt den Generator laufen und lädt den Editor in spark.
* **forge** (gefunden beim Laden echter Plugins, je mit Fall `tests/linkage/plugin-names`): (1) der Typname eines Feldes (Teil des Hashes der
  Schnittstelle eines Moduls) löste `Style` in `namespace UI` zu `Markdown.Style` auf, wenn das Programm `markdown` importierte - ein Plugin ohne
  diesen Import war "built against another interface of the module 'ui'" (`compiler.c` JsonTypeText: die Klasse des umgebenden Namensraums geht vor);
  (2) ein Plugin rief eine Methode eines Objekts des Programms über ein Interface (`IRegistry.Command`) als GetField + Call, weil der Prelude eine
  Klasse mit einem Lambda-Feld `Command` hat und keine Klasse des Plugins die Methode - die Methoden von Interfaces zählen jetzt als Methoden;
  (3) eine Bibliothek mit Linkage `plugin` (`--linkage plugin` oder ihre Einstellungen) wird als Plugin gebaut, nicht gepackt.
* **spark** nebenbei: `Document.Bytes()` eines Textes (`ToUtf8` gab es nicht), `SetBytes` behält eine Kopie und nimmt in einem Textdokument UTF-8,
  Binärdateien erkennt spark auch an einem Null-Byte; `HandlerFault.Message` ist öffentlich; das Panel Erweiterungen ist im gespeicherten Layout.
* **Tests**: spark app 62 (49 + 7 `F3Tests`: laden bei Bedarf, neu bauen nach Änderung - auch gegen eine andere Schnittstelle von spark.api und nach
  einem Stempel einer anderen Version -, eine neuere Hauptversion abgelehnt, ein Plugin, das beim Laden und in Handlern wirft - Werkzeug der Leiste
  und Klick in seine Ansicht -, Abschalten/Einschalten/Entladen, Öffnen mit, das Panel mit der Einstellungsseite eines Plugins; + 6 `ExtTests`:
  Texte vollständig, Markdown, Hilfe, Statistik und Profil, Pakete, Hex/Bild als Plugins und Pixel; `F2Tests.Profile` erweitert), spark.services 58,
  `tools/spark/api` 5 (+1), `packages/ui` 35 (+1 `FaultTests`), `packages/ui.code` 42, `packages/process` 17; `forge conformance spark` 4 (neu
  `spark/extensions`), `ide` 22, `types --engine all` 300, `linkage` 16 richtig (neu `plugin-names`), 1 falsch (`tls-engine`, bekannt), 2 nicht gelaufen.

**Was F3 noch fehlt:**

* **Nativ** ist das Laden einmal von Hand geprüft, nicht als Fall: der native spark (`forge build tools/spark/app/spark.fireproj --engine native`,
  Linkage `shared` mit `.firehost`; anfangs 21 Minuten und forge-c bis 1,8 GB, seit dem 2.12.2026 mit `--quick` 2,5 Minuten mit leerem Cache und unter einer
  Minute mit allen Modulen im Cache, Release 9 bzw. 2,5 Minuten, forge-c um 0,6-0,7 GB - `--quick` gilt für die Module, das Programm und große Bibliotheken
  sind geteilt, alles wird nebeneinander übersetzt, jede Bibliothek in einer eigenen Region erzeugt: NATIVE_BACKEND.md "Der Bau der Module") spielt `tests/spark/extensions/play.txt` mit derselben Ausgabe wie die VM: er baut `traffic` (die Vorlage; bis zum 9.12.2026 auch `spark.hex`) mit `--host`
  sich selbst und lädt ihre `.so`. `tests/spark` läuft in der VM; `forge test --engine native` der F3-Tests ist nicht gelaufen (die Plugins bräuchten
  das `.firehost` des Testprogramms - ob `forge test` es bei `"linkage": "shared"` schreibt, ist ungeprüft).
* Panels von Erweiterungen werden beim Laden Werkzeugfenster, stehen aber nicht im gespeicherten Layout; `languages` mit Klasse werden für
  `LanguageFor` geladen, nicht für Gliederung und Sprachdienste des Rahmens; `newFiles` stehen nicht in den Menüs; `when` eines Befehls wird nicht
  ausgewertet (nur `CanRun`); Tastenkürzel von Befehlen gehen über die Zeile im Menü (der kleine Modus hat sie nicht).
* Packages des Stores mit Eintrag `spark` (von ember installiert) und Bibliotheken der offenen Solution werden noch nicht gesucht - nur die Ordner oben.
* Art C (eigener Prozess) gibt es noch nicht. Ein Plugin, dessen Package-Natives spark nicht hat, lädt nicht (die Meldung von `Library.Load`); ob spark
  die Natives aller Standard-Packages mitbringen soll, ist offen (Größe).
* Ressourcen eines Plugins: `new Resource("...")` im Code eines Plugins gibt eine Ressource des Programms (die erste von `ui`), nicht die des Plugins
  (VM und nativ) - deshalb liest spark die Texte eines Plugins aus seinem Ordner. Ein Fehler von forge, nicht behoben.
* Der Pixel-Editor schreibt nur PNG (BMP und GIF werden als PNG gespeichert); Auswahl, Ebenen und die Encoder des C#-Editors fehlen. Der
  Hex-Editor fragt Suchen und Gehe zu noch nicht in einer eigenen Leiste (Bearbeiten > Gehe zu Zeile, `Find` über die API).

### Phase F4 - Designer (F-M4)

* `spark.markup` (Text + Entwurfsansicht über die Host-Anzeige + PropertyGrid, Klick ins Bild setzt den Cursor), `spark.circuit`, `spark.datamodel`,
  dann `spark.blocks` und `spark.mesh` (Vorschau mit scene3d).
* Generatoren Dritter in forge (Tabelle, VM in forge, Cache, Diagnosen) und in spark über `IForge.Generate`.
* Größe: 9 000 (die Modelle der Block/Mesh-Editoren 1 300 werden aus `fire.Tooling` portiert; Markup und Datenmodell über serve statt eigener Parser).
* Tests: Modelle gegen dieselben Dateien wie forge (`.fblocks`/`.fmesh` -> `.f3d` gleich), Vorschau gegen ein Programm, Bilder.

#### Stand F4: Markup, Datenmodell, Schaltplan, Block- und Mesh-Editor (6.12.2026)

**Erledigt** (jedes mit Tests; spark: `tools/spark/app/testing/f4_tests.fire`, `f4_data_tests.fire`, `f4_circuit_tests.fire`, VM;
[API.md](spark/API.md) "The Properties panel", "The extensions of spark"):

* **`spark.api` 1.1**: `Spark.PropertySet` und `Spark.Property` - was das Panel Eigenschaften für eine Auswahl zeigt, die kein Objekt mit Feldern
  ist (Attribute eines Markup-Elements, Werte eines Bauteils, ein Feld eines Datenmodells): Titel, Hinweis oder Fehler, Zeilen mit Art (`text`,
  `bool`, `integer`, `number`, `color`, `choice`), Wert, `IsSet`, `ReadOnly` und `OnSet(text)`. Die Workbench zeigt einen Satz mit Titel und Hinweis
  über dem Raster, jedes andere Objekt wie bisher mit seinen öffentlichen Feldern. `Revision()` ist 1; forge (`generators.c`) und ember
  (`manifest.fire`) nehmen jetzt auch `"api": "1.1"` an (vorher nur eine Hauptversion; Fall `ide/manifest-check`).
* **`spark.markup`** (`.fxml`, eingebaut): der Text mit den Farben des Markups, Vervollständigung und Fehlern aus forge serve, daneben (Auswahl
  *Text / Geteilt / Entwurf*, Einstellung `markup.mode`) die **Entwurfsansicht über die Host-Anzeige** (`UI.Host.HostView`): das Skript des Bildes
  kommt von serve (neu `markupModel` mit `preview`: die Elemente mit Stellen und Attributen, die Fehler von Parser und Generator, das Skript, das je
  Element meldet, wo es liegt); ein **Klick ins Bild setzt den Cursor** in den Start-Tag des Elements, das Element am Cursor ist umrandet. Die
  Attribute des Elements am Cursor (neu `markupAttributes`: was das Schema für das Element kennt, mit dem Editor des Werts) sind ein `PropertySet`;
  eine Änderung ist eine Änderung des Textes (ein Schritt Undo), das Bild folgt. Leiste: Ansicht, Element einfügen, neu zeichnen, das erzeugte
  Skript. serve ist das Modell des Markups - spark hat keinen eigenen Parser.
* **`spark.datamodel`** (`.fdata`, eingebaut): das Diagramm (Entitäten, Enums, Typen mit ihren Feldern und den Navigationen der Beziehungen;
  Kästen ziehen, die Ansicht schieben, Kästen ohne Platz unter den anderen, Beziehungen mit der Auswahl *Beziehung* und zwei Klicks, Diagramme
  wählen und anlegen), die Eigenschaften von Modell, Kasten, Feld oder Beziehung als `PropertySet` (Umbenennen zieht die Beziehungen mit), eigenes
  Undo, Kopieren/Einfügen eines Kastens als kleines Modell, die Ansicht *Text* (das JSON; ein Text, der kein Modell ist, bleibt und wird gesagt).
  Fehler und Code von forge selbst (`generate` von serve), das DDL der fünf Datenbanken über ein Skript, das `forge run` ausführt; die Datenbank wie
  im C#-Designer über die Kommandozeile: **Import** (`forge data import --format fdata`, Undo holt das Modell zurück), **Datenbank anlegen** (ein Skript mit
  `Ensure`), **Migration** (`forge data diff <Projekt> --url ... --title designer` nach `Migrations/MigrationN.fire`, geöffnet). Das Modell
  (`model.fire`) liest und schreibt die Datei im Format des C#-Designers (gleiche Reihenfolge der Schlüssel).
* **`spark.circuit`** (`.biscuit`, eingebaut): die **CircuitView von `circuits.ui` im Prozess von spark** (E4 (a)): sie simuliert live, solange
  das Dokument zu sehen ist, und hält an, wenn ein anderes aktiv ist (der Thread des Kerns stoppt). Links die Palette aus
  `Circuits.Symbols.Catalog()` mit Filter (eine Zeile startet das Setzen), in der Leiste Ausführen/Pause, Zurücksetzen, Tempo (gespeichert, mit
  Undo), drehen, spiegeln, einpassen, *Anschlüsse...* (Ein- oder Ausgang), *Importieren* (eine Datei von Falstads Simulator oder die Zwischenablage
  über `forge falstad`) und *Skript* (Fehler und Klasse von serve `generate`, dazu die Fehler der Elemente und Anschlüsse). Das gewählte Element
  (Name, die Eigenschaften seiner Art mit Einheit und Vorgabe, Modelle als Auswahl, seine Werte jetzt) oder ohne Auswahl die Schaltung (Klasse,
  Namensraum, Zeitschritt, Tempo, die **Stellungen** - Schalter, Potis, Wahlschalter, Logikeingänge - und die Pins der Ein- und Ausgänge) sind ein
  `PropertySet`. Undo, Kopieren/Einfügen (das JSON der Datei), Suchen und Ersetzen (eigene Leiste) gehen über die View.
* **Nachgezogen (zweite Runde F4)** - die offenen Punkte von Markup, Datenmodell und Schaltplan, je ein Commit mit Tests und Texten in de/en/fr/es:
  * **`spark.api` 1.2**: `IForge.RunWith(arguments, variables, line, done)` (ein Befehl von forge mit eigenen Umgebungsvariablen), die Arten
    `slider` (mit `Property.Minimum`/`Maximum`) und `button` (gehalten `"true"`, losgelassen `"false"`) einer Zeile des Panels Eigenschaften
    (`PropertyEditors.fire`: `PropertySlider`, `PropertyHoldButton`); *Ansicht* zeigt die Panels der Beschreibungen (lädt ihre Erweiterung,
    holt ein geschlossenes zurück; `Workbench.ShowExtensionPanel`).
  * **Markup**: die Entwurfsansicht folgt ihrem Bereich - `markupModel` nimmt `width`/`height` (das Bild in der Größe des Bereichs statt
    `Width`/`Height` des Markups, wie ein Fenster beim Ändern der Größe neu ausgelegt wird); ein Bereich anderer Größe zeichnet kurz danach neu.
    Werkzeug und Einstellung `markup.fit` schalten es ab (Fall `ide/serve-markup-model`, `F4Tests.Resize`).
  * **Datenmodell**: *Kasten zeigen...*, *Kasten ausblenden*, *Diagramm löschen* (Main bleibt), der Name des Diagramms als Zeile der
    Eigenschaften des Modells (ein vergebener Name wird abgelehnt), alles mit Undo; die Namen von Tabellen und Spalten, die Wörter von SQL sind
    (die Liste des C#-Designers), unter den Problemen. Das **Passwort** geht nicht mehr auf die Kommandozeile: spark gibt es `forge data` in
    `FIRE_DATA_PASSWORD` (`RunWith`), das Skript zum Anlegen liest es mit `Environment.Get`; das Feld ist maskiert (neu
    `UI.TextBox.PasswordChar`: gezeichnet und gemessen als das Zeichen, kein Kopieren, Ausschneiden oder Ziehen; Test
    `ClusterCaretTests.Password`). Tests `F4DataTests.Diagrams`, `Database`.
  * **Schaltplan**: die Palette ist das Panel **Werkzeugkasten** (`circuit.toolbox`, links angedockt, *Ansicht > Werkzeugkasten*; es setzt die
    Bauteile im aktiven Schaltplan) mit den **Bildchen der Bauteile** (die Pfade von `CircuitIcons.cs`, mit Bögen und Kurven in Linien zerlegt:
    `icons.fire`); die zehn **Beispiele** des C#-spark (*Beispiele...*, Ressourcen in `samples/`, Undo holt die Schaltung zurück); das Panel der
    **Ein- und Ausgänge** (*Anschlüsse...*: je Zeile Farbe - ein Klick bietet die Palette und ein Feld für `#RRGGBB` -, Name, Ein/Aus, Pin,
    Entfernen; *Eingang/Ausgang hinzufügen*); **Potis als Schieberegler** und **Taster, die gehalten werden, solange sie gedrückt sind**, im Panel
    Eigenschaften (die Zeilen bleiben, während sie bedient werden). Tests `F4CircuitTests.ToolboxSamplesPositions`, `Ports`.
* **Fehler, gefunden und behoben** (je mit Test):
  * spark: `DocumentClosed` rief `Closing(tab)` aus einem Lambda, das den Tab als **Kopie** gefangen hatte - kein Editor bekam je `Dispose` (jetzt
    an das Dokument gebunden; `F4Tests.Designer` prüft es).
  * Seit Mitglieder ohne Modifizierer privat sind, waren dokumentierte Mitglieder privat: `UI.PropertyItem` (Member, Getter, Setter, Choices,
    OnChanged, Tag), `UI.Host.HostView` (WorkingDirectory, Executable, HasExited, HasPicture, Start, Restart, Pump; Test `DrawsOnceAndEnds`),
    `Window.Idle` im Skript der Vorschau (jetzt `Cycle`, wie im C#-Spark), `Data.Tools.Run` (**jedes** `forge data` scheiterte mit TC012) und
    `Up`/`Down` der Migrationen, die `forge data diff` schreibt (`migrate` scheiterte; Fall `ide/data-tools`), `Circuits.PortDefinition.slot`
    (`AddPortDefinition` scheiterte in der VM; Fall `native/3435`) mit `Name`/`Direction`/`Pin`/`Color`/`Error`, und an `UI.CircuitView`
    `Undo`, `Redo`, `CanUndo`, `CanRedo`, `SelectAll`, `OnSelect`, `OnEdit`.
* **Tests** (zweite Runde): spark app 77 (+1 `F4Tests.Resize`, +1 `F4DataTests.Diagrams`, +2 `F4CircuitTests`), `packages/ui` 37 (+1),
  `tools/spark/api` 6, `forge conformance ide` 24, `spark` 4; **nativ** (`FIRE_BUILD_JOBS=1 forge test tools/spark/app/spark.fireproj --engine
  native`) einmal ganz: 77 von 77 (36 Minuten).
* **Tests** (erste Runde): spark app 73 (63 + 5 `F4Tests`: Lexer, Attribut ändern, Designer, Fehler, Vervollständigung; + 3 `F4DataTests`: Modell, Designer,
  Datenbank über forge data mit SQLite; + 2 `F4CircuitTests`: Editor, Schaltung und Import; `ExtTests` zählt 33 Textdateien; nativ siehe unten), `tools/spark/api` 6
  (+1), `packages/ui` 36, `packages/ui.code` 42, `packages/ui.host` 3 (+1); `forge conformance spark` 4, `ide` 24 (neu `serve-markup-model`,
  `data-tools`), `native` mit Filter circuits/data 62 richtig, 3 nicht gelaufen (Server), `native/3435` in VM und nativ richtig.

* **Dritte Runde F4** - die Lücken der ersten beiden, `spark.blocks`, `spark.mesh` und die Generatoren der Packages in spark, je ein Commit mit Tests
  und Texten in de/en/fr/es:
  * **`spark.api` 1.3** (additiv, Revision 3): **Dialoge für Erweiterungen** - `IEditorHost.Confirm(title, text, buttons, done)`, `Ask`,
    `Input(title, text, value, check, done)` (eine Prüfung sagt den Fehler unter dem Feld, der Dialog bleibt offen) und `Message`; spark zeigt sie
    als seine eigenen Dialoge (`ExtensionDialog`, auch headless). **`IPanel.Shown()/Hidden()`** werden gerufen, wenn ein Panel zu sehen ist bzw.
    nicht mehr; ein Panel einer Beschreibung kann `"when": "editor == <id>"` (auch `!=`, mehrere mit `||`) haben. Der Schaltplan fragt jetzt,
    bevor ein **Beispiel oder ein Import** die Schaltung ersetzt, und sein **Werkzeugkasten** blendet sich mit dem Schaltplan ein und aus. In `ui`:
    **`UI.Label.WordWrap`** (die Erklärung der Ein- und Ausgänge bricht jetzt um) und die dokumentierten Mitglieder von `UI.ComboBox`,
    `RadioButtons` und `AutoSuggestBox` sind öffentlich.
  * **`spark.blocks`** (`.fblocks`, eingebaut): das Modell (`model.fire`, portiert aus `fire.Tooling/BlockModel.cs`: Lesen und Schreiben Byte für
    Byte wie der C#-Editor, Teile, Animationen mit Schlüsseln, Raycast, Füllen), die 3D-Ansicht (Stift, Malen, Füllen, Radieren; rechte Taste
    radiert, rechts ziehen dreht), die Schicht von oben, Spiegeln x, Größe, Teile (Eltern, Drehpunkt) und die Schlüssel der Animation zur
    gewählten Zeit im Panel Eigenschaften, eigenes Undo. Die **Vorschau**: forge macht die Modelldatei aus dem **ungespeicherten** Text (serve
    `generate`), `scene3d` zeichnet sie im Prozess von spark auf einem Boden, die gewählte Animation läuft; **Export .f3d** schreibt dieselben Bytes
    wie `forge model`; die Probleme von forge in der Fehlerliste. Auf Wunsch des Benutzers liegt die **Farbpalette unter dem Editor** (ein
    äußeres `StackPanel`, vertikal: oben Ansicht und Vorschau, darunter die Palette über die ganze Breite) statt daneben wie im C#-spark.
  * **`spark.mesh`** (`.fmesh`, eingebaut): das Modell (portiert aus `MeshModel.cs`: Quader, Zylinder, Kugel, Ebene, Extrudieren, Verschieben,
    Skalieren, Drehen, Spiegeln, Umdrehen, Löschen, Raycast), Flächen in einer gedrehten Ansicht wählen (Klick, Shift), die Werkzeuge über die
    Dialoge von spark, die Mitte der gewählten Flächen im Panel Eigenschaften; Teile, Animationen, Palette, Vorschau und Export teilt es mit
    `spark.blocks` (`SparkBlocks.ModelEditor`).
  * **Generatoren der Packages in spark** (`Generators.fire`): eine Datei, die ein Generator eines Packages nimmt (die Tabelle von `forge generators
    --json` des Projekts der Datei), offen im Texteditor, erzeugt forge, während getippt wird (`IForge.Generate` mit dem ungespeicherten Text);
    Fehler und Warnungen des Generators mit Zeile und Spalte in der Fehlerliste (Quelle `generator`), *Ansicht > Erzeugte Ausgabe* zeigt die
    Klasse (schreibgeschützt). Dafür in forge: serve `generate` lädt das Projekt der Datei wie `forge generate` (vorher kannte serve die Generatoren
    einer Bibliothek nur nach einer `project`-Nachricht: "no generator takes"; Fall `ide/serve-generate-project`).
* **Fehler, gefunden und behoben** (dritte Runde, je mit Test):
  * forge: **jede Farbe einer eigenen Palette** in `.fblocks`/`.fmesh` wurde **0 (schwarz)** - gcc 13 mit `-O2` ließ die Schleife der Ziffern in
    `bmParseColor` weg (mit `-O0`, UBSan oder einem `fprintf` darin richtig; als Programm für sich nicht nachzustellen); die Funktion geht jetzt in
    einem Durchgang über die sechs Zeichen (Fall `ide/model-palette-colors`). Die Modelle der Beispiele waren in jedem Programm schwarz.
  * forge: `generate --overlay` und serve `generate` mit `text` wandelten bei **Modellen** die Datei auf der Platte um, nicht den Text
    (`mdConvertBytes`; Fall `ide/generate-model-overlay`) - die Vorschau eines geänderten Modells zeigte das alte.
  * `scene3d`: 74 dokumentierte Mitglieder waren privat (`Model.FromBytes`, `Parts`, `Animations`, `Object.Play`, `Advance`, ...; seit Mitglieder
    ohne Modifizierer privat sind) - jetzt `public`.
  * Port: `MeshModel.Extrude` gab einem ganz gewählten geschlossenen Körper (kein Rand) eine umgedrehte Kopie als Boden **in** ihm (C#: `All` über
    eine leere Folge ist `true`); jetzt nur bei einem Rand.
* **Tests** (dritte Runde): spark app 85 (+3 `F4BlocksTests`, +3 `F4MeshTests`, +1 `F4GeneratorTests`, +1 `F4Tests.ExtensionDialogs`), `packages/ui` 40, `ui.code` 42, `tools/spark/api` 7, `forge conformance ide` 27 (+3:
  `generate-model-overlay`, `serve-generate-project`, `model-palette-colors`), `spark` 4, `linkage` 21 richtig, 1 falsch (`tls-engine`, bekannt), 2 nicht gelaufen; **nativ** 85 von 85 (37 Minuten, `FIRE_BUILD_JOBS=1 forge test tools/spark/app/spark.fireproj --engine native`).

**Was F4 noch fehlt:**

* **`spark.blocks`** hat keine Auswahl (Kopieren, Einfügen, Kasten füllen) und keine Zeitleiste (die Schlüssel einer Animation sind Zeilen des
  Panels Eigenschaften zur dort gewählten Zeit), kein Schalter für den Renderer der Vorschau; **`spark.mesh`** hat eine gedrehte Ansicht statt vier
  (oben, vorn, Seite, 3D), wählt nur Flächen (keine Ecken, Kanten), kein Zeichnen von Flächen, Zusammenführen, Verschweißen, Teilen, Kopieren.
  Die 3D-Ansicht von `spark.blocks` zeichnet kleine Modelle klein (sie passt das ganze Gitter ein).
* Generatoren: spark nutzt sie im Texteditor; eine eigene Vorschau neben dem Text (wie Markup) gibt es nicht, nur *Ansicht > Erzeugte Ausgabe*.
* Markup: die Bilder der Tests sind Prüfungen der Stellen, keine Bildvergleiche.
* Schaltplan: (dritte Runde erledigt: Rückfrage vor Beispiel und Import, Werkzeugkasten mit dem Schaltplan, Umbruch der Erklärung,
  `Shown()/Hidden()`.)
* **Nativ**: `forge test tools/spark/app/spark.fireproj --engine native` lief einmal ganz (72 von 73; `F4DataTests.Designer` griff auf einen Kasten
  einer temporären Liste nach ihrer Anweisung zu - nativ zerstört, in der VM nicht; erst in spark umgangen, dann im nativen Backend behoben: was ein Aufruf über
  seine Argumentliste zurückgibt, geht an den Aufrufer, `finishArgs`; die Umgehung ist zurückgenommen, `F4DataTests.Designer` nativ richtig), danach die drei F4-Klassen nativ einzeln: 5, 3 und 2
  richtig. (Der ganze native Lauf nach der dritten Runde: 85 von 85, siehe oben.)
* Fragen an die Sprache (nicht geändert): ein Methodenverweis als Wert (`var f = Klasse.Methode`) übersetzt, scheitert aber zur Laufzeit ("no
  static field"); ein Zugriff auf ein privates Feld über einen Wert vom Typ `any` (eine untypisierte `List`) fällt erst zur Laufzeit auf, so blieben
  die privaten Felder der Packages oben unbemerkt; Warnungen in der Ausgabe von `forge bytecode` haben `"file": null`.
  Zweite Runde: ein Objekt, das ein Lambda fängt, ist eine **tiefe Kopie** zur Zeit des Lambdas (so dokumentiert
  `docs/language/12-lambdas.md`), SPEC 4.2.1 sagt dagegen "Objects are copied as a reference" - einer der beiden Texte ist falsch; die Zeilen der
  Ein- und Ausgänge lesen ihre Controls deshalb über Listen. Die Zuweisung an ein Feld, das es nicht gibt (`label.WordWrap = true` an
  `UI.Label`), übersetzt und scheitert erst zur Laufzeit. Von `UI.ComboBox` sind `Clear`, `SetItems`, `ItemsSource`, `Count` und
  `DisplayMember` privat, obwohl der Kommentar der Klasse sie nennt (nicht geändert; dritte Runde: jetzt öffentlich).
  Dritte Runde: ein Aufruf einer Methode, eines Konstruktors mit falscher Zahl von Argumenten oder ein Feld, das es an einem **typisierten**
  Empfänger nicht gibt (`List.Reverse`, `Animation(a, b, c)`, `ComboBox.OnChange`), übersetzt und scheitert erst zur Laufzeit. Ein Name in einer
  Klasse, die von `UI.Element` erbt, findet zuerst ein geerbtes Mitglied, dann einen Typ (`Template` war ein Feld, nicht das Enum von scene3d) -
  ist das so gewollt? `new float[3]` hat `undefined` in den Elementen, nicht 0 (erst eine Rechnung damit scheitert). `on`, `flat`, `copy`, `word`
  sind Schlüsselwörter, keine Namen.

#### Stand F4: der Markup-Designer mit der Maus (14.12.2026)

* **Werkzeugkasten** (`markup.toolbox`, links, solange eine Markup-Datei aktiv ist): *Zeiger* zuerst, dann die Klassen des Projekts, die Container, die
  Controls und die Elemente anderer Packages aus dem Schema (serve `markupElements`, neu), mit Filter. Eine Zeile rüstet das Element, ein Klick in die
  Entwurfsansicht oder ein Ziehen der Zeile setzt es ein; danach ist wieder der Zeiger markiert, Escape und der Zeiger brechen ab. Der Werkzeugkasten des
  Schaltplans hat ebenso *Zeiger* als erste Zeile (Escape markiert ihn wieder).
* **Ziehen und Ablegen** in der Entwurfsansicht: der Container unter dem Zeiger wird umrandet, die Stelle als Linie (Stapel) oder Rechteck (Dock-Seite,
  Gitterzelle, absolute Stelle mit `Left`/`Top`) gezeigt; der tiefste Container nimmt es, außer in einem Rand von 2 px, dort sein Elternteil. Der Text
  ändert sich minimal, ein Ablegen ist ein Schritt des Rückgängig-Machens, Escape bricht ab.
* **Zwischenablage und Kontextmenü**: Strg+C/X/V (eindeutige `Name`), Entf, Escape; Ausschneiden, Kopieren, Einfügen, Löschen, Anordnen (nach vorn/hinten,
  eins vor/zurück: die Reihenfolge des Markups), Elternelement wählen, Eigenschaften (spark.api **1.8**: `IEditorHost.ShowPanel(id)`).
* Ein Wechsel des Designers am Text (und Rückgängig) öffnet keine Vorschläge mehr (das `<` vor dem Caret).
* Tests: `F4DesignerTests` (7: Treffertest, Stellen, Textänderungen, Werkzeugkasten, Verschieben, Zwischenablage, Kontextmenü), `F4CircuitTests`
  (Zeiger, Escape), `ide/serve-markup-model` (`markupElements`), `tools/spark/api` (1.8).
* Offen: Mehrfachauswahl, Hilfslinien, Ablegen in die `Items` einer Liste.

#### Stand F4: der absolute Container im Designer (14.12.2026)

* **Absolute Container** (das Fenster, `Canvas`, `Panel` - ein `UI.Panel`, das seine Kinder nicht selbst anordnet; serve `markupElements` sagt es mit
  `layout: canvas`): die Ecke des abgelegten Elements kommt dorthin, wo der Zeiger es hält, das Rechteck zeigt seine Größe, `Left`/`Top` liegen auf einem
  Raster von 8 px (Einstellung `markup.grid`, 0: keins; Alt: ohne Raster). Im selben Container verschoben bleibt es an seiner Stelle im Markup, nur
  `Left`/`Top` ändern sich (`Anchor`, `ZIndex` bleiben); in eine andere Art Container gehen `Left`, `Top`, `Anchor`, in einen anderen Container `ZIndex`.
* **Griffe:** das gewählte Element eines absoluten Containers hat 8 Griffe; Ziehen schreibt `Width`/`Height` (links/oben auch `Left`/`Top`), auf dem
  Raster, ein Schritt des Rückgängig-Machens, Escape bricht ab.
* **Treffer nach ZIndex:** ein Klick (und ein Ablegen) trifft das oberste Element - nach `ZIndex`, dann der Reihenfolge des Markups, wie `UI.Panel` zeichnet.
* **Anordnen** schreibt in jedem `UI.Panel` (`markupElements`: `panel`) `ZIndex`-Attribute (die Werte von `UI.Element.BringToFront` ..., `0` entfällt; ein
  Textwechsel), die Reihenfolge des Markups bleibt; sonst (`SplitPanel` ...) wie bisher die Reihenfolge des Markups.
* **Vorgaben im Eigenschaften-Panel:** `[Default v]` an einem Member (ui: `Anchor` *Top, Left*, `Left`, `Top`, `ZIndex` 0) gibt serve `markupAttributes`
  als `default` weiter; ein nicht gesetztes Attribut zeigt sie, alle Haken weg schreibt `Anchor="None"`, die Vorgabe wieder gewählt nimmt das Attribut weg.
* Tests: `F4DesignerTests` (9: dazu die Regeln des absoluten Containers und der Designer im Canvas), `ide/serve-markup-model` (`panel`, `default`),
  `ide/markup-schema`, `ide/declindex`.

#### Stand F4: Punktraster, Hilfslinien und Mehrfachauswahl im Designer (14.12.2026)

* **Punktraster:** die absoluten Container der Entwurfsansicht zeigen das Raster (`markup.grid`) als Punkte in einer dezenten Farbe des Themas - nur dort,
  wo kein Kind liegt, nur im Designer; ein feines Raster oder ein großer Container wird ausgedünnt. Werkzeug *Raster* und Einstellung `markup.dots` blenden es aus.
* **Hilfslinien** (wie in Visual Studio): beim Verschieben und Größenändern in einem absoluten Container eine Linie, wo eine Kante auf der Kante eines
  Geschwisters oder des Containers liegt (oder die Mitte auf einer Mitte); innerhalb von 5 px rastet die Kante dort ein - vor dem Raster. Alt schaltet beides
  ab, `markup.guides` die Hilfslinien ganz (`layout.fire`: `Snaplines`).
* **Mehrfachauswahl:** Strg+Klick schaltet um, Umschalt+Klick fügt hinzu, ein Auswahlrahmen auf der leeren Fläche eines Containers wählt die berührten
  Kinder. Verschieben bewegt alle (in absoluten Containern `Left`/`Top` um denselben Weg, ein Schritt des Rückgängig-Machens; in einen anderen Container,
  wenn sie denselben teilen, in ihrer Reihenfolge); Kopieren, Ausschneiden, Löschen, Einfügen (die Lage zueinander bleibt) und Anordnen für alle; das
  Eigenschaften-Panel zeigt die gemeinsamen Attribute (*(mixed)*, eine Änderung schreibt sie in alle); Kontextmenü *Ausrichten*, *Gleiche Größe*,
  *Verteilen* in einem absoluten Container (`Arrangement`).
* Tests: `F4DesignerTests` (15: dazu Hilfslinien, Regeln der Mehrfachauswahl, Punktraster, Hilfslinien beim Ziehen, Mehrfachauswahl, ihre Befehle).
* Offen: Abstandslinien (Margin), Pfeiltasten zum Verschieben.

#### Stand F4: das Markup-Schema und der UI-Code (12.12.2026)

Cause: `UI.TreeView.SelectionMode` was missing in FXML; every new UI property has to be written in two places (the class in `packages/ui*` and the schema table `markupschema.c` of forge-c; the C# mirror `src/fire.UI.Markup` is obsolete). The first analysis concluded that the schema could not be derived completely and not without new language means, so only a consistency check was added.

**Revised (12.12.2026):** that conclusion no longer holds. Attributes with free names and arguments exist and need no language change (`docs/language/08-classes.md`), `FcAttributeDecl` keeps the argument texts, and the types of the members already give most value kinds (`Brush`, `Pen`, `UI.Thickness`, `UI.Geometry`, `Framebuffer`, enums, lambdas). The full plan - Parse/Bind/Emit, a project-wide declaration index, derivation rules with a minimum of annotations (`[Markup]`, `[NoMarkup]`, `[Content]`, `[MarkupCreate]`), the classification of the 184 ratchet entries (122 vanish without annotation, 15 are language constructs, 47 need an annotation or a small code change), custom elements and arbitrary roots - is in [ROADMAP_FXML.md](ROADMAP_FXML.md). The consistency check below stays as the safety net until its golden-test replacement exists (phase 3 there).


*Umgesetzt:* `SelectionMode` (`Single`, `Multiple`) und `OnSelectionChanged` am `TreeView` im Schema (`markupschema.c`, `libforge.c` neu erzeugt;
`TreeMarkupTests` in `packages/ui/testing/tree_tests.fire`, `docs/ui/markup.md`, `docs/ui/lists.md`). Konsistenzprüfung
`tests/ide/markup-schema-consistency`: sie scannt `packages/ui`, `ui.docking`, `ui.code` (öffentliche Felder und Lambdas mit Großbuchstaben am Anfang),
fragt `forge serve` (`markupAttributes`) nach jeder Klasse und vergleicht; die erlaubten Abweichungen stehen in `expected.txt` (**Ratsche**: ein neues
öffentliches Feld ohne Schema-Eintrag, ein Schema-Eintrag ohne Feld oder ein Feld, das nicht `public` ist, macht den Fall rot, bis das Schema, der
Code oder `expected.txt` angepasst ist). `expected.txt` ist zugleich die Liste der Lücken: `missing` (öffentlich, im Markup nicht setzbar, z.B.
`TextBox.Hint`/`PasswordChar`, `Button.ContentAlign`, `TreeNode.Color/Bold/Icon`, `FocusPen`, die `On...`-Events von `TreeView`/`CodeEditor`),
`extra` (im Schema, aber kein öffentliches Großbuchstaben-Feld: Umbenennung wie `Orientation`/`LeftSize`, Eigenschaften mit Rumpf, Bindungen wie
`ItemsSource`), `noelement` (Klassen von `Element`, die kein Markup-Element sind: Popups, Zeilen, `Fluent*`, `ToolStrip*ComboBox`).
**Fund:** 39 Schema-Einträge (Felder und Lambdas) zeigten auf Felder ohne `public` (`TextBox.MaxLength`, `Slider.Minimum/Maximum/LargeStep/Decimals`,
`ScrollViewer.VerticalScrollMode`, `CodeEditor.ShowLineNumbers`, `Line.X1`, `ProgressBar.Minimum` ...): das erzeugte `fxP.Maximum = ...` scheiterte mit
`TC012` (seit dem Wechsel auf "ohne Modifizierer ist privat", 30.11.2026). Jetzt `public` (`MarkupTests.PropertiesOfTheSchemaAreSettable`).

### Phase F5 - Werkzeuge (F-M5: alles, was spark heute kann)

* Git (Panel, Zustand im Explorer, Repository-Ansicht, Diff, Zweige, Pull/Push - E9), Notizen und Todo, Package Manager (ember), Geräte (Panel,
  serielle Konsole, Geräte-Host - in C oder fire), Vorlagen und Beispiele, MCP-Server (`Mcp.Server`, dieselben Werkzeuge und dieselbe Verbindungsdatei
  wie [spark-mcp.md](tools/spark-mcp.md)), Assistent (baut und startet `packages/assistant` wie heute), Über-Fenster.
* Größe: 9 000. Tests: Git gegen ein Repository im Temp-Ordner (wie `GitTests`), MCP mit dem Client aus `packages/mcp`, Notizen wie `NotesTests`.

#### Aussehen und Rahmen von spark-fire (Wünsche des Benutzers, 6.12.2026)

Die Wünsche: ein Icon, ein Desktop-Programm, Material Icons, Ränder über dem Inhalt, etwas mehr Innenabstand der Werkzeugleisten, halbtransparente
Leisten über dem Acryl, ein Fortschritts-Popup bei Downloads und Installationen, ein mehrseitiger Assistent für den ersten Start und das Upgrade
(mit den Toolchains und dem Assistenten aus `docs/ai/assistant.md`) und - dazugekommen - ein Startbildschirm. Gesamteindruck (Benutzer, Stand
6d6d1590): die Oberfläche des C#-spark ist das Maß; die neue lässt noch viel zu wünschen übrig - die Punkte dieses Abschnitts sind der Anfang.

**Die Richtung der Gestaltung** (Benutzer, nach seinen Entwürfen für den Assistenten und den Willkommen-Dialog): so soll ganz spark-fire werden -
große, klare Kacheln (Symbol und Beschriftung mittig), ein Kopfband in der Akzentfarbe (bzw. grau beim Willkommen-Dialog) mit großem Titel,
großzügige Abstände, wenige, deutlich getrennte Knöpfe (Überspringen links, Zurück/Weiter rechts). Neue Dialoge und Seiten folgen dem; die
älteren (Optionen, Projekteigenschaften, Neue Datei, Toolchains, die Paketverwaltung) werden nach und nach darauf umgestellt.

#### Stand: Aussehen und Rahmen (6.12.2026)

* **Icon und Desktop-Programm**: forge-c übernahm die Einstellungen eines Projekts für das Programm bisher nicht (eine Lücke der Portierung gegenüber
  `Linker.ApplySettings`): `project/linkplan.c` reicht jetzt `subsystem` (`"gui"`), `name`, `codename`, `description`, `author`, `comments`,
  `icon`, `version` und `fileversion` an den Linker, `build/peres.c` nimmt auch ein `.fireproj`/`.firesln` (Test `tests/ide/project-pe-resources`).
  `tools/spark/app/spark.fireproj` ist ein Desktop-Programm (`"subsystem": "gui"`) mit der Flamme des C#-spark (`Assets/spark.ico`); das Fenster
  bekommt sie über `Window.SetIcon` (`Assets/spark-64.png`). Die Dateitypen stehen an **einer** Stelle: `fileTypes` in spark.fireproj (je Typ `id`,
  `group`, Erweiterungen, MIME-Typ, `progId` und `iconId` des C#-spark, die Symbole als `.png` für Linux und `.ico` für Windows). forge schreibt die Symbole
  unter Windows als Gruppen 103-111 in die erzeugte `fire_project.rc` (`spark.exe,-<iconId>`; `Assets/filetypes/fileicons.rc` bringt nur noch 101 und 102 mit,
  die kein Typ hat), das Projekt-Icon als Gruppe 1 - beim Binden (rc.exe, windres, llvm-rc; auch beim Cross-Build von Linux), `build/peres.c` schreibt nur
  das Projekt-Icon und die Versionsinfo ohne Ressourcen-Compiler nach dem Binden. Unter Linux schreibt forge neben spark `spark.desktop`, die Symbole und
  `spark-mime.xml`. Und forge legt die Liste in jedes Programm des Projekts (Ressource `fire:fileTypes`, auch in der VM): `FileTypes.fire` liest sie mit
  `Setup.FileType.Declared()` und hat keine eigene Liste mehr - unter Windows registriert es daraus (ProgID, DefaultIcon, open-Befehl, OpenWithProgids,
  `openWithOnly`), unter Linux richtet es die Dateien von forge für den Benutzer in `~/.local/share` ein (Assistent, Extras > Optionen).
  Die Dateitypen wählt man einzeln (unter Windows und Linux): ein Häkchen je Typ, in den Gruppen der Deklaration (Code, Projekte, Modelle, Dokumente;
  Markdown nur "Öffnen mit" und anfangs nicht angehakt); registriert wird, was angehakt ist, der Rest, den spark geschrieben hat, kommt heraus; die Wahl
  steht in den Einstellungen (`spark.fileTypes`, die `id`s). Offen: unter Windows von Hand prüfen (Explorer: Symbole und Doppelklick; ein Bau mit msvc).
* **Material Icons**: `Assets/spark-icons.ttf` mit 60 Symbolen der Material Design Icons (Apache 2.0, `Assets/icons/LICENSE-MaterialDesignIcons.txt`),
  denen des C#-spark und denen der Entwürfe, als Glyphen ab U+E000; `Assets/icons/make-icons.py` erzeugt die Schrift aus `@mdi/js` mit fontTools. `UI.Geometry.Glyph(font,
  text)` ist ein Symbol aus einer Schrift (`Geometry.DrawSymbol`, von `UI.Button` und den Werkzeugleisten benutzt): es skaliert, behält seine Löcher
  und nimmt die Farbe des Textes an - ein Satz für hell und dunkel. `SparkApp.Icons` liefert die Glyphen (die Strichzeichnungen bleiben als Ersatz
  ohne Schrift). Für weiße Bild-Symbole gibt es `UI.InvertLightnessConverter` (Helligkeit umkehren, Farbton und Alpha bleiben; `Framebuffer`,
  `SolidBrush`, Farbe; mit `onlyInLight` nur im hellen Aussehen) - an `UI.Image.SourceConverter` oder in einer Bindung
  (`{Binding Icon, Converter=Invert}` mit `<Converter Key="Invert" Type="UI.InvertLightnessConverter"/>`).
* **Ränder**: `Root.Frame` merkt sich den Rahmen eines Elements, während es gezeichnet wird, und `DrawChild` zeichnet ihn nach den Kindern (innerhalb
  des Clips) - Panel, Border, ListBox, TextArea, TreeView, DataGrid, FlowPanel, TabControl, der Code-Editor, der Markdown-Viewer und die Dock-Fenster;
  ein Kind, das den Container füllt, oder ein 2 px breiter Fokusrahmen übermalt den Rand nicht mehr (Test `FrameTests.FramesLieOverTheContent`).
* **Werkzeugleisten**: `ToolStrip.Pad` (4 statt 2 px je Seite; die Statusleiste bleibt bei 2).
* **Acryl**: Menüleiste, Werkzeugleisten und ihr `ToolStripPanel` sind über dem Acryl halbtransparent (`Theme.bar` Alpha 0x80, `Theme.barTray`
  0x40; ohne Hintergrundmaterial deckend) - der Benutzer hat sich nach dem Vergleich für halbtransparent entschieden, ganz transparent braucht keine
  Einstellung.
* **Fortschritt**: `SparkApp.ProgressPopup` unten rechts im Fenster, eine Zeile je Arbeit mit Titel, letzter Zeile von forge und `UI.ProgressBar`
  (bestimmt, sobald forge Prozent meldet - "Downloading... 42% (3 MB)" -, sonst laufend): Toolchain-Downloads, die Standardpakete, die Builds der
  Erweiterungen (`Workbench.ProgressBegin/Line/End`). Es bleibt bei einem Klick daneben offen, *Ausblenden* lässt die Arbeit weiterlaufen, eine
  gelungene Arbeit verschwindet, eine gescheiterte bleibt mit dem Grund bis *Schließen*.
* **Erststart- und Upgrade-Assistent** (nach dem Entwurf des Benutzers): ein Band in der Akzentfarbe mit Titel, Seitenname und "n/6", darunter
  sechs Seiten, von denen eine zu sehen ist - die Sprache (sieben Kacheln), das Aussehen (System/Dunkel/Hell als Kacheln mit Symbol), git, die
  Compiler (`ToolchainPanel`, dasselbe wie *Extras > Toolchains*), der Assistent (aus, bis er eingeschaltet wird; Figur als Kachel und Modell in
  `assistant.json`, die `packages/assistant` liest) und die Zusammenfassung mit den Standardpaketen; unten *Überspringen* links, *Zurück*/*Weiter*/
  *Fertigstellen* rechts (`SparkDialog.Restyle`, `SparkDialog.Tile`, `TileChoice`; die gewählte Kachel in der Akzentfarbe). Das Starten des
  Assistenten selbst kommt mit dem Punkt "Assistent" dieser Phase; spark-fire merkt sich bis dahin nur die Wahl (`spark.assistant`) - seit 14.12.2026 startet er
  (Stand F5: Assistent).
* **Willkommen-Dialog** (nach dem Entwurf des Benutzers; `SparkApp.WelcomeDialog`, beim Start im vollen Modus und nach dem Assistenten, *? >
  Willkommen*): ein graues Band mit "Willkommen" und drei farbigen Kacheln - neues Skript, neues Biscuit (eine `.biscuit`-Schaltung) und neues
  Projekt -, darunter *Ordner, Projekt oder Projektmappe öffnen...* und die letzten fünf Projektmappen und Dateien, unten *Beim Start zeigen*
  (`spark.welcomeDialog`) und *Ohne Code fortfahren*. `UI.Button.ContentAlign` legt Symbol und Text der Zeilen nach links. Offen: *Repository
  klonen* (spark-fire hat noch kein `git clone`). Seit 24.12.2026 neu nach der Skizze des Besitzers (`Welcome.fire`, [DECISIONS](DECISIONS.md)).
* **Polnisch und Russisch**: `spark.pl.json`/`spark.ru.json` und die Texte aller zwölf Erweiterungen, im Sprachmenü, in den Optionen und auf der
  Sprachseite des Assistenten. Die Schriften: mit einer TrueType-Schrift (die des Systems, im Fenster immer) erscheinen die polnischen Zeichen und
  Kyrillisch, fehlt eine Glyphe, springt die Ersatzkette von `fire_gfx_text.h` ein (Segoe UI, Noto Sans, DejaVu Sans, ...); die eingebaute
  Bitmap-Schrift (CP437, nur ohne Schrift: Tests ohne Fenster, Boards) hat weder ą/ę/ł/ś/ź/ż/ć/ń noch Kyrillisch und zeigt `?` - offen.
* **Startbildschirm**: `SparkApp.Splash` wie das `SplashWindow` des C#-spark (`Assets/splash.png`, ohne Rahmen, über den anderen Fenstern, ohne
  Eintrag in der Taskleiste, mit Statuszeile und laufendem Balken): `main.fire` öffnet ihn vor der Werkbank, den Erweiterungen und `forge serve`
  und schließt ihn, wenn das Hauptfenster steht (Test `FrameTests.SplashMadeAndClosed`).
* **Eigene Titelleiste**: spark zeichnet seine Titelleiste selbst - ein Modell für alle Systeme. Das Fenster behält den Rahmen des Desktops
  (`Window.CustomTitleBar`, im Markup `TitleBar KeepDesktopFrame="true"`): unter Windows bleibt `WS_OVERLAPPEDWINDOW`, `WM_NCCALCSIZE` gibt die
  Beschriftung dem Inhalt, `WM_NCHITTEST` meldet nach den Bereichen, die die Leiste dem Fenster gibt (`Window.SetTitleBarAreas`, nativ
  `__GRPHWinSetCaption`), `HTCAPTION` (Verschieben, Einrasten, Doppelklick, Fenstermenü), `HTMINBUTTON`/`HTMAXBUTTON` (die Snap-Layouts von
  Windows 11)/`HTCLOSE` und `HTTOP` am oberen Rand; Schatten, Größe ändern und Maximieren in den Arbeitsbereich bleiben die von Windows. X11,
  Wayland und macOS: ohne Dekoration, Verschieben/Größe über `BeginMove`/`BeginResize`, maximiert der Arbeitsbereich (`FIRE_STYLE_MAXFULL` nur noch
  rahmenlos). Gewählt, weil ein selbst gezeichneter Inhalt mit dem Rahmen des Systems überall dasselbe Bild gibt und Windows trotzdem nichts von
  seinem Verhalten verliert. `TitleBar.BarHeight` (auch maximiert), `Background` (ein Pinsel, mit Acryl auch durchscheinend; leer: die Fläche der
  Menüleiste), beliebiger Inhalt (Menü, Suchfeld - was die Maus nimmt, bleibt des Programms) außer den Knöpfen; `CanMinimize`/`CanMaximize`/
  `CanClose` je Knopf mit den Regeln des Systems (`ButtonRule`; Windows: einer von Min/Max aus grau, beide aus ausgeblendet, Schließen grau; macOS:
  grau; Linux: ausgeblendet; Doku [ui/windows.md](ui/windows.md)). spark: die Leiste mit Flamme und Titel (`captionBar`, 34 px) über der Menüleiste,
  in ihrer Farbe - eine Fläche. Nur X11 und ohne Fenster geprüft; Win32 mit MinGW übersetzt, unter Windows 11 vom Benutzer getestet (die drei
  Fehler unten behoben, erneuter Test offen), Cocoa nicht übersetzt - offen.
* **Titelleisten der Dialoge**: `SparkDialog` (Optionen, die Dialoge der Erweiterungen, Eingaben, ...) hat dieselbe `UI.TitleBar` mit Titel
  und Schließen (Minimieren/Maximieren aus), in der Farbe der Fensterleiste, verschiebt den Dialog im Fenster; Schließen bricht ab. Das Paket
  `dialogs` kann seinen Fenstern mit `Dialogs.DialogWindow.OwnTitleBar` dieselbe Leiste geben (Voreinstellung aus).
* **Nur das Hauptfenster hat die eigene Titelleiste** (Entscheidung des Benutzers nach dem Test unter Windows 11): die Dialogfenster haben den Rahmen
  und die Titelleiste des Systems, ohne eigene Farbe - spark lässt `Dialogs.DialogWindow.OwnTitleBar` aus (Öffnen, Speichern, Meldungen), und
  **Willkommen** und der **Assistent des ersten Starts** sind echte modale Fenster (`SparkDialog.OwnWindow`, `SparkApp.DialogHost`: eigener
  Framebuffer, `Window`, `UI.Root` im Aussehen von spark mit Acryl, der Dialog füllt es ohne seine Leiste; zur Mitte des Hauptfensters;
  `Window.Show(true)` am Ende eines Zyklus, sobald der Manager des Hauptfensters läuft - `Begin` zeigt den Dialog vor `Run`; Tests und Skripte
  laufen diese Schleife nicht und drücken den Dialog wie bisher mit `Press(result)`; ein geschlossenes Fenster geht im nächsten Zyklus). Die
  übrigen `SparkDialog`s bleiben schwebend im Fenster (eine Umstellung wäre einfach - `OwnWindow = true` -, ändert aber den Ablauf der vielen
  Dialoge, die im Fenster gedrückt und getestet werden). Behoben nach dem Test unter Windows 11:
  * *Schließen leuchtete blau statt rot*: das Literal `0xFFC42B1C` war für den Renderer (r + g·256 + b·65536) blau (R 0x1C, B 0xC4) - auf jeder
    Plattform, kein Fehler der Wege von Windows (GDI, DirectComposition, Vormultiplizieren sind richtig); jetzt `UI.Color.Rgb(0xC4, 0x2B, 0x1C)`.
    Dieselbe Vertauschung in `SparkDialog.Restyle` (die Farbe des Bandes für die Leiste: der Assistent bekam eine blaue statt der magentafarbenen
    Leiste) - `UI.Theme.RgbOf`.
  * *Die Knöpfe von Windows schienen durch*: mit Acryl/Mica ist der Rahmen in die ganze Fläche erweitert, DWM zeichnet dort seine Knöpfe unter
    der durchscheinenden Leiste. Ein Fenster mit eigener Leiste und Hintergrund hat kein `WS_SYSMENU` mehr (DWM zeichnet die Knöpfe nur damit;
    so macht es Firefox über Mica), das Fenstermenü kommt vom Programm (Alt+Leertaste, Rechtsklick auf die Leiste, Taskleiste:
    `GetSystemMenu` + `TrackPopupMenu`, der Befehl als `WM_SYSCOMMAND`); `CanClose = false` verweigert `SC_CLOSE` selbst.
  * *Hover nur mit Fokus*: Knöpfe mit eigenem `Background` (die flachen Knöpfe der Leiste im kleinen Modus, die Kacheln von Willkommen und
    Assistent) zeigten keinen Hover - nur der fokussierte den Rahmen des Fokus; jetzt heller (dunkle Fläche) bzw. dunkler (helle), gedrückt
    mehr (`Button.Tinted`). Dazu: die Bereiche der Leiste für `WM_NCHITTEST` waren logische Pixel statt Pixel des Framebuffers (bei 125/150 %
    lagen die Knöpfe für Windows woanders, rechts war alles "Client", ein Druck dort lief über `BeginMove` und ließ das Element gedrückt -
    danach kam kein Hover mehr bis zum nächsten Klick); `Root.ReleasePress` nach `BeginMove`; `Root` nimmt `MouseLeave` (der Hover geht);
    Win32 verfolgt Client und Leiste als eine Fläche (`TrackMouseEvent` mit/ohne `TME_NONCLIENT`, ein `MouseEnter`/`MouseLeave`) und fängt
    die Maus beim Druck auf einen eigenen Knopf (`SetCapture`: das Loslassen kommt immer an).
* Texte in de/en/fr/es/pl/ru; Tests in `packages/ui` (Rahmen, Konverter, `TitleBarTests`), `ui.docking` (Bild der Werkbank), spark (`SparkTitleBarTests`, `FrameTests`: Acryl, Splash,
  Fortschritt, Sprachen; `ServicesTests`: der Assistent, der Willkommen-Dialog; `ExtTests`: die Schlüssel aller sechs Sprachen; die Referenzbilder
  mit den neuen Symbolen).

* **Tooltips der Menüeinträge** (Wunsch des Benutzers): `UI.MenuItem.ToolTip` (`""` = keiner; im Markup `ToolTip="{I18n spark:menu...tip}"` an `<MenuItem>` und
  `<Menu>`): ein Eintrag eines offenen Menüs (Menüleiste, Untermenü, Kontextmenü) zeigt nach `Root.toolTipDelay` den Hinweis unter (bei zu wenig Platz über)
  der Zeile - mit dem Zeiger wie mit der Tastaturauswahl; das Menü bleibt offen und behält seine Auswahl (der Hinweis ist für den Zeiger durchsichtig),
  er geht beim Wechsel der Zeile, mit Klick und Taste und mit dem Menü (`Root.ToolTipMove/ToolTipByKeys`, `MenuPopup.TipRowAt/TipOfRow`). spark: Hinweise
  `menu.<...>.tip` in allen sechs Sprachen für die Einträge, deren Wirkung die Beschriftung nicht sagt (Bibliothek installieren, Paketdatei installieren,
  Standardpakete und geänderte Pakete der Solution installieren, Virtuell bauen, Bereinigen, Veröffentlichen, Packen, Profil, Refactoring, die Modi ...;
  nicht die, die noch `NotYet` sind) und `explorer.menu.<id>.tip` für das Kontextmenü des Solution Explorers (`ExplorerMenu.Convert`). Tests: `packages/ui`
  `MenuTooltipTests` (VM und nativ, Bild `menu_tooltip`), spark `MenuTipTests`, `ExtTests`, Konformanzfall 4853.

#### Stand F5: Notizen, Todo, Beispiele (13.12.2026)

Gebaut ist der Teil von F5, der Notizen, Todo-Liste und Beispiele betrifft; Format und Verhalten stehen in [notes.md](tools/notes.md) und [templates.md](tools/templates.md).

* **Dienste ohne Fenster** (`tools/spark/services`, getestet ohne Fenster): `44_notes.fire` (Ordner `notes/`, `TodoList` mit den vier Marken, Schreiben nur der geänderten Zeile nach
  Zeile und Text - eine veraltete Zeile wird abgelehnt -, Zeilenenden bleiben je Zeile erhalten), `46_overview.fire` (Parser der Leinwand: Container, Skizzen, Linien, Probleme),
  `47_overview_source.fire` (zeilenweise Änderungen: verschieben, Größe, einfügen, löschen), `48_samples.fire` (Katalog, Kopieren). 21 neue Tests (`NotesTests` 8, `OverviewTests` 9, `SamplesTests` 4),
  die ganze Suite der Dienste 150 von 150. `forge package-dist` liefert die Beispiele als `Samples/` neben forge aus (`native/forge/tools/dist.c`, `package-dist.sh`).
* **Todo-Fenster** (`Todo.fire`, Panel `panelTodo` in der Gruppe der Eigenschaften, anfangs versteckt): Projekt oder Solution, die vier Zustände, Klick auf das Kästchen schaltet weiter,
  *Blockiert* nur im Menü, neue und geänderte Aufgaben über die Eingabezeile unten (kein Bearbeiten an Ort und Stelle), Änderungen von außen werden nach höchstens 8 Zyklen gelesen,
  ein offenes `todo.md` mit ungespeicherten Änderungen macht das Fenster schreibgeschützt (mit Hinweis). 8 Tests und ein Referenzbild (`f5-todo`).
* **Zeile im Explorer**: jedes Projekt hat die Zeile *notes* (blass, solange der Ordner fehlt; Doppelklick erzeugt Ordner und `overview.xmd`); Menü *Übersicht öffnen*, *Todo-Liste*. Symbole sind gezeichnet
  (die Schrift hat keine). *Projekt > Übersicht* und *Projekt > Todo-Liste* sind aus dem `NotYet` heraus, ebenso *Ansicht > Todo* und *Hilfe > Beispiele*.
* **Beispiele-Dialog** (*Hilfe > Beispiele...*, Link im Willkommen-Dialog): Kacheln nach Kategorien, Beschreibung, Zielordner, *Kopieren* und *Öffnen* (öffnet Projekt und die Dateien aus `open`). 5 Tests, Referenzbild `f5-samples`.
* **Canvas im Markdown-Editor** (Vorgabe des Nutzers: kein eigener Editor wie zuerst gebaut, sondern wie im C#-spark `MarkdownEditorControl`; `tools/spark/ext/markdown/canvas.fire`, kleine Haken in `markdown.fire`):
  jedes Markdown-Dokument (`.md`, `.xmd`) hat die Ansichten Text, Text und Vorschau, Vorschau, Fläche; ein Canvas öffnet in der Fläche, dort steht die Fläche, wo bei reinem Markdown die Vorschau steht
  (neben dem Text bzw. allein, schreibgeschützt); `.xmd` ist wieder Dateityp des Markdown-Editors. Das erste Werkzeug in einem `.md` fragt (Text wie im C#-spark), *Ja* benennt `name.md` in `name.xmd` um
  (neu in `spark.api` 1.4: `IEditorHost.RenameDocument`; offenes Dokument, Projektdateien und Debugger folgen, Text und Undo bleiben), *Nein* lässt es Markdown; ein nie gespeichertes Dokument wird im Speicher zum Canvas
  und nicht umbenannt; eine `.md` mit `[container]`/`[sketch]`/`[line]` öffnet gleich als Canvas. Die Fläche zeigt Text, Container (geschachtelt, mit Namen),
  Skizzen (Rechteck, Ellipse, Pfad mit Pfeilen, Text) und Linien; Auswählen, Verschieben und Größe auf dem Raster 10 (Alt: frei) schreiben nur die eigene Zeile und sind je ein Schritt zum Rückgängigmachen;
  die Werkzeuge Container, Rechteck, Ellipse, Pfeil, Stift und Verbinden (Container ohne Namen bekommen `box`, `box2`, ...), Löschen, Strg+Rad zoomt 25-400 %, *Einpassen*. 10 Tests (`F5OverviewTests`, Ansichten, Umwandlungsfrage), Referenzbild `f5-overview`.
* **Liste der Gleichheit**: [tools/spark-parity.md](tools/spark-parity.md) (Menüs aus `MainWindow.fxml`, Fenster, Dialoge, Editoren; C# / spark-fire / Test).
* **Geprüft**: gezielt - `forge test` von spark für `F5TodoTests` 8, `F5NotesTests` 4, `F5SamplesTests` 5, `F5OverviewTests` 10, `ExtTests` 7, `FrameTests` 13, `ExplorerMenuTests` 12, `F1Tests` 9, `F1bTests` 7,
  `ServicesTests` 15, `PrepareTests` 5, `ToolbarTests` 9, `F3Tests` 7, `F4Tests` 8, `F4CircuitTests` 6, die Dienste 150 von 150. Nicht geprüft: Windows und macOS, die Oberfläche von Hand, der Cross-Build von forge nach MinGW.
* **Offen** (Entscheidungen und Lücken):
  * (Später geschlossen, siehe "Stand F5: Lücken Canvas und Todo".) Übersicht: die Formatknöpfe (Dienst `46_format.fire` des anderen Auftrags) für das Textfeld der Elemente, Text an Ort und Stelle auf der Fläche bearbeiten (ein Doppelklick zeigt den Text an der Zeile), das Werkzeug *Text*, *Einbetten...*, *Farbe* und *Füllung*, Linien zwischen Containern
    auswählen und färben, der Inhalt von Containern mit `src=` (Todo-Liste mit Abhaken, andere Übersicht, Seite, Bild: gezeigt wird nur der Dateiname), Markdown in den Containern gerendert (heute Text mit
    größeren Überschriften und Punkten), eine Notiz-Zeile für die Solution im Explorer; ein nie gespeichertes `.md` wird beim ersten Werkzeug nicht umbenannt (erst beim Speichern wählt man den Namen).
  * (Später geschlossen.) Die Todo-Liste in der Markdown-Vorschau von spark-fire (Kästchen für `[/]` und `[#]`) fehlt.
  * Die Beispiele bleiben in `src/fire.Project/Samples` (kein Umzug); `libforge.c` (`packages/forge/native`) muss beim Zusammenführen zusammen mit den forge-Änderungen anderer neu erzeugt werden
    (`FIRE_NATIVE_ROOT=<repo>/native forge amalgamate packages/forge/native/libforge.c`, dann `--check`).
  * Festgelegt ohne Rückfrage: das Todo-Fenster sitzt in der Gruppe der Eigenschaften (rechts, anfangs versteckt); *Todo-Liste* aus der Notizen-Zeile hält das Projekt fest, bis ein anderes Dokument aktiv wird (später geändert, s. o.);
    der Beispiele-Dialog ist ein Fenster für sich wie der Willkommen-Dialog und kopiert erst in *Kopieren/Öffnen*.

#### Stand F5: Lücken Canvas und Todo (13.12.2026)

Geschlossen sind die Lücken, die der Abschnitt "Stand F5: Notizen, Todo, Beispiele" bei Canvas und Todo offen ließ; Format und Verhalten stehen in [notes.md](tools/notes.md), die Gegenüberstellung in
[spark-parity.md](tools/spark-parity.md). Vorlage war nur das Verhalten des C#-spark (`OverviewView`, `TodoPanelControl`).

* **Werkzeuge ausblendbar** (`spark.api` 1.5): `ToolItem.Visible`, `Toolbar.SetVisible`; die Werkzeuge des Canvas und die Formatleiste erscheinen nur, wo sie wirken (Fläche und Text und Vorschau eines Canvas).
* **Text an Ort und Stelle** (`canvas.fire`, `CanvasSurface.Field`): Doppelklick auf Container, Text der Übersicht, Skizzentext oder Linienbeschriftung öffnet ein Feld an der Stelle (Markdown-Feld mit den
  Formatknöpfen und -kürzeln des Markdown-Editors, einzeilig für Skizzentext und Beschriftung); Enter/Esc/Klick daneben schreiben bzw. verwerfen; ein Schritt zum Rückgängigmachen; `Save` schreibt ein offenes Feld.
* **Werkzeuge und Linien**: *Text* (Klick, tippen, Enter), *Einbetten...* (Dateidialog über neues `IEditorHost.ChooseFile`), *Farbe* und *Füllung* (acht Farben und *Standard*), Linien zwischen Containern
  auswählen, beschriften, färben, löschen; ein nie gespeichertes `.md`, das zum Canvas wird, schlägt beim Speichern `.xmd` vor (neues `IEditorHost.SuggestSave`, Hinweis im Dialog).
* **Inhalt**: Text von Übersicht und Containern wird als Markdown gezeichnet (`Markdown.MarkdownView` je Text, `MarkdownView.Bordered`); Container mit `src=` zeigen Seite, Bild oder Link (fehlende Datei: *fehlt*).
* **Todo-Fenster**: Text einer Aufgabe an Ort und Stelle (Doppelklick, F2; Enter schreibt nur diese Zeile, Esc verwirft, eine veränderte Datei wird nicht überschrieben), Kontextmenü, Entf; die Kästchen der vier Marken in der
  Markdown-Vorschau (`MarkdownView.TaskMarks`); die Auswahl oben im Fenster: *Aktives Projekt* (folgt dem aktiven Dokument), *Projektmappe*, die Projekte mit Namen.
* **Explorer**: die Notizen-Zeile der Projektmappe (letzte Zeile unter den Projekten, blass solange der Ordner fehlt, Doppelklick erzeugt `notes/overview.xmd`, Menü *Übersicht öffnen*/*Todo-Liste*); Symbole für
  Notizen-Ordner, `todo.md` und `.xmd` in der Symbolschrift (`make-icons.py`, neu erzeugt mit `@mdi/js` 7.4.47 und fontTools; die übrigen 137 Zeichen unverändert).
* **Geprüft**: `forge test` spark gesamt 200 Tests, davon 194 grün; rot waren die bekannten `F4MeshTests`, `SplitAppTests.OpenProjectBusy`, `ExplorerMenuTests.MultiSelection`, `FrameTests.SingleDocumentMode` und zwei Tests,
  die die Zeilen unter der Solution zählten (`F1Tests.ExplorerMenuAndDrag`, `ServicesTests.SolutionAndErrorList`; angepasst, danach grün); danach gezielt `F5OverviewTests` 14, `F5TodoTests` 13, `F5NotesTests` 5, `ExtTests`,
  `MarkdownFormatTests`, `ToolbarTests`, `ExplorerMenuTests` (24 mit F5NotesTests, ExtTests), Dienste 171 von 171, `spark.api` 8 von 8, `packages/markdown` 30 von 30. Referenzbilder `f5-overview`, `f5-overview-edit` (neu), `f5-todo` angesehen und
  bewusst neu erzeugt. Nicht geprüft: Windows und macOS, die Oberfläche von Hand.
* **Offen**: der Editor eines Containers öffnet nach dem Zeichnen mit dem Werkzeug *Container* nicht sofort (Doppelklick); die Ansicht der inneren Elemente bei halber Deckkraft während des Bearbeitens fehlt (das Feld deckt sie ab);
  Abhaken einer Todo-Liste in einem Container (gebaut am 22.12.2026, siehe *Stand F5: Restpunkte des Besitzers*) und eine eigene Fläche für `src="….xmd"` fehlen (gezeigt wird die Seite); Dateien mit `src=` werden beim Layout gelesen (Änderung der Datei zeigt sich erst bei neuem Layout);
  der Umschalter Strg+Umschalt+V des C#-spark; die Höhe eines Containers wird mit Schrift 13 gemessen (Umbrüche weichen beim Zoom leicht ab).
  * Festgelegt ohne Rückfrage: `ChooseFile`/`SuggestSave` stehen in Revision 5 (1.5) von `spark.api` (noch nicht veröffentlicht), nicht in 1.6; *Todo-Liste* aus der Notizen-Zeile wählt das Projekt (bleibt gewählt, bis
    *Aktives Projekt* gewählt wird) - die frühere Regel "hält fest, bis ein anderes Dokument aktiv wird" gilt nicht mehr; Esc schließt Markdown-Felder mit Schreiben, einzeilige Felder verwerfen.

#### Stand F5: Menüpunkte und Fehlerliste (13.12.2026)

Fortsetzung der Liste [spark-parity.md](tools/spark-parity.md): die Punkte, die noch `NotYet` waren, einzeln mit Test.

* **Fehlerliste mit Symbolspalte** (Entscheidung des Nutzers "Wäre schön"): vor der Datei steht ein Symbol für Fehler, Warnung oder Meldung (die Zeichen `Error`, `Warning`, `Info` der Symbolschrift - sie waren schon da, die alten
  Zeichen blieben unverändert -, rot, gelb, blau; in einer gewählten Zeile in der Farbe des Textes). Die Spalte sortiert wie die anderen (Klick auf die Kopfzeile, nach Schwere); die Filter mit Zahlen und die Spalte *Spalte* bleiben.
  Dafür bekam `UI.DataGridColumn` `Icon` (`lambda<any>` -> `UI.Geometry`) und `IconBrush` (`lambda<any>` -> `Brush`), nur im Code ([ui/workbench.md](ui/workbench.md#datagrid)); `ErrorRow.Severity` (1, 2, 3).
  Die Kopfzeile der Spalte ist leer (keine neuen Texte). Tests: `DataGridTests.IconColumn` (ui), `F1Tests.SeveritySymbols` mit Referenzbild `f5-errors`, `F4Tests` (Spaltenfolge); die Goldenen von `ide/declindex` und
  `ide/markup-schema-consistency` (zwei neue Zeilen je Liste) sind nachgezogen.

* **Projekt > Hinzufügen**: *Fire-Klasse*, *FXML-Fenster* (neu auch im Kontextmenü, `Code/FXML Window`), *FXML-Ansicht*, *Markdown-Dokument...*, *Andere Datei...*/*Skript...*,
  *Vorhandene Datei...* (kopiert in den Ordner; hat das Projekt eine `files`-Liste, kommt die Kopie hinein), *Referenz...*, *Vorhandenes Projekt zur Solution...* und *Als Startprojekt festlegen* laufen über dieselben
  Wege wie das Kontextmenü des Explorers (`ExplorerMenu.AddFromTemplate`, `ImportExisting`, `AddExistingProject`, `Explorer.SetStartup`). Das Projekt des Befehls wählt `Explorer.CommandProject` wie das C#-spark
  (`CommandProject`): Projekt des gewählten Knotens, sonst des aktiven Dokuments, sonst das Startprojekt; der Ordner ist der des gewählten Knotens (im selben Projekt), sonst der Projektordner. Ohne Projekt sagt die
  Statuszeile, dass Hinzufügen eines braucht. Tooltips `menu.project.*.tip` in den sechs Sprachen. Test `ExplorerMenuTests.ProjectMenuAdd`; `Install Library` und `Install Package File` waren schon gebaut
  (`InstallTests`), die Liste führte sie noch als NotYet.
* **Neues Rasterbild** (*Datei > Neu > Rasterbild*, *Projekt > Hinzufügen > Rasterbild...*; `NewImage.fire`, `Workbench.NewImage`): Dialog mit Name, Größe (1 bis 4096 Pixel je Seite; das C#-spark ging bis 8192) und Hintergrund
  (durchsichtig, weiß, schwarz), immer PNG (der Pixeleditor schreibt nur PNG; das BMP des C#-Dialogs fehlt). Im Projekt wird die Datei in den Ordner des gewählten Knotens geschrieben (nie über eine vorhandene) und
  im Pixeleditor geöffnet (ein PNG öffnet sonst im Bildbetrachter, `forcedChoice`); über das Menü *Datei > Neu* entsteht ein Bild ohne Datei ("Untitled 1.png", geändert, Speichern fragt nach der Datei). Dazu
  *Datei > Neu > Schaltung* und *Datenmodell* (`NewDocument(".biscuit")`, `(".fdata")`). Tests `NewImageTests` (2).
* **Datei > Vorlagen** (`Templates.fire`, Dienst `UserTemplates` in `45_templates.fire`): *Vorlage öffnen...* zeigt alle Vorlagen (Projektvorlagen zuerst, mit Beschreibung) und öffnet die Dateien der gewählten als
  Text - nicht als Teil eines Projekts, `$name$` ist also kein Fehler (`Workbench.LanguageFor`: eine `.fire`-Datei mit `$` im Namen oder neben einer `template.json` bekommt keine Programmsprache). Eine
  Vorlage der Installation oder eines Pakets fragt zuerst (*Kopieren und öffnen*, *Hier öffnen*, Abbrechen), wie das C#-spark. *Vorlage nach Meine Vorlagen kopieren...* kopiert den Ordner nach
  `~/spark/templates/Code|Project/<Titel>` (ungültige Zeichen werden `-`), setzt den Titel auf "<Titel> (copy)", behält die Beschreibung, verweigert eine vorhandene Kopie und öffnet die Kopie; *Meine Vorlagen
  öffnen* legt `Code` und `Project` an und zeigt den Ordner im Dateimanager. Tests `TemplatesTests` (3), `UserTemplatesTests` (6, Dienst), `MenuTipTests`.
* **Test > Bereich** (`Runner.TestScope`, `RunFileTests`, `RunFailedTests`): *Bereich: Solution / Projekt / Aktuelle Datei* (Haken im Menü; Solution ist der Standard und das bisherige Verhalten), *Tests dieser Datei
  ausführen* (setzt den Bereich Datei und läuft) und *Fehlgeschlagene Tests ausführen* (`Class.Method` der gescheiterten Ergebnisse als `--filter`, die übrigen Ergebnisse bleiben). Projekt: das Projekt des
  aktiven Dokuments, sonst des gewählten Knotens, sonst das Startprojekt; Datei: in einem Projekt die Klassen der Datei als `--filter` (`TestScan.ClassesOf`, liest die Zeilen: `class X`, `[Test]`; ohne forge
  serve, ohne vorherigen Lauf), ohne Projekt die Datei selbst. Der Test Explorer des C#-spark entdeckt die Tests vor dem Lauf (Baum mit nicht gelaufenen Tests); der Baum in fire zeigte zuerst nur Ergebnisse - das ist
  geschlossen, siehe "Stand F5: Test Explorer". Tests `TestScopeTests` (3), `TestScanTests` (2, Dienst), `MenuTipTests`.
* **Hilfe > Über spark** (`About.fire`, Dienst `AboutInfo` in `70_about.fire`): Bild, Version (`alpha-2611`, die des Installers `setup-fire.iss` - `AboutTests.Version` vergleicht beide), Copyright, System, die Werke,
  mit denen spark in fire gebaut ist (libschrift, pcface, Material Design Icons, Raven, Falstad - nicht die Pakete des C#-spark wie Avalonia), vier Lizenztexte (`Assets/licenses`, Kopien der Dateien aus dem
  Repository; ein `Resource` wird nur eingebettet, wenn sein Name im Code ausgeschrieben steht) und *Info kopieren*. Die Adressen sind Text (kein Link: es gibt keinen "URL öffnen"-Dienst). Test `AboutTests` (2).
* **Werkzeuge > Paketverwaltung** (`PackageManager.fire`, Dienst `EmberClient` in `69_ember.fire`): wie im C#-spark über das Programm `ember` (`find --json`, `list --json`, `install`, `remove`), aber ohne Warten: ein
  `Job`, den das Fenster pumpt (`Services.Ember`), Antworten in Lambdas. Suchtext, Tabelle (Paket, Version, Installiert, Autor, Beschreibung; die Installierten ohne Quelle auch), *Installieren/Aktualisieren*,
  *Entfernen* (zweimal drücken statt Rückfrage-Fenster: `ShowDialog` hält nur einen Dialog), *Aus Datei...*, `github:owner/repo[@ref]` als eine Zeile; Fehler von ember unter der Tabelle. Dienst-Tests
  `EmberTests` (4, Parser und Zeilen ohne Programm, Client gegen ein Fake-ember `testing/fake/fake_ember.fire.txt`), `PackageManagerTests` (2, dasselbe Fake). Nicht übernommen: die Rückfrage "gleiche Version ist
  schon installiert - ersetzen?" beim Installieren einer Datei (ember entscheidet).
* **Git > Repository klonen** (`Clone.fire`, Dienst `GitClone` in `71_gitclone.fire`): Dialog mit Adresse und Ordner (Vorgabe: die letzte Wahl, Einstellung `spark.cloneFolder`, sonst das Home-Verzeichnis); das
  Repository kommt in einen eigenen Ordner darin (Name aus der Adresse, `NameOf`), ein nicht leeres Ziel verweigert der Dialog. Geklont wird mit dem Programm `git` des Systems (`git clone --progress`,
  `GIT_TERMINAL_PROMPT=0`, ohne Warten: ein `Job`, den das Fenster pumpt, `Services.Clone`); danach öffnet der Explorer die erste `.firesln`, sonst die erste `.fireproj` im Klon, sonst den Ordner. Fehler und
  Fortschritt stehen in Statuszeile und Output. Es gibt kein libgit2 in fire und keinen Dialog für Zugangsdaten (nur, was git selbst findet: Credential-Helper, SSH-Agent). Entscheidung für den Nutzer (E9):
  Prozess `git` oder libgit2 als C-Native - Empfehlung Prozess `git` für Klonen und das Git-Panel; der Commit ist abgetrennt und lässt sich verwerfen. Tests `CloneTests` (app), `GitCloneTests` (3, Dienst; echter
  Klon eines lokalen Repositorys, ohne `git` übersprungen).

#### Stand: Formatbuttons Markdown-Editor (13.12.2026)

* **Formatbuttons im Markdown-Editor** (`tools/spark/ext/markdown`): Überschrift (Auswahl Absatz, 1-6), fett, kursiv, durchgestrichen, Code, Aufzählung,
  Nummerierung, Aufgabenliste, Zitat, Einrücken/Ausrücken, Link, Codeblock, Linie - mit Symbol (13 neue Zeichen in `spark-icons.ttf`, erzeugt mit
  `Assets/icons/make-icons.py`, `Icons.Order` ergänzt) und Tooltip mit Taste in allen sechs Sprachen; aktiv in Text und Text+Vorschau, aus in der
  Vorschau und bei schreibgeschütztem Text; der gedrückte Zustand folgt dem Cursor. Tasten: Strg+B/I/K/E/`, Strg+Umschalt+X/7/8/L/Q/K, Strg+0..6,
  Strg+[ und ]; Tab/Umschalt+Tab nur in Listenzeilen, Enter setzt eine Liste fort und beendet sie auf einem leeren Marker; dieselben Befehle im
  Kontextmenü *Format*. Jede Operation ist **ein** Undo-Schritt.
* **Aufbau**: die Textoperationen sind der Dienst `TextFormat` (`tools/spark/services/46_format.fire`, kennt kein Steuerelement, Ergebnis: eine Ersetzung
  plus neue Auswahl); `format.fire` im Markdown-Editor hat `IFormatTarget` (Text, Auswahl, Anwenden, Fokus; `CodeTarget` für den Quelltext) und
  `FormatBar` (die Befehle auf dem **aktiven Textziel**, `SetTarget`/`SetActive`). Tests: `FormatTests` (19, services), `MarkdownFormatTests` (5: Knöpfe,
  Tasten, Undo, Tab/Enter, Modi, Kontextmenü, Deutsch); `ExtTests`: das Markdown-Werkzeug hat nun zwei Auswahlen.
* **Folgeschritt (nicht Teil dieser Arbeit)**: die Übersichtsfläche (`.xmd`) bekommt als weitere Ansicht desselben Editors dieselben Funktionen, sobald ihre
  Erweiterung gemerged ist - mit einem `IFormatTarget` für das Textfeld eines Elements; `46_format.fire` bleibt dafür unverändert.

### Phase F6 - Ablösung (F-M6: kein .NET mehr)

* Installer (`setup-fire.iss` packt das native spark aus `spark-fire/`, `setup-sharp.iss` das C#-spark), Prüfung unter Windows und macOS, die Dokumentation (`docs/tools/spark.md`, die Bilder).
* Entfernen: `src/fire.Editor`, `fire.Tooling`, `fire.Project`, `fire.UI.Markup`, `fire.Git`, `fire.Imaging`, `fire.Device.Manager`, `fire.Testing`
  (seine Prüfungen sind dann fire-Tests und `tests/spark`), `fire.Benchmarks` (misst `fire`; wird ein Skript), `fire.sln` und die `.targets`.

**Stand F6 (22.12.2026): erledigt - kein .NET mehr.** Entscheidung des Besitzers ([DECISIONS.md](DECISIONS.md), *Nachtrag 22.12.2026 (spark)*: "Das C#-spark
können wir in dem zug dann entfernen."; `build.bat` benutzt er schon länger).

* **Entfernt**: `src/` ganz (`fire.Editor`, `fire.Tooling`, `fire.Project`, `fire.UI.Markup`, `fire.Git`, `fire.Imaging`, `fire.Device.Manager`,
  `fire.Testing`, `fire.Benchmarks`, `forge-c`, `ember`, `FireNative.props`, `ForgeDist.targets`, `SparkFire.targets`), `fire.sln`, `Directory.Build.props`,
  `publish.cmd`, `setup-sharp.iss`, `tests/tools/merge-master.sh` (mischte `Program.cs` von `fire.Testing`). Nichts davon benutzten `build.bat`, das
  `Makefile`, `native/forge/package-dist.sh` oder `setup-fire.iss`; die Dateien unter `src/`, die keine C#-Quellen waren (die zehn Beispielschaltungen,
  die Lizenz der Symbole, *First Steps*), gibt es in `tools/spark` bzw. `docs/tools/first-steps.md` schon - verschoben wurde nichts.
* **Bau**: `build.bat` (Windows), `make` (Linux, macOS), `native/forge/package-dist.sh` (nur forge und die VM); Installer `setup-fire.iss`
  ([BUILDING.md](BUILDING.md)).
* **Prüfungen**: die fire-Tests (`tools/spark/services/testing`, `tools/spark/app/testing`, `tools/spark/api/testing`, `packages/*/testing`) und die
  Suiten `ide` und `spark` von `forge conformance` ([testing.md](tools/testing.md#the-tests-of-spark)). Nicht jede Prüfung von `fire.Testing` hat ein
  Gegenstück in fire; die Klassen ohne eines standen im Bericht zum Entfernen und sind nicht nachgezogen (der Besitzer entscheidet).
  `fire.Benchmarks` ist kein Skript geworden: seine neun Programme sind `tests/bench/*.fire`, gemessen von `tests/bench/compare/run.sh` (VM und nativ)
  und `tests/native-baseline.py` (nativ).
* **Nicht geprüft**: `build.bat` und `setup-fire.iss` unter Windows (hier nur auf Pfade durchsucht), macOS.
* Kommentare, die auf C#-Dateien als Vorlage zeigen, nennen sie jetzt "the former `src/...`"; `images/old-icons` (die Symbole des C#-spark) ist geblieben.

Zusammen rund **45 000 Zeilen fire** (geschätzt; ein Drittel weniger als der C#-Bestand, weil forge den Plan, die Generatoren und das Markup-Modell
liefert und Avalonia-Gerüst entfällt) plus die Arbeit in forge-c.

**Stand Spur 2 (29.11.2026, Controls in `ui`/`ui.docking`):** umgesetzt, mit Tests ohne Fenster (`Dispatch`) und Referenzbildern
(`packages/ui/testing`, `packages/ui.docking/testing`, `references/*.png`; VM und `--engine native` grün; Doku [ui/workbench.md](ui/workbench.md),
[ui/docking.md](ui/docking.md#documents)):

* `UI.TabControl` (Schließen-Knopf, Mittelklick, Punkt für ungespeichert, Umordnen per Ziehen, Überlaufmenü, Ctrl+Tab/Ctrl+Shift+Tab, Ctrl+PageUp/Down,
  Ctrl+W/Ctrl+F4, Hooks `OnSelect`/`OnClosing`/`OnClosed`/`OnReorder`) und darauf `UI.Docking.DocumentArea` als Mittelbereich (`DockManager.Documents()`,
  `Document` mit `Path`, `Find`, `DirtyDocuments`, `CloseAll`). Neu in `ui` dafür: `Element.PreviewKey` (Kurztasten der Elemente um den Fokus).
* `UI.SplitPanel` (waagrecht/senkrecht, Ziehen, Mindestgrößen, `KeepRatio`, Doppelklick zurück auf `Ratio`).
* `UI.PropertyGrid` (Kategorien zum Zuklappen, Editoren Text/Zahl/ganze Zahl/bool/Enum/Farbe, `AddCustom` und Hook `EditorFor`, mehrere Objekte mit
  "(mixed)", `SetObject` über Reflection mit `[Category]`, `[Description]`, `[Browsable false]`, ziehbare Namensspalte).
* `UI.DataGrid` (virtuelle Zeilen - 100 000 Zeilen, gezeichnet werden nur die sichtbaren -, Spaltenbreite ziehen, Sortieren nach Werten oder per Hook
  `OnSort`, Bearbeiten an Ort und Stelle mit F2/Enter/Doppelklick, Escape, Tab, `OnCommit`/`OnCellEdited`, Häkchen für bool).
* `UI.ProgressBar` (bestimmt mit Prozenttext, unbestimmt mit laufendem Stück).
* Markup: `ToolTip` an jedem Element und `<ContextMenu>` in jedem Element (forge-c `markupschema.c`/`markupparser.c`/`serve_markup.c` und
  `src/fire.UI.Markup` gleich; `libforge.c` neu erzeugt).
* `UI.SparkTheme` (E5): die Farben des C#-spark (`EditorTheme.cs`, `App.axaml`, `MainWindow.axaml`) - spark hat nur dunkel, hell ist das helle `ui`
  mit spark-Akzent -, Hintergrund `Backdrop.Acrylic`; `Root.BackdropShown()`, DockManager und Tab-Band lassen das Material durch.
  Später: das **Hauptfenster auf Mica** (`UI.SparkTheme.ApplyMaterial(root, dark, Backdrop.Mica)`; Windows 10 gibt Acryl, Linux/macOS deckend) -
  Titel- und Menüleiste offen auf Mica (`MicaBarAlpha` 0), Leiste der Werkzeugleisten und Statusleiste eine leichte Schicht (`MicaLayerDark` `#1E1A22`
  bei 30 %, hell Weiß bei 50 %, wie `LayerFillColorDefault` von WinUI); Dialogfenster, Menüs und Popups bleiben Acryl.
* Schwebende Werkzeugfenster als **echte Fenster** (`DockManager.SeparateWindows`, abschaltbar, Standard aus): eigene Wurzel je Fenster an `UI.Root.Attach`,
  Aussehen übernommen, Andocken per Knopf/Doppelklick, Schließen versteckt die Werkzeuge; Elemente melden Änderungen an ihre jetzige Wurzel
  (`Root.TouchedElement`), damit sie zwischen Wurzeln wandern können.

**Zweite Runde Spur 2 (29.11.2026):**

* **Alles im Markup:** `ProgressBar`, `SplitPanel` (zwei Kinder, mehr ist ein Fehler), `TabControl` mit `<TabItem>`, `PropertyGrid` (`SelectedObject`),
  `DataGrid` mit `<DataGridColumn Type=...>`, `DockManager` mit `<ToolWindow>` (Side, Group, Floating, Hidden), `<Documents>`/`<Document>` (Group),
  `<ToolStrip>`/`<StatusBar>` mit ihren Einträgen. Ereignisse mit Rückgabewert (`OnClosing`, `OnCommit` -> `bool`) und mit anderem Feldnamen
  (`OnClose` -> `onClose`). Geändert in forge-c nur `markupschema.c`, `markupparser.c`, `fireuigenerator.c` (kein `serve_*.c`); `src/fire.UI.Markup`
  gleich (ohne .NET hier nicht übersetzt); `libforge.c` neu erzeugt. Die Importe kommen aus der Tabelle der Element-Importe von Spur 1 (`ui.docking`).
* **Hauptfenster einer IDE im Markup:** Kurztasten der Menüzeilen laufen jetzt wirklich (`MenuItem.Shortcut`, `UI.Shortcut`, Menüleisten melden sich bei der
  Wurzel), Werkzeugleisten mit Symbolen, Statusleiste, Dock-Layout, Dokumente; Beispiel `packages/ui.docking/testing/WorkbenchSample.fxml` mit Test und
  Referenzbild. Ein eigenes Konzept für Befehle hat das Markup nicht - Menüzeile und Knopf nennen denselben Handler.
* **Eigene Fenster per Ziehen zurück andocken:** das Programm bewegt das Fenster selbst (Ziehen auf der Client-Seite von der Titelzeile aus; es kennt den
  Zeiger immer), die Führungen des Hauptfensters erscheinen, ein Loslassen darauf dockt an; ein Tab zieht aus einem eigenen Fenster heraus und genauso
  zurück. Windows, X11, macOS (`Window.Position`/`SetPosition`); **Wayland** nennt keine Fensterpositionen - dort bewegt der Desktop das Fenster wie bisher,
  angedockt wird per Knopf/Doppelklick.
* **Dokumente in Gruppen nebeneinander** (`DocumentGroup`, `MoveToNewGroup`, Tab in eine andere Gruppe oder an deren Rand ziehen, Kontextmenü, Splitter) und
  **Ctrl+Tab in der Reihenfolge der Benutzung** (`TabControl.MostRecentOrder`, über alle Gruppen der Dokumente; Loslassen von Ctrl schließt den Gang ab).
* **windows:** "No window manager with ID 1" am Programmende mit `UI.Root.Attach` behoben (die Manager gehen bei `exit` vor den Destruktoren der fire-Objekte).
* Konformanz: `tests/cases/native/4850` (Controls im Markup), `4851` (Hauptfenster), `4852` (Fehler: SplitPanel mit drei Kindern), Markup in
  `tests/cases/native/markup/`.

Offen aus Spur 2: DPI je Monitor für eigene Fenster; Andocken per Ziehen unter Wayland; die Einträge eines `PropertyGrid` im Markup (es zeigt `SelectedObject`);
die neuen Elemente im Designer von spark (Entwurfsansicht, Eigenschaftenfenster); `Cursor`, Drag & Drop im Markup.

### Parallel arbeiten

Ohne Konflikte, weil die Ordner getrennt sind (jede Spur hat ihre Tests):

| Spur | Ordner | ab |
|---|---|---|
| 1. Code-Editor-Control | `packages/ui.code` (neu) | sofort |
| 2. Controls in `ui`/`ui.docking` (Tabs, Split, PropertyGrid, Tabellen) | `packages/ui`, `packages/ui.docking` | sofort; Spur 1 benutzt nur, was schon da ist |
| 3. Markdown, Dateibeobachter, Host-Anzeige | `packages/markdown`, `packages/filesystem`, `packages/ui.host` | sofort |
| 4. forge: Plan, Generatoren, serve | `native/forge` | sofort |
| 5. Clients ohne Oberfläche (serve, Debug, Bericht, ember, MCP-Werkzeuge) | `tools/spark/services` | sofort (gegen aufgezeichnete Protokolle) |
| 6. Rahmen und `spark.api` | `tools/spark/app`, `tools/spark/api` | wenn 1 und 2 einen ersten Stand haben |
| 7..n. je eine Erweiterung | `tools/spark/ext/<name>` | wenn `spark.api` steht (F3); die Modelle (Block, Mesh, Pixel) schon vorher |

Konfliktstellen, die einer allein hält: `spark.api` (eine Spur, Änderungen über Absprache), die Theme-Datei von `ui`, das Manifestformat (ember + forge).

### Übergang

**Erledigt (22.12.2026):** der Übergang ist zu Ende - das C#-spark ist entfernt ([Phase F6](#phase-f6---ablösung-f-m6-kein-net-mehr)), spark in fire ist das
ausgelieferte spark. Die Punkte darunter sind der Plan von damals.

* Das C#-spark bleibt das ausgelieferte spark, bis F-M5 erreicht ist; beide benutzen dieselben Prozesse (forge, `fire`, ember), dieselben Dateien
  (Solution, Projekte, `fire.native.json`, `toolchain.json`, Notizen) und dieselbe MCP-Verbindungsdatei - man kann sie abwechselnd auf dieselbe
  Solution loslassen. Die Einstellungen des C#-spark werden nicht übernommen (der Benutzer, 14.12.2026: "Einstellungen vom alten spark müssen nicht
  migriert werden") - spark-fire beginnt mit seinen eigenen.
* Ab F-M2 kommt spark-fire als zweites Programm in die Distribution ("spark (preview)"), ab F-M5 tauschen sie die Rollen.
* Eine **Liste der Gleichheit** ([tools/spark-parity.md](tools/spark-parity.md), aus [spark.md](tools/spark.md), `MainWindow.fxml` und den Prüfungen in `fire.Testing`) hält je Funktion fest: C#, fire, Test. Das C#-spark
  wird entfernt, wenn die Liste bis auf das, was der Benutzer ausdrücklich streicht, grün ist und spark-fire eine Version lang im Alltag lief (wie bei
  ember). Neue Funktionen kommen ab F-M2 nur noch in spark-fire.

## Risiken

* **Textbearbeitung in fire**: der Puffer muss Tastendrücke in großen Dateien unter einer Bildzeit halten; der Lexer je Zeile, die Farbspannen und das
  Zeichnen dürfen keine Objekte je Zeichen anlegen. Gemessen ist nur `TextArea` (oben) - die Spur 1 misst ab dem ersten Tag.
* **Schrift**: seit F0 Spur 5 gehintet, gamma-korrekt, mit Shaping, Bidi, Rückfallschriften und CFF; es fehlt das Shaping indischer Schriften, farbige
  Emoji fehlen.
* **IME** auf allen Plattformen: die Plattformschicht kann es, `ui` hat es nie benutzt; geprüft werden muss es mit echten Eingabemethoden (Windows IMM,
  ibus/fcitx unter X11 und Wayland, macOS) - nicht headless.
* **Barrierefreiheit**: es gibt nichts; ein Bildschirmleser sieht spark-fire nicht. Das ist eine Verschlechterung gegenüber Avalonia (E12).
* **Start und Größe**: ein natives Programm von 45 000 Zeilen mit allen Standard-Packages (das Testprogramm mit `ui` allein: 3,5 MB); die Bauzeit von
  spark selbst (der Assistent braucht mit gcc -O0 etwa eine Minute) - für Entwickler die VM, für die Auslieferung der geteilte Build.
* **Besitz in einem großen, lange laufenden Programm**: eine `DestroyedException` mitten in einer Sitzung (ein Element, ein Modell ohne `take`), ein
  Feld, das bei jedem Neuaufbau einer Liste neu belegt wird und nie zerstört (D1, `replace`), Lambdas, die Kopien halten. Gegenmittel: TC036/TC037 als
  Fehler im Projekt von spark (strict), ein Dauertest (eine Stunde tippen, bauen, Dateien öffnen und schließen - der Speicher wächst nicht), der Rahmen
  fängt Ausnahmen je Ereignis statt zu enden.
* **Plugins in einem nativen Wirt**: linkage `shared`, die Natives der Packages für Plugins, Windows mit MinGW (MSVC ist für Plugins ungeprüft);
  geänderter Code einer Erweiterung lädt nicht ohne Neustart (oben).
* **Hot Reload** von spark selbst gibt es nicht: neu starten mit wiederhergestellter Sitzung muss schnell sein (Layout, offene Dateien, Cursor).
* **Mehrere Fenster und Monitore**: schwebende Werkzeugfenster sind heute Teil des Hauptfensters; echte Fenster mit `ui.Attach` sind nur in einfachen
  Fällen geprüft (Fokus, Ziehen zwischen Fenstern, DPI je Monitor).
* **macOS**: das Cocoa-Backend und Plugins unter macOS sind am wenigsten geprüft (kein Mac in der Umgebung).
* **Umfang**: 64 000 Zeilen C# sind ein großer Port; das C#-spark entwickelt sich in der Zeit weiter (wie `master` beim C-Port). Gegenmittel: die
  Liste der Gleichheit, Funktionsstopp im C#-spark ab F-M2.

## Refactoring: Umbenennen und Verschieben mit Bereich (weitgehend umgesetzt)

Umgesetzt: [FORGE_SERVE.md](spec/FORGE_SERVE.md) "Refactoring", [spark.md](tools/spark.md) "Rename and move" (`refactor`; Bearbeiten > Refactoring: Symbol umbenennen, In Namespace verschieben,
Refactoring rückgängig), dazu: Explorer-Menü für Klassendateien (*Move to Namespace...*, *Rename Class...*) und Ordner (*Rename Namespace...*, nur bei eindeutiger Zuordnung), Verschieben bzw. Umbenennen
der Datei/des Ordners mit (Dialog-Häkchen, atomar mit Rückgängig), Kommentar über der ersten Deklaration geht mit (`commentStart`), `$"..."` und `{Binding ...}` werden ersetzt, wo der Parser sie erkennt,
E4062- und Verdeckungsprüfung beim Verschieben (Konflikt), Dateiliste mit Filter, Alle/Keine statt "höchstens 50".

Offen (ehrlich):

* **Sprachregel (entschieden):** `global.Ns.Typ` ist gültig; verdeckt etwas den ersten Teil des neuen vollen Namens, schreibt der Move `global.` davor (Konflikt nur, wenn `global` selbst verdeckt ist).
* **`#include`:** eine Datei mit `#include`-Zeilen (oder von einer anderen eingebunden) wird beim Mitverschieben abgelehnt; die relativen Pfade werden nicht umgeschrieben.
* **Interpolation:** `p.Name` (Empfänger nicht `this`) und die Namen in `$"..."` beim Verschieben (nur Hinweise); Bindings nur bei ableitbarem DataContext (`ElementName=`, `<DataTemplate>`: Hinweis).
* **Ordner-Namespace:** die Zuordnung ist nur eindeutig, wenn eine Codedatei direkt im Ordner genau `defaultNamespace + Ordner` deklariert; die Normalisierung der Namen wie beim Split gilt hier nicht.
* Lose Dateien: nur Token-Gleichheit; ein Vorschlag, kein Beweis. `.fireproj`-Planung im Pfad-Bereich startet keine Generatoren (erzeugte Dateien fehlen dort).

## Offene Entscheidungen

Je Frage die Möglichkeiten und die Empfehlung dieses Plans.

| | Frage | Möglichkeiten | Empfehlung |
|---|---|---|---|
| **E1** | Läuft spark nativ oder in der VM? | (a) nativ ausgeliefert, VM beim Entwickeln; (b) immer VM (ein Programm, kein C-Build bei der Auslieferung); (c) nativ ohne VM-Weg | **(a)**: nativ zwei- bis sechsmal schneller (gemessen), Plugins brauchen linkage `shared` ohnehin; die VM für kurze Runden |
| **E2** | forge im Prozess oder als Prozess? | (a) `forge serve` + Befehlszeile als Prozesse (wie heute); (b) Package `forge` im Prozess (libforge); (c) gemischt | **(a)**: Absturz isoliert, Protokolle erprobt, kein 82 000-Zeilen-C im Build; (b) nur, wenn eine Messung einen Prozess als zu langsam zeigt |
| **E3** | Code-Editor allgemein oder nur für spark? | (a) Package `ui.code`, allgemein; (b) Teil von spark | **(a)**: testbar ohne spark, nützlich für Programme, die Sprache kommt über `ILanguage` |
| **E4** | Welche Editoren zuerst, welche später? | (a) Reihenfolge F3/F4 wie oben; (b) Mesh/Blöcke/Pixel/Schaltplan erst nach dem Entfernen des C#-spark (oder nie); (c) alle vor dem ersten Wechsel | **(a)** mit der Regel: das C#-spark geht erst, wenn alle da sind, außer denen, die der Benutzer streicht; der Schaltplan im Prozess (`circuits.ui` ist fire), die Vorschauen von Markup und 3D über die Host-Anzeige |
| **E5** | Wie soll spark-fire aussehen? | (a) wie heute (Fluent, gleiche Anordnung, gleiche Tasten, Symbole übernommen); (b) im Stil von `ui` (UI_PLATFORM Teil 3), gleiche Anordnung und Tasten; (c) neu gestaltet | **(b)**: Anordnung, Menüs, Tasten und Symbole wie heute, das Zeichnen im Stil von `ui` - kein Nachbau von Avalonia Fluent Pixel für Pixel |
| **E6** | Welche Plattform zuerst? | Linux, Windows, macOS | **Linux** (hier entwickelt und headless getestet), dann **Windows** (Installer, die meisten Benutzer), dann **macOS** |
| **E7** | Welche Arten von Erweiterungen? | (a) A (fire-Plugin) + B (Beschreibung), C (Prozess) später; (b) nur C (alles in Prozessen, wie VS Code); (c) nur A | **(a)**: A ist das Natürliche für fire (Klassen, Oberfläche im Prozess), C gibt es für Vorschauen schon und wird für fremde Sprachen und Natives allgemein |
| **E8** | Wo laufen Generatoren? | (a) in forge (eingebaut C, Dritte fire in der VM in forge), spark fragt forge; (b) in spark, forge ruft spark nicht; (c) beide eigene | **(a)**: ein Build ohne IDE erzeugt dasselbe; ein Generator Dritter läuft so in beiden |
| **E9** | Git | (a) der Prozess `git` (muss installiert sein); (b) libgit2 als C-Natives eines Packages `git` (vendored wie sqlite in `data.sqlite`); (c) Git in fire | **(a)** zuerst (klein, `git status --porcelain=v2`, `log`, `diff`), mit klarer Meldung ohne git; (b) später, wenn "nichts installieren" wichtig bleibt (heute muss für spark nichts installiert sein - unter Windows ein Rückschritt) |
| **E10** | Dialoge des Betriebssystems? | (a) `dialogs` (eigene); (b) native Dialoge je Plattform | **(a)** zuerst, (b) als Option später |
| **E11** | Projektmodell | (a) forge liefert den Plan (`forge plan --json`), spark schreibt die Dateien mit `json`; (b) `fire.Project` nach fire portieren | **(a)**: eine Wahrheit (forge rechnet ohnehin), weniger Code |
| **E12** | Barrierefreiheit | (a) nicht vor dem Entfernen des C#-spark; (b) Voraussetzung dafür; (c) eigener Plan danach (UIA, AT-SPI, NSAccessibility für `ui`) | **(c)**, und vollständige Bedienung mit der Tastatur ab F1; der Benutzer sollte entscheiden, ob (b) gilt |
| **E13** | Gemeinsame Natives der Erweiterungen | (a) eine Erweiterung mit eigenen C-Natives muss Art C sein; (b) erlaubt im Prozess | **(a)** empfohlen, (b) erlaubt mit Warnung im Manager |
| **E14** | Ort und Name | `tools/spark/` (Projekt `spark.fireproj`, Erweiterungen `tools/spark/ext/*`), Packages `ui.code`, `markdown`, `ui.host`, `spark.api` | so, oder `spark.api` als Standard-Package unter `packages/` (dann können Dritte es mit `#import` finden) - **unter `packages/`** |

## Entschieden (29.11.2026, mit dem Benutzer)

* **E1** nativ, mit linkage `shared` (Plugins). **spark läuft nicht in der VM** - auch nicht als Rückfall; die VM bleibt für Programme, Vorschauen und Tests.
* **E2** `forge serve` und die Befehlszeile bleiben eigene Prozesse - die Kapselung ist gewollt.
* **E3** `ui.code` als allgemeines Package. Zusätzlich: das normale `UI.TextArea` bekommt den besseren Puffer (Piece Table, Zeilenindex), und das
  **Textrendering von `ui` wird allgemein verbessert** (Hinting, Shaping/Kerning, Rückfallschriften, Subpixel/Gamma) - eine eigene Spur in F0.
* **E4** Reihenfolge wie F3/F4. Neu: ein **Single-Document-Modus** - mit einer einzelnen Datei gestartet lädt spark nur das Nötigste an Leisten und
  Panels (Editor, Ausgabe, Ausführen); sobald ein Projekt oder eine Solution geladen wird, kommt der Rest nach (F1). **Ohne Argumente** (7.12.2026)
  startet spark ebenfalls klein, ohne Dokument, und zeigt den Willkommensdialog modal in der Mitte des Hauptfensters (`Window.StartupPosition`,
  `ParentCenter` für alle Dialoge mit eigenem Fenster; Wayland: der Compositor entscheidet): ein Projekt oder eine Solution dort (neu, öffnen, zuletzt)
  schaltet in den vollen Modus (Layout, Willkommensseite beim ersten Wechsel: `Workbench.PrepareFull`), eine Datei oder Schließen bleibt klein. Mit
  Projekt/Solution als Argument voll, mit einer Datei klein wie bisher; der Assistent des ersten Starts kommt weiter vor dem Willkommensdialog.
* **E5** gleiche Anordnung und Tasten; Menüs und Symbolleisten werden vielleicht neu gegliedert (der Benutzer legt das noch fest). Die **Designfarben
  von spark werden übernommen**; der Hintergrund ist **Acryl** (Material `Backdrop.Acrylic` von `ui`), nicht die alte Hintergrundfarbe.
* **E6** Linux, dann Windows, dann macOS.
* **E7** zuerst Art A (Plugin) und B (Beschreibung). **Was verschoben wird, steht fest eingeplant** im Abschnitt "Fest eingeplant, später" unten -
  nichts bleibt ohne Phase.
* **E8** Generatoren laufen in forge; spark fragt forge. Neu: **Generatoren werden von den Plugins eingebunden** - eine Klasse, die ein Interface
  (`Forge.IGenerator`: `Generate`/`Convert`, die Dateimuster) implementiert und über die Beschreibung des Packages registriert wird; forge findet sie
  über das Manifest und ruft sie auf, spark über forge. Dieselbe Klasse läuft im Build und in der IDE.
* **E9** Git über den Prozess `git` (immer gleichauf mit der Befehlszeile von Git). Die Installation von Git übernimmt der Assistent beim ersten
  Start. Neu für die Sprache: einen **Prozess oder Task erhöht starten** (`Process.RunElevated`/`StartElevated`, mit der Rückfrage des Systems:
  Windows `ShellExecuteEx` "runas", Linux `pkexec`, macOS die Autorisierung des Systems). Der **Erststart-Assistent läuft nach jedem Update** wieder:
  spark merkt sich Version, Änderungs- und Erstelldatum seiner Programmdatei; ändert sich eins, startet der Assistent (überspringbar).
* **E10** zuerst das eigene `dialogs`.
* **E11** forge liefert den Plan (`forge plan --json`), spark schreibt die Projektdateien. Dazu: **forge liest und zählt die Vorlagen auf**
  (`forge templates --json`, neue Projekte/Dateien aus einer Vorlage mit `forge new <vorlage>`), damit spark und die Befehlszeile dieselben haben.
* **E12** Barrierefreiheit in einem eigenen Plan danach (volle Bedienung per Tastatur ab F1). Neu: **Internationalisierung von Anfang an** -
  alle Texte von spark und `ui` aus Ressourcen (ein Package für übersetzte Texte, Pluralformen, Formate von Zahl und Datum), Sprachen zuerst
  Englisch, Deutsch, Französisch, Spanisch, danach Chinesisch (vereinfacht; braucht Rückfallschriften - E3).
* **E13** eine Erweiterung mit eigenen C-Natives ist Art C (eigener Prozess); im Prozess nur mit Warnung.
* **E14** `tools/spark/` (`tools/spark/ext/*` für die Erweiterungen), Packages `ui.code`, `markdown`, `ui.host`, `spark.api`.

* **Markup** (29.11.2026): **spark wird in Markup (FXML) gebaut**, nicht rein im Code - Fenster, Menüs, Symbolleisten, Statusleiste, Dock-Layout und
  Panels. Jedes Control von `ui`, `ui.docking` und `ui.code` muss deshalb auch in Markup gehen (Schema und Generator in forge-c, der Designer). Schwebende
  Fenster lassen sich per Ziehen wieder andocken.

* **Symbolleisten** (29.11.2026): einheitliche Regel, wo eine Leiste sitzt. Im **Hauptfenster** nur, was für jedes Dokument gilt: Datei, Bearbeiten,
  Ausführen/Debuggen, Bauen. Was zu **einem Editor** gehört, sitzt in dessen Editor (die Leiste der Simulation des Schaltplans zurück in den
  Schaltplan-Editor); was zu **einem Panel** gehört, in dessen Panel (die Leiste des Standardgeräts in das Geräte-Panel). Die Leisten der Editoren und
  Panels bestehen so weit wie möglich aus **Symbolen** (Text nur als Tooltip). In `spark.api` bringt eine Erweiterung ihre Leiste mit ihrem Editor bzw.
  Panel mit, nicht ins Hauptfenster.

* **Kleiner Modus (Single-Document-Modus, E4) - das Aussehen** (30.11.2026, Entwurf des Benutzers: [Bild](images/spark-single-document-concept.png);
  die Abstände sind nicht endgültig, das grobe Aussehen gilt):
  * **Eigene Titelleiste** (vom Programm gezeichnet, die ganze oberste Zeile ist eine Leiste in der dunklen Farbe des Rahmens): links das Symbol von
    spark, ein **Drei-Balken-Menü** (Neu, Öffnen, Bauen, Einstellungen, *Voller Modus*, Beenden), dann Speichern, Rückgängig und Wiederholen als Symbole.
    In der Mitte eine abgerundete **Pille** mit den **Auswahlen des Dokuments neben dem Dateinamen** - bei Skripten die Konfiguration (Debug ▾) und die
    Engine (VM ▾), bei Schaltungen die Geschwindigkeit der Simulation, bei Grafik der Zoom usw. -, dann der Dateiname. Rechts ein **Symbolbereich des
    Dokuments** - bei Skripten Start (grün, mit Text), Neu starten, Stopp, Schritt über, Schritt hinein; bei Schaltungen und Grafik ihre wichtigsten
    Werkzeuge -, dann Minimieren, Maximieren, Schließen. Wo die Leiste leer ist, zieht sie das Fenster (Doppelklick maximiert).
  * **Idee des Benutzers:** im kleinen Modus sitzt die Symbolleiste des Editors in diesem Bereich der Titelleiste, im vollen Modus ist sie Teil des
    Editors (Regel der Symbolleisten oben). Hat ein Editor mehr Werkzeuge, als hineinpassen, darf er sie auch in seiner Fläche (im Designer) zeigen; der
    Bereich muss dann sinnvoll schrumpfen (was nicht passt, geht in ein Überlaufmenü »).
  * **Fläche:** der Editor links; rechts eine Spalte mit der Gruppe *Laufzeit | Geräte* (Tabs; Laufzeit zeigt "Kein Programm läuft." mit einem Hinweis
    und die Verläufe von CPU und Speicher), darunter *Eigenschaften* (mit Umschalter Kategorien/A-Z); unter dem Editor die Ausgabe mit den Tabs Ausgabe,
    Build-Log, Fehlerliste, Threads, Scope. Die Panels haben einen Kopf mit ▾, Anheften und Schließen.
  * **Folgen für `spark.api`:** ein Editor (und ein Panel, wo es passt) beschreibt seine Leiste **als Daten** - Befehle mit Symbol, Tooltip, aktiv und
    eingeschaltet, dazu **Auswahlen** (Klappmenüs mit dem jetzigen Wert und den Möglichkeiten) für die Pille. Der Rahmen setzt sie entweder in die
    Titelleiste (kleiner Modus) oder in die eigene Leiste des Editors (voller Modus); ein Editor baut seine Leiste nicht nur als festes `UI.Element`.
    Auswahlen der Pille kommen ebenfalls vom Editor bzw. vom Dokumenttyp. Alles im Markup, alle Texte über i18n.

#### Stand F5: Git-Fenster (13.12.2026)

*Ansicht > Git* und die Zeilen des Git-Menüs (Entscheidung des Nutzers: über das Programm `git` des Systems, wie *Klonen*, ohne Zugangsdaten-Dialog; nur was git selbst findet - Credential-Helper, SSH-Agent; ein Hinweis sagt es).

* **Dienst** (`72_git.fire`, `Spark.Services`): `IGit` (Öffnen, Status, Stage/Unstage/Discard, Commit, Diff, Show, Log, Branches, Switch/Create/Delete, Fetch/Pull/Push, Server, Stash, Ignore) mit der Antwort `GitResult` in einem Handler;
  `GitCli` ist der eine Backend (eine Warteschlange von Jobs, `GIT_TERMINAL_PROMPT=0`, `LC_ALL=C`, Zeitlimits), die Parser (`--porcelain=v2 --branch`, Log, Stash, Branches) und `GitErrors.Classify`
  (credentials, identity, notrepo, nothing, noupstream, noremote, conflict, dirty, rejected, nocommits). Das Fenster kennt nur die Schnittstelle: ein anderer Backend (libgit2) kann den Prozess später ersetzen.
* **Fenster** (`Git.fire`): Zweig mit Abstand zum Server, Nachricht, *Commit* / *Commit & Push*, die Listen Bereitgestellt / Änderungen / Nicht verfolgt / Stashes (Buchstabe und Farbe je Zeile), Symbolleiste
  und Kontextmenü, der Diff als schreibgeschütztes Dokument mit `.diff`-Titel und eigener Färbung (`DiffLanguage`), die Dialoge *Zweige* (wechseln, anlegen, löschen) und *Verlauf*. Eingebaut wie Todo und Tests (nicht über
  `spark.api`: es braucht den Rahmen - Speichern, Explorer neu lesen, Dialoge, Menü).
* **Nicht ported:** (später geschlossen, siehe "Stand F5: Git-Repository-Ansicht") die Repository-Ansicht, die Buchstaben im Explorer, der Zweig in der Statuszeile, ein Dialog für Name und
  Adresse des Commits, Strg+Eingabe im Nachrichtenfeld; weiter später: einzelne Zeilen bereitstellen.
* Tests: `GitTests` (6, Dienst: Parser, echte Repositories in einem temporären Ordner, ein Ordner als Server, kein git), `GitPanelTests` (9: Menü und Tooltips, kein Repository, Bereitstellen, Commit, Verwerfen und Diff, Zweige,
  Server mit Push/Pull/Fetch, Meldungen in sechs Sprachen, Stash, Bild `git-panel`), `MenuTipTests`. Ohne `git` werden die Tests mit Repository übersprungen.

#### Stand F5: Git-Repository-Ansicht (14.12.2026)

Der Auftrag des Nutzers schließt die Lücken des Git-Fensters (Entscheidungen des Nutzers: alles über dieselbe Schnittstelle `IGit` und das Programm `git`; Aufträge als `Job`; Texte in sechs Sprachen mit Tooltips).
Format und Bedienung stehen in [git.md](tools/git.md#spark-in-fire) und [spark.md](tools/spark.md).

* **Dienst** (`72_git.fire`): `IGit` kennt jetzt `Graph` (Log aller Zweige, Server-Zweige und Tags, in Seiten, mit Filter nach Text, Autor, Pfad), `Range`, `Tags`, `CommitFiles`, `CommitDiff`, `Describe`,
  `CreateBranchAt`, `CreateTag` / `DeleteTag` / `PushTag`, `CherryPick`, `Revert` (bei einem Merge-Commit mit dem ersten Elternteil), `Reset` (soft, mixed, hard), `Merge`, `Rebase`,
  `Continue` / `Skip` / `Abort`, `ForceDeleteBranch`, `SetIdentity` / `ReadIdentity`; `GitGraphLayout` ist die Spurenverteilung der C#-Ansicht (Port, seitenweise); `GitMarks` macht aus einem Status den
  Buchstaben je Datei und den stärksten je Ordner; `GitErrors` kennt die Meldungen für Identität, Konflikt und schmutzigen Baum; `GitStatus` kennt den Schritt eines Rebase. `GIT_EDITOR=true`, damit git nie
  einen Editor öffnet.
* **Repository-Ansicht** (`GitRepository.fire`, *Git > Repository*, Klick in der Statuszeile): ein Fenster für sich (`OwnWindow`, die Dienste laufen im Tick weiter) mit Zweigen, Server-Zweigen, Tags und
  Stashes links, dem Graphen in der Mitte (`GitLogList`: Spuren, Ring für einen Merge, Chips für Namen, Spalten für Id, Datum, Autor; Seiten zu 300) und Kopf, Dateien und Änderungen des Commits rechts; Filter
  mit Enter. Befehle im Kontextmenü (Checkout, Zweig / Tag hier, Cherry-pick, Revert, Merge, Rebase, Reset, Löschen, Tag pushen, Stash). **Jeder Befehl fragt zuerst in einer Leiste unter der Werkzeugleiste**
  (`ShowDialog` hält nur einen Dialog), und die Frage nennt, was verloren geht: bei *Reset* die Commits, die den Zweig verlassen, und wie viele davon in keinem anderen Zweig, Tag oder Server-Zweig sind, bei *Hard*
  die Dateien mit nicht committeten Änderungen; ein nicht gemergter Zweig wird erst nach einer zweiten Frage gelöscht. Ein Merge, Rebase, Cherry-pick oder Revert mit Konflikt zeigt ein **Banner** (Schritt
  n von m) mit *Fortsetzen*, *Überspringen*, *Abbrechen*; das Git-Fenster verweigert den Commit während eines Rebase.
* **Explorer-Buchstaben** (`Explorer.fire`, Einstellung `spark.explorerGitMarks`, *Git > Dateizustände im Explorer*): `M` `A` `D` `R` `U` `!` hinter dem Namen in Farbe, ein `*` an Ordnern, Projekten und der
  Solution; ein `git status --porcelain=v2` für alle Zeilen (kein Prozess je Datei), nach einer Ruhepause gelesen, neu gezeichnet nur wenn sich die Signatur ändert; aus ohne Repository oder git.
  **Statuszeile**: `git: main  2 to push, 1 to pull  3 changed`. **Tasten an den Zeilen** des Git-Fensters (+, Pfeil zurück, Pfeil rund: bereitstellen, herausnehmen, verwerfen mit Rückfrage; Hover, Tooltip).
* **Identitäts-Dialog** (*Git > Identität für Commits*, öffnet sich von selbst, wenn ein Commit an der Identität scheitert; der Commit wird nach dem Speichern wiederholt): `user.name` / `user.email` mit `git config`
  für das Repository oder `--global`. **Strg+Eingabe** im Nachrichtenfeld: `UI.TextArea.OnKey` (neuer allgemeiner Tastenhaken im Package `ui`, [controls.md](ui/controls.md); Entscheidung des Nutzers), Test
  `TextAreaRepaintTests.OnKeyHook`.
* **Nicht ported / offen:** einzelne Zeilen bereitstellen (vom Besitzer am 22.12.2026 gestrichen: "brauchen wir erstmal nicht"); die Ansicht ist ein eigenes Fenster, kein Reiter des Dokumentbereichs (so gewollt, 22.12.2026; mit Werkzeugleiste aus Symbolen, siehe *Stand F5: Restpunkte des Besitzers*); ein Wechsel mit nicht committeten Änderungen zeigt die Weigerung von git
  (kein Stash-und-mitnehmen); Tags werden nur nach `origin` gepusht; ein interaktiver Rebase und ein erzwungener Push fehlen; Windows und macOS ungeprüft.
* Tests: `GitTests` (11: Parser, Spuren, Tags, Cherry-pick, Revert, Reset, Merge und Rebase mit Konflikt, Identität, Marks), `GitExtrasTests` (5), `GitRepoTests` (6, Bild `git-repository`), `GitPanelTests` (9; das
  Bild `git-panel` zeigt jetzt die Statuszeile), `TextAreaRepaintTests.OnKeyHook`. Ohne `git` werden die Tests mit Repository übersprungen.

#### Stand F5: Test Explorer (13.12.2026)

Der Test Explorer von spark in fire findet die Tests **vor** einem Lauf (Entscheidung des Nutzers); die Anfrage `tests` von forge serve gab es schon ([FORGE_SERVE.md](spec/FORGE_SERVE.md)), neu ist ihr Fall in `tests/ide`.

* **Dienst** (`73_testcatalog.fire`): `TestCatalog` (Projekt, Datei, Klasse, Methode, Titel, Zeile) und `TestDiscovery`: je Testdatei (`testing/`) jedes Projekts des Plans eine Anfrage `tests` (ohne offenes Dokument,
  nichts wird gebaut), die Antworten über die Pumpe des `ServeClient`; läuft forge serve nicht (oder antwortet mit einem Fehler), liest `TestScan.TestsOf` die Zeilen. `ServeClient.Tests` und `TestList` sind öffentlich.
  **Namen:** forge nennt eine Klasse in einem Namespace voll (`Spec.MathTests`), in `tests`, in den Ergebnissen von `forge test --report json` und als Filter von `--filter` (der kurze Name trifft nichts);
  `TestScan` (die Zeilenlesung hinter *Tests dieser Datei ausführen*) kennt jetzt Namespaces und gab vorher für eine Klasse im Namespace einen Filter, der nichts lief.
* **Fenster** (`TestExplorer.fire`): Baum Projekt > Klasse > Test aus dem Katalog und den Ergebnissen (`Runner.TestRows`), Symbol und Farbe je Zeile (nicht gelaufen, läuft - ab `start` des Berichts bis zum Ergebnis -,
  bestanden, fehlgeschlagen), Klasse und Projekt zeigen den schlechtesten Zustand und "(2 von 4 bestanden)"; der Baum wird höchstens einmal je Zyklus neu gemacht. Lauf: alle, das gewählte Projekt (nur dieses Ziel),
  Klasse oder Test (im Projekt des Knotens, `--filter`), die fehlgeschlagenen, Debug; *Zum Test* öffnet die Datei an der Zeile der Methode, auch für einen Test, der nie lief; eine gespeicherte Testdatei wird neu gelesen,
  *Tests suchen* in der Leiste liest alles neu. Ohne Projekt: die Tests des aktiven Skripts (Ansicht > Tests).
* **Offen** (das C#-spark hat sie): eine Zeile je Parametersatz (`[Parameters]`), der Text ungespeicherter Dokumente, ein Detailbereich unter dem Baum; eine Klasse, die zwei Projekte gleich nennen, teilt ein Zustandssymbol.
  **Erledigt 14.12.2026**, siehe den nächsten Abschnitt.
* Tests: `TestExplorerTests` (7: vor dem Lauf, Zum Test, Zustände und Läufe, läuft, gespeicherte Datei, Skript, Bild `test-explorer`), `TestCatalogTests` (4) und `TestScanTests` (3) im Dienst, `tests/ide/serve-tests`
  (die Anfrage selbst: Namespace, Titel, Zeile, Text statt Datei, Datei ohne Tests, nicht lesbar).

#### Stand F5: Test Explorer, die offenen Punkte (14.12.2026)

Die vier Punkte der Liste "später" (vom Benutzer bestätigt) sind erledigt; forge-C bleibt, wie es ist (die Anfrage `tests` nahm schon `text` und sagte `parameters`).

* **Eine Zeile je Parametersatz:** forge test meldet jeden Satz als eigenen Fall (`start`/`result` mit derselben Klasse und Methode, Name `Class.title(1, 2)`); `TestClient` legte sie bisher in einem
  `TestCase` zusammen (`TestRun.Find(Klasse, Methode)`), jetzt ist jeder `start` ein neuer Fall und ein `result` gehört zum letzten Fall mit Lauf, Klasse, Methode und Name (`TestRun.Case`). Im Baum hat ein Test mit
  Sätzen nach dem Lauf eine Zeile je Satz (`case:<Klasse>.<Methode>|<Satz>`, `CatalogTest.CaseOf`), jede mit eigenem Zustand und Meldung; die Testzeile zählt sie ("adds (1 von 2 bestanden)") und öffnet sich,
  wenn ein Satz fehlschlug. *Ausführen* und *Zum Test* auf einem Satz sind die seines Tests (forge läuft alle Sätze eines Tests). Vor dem Lauf ist der Test eine Zeile (wie im C#-spark); `TestInfo.Parameters` sagt es.
* **Text ungespeicherter Dokumente:** `TestDiscovery.TextOf` (Datei -> Text des Editors, undefined: die Datei); der Text geht mit der Anfrage `tests` (`text`), ohne forge serve liest die Zeilenlesung ihn.
  Der Test Explorer liest eine Testdatei neu, wenn ihr Text sich ändert (nach der Analyse durch forge serve, `Workbench.Publish` mit Quelle "serve"), nicht nur beim Speichern.
* **Detailbereich:** unter dem Baum (in einem Fenster, das viel breiter als hoch ist - unten angedockt - daneben: `TestExplorer.Arrange`) Name, Beschreibung, Zustand, die ganze Meldung, die Ausgabe
  (*Output:*) und Datei:Zeile des gewählten Tests oder Satzes, für Klasse und Projekt die Zahlen und die fehlgeschlagenen Tests; daneben der Aufrufstapel als Liste (`TestFrame.Of`), ein Doppelklick öffnet die
  Datei des Rahmens an der Zeile (neben dem Projekt oder dem Test gesucht, sonst die Testdatei des Namens: `TestFrame.Resolve`).
* **Zustand je Projekt und Klasse:** ein Ergebnis kennt sein Projekt (`TestRow.Project`: das Projekt seiner Datei im Katalog, sonst das Projekt, nach dem forge den Lauf benennt, sonst das allein laufende);
  Zustände, offene Knoten und die Auswahl gelten je Projekt und Wert (`StateOfValue(Wert, Projekt)`); ein Projekt allein auszuführen löscht nur seine Ergebnisse, nicht die der gleichnamigen Klasse im anderen.
* Tests: `TestExplorerTests` (10: neu Sätze und zwei Projekte, Details, ungespeichertes Dokument; das Bild `test-explorer` zeigt jetzt die Details), `TestCatalogTests` (8: neu Sätze, Rahmen, zwei Projekte,
  Überlagerung), `RunTests.ParameterCases`.

**Solution Explorer, 14.12.2026 (Entscheidung des Benutzers):** eine Kopie einer `.fxml` (Ziehen mit Strg, Ablegen aus einem anderen Programm) kopiert immer `X.fxml.fire` mit; der Inhalt bleibt wie bei
*Umbenennen* (die Kopie behält den Dateinamen); ein belegter Name fragt einmal und nennt beide; kann der Code-Behind nicht kopiert werden, geht die Kopie der Markup-Datei wieder. Einen Befehl Kopieren/Einfügen
oder Duplizieren hat der Solution Explorer nicht (auch im C#-spark nicht). Test: `ExplorerMenuTests.CodeBehindPairCopy`.

#### Stand F5: Hilfemenue (13.12.2026, ergänzt 14.12.2026)

*Help > The fire Language* oeffnet `docs/language/README.md` (Ordner wie beim Befehl `markdown.help`), *View > Toggle Markdown / Design Preview* (`Ctrl+Shift+V`) schaltet den Markdown-Reiter zwischen Text und Vorschau (neuer Editorbefehl `togglePreview` von `IEditor.Edit`). Der Markup-Editor blendet damit seine Entwurfsansicht aus und wieder ein (14.12.2026). Tests `HelpMenuTests`, `MenuTipTests`.

**14.12.2026 (Entscheidung des Benutzers): F1 ist *Help > First Steps*, Strg+F1 die Dokumentation.** *First Steps* liegt jetzt in den Docs: `docs/tools/first-steps.md` (der Text des C#-Editors, gegen den heutigen Stand geprüft und neu geschrieben: Menüs und Tasten von spark in fire, die Befehle von forge und ember, alle Beispiele laufen mit `forge run`); der Befehl `HelpFirstSteps` findet den Ordner wie *The fire Language* (`FIRE_DOCS`, sonst `docs/` neben spark oder darüber; fehlt er, sagt es die Statuszeile). *Help > Documentation* (`markdown.help` von `spark.markdown`, öffnet `docs/README.md`, die Startseite der Dokumentation) hat jetzt **Strg+F1**; die Zeile steht im Menü unter *First Steps*. *Welcome...* hatte Strg+F1 und hat jetzt keine Taste. Im kleinen Modus (kein Menü) nimmt `Workbench.SmallKeys` beide Tasten. Tests: `HelpMenuTests` (4: Umschalten, Sprache, First Steps, F1/Strg+F1 in vollem und kleinem Modus), `MenuTipTests` (Hinweis der Zeile *First Steps* in sechs Sprachen), `ExtTests.Help`.

#### Stand F5: MCP-Server (14.12.2026)

spark in fire hat den MCP-Server des C#-spark ([spark-mcp.md](tools/spark-mcp.md#spark-in-fire)): dieselben 17 Werkzeuge (Namen, Parameter, Beschreibungen, Antworten),
die Ressourcen `spark://state` und `spark://output`, die Ereignisse (`build`, `run started`, `run ended`, `closing`) und dieselbe Verbindungsdatei (`spark-mcp.json`
und `spark-mcp/<pid>.json` im Ordner `fire` der Anwendungsdaten, nur `127.0.0.1`, Bearer-Token) - der Assistent (`packages/assistant`) und andere Clients merken
keinen Unterschied. `spark.api` ist unverändert (der Server lebt in der App).

* **Package `mcp`:** `Mcp.HttpHost` (Streamable HTTP ohne Thread: `Pump()` nimmt an, liest, antwortet, schickt den GET-Strom mit Ping; Token, 401; `Origin` nicht
  lokal 403, `Host` nicht lokal 403), Sitzungen je Client (`Mcp-Session-Id`, DELETE), `Mcp.Result.Later` (eine Antwort, die später kommt), `LogJson`, `Clients()`,
  `OnActivity`; `HttpTransport.Timeout` und `Client.Timeout` öffentlich. Das alte `HttpServer()` bleibt. Tests `McpTests` (6) im Package.
* **Dienst** (`74_knowledge.fire`): `DocIndex` (BM25 über die Abschnitte der Docs, die Meldungen von `KnowledgeTools`) und `SampleTexts` (die Beispiele als Texte).
* **App** (`Mcp.fire`, `McpService`): ein Pumpen-Client des Dispatchers - das Fenster wartet nie; `check` ist *Build Virtual* und antwortet mit `Later`, wenn der
  Bau endet; `run` startet ohne Debugger, die Ausgabe im Output-Fenster. *Tools > MCP Server (for AI Tools)* schaltet (Einstellung `spark.mcpServer`, startet mit
  spark), *Tools > Options > AI Tools* hat Schalter und Port (`spark.mcpPort`, 0: frei); die Statuszeile nennt URL und Tokendatei oder den Grund, warum er nicht
  startet. Anders als im C#-spark: `spark-mcp.json` wird beim Beenden nur gelöscht, wenn sie noch diesen spark nennt, und beim Start werden die Dateien beendeter
  sparks (`spark-mcp/<pid>.json`) entfernt. `FIRE_MCP_FOLDER` lenkt die Dateien um (Tests).
* **Offen:** Windows und macOS ungeprüft (Ordner der Anwendungsdaten, `chmod` nur außerhalb von Windows, das Prüfen der pid); der Assistent (Stand F5: Assistent).
* Tests: `McpTests` (3: ein Client aus `packages/mcp` gegen eine offene Solution - öffnen, lesen, ändern, Fehler, check, run und Ausgabe, Docs, Beispiele, Ressource,
  Ereignisse, aus und die Dateien sind weg; zweiter Server, belegter Port, Start mit der Einstellung, Dateien beendeter sparks; die Seite *AI Tools*).

#### Stand F5: Geräte (14.12.2026)

Das Fenster *Devices*, das Menü *Devices* (alle sieben Zeilen, mit dem Nachtrag zehn), das Terminal eines Geräts, die Paketaufzeichnung live und der Geräte-Host für die Programme, die spark
startet - der Teil *Geräte* von F5; Bedienung und Regeln in [spark.md](tools/spark.md#devices-spark-in-fire), die Gegenüberstellung in [spark-parity.md](tools/spark-parity.md).

* **Dienst** (`spark.services`): `DeviceService` (`58_devices.fire`; die Treiber - der serielle von `devices`, der Loopback-Treiber in fire -, ihre Geräte mit Handles, Suchen,
  Verbinden, Prüfen, das Standardgerät, die Abonnenten der Pakete, `Pump` liest die verbundenen Geräte), `PacketLog` (das Format `.fplog` des C#-`PacketLog`), `TerminalLog`
  (Blöcke je Richtung, ASCII, Hex-Dump, Hex und Escapes zum Senden), `DeviceHostServer` (`59_devicehost.fire`): der Server zu `native/vm/vm_devhost.c` in fire, auf
  127.0.0.1, Token zuerst, gepumpt im Takt des Fensters; ein Programm in der VM (Strg+F5 und F5) bekommt `FIRE_DEVICE_HOST`, ein natives nicht (wie im C#-spark).
* **Fenster** (`Devices.fire`): die Liste (Treiber, Geräte mit Zustand, Beschreibung, Stern des Standardgeräts), die Leiste (Suchen, Verbinden, Trennen, Prüfen, Mitschnitt,
  Terminal, das Standardgerät als Auswahl), das Kontextmenü, Doppelklick öffnet den Mitschnitt. **Wunsch des Benutzers:** ein simuliertes Gerät hat eine zweite Zeile mit
  seinem Zustand - *No Messages*, die letzte Nachricht (Text, wenn jedes Byte druckbar ist: 32..126, Tab, CR, LF; sonst jedes Byte in hex; mit `>>`/`<<` für die Richtung,
  mit `…` abgeschnitten, ganz im Tooltip) oder bei einem GPIO-Port die Pegel seiner Pins als schmale Balken (voll 1, Umriss 0, Farben des Themes; seit 22.12.2026 gleich breite Kästchen, siehe *Stand F5: Restpunkte des Besitzers*; die Nummer vor dem ersten,
  vor jeder Lücke und vor jedem 8.; Tooltip mit allen Pins). Neu gezeichnet höchstens alle 200 ms, ein simulierter GPIO-Port gelesen höchstens alle 100 ms. Echte Geräte
  behalten eine Zeile (wie im C#-spark).
* **Terminal:** ein schwebendes Werkzeugfenster je Gerät (der Dock-Manager von spark), wie `DeviceTerminalWindow`. **Mitschnitt:** ein Dokument *Packets <Gerät>.fplog* im
  Paketbetrachter (`spark.packets`, neu mit *Record* und *Clear* für einen Live-Mitschnitt), gespeichert eine `.fplog`.
* **Festgelegt ohne Rückfrage:** das Standardgerät und das Loopback-Gerät stehen in den Einstellungen von spark (`devices.default`, `devices.loopback`) - für den Benutzer, nicht je
  Projektmappe, wie im C#-spark (`editor-devices.txt`); die Suche läuft auf dem Faden des Fensters (das C#-spark im Hintergrund).
* **Nebenbei behoben:** `devices` in der VM ohne Host hatte keine Geräte (die Bibliothek kannte nur den Treiber "host"): jetzt die seriellen Ports der Maschine;
  `Device.Default`/`HasDefault` waren nicht `public`; `SerialDriver.Refresh` las das private Feld `handle` von `SerialPort` (ein zweites Refresh warf `AccessDeniedException`).
* **Nachtrag (14.12.2026), Entscheidungen des Benutzers:**
  * **Standardgerät je Projekt:** das Standardgerät bleibt global, ein Projekt (eine Projektmappe) kann es überschreiben - *Set as Default for this Project* / *Clear Project
    Default* (Menü *Devices*, Kontextmenü; das Menü hat jetzt zehn Zeilen). Gespeichert im Projekt (Vorgabe des Benutzers: "Überschreiben (im Projekt speichern)"): in der offenen
    `.fireproj`/`.firesln` als `settings.defaultDevice` (wie `settings.port`), an Ort und Stelle geschrieben (`JsonText`, Kommentare bleiben) und nur durch *Set as Default for this
    Project*, *Clear Project Default* (entfernt den Schlüssel) und *Überschreiben*; forge liest die Datei weiter ohne Warnung (unbekannte Schlüssel von `settings` werden übergangen). Wird das Standardgerät geändert, während das des Projekts gilt, fragt spark: *Überschreiben* (im Projekt speichern),
    *Ignorieren* (das neue wird das globale, das des Projekts gilt nicht, bis das Projekt wieder geöffnet wird), *Abbrechen*. Der Stern sitzt auf dem geltenden Gerät, sein
    Tooltip sagt Projekt oder global (oder "ignoriert"). Programme aus spark bekommen das geltende.
  * **Treiber der Pakete** (C# `PackageDriverAgent`): `58_packagedrivers.fire` schreibt einen Treiber-Agenten (ein Projekt, das die installierten Pakete importiert und
    ihre Treiber hinzufügt), baut ihn mit forge, startet ihn in der VM und spricht über stdin/stdout mit ihm (Zeilen `seq verb args` / `R seq ok|err ...`, `T` für
    empfangene Daten); `AgentDriver`/`AgentDevice` stellen seine Treiber und Geräte in den `DeviceService`. Beim Start von spark und mit *Devices > Reload Package Drivers*
    (Menü und Kontextmenü, nicht in der Leiste); ein Treiber, der nicht gebaut oder gemacht werden kann, wird weggelassen (jeder einzeln geprüft, der Agent ohne ihn neu
    gebaut) und im Ausgabefenster genannt, die Statuszeile zählt sie. Wie im C#-spark nur installierte Pakete, nicht die Bibliotheken der offenen Projektmappe.
  * **Zweite Zeile echter Geräte** nur, solange spark sie verbunden hat; nicht verbundene echte Geräte werden nie gelesen (gleiche Drosselung 200/100 ms).
  * **Gleich mit und ohne Host:** der Host reicht nur die Geräte der Treiber weiter, die ein Programm ohne ihn hätte (seriell, Loopback); spark setzt jedem Programm
    `FIRE_DEVICES` und `FIRE_DEFAULT_DEVICE`, und `fire_bridge_devices.h` liest sie ohne Host (VM und nativ; nativ geht die Umgebung vor den Defines). Geprüft in
    der VM mit und ohne Host und nativ mit und ohne `FIRE_DEVICE_HOST`: gleiche Liste, gleiches `Device.Default`.
  * **Nebenbei behoben:** `UsbDriver.Refresh` (`packages/usb`) las die alten kleingeschriebenen Felder von `Usb.DeviceInfo` und warf; ein Treiber, dessen Refresh wirft,
    leert die Geräteliste des Agenten nicht mehr.
* **Offen:** nicht geprüft: echte Hardware (serieller Port, Geräte der Pakete), Windows und macOS. Die Geräte des Treiber-Agenten sind nur für spark da, nicht über den
  Host für die Programme (im C#-spark auch für sie).
* Tests: `DevicesTests` (7, mit 5 Bildern des Fensters), `DevicesServiceTests` (10, Dienst), `packages/devices` `DevicesTests` (2).

#### Stand F5: Restpunkte des Besitzers (22.12.2026)

Die Punkte aus der Antwort des Besitzers vom 22.12.2026 ([DECISIONS](DECISIONS.md), "Nachtrag 22.12.2026 (spark)"); die [Liste der Gleichheit](tools/spark-parity.md) hat
danach keine Zeile "teilweise" mehr (einzelne Zeilen bereitstellen ist gestrichen, die Repository-Ansicht bleibt ein Fenster).

* **Repository-Ansicht mit Werkzeugleiste** (`GitRepository.fire`): statt der Knöpfe eine `UI.Docking.ToolStrip` mit den Symbolen der Symbolschrift von spark - *Fetch*
  (Pfeil in die Ablage, **mit Text**: der Pfeil allein würde für Pull gehalten), *Pull* (Pfeil nach unten), *Push* (Pfeil nach oben), *Stash...* (Paket, **mit Text**: selten
  benutzt), *Refresh* -, dahinter die drei Filterfelder und die Zahl der Commits. Jedes Werkzeug hat einen Tooltip (Name und was es tut). Die Knöpfe der Frageleiste, des
  Banners (*Fortsetzen*, *Überspringen*, *Abbrechen*) und *Close* bleiben Knöpfe mit Text (sie sind Antworten, keine Werkzeuge).
* **Todo-Liste aus einer Markdown-Datei im Canvas** (`canvas.fire`, `OverviewSource.TickTask`, `spark.api` 1.11 `IEditorHost.WriteFile`): ein Klick auf das Kästchen
  einer Aufgabe in einem Container mit `src=*.md` schreibt **diese Datei** - offen, in Arbeit, erledigt, offen; blockiert wird offen, wie im Todo-Fenster; nur die Marke
  der Zeile, Zeilenenden bleiben. Der Canvas selbst ändert sich nicht (kein Schritt in seinem Rückgängig-Stapel; im C#-spark war es ebenfalls ein direktes Schreiben der
  Datei). Geschrieben wird über spark (`Workbench.WriteFileFor`): ein offenes Dokument der Datei folgt sofort (ohne ungespeicherte Änderung), eines **mit**
  ungespeicherten Änderungen steht im Weg (Statuszeile, wie im Todo-Fenster), das Todo-Fenster folgt. Ist die Datei nicht mehr so, wie sie gezeigt wird, wird nichts
  geschrieben und neu gelesen. Auch in der Vorschau und in einem nur lesbaren Canvas.
* **GPIO in der Simulation - die Ursache:** der simulierte Chip `sim` lebt **im Prozess des Programms** (die Natives von `gpio` in dessen VM); das Gerät `gpio:gpiosim`
  der Geräteliste ist der Port von `GpioDriver` für den Chip `sim` **im Treiber-Agenten von spark**, einem anderen Prozess mit einem eigenen Chip (ohne das installierte
  Paket gibt es das Gerät gar nicht). Zwischen beiden gab es keine Verbindung - kein fehlendes Refresh, und die Namen `sim` (Chip) und `gpiosim` (Port) sind nicht
  die Ursache. Dazu war `DeviceHost.Trace` in der VM in C leer, die Paketverfolgung sah also nie etwas von Geräten, die im Programm selbst leben.
  * **Behoben** ohne Änderung der Sprache und der ABI: das Programm **meldet** (`DeviceHost.Report` in `devices`, über `dev_write` mit dem reservierten Handle -2 des
    Geräte-Hosts; die VM wartet nicht auf die Antwort) die Pegel des simulierten Chips, sobald sich einer ändert (`Gpio.SimLink`: Pin geöffnet, gesetzt, geschlossen,
    `Gpio.Sim.Wire/Drive/...`; ein `Gpio.Port` meldet ein Schreiben mehrerer Leitungen einmal). spark (`DeviceService.Report`, `DeviceHostServer`) zeigt sie in der
    zweiten Zeile von `gpio:gpiosim` und als Pakete in der Paketverfolgung (`#` und die Pegel als Zahl); hat spark kein solches Gerät, steht für die Dauer des Programms
    ein Stellvertreter in der Liste (`ReportedDevice`), hat es eines, wird das eigene so lange nicht gelesen. `DeviceHost.Trace` meldet jetzt auf demselben Weg, also
    erscheinen auch I2C-, SPI- und USB-Geräte des Programms in der Paketverfolgung.
  * **Seit dem 23.12.2026** heißt auch das Gerät `sim` (`gpio:sim`).
  * **Grenzen:** nur Programme in der VM haben den Geräte-Host - der simulierte Chip eines nativ gebauten Programms wird nicht gezeigt; die Richtung spark -> Programm
    (einen Eingang aus der Geräteliste treiben) gibt es nicht; der Stellvertreter lässt sich nicht verbinden.
* **Kästchen der Pins** (`Devices.fire`, `DeviceView.DrawPins`): jedes Kästchen **8 breit** (12 hoch), ohne Lücke nebeneinander - 8 mal jede Skalierung in Achtelschritten
  (100 %, 125 %, 150 %, 175 %, 200 %) ist eine ganze Zahl Pixel, alle Kästchen sind also gleich breit (vorher: 5 breit mit 2 Abstand, bei 125 % wechselnd 6 und 7).
  Grau für 0, Weinrot für 1, je zwei Töne im Wechsel nach der Nummer des Pins (`DeviceView.PinColor`: Rot `#9A1B33`/`#C2334F`, Grau `#4A4A4A`/`#626262` im dunklen,
  `#C4C4C4`/`#A6A6A6` im hellen Theme); auf einer gewählten Zeile stehen sie auf einer Platte in der Farbe der Liste (die Auswahl ist selbst weinrot).
* **Geprüft** (Linux, headless): Dienste 278 von 278, `spark.api` 10 von 10, `devices` 2 von 2, `ui` 246 von 246, `ui.docking` 46 von 46, spark klassenweise (der ganze Lauf passt hier nicht in zwei Stunden): rot nur Bekanntes, das diese Änderung nicht berührt - die Bilder mit der Werkzeugleiste des Hauptfensters (`f5-overview`, `f5-overview-edit`, `f5-todo`, `git-panel`, `f4-blocks`, `test-explorer`: je 1153 Pixel, die Referenzen sind älter als die Run-Leiste vom 20.12.), `F4MeshTests.Picture`, `F3Tests` (6, Plugin mit tcc), `ExplorerMenuTests.MultiSelection`, `McpTests.EndToEnd` (doppelte Diagnose von serve); `forge conformance spark` 2 von 4 (`extensions`, `f1`: ebenso ohne diese Änderung), `ide` 61 von 64;
  Bilder `git-repository`, `devices-gpio`, `devices-gpio-chosen` bewusst neu erzeugt und angesehen, `devices-gpio-shades` neu. Neue Tests:
  `DevicesServiceTests.SimulatedGpioOfAProgram` (zuerst rot gegen die alte VM: 0 statt 204 Pakete), `OverviewTests.TickTaskOfAFile`,
  `F5OverviewTests.TickTasksOfAFile`; erweitert `DevicesTests.SecondLine` (Breite der Kästchen bei 100 bis 200 %, Farben), `GitRepoTests.GraphAndDetails`.
  Nicht geprüft: Windows, macOS, MSVC/tcc/Watcom für die Änderung an `vm_devhost.c`, echte Hardware.

#### Stand F5: schmaler Modus, Neues Projekt, Einstellungen (22.12.2026, "spark 2")

Die Wünsche des Besitzers vom 22.12.2026 ([DECISIONS](DECISIONS.md), "Nachtrag 22.12.2026 (spark 2)" und "(7)"); beschrieben in [spark](tools/spark.md).

* **Menü des schmalen Modus** (`MainWindow.fxml`, `Commands.fire`): *Neu* ist ein Untermenü mit allem, was *Datei > Neu* hat (die Dokumente, *Projekt...*,
  *Solution...*), *Hilfe* ein Untermenü mit den Zeilen des Hilfe-Menüs (auch denen der Erweiterungen). **Öffnen - gemessen:** vorher öffnete der schmale Modus eine
  `.fireproj`/`.firesln` als Textdokument und blieb schmal; jetzt wird sie als Projekt geöffnet (voller Modus, Solution Explorer), der Dateidialog bietet sie an.
* **Markdown-Editor im schmalen Modus** (`spark.api` 1.12: `ToolItem.Place`, `ChoiceIcons`, `IconOnly`; `Workbench.EditorPlaced`): die **Ansicht** bleibt in der
  Pille der Titelleiste; die **Werkzeuge des Canvas** (Auswählen bis Verbinden, Einbetten, Einpassen) stehen rechts in der Titelleiste **als Symbole**; die
  **Bearbeitungswerkzeuge** (Überschrift, Fett ... Linie, dazu Farbe, Füllung, Löschen) stehen wieder in einer **Leiste im Editor**. *Farbe* ist der Umriss eines
  Rechtecks in der gewählten Farbe, *Füllung* ein mit der gewählten Füllung gefülltes Rechteck; beide folgen der Wahl.
* **Neues Projekt** (`TemplateDialog`, `TwoLineList`): jede Zeile zweizeilig (Titel, Beschreibung) - Vorlagen und die Art (*Neue Solution*, *Zur Solution X
  hinzufügen*, *Projekt ohne Solution*); Vorlagen links mit der ganzen Beschreibung der gewählten darunter, rechts Name, Art, Speicherort und die Zeile mit den
  Dateien, die entstehen. Der Speicherort ist `<home>/spark/<Name>` und **folgt dem Namen**, bis der Benutzer selbst einen Ordner schreibt; das Projekt einer
  Solution liegt in einem Unterordner (`<Ordner>/<Name>/`). Neu dabei: *Neues Projekt...* bei offener Solution fügt das Projekt der Solution hinzu (vorher entstand
  daneben ein Projekt, das statt der Solution geöffnet wurde).
* **Einstellungen** (`SettingsDialog`, `SectionList`): links feste Überschriften der Kategorien (nicht wählbar), darunter eingerückt die wählbaren Bereiche - je
  Kategorie eine eigene Liste, genau ein Bereich ist gewählt. *Allgemein* ist dafür geteilt: *Anwendung* > *Allgemein*, *Editor*; *Werkzeuge* > *Boards*,
  *KI-Werkzeuge*; Seiten von Erweiterungen mit `Kategorie/Bereich` unter ihrer Kategorie, sonst unter *Erweiterungen*.
* **Geprüft** (Linux, headless, je Klasse): `SmallMenuTests` 3 von 3 (Bilder `small-menu-new`, `small-markdown-tools`), `DialogDesignTests` 3 von 3 (Bilder
  `new-project`, `new-file`, `settings-areas`), dazu `ServicesTests` 16, `F1Tests` 12, `AssistantTests` 8, `McpTests` 3, `TemplatesTests` 3, `ExplorerMenuTests` 16,
  `FrameTests` 14, `DialogCommandTests` 3, `ExtTests` 7, `ToolbarTests` 12, `MarkdownFormatTests` 5, `spark.api` 10 - alle grün; `F3Tests` 1 von 7 (wie vorher: ein
  Plugin lässt sich mit tcc nicht bauen). Nicht geprüft: Windows, macOS.

#### Stand F5: Assistent (14.12.2026)

spark in fire startet den Assistenten wie der C#-spark (`MainWindow.Assistant`, `AssistantNative`; [assistant](ai/assistant.md), [spark.md](tools/spark.md)):
`tools/spark/app/Assistant.fire` (`AssistantService`, `AssistantNative`).

* *Tools > Assistant* (abhakbar, Einstellung `spark.assistant`, startet mit spark), dazu der Schalter auf *Tools > Options > AI Tools* und die Seite des Assistenten
  im ersten Start (schreibt Figur und Modell in `assistant.json`, schon vorher da; danach wird die Wahl angewandt: `FirstStartDone`). Solange er an ist, läuft der
  MCP-Server (`spark.mcpServer || spark.assistant`). Strg+^ (`^`, `` ` ``, `²`) schickt `{"event":"poke"}`, das Schließen `{"event":"closing"}` (`McpService.Notify`:
  sofort, nicht erst im nächsten Zyklus).
* Das Programm: `Assistant/assistant.fire` neben spark (die Auslieferung kopiert es, `src/SparkFire.targets`), sonst neben forge, sonst
  `src/fire.Editor/Assistant/assistant.fire` eines Checkouts; `FIRE_ASSISTANT_SCRIPT` für die Tests. Nativ wie im C#-spark: `forge build --engine native` als Job
  von spark nach `assistant-native/` (GCC `-O0 -w` über eine eigene Konfiguration `assistant.native.json`, sonst Clang, sonst MSVC, nur TinyCC: die des Rechners),
  der Schlüssel (`assistant.key`: SHA-256 über Toolchain, Skript, die Pakete, die es - auch über andere Pakete und die `uses` ihrer Natives - benutzt, jeweils der Hash
  von `forge install-standard`, und forge mit Größe und Zeit; 90 ms in der VM) - ein neuer Schlüssel baut neu, ein gescheiterter Bau steht in `assistant.failed` und
  wird für denselben Schlüssel nicht wiederholt; der Assistent startet erst, wenn der Bau fertig ist, in der VM (`forge run`) nur ohne C-Compiler oder nach einem
  gescheiterten Bau; die Ausgabe sagt warum. `FIRE_ASSISTANT_ENGINE=vm` wie im C#-spark.
* **Einer für alle sparks** (`assistant.pid` neben den Verbindungsdateien): ein zweiter spark findet ihn laufend und startet keinen. **Besitz:** der Assistent ist
  bewusst *kein* `ProcessOptions.Owned`-Prozess des startenden spark - mit `FIRE_OWNER_PID` und dem `Process.KillOwned()` am Ende von `main.fire` endete er mit dem
  ersten spark, obwohl ein anderer ihn noch braucht. Seine Lebensader sind die sparks selbst: er endet von sich aus, wenn der letzte spark weg ist ("closing", die
  Datei `spark-mcp/<pid>.json` fehlt, oder der spark antwortet nicht mehr - abgestürzt oder getötet), und wenn er zwei Minuten lang nie einen spark gesehen hat
  (der spark, der ihn startete, war vorher weg). Ein spark, der schließt, wartet nur dann (höchstens 3 s, dabei pumpt er den MCP-Server) und beendet den Prozess,
  den er gestartet hat, wenn kein anderer spark offen ist; sonst lässt er ihn den anderen. Der native Bau ist dagegen ein Job von spark (owned: er endet mit spark).
* **Package `assistant`:** `Assistant.App.Run` war privat - das Skript übersetzte nicht mehr (TC012), auch im C#-spark; jetzt öffentlich. Der Ordner der
  Verbindungsdateien folgt `FIRE_MCP_FOLDER` wie spark. `Assistant.Probe` (nur für die Tests): `FIRE_ASSISTANT_TRACE` (eine Zeile je Ereignis) und
  `FIRE_ASSISTANT_FAKE_MODEL` (kein Modell; ein Stups fragt spark per MCP nach `spark_state` und antwortet damit).
* **Offen:** Windows und macOS ungeprüft (die Prozesse, `assistant.pid`, MSVC als Compiler des Baus; im VM-Fall endet beim Töten von forge die VM nur unter Linux mit,
  sonst erst, wenn sie selbst merkt, dass kein spark mehr da ist; ein getötetes `forge run` lässt seinen Ordner `fire-run-*` liegen); die Aufgabe "Assistent" des Installers (C#: Registry) gibt es in
  `setup-fire.iss` nicht (der erste Start fragt). Der Download des Modells ist nur gegen einen lokalen HTTP-Server geprüft (kein echtes HTTPS, kein Spiegel);
  der Speicher unter Windows (PowerShell) und macOS (`sysctl`) ungeprüft, SIMD unter Windows nur aus der Architektur.
* **Katalog und Download im ersten Start** (C#: `ModelCatalog`, `ModelDownload`, `MachineInfo`): die Seite des Assistenten zeigt den Katalog aus der Quelle von
  `ai.models` (`tools/spark/services/75_models.fire`: `ModelCatalog`, `ModelInfo`, `MachineInfo`; wie im C#-spark aus dem Quelltext gelesen) mit Größe, Lizenz,
  dem Speicher, den es braucht, und was schon da ist (auch ein halber `.part`); gewählt ist das Modell aus `assistant.json`, sonst ein geladenes, sonst das
  empfohlene; was der Rechner nicht trägt (Arbeitsspeicher, wie C#: kein VRAM, das Modell läuft auf dem Prozessor), ist nicht wählbar; "Kein Modell jetzt" lässt
  es dem ersten Stups. *Finish* hängt an die Vorbereitung zwei Schritte (Jobs, `ISetupHooks` in `Prepare.fire`, `ModelSetup.fire`): den Download (ein eigenes
  Programm `model-download.fire` neben den Verbindungsdateien über `Http.Download`: Fortschritt, Cancel, Retry setzt am `.part` fort - Range/If-Range -, drei
  Versuche bei Netzfehlern, SHA-256 geprüft, eine falsche Datei wird gelöscht; Ordner `FIRE_MODELS`, sonst `fire/models` der Anwendungsdaten, wo der Assistent
  sucht) und den nativen Bau des Assistenten (derselbe wie beim Start, `AssistantNative`); ein gescheiterter Bau zeigt die Meldungen von forge, *Continue anyway*
  lässt ihn in der VM. Das Schließen des Fensters während eines Schritts fragt. Eine Seite in *Options* gibt es nicht (C# hatte keine: *Help > Setup Wizard*).
* **Früher Stups:** der Assistent hört den Strom der Ereignisse (MCP `GET`), bevor er sich anmeldet und den spark in seine Liste nimmt
  (`packages/assistant/20_brain.fire`); einen Stups, bevor der Assistent überhaupt eine Sitzung hat, hält spark bis zu zwei Minuten (`AssistantService.PokeDue`).
* Tests: `AssistantTests` (6: Menü an - Prozess, pid, verbunden, Strg+^ und die Antwort über MCP, aus - closing, Ende, Datei weg; ein Assistent für zwei sparks mit
  einem zweiten spark als eigenem Prozess, der erste schließt - er bleibt, der letzte schließt - er endet; *Options > AI Tools* und der Neustart mit der Einstellung;
  der native Bau eines kleinen Programms - bauen und starten, das Binary beim nächsten Start, neu nach einer Änderung, ein gescheiterter Bau; die Pakete des
  Schlüssels; dazu `EarlyPoke`: ein Stups vor und gleich nach dem Verbinden wird gehört), `FirstStartModelTests` (5, gegen einen lokalen HTTP-Server mit einem
  kleinen Modell: der Katalog mit erzwungenem Speicher, der Download mit Fortschritt und `assistant.json`, falsche SHA-256 - Fehler und Retry, Cancel und Fortsetzen
  mit Range, der Bau des Assistenten - gelungen, gescheitert und *Continue anyway*), `ModelCatalogTests` (3, services), `ServicesTests` (der erste Start schaltet
  ihn an, die Wahl des Modells), `MenuTipTests`.

### Fest eingeplant, später

| Was | Phase |
|---|---|
| Erweiterungen als eigener Prozess (Art C, JSON über stdio, Ansicht über die Host-Anzeige) | F5 |
| Dialoge des Betriebssystems als Option | F5 |
| Barrierefreiheit: eigener Plan (UIA, AT-SPI, NSAccessibility für `ui`) | Plan in F2, Umsetzung nach F6 |
| Chinesisch (Übersetzung und Schriften) | F4 |
| libgit2 als Alternative zum Prozess `git` | nach F6, nur bei Bedarf |
| Neugliederung von Menüs und Symbolleisten (Vorgabe des Benutzers) | F1, sobald festgelegt |
| Schrift: Shaping mit Umordnung (indische Schriften, Khmer, Myanmar), explizite Bidi-Einbettungen und Isolates | F4 (mit Chinesisch und der Übersetzung) |
| Schrift: farbige Emoji (COLR, CBDT/sbix), variable Schriften (CFF2, gvar) | F5 |

## Offen: spätere Punkte (Stand 14.12.2026)

Vom Benutzer bestätigte Punkte, die nach dem heutigen Stand von spark in fire folgen (Grundlage: [spark-parity.md](tools/spark-parity.md)); je Punkt eine Zeile, was fehlt und warum.

**In Arbeit** (ein anderer Agent baut sie jetzt; die Liste soll vollständig sein):

| Punkt | Inhalt |
|---|---|
| Git: Repository-Ansicht | Graph der Commits, Rebase, Merge, Cherry-pick, Revert, Reset, Tags (die Zeile *Git > Repository* ist noch NotYet) |
| Git: Buchstaben im Explorer | der Zustand einer Datei (geändert, neu, ...) als Buchstabe im Solution Explorer, wie in der Liste des Git-Fensters |
| Git: Zweig in der Statuszeile | der Name des Zweigs in der Statuszeile, ein Klick öffnet den Dialog der Zweige |
| Git: Knöpfe in jeder Zeile | Stage, Unstage, Discard als Knopf in der Zeile statt nur Leiste und Kontextmenü |
| Git: Name und Adresse des Commits | ein Dialog für die Identität (`user.name`, `user.email`); heute sagt eine Meldung die zwei Befehle |
| Git: Strg+Eingabe im Nachrichtenfeld | Strg+Eingabe im Feld der Commit-Nachricht bestätigt den Commit (`UI.TextArea` braucht dafür einen Tastenhaken) |

**Später** (noch nicht begonnen):

| Punkt | Inhalt |
|---|---|
| Git: einzelne Zeilen bereitstellen | Zeilen oder Blöcke eines Diffs bereitstellen und zurücknehmen (der Benutzer, 22.12.2026: "Zeilen bereitstellen brauchen wir erstmal nicht") |
| Gemeinsame Toolbox | eine Toolbox für alle Editoren, die Erweiterungen über die API (`spark.api`) mit ihren Einträgen füllen, statt je Erweiterung eines eigenen Panels "Toolbox" (heute: Markup-Designer und Schaltplan je eins; der Benutzer, 14.12.2026: "erst später") |
| MCP: Keep-alive | `Mcp.HttpHost` schließt die Verbindung nach jeder Anfrage (`Connection: close`); Keep-alive als Optimierung (der Benutzer, 14.12.2026: "sollten wir einplanen, aber hat Zeit") |
| Warnungen abschalten | `#nowarn` im Skript und eine Liste im Projekt (z. B. `"noWarn": ["E6004"]` in den Einstellungen), allgemein für alle Warnungen von forge, nicht nur E6004 (der Benutzer, 14.12.2026: "Sollten wir in die Roadmap aufnehmen. #nowarn im Script + im Projekt") |
| Dokument formatieren | *Edit > Format Document* / *Format Selection* (Code- und fxml-Editor, auch im Kontextmenü): forge hat noch keinen Formatierer - ein Formatierer in forge (Einrückung, Abstände, Klammern nach festen Regeln, die Kommentare bleiben), über `forge serve` als Anfrage für Dokument und Auswahl, ein Schritt Rückgängig; für fxml die Einrückung der Elemente und Attribute (der Benutzer, 19.12.2026: in die Roadmap aufnehmen) |
| Bis Cursor ausführen | *Debug > Run to Cursor* (auch im Kontextmenü des Code-Editors, Strg+F10): ein einmaliger Haltepunkt an der Zeile des Carets, dann Fortsetzen; der Debugger hat den Befehl noch nicht (das Debug-Protokoll braucht dafür nur einen Haltepunkt, der nach dem ersten Treffer wieder entfernt wird), VM, nativ und über die serielle Leitung gleich (der Benutzer, 19.12.2026: in die Roadmap aufnehmen) |
| Publish-Skripte | Ein Skript, das nur beim Publish läuft: im Unterordner `publish` des Projekts (beim Bauen des Projekts selbst ausgeschlossen), erwartet wird `publish.fire`, der Name ist im Projekt änderbar. Offen: wie das Skript das Projekt selbst baut (eine API von forge im Skript, etwa ein Aufruf, der den normalen Build mit den Einstellungen des Projekts ausführt und den Ausgabeordner liefert); dazu ein Standard-Template, das unverändert ganz normal das Projekt baut (der Benutzer, 20.12.2026: "Erweiterung Publish nur schonmal festhalten - Es sollen publish-scripts ausgeführt werden können. Allerdings nur im publish. Ich würde die scripts vielleicht in einem Unterordner "publish" lagern, da wir sie beim bau des projekts selbst natürlich exkludieren. Dort wird eine "publish.fire" erwartet. Der Name kann im Projekt geändert werden. Die Frage ist, wie man den Build des Projekts selbst vom script aus macht. Da brauchen wir dann auch definitiv ein gutes standardtemplate, das (so wie es ist) ganz normal das Projekt baut.") |
| ESP-SDKs in einem Pfad mit Leerzeichen | noch zu prüfen (auf einem Windows-Rechner mit Board, hier nicht möglich): ob ESP-IDF 5.x aus einem Pfad mit Leerzeichen (z. B. `C:\Program Files\...`) dauerhaft läuft - spark warnt dort nur weich (Espressif empfiehlt keine Leerzeichen); ob die Python des Assistenten in `Toolchains\python` (ebenfalls unter `C:\Program Files`) für die Umgebung des ESP8266_RTOS_SDK genügt oder auch dorthin soll, wo kein Leerzeichen ist (Besitzer, 18.12.2026: Python und Espressif-Werkzeuge bleiben vorerst, wo sie sind) |

**Erledigt** (aus dieser Liste): Entwurfsvorschau - `Strg+Umschalt+V` (*Toggle Markdown / Design Preview*) im Markup-Editor blendet die Entwurfsansicht aus und wieder ein wie der Knopf *Design view* des C#-spark (Text und Entwurf bzw. Entwurf allein -> Text -> zurück in dieselbe Ansicht; 14.12.2026, Test `HelpMenuTests.ToggleDesign`); Assistent (14.12.2026, siehe *Stand F5: Assistent*); Geräte - der Dienst, das Fenster *Devices*, die Zeilen des Menüs, das Terminal, die Paketaufzeichnung, der Geräte-Host, die Treiber der installierten Pakete (*Reload Package Drivers*), das Standardgerät je Projekt (14.12.2026, siehe
*Stand F5: Geräte*); MCP-Server (14.12.2026, siehe *Stand F5: MCP-Server*); Test Explorer - eine Zeile je Parametersatz, Text ungespeicherter Dokumente, Detailbereich, gleicher Klassenname in zwei Projekten (14.12.2026, siehe *Stand F5: Test Explorer, die offenen Punkte*).

**Erledigt (19.12.2026): Dokumente anheften, Panels automatisch ausblenden, Arbeitsbereich wiederherstellen.** Angeheftete Dokumente (`UI.TabControl.AllowPin`,
`TabItem.IsPinned`; Nadel auf dem Reiter, Kontextmenü des Reiters, *File > Pin / Unpin Document*) stehen vorn in ihrer Gruppe und bleiben bei *Close others* und
*Close all but pinned* offen. Angedockte Panels lassen sich an ihren Rand ausblenden (`ToolWindow.AutoHide`, `DockManager.AutoHideTool`/`PinTool`; Nadel in der
Titelleiste, Streifen am Rand, Ausfahren beim Zeigen oder Klicken, Einfahren beim Verlassen bzw. Fokuswechsel; Teil von `spark.layout`; *Reset Layout* dockt sie wieder an).
Je Arbeitsbereich (Lösung oder Projekt) speichert spark offene Dokumente (Gruppen, Reihenfolge, sichtbares und aktives, angeheftet, Caret, erste Zeile), die Aufteilung der Gruppen
und das Layout der Panels in den Einstellungen unter `spark.workspaces` (höchstens 20, wie `spark.debugState`) und stellt sie beim Öffnen wieder her; fehlende Dateien
werden mit einer Zeile im Output-Panel übergangen (`tools/spark/app/Workspace.fire`, [spark.md](tools/spark.md#the-workspace-is-restored), [docking](ui/docking.md#auto-hide)).
