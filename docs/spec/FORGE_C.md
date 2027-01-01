# forge in C (`native/forge`)

forge, der Compiler von fire, ist ein C-Programm. Diese Seite beschreibt seinen Aufbau: welche Teile es gibt, wie eine Quelle durch sie geht, welche
Datenstrukturen sie teilen und welche Regeln für eine Änderung gelten. Was die Befehle und Optionen tun, steht in [forge.md](../tools/forge.md); das
Format der Programmdatei in [BYTECODE.md](BYTECODE.md), der erzeugte C-Code in [NATIVE_BACKEND.md](NATIVE_BACKEND.md), die Sprache in [SPEC.md](SPEC.md).

`forge-c` heißt das Programm im Bau des Repositorys, `forge` in einer Installation. Es ist dasselbe.

```
cc -O2 -fwrapv native/forge/forge.c -o forge-c -lm -lpthread
```

`forge.c` ist die **eine Übersetzungseinheit**: sie bindet jede andere Datei mit `#include` ein. Darum sind fast alle Funktionen `static`, und die Reihenfolge der
`#include` in `forge.c` ist die Reihenfolge der Abhängigkeiten. `libm` braucht forge, weil es konstante Ausdrücke einer Umrechnung (`coerce ... => value ^ 2`)
beim Übersetzen rechnet, `-lpthread` für `serve` und den Builder. `-fwrapv` gehört zu jedem Bau mit gcc, clang und MinGW ([BUILDING.md](../BUILDING.md#forge-c-alone)).

## Der Weg einer Quelle

```
x.fire ──▶ Präprozessor ──▶ Lexer ──▶ Parser ──▶ Resolver ──▶ Typprüfung ──▶ Bytecode-Compiler ──▶ Linker
           (#if, #include,   Token     Baum       Namen,        Typen,          Funktionen,          das gelinkte
            Direktiven)                           Bezüge        Warnungen       Klassen              Programm (FcLinked)
                                                                                                        │
              ┌─────────────────────────────────────────────────────────────────────────────────────────┤
              ▼                                                                                         ▼
     Programmdatei .fbc ──▶ die VM `fire`, auch hinter ihr gepackt                      Generator ──▶ C ──▶ C-Compiler
```

Ein Programm besteht für den Linker immer aus mehreren Quellen: der Prelude (`native/tables/prelude.fire`), den Preludes der importierten Packages, den
Bibliotheken des Projekts und den eigenen Dateien. Alle gehen gemeinsam durch Parser, Resolver, Typprüfung und Compiler - es gibt keine getrennt übersetzten
Einheiten des Frontends. Eine Bibliothek ist eine eigene Einheit erst im erzeugten C (die [Module](#die-module)).

| Stufe | Dateien | Einstieg | Ergebnis |
|---|---|---|---|
| Präprozessor | `preprocessor.c`, `conditional.c` | `fcPreprocess` | `FcProcessed`: der Text ohne Direktiven, die Direktiven, die Zeilen-Zuordnung |
| Lexer | `lexer.c` | | Token mit Zeile, Spalte, Einheit |
| Parser | `parser.c` | `fcParseMultiple` | der Baum (`ast.h`) |
| Resolver | `resolver.c` | | je Name seine Bedeutung (lokal, Feld, Klasse, global ...), die Reihenfolge der statischen Initialisierer |
| Typprüfung | `typechecker*.c`, `setterclaims.c` | | Diagnosen `TC...`; Tabellen für den Compiler |
| Compiler | `compiler.c`, `compiler2.c`, `compilertrees.c` | | `FunctionProto` und `Chunk` je Funktion, `ClassMeta` je Klasse |
| Linker | `linker.c`, `project/linkplan.c` | `fcLinkFile`, `pjLink` | `FcLinked` |
| Programmdatei | `programfile.c`, `programread.c` | `fcProgramFileWrite` | `.fbc` |
| Generator | `gen/` | `fgLinkNativeKind` | das C des Programms |
| Builder | `build/` | `nbBuild`, `nvPack` | das Programm |

`fcCompileFrontend` ist der Weg bis einschließlich der Typprüfung; ihn nehmen `forge diagnostics` und die Analysen von `serve`.

## Die Regeln

* **Kein globaler Zustand.** Alles hängt am Kontext einer Übersetzung (`FcCtx`): seine Arena, seine Diagnosen, die Tabellen der Stufen. Jede Übersetzung hat
  ihren eigenen. Deshalb können in `serve` mehrere Threads gleichzeitig übersetzen, und ein Wirtsprogramm kann forge als Bibliothek benutzen. Was für den
  ganzen Prozess gilt (Optionen der Befehlszeile wie `--stacktrace`), heißt `fcProcess...` und ist die Ausnahme.
* **Kein `exit`.** Ein Fehler ist eine Ausnahme auf dem Kontext und kommt beim Aufrufer an. Nur `main` beendet das Programm.
* **C, das jeder Compiler nimmt**: gcc, clang, MinGW, MSVC, TinyCC. Keine Erweiterungen von GNU, keine Felder variabler Länge. `long` hat unter Windows 32 Bit -
  Rechnungen nehmen `int64_t`.
* **Die Reihenfolge der Auswertung** von Argumenten ist in C offen. Wo zwei Argumente eines Aufrufs etwas tun (eine Nummer vergeben, eine Zeile schreiben),
  stehen sie vorher in lokalen Variablen. Sonst hinge die Ausgabe vom C-Compiler ab.
* **Die Ausgabe ist deterministisch**: `dict.c` behält die Einfügereihenfolge, Mengen werden vor dem Schreiben geordnet. Der Cache der Programme und die
  Baseline der Tests beruhen darauf, dass dieselbe Quelle dasselbe C und dieselbe `.fbc` ergibt.
* **`packages/forge/native/libforge.c` ist erzeugt**: forge als eine einzige C-Datei. Nach jeder Änderung unter `native/forge` neu schreiben mit
  `forge-c amalgamate packages/forge/native/libforge.c` (`--check` prüft). Siehe [forge als Bibliothek](#forge-als-bibliothek).

Viele Bezeichner und Kommentare im Code nennen Begriffe aus .NET (`StringComparer.Ordinal`, `Utf8JsonWriter`, `RuntimeClass`). forge hatte einen Vorgänger in
C#, dessen Meldungen und Ordnungen es beibehält; mehr ist zum Verstehen des Codes daraus nicht nötig.

## Datenstrukturen des Frontends

`forge.h` hat den Kontext und was jeder Teil braucht, `ast.h` den Baum.

* **Texte.** Eine Quelle wird einmal in UTF-16-Einheiten dekodiert (`FcU16`); Spalten und Längen zählen in Einheiten, weil die Zeichen von fire Einheiten sind. Jeder
  andere Text ist "fc8": jede Einheit als ihre UTF-8-Folge, ein Surrogat einzeln (3 Byte), die Einheit 0 als `C0 80`. So sind Lexeme nullterminiert und mit
  `strcmp` vergleichbar, ohne dass etwas verloren geht. Erst die Ausgabe (`fcOut8`) macht UTF-8 daraus, ein einzelnes Surrogat wird U+FFFD.
  `unicode.inc` nennt die Buchstaben und Ziffern (Unicode 15.1, als Bereiche).
* **Speicher.** Knoten, Listen und Texte einer Übersetzung kommen aus der Arena des Kontexts und verschwinden mit ihm (`native/base/fire_base.h`); wachsende Puffer
  (`FcBuf`) sind `malloc`.
* **Listen und Tabellen**: `FcList` (NULL ist "keine Liste", eine leere Liste ist etwas anderes), `dict.c` mit Schlüsseln aus Text, Zeigern oder einer eigenen
  Gleichheit.
* **Ausnahmen**: `fcThrow` springt mit `longjmp` zum innersten `FC_TRY`; `FC_CATCH` sieht `ctx->err` mit der Art (`FC_ERR_RESOLVE`, `FC_ERR_TYPECHECK`,
  `FC_ERR_COMPILE`, `FC_ERR_LINKER`, `FC_ERR_MARKUP`, `FC_ERR_NATIVE`, ...), dem Text, der Zeile, der Quelle und bei gesammelten Fehlern der Liste. Ein lokaler Wert,
  der über ein `setjmp` hinweg gebraucht wird, muss `volatile` sein oder in einer eigenen Funktion stehen. Die Aufräumarbeiten des Parsers sind ein Stapel: nach
  einer gefangenen Ausnahme laufen sie bis zur Tiefe des `FC_TRY`.
* **Diagnosen** (`diag.c`): der Sammler nimmt Warnungen und Fehler mit Code (`native/tables/errors.def`), Quelle und Zeile, kennt die mit `#warn` geschalteten Codes und
  meldet jede einmal. Resolver, Typprüfung und Compiler halten nicht beim ersten Fehler an: sie fangen je Anweisung und Mitglied und werfen am Ende einen Fehler mit
  allen. Der Parser hält beim ersten Fehler an.
* **Der Baum**: ein Struct je Knotenart mit einem gemeinsamen Kopf (`FcExpr`: Art, Zeile; `FcStmt`: Art, Quelle, Zeile), angelegt mit `FC_NEW`. Die Tabellen der
  Typprüfung haben den Zeiger des Knotens als Schlüssel - ein kopierter oder vom Compiler neu gemachter Knoten hat darin keinen Eintrag. Eine neue Knotenart kommt nach
  `ast.h`, in ihre Ausgabe in `ast.c` und in den Gang über den Baum (`fcWalkExpr`, `fcWalkStmt`).
* **Typen**: `FcST` ist ein statischer Typ der Typprüfung (Art, Klasse, Element, Signatur, Typargumente, Einheit), unveränderlich, verglichen mit `stEq`. `FcTypeRef` ist
  ein geschriebener Typ (`typeref.c`).
* **Einheiten**: `units.c` definiert sie (`#unit`, Dimensionen, Faktor, Offset, Umrechnungen), `unitv.c` rechnet mit ihnen als Wert (Multiplizieren, Teilen, die Namen
  zusammengesetzter Einheiten).

<a id="zeilen-nach-include-29112026"></a>

### Zeilen nach `#include`

`#include` setzt den Text einer Datei an die Stelle der Zeile. Lexer und Parser zählen die Zeilen dieses Textes. Hinaus geht immer Datei und Zeile, wie sie der
Benutzer sieht:

* **Die Zuordnung** (`preprocessor.c`, `FcLineMap` an `FcProcessed`) nennt für jede Zeile, die der Präprozessor schreibt, die Datei (0: die Quelle selbst, k: die k-te
  eingefügte) und ihre Zeile dort - auch verschachtelt, auch für Direktiven und weggelassene `#if`-Zweige. Ein **erzeugtes Skript** (`#include` einer `.fxml`,
  `.biscuit`, `.fdata` oder der Eingabe eines Generators eines Packages) hat keine eigenen Zeilen: jede ist die Zeile des `#include`. Ohne ein `#include`, das etwas
  einfügt, gibt es keine Zuordnung.
* **Der Baum behält die Zeilen des Textes**: Quelle und Zeile sind dort eindeutig. Umgerechnet wird, wo eine Zeile hinausgeht, mit `fcLineOrigin`.
* **Diagnosen** nennen die Zeile der Datei; liegt sie in einer eingefügten Datei, deren vollen Pfad.
* **Die Zeilentabellen** (`fcChunkMarkLine`) führen eine eingefügte Datei als **Quelle für sich** hinter denen des Programms. So zeigen Stack-Traces, der Debugger und
  `#line` im erzeugten C die richtige Datei und Zeile. Einen Hash hat sie in der Programmdatei nicht: der Debugger vergleicht die Hashes mit den Quellen, aus denen gebaut wurde.

Fälle: `tests/ide/include-lines`, `tests/cases/trace/0190`.

### Was die Typprüfung dem Compiler hinterlässt

Die Typprüfung beweist Dinge, mit denen der Compiler kürzeren Code schreibt. Sie liegen in Tabellen nach Knoten:

* wo ein Wert zur Laufzeit geprüft werden muss (Einheiten, die Wächter typisierter lokaler Variablen) - und wo nicht;
* die Umrechnung zwischen Einheiten, die schon beim Übersetzen feststeht;
* welche Überladung ein Aufruf trifft, damit die VM nicht sucht;
* die Typargumente von generischen Methoden und Klassen;
* die Lambdas, die Ausdrucksbäume sind (`lambda expression<T>`, `compilertrees.c`);
* was `defined` ist, ohne dass es da steht: Parameter, Rückgaben und Felder privater oder nicht exportierter Teile, die nie `undefined` bekommen.

Zum Suchen eines Fehlers lassen sich die Herleitungen abschalten: `FIRE_NO_DERIVE=1`, `FIRE_INFER_UNINITIALIZED_DEFINED=0`, `FIRE_NO_OVERLOAD_HINTS=1`,
`FIRE_ANCHOR_AT_RUNTIME=1`.

### Der Linker

`fcLinkFile` linkt eine Datei, `pjLink` (`project/linkplan.c`) Projekte und mehrere Dateien. Beide tun dieselben Schritte: Direktiven eines Builds anwenden (`#import`,
`#intwidth`, `#debug`, ...), die Preludes der Importe vor die Quellen setzen, übersetzen, dann das Programm zusammenstellen.

* **Packages** liest er aus dem Ordner der installierten Packages (`FIRE_PACKAGES`, sonst `Packages/` neben forge): je Package die `package.json` mit seinen Importen,
  Preludes und Natives. Ein Projekt mit eigenen Natives legt sich als Überlagerung über diesen Ordner.
* **Natives** haben Indizes in der Reihenfolge von `natives.def`, danach die Brücken (`bridges.def`) und die Funktionen der Packages, wie sie importiert werden.
* **Ressourcen** (`new Resource("...")`) kommen als Bytes ins Programm; ein Modell (`.gltf`, `.glb`, `.fblocks`, `.fmesh`) wird dabei zur Modelldatei von fire (`model/`).
* **Die Feature-Stufe** des Programms ist die höchste der benutzten Teile ([BYTECODE.md](BYTECODE.md#formatversion-und-feature-stufe)).
* **Der Testtreiber** (`tools/testdriver.c`): `forge test` lässt die Anweisungen der obersten Ebene weg und hängt eine erzeugte Quelle an, die die Tests aufruft.

## Dateien

### Frontend

| Datei | Inhalt |
|---|---|
| `forge.h`, `util.c` | Kontext, Texte, Listen, Ausnahmen, Dateien lesen, Zeichenklassen |
| `diag.c` | Diagnosen und ihr Sammler; die Meldungen über laufende Schritte (`fcMonitorStep`) und Hintergrundarbeit (`fcBgBegin`) für Werkzeuge |
| `dict.c` | Tabellen und Mengen in Einfügereihenfolge |
| `lexer.c`, `conditional.c`, `preprocessor.c` | Lexer; `#if` und seine Ausdrücke; Zeilen, Direktiven, `#using`, `#include` |
| `units.c`, `unitv.c` | Einheiten: Definition und Rechnung |
| `ast.h`, `ast.c`, `parser.c`, `typeref.c` | Baum und seine Textausgabe, Parser, geschriebene Typen |
| `resolver.c` | Namen, Bezüge, statische Initialisierer (`E4073`, `E4078`, `E4079`) |
| `mapping.c` | `map!T x`: findet die Quelle jedes Zielfelds (TC075) und schreibt je Typpaar eine fire-Methode; das Frontend läuft danach ein zweites Mal (nur in Programmen mit `map!`) |
| `typechecker.c`, `typechecker1.c` ... `typechecker4.c` | Typprüfung: Typen, Zuweisbarkeit, Mitglieder, Überladungen (1), Ausdrücke, Aufrufe, Fluss, `take` (2 bis 4) |
| `setterclaims.c` | die Wege durch einen Setter: ob er den Besitz eines neuen Werts auf jedem Weg nimmt (`TC018`) |
| `driverwarn.c` | `E6004`: ein Package mit Gerätetreibern importiert, keiner angemeldet |
| `bytecode.c` | Opcodes, `Chunk`, `FunctionProto`, `ClassMeta`, `RuntimeClass`, Konstanten |
| `compiler.c`, `compiler2.c`, `compilertrees.c` | Klassen, Funktionen, Anweisungen; Ausdrücke, Aufrufe, Lambdas; Ausdrucksbäume |
| `linker.c` | Übersetzen und Linken einer Datei |
| `programfile.c`, `programread.c` | Programmdatei schreiben und lesen |
| `declindex.c` | der Deklarationsindex: Klassen, Mitglieder, Attribute von `.fire`- und `.fxml`-Dateien, ohne sie zu übersetzen |
| `format.c` | `forge format` ([formatter.md](../tools/formatter.md)) |

<a id="schritt-5"></a>

### Markup

`#include` einer Markup-Datei und die Projekte rufen einen Generator, der ein Skript in fire schreibt.

| Datei | Inhalt |
|---|---|
| `xml.c`, `json.c` | Leser für XML und JSON mit Zeile und Position in den Meldungen. Nicht unterstützt: DTDs mit eigenen Entities, andere Kodierungen als UTF-8 |
| `markupparse.c` | der fehlertolerante Parser der `.fxml` (`E8001` bis `E8012`) |
| `markupderive.c`, `markupdefs.c` | das Schema: abgeleitet aus dem Deklarationsindex der annotierten Packages (`[Markup]`, `[Content]`, ...), dazu wenige feste Einträge ohne Klasse |
| `markupbind.c`, `markupvalue.c`, `markupmodel.c` | Bind: der gelesene Baum gegen das Schema - Elemente, Werte, Namen, Ressourcen, Bindungen (ab `E8020`) |
| `fireuigenerator.c` | `.fxml` → Oberfläche |
| `biscuitgenerator.c` | `.biscuit` → Schaltplan; die Wahl des Generators |
| `datamodelgenerator.c` | `.fdata` → Datenmodell |
| `falstadimport.c` | Schaltungen von Falstads Simulator → `.biscuit` |

Bind braucht die Quellen der Packages: `FIRE_MARKUP_SOURCES`, sonst `packages/` des Repositorys oder `Source/` neben forge. Fehlen sie, ist jede `.fxml` der Fehler `E8090`.

<a id="phase-d-schritt-1-der-generator"></a>

### Generator (`gen/`)

Der Generator bekommt das gelinkte Programm und schreibt C. Wie der erzeugte Code aussieht und warum, steht in [NATIVE_BACKEND.md](NATIVE_BACKEND.md).

| Datei | Inhalt |
|---|---|
| `gen.h` | der Generator `FgGen`, Funktionen, Klassen, der Fluss (`Flow`) einer Funktion, das Ziel |
| `cppgenerator.c` | Register: Funktionen und ihre Spezialisierungen, Klassen, Felder, Natives der Packages |
| `cppgenerator2.c` | das ganze Programm: Runden, Kopf, Tabellen, Verteiler, `fire_init`, Einstiegspunkte |
| `cppgenerator3.c` | eine Funktion: Fluss, zwei Durchgänge, Prolog, Regionen, Schatten der Slots |
| `cppgenerator4.c` ... `cppgenerator8.c` | ein Schritt je Opcode: Stapel und Variablen, Rechnen, Vergleiche und Sprünge, Aufrufe, Felder, `new`, Lambdas, Arrays, Besitz, Ausnahmen, Threads |
| `packed.c`, `cabi.c`, `overloads.c`, `selectors.c` | gepackte Felder, die C-Schnittstelle einer Methode, Überladungen, Selektoren |
| `reflection.c`, `json.c`, `trace.c`, `debug.c`, `stats.c` | Reflection und Probes, JSON, Stack-Traces, Debug-Builds, `--stats` |
| `packages.c`, `misc.c`, `support.c` | Manifest und C-Quellen der Packages, Konstanten, gemeinsame Hilfen |
| `modules.c`, `moddispatch.c`, `staticlinkage.c`, `plugins.c` | die [Module](#die-module) |
| `split.c` | das C eines Programms in mehreren Einheiten ([NATIVE_SPLIT.md](NATIVE_SPLIT.md)) |
| `native.c` | die Ziele, das Linken für ein Ziel, `forge cgen` |

**Runden bis zum Fixpunkt.** Was eine Funktion braucht (eine Klasse, eine andere Funktion, eine Spezialisierung), wird erst beim Erzeugen ihres Codes bekannt, und das kann den Code
schon erzeugter Funktionen ändern. Der Generator erzeugt darum das ganze Programm in Runden, bis sich keine Tabelle mehr ändert. Jede Funktion geht in zwei Durchgängen:
der erste sammelt den Zustand an den Sprungzielen, der zweite schreibt.

Die Dateien der Schritte (`cppgenerator4.c` bis `8.c`) arbeiten auf dem Zustand eines Schritts (`FgSC`) und kürzen ihn mit Makros ab (`d`, `f`, `st`, `ins`, `S(k)`, `Need(n)`),
die am Ende von `cppgenerator8.c` wieder aufgehoben werden.

<a id="phase-d-schritt-2-der-builder"></a>

### Builder (`build/`)

| Datei | Inhalt |
|---|---|
| `toolchain.c`, `provider.c` | die Toolchains, ihre Suche auf der Maschine, `toolchain.json`, `fire.native.json`; was geschieht, wenn keine da ist |
| `builder.c` | ein nativer Build mit linkage `source`: Dateien schreiben, Befehle, Einheiten nebeneinander (`FIRE_BUILD_JOBS`), Schnellbuild, Programm-Cache |
| `linkage.c`, `plugin.c` | linkage `static`/`shared` und `plugin` |
| `pch.c` | der vorkompilierte Kopf der Laufzeit |
| `pkglib.c` | die Bibliotheken der Natives für die VM: finden (im Package, `Prebuilt/`, gebaut) oder bauen |
| `cvm.c` | die Engine `vm`: das Programm `fire` finden oder bauen, ein Programm dahinter packen |
| `peres.c`, `desktop.c`, `bootimage.c` | Windows-Ressourcen, Desktop-Eintrag für Linux, das Boot-Image von `bios16` |
| `embedlib.c` | `build-embed`, `amalgamate` |
| `stats.c`, `command.c`, `tools.c` | der Bericht von `--stats`, die Befehle |

* **Programme starten**: unter POSIX `fork`/`execve`, unter Windows `CreateProcess` (`win32.h`).
* **Zeitstempel** von Toolchain und Cache nehmen `lstat`: der Compiler ist oft eine symbolische Verknüpfung.
* **Der Programm-Cache** hat als Schlüssel das erzeugte C, die Laufzeit, die Befehle und die Toolchain.
* **Die VM** sucht `cvm.c` in dieser Reihenfolge: `FIRE_VM_EXE`, neben forge mit passendem Stempel (`fire.key`), im Cache des Benutzers, sonst wird sie gebaut. Der Schlüssel
  ist der Hash ihrer Quellen und der Laufzeit. Hinter der VM stehen das Programm, die Bibliotheken seiner Packages, ein Index und der Fuß `FIREVMP1`.
* Findet forge keinen Compiler, fragt es nur an einem Terminal, ob es einen laden soll; sonst steht die Meldung da.

<a id="phase-d-schritt-3-projekte-solutions-pakete"></a>

### Projekte und Packages (`project/`)

| Datei | Inhalt |
|---|---|
| `projectmodel.c`, `projectfiles.c`, `workspace.c` | `.fireproj` und `.firesln`: Modell, Dateien und Muster, Bauordnung, Startprojekt, der Plan eines Builds |
| `linkplan.c` | der Linker mit einem Plan; `github:owner/repo` über `ember-lock.json` (forge liest sie nur, `ember` schreibt sie) |
| `manifest.c`, `fpk.c` | `package.json` und das Package-Format `.fpk` (ein Zip) |
| `standard.c`, `install.c` | die Standardpackages in den Store installieren, `forge install` |
| `command.c`, `publisher.c`, `cli.c` | `build` und `publish` von Projekten |
| `plan.c`, `generators.c` | `forge plan --json` ([PLAN_JSON.md](PLAN_JSON.md)), die Teile `generators` und `spark` |

Jeder Schritt eines Builds (Prüfen, Übersetzen, Bauen) läuft in einem eigenen `FcCtx`; die Warnungen gehen in einen gemeinsamen Sammler, damit jede einmal erscheint.
Die Installation der Standardpackages sperrt den Store mit einer Datei (`.source-lock`), ein Stempel je Ordner sagt, ob sich etwas geändert hat.

<a id="phase-d-schritt-4-der-rest-der-befehlszeile"></a><a id="phase-d-schritt-5-toolchains-herunterladen"></a>

### Werkzeuge (`tools/`, `model/`)

| Datei | Inhalt |
|---|---|
| `commands.c`, `usage.inc` | die Befehlszeile und ihre Hilfe; `run`, `bytecode`, `native`, `data`, `dump`, `stats`, `tables` |
| `report.c` | `--report json` ([forge.md](../tools/forge.md#the-report-for-tools)) |
| `testdriver.c`, `testrunner.c` | `forge test` |
| `dump.c` | ein Programm als Text |
| `generate.c`, `templates.c` | Generatoren von Packages ([GENERATORS.md](GENERATORS.md)), Vorlagen ([templates.md](../tools/templates.md)) |
| `setup.c` | Toolchains herunterladen |
| `conformance.c`, `conformance-steps.c` | die Fälle von `tests/` ([testing.md](../tools/testing.md#the-tests-of-fire-itself)) |
| `dist.c` | `package-dist` |
| `model/` | glTF, Block- und Netzmodelle → `.f3d` |

`forge run`, `forge test` und `forge data` führen das Programm nicht im eigenen Prozess aus: sie schreiben eine Programmdatei und starten `fire`.

**Downloads** (`setup.c`) gehen über das System, forge hat kein eigenes TLS: unter Windows WinHTTP, unter POSIX `curl` oder `wget`, `http://` über einen Socket (mit
`http_proxy`). Die Zips entpackt forge selbst; bei TinyCC prüft es den SHA-256. `FIRE_TOOLCHAIN_ANSWER=f` beantwortet die Frage ohne Terminal, für Tests.

<a id="die-module-linkage-staticshared-fire_modules1"></a><a id="linkage-plugin-der-generator-eines-plugins-und-buildplugin"></a>

## Die Module

Mit linkage `static`, `shared` und `plugin` (und `FIRE_MODULES=1` in einer Datei) bekommt jede Bibliothek ihr eigenes C, das über Programme hinweg im Cache liegt
([NATIVE_BACKEND.md](NATIVE_BACKEND.md#getrennte-übersetzung-linkage-roadmap-9)). Was dabei leicht falsch wird:

* **Eine Bibliothek kennt das Programm nicht.** Sie darf nichts nummerieren, was das Programm auch nummeriert: Klassen, Arrays einer Klasse, Sperren von Packages. Die Nummern
  vergibt das Programm oder die Laufzeit nach dem Namen; die Bibliothek nennt ihre Bedürfnisse in ihrer Schnittstellendatei (`.fireiface`).
* **Ein Ziel, das sonst `RegisterTargets` findet** (ein Verteiler, der nur an einer Stelle gebraucht wird), muss die Bibliothek selbst holen.
* **Zeiger auf Tabellen sind je Modul verschieden**: Typargumente werden nach Inhalt verglichen, nicht nach Adresse.
* **Die Schlüssel des Caches** nennen den Generator (`fgGeneratorIdentity`: die Zeit, zu der forge übersetzt wurde). Zwei verschiedene forges teilen keine Bibliotheken.
* **Globale Variablen**: beim ersten `fire` teilt das Programm seine Globals und die statischen Felder aller Module; ein Plugin teilt seine selbst.

## `forge serve`

Die Sprachdienste von spark als Prozess: eine JSON-Nachricht je Zeile über stdio. Das Protokoll, die Threads und die Zahlen stehen in [FORGE_SERVE.md](FORGE_SERVE.md).

| Datei | Inhalt |
|---|---|
| `serve.c` | das Protokoll, Dokumente, Projekte, Analyse im Hintergrund |
| `serve_index.c`, `serve_types.c` | der Index der Symbole aus den Token; der Typ eines Ausdrucks im Text |
| `serve_complete.c`, `serve_markup.c` | Vervollständigung in `.fire` und in Markup |
| `serve_nav.c`, `serve_refactor.c` | Hover, Signatur, Definition, Referenzen, Gliederung; Umbenennen und Umbauen |
| `serve_diag.c` | die Analyse: das Frontend mit den anderen Dateien des Projekts und seinen Bibliotheken |

Eine Analyse übersetzt alles in einem eigenen Kontext. Prelude und Bibliotheken werden nicht über Analysen hinweg gemerkt: Parser und Resolver hängen ihren Zustand an den
Kontext einer Übersetzung.

## forge als Bibliothek

`forge.c` mit `FIRE_FORGE_LIBRARY` hat kein `main`; `embed.c` gibt die Schnittstelle `native/abi/fire_embed.h` ([EMBED.md](EMBED.md)). `forge-c build-embed <ordner>` baut
libforge und libfirevm als Shared Libraries. Das Package [forge](../packages/forge.md) trägt libforge als eine C-Datei (`amalgamate`); `tools/forge.fire` ist damit ein
forge, das in fire geschrieben ist.

<a id="phase-d-schritt-6-conformance-und-die-distribution-ohne-net"></a>

## Eine Distribution

`forge-c package-dist <ordner>` (und `native/forge/package-dist.sh <ordner>`, das forge-c vorher baut) legt alles in einen Ordner, was forge zur Laufzeit braucht:

```
<ordner>/forge[.exe]                dieses forge-c
<ordner>/fire[.exe], fire-i32, ...  die VM und ihre fünf Varianten der Breiten, je mit .key
<ordner>/native/                    tables/, runtime/, abi/, platform/, vm/, base/
<ordner>/Source/                    die Standardpackages als Quellen
<ordner>/Prebuilt/<paket>/<rid>/    ihre Bibliotheken für diese Maschine
<ordner>/Templates/, Samples/       Vorlagen und Beispiele
<ordner>/libfireforge.so, libfirevm.so (+ .key)   mit --no-embed nicht
```

Gebaut wird für die Maschine, auf der es läuft. Die VM und `Prebuilt/` baut das forge des neuen Ordners selbst, ohne `FIRE_*`-Variablen - das prüft den Aufbau. `native/forge`
kommt nicht mit: libforge wird mit den Quellen des forge gebaut, das den Ordner macht.

forge findet seine Tabellen in `FIRE_TABLES`, sonst `../tables` oder `native/tables` neben sich; die Laufzeit in `FIRE_NATIVE_ROOT`, sonst `native/` neben den Tabellen; den Store in
`FIRE_PACKAGES`, sonst `Packages/` neben sich.

<a id="windows-als-host-phase-d-schritte-2-und-3"></a>

## Windows als Host

`win32.h` gibt den Teilen, die POSIX benutzen, dieselben Namen mit Win32: Ordner, `stat`, `rename` (ersetzt), `flock` (`LockFileEx`), `pthread_*`, Programme starten (`fwRun`:
`CreateProcess` mit zwei Pipes). MinGW und MSVC übersetzen es ohne Bibliothek von POSIX.

* Pfade sind innen UTF-8 mit `/`; ein Laufwerk gehört dazu (`C:/a/b`). Argumente, Umgebung und Dateinamen holt und gibt forge über die W-Funktionen, unabhängig von der
  Codepage: `fopen`, `stat`, `getenv` und die übrigen sind in forge Makros auf die aus `win32.h`. Was ein Compiler in der Codepage ausgibt, wird umgesetzt.
* stdout und stderr sind binär: kein CR vor LF.
* `msvc` findet forge auch ohne Developer Prompt: `vswhere` nennt das neueste Visual Studio, forge übernimmt die Umgebung seiner `vcvars64.bat` (`nbMsvcEnvironment`).
* Beim Abbrechen eines Builds beendet forge seine laufenden Werkzeuge nur unter Linux (`/proc`).
* Unter Wine auf Ubuntu ohne `TMPDIR` starten (`env -u TMPDIR`): Wine 9 bricht sonst jedes Programm mit `free(): invalid pointer` ab.

<a id="die-lücken-von-firetesting-geschlossen-23112026-nach-m3"></a>

## Prüfen

| Womit | Was |
|---|---|
| `forge-c conformance` | die Fälle von `tests/cases` in der VM und nativ, die Suiten `tests/ide`, `tests/linkage`, `tests/wine`, `tests/retro` |
| `forge-c tokens`, `ast`, `diagnostics` | was Lexer, Parser und Typprüfung aus einer Datei machen |
| `forge-c fbc <modus> x.fire`, `forge dump` | die Programmdatei; als Text zum Vergleichen |
| `forge-c cgen <optionen> x.fire` | das erzeugte C. Optionen mit `+` verbunden: `debug`, `performance`, `split`, `size`, `i32`, `f32`, `strip0` ... `strip3`, `t:<ziel>`, dazu vorn `modules`, `static`, `shared`, `plugin` |
| `forge-c buildplan <optionen> x.fire` | Befehle, Cache-Schlüssel und Dateien eines Builds, ohne ihn auszuführen; dazu `tc:<toolchain>`, `quick` |
| `forge-c projectplan`, `fpk`, `pkglibplan`, `peres`, `bootimage` | das Modell eines Projekts, ein Package, die Bibliothek eines Imports, die Ressourcen, das Boot-Image |

`tokens`, `ast`, `diagnostics`, `fbc`, `cgen` und `buildplan` nehmen statt einer Datei `--list <dateien.txt> --out <ordner>`: eine Ausgabe je Zeile der Liste. Zwei Stände von
forge vergleicht man so über das ganze Korpus - eine Änderung, die nichts ändern soll, ergibt dieselben Dateien. `tests/baseline` hält die Ergebnisse der Fälle fest
([testing.md](../tools/testing.md#the-baseline-testsbaseline)).
