# `forge plan --json`: das Modell eines Projekts oder einer Solution

Gebaut für [ROADMAP_IDE.md](../ROADMAP_IDE.md) I5/E11 ("forge liefert den Plan, spark schreibt die Projektdateien") und Spur 4
von Phase F0. Code: `native/forge/project/plan.c`.

```
forge plan --json <projekt.fireproj | solution.firesln> [--relative]
```

Was forge aus Projekt- und Solution-Dateien rechnet - dieselbe Rechnung wie `build` und `projectplan` (`pjWorkspaceOpen`, `pjPlanCreate` in
`project/workspace.c`) -, als ein JSON-Dokument auf stdout (eingerückt, UTF-8). Damit braucht spark kein eigenes Projektmodell: es liest den Plan und schreibt Änderungen an den Dateien selbst. Die Quellen werden dabei **nicht erzeugt** (der Plan nennt sie und
ihren Generator, er lässt keine Generatoren laufen). Pfade sind absolut, mit `--relative` relativ zum Ordner der angegebenen Datei (für Tests).
Exitcode 0; 1, wenn die Datei nicht zu lesen ist (die Meldung auf stderr); ein Projekt mit Fehlern ist kein Fehler des Befehls - seine Fehler stehen im Plan.

## Das Dokument

```json
{
  "format": 1,
  "workspace": "Raser",                     // der Name der Solution, eines einzelnen Projekts, sonst ""
  "solution": { "name", "path", "projects": [...wie geschrieben], "folders": [...], "startup": "Raser.Tool"|null, "settings": {...},
                "problems": [...], "buildActions": {...}, "items": [...], "actionFolders": [...] } | null,   // zu den Dateien neben den Projekten, siehe unten
  "startup": "Raser.Tool",                  // das Startprojekt (startup der Solution, sonst das erste Programm, sonst das erste Projekt), null: keins
  "buildOrder": ["Raser.Core", ...],        // die Projekte der Solution, die referenzierten vor denen, die sie brauchen
  "projects": [ <projekt>, ... ],           // die Projekte der Solution in ihrer Reihenfolge
  "generators": [ <generator>, ... ]        // die Tabelle der Generatoren: eingebaute, installierte, die der Bibliotheken (GENERATORS.md)
}
```

`items` der Solution hat die Form der `items` eines Projekts, mit Pfaden relativ zur Solution, aber nur die Dateien mit einer Wirkung: `asset`, `automation` und was ein Eintrag auf `ignore` setzt. Neben den
Projekten wird nichts übersetzt. Durchsucht wird der Ordner nur, wenn die Solution `buildActions` oder einen Ordner `automation/` hat, und darin nur die Ordner, die ein Eintrag nennt oder ein Muster treffen kann,
und `automation/`. `actionFolders` hat die Form der `folders` eines Projekts und enthält die Ordner, über deren Aktion ein Eintrag oder `automation/` entscheidet. `problems` nennt, was an ihren `buildActions` falsch ist.

Ein **Projekt**:

