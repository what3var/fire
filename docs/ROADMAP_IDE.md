# Roadmap: die IDE spark

**spark ist ein fire-Programm** (`tools/spark`), nativ gebaut mit forge, mit den Packages `ui`, `ui.docking`, `ui.code`, `ui.host`, `markdown` und `dialogs`. Alle
Phasen F0 bis F6 sind erledigt; im Repository steckt kein .NET mehr. Diese Seite hält die Architektur, die Entscheidungen des Besitzers und **was offen ist**
([unten](#offen)). Die Bedienung steht in [spark.md](tools/spark.md), die Schnittstelle der Erweiterungen in [API.md](spark/API.md), die Dienste in
[SERVICES.md](spark/SERVICES.md). Kommentare im Code nennen die Phasen, die Entscheidungen (E1-E14) und die Leitlinien (I1-I5) dieser Seite.

## Leitlinien

* **I1. spark ist ein natives Programm** mit linkage `shared`, damit es Plugins laden kann ([18-native-code.md](language/18-native-code.md#fire-plugins)). Seine Tests laufen in der
  VM und nativ.
* **I2. Sprachdienste über `forge serve` als Prozess**, Bauen und Testen über die Befehlszeile (`--report json`), Debuggen über das Debug-Protokoll, ember als Prozess.
  Ein Absturz von forge oder des Programms reißt spark nicht mit, und spark muss forge nicht enthalten.
* **I3. Der Code-Editor ist ein allgemeines Control** (`ui.code`): er weiß nichts von fire oder forge, eine Sprache liefert ihm Farben, Faltung, Vervollständigung und Diagnosen.
* **I4. Syntaxfarben im eigenen Prozess, alles Semantische über serve:** ein Tastendruck darf nicht auf einen Prozess warten. Der Lexer arbeitet zeilenweise inkrementell.
* **I5. Eine Wahrheit je Sache:** Projekte und Pläne rechnet forge (`forge plan --json`), Generatoren laufen in forge, spark schreibt nur die Projektdateien. Das Modell eines Editors
  gehört dem Editor; liest forge dasselbe Format, prüft ein Test beide gegen dieselben Dateien.

## Das Erweiterungsmodell

Jede Erweiterung - eingebaut oder von Dritten - ist ein Package (oder eine Bibliothek) mit einem Eintrag `spark` in der Projektdatei. Einzelheiten: [API.md](spark/API.md).

| Art | Wie | Wofür | Kosten |
|---|---|---|---|
| **A: fire-Plugin im Prozess** (der Normalfall) | Klassen gegen die Schnittstellenbibliothek `spark.api`, gebaut mit `--linkage plugin --host <spark>`, geladen mit `Library.Load` | Editoren, Panels, Befehle, Sprachen, Einstellungen | schnell, teilt Oberfläche und Werte; ein Fehler in C-Natives trifft spark |
| **B: nur Beschreibung** | der Eintrag `spark` ohne Code: Dateitypen, Symbole, Vorlagen, ein Generator, der in forge läuft, Snippets | einfache Erweiterungen, Vorlagen, Dateizuordnungen | nichts |
| **C: eigener Prozess** | ein Programm (fire oder beliebig), das ein JSON-Protokoll über stdio spricht (die Form von `forge serve`); eine Ansicht kommt über die Host-Anzeige (`FIRE_DISPLAY_SHM`, wie heute die Entwurfsansicht und der Schaltplan) | andere Sprachen (ein Sprachserver), Ansichten, die abstürzen dürfen, Werkzeuge mit eigenen Natives | ein Prozess, Bilder über gemeinsamen Speicher |

A und C haben dieselbe Schnittstelle (die Methoden von `spark.api`). A und B sind gebaut, C ist [offen](#offen).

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

* spark liest die Beschreibungen beim Start, **ohne Code zu laden**; ein Plugin wird erst geladen, wenn es gebraucht wird.
* **Gebaut** wird ein Plugin auf der Maschine aus seinen Quellen, in einen Cache mit einem Schlüssel aus den Quellen, `spark.api` und spark selbst. Ein Bau, der scheiterte, wird für denselben
  Schlüssel nicht wiederholt.
* Gesucht wird in `FIRE_SPARK_EXTENSIONS`, im Ordner `extensions` von spark und in `ext/` der Installation.

### Generatoren und der Build

forge besitzt die Generatoren: jeder Build, auch ohne spark, erzeugt dasselbe, und spark fragt forge (`forge generate`, serve). Ein Generator eines Packages ist eine Klasse mit
`Forge.IGenerator`, die forge einmal zu Bytecode übersetzt und in einer Sandbox als Kindprozess ausführt - nicht im Prozess, damit einer, der hängt oder abstürzt, forge und serve nicht
mitnimmt. Er darf kein Netz, keine Dateien außer seiner Eingabe und dem Kontext und keinen Zustand zwischen Läufen haben. Die eingebauten Generatoren sind C. Alles Weitere:
[GENERATORS.md](spec/GENERATORS.md).

### Die eingebauten Editoren sind Erweiterungen

Damit die Schnittstelle reicht, sind die eingebauten Editoren gegen `spark.api` geschrieben, jeder als eigenes Package unter `tools/spark/ext/`: `spark.markdown`, `spark.markup`,
`spark.circuit`, `spark.simulation`, `spark.datamodel`, `spark.blocks`, `spark.mesh`, `spark.pixel`, `spark.image`, `spark.hex`, `spark.stats`, `spark.profile`, `spark.packets`. Sie sind statisch
mitgebaut. Git, Notizen, Tests, Geräte und die Paketverwaltung gehören zum Rahmen (`tools/spark/app`): sie brauchen ihn (Speichern, Explorer, Dialoge, Menü).

### Versionen und Isolation

* Ein Plugin, das gegen eine andere `spark.api` gebaut ist, wird **neu gebaut**, nicht über Versionen kompatibel gehalten. Innerhalb der Hauptversion `"api": "1"` kommt nur hinzu.
* **Kein Zustand in statischen Feldern** einer Erweiterung außer Caches. Eine geänderte Fassung lässt sich nicht in denselben Prozess laden: sie wird beim nächsten Start aktiv.
* Eine fire-Ausnahme einer Erweiterung fängt der Rahmen, das Dokument bleibt. Ein Absturz in C beendet spark - dafür gibt es das Journal der ungesicherten Texte.
* Die Oberfläche hat einen Thread; andere Threads geben ihr etwas über `host.Post`.

## Phasen

### Phase F0 - Steuerelemente und Dienste (parallel, vor allem anderen)

Gebaut: `ui.code`, die Controls einer IDE ([workbench](ui/workbench.md), [docking](ui/docking.md)), `markdown`, der Dateibeobachter, `ui.host`, `forge plan|templates|new|generate`,
[i18n](i18n/README.md), erhöht starten (`Process.RunElevated`).

#### Stand F0, Spur 5: Textrendering (29.11.2026)

Gebaut, beschrieben in [fonts.md](graphics/fonts.md#text-quality). **Warum ein eigener Autohinter und nicht der Bytecode der Schriften:** ein Interpreter der TrueType-Instruktionen ist groß,
viele Schriften haben keine oder schlechte Instruktionen (CJK fast immer keine), und was er am besten kann - Stämme waagrecht auf Pixel - ändert die Breiten, was Text an
Subpixel-Positionen nicht will. Eine Seite Code (80 x 50 Zeichen) wird in 1,0 ms gezeichnet und in 0,13 ms gemessen.

### Phase F1 - Editor (F-M1: man kann fire in spark schreiben)

Gebaut: Rahmen, `spark.api`, Editor mit serve, Explorer, Einstellungen, Ausführen in der VM ([spark.md](tools/spark.md)).

### Phase F2 - Bauen, Debuggen, Testen (F-M2)

Gebaut: Build und Publish, der Debugger für VM und nativ, Remote-Debug über eine serielle Leitung ([Protokoll](spec/NATIVE_DEBUG_PROTOCOL.md)), der Test Explorer.

### Phase F3 - Erweiterungen laden (F-M3)

Gebaut: Plugins, ihr Cache, die Seite *Extensions*, die kleinen Ansichten ([API.md](spark/API.md)).

### Phase F4 - Designer (F-M4)

Gebaut: [Markup](tools/spark.md#the-markup-designer), [Datenmodell](data/designer.md), Schaltplan, Blöcke, Mesh.

#### Stand F4: das Markup-Schema und der UI-Code (12.12.2026)

Das Schema ist aus dem annotierten Code abgeleitet, eine Tabelle von Hand gibt es nicht: [ROADMAP_FXML.md](ROADMAP_FXML.md).

### Phase F5 - Werkzeuge (F-M5)

Gebaut: [Git](tools/git.md), [Notizen, Todo, Übersicht](tools/notes.md), Paketverwaltung, Geräte, Vorlagen und Beispiele, der [MCP-Server](tools/spark-mcp.md), der
[Assistent](ai/assistant.md).

#### Stand F5: Notizen, Todo, Beispiele

Format und Bedienung: [notes.md](tools/notes.md).

#### Stand F5: Geräte

Bedienung und Regeln: [spark.md](tools/spark.md#devices-spark-in-fire). Das Standardgerät ist global, ein Projekt kann es überschreiben (`settings.defaultDevice`; Vorgabe des Benutzers:
"Überschreiben (im Projekt speichern)").

#### Stand F5: Assistent

**Einer für alle sparks** (`assistant.pid`): er ist bewusst kein `ProcessOptions.Owned`-Prozess des startenden spark - sonst endete er mit dem ersten spark, obwohl ein anderer ihn noch
braucht. Er endet von sich aus, wenn der letzte spark weg ist.

#### Stand F5: Restpunkte des Besitzers (22.12.2026)

Gebaut: die Repository-Ansicht mit Werkzeugleiste, das Abhaken einer Todo-Liste im Canvas, der simulierte GPIO-Chip eines Programms in der Geräteliste. **Warum er gemeldet werden muss:** der
Chip `sim` lebt im Prozess des Programms, das Gerät der Liste im Treiber-Agenten von spark, einem anderen Prozess mit einem eigenen Chip - das Programm meldet die Pegel
(`DeviceHost.Report`). Grenzen: [offen](#offen), *Geräte*.

#### Stand F5: schmaler Modus, Neues Projekt, Einstellungen (22.12.2026, "spark 2")

Gebaut, beschrieben in [spark.md](tools/spark.md).

### Phase F6 - Ablösung (F-M6: kein .NET mehr)

Erledigt am 22.12.2026 (der Besitzer: "Das C#-spark können wir in dem zug dann entfernen."): `src/`, `fire.sln` und alles, was .NET brauchte, sind entfernt. Gebaut wird mit `build.bat`
(Windows), `make` (Linux, macOS) oder `native/forge/package-dist.sh`, der Installer ist `setup-fire.iss` ([BUILDING.md](BUILDING.md)). Die Prüfungen von spark sind die fire-Tests und die
Suiten `ide` und `spark` von `forge conformance` ([testing.md](tools/testing.md#the-tests-of-spark)).

## Offene Entscheidungen

Keine: E1 bis E14 sind entschieden, die Antworten stehen im nächsten Abschnitt.

## Entschieden (29.11.2026, mit dem Benutzer)

* **E1** nativ, mit linkage `shared` (Plugins). **spark läuft nicht in der VM** - auch nicht als Rückfall; die VM bleibt für Programme, Vorschauen und Tests.
* **E2** `forge serve` und die Befehlszeile bleiben eigene Prozesse - die Kapselung ist gewollt.
* **E3** `ui.code` als allgemeines Package. Zusätzlich: das normale `UI.TextArea` bekommt den besseren Puffer (Piece Table, Zeilenindex), und das
  **Textrendering von `ui` wird allgemein verbessert** (Hinting, Shaping/Kerning, Rückfallschriften, Subpixel/Gamma) - eine eigene Spur in F0.
* **E4** Ein **Single-Document-Modus** - mit einer einzelnen Datei gestartet lädt spark nur das Nötigste an Leisten und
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

**Die Richtung der Gestaltung** (Benutzer, nach seinen Entwürfen für den Assistenten und den Willkommen-Dialog): so soll ganz spark-fire werden -
große, klare Kacheln (Symbol und Beschriftung mittig), ein Kopfband in der Akzentfarbe (bzw. grau beim Willkommen-Dialog) mit großem Titel,
großzügige Abstände, wenige, deutlich getrennte Knöpfe (Überspringen links, Zurück/Weiter rechts). Neue Dialoge und Seiten folgen dem; die
älteren (Optionen, Projekteigenschaften, Neue Datei, Toolchains, die Paketverwaltung) werden nach und nach darauf umgestellt.

## Offen

### Vom Benutzer bestätigt, später

| Punkt | Inhalt |
|---|---|
| Gemeinsame Toolbox | eine Toolbox für alle Editoren, die Erweiterungen über `spark.api` mit ihren Einträgen füllen, statt je Erweiterung eines eigenen Panels (heute: Markup-Designer und Schaltplan je eins; der Benutzer, 14.12.2026: "erst später") |
| MCP: Keep-alive | `Mcp.HttpHost` schließt die Verbindung nach jeder Anfrage (`Connection: close`); Keep-alive als Optimierung (der Benutzer, 14.12.2026: "sollten wir einplanen, aber hat Zeit") |
| Publish-Skripte | **Freigegeben, Stufen 1 bis 7 gebaut (Build-Actions, `forge migrate`, Ordner `out/`, `obj/`, `pub/`, die Actions in spark, `tag` und das Publish einer Solution, der Rahmen der Skripte in der VM, die Skripte in forge mit dem Package `automation`, Templates und Vertrauen, die Frage danach in spark mit der Liste in den Optionen, Geheimnissen und dem Debuggen der Skripte): [AUTOMATION.md](spec/AUTOMATION.md)** (Build- und Publish-Skripte unter `automation/`, Build-Actions, Installer; nach dem Konzept des Besitzers vom 27.12.2026, das den Unterordner `publish` ersetzt). Vorher festgehalten: Ein Skript, das nur beim Publish läuft: im Unterordner `publish` des Projekts (beim Bauen des Projekts selbst ausgeschlossen), erwartet wird `publish.fire`, der Name ist im Projekt änderbar. Offen: wie das Skript das Projekt selbst baut (eine API von forge im Skript, etwa ein Aufruf, der den normalen Build mit den Einstellungen des Projekts ausführt und den Ausgabeordner liefert); dazu ein Standard-Template, das unverändert ganz normal das Projekt baut (der Benutzer, 20.12.2026: "Erweiterung Publish nur schonmal festhalten - Es sollen publish-scripts ausgeführt werden können. Allerdings nur im publish. Ich würde die scripts vielleicht in einem Unterordner "publish" lagern, da wir sie beim bau des projekts selbst natürlich exkludieren. Dort wird eine "publish.fire" erwartet. Der Name kann im Projekt geändert werden. Die Frage ist, wie man den Build des Projekts selbst vom script aus macht. Da brauchen wir dann auch definitiv ein gutes standardtemplate, das (so wie es ist) ganz normal das Projekt baut.") |
| ESP-SDKs in einem Pfad mit Leerzeichen | noch zu prüfen (auf einem Windows-Rechner mit Board, hier nicht möglich): ob ESP-IDF 5.x aus einem Pfad mit Leerzeichen (z. B. `C:\Program Files\...`) dauerhaft läuft - spark warnt dort nur weich (Espressif empfiehlt keine Leerzeichen); ob die Python des Assistenten in `Toolchains\python` (ebenfalls unter `C:\Program Files`) für die Umgebung des ESP8266_RTOS_SDK genügt oder auch dorthin soll, wo kein Leerzeichen ist (Besitzer, 18.12.2026: Python und Espressif-Werkzeuge bleiben vorerst, wo sie sind) |
| Git: einzelne Zeilen bereitstellen | Zeilen oder Blöcke eines Diffs bereitstellen und zurücknehmen (der Benutzer, 22.12.2026: "Zeilen bereitstellen brauchen wir erstmal nicht") |

### Fest eingeplant, später

| Was | Bemerkung |
|---|---|
| Erweiterungen als eigener Prozess (Art C) | JSON über stdio, Ansicht über die Host-Anzeige |
| Dialoge des Betriebssystems als Option | E10 |
| Barrierefreiheit | eigener Plan (UIA, AT-SPI, NSAccessibility für `ui`); heute sieht ein Bildschirmleser spark nicht |
| Chinesisch | Formate, Pluralregel und Rückfallschriften gibt es, die Übersetzung nicht |
| libgit2 als Alternative zum Prozess `git` | nur bei Bedarf; das Fenster kennt nur die Schnittstelle `IGit` |
| Neugliederung von Menüs und Symbolleisten | sobald der Benutzer sie festlegt |
| Schrift: Shaping mit Umordnung (indische Schriften, Khmer, Myanmar), explizite Bidi-Einbettungen und Isolates | |
| Schrift: farbige Emoji (COLR, CBDT/sbix), variable Schriften (CFF2, gvar), der Cursor mitten in einer Ligatur | |

### Erweiterungen

* Erweiterungen aus Packages, die ember installiert hat, und aus den Bibliotheken der offenen Solution werden nicht gesucht - nur die Ordner oben.
* Panels von Erweiterungen stehen nicht im gespeicherten Layout; `newFiles` stehen nicht in den Menüs; das `when` eines Befehls wird nicht ausgewertet (das eines Panels schon).
* Ein Plugin, dessen Package-Natives spark nicht hat, lädt nicht. Ob spark die Natives aller Standard-Packages mitbringen soll, ist eine Frage der Größe.
* `new Resource("...")` im Code eines Plugins gibt die Ressource des Programms, nicht die des Plugins (VM und nativ): spark liest die Texte eines Plugins deshalb aus seinem Ordner. Ein
  Fehler von forge.
* `Library.Load` ist unter Windows und macOS nur übersetzt, nicht gelaufen.

### Editoren

* **Pixel:** keine Auswahl, keine Ebenen; eine `.gif` wird als PNG geschrieben.
* **Blöcke:** keine Auswahl (kopieren, einfügen, Kasten füllen), keine Zeitleiste (die Schlüssel einer Animation sind Zeilen der Eigenschaften), die 3D-Ansicht zeichnet kleine Modelle klein.
* **Mesh:** eine gedrehte Ansicht statt vier; wählt nur Flächen, keine Ecken und Kanten; kein Zeichnen von Flächen, Zusammenführen, Verschweißen, Teilen, Kopieren.
* **Hex:** *Gehe zu* hat kein eigenes Feld (es geht über *Gehe zu Zeile*).
* **Übersicht (`.xmd`):** ein neuer Container öffnet sein Textfeld nicht von selbst; `src="….xmd"` zeigt die Seite, keine eigene Fläche; eine geänderte Datei hinter `src=` zeigt sich erst beim
  nächsten Layout; die Höhe eines Containers wird mit Schrift 13 gemessen, Umbrüche weichen beim Zoom leicht ab.
* **Markup-Designer:** in [ROADMAP_FXML.md](ROADMAP_FXML.md#open).
* **Generatoren** im Texteditor: keine Vorschau neben dem Text, nur *Ansicht > Erzeugte Ausgabe*.

### Refactoring: Umbenennen und Verschieben

Gebaut ([FORGE_SERVE.md](spec/FORGE_SERVE.md) "Refactoring", [spark.md](tools/spark.md#rename-and-move)). Grenzen:

* Eine Datei mit `#include`-Zeilen (oder von einer anderen eingebunden) wird beim Mitverschieben abgelehnt; die relativen Pfade werden nicht umgeschrieben.
* `p.Name` in `$"..."` (Empfänger nicht `this`) und die Namen in `$"..."` beim Verschieben sind nur Hinweise; Bindings nur bei ableitbarem DataContext (`ElementName=`, `<DataTemplate>`: Hinweis).
* Ein Ordner gehört nur dann eindeutig zu einem Namespace, wenn eine Codedatei direkt darin genau `defaultNamespace + Ordner` deklariert.
* Lose Dateien: nur Token-Gleichheit, ein Vorschlag, kein Beweis. Im Pfad-Bereich starten keine Generatoren (erzeugte Dateien fehlen dort).

### Git

* Ein Wechsel des Zweigs mit nicht committeten Änderungen zeigt die Weigerung von git (kein Stash-und-mitnehmen); Tags werden nur nach `origin` gepusht; ein interaktiver Rebase und ein
  erzwungener Push fehlen.

### Geräte

* Der simulierte GPIO-Chip eines **nativ** gebauten Programms wird nur unter dem Debugger gezeigt (nur Programme in der VM haben den Geräte-Host); einen Eingang treibt eine [Simulation](tools/spark.md#the-pins-of-a-program), nicht die Geräteliste selbst.
* Die Geräte der Treiber aus Packages sind nur für spark da, nicht über den Host für die Programme.

### Debuggen

* `win16` hat keinen Transport; ein Upload zum alten PC fehlt (spark kopiert nichts); `Devices.SerialPort` kann RTS/DTR nicht setzen (Reset des Boards); `Sleep` auf DOS fragt die Leitung nicht ab;
  Programme mit fire-Threads unter dem COM-Transport; die Verbindung über TCP (die Liste ist vorbereitet: `RemoteConnection.Kind`).

### Oberfläche

* DPI je Monitor für eigene Fenster; Andocken durch Ziehen unter Wayland (dort bewegt der Desktop das Fenster, angedockt wird mit Knopf oder Doppelklick).
* Die Bitmap-Schrift (CP437) hat weder die polnischen Buchstaben noch Kyrillisch und zeigt `?`; sie ist nur da, wo es keine Schrift gibt (Tests ohne Fenster, Boards).
* `HostView` ist bei einer Skalierung ungleich 1 nicht geprüft.
* Assistent: der Installer (`setup-fire.iss`) hat keine Aufgabe dafür, der erste Start fragt.

### Nicht geprüft

* **Windows** und **macOS** im Ganzen von Hand: `build.bat`, `setup-fire.iss`, Dateitypen (Symbole, Doppelklick), Geräte, MCP-Server, Assistent (Prozesse, der Speicher des Rechners, MSVC als
  Compiler), Git, CPU und Speicher im Laufzeit-Panel, `kqueue`.
* **IME** mit echten Eingabemethoden (Windows IMM, ibus/fcitx, macOS); echte Boards, echte serielle Leitungen, echte alte PCs.
* Der Download eines Modells über echtes HTTPS (geprüft ist ein lokaler HTTP-Server).
* Prüfungen des früheren C#-Testprogramms ohne Gegenstück in fire: die Liste steht in [DECISIONS.md](DECISIONS.md), der Besitzer entscheidet.

## Risiken

* **Besitz in einem großen, lange laufenden Programm:** eine `DestroyedException` mitten in einer Sitzung, ein Feld, das bei jedem Neuaufbau neu belegt und nie zerstört wird, Lambdas, die
  Kopien halten. Gegenmittel: strenge Prüfung im Projekt von spark, der Rahmen fängt Ausnahmen je Ereignis; ein Dauertest (eine Stunde tippen, bauen, öffnen und schließen) fehlt.
* **Der Editor** muss Tastendrücke in großen Dateien unter einer Bildzeit halten: keine Objekte je Zeichen.
* **Plugins in einem nativen Wirt:** linkage `shared`; MSVC ist für Plugins ungeprüft.
