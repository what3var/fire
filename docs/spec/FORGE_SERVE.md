# `forge serve` - das Protokoll der Sprachdienste

Status: **Phase C Schritt 6** aus [ROADMAP_C_PORT.md](../ROADMAP_C_PORT.md#phase-c---das-frontend-in-c) (L4: Werkzeuge sind Prozesse mit Protokoll).
Umgesetzt in C (`native/forge/serve*.c`, Programm `forge-c serve`) auf dem Frontend in C ([FORGE_C.md](FORGE_C.md#forge-serve)); der Client in
spark ist `tools/spark/services/20_serve.fire` (`ServeClient`; im C#-spark, entfernt am 22.12.2026, `src/fire.Editor/Language/ServeClient.cs`). Die Logik von `ScriptSymbolIndex`, `CompletionEngine`, `BuiltinMembers`,
`NavigationEngine`, `MarkupCompletion` und `LiveDiagnostics` ist von spark nach forge gezogen (Port 1:1, je C-Datei die C#-Datei und ihr
Commit im Kopf); spark behält die Oberfläche (Liste, Tooltip, Unterstreichung), das Lesen der `///`-Kommentare (`DocComments.Parse`) und das
Planen seiner Prüfungen (`BackgroundCheck`, `EditLog`, die Pläne der Projekte - `BuildPlan` kennt forge-c erst mit Phase D).

```
forge-c serve [--tables <ordner>] [--packages <ordner>] [--debounce <ms>] [--log <datei>]
```

`--tables`: der Ordner mit `prelude.fire` (sonst wie bei den anderen Befehlen: `FIRE_TABLES`, `<programm>/../tables`, `native/tables`);
`--packages`: die installierten Pakete (sonst `FIRE_PACKAGES`, `<programm>/Packages`); `--debounce`: die Ruhe vor einer Analyse (Standard
300 ms, auch per `initialize`); `--log`: ein Protokoll für Menschen (was scheiterte, am Ende die Zahl der Analysen).

| Datei | C# (commit 1c549476) | Inhalt |
|---|---|---|
| `serve.c` | - | das Protokoll: Leser, Hauptfaden, Analysefaden, Prüffaden; Dokumente, Projekte, Texte mit Zählern |
| `serve_index.c` | `ScriptSymbolIndex.cs` | der Index aus den Token (Klassen, Mitglieder, Enums, Namespaces, `#using`, `#include`), Preludes, Importe, die anderen Dateien |
| `serve_types.c` | `ScriptSymbolIndex.Types.cs`, `BuiltinMembers.cs` | der Typ eines Ausdrucks (Ketten, `var`, Lambdas, Rückgaben, Felder) |
| `serve_complete.c` | `CompletionEngine.cs` | die Vorschläge, Sichtbarkeit und Reihenfolge |
| `serve_diag.c` | `LiveDiagnostics.cs`, `ProjectLibraries.cs` | die Analyse auf dem Frontend in C |
| `serve_nav.c` | `NavigationEngine.cs` | Hover, Signatur, Definition; neu: Referenzen, Gliederung, Faltung |
| `serve_markup.c` | `MarkupCompletion.cs` | die Vervollständigung von `.fxml` (auf `markupdefs.c`/`markupderive.c`, vorher `markupschema.c`; aktiv, sobald das Schema Teil von forge-c ist) |

## Transport

* **stdio**, eine JSON-Nachricht pro Zeile (UTF-8, `\n`; kein Zeilenumbruch in einer Nachricht). Der Server schreibt Zeichen außerhalb von ASCII als
  `\uXXXX` (UTF-16-Einheiten): jede Zeile des Servers ist reines ASCII. stderr bleibt leer (Protokoll mit `--log`).
* **Positionen** sind Offsets in **UTF-16-Einheiten** im Text des Dokuments (wie die Offsets von AvaloniaEdit), Zeilen und Spalten 1-basiert.
* Drei Arten von Nachrichten (wie JSON-RPC, ohne dessen Hülle):

| Art | Form | Antwort |
|---|---|---|
| Anfrage (Client -> Server) | `{"id":7,"method":"completion","params":{...}}` | genau eine: `{"id":7,"result":...}` oder `{"id":7,"error":{"code":"...","message":"..."}}` |
| Mitteilung (Client -> Server) | `{"method":"change","params":{...}}` (ohne `id`) | keine |
| Mitteilung (Server -> Client) | `{"method":"diagnostics","params":{...}}`, `{"method":"resync",...}` | keine |

* Vier Fäden: der **Leser** (stdin -> Warteschlange; ein `cancel` markiert eine noch wartende Anfrage), der **Hauptfaden** (Dokumente,
  Projekte, die Antworten - in der Reihenfolge der Nachrichten), der **Analysefaden** (die Diagnosen, eine Analyse zur Zeit), der **Prüffaden**
  (`checkProject`, eine Prüfung zur Zeit, in der Reihenfolge der Anfragen). Eine Änderung vor einer Anfrage ist also immer angewandt, wenn die
  Anfrage beantwortet wird; keine Anfrage wartet auf eine Analyse im Hintergrund.
* **`checkProject` auf dem Prüffaden**: der Hauptfaden prüft die Parameter (`params`, unbekannter `key`: sofort beantwortet), nimmt eine Kopie des
  Projekts des Clients (`key`) und den Stand der offenen Dokumente (Text, Version, Ordner) und stellt die Prüfung in die Schlange des Prüffadens - dann
  die nächste Nachricht. Die Prüfung sieht genau die Änderungen **vor** ihrer Anfrage (eine danach zählt erst für die nächste Prüfung), und
  `completion`, `hover`, `signature`, `definition`, ... an offenen Dokumenten werden beantwortet, während sie läuft (ebenso bei `diagnose` auf dem Analysefaden). Ihre Antwort kommt darum
  **nach** denen späterer Anfragen, wenn die Prüfung dauert; jede Anfrage bekommt genau eine Antwort (die Antwort, `cancelled` oder einen Fehler).
  Zwei `checkProject` laufen nacheinander. **`shutdown`** antwortet erst, wenn jede Prüfung und jedes `diagnose` einer früheren Anfrage beantwortet ist (nach `shutdown`
  kommt also keine Antwort mehr, `exit` danach verliert keine). Der Prüffaden hat seinen eigenen Index der Preludes und Importe; `invalidate` lässt ihn
  (und den Analysefaden) die Importe vor der nächsten Prüfung vergessen.
* Fehlercodes: `parse` (keine JSON-Zeile), `method` (unbekannte Methode; nach `shutdown` alles außer `exit`), `params` (Feld fehlt), `document`
  (Dokument nicht offen), `cancelled` (`cancel` kam, bevor die Anfrage dran war), `internal` (Ausnahme im Server - die Anfrage scheitert, der
  Server läuft weiter).
* **Keine Anfrage beendet den Server.** `params` heißt auch: ein Feld hat den falschen Typ (`"path":5`), `params` ist kein Objekt, ein `offset` ist keine
  ganze Zahl in `0 ... Länge des Textes` (UTF-16-Einheiten), `preludeSource` ohne `name`. Eine `id` ist eine ganze Zahl `>= 0`; jede andere
  (`"x"`, `-3`, `1.5`) bekommt `{"id":null,"error":{"code":"params","message":"id"}}`, die Anfrage läuft nicht. JSON tiefer als 512 Ebenen ist `parse`.
* **Fatal** ist nur, was keine Antwort mehr erlaubt: der Speicher ist aus, stdout ist geschlossen, ein Fehler im Server selbst (eine Ausnahme ohne
  Behandlung, ein Speicherfehler). Dann schreibt der Server eine Zeile `forge serve: fatal: <was> - the server ends` auf stderr (und ins `--log`) und
  endet mit dem Code **70** - nie mit `abort()` oder einem Signal (SIGPIPE wird ignoriert). Geprüft von tests/ide/serve-errors.

## Lebenslauf

| Methode | Art | Parameter | Ergebnis |
|---|---|---|---|
| `initialize` | Anfrage | `debounce?` (ms), `client?` | `{"server":"forge-c","protocol":1,"capabilities":[...]}` |
| `shutdown` | Anfrage | - | `null` |
| `exit` | Mitteilung | - | der Server endet (Code 0 nach `shutdown`, sonst 1); EOF auf stdin ebenso |
| `invalidate` | Mitteilung | - | die installierten Pakete haben sich geändert: die Indizes der Preludes, die Importe und die gemerkten Analysen werden verworfen (`ForgetImports`, `LiveDiagnostics.Invalidate`), alle offenen Dokumente neu geprüft |
| `namespaceName` | `{"name"}` (kein `path`) | `{"namespace"}` - `name` als Namespace-Name nach der Regel des Standard-Namespace (docs/tools/projects.md: Punkte bleiben, andere Zeichen außer Buchstaben, Ziffern, `_` werden `_`, leere Teile entfallen, Ziffer am Anfang und Schlüsselwörter bekommen ein `_` davor); spark macht daraus den Namespace für die Ordner einer aufgeteilten Datei |
| `cancel` | Mitteilung | `id` | eine noch wartende Anfrage wird mit `cancelled` beantwortet; eine laufende Analyse läuft zu Ende (siehe Diagnosen); ein `checkProject`, das in der Schlange des Prüffadens wartet oder läuft, endet am nächsten **sicheren Punkt** (vor seinem Plan, zwischen zwei Schritten der Analyse aller Dateien - Parser, Resolver, Typprüfung -, zwischen zwei Dateien) mit `cancelled` - eine Datei, deren Analyse schon läuft, wird noch fertig, ihr Ergebnis verworfen |

`capabilities`: `diagnostics`, `completion`, `hover`, `signature`, `definition`, `references`, `symbols`, `folding`, `declarations`, `namespaceName`, `inactive`, `preludeSource`, `tests`,
`checkProject`, `generate` (F0, 29.11.2026), `referencesProject` und `rename` (F1, 30.11.2026), `locals` und `hierarchy` (F1, Spur 9, 30.11.2026), `globals` und `renameRefusal` (F1, Spur 10), `format` (24.12.2026), `refactor` (Umbenennen/Verschieben mit Bereich, siehe unten), und `markupCompletion`, `markupModel` (F4, 6.12.2026: `markupModel`, `markupAttributes`, `markupCompletion` mit `text`) sowie `markupElements` (14.12.2026) nur, wenn forge-c das Markup-Schema enthält. Was fehlt, kann der Client nicht (seit M3 hat spark keinen eigenen Weg mehr).

## Dokumente und Kontext

| Methode | Art | Parameter |
|---|---|---|
| `open` | Mitteilung | `path`, `version`, `text`, `kind?` (`fire`; `fxml`: nur Markup-Vervollständigung, keine Analyse), `project?` (Schlüssel), `base?` (Ordner für `#include`, Standard: der von `path`), `includes?` |
| `change` | Mitteilung | `path`, `version`, **entweder** `text` (der ganze Text) **oder** `edits`: `[{"offset":o,"removed":n,"text":"..."}]` (der Reihe nach, jeder auf den Text nach dem vorigen); `includes?`, `project?` |
| `close` | Mitteilung | `path` |
| `project` | Mitteilung | `key`, `files`, `libraries?`, `typeChecking?` (`lax`/`strict`), `library?` + `projectImport?` (das Projekt ist selbst eine Bibliothek: sein eigener Import), `projectFile?` (die `.fireproj` des Projekts: seine Natives), `packages?` (die Pakete, die das Projekt referenziert - Namen, `name@version` oder die Objekte `{"package","version"}` des Plans; die der `libraries` (`packages` dort) kommen dazu: der Server bindet das Markup auch gegen die `[Markup]`-Klassen der installierten Pakete, die nicht zur ui-Familie gehören), `defines?` (die Symbole der Einstellungen des Projekts für `#if`: `settings.defines`, dazu `windowclass_instance` bei `"windowClass": "instance"` - die Analyse sieht dieselben Zeilen wie ein Build), `noWarn?` (die abgeschalteten Warnungen des Projekts, `settings.noWarn`: [Switching warnings off](../tools/warnings.md); die einer Bibliothek stehen in ihrem Eintrag von `libraries`, `noWarn` oder `settings.noWarn`) |
| `dropProject` | Mitteilung | `key` |

* Passt ein Edit nicht in den Text, verwirft der Server ihn und schickt `{"method":"resync","params":{"path":...}}` - der Client schickt den
  ganzen Text.
* **`includes`** eines Dokuments: was der **Symbolindex** außer dem Dokument kennt (`ScriptSymbolIndex.Build(..., projectFiles)` - die
  anderen Dateien des Projekts, das erzeugte Skript einer `#include`ten `.fxml`), `[{"path","text"?}]`. Ohne `includes` nimmt der Server die
  Dateien des Projekts des Dokuments und die der Bibliotheken, die das Programm importiert (`ProjectFilesFor` von spark).
* Ein **Projekt** ist der Kontext einer **Analyse** (was `BuildPlan` weiß): `files` (`[{"path","text"?}]`, ohne `text` liest der Server die
  Datei), `libraries` (`[{"names":[...],"import","name","namespace"|null,"requires":[...],"files":[...],"projectFile"?,"inSolution"?}]`: unter welchen Namen `#import` sie
  findet, `ProjectLibraries.NamespaceOf`, die Bibliotheken, die sie braucht - `BuildPlan.LibraryOrder` -, ihre Dateien, ihre `.fireproj`, ob sie ein Projekt
  der Solution ist - `inSolution` wie `forge plan --json` es schreibt; fehlt es, ist sie es nicht: `rename` ändert ihre Dateien nie). Ist eine Datei des
  Projekts als Dokument offen, gilt dessen Text (**Overlay**), für den Index und die Analyse jedes anderen Dokuments; eine Änderung eines
  Dokuments plant die anderen offenen Dokumente seiner Projekte neu (nach ihm).
* **Dateilisten** (`files` eines Projekts und seiner `libraries`, `includes` eines Dokuments): ein Eintrag ist ein Objekt `{"path","text"?}`
  **oder ein bloßer Pfad** (`"lib/a.fire"`, wie `forge plan --json` `libraries[].files` schreibt - docs/spec/PLAN_JSON.md); beide Formen dürfen
  gemischt sein, ein bloßer Pfad liest die Datei vom Datenträger.
* **Die Dateien eines Projekts sind die des Plans** (`files` und `libraries[].files` von `forge plan --json`, unverändert): der Server liest sie, wie
  ein Build sie liest. Damit Editor und Build dasselbe melden (I5 der [ROADMAP_IDE.md](../ROADMAP_IDE.md)), gilt für sie:
  * **Erzeugende Quellen** (`.fxml`, `.biscuit`, `.fdata`, die Quellen der Generatoren der Pakete - was `forge plan --json` unter `sources` mit
    `generator` führt) stehen in den Listen mit ihrem Pfad. Analysiert wird ihr **erzeugtes Skript** (`generate`), gebunden gegen die Quellen des
    Projekts und seiner Bibliotheken; der Index kennt ihre Klassen (`definition` auf `ShellBase` führt in die `.fxml`). Gemerkt je Datei nach Text und
    Kontext; lässt sich das Markup gerade nicht erzeugen (halb getippt), gilt das letzte Skript, das sich erzeugen ließ, sonst ein leeres - eine
    Markup-Datei ist nie fire-Text (vorher: ihr `<` war ein Syntaxfehler einer "anderen Datei", und das Dokument wurde allein analysiert - jede
    Klasse der anderen Dateien unbekannt - oder der Fehler der Bibliothek stand statt aller Diagnosen). Die Diagnosen des Markups selbst stehen wie
    bisher bei der Markup-Datei (`checkProject`, `diagnose` mit `kind`).
  * **Sie folgen dem Datenträger**: eine Datei, die der Client nur mit ihrem Pfad nannte, liest der Server neu, sobald sie sich geändert hat (Zeit
    und Größe; geprüft bei einer Nachricht, höchstens alle 400 ms, vor `diagnose`, `checkProject` und `close` immer) - gespeichert und geschlossen,
    von git oder einem Werkzeug geschrieben, ohne neues `project`. Die offenen Dokumente der betroffenen Projekte werden neu analysiert
    (`diagnostics`). Ein `close` gibt den Platz des Dokuments der Datei zurück und plant die anderen Dokumente seiner Projekte neu.
  * **`new Resource("pfad")`** wird wie im Build zur Nummer der Ressource (relativ zum Ordner der Datei); die Datei wird nicht gelesen, eine
    fehlende ist der Fehler E2006 des Builds.
  * **`#include` einer Quelle des Projekts** (eine Datei, die auch in `files` steht) zählt einmal, wie im Build.
  * **Die Symbole** des Projekts (`defines`, oben) gelten für `#if`; `inactive` nimmt sie für ein Dokument des Projekts, wenn die Anfrage selbst
    weder `defines` noch `symbols` nennt.
  * Ist das Projekt **selbst die Standardbibliothek** eines Imports, den der Compiler kennt (`ui`, `graphics`, `windows`, `linq`, `reflection`), sind
    seine Dateien diese Prelude - auch wenn ein Test des Projekts ein installiertes Paket importiert, das sie braucht (`#import "ui.code"`).
* **Die Natives der Projekte** kennt die Analyse wie `build` (`project/linkplan.c`): aus `projectFile` des Projekts und seiner Bibliotheken liest
  der Server ihren Teil `native` (`ProjectNatives.Resolve`: die `functions`, mit `discover` die Funktionen der C/C++-Dateien) und stellt ihn vor die
  installierten Pakete (`ProjectNativeOverlay`) - die eigenen Natives des Projekts gelten immer, die einer Bibliothek, sobald sie importiert wird.
  Ist das Projekt eine Standardbibliothek eines Imports, den der Compiler kennt (`graphics`, `windows`, `reflection`), gelten dazu die Natives
  ihrer Brücke (`bridges.def`, `Linker.BuiltInKey`). Gelesen wird bei jeder Analyse (eine geänderte Liste der Natives gilt ohne neues `project`);
  fehlt `projectFile` oder ist die Datei nicht lesbar, kennt die Analyse nur die Natives der installierten Pakete.
* Gemerkt nach Inhalt (der "inkrementelle" Teil): der Index einer anderen Datei hängt an Pfad und Text (FNV-1a über die UTF-16-Einheiten) und wird
  nur neu gebaut, wenn ihr Text sich ändert; die Indizes der Preludes und die Schlüssel der Importe einmal; der Index eines Dokuments, solange
  sein Text und der seines Kontexts gleich sind; die `#import`-Namen eines Textes einmal; je Dokument die **letzten vier Analysen** nach dem
  Schlüssel aus Text, Eingaben und Einstellungen (`LiveDiagnostics.Remembered`, dort nur die letzte) - ein Undo zurück auf einen geprüften Text,
  eine Änderung, die das Dokument nicht betrifft, kosten keine Übersetzung. Das Frontend selbst übersetzt eine Analyse ganz (Prelude, Bibliotheken,
  Dokument): ein Cache übersetzter Einheiten setzt voraus, dass Parser und Resolver Zustand außerhalb des Kontexts einer Übersetzung halten
  können - offen.

## Diagnosen

Nach `open`/`change` eines Dokuments plant der Server eine Analyse: nach `debounce` ms Ruhe läuft sie auf dem Analysefaden; eine neuere
Änderung während des Wartens ersetzt sie (**latest wins**: die ältere läuft nie). Warten mehrere Dokumente, kommt das zuletzt geänderte zuerst
(das, in dem getippt wird). Eine Analyse, die während ihres Laufs überholt wird, läuft zu Ende (das Frontend hat keine Abbruchpunkte); ihr
Ergebnis kommt noch, mit `"stale":true`, solange kein neueres geschickt wurde - Fehler des Textes von eben sind besser als keine
(`BackgroundCheck.DeliverSuperseded`); ein älteres Ergebnis überschreibt nie ein neueres.

```
{"method":"diagnostics","params":{"path":"/p/main.fire","version":12,"stale":false,"ms":38,"items":[
   {"line":3,"column":0,"severity":"error","code":"E4022","message":"Unknown identifier 'x'","file":null}]}}
```

* `items` wie `LiveDiagnostics.AnalyzeInProject` (ohne Projekt: `Analyze`): Präprozessor, Parser (der erste Fehler), Resolver und Compiler (alle
  ihre Fehler), Typprüfung (Warnungen lax, Fehler strikt) über Prelude, Preludes der Importe, Bibliotheken, die anderen Dateien, das Dokument als
  letzte Quelle; gemeldet wird, was im Dokument liegt (`file` `null`), und die Warnungen der Bibliotheken (`file`: ihr Pfad). Kann eine andere
  Datei nicht gelesen werden, wird das Dokument allein geprüft und "unknown class/type 'X'" fällt weg, wenn eine andere Datei X erklärt.
  `column` 0: unbekannt. Sortiert nach Datei, dann Zeile (stabil). `ms`: die Dauer der Analyse (0: gemerkt).
* Warnungen in den aus Markup erzeugten Skripten (`.fxml`, `.biscuit`) zeigt nur der Build, nicht der Editor. Das ist so entschieden
  ([DECISIONS](../DECISIONS.md), Nachtrag 22.12.2026 (6): "Das sollte erstmal im Build reichen.").
* **`diagnose`** (Anfrage, `path`): dieselbe Analyse als Ergebnis `{"version","items"}`, ohne Entprellen; eine geplante Analyse bleibt geplant. Gibt es
  eine **gemerkte** Analyse dieser Texte, antwortet der Hauptfaden sofort; sonst macht sie der Analysefaden als Nächstes (vor geplanten), mit dem
  Stand der Texte zur Zeit der Anfrage, und die Anfragen danach warten nicht auf sie (`completion`, `hover`, ... kommen vor ihr an). Das Ergebnis
  wird gemerkt: die geplante Analyse derselben Texte ist dann fertig (`ms` 0) - und umgekehrt. Was eine
  Analyse nebenbei macht (die Skripte der `.fxml` für den Index), kennt `definition` erst, wenn `diagnose` beantwortet ist.
* **Gemerkte Analysen** (vier je Dokument, für `diagnostics` und `diagnose`): eine gilt nur, wenn sie dasselbe sagen würde wie eine neue. Der Schlüssel ist der
  Inhalt von allem, was der Client und die Projektdatei beitragen (die Texte aller Dateien des Projekts und seiner Bibliotheken, Pfade, Konfiguration,
  Pakete, `typeCheck`); dazu merkt sich jede Analyse die Dateien und Ordner, die sie **von der Platte** gelesen (oder nicht gefunden) hat - `#include`,
  Ressourcen, Paketbeschreibungen, Projektdateien -, mit Änderungszeit und Größe, und gilt nicht mehr, wenn sich eine davon geändert hat. spark benutzt sie aus seinen eigenen Hintergrundprüfungen (dort Entprellen, Tor, Prioritäten wie bisher).

## Anfragen an ein Dokument

Alle mit `path` (offenes Dokument), wo eine Stelle gemeint ist mit `offset`. `doc` ist der rohe Text der `///`-Zeilen über der Deklaration
(`DocComments.ExtractRaw`; der Client liest ihn mit `DocComments.Parse`), `null`: keiner.

| Methode | Ergebnis |
|---|---|
| `completion` | `{"replaceStart","items":[{"text","kind","score","detail"?,"doc"?}]}` - **das beste zuerst** (absteigend nach `score`; bei Gleichstand nach Text ohne Groß-/Kleinschreibung, wie spark sortiert). `kind`: `keyword`, `typeKeyword`, `class`, `enum`, `enumMember`, `namespace`, `field`, `method`, `property`, `variable`, `parameter`. Die kontextuellen Wörter `is`, `of`, `from`, `under`, `where` (sonst Namen, [Keywords](../language/01-basics.md#keywords)) kommen nur, wo sie etwas bedeuten: `is` nach einem Operanden auf derselben Zeile, `of`/`under` nach `is`, `from` nach `is` oder `coerce`, `where` nach `>` oder `)` (dem Kopf einer generischen Klasse oder Methode) - wie die Syntaxfarben von spark (`SyntaxHighlighter.IsContextKeyword`) |
| `hover` | `{"header","kind","doc","path"|"prelude","line"}` oder `null` - das Symbol unter `offset` (`TryResolveSymbol`; `header` wie `ResolvedSymbol.Header`, `kind`: `class`, `interface`, `enum`, `method`, `constructor`, `property`, `field`, `lambdaParameter`, mit der Fähigkeit `locals` auch `local` und `parameter`, mit `globals` auch `global` - siehe "Lokale Namen" und "Globale Namen" unten) |
| `signature` | `{"paren","active","symbol":{wie hover},"parameters":[...]}` oder `null` - der Aufruf, in dessen Klammern `offset` steht (`FindOpenCall`, `TryResolveCall`: die dokumentierte Überladung, die zu den begonnenen Argumenten passt) |
| `definition` | `{"path"|"prelude","line"}` oder `null` - die Deklaration: im Dokument, in einer anderen Datei, in einer Prelude (`standard` oder ein Import; Text per `preludeSource`), bei einer `#include`-Zeile die Datei (Zeile 1); eine lokale Variable, ein Parameter, ein Lambda-Parameter: die Zeile seiner Deklaration im Dokument |
| `references` | `[{"path","offset","line","column","length"}]` - jedes Vorkommen des Namens unter `offset` im Dokument, das auf dieselbe Deklaration auflöst. Mit **`scope`: `"project"`** (Fähigkeit `referencesProject`) zuerst die des Dokuments, dann die der anderen Dateien seines Projekts (der Reihe nach wie in `files`; der Text eines offenen Dokuments gilt): jede wird wie ein Dokument des Projekts indiziert (die anderen Dateien und die importierten Bibliotheken um sie), ein Name dort ist dieselbe Deklaration, wenn sie in derselben Datei, auf derselben Zeile, mit demselben Namen und Besitzer steht. Eine Datei, in deren Text der Name nicht vorkommt, wird übersprungen. Ohne Projekt: nur das Dokument. Mit `scope` `project` gehören **Überschreibungen und Implementierungen** dazu (Fähigkeit `hierarchy`; `"hierarchy": false`: nur die Deklaration selbst) - siehe unten. Ein lokaler Name hat seine Stellen nur im Dokument |
| `rename` | `newName` (ein Name: Buchstabe oder `_`, dann Buchstaben, Ziffern, `_`, kein Schlüsselwort - sonst `params`). `{"name","newName","path"|"prelude","line","count","edits":[{"path","offset","line","column","length"}]}` - die Deklaration unter `offset` (wie `definition`) und jede Stelle des Projekts, an der der alte Name durch den neuen zu ersetzen ist (dieselbe Liste wie `references` mit `scope` `project`); `null`: kein Name dort, eine `#include`-Zeile, eine erzeugte Klasse. **Verweigert** (Fähigkeit `renameRefusal`, additiv): ein Name, der außerhalb der Solution erklärt ist (eine Prelude - die Standardbibliothek, ein Package -, eine Bibliothek, die kein Projekt der Solution ist), und eine Methode oder Eigenschaft, die eine solche überschreibt oder implementiert (ihre Familie, auch mit `"hierarchy": false`), gibt dasselbe Objekt mit `"count":0,"edits":[]` und **`refused`**: der Grund als Text (z. B. `'Run' overrides 'Tool.Run', which is declared in the library 'ext', which is not a project of the solution - ...`). Ein Name einer Bibliothek der Solution (`inSolution`) wird mit umbenannt: die Edits reichen in ihre Dateien (jede wie ein Dokument der Bibliothek indiziert: ihre anderen Dateien, die Bibliotheken, die sie importiert) und in die Dateien der anderen Projekte, die der Client schickte und die diese Bibliothek verwenden, mit Überschreibungen und Implementierungen (`hierarchy`). Der Server ändert nichts: der Client setzt die Edits (die offenen Dokumente, die anderen Dateien) und schickt `change`. Lokale Variablen, Parameter und Lambda-Parameter (Fähigkeit `locals`) haben ihre Edits nur im Dokument; eine Methode oder Eigenschaft nimmt ihre Überschreibungen und Implementierungen mit (`hierarchy`, Standard; `"hierarchy": false`: nur sie) |
| `symbols` | `[{"name","kind","line","children":[{"name","kind","line","detail"}]}]` - die Gliederung: Namespaces, Klassen mit ihren Mitgliedern, Enums des Dokuments |
| `folding` | `[{"start","end","kind"}]` - Zeilenbereiche: `{}`-Blöcke über mehrere Zeilen (`block`), Folgen von `//`-Zeilen (`comment`), `#if`...`#endif` (`region`) |
| `declarations` | `{"items":[{"kind","name","start","commentStart","end","namespaces":[{"name","start","open","close"}]}],"directives":[{"name","start","end"}],"conditional"}` - wo die Typdeklarationen des Dokuments stehen (für spark: *In Klassendateien aufteilen*), gelesen auf den Token (Strings, Kommentare und verschachtelte Klammern stören nicht). `kind`: `class`, `actor`, `record`, `interface`, `enum`, `unit`, `extension` (`class extends X {}`, `name` leer). `start`: das erste Token der Deklaration (Attribute `[Keep]`, `flag`, `prefixed` gehören dazu), `commentStart`: wo die Kommentarzeilen direkt darüber beginnen (keine leere Zeile dazwischen; sonst `start`; auch ein Kommentar in der ersten Zeile der Datei gehört dazu - `commentStart` 0; ein Kopfkommentar, von der Deklaration durch eine leere Zeile getrennt, bleibt), `end`: hinter der schließenden `}` (eine Einheit ohne Rumpf: hinter ihrem Symbol). `namespaces`: die `namespace`-Blöcke darum, der äußerste zuerst (`start` das Schlüsselwort, `open` die `{`, `close` die `}`); Einheiten (`unit`) nur ganz außen. `directives`: die Zeilen `#import`, `#include`, `#using`, `#define`, `#undef` außerhalb jeder Klammer (`start` Zeilenanfang, `end` vor dem Zeilenumbruch). `conditional`: das Dokument hat `#if`/`#ifdef`/`#ifndef`/`#elif`/`#else`/`#endif`-Zeilen. Alle Offsets in UTF-16-Einheiten |
| `inactive` | `[{"start","end"}]` - die Zeilen (ab 1), die `#if`/`#elif`/`#else` weglassen (die `#define`/`#undef` der Datei darüber zählen; die Direktiven selbst gehören nicht dazu) - ein Editor zeigt sie grau; ein `#if`, das der Präprozessor nicht lesen kann, beendet die Antwort dort. Die Symbole: ohne mehr die eines Laufs in der VM auf dieser Maschine; `target?` (ein natives Ziel wie bei `build -t`: seine Symbole, `native`, `word..`, die Breiten) oder `symbols?` (genau diese); dazu `defines?` (die des Projekts; fehlen `defines` und `symbols`, gelten die `defines` des Projekts des Dokuments aus `project`). Ein unbekanntes Ziel, ein Eintrag, der kein Text ist: `params` |
| `preludeSource` | `{"title","text"}` für `name` (`standard` oder ein Import) |
| `markupCompletion` | `{"replaceStart","items":[{"text","kind","caretBack","detail"?,"display"?}]}` für ein Dokument mit `kind` `fxml` (`MarkupCompletion.Suggest`; `kind`: `element`, `attribute`, `value`, `extension`, `namespace`); mit `text` (Fähigkeit `markupModel`) für einen Text, der nicht offen ist - der Designer von spark fragt so, ohne das Dokument zu öffnen Zu einem Projekt (Dokument oder `key`) bietet es die Elemente der gebundenen Namensräume an (`local:Title`; nicht die Basisklasse, die eine Markup-Datei erzeugt, wenn es ihren Code-Behind gibt), die Klassen nach `DataType="local:` und die Attribute eines Tags mit Präfix. Eine `bool`-Eigenschaft kommt zweimal: mit Wert (`Docked=""`) und als Schalter (`Docked`); nach einem `!` kommen nur die Schalter (`!Docked`) |

**Lokale Namen** (Fähigkeit `locals`, F1 Spur 9, additiv): ein Name ohne Empfänger ist lokal, wenn an seiner Stelle eine Deklaration von ihm gilt -
zuerst ein Parameter eines Lambdas mit Ausdruck als Rumpf (wie `hover` ihn findet), dann von der innersten Funktion nach außen die letzte
Deklaration des eigenen Rumpfs vor dem Namen (`var x`, `T x`, `A.B x`, `List<T> x`, `foreach (x in` / `foreach (var x in`, `catch (E x)`; die Rümpfe
und Parameterlisten anderer Funktionen zählen nicht), sonst ein Parameter der Funktion (Methode, Konstruktor, `func`, Lambda mit Block). Zwei Namen
sind derselbe lokale, wenn sie auf dasselbe Token der Deklaration auflösen - zwei Schleifen mit je `var i` sind zwei Variablen, `this.n = n` im
Konstruktor trennt das Feld vom Parameter. Code außerhalb jeder Funktion (die Globalen eines Skripts) hat keine lokalen Namen. `hover` gibt
`(local variable) x : T`, `(parameter) x : T`, `(lambda parameter) x : T` (der geschriebene Typ, sonst der hergeleitete; `var`/`any`: keiner),
`definition` die Zeile der Deklaration, `references`/`rename` die Stellen im Dokument. Geprüft von tests/ide/serve-locals.

**Globale Namen** (Fähigkeit `globals`, F1 Spur 10, additiv): ein Name, der im Code eines Skripts außerhalb jeder Funktion und Klasse erklärt wird
(`var x`, `T x`, `foreach (x in` / `foreach (var x in`, auch in einem Block dieses Codes), ist eine **Globale** des Skripts - die erste solche
Deklaration des Namens. Ein Name ohne Empfänger, der kein lokaler Name und kein Mitglied der umgebenden Klasse ist, löst auf sie auf: im Code
außerhalb der Funktionen und in jeder Funktion des Skripts (ein Feld gleichen Namens einer Klasse bleibt in ihr das Feld). `hover` gibt
`(global variable) x : T` (`kind` `global`; der geschriebene Typ, sonst der hergeleitete, sonst `var`), `definition` die Zeile der Deklaration,
`references`/`rename` die Stellen im Dokument (wie ein lokaler Name lebt eine Globale in ihrem Dokument); spark hebt sie hervor wie lokale
Namen. Geprüft von tests/ide/serve-globals.

**Überschreibungen und Implementierungen** (Fähigkeit `hierarchy`, F1 Spur 9, additiv; für `references` mit `scope` `project` und `rename`):
eine Methode oder Eigenschaft M einer Klasse C gehört mit jedem M gleichen Namens, gleicher Art und gleicher Zahl der Parameter zusammen, das M
überschreibt oder implementiert oder von M überschrieben oder implementiert wird: die Wurzeln von M sind die obersten Klassen und Interfaces über C
(transitiv), die M erklären (C selbst, wenn keine); die Familie sind alle Klassen, die M erklären und deren Wurzeln die der Familie treffen - so lange
gewachsen, bis nichts dazukommt (eine Klasse, die zwei Interfaces mit M implementiert, nimmt beide mit). Klassen vergleicht der Server nach ihrem
vollen Namen. Ein M einer anderen Klasse ohne gemeinsame Wurzel bleibt draußen. `"hierarchy": false` in den Parametern: nur die Deklaration selbst
(wie vorher). Geprüft von tests/ide/serve-hierarchy; über Bibliotheken hinweg und die Verweigerungen von tests/ide/serve-rename-libraries.

Ohne offenes Dokument (M3, der Test-Explorer von spark):

| Methode | Parameter | Ergebnis |
|---|---|---|
| `checkProject` | `project` (eine `.fireproj`/`.firesln`, mit `name?` ein Projekt der Solution, sonst ihr Startprojekt) **oder** `key` (ein Projekt, das der Client mit `project` schickte) | `{"project","errors":[...],"files":[{"path","version"?,"items":[...]}],"ms"}` - siehe unten Die `.fxml`-Dateien des Projekts werden gegen die Quellen des Projekts gebunden (`local:`, `DataType`), ihre Warnungen stehen in `items`. Unbekannte Codes in `settings.noWarn` stehen als `E2025` unter dem Pfad der `.fireproj` |
| `generate` | `path`, `text?` (sonst der Text des offenen Dokuments, sonst die Datei), `project?` (sonst die nächste `.fireproj` über der Datei: die Generatoren ihrer Bibliotheken sind danach bekannt, F4) | was der Generator der Datei aus ihr macht (ein Modell: das des Textes), wie `forge generate --json` ([GENERATORS.md](GENERATORS.md)): `{"path","generator","output","ok","cached","text"|"base64","items","log"}` - die Vorschau von spark Eine `.fxml` zu einem Projekt (`key`, oder das Projekt des offenen Dokuments) wird gegen dessen Quellen gebunden; die Warnungen des Binders sind Einträge mit `severity` `warning` |
| `format` | `path` (`.fire` oder `.fxml`, sonst der Fehler `params`), `text?` (sonst der Text des offenen Dokuments, sonst die Datei), `from?`, `to?` (Offsets: nur die Zeilen dieser Auswahl) | der Formatierer ([formatter.md](../tools/formatter.md), Fähigkeit `format`): `{"path","version"?,"formatted","reason"?,"line"?,"changed","edits":[{"offset","removed","text"}]}`. `formatted` false: der Text bleibt, wie er ist, `reason` und `line` sagen warum (ein Syntaxfehler). `edits`: Offsets in UTF-16-Einheiten im **alten** Text, aufsteigend, ohne Überschneidung (anders als bei `change`: von hinten nach vorn anwenden); der Server ändert nichts. Geprüft von tests/ide/format |
| `markupModel` | `path`, `text?` (sonst der Text des offenen Dokuments, sonst die Datei), `preview?`, `key?`, `width?`, `height?` (die Größe des Bildes statt `Width`/`Height` des Markups: die Größe des Bereichs der Entwurfsansicht, 1 bis 16384) | das Modell des Designers von spark (Fähigkeit `markupModel`, F4): `{"elements":[{"tag","line","start","startTagEnd","end","insertAt","selfClosing","parent","attributes":[{"name","value","nameStart","valueStart","valueEnd"}]}],"problems":[{"line","message"}],"preview","previewLines"}`. `elements` liest der Server wie `MarkupText` des C#-spark aus dem Text, auch halb getippt (es scheitert nie): je Element der Ort von `<`, das Ende des Start-Tags und des Elements (nicht geschlossen: das Ende des Textes), wo ein neues Attribut hingehört (`insertAt`), das Element darum (`parent`, -1 keins) und die Attribute (der Wert ohne Entitäten, die Orte des Namens und des Werts mit den Anführungszeichen; ein Schalter - `Docked`, `!Docked` - hat dazu `"switch":true`, den Wert `true` oder `false`, `nameStart` vor seinem `!`, und `valueStart` = `valueEnd` = das Ende seines Namens); Orte in UTF-16-Einheiten ab 0, Zeilen ab 1. `problems`: was Parser und Generator sagen. Mit `"preview": true` und ohne Probleme ist `preview` das Skript der Entwurfsansicht (`GeneratePreview`: es zeichnet die Oberfläche ohne den Code des Programms, druckt `@N x y w h` je Element und zeigt das Bild mit einem Zyklus seines Fensters - mit `FIRE_DISPLAY_SHM` in der Host-Anzeige) und `previewLines` die Zeile des Elements zu jedem `@N`; sonst `null` und `[]` **Das Markup eines Projekts** (Fähigkeit `markupModel`, 13.12.2026, docs/ROADMAP_FXML.md Phase 7): ein Dokument, das zu einem Projekt gehört (`project` der Datei, sonst `key` der Anfrage: ein Projekt, das der Client mit `project` schickte, sonst das erste Projekt, das die Datei unter seinen Dateien oder denen seiner Bibliotheken hat), wird gegen die Quellen des Projekts und seiner Bibliotheken gebunden - Code und Markup, mit dem Text der offenen Dokumente -, so kennt es `local:Toolbar`, Präfixe des Dokuments und `DataType="local:Person"` (Meldungen `E8030`, `E8055`, `E8056` mit Zeile und Spalte); ohne Projekt wird es allein gebunden wie bisher. Die Warnungen des Binders (`E8053`, `E8056`) stehen in `problems` mit `"severity":"warning"`; die Entwurfsansicht zeichnet Elemente von Klassen des Projekts als Platzhalter (ein Panel mit dem Tag in einem Label; bekannte Attribute eines `UI.Element` bleiben, siehe docs/ROADMAP_FXML.md Phase 7d) |
| `markupAttributes` | `tag`, `ancestors?` (die Tags darum, das äußerste zuerst), `path?`, `text?`, `key?` (das Dokument, das die Präfixe bindet, und sein Projekt: nötig für ein Tag mit Präfix wie `local:Toolbar`, dessen Attribute die Klasse des Projekts liefert) | `{"known","attributes":[{"name","kind","choices"?,"detail"?,"category","default"?}]}` - die Attribute, die das Schema für das Element kennt (`MarkupCompletion.AttributesFor`), mit dem Editor ihres Werts: `kind` `text`, `bool`, `integer`, `number`, `color`, `choice` (mit `choices`), `flags` (mehrere von `choices`, eine Flag-Enum: `Anchor`), `event`; `category` `""`, `layout` (die des Containers: `Grid.Row`, `DockPanel.Dock`) oder `events`; `default` (14.12.2026) der Wert, solange das Attribut fehlt, als Markup-Text - `[Default v]` am Member (`Anchor`: `"Top, Left"`). `known` false: kein Element des Markups |
| `markupElements` | `path`, `text?`, `key?` (das Dokument und sein Projekt: dessen Klassen) | die Elemente, die der Werkzeugkasten des Designers von spark anbietet (Fähigkeit `markupElements`, 14.12.2026): `{"elements":[{"tag","class","children","layout","panel","max","custom","package","parts"}]}` - zuerst die Klassen des Projekts (mit dem Präfix des Dokuments, `custom` true), dann die Elemente des Schemas, die kein Teil eines anderen sind; `children` wie das Schema (`none`, `single`, `elements`, `parts`), `layout` aus der Basiskette der Klasse: `stack`, `dock`, `grid`, `wrap`, `flow`, `canvas` (absolut: `Left`/`Top` - ein `UI.Panel`, das `ArrangeCore` nicht selbst überschreibt), `single`, `parts` oder `""`; `panel` ein `UI.Panel` (zeichnet seine Kinder nach `ZIndex`: *Anordnen* schreibt dort `ZIndex`); `max` die höchste Zahl von Kindern (0: beliebig), `parts` die Tags der Teile |
| `tests` | `path`, `text?` (sonst liest der Server die Datei) | `{"tests":[{"class","method","title","description","line","parameters"}],"problems":["<datei>: <meldung>"]}` - die Methoden mit `[Test]` der Klassen der Datei (auch in Namespaces), nur geparst: die `#include`-Zeilen leer (die Zeilen bleiben), nichts übersetzt (`TestDiscovery.InFile` des C#-forge). Eine Datei ohne `[Test` ist sofort fertig, eine Markup-Datei hat keine Tests; eine, die nicht parst, hat keine Tests und ein Problem. `class` ist der volle Name mit dem Namespace (`Spec.MathTests`), wie ihn `forge test --filter` nimmt und die Ergebnisse von `forge test --report json` tragen; `title` ist die Methode, wenn `[Test]` keinen Titel hat. Geprüft von tests/ide/serve-tests |

**`checkProject`** (F0, ROADMAP_IDE Spur 4) ist die Prüfung eines ganzen Projekts in **einer** Anfrage - bisher rief spark `diagnose` für jede
Datei (`LiveDiagnostics.AnalyzeProjectFiles`). Mit `project` rechnet der Server den Plan selbst (wie `build` und `forge plan --json`, PLAN_JSON.md:
die Dateien mit den Testdateien, die Bibliotheken, `typeChecking`, der eigene Import einer Bibliothek, die Natives aus der Projektdatei); mit `key` nimmt
er ein Projekt, das der Client geschickt hat. Für jede Datei des Projekts: eine Datei, aus der ein Generator Quelltext macht (`.fxml`, `.biscuit`,
`.fdata`, die eines Generators eines Packages), wird von ihrem Generator geprüft - seine Diagnosen mit `file` (die Datei); alle anderen werden
**zusammen in einer Analyse** geprüft, wie der Build das Projekt übersetzt (Prelude, Bibliotheken, die Dateien des Projekts in seiner Reihenfolge; die offenen
Dokumente als Overlay - wie sie bei der Anfrage waren, `version` steht dabei, wenn die Datei da offen war), und jede Diagnose steht bei der Datei, in der
sie entstand - dieselben Einträge, die `diagnose` für die Datei im Kontext des Projekts liefert, die Warnungen einer Bibliothek einmal (bei der ersten
Datei) statt bei jeder. Bis 19.12.2026 wurde jede Datei für sich mit allen anderen analysiert: ein Projekt aus n Dateien kostete n Übersetzungen des
ganzen Projekts (die Solution von spark: 106 Dateien, 336 s statt 4,6 s - länger als das Zeitlimit des Clients von 300 s, die Prüfung kam nie an und
lief nach jeder Änderung von vorn). Lässt sich das Projekt nicht als ein Programm lesen (eine Datei, die der Präprozessor oder der Parser ablehnt), wird
wie früher jede Datei für sich analysiert. `errors`: die Fehler des Plans (eine Referenz auf ein Programm, ein fehlendes Projekt, ...). Die Prüfung läuft auf dem **Prüffaden**
(siehe Transport), die Antwort kommt nach allen Dateien; geplante Analysen bleiben geplant. Geprüft von tests/ide/serve-check-busy (ein Projekt aus 250
Dateien: `completion`, `hover`, `signature` kommen vor der Antwort der Prüfung, eine Änderung danach zählt nicht, `cancel` einer wartenden und einer
laufenden Prüfung, `shutdown` zuletzt) und tests/ide/serve-check-once (250 Dateien mit je 40 Methoden in Sekunden, die Diagnosen bei ihren Dateien). Eine Quelle, an der ihr Generator scheitert, steht mit ihrem vollen Pfad und den Diagnosen des Generators (Zeile, Spalte) in `files`,
nicht unter `errors`. Unbekannter `key`: der Fehler `internal` mit der Meldung `project`; weder `project` noch `key`: `params`.

**Generatoren von Packages** ([GENERATORS.md](GENERATORS.md)) kennt die Analyse wie der Build: die der installierten Packages (nach `invalidate` neu
gelesen) und die der Bibliotheken eines `project` (ihr `projectFile`) und eines `checkProject` - ein `#include "x.fsm"` eines Dokuments wird erzeugt,
ein Fehler der Eingabe ist eine Diagnose mit `file` der Eingabe und ihrer Zeile. Warnungen der Generatoren gehen nicht auf stderr.

**Zeilen nach `#include`**: die Diagnosen (`diagnostics`, `diagnose`, `checkProject`) nennen die Zeile der Datei, nicht die des Textes nach dem
Präprozessor - eine Zeile nach einem `#include` zählt die eingefügten nicht, ein Fehler in einer eingefügten `.fire` steht mit `file` (ihr voller Pfad)
und ihrer Zeile da, der Code eines erzeugten Skripts auf der Zeile des `#include` ([FORGE_C.md](FORGE_C.md#zeilen-nach-include-29112026)). Hover, Definition,
Referenzen arbeiten ohnehin auf den Texten selbst.

Was angeboten wird und in welcher Reihenfolge, ist das von spark (die Regeln im Kopf von `serve_complete.c`): nur was der Code am Cursor
benutzen darf (`private` in der Klasse selbst, `protected` auch in Ableitungen), statische Mitglieder nur an der Klasse, Instanzmitglieder nur an
Objekten (an `this.` beide), der Typ des Empfängers auch aus `var`, einer globalen Variablen, einem Lambda; die eigenen Namen und genaue Präfixe
zuerst, die Interna der Bibliotheken (kleiner Anfangsbuchstabe) zuletzt, die Helfer des Markup-Generators (`fx...`) nie. Nach einem Cast (`x!`, `x$`, ein Suffix, das seinen Wert berührt - nicht das Nicht `!x`, nicht `!=`) und einer typisierten Kopie (`copy!`,
`copy$`, `flat!`) kommen nur Typen ([TYPING](TYPING.md) 4.2.1, 4.9; nicht im C#): nach `!` die Typwörter, die Breiten (`int[8]`, `float[32]`), die
Arrays (`int[]`, `byte[]`, `int[8][]`), die Klassen, Interfaces und Enums und die Namensräume; nach `$` nur, was sich schneiden lässt (`int`,
`float`, `byte`, `word`, `char`, die Breiten); nach `copy!`/`copy$` die Arrays und die Klassen (`List`, `Dictionary`). Geprüft:
`tests/ide/serve-cast-completion`. Die Prüfung vergleicht
jede Liste (Text, Art, Punkte, Detail, Reihenfolge) mit der von spark im eigenen Prozess.

## Refactoring: Umbenennen und Verschieben mit Bereich

Fähigkeit `refactor` (additiv; geprüft von `tests/ide/serve-rename-scope`, `serve-move`, `serve-refactor-path`). `rename` und die neue Anfrage `move` ändern
nichts - sie liefern die Stellen; angewendet wird im Client (spark: *Bearbeiten > Refactoring*, alle Dateien oder keine).

**Bereich.** Hat eine Anfrage `scope`, ist die Antwort die ausführliche (ohne `scope` bleibt sie byte-gleich der von `rename` oben - die Clients vor `refactor`):

| `scope` | gesucht in |
|---|---|
| `project` | dem Projekt des Dokuments (seine Dateien); Namen, die in einer Bibliothek stehen, werden verweigert |
| `solution` | der Solution: den Projekten und Bibliotheken, die `inSolution` sind, und allen Projekten, die sie benutzen |
| `path` | dem Ordner `root` (Pflicht, ein absoluter Pfad; in spark: die Solution, änderbar): allen Projekten, die serve kennt, und jedem `.fireproj` darunter, das es nicht kennt (geplant mit `pjPlanNoGenerate`, ohne Generatoren zu starten; nicht lesbare stehen in `skipped`) |

Dateien unter `root`, die zu **keinem** Projekt gehören (lose `.fire`-Dateien), werden nie still geändert: ihre Stellen kommen getrennt in **`loose`** (nur
Namensgleichheit der Token, keine Auflösung - ein Vorschlag, in spark abgehakt = aus), und nur bei `rename`.

**Antwort von `rename`** (zusätzlich zu `name`, `newName`, `path`, `line`, `count`, `edits`, `refused`): `kind` (`class`, `interface`, `enum`, `record`, `actor`,
`unit`, `method`, `field`, `property`, `enumMember`, `namespace`, `parameter`, ...), `scope`, `root`, `files`/`projects` (wie viele Dateien/Projekte durchsucht wurden),
`hintCount`/`hints` (Vorkommen des Namens als ganzes Wort in Strings und Kommentaren - `kind` `string` oder `comment`, auch in `$"..."`-Ausdrücken; nie ersetzt, nur
gezählt), `loose`, `skipped`, und **`conflict`** (Text, wenn der neue Name an der Stelle schon vergeben ist: ein Typ oder Namespace gleichen Namens, ein Mitglied im
selben Besitzer, ein Enum-Mitglied; dann `count` 0 und `edits` leer - nichts wird still überschrieben; Überladungen sind kein Konflikt).
Neue Ziele: **Enum-Mitglieder** (an der Deklaration und an jeder Nutzung) und **Namespaces** (ein Segment des Namens in `namespace A.B`, in `#using` und in
qualifizierten Namen; ein Namespace der Standardbibliothek wird verweigert).

**Markup (`.fxml`).** In den `.fxml`-Dateien der durchsuchten Projektordner werden Stellen mit `"kind":"markup"` angehängt: der Methodenname in `On...="Name"`, wenn
die Klasse von der `Class` der Datei erbt, Typnamen in `{Expr A.B.C}` und das Attribut `namespace=`. **Code-Behind** (`tests/ide/serve-rename-markup-class`): wird die Klasse umbenannt, die eine `.fxml` als `Class` nennt (gleicher Namespace wie `namespace=`), ist der Wert von `Class` eine Stelle; die Basisklasse, die das Markup dafür erzeugt (`<Class>Base`, ohne `Base=`), folgt mit `newText` `<Neu>Base` an jeder Stelle des Bereichs, die auf nichts anderes auflöst (auch `Ns.<Class>Base`) - ebenso, wenn die Klasse von `<Class>Base` erbt und keine Klasse dieses Namens deklariert ist (das Markup nennt schon den neuen Namen). Gibt es `<Neu>Base` schon, ist das ein `conflict`. Mit `Base=` bleibt der Name der Basisklasse. **`{Binding Pfad}`**: der erste Pfadteil (und je Segment `A.B`, soweit der Typ ableitbar ist) wird umbenannt, wenn das Ziel ein Feld oder eine Eigenschaft ist und der DataContext der Markup-Klasse ableitbar ist - alle `SetDataContext(new T(...))` der Klasse nennen denselben Typ `T`; die Segmente folgen den Mitgliedern von `T`. `ElementName=`, `<DataTemplate>` und ein nicht ableitbarer DataContext erzeugen keine Stelle, nur einen Hinweis (`kind` `markup`).

**Interpolation.** In `$"...{ausdruck[:format]}"` werden Namen als Stelle ersetzt (`{{`/`}}` und das Format nach dem obersten `:` sind Text): ein einzelner Name, der auf die Deklaration auflöst (Lokale, Mitglied, Typ), und `this.Name`. Namen nach einem anderen Punkt (`p.Name`) und alles, was sich nicht auflösen lässt, bleiben Hinweise (`kind` `string`).

**`move`**: `{"path","offset","namespace","scope"[,"root"]}` - `namespace` ist ein Namespace-Name (`""` = der globale). Ziel: eine Klasse, ein Interface, ein Enum (nicht
erzeugt). Antwort: `name`, `from`, `to`, `newKey` (voller Name danach), `path`, `line`, `kind`, `count`, `edits`, dazu die Felder des Bereichs. **Jede Stelle von `edits` hat
`newText`** (der Text ersetzt die Strecke `offset`/`length`): die Deklaration wird aus ihrem Block geschnitten (leere Namespace-Blöcke gehen mit; ist sie das Einzige in
einem Block, wird nur dessen Kopf ersetzt) und als `namespace NEU { ... }` ans Dateiende gesetzt (um eine Stufe eingerückt, Zeilenende der Datei); die Nutzungen bekommen den
kurzen Namen, wenn der neue Namespace dort sichtbar ist (innerhalb von ihm oder darunter, oder per `#using`), sonst den vollen Namen; Typen, die der verschobene Text vom alten
Namespace her kurz benutzte, werden voll qualifiziert. `refused`: schon in diesem Namespace, außerhalb des Bereichs deklariert; `conflict`: `NEU.Name` gibt es schon (als Typ oder
Namespace). Nicht bewegt werden `class extends`, Units, erzeugte Typen.

**Prüfungen beim Verschieben** (nichts wird geschrieben, `conflict` sagt warum; `count` 0): (a) E4062 - nach dem Verschieben sieht eine Stelle (über Namespace-Kette und `#using`) zwei Typen gleichen Kurznamens aus verschiedenen Namespaces; (b) der erste Teil des vollen Namens (`Geo` in `Geo.Shape`) würde an einer Stelle durch eine Lokale, einen Parameter, ein Mitglied, einen Typ, eine globale Variable oder einen Namespace-Namen der Umgebung verdeckt - dort wird der volle Name als `global.Geo.Shape` geschrieben (`global.Ns.Typ` ist gültig, der Resolver löst Namespace-Namen nach `global.` auf; Test `tests/cases/native/1595`); ein schon geschriebenes `global.Geo.Shape` wird mit umgeschrieben und behält `global.`. Nur wenn auch `global` an der Stelle verdeckt ist (Lokale, Mitglied, Typ, Namespace oder globale Variable dieses Namens), bleibt es ein Konflikt (`conflict`, nichts wird geschrieben); (c) Namen in Strings (`Type.Of("A.B")`, Reflexion) bleiben unberührt und zählen als Hinweise (`hints`). Geprüft von `tests/ide/serve-move-checks`, `serve-move-global`, `serve-move-comment` und `serve-rename-binding`.

## Beispiel

```
-> {"id":1,"method":"initialize","params":{"debounce":250}}
<- {"id":1,"result":{"server":"forge-c","protocol":1,"capabilities":["diagnostics","completion",...]}}
-> {"method":"open","params":{"path":"/p/a.fire","version":1,"text":"class A { int n }\nvar a = new A()\na."}}
-> {"id":2,"method":"completion","params":{"path":"/p/a.fire","offset":36}}
<- {"id":2,"result":{"replaceStart":36,"items":[{"text":"n","kind":"field","score":0.3,"detail":"Field : int"}]}}
   ... 250 ms später:
<- {"method":"diagnostics","params":{"path":"/p/a.fire","version":1,"stale":false,"ms":21,"items":[...]}}
-> {"method":"change","params":{"path":"/p/a.fire","version":2,"edits":[{"offset":36,"removed":0,"text":"n"}]}}
-> {"id":3,"method":"shutdown"}
<- {"id":3,"result":null}
-> {"method":"exit"}
```

## spark

`ServeClient` startet `forge-c serve` (gefunden über `FIRE_FORGE_C`, neben spark, sonst aus `native/forge/forge.c` mit dem C-Compiler der
Maschine gebaut, einmal, in einen Cache nach den Quellen) mit der Prelude von spark (`--tables`) und dem Paketspeicher (`PackageStore.Default`).
`ServeDocuments` hält die Kopie jedes Dokuments auf dem Server im Gleichschritt (ein Edit je Abgleich: die geänderte Mitte zwischen gleichem
Anfang und Ende), schickt die Kontextdateien des Index (`includes`) und die Projekte der Analysen (die Dateien und Bibliotheken eines
`BuildPlan`, nur wenn sich einer ihrer Texte änderte). Über das Protokoll gehen: die Vervollständigung (`ScriptEditorControl`), die Diagnosen
(`DiagnosticsJob` des Editors und `AnalyzeDocumentJob` des Hauptfensters rufen `diagnose` aus ihren Hintergrundprüfungen), die
Markup-Vervollständigung (`MarkupEditorControl`, wenn der Server sie kann), die Tooltips der `///`-Kommentare (`hover`), der Tooltip eines Aufrufs
(`signature`) und der Sprung zur Definition (`definition`; findet der Server nichts, sucht spark noch in den `#include`ten Dateien).

Seit M3 ([ROADMAP_C_PORT.md](../ROADMAP_C_PORT.md)) gibt es nur noch diesen Weg: der eigene Prozess (`ScriptSymbolIndex`, `CompletionEngine`,
`NavigationEngine`, `LiveDiagnostics` mit dem C#-Frontend, `FIRE_SPARK_LANG=inproc`) ist mit dem C#-forge entfernt. Startet der Server nicht, gibt es keine
Vervollständigung und keine Analyse beim Tippen. Gefunden wird forge wie alles, was spark von forge braucht (`tools/spark/services/00_core.fire`: `FIRE_FORGE`, neben spark, sonst im `PATH`); die Prelude ist die von forge (`native/tables` neben ihm), nicht mehr ein Ordner, den spark schreibt.
Die Prüfung eines ganzen Projekts (die Fehler der Dateien, die nicht offen sind) war im C#-spark (entfernt am 22.12.2026) `diagnose` für jede Datei im Kontext des Plans
(`LiveDiagnostics.AnalyzeProjectFiles`: die Fehler mit ihrer Datei); `checkProject` (oben) ist der Weg von spark, der Test-Explorer fragt `tests` und lässt laufen mit `forge test --report json`.

Die Prüfungen ([FORGE_C.md](FORGE_C.md#forge-serve)): `FIRE_TESTS_ONLY=serve` (ServeTests: Entprellen, latest wins, `stale`, gemerkte
Ergebnisse, Edits, `resync`, Projekt mit Overlay, Fehler des Protokolls, die Diagnosen von zehn Fällen und von fünf Lagen eines Projekts - seit M3
gegen das, was der Fall sagen muss, nicht mehr gegen `LiveDiagnostics` im eigenen Prozess; dazu CompletionTests über das Protokoll),
`FIRE_TESTS_ONLY=editorchecks` (BackgroundCheckTests und der Protokollteil von ServeTests), `FIRE_TESTS_ONLY=completion`.
