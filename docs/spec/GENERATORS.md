# Generatoren von Packages (E8)

Status: **umgesetzt** (29.11.2026) für [ROADMAP_IDE.md](../ROADMAP_IDE.md#generatoren-und-der-build), Entscheidung E8 ("Generatoren werden von den
Plugins eingebunden") und Spur 4 von Phase F0. Code: `native/forge/tools/generate.c` (Tabelle, Übersetzen, Lauf, Cache, Befehle),
`native/forge/project/generators.c` (die Deklarationen im Projekt und im Manifest, ihre Prüfung), das Package `generator` (`packages/generator`,
die Schnittstelle in fire), `fire --sandbox` (`native/vm/fire.c`, `vm_lib.c`, `vm_pkg.c`). Für Autoren von Packages: [Generatoren in einem
Package](../packages/generators.md).

Ein **Generator** ist fire-Code einer Bibliothek: eine Klasse, die `Forge.ISourceGenerator` (Quelltext aus einer Datei) oder
`Forge.IResourceConverter` (die Bytes einer Ressource aus einer Datei) implementiert. Die Bibliothek erklärt ihn in ihrer Projektdatei, forge findet
ihn über das Manifest des installierten Packages oder über die Projektdatei einer Bibliothek der Solution, übersetzt ihn einmal zu einem Programm der VM
und lässt ihn dort laufen - im Build, bei `#include`, für Ressourcen, in der Analyse von `forge serve` und in `forge generate` (die Vorschau von spark).
Dieselbe Klasse läuft also überall; spark erzeugt nie selbst.

## Die Schnittstelle (`#import "generator"`)

```fire
namespace Forge {
    interface IGenerator { string[] Files() }                                                     // die Muster der Dateinamen ("*.fsm")
    interface ISourceGenerator : IGenerator { string Generate(string path, string text, GeneratorContext ctx) }
    interface IResourceConverter : IGenerator { byte[] Convert(string path, byte data[], GeneratorContext ctx) }
    class GeneratorContext { Path, FileName, Name, Project, Output, Options; Error/Warning/Info(line[, column], message); Option(name, otherwise); HasErrors }
    class GeneratorException : Exception { Line, Column }                                          // ein Fehler der Eingabe an einer Zeile
    class GeneratorDiagnostic { Severity, Line, Column, Message }
    class GeneratorHost { static Run(IGenerator, Resource request, Resource input) }               // was forge um den Generator baut
}
```

`Files()` muss zu den `files` der Deklaration passen: forge liest die Deklaration ohne Code zu laden, der Generator prüft die Datei noch einmal gegen
seine Muster (eine Datei, die er nicht nimmt, ist ein Fehler). Die Ausgabe muss allein von der Eingabe (Text bzw. Bytes, Pfad, Projekt, Optionen)
abhängen - forge merkt sie sich nach deren Hash.

## Die Deklaration (`generators` auf oberster Ebene)

In der Projektdatei einer Bibliothek (`.fireproj`) und, beim Packen übernommen, im `package.json`:

```json
"generators": [ { "files": ["*.fsm"], "output": "source", "class": "Fsm.Generator", "title": "State machine", "options": { "suffix": "Machine" } },
                { "files": ["*.vox"], "output": "resource", "extension": ".f3d", "class": "Vox.Converter" } ]
```

| Feld | | Regel (Meldung, wenn nicht) |
|---|---|---|
| `class` | Pflicht | der Name der Klasse, wie man sie von außen schreibt (`Fsm.Generator`); Namen aus Buchstaben, Ziffern, `_`, durch Punkte getrennt |
| `files` | Pflicht | mindestens ein Muster eines Dateinamens mit `*` und `?` (ohne `/`), ohne Rücksicht auf Groß-/Kleinschreibung; ein Muster nur einmal je Package |
| `output` | `source` (Standard) oder `resource` | |
| `extension` | | was die Ausgabe ist (`.f3d`), mit Punkt; für `forge generate -o` und spark |
| `title` | | für Listen |
| `import` | | der Import des Packages, der die Klasse hat (Standard: der erste des Packages, bei einem Projekt sein eigener); muss einer des Packages sein |
| `options` | | ein Objekt aus Texten, Zahlen und true/false - der Generator bekommt sie als Texte (`ctx.Option(name, otherwise)`) |
| `limits` | | die Grenzen des Prozesses (siehe "Grenzen"): `{"timeout": s, "memory": MB, "output": MB}`, ganze Zahlen ab 1, höchstens 3600 s, 65536 MB, 4096 MB |

Die eingebauten Generatoren (`.fxml`, `.biscuit`, `.fdata`, Modelle `.gltf`/`.glb`/`.fblocks`/`.fmesh`) gehen vor; ein Package kann sie nicht ersetzen.
Ein Programmprojekt hat keine Generatoren (eine Meldung). Geprüft wird beim Laden des Projekts (die Probleme des Projekts, der Build scheitert daran),
beim Packen (`pkValidate`) und von ember (`ember forge`, `ember install`: `tools/ember/manifest.fire`, Klasse `Extensions`, dieselben Meldungen).

Der Eintrag **`spark`** (ROADMAP_IDE "Beschreibung und Auffinden": `api`, `editors`, `commands`, `newFiles`, `settings`) wird von forge und ember
ebenso gelesen, geprüft (Pflichtfelder, Typen der Einstellungen und ihres Standards, `priority`, doppelte ids, ob eine Vorlage von `newFiles` existiert)
und unverändert ins Package geschrieben; benutzt wird er erst von spark. `spark.generators` mit Einträgen ist eine Meldung: Generatoren stehen oben.
`forge plan --json` und `ember list --json` geben beide Teile aus.

## Die Tabelle

forge hält eine Tabelle je Prozess (`gxDecls`, unter einer rekursiven Sperre - serve hat zwei Fäden):

* die **installierten Packages**: jedes `package.json` des Stores mit `generators`, einmal gelesen (serve: neu nach `invalidate`);
* die **Bibliotheken von Projekten**: jede Projektdatei einer Bibliothek mit `generators`, sobald forge sie lädt (`pjLoadProject`), und die
  Bibliotheken, die ein Projekt referenziert (über andere hinweg), **bevor** seine Dateien bestimmt werden - die Muster der Generatoren gehören zu den
  Dateien eines Projekts ohne `files` (`**/*.fsm` neben `**/*.{fire,...}`), und eine solche Datei ist eine Quelle wie `.fxml`. serve trägt die Bibliotheken
  einer `project`-Nachricht (`projectFile`) ein.

Die Generatoren einer Bibliothek gelten für den Prozess, nicht nur für die Projekte, die sie referenzieren (forge fragt "macht ein Generator Quelltext aus
dieser Datei?" ohne Projekt). Bibliotheken der Solution gehen vor den installierten. `FIRE_GENERATORS=off` schaltet die Generatoren der Packages ab.
`forge generators [<projekt|solution>] [--json]` zeigt die Tabelle.

## Übersetzen: einmal je Quelle

Für eine Deklaration schreibt forge ein kleines Programm in den Cache (`FIRE_GENERATOR_CACHE`, sonst `<LocalApplicationData>/fire/cache/generators`,
`programs/<schlüssel>/`):

```
generator.fireproj   {"name": "generator-host", "type": "exe", "files": ["generator.fire"], "references": [{"project": "<die Bibliothek>"}]}   (ein Projekt; ein Package: ohne)
generator.fire       #import "generator"  #import "fsm"  Forge.GeneratorHost.Run(new Fsm.Generator(), new Resource("request.bin"), new Resource("input.bin"))
request.bin, input.bin   zwei Platzhalter (eine Marke aus dem Schlüssel)
program.fbc          das Programm (mit Zeilentabellen) - oder error.txt: warum es nicht ging (für dieselben Quellen nicht wieder versucht)
```

Übersetzt wird es wie jedes Projekt (`pjWorkspaceOpen`, `pjPlanOrThrow`, `pjLink` für die VM); während dessen sind die Generatoren von Packages aus (die
Dateien eines Generators sind fire). Der **Schlüssel** (SHA-256) nimmt: die Quellen der VM (`nvSourceKey`), die Prelude, die Deklaration (Klasse, Import,
Ausgabe), die fire-Dateien, Projekt- und JSON-Dateien des Packages bzw. der Bibliothek und der Projekte, die sie referenziert, und Name, Größe und Zeit
jedes `package.json` des Stores (ein installiertes oder geändertes Package: ein neues Programm). Im Prozess bleibt das Programm im Speicher.

## Ein Lauf

Die beiden Ressourcen des Programms werden ersetzt (die Bytes der Datei `.fbc` an der Stelle der Marken: Länge als varint, dann der Inhalt - BYTECODE.md
4.8, die Ressourcen stehen dort roh), das Programm in einen eigenen leeren Ordner (`run/<pid>-<n>/`) geschrieben und gestartet:

```
fire --sandbox program.fbc        Umgebung: nur FIRE_END_WITH_PARENT=<pid von forge>, FIRE_GENERATOR=1; Ordner: der leere; stdin: /dev/null
```

* `request.bin`: Zeilen `mark <marke>`, `path <pfad>`, `project <name>` (das Projekt der Datei: die nächste `.fireproj` darüber), `output source|resource`,
  `option <name>=<wert>` (`\\`, `\n`, `\r` geschützt); `input.bin`: die Datei (ein Text als UTF-8, eine Ressource als Bytes).
* Ausgabe (stdout): `<marke> diag <severity> <line> <column> <message>` je Diagnose, dann `<marke> result` und der Text (bzw. `<marke> hex` und die Bytes
  hexadezimal) oder `<marke> failed`, dann `<marke> end`. Was der Generator selbst druckt, ist sein Log (`forge generate --json`: `log`). Die Marke ist je
  Lauf neu (aus Schlüssel, pid, Zähler, Zeit).
* Endet der Prozess ohne `end` (Absturz, Fehler der Runtime: die Fehlerausgabe ist die Meldung), an einer seiner Grenzen (Zeit, Speicher, Ausgabe -
  siehe "Grenzen") oder startet er nicht, ist das ein Fehler der Eingabe an Zeile 0.
* Eine Ausnahme im Generator fängt `GeneratorHost.Run`: `GeneratorException` mit ihrer Zeile und Spalte, jede andere als "the generator failed: ...".

Das **Ergebnis** (ok, die Diagnosen nach Zeile und Spalte, die Bytes) kommt nach dem Hash von Programm, Anfrage (ohne Marke) und Eingabe in
`obj/generated/<hash>.gen` des Projekts der Datei (der nächste Ordner mit einer `.fireproj` darüber), ohne Projekt in `results/` des Caches. Ein zweiter
Build, ein Undo zurück, serve nach spark: kein Prozess. Ein Lauf, der an eine Grenze stieß, wird nicht gemerkt (mit einer anderen Grenze geht er vielleicht durch).

### Warum ein Prozess und nicht libfirevm in forge

Beides wäre gegangen (EMBED.md); gewählt ist der Prozess, weil er robust ist: die Runtime der VM ist die des Prozesses (ein Lauf zur Zeit, kein Abbruch von
außen), ein Generator, der hängt oder abstürzt, nähme forge oder `forge serve` mit, und libfirevm ist ein eigener Bau (75 s) - `fire` liegt ohnehin neben
forge (`nvLocate`: neben forge, sonst im Cache gebaut). Der Preis: ein Prozess je Datei, die nicht im Cache ist (rund 20 ms), und die Werte gehen als Text.

## Die Sandbox

Ein Generator darf rechnen, sonst nichts (ROADMAP_IDE: kein Netz, keine Dateien außer der Eingabe und dem Kontext, kein Zustand zwischen Läufen):

1. **Beim Übersetzen** (`gxSandboxProblem`): das Programm importiert nur Packages ohne Natives (`json`, `linq`, `regex`, `reflection`, ... - nicht `io`,
   `net`, `process`, `filesystem`, `http`, ...; ein Package, das eines mit Natives braucht, ebenso nicht), keine Grafik, keine Natives von Packages, und
   es bettet keine Dateien ein (genau die zwei Ressourcen des Hosts: `new Resource("/etc/...")` in einem Generator wird abgelehnt - eine Ressource liest
   der Compiler beim Übersetzen). Ein Generator, der das nicht erfüllt, kann nicht benutzt werden (die Meldung nennt den Grund).
2. **In der VM**: `fire --sandbox` lädt keine native Bibliothek - `Library.Load` scheitert wie für eine fehlende, eine Bibliothek eines Packages wird nicht
   geladen; das Programm kann es nicht abschalten (eine Option der Befehlszeile, keine Umgebungsvariable).
3. **Der Prozess** (POSIX): leere Umgebung, ein leerer Ordner, keine Datei, die wachsen darf (`RLIMIT_FSIZE` 0), kein Core, `RLIMIT_CPU` (Zeitlimit + 1 s),
   eine Uhr von außen; unter Linux `PR_SET_NO_NEW_PRIVS` und ein eigener Netz-Namensraum ohne Schnittstellen (`unshare(CLONE_NEWUSER|CLONE_NEWNET)`, wo der
   Kernel es ohne Rechte erlaubt; sonst bleibt es bei 1 und 2), dazu die Grenzen unten (`RLIMIT_AS`, `RLIMIT_DATA`). Unter **Windows** läuft der Prozess in
   einem **Job-Objekt**: Speicher (`JOB_OBJECT_LIMIT_PROCESS_MEMORY`), genau ein Prozess (`ACTIVE_PROCESS` 1: kein Kind), beendet, wenn forge endet
   (`KILL_ON_JOB_CLOSE`), die CPU-Zeit, kein Fehlerfenster; die Umgebung nur mit `SystemRoot`; Uhr und Ausgabe wie unter POSIX.

Was bleibt: Rechenzeit und Speicher bis zu den Grenzen, und was die Prelude ohne Natives eines Packages kann (`Environment.Get` einer leeren Umgebung,
`print`).

### Grenzen

| Grenze | Standard | Deklaration | Umgebung | was geschieht |
|---|---|---|---|---|
| Zeit (Uhr; die CPU-Zeit eine Sekunde mehr) | 60 s | `limits.timeout` | `FIRE_GENERATOR_TIMEOUT` | der Prozess wird beendet: "the generator X (pkg) did not end within N s - ..." |
| Speicher (Adressraum) | 1024 MB | `limits.memory` | `FIRE_GENERATOR_MEMORY` | die VM bekommt keinen Speicher mehr: "the generator X (pkg) needed more than N MB of memory - ..." |
| Ausgabe (stdout und stderr zusammen) | 64 MB | `limits.output` | `FIRE_GENERATOR_OUTPUT` | der Prozess wird beendet: "the generator X (pkg) wrote more than N MB of output - ..." |

Die Deklaration eines Generators (in seinem Package oder seiner Bibliothek) setzt seine Grenzen, wenn er mehr braucht (ein großer Konverter) oder weniger
haben soll; eine Variable der Umgebung gilt darüber für alle Generatoren (eine Maschine, ein CI-Lauf, ein Projekt, dessen Build sie setzt); nie mehr als
3600 s, 65536 MB, 4096 MB (eine Variable mit mehr wird darauf gekürzt, eine Deklaration mit mehr ist ein Fehler). Eine getroffene Grenze ist eine Diagnose der Eingabe mit dem Namen des Generators, der
Grenze und wie man sie ändert (geprüft: tests/ide/generator-sandbox).

## Wo die Generatoren laufen

| Ort | was | Fehler |
|---|---|---|
| `#include "x.fsm"` (preprocessor.c über `fmIsGenerated`/`fmGenerateScript`, biscuitgenerator.c) | der erzeugte Quelltext an der Stelle; seine Zeilen sind die Zeile des `#include`, die Zeilen danach die der Datei ([FORGE_C.md](FORGE_C.md#zeilen-nach-include-29112026)) | ein Fehler des Präprozessors mit **der Datei der Eingabe** und ihrer Zeile (`x.fsm(3): error E2000: 'x.fsm': ... (line 3)`); Warnungen als Warnungen der Übersetzung |
| die Quellen eines Projekts (`pjIsSourceFile`, `pjIsMarkupFile`, `pjTryReadSource`) | eine `.fsm` ist eine Quelle wie `.fxml` | ein Fehler des Plans `lights.fsm: line 3: ...; line 5: ...`; Warnungen auf stderr |
| Ressourcen (`fcResourceAdded`, model/command.c) | `new Resource("x.rle")`: die Bytes des Konverters statt der Datei | ein Fehler des Präprozessors mit der Datei der Eingabe |
| `forge serve` | dieselben Wege in der Analyse; `checkProject` und `generate` (FORGE_SERVE.md) | wie oben, `file` die Eingabe |
| `forge generate <datei> [--overlay [<datei>=]<text>] [--project <p>] [-o <aus>] [--json]` | ein Generator für eine Datei - auch die eingebauten | `<datei>(<zeile>,<spalte>): error GEN: ...`, Exitcode 1 |

Eine `.fxml` mit `--project` wird gegen die Quellen des Projekts gebunden (`local:`, `DataType`; ihre Warnungen sind Einträge mit `severity` `warning`).

`forge generate --json`: `{"path","generator","output":"source"|"resource","ok","cached","text"|"base64","items":[{"line","column","severity","code":"GEN","message","file"}],"log"}`.
Ohne `--project` lädt `generate` das Projekt der Datei (die nächste `.fireproj` darüber), damit die Generatoren seiner Bibliotheken bekannt sind -
`generate` von serve ebenso (F4, einmal je Projektdatei; Parameter `project` wie `--project`): ein Client, der nur eine Datei eines Projekts
geöffnet hat, ohne `project`-Nachricht, bekommt, was ihr Generator macht (vorher: "no generator takes"). Das Overlay (`--overlay`, der `text` von
serve) gilt auch für die Modelle (`.fblocks`, `.fmesh`, `.gltf`): der Text des Editors wird umgewandelt, nicht die Datei auf der Platte (vorher
die Datei).

**In spark** (`tools/spark/app/Generators.fire`): eine Datei, die ein Generator eines Packages nimmt (die Tabelle von `forge generators --json
<projekt der datei>`), offen im Texteditor, erzeugt forge, während getippt wird (`IForge.Generate` mit dem ungespeicherten Text, 400 ms nach der
letzten Änderung); seine Fehler und Warnungen stehen mit Zeile und Spalte in der Fehlerliste (Quelle `generator`, Code `GEN`), *Ansicht > Erzeugte
Ausgabe* zeigt, was er macht (schreibgeschützt; bei einer Ressource ihre Größe). spark erzeugt nichts selbst.

## Prüfung

`forge conformance ide` (`tests/ide`): `generator-build` (ein Projekt mit `.fsm` und `.rle`, der Generator in einer Bibliothek der Solution: Tabelle,
Plan, Build, zweiter Build aus dem Cache, geänderte Eingabe, `generate` mit Overlay und `-o`, Fehler mit Datei, Zeile und Spalte, die eingebauten über
`generate`, `FIRE_GENERATORS=off`), `generator-installed` (gepackt, mit ember installiert, `#include`, Ressource, ein Fehler der Eingabe beim `#include`,
die Vorlagen des Packages, serve: `diagnose` mit `#include`, `generate`), `generator-sandbox` (`Library.Load`, eine Schleife ohne Ende, `new Resource`,
`io`, eine Ausnahme, der gemerkte Fehler), `manifest-check` (ember und forge: dieselben Meldungen für `generators` und `spark`, ein richtiges Package),
`serve-check` (`checkProject`), `serve-generate-project` (serve `generate` einer Datei eines Projekts ohne `project`-Nachricht), `generate-model-overlay`
(`generate --overlay` eines Modells: das Modell des Textes).

## Offen

* Ein Generator Dritter bekommt nur seine Datei; mehrere Eingaben (eine Datei, die eine andere liest) bräuchten einen Kontext mit erlaubten Dateien.
* Windows: Netz und Dateien sind nur durch 1 und 2 der Sandbox gesperrt (ein AppContainer fehlt); macOS ungeprüft.
* Seccomp (Systemaufrufe) unter Linux statt des Netz-Namensraums, der in Containern oft nicht erlaubt ist.