| Feld | Inhalt |
|---|---|
| `name`, `path`, `directory` | Name, die `.fireproj`, ihr Ordner |
| `type`, `import`, `namespace`, `standard` | `exe`/`library`; der Importname (`import` oder aus dem Namen abgeleitet); der Namespace seiner Klassen außerhalb eines Namespaces (eine Bibliothek, die keine Standardbibliothek ist: der Importname; sonst null); Standardbibliothek |
| `tag` | wofür das Projekt da ist, wie geschrieben (oder null); Publish kennt `installer` und `uninstaller` ([Projekte](../tools/projects.md#tags-uninstaller-and-installer)) |
| `inSolution`, `entry` | gehört zur Solution (nicht nur referenziert); die Einstiegsdatei oder null |
| `problems` | was an der Projektdatei falsch ist (auch `generators`, `spark`) |
| `references` | wie geschrieben: `{"project", "path" (aufgelöst), "name", "import" (des Ziels, null wenn nicht ladbar), "exists"}` oder `{"package", "version"}` |
| `files`, `testFiles` | die Quellen (die Muster und Ausschlüsse ausgewertet, die Generatoren der Packages mitgezählt), die Dateien der Tests (`testing/`) |
| `contentFiles`, `copyFiles`, `ignoredFiles` | was keine Quelle ist; was neben das Programm kopiert wird (`{"path", "target", "always"}`); was die Build-Aktionen auslassen |
| `win32Resources` | die `.rc`/`.res` mit der Aktion `build`, die in ein Programm für Windows gelinkt werden (ohne die, die eine andere `.rc` einbindet) |
| `items` | jede Datei des Projekts mit ihrer Build-Aktion (`path` immer relativ zum Ordner des Projekts): `{"path", "action": build/asset/ignore/automation/native, "by", "entry"?, "always"?, "includedBy"?}`; `by` sagt, woher sie kommt: `entry` (der Eintrag der Datei), `pattern` (ein Muster, auch aus `exclude`), `folder` (der Eintrag eines Ordners), `builtin` (der feste Ordner `native/`, `automation/`, `templates/`), `default` (`build`), `type` (der Dateityp passt nicht: `ignore`), `files` (nicht in `"files"` genannt); `entry` der Schlüssel dazu; `includedBy`: die `.rc`, die diese `.rc` einbindet oder neben der die `.res` liegt (sie wird nicht für sich gelinkt). Dateien in einem Ordner mit `ignore` stehen nicht darin, nur der Ordner in `folders` |
| `automation` | die Skripte: null, oder `{"build", "publish", "files", "needs": [{"kind", "name", "why"}], "problems"}` - `build` und `publish` das Skript oder null, `files` alle Dateien mit der Aktion `automation` (auch für die Simulation); die Solution hat dasselbe Feld ([Skripte](../tools/automation.md)) |
| `notes` | Hinweise, die auch der Bau ausgibt: Quelltext, der in `native/` oder `automation/` nicht übersetzt wird |
| `buildActions` | die Einträge wie geschrieben (Datei, Ordner mit `/` oder Muster -> Aktion, auch die alten Namen; `asset` mit `"always": true` als `copyAlways`) |
| `folders` | die Ordner: `{"path", "state": included/undecided/excluded, "reason", "entry", "action", "by", "actionEntry"?}`; `action`, `by` und `actionEntry` wie bei `items`; `state`, `reason` und `entry` sind die alte Einteilung (spark nimmt daraus nur, was `excluded` ist und warum); `entry`: der Eintrag, der den Ordner so entscheidet - bei `Listed` der Eintrag aus `includedDirectories`/`excludedDirectories` oder `buildActions` wie geschrieben (Name oder Muster), bei `Gitignore` die Zeile der `.gitignore`, bei `BuildOutput` (die Ordner `out`, `pub` und `native/out`: erzeugter Code und Build-Ausgaben, von forge selbst ausgeschlossen, immer `excluded`) null, bei einem Ordner innerhalb eines ausgeschlossenen der Eintrag (oder Pfad) des äußeren; sonst null |
| `syncGitignore` | `syncGitignore` der Projektdatei wie geschrieben: `true`, `false`, oder null (nicht geschrieben: die `.gitignore` wird abgeglichen, docs/tools/projects.md "Sync .gitignore") |
| `ownSettings` | die Einstellungen der Projektdatei (nur die gesetzten) |
| `defaultNamespace` | der Namespace neuer Code-Dateien des Projekts: `settings.defaultNamespace`, sonst der Projektname als Namespace-Name (`pjDefaultNamespace`, Regel in docs/tools/projects.md); nur die eigene Einstellung des Projekts, nicht die der Solution; null bei einer Standardbibliothek |
| `generators`, `spark` | die Teile der Projektdatei wie geschrieben (oder null) |
| `outputFolder`, `program` | wohin `build` schreibt (`out/<arch>`, diese Maschine, release; [Ordner](../tools/projects.md#build-folders)); `program` nur für ein Programm |
| `plan` | der Plan (unten) |

Der **Plan** eines Projekts (`pjPlanCreate`, ohne Tests):

| Feld | Inhalt |
|---|---|
| `errors` | die Fehler des Plans (eine Referenz auf ein Programm, ein fehlendes Projekt, ein Kreis, doppelte Importnamen, keine Dateien, ...) - ein Projekt mit Fehlern baut nicht |
| `sources` | `{"path", "generator"}` in der Reihenfolge der Übersetzung; `generator`: `fxml`, `biscuit`, `fdata`, die Klasse eines Generators eines Packages oder null |
| `packages` | die Referenzen auf Packages `{"package", "version"}` |
| `settings` | die Einstellungen, die gelten (die des Projekts über denen der Solution; `defines` und `noWarn` aus beiden) |
| `native` | die Natives des Projekts (`{"import", "project", "projectFile", "language", "sources", "platformSources", "platforms", "headers", "units", "functions": [{"name", "arguments", "c"|"cpp", "returns"?}], "linkLibraries"}`) oder null |
| `libraries` | die Bibliotheken, die es braucht (über andere hinweg), in der Form der Nachricht `project` von `forge serve`: `{"names", "import", "name", "namespace", "requires", "files", "projectFile", "inSolution"}` (`inSolution`: die Bibliothek ist ein Projekt der Solution - nur dann ändert `rename` von serve ihre Dateien), dazu `packages`, `settings`, `native`, `generators` |
| `libraryOrder` | die Importnamen der Bibliotheken in der Reihenfolge, in der sie übersetzt werden |
| `contentItems` | was mit dem Programm kopiert wird, auch aus den Bibliotheken |
| `packagePath`, `packageVersion` | eine Bibliothek: das Package, das `build` macht |

Kann der Plan gar nicht entstehen, ist `plan` `{"errors": ["<meldung>"]}`.

Ein **Generator** der Tabelle: eingebaut `{"builtin": "fxml"|"biscuit"|"fdata"|"model", "title", "files", "output", "extension"}`; eines Packages
`{"class", "title"?, "files", "output", "extension"?, "package", "import", "projectFile" (eine Bibliothek der Solution) | "installed": true, "options"?}`.

## spark

spark ruft `forge plan --json` beim Öffnen einer Solution und nach jeder Änderung einer Projekt- oder Solution-Datei (auch einer, die es selbst schrieb).
Die Bibliotheken eines Plans gehen unverändert an serve (`project` mit `libraries`), `checkProject` rechnet denselben Plan im Server selbst
(FORGE_SERVE.md). Geprüft: `tests/ide/plan-folders` (`entry` je Ordner, `syncGitignore`), `tests/ide/plan-build-output` (`out`, `pub` und `native/out` sind kein Quellcode, Grund `BuildOutput`), `tests/ide/plan` (ein Sample, ein Sample mit Markup, eine Solution in der Form von ruhrpott-raser mit Bibliotheken über
mehrere Stufen, Build-Aktionen, Inhalten, Tests und einem kaputten Projekt, `packages/Packages.firesln`), dazu die Generatoren in `tests/ide/generator-build`.
