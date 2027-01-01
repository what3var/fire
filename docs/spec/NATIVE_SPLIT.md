# Das C des Programms in mehreren Dateien

Der native Build kann das C eines Programms auf mehrere Übersetzungseinheiten verteilen: sie werden nebeneinander übersetzt und nach ihrem Inhalt gemerkt. Dieses
Dokument sagt, was wohin kommt, welche Regeln der Generator dafür einhält und was es kostet. Code: `native/forge/gen/split.c` (die Teilung),
`native/forge/build/builder.c` (nebeneinander übersetzen, binden, der Cache der Objekte), `native/forge/build/linkage.c` (die Libraries).

**Warum**: eine große C-Datei übersetzt auf einem Kern (spark mit linkage `static`: 19 MB C, 383 s CPU), und nach jeder Änderung beginnt sie von vorn. Mit Einheiten
bestimmt die längste Einheit die Zeit, und nach einer geänderten Zeile übersetzt der Build eine oder zwei Einheiten. Der Generator selbst läuft weiter auf einem Kern.

## Wann geteilt wird

`"split": "auto"` (Standard) | `"on"` | `"off"` in `fire.native.json`, `--split` (build, native, test), `FIRE_SPLIT=1/0` vor beiden.

* **`auto`** teilt mit gcc, clang (auch MinGW), msvc und Emscripten, wenn das C mindestens 2 MB hat. TinyCC (1 s für das ganze Programm), Open Watcom, `custom` und
  kleine Programme bleiben eine Datei.
* **`on`** teilt, wo die Toolchain es kann: gcc, clang, msvc, TinyCC, Emscripten, `files` (dann listet die ESP-IDF-Komponente alle Einheiten).
* **Publish** bleibt eine Datei, wenn `fire.native.json` nichts sagt: das Programm wird kleiner, und der Compiler sieht es ganz. Ausnahme: der
  [Schnellbuild](#schnellbuild).
* **Nie geteilt**: linkage `plugin`, `FIRE_MODULES=1`, die Zeigerkonvention (Watcom), `--stats`.
* `forge native` schreibt Einheiten nur mit `on`/`FIRE_SPLIT=1` (`auto` kennt den Compiler nicht).

Die eine Datei hängt nicht davon ab, ob es die Teilung gibt: der Generator schreibt einen Text mit Marken (`//@@fire-split ...@@`), die Durchgänge über den ganzen
Text laufen davor, und ein letzter Schritt verteilt ihn. Ohne Teilung verschwinden die Marken.

## Was wohin kommt

| Datei | Inhalt |
|---|---|
| `fire_program.h` | `#define FIRE_SPLIT 1`, die Schalter, `fire_rt.h`, `FIRE_PS`; die Typen, `#define`s, Gruppen (`#if`) und die Prototypen der Natives |
| `fire_program.c` (Einheit 0) | `FIRE_RT_IMPLEMENTATION`, `FIRE_JSON_IMPLEMENTATION`; die Daten (Strings, Typargumente, Klassen-Deskriptoren, Tabellen, Globals, Debug-Tabellen), `fire_init`, der Einsprung |
| `fire_program_h_<name>.c` | die Helfer (Verteiler, Selektoren, Feld-Helfer, Reflection, JSON-Tabellen, Hooks); die erste mit allem `inline c` des Programms (der Code des Benutzers sieht so eine Übersetzungseinheit) |
| `fire_program_<modul>_<Klasse>.c` | die Rümpfe der fire-Funktionen, Klasse für Klasse |
| `fire_natives_<import>.c` | die Natives in C eines Imports, der für sich steht (dieselbe Regel wie bei linkage `static`), `fire_natives_shared.c` die übrigen (graphics, windows, scene3d: sie teilen Zustand); dazu je gerufenem Native eine Hülle `fire_cn_<fn>` |

Jede Einheit bekommt die Prototypen, `extern`-Deklarationen und `static inline` Helfer, die sie benutzt - nicht den Kopf: ein neuer String oder eine neue
Funktion ändert so nur die Einheiten, die sie benutzen (der Kopf von spark hat 29 KB).

**Sichtbarkeit.** Ein Symbol, das nur seine Einheit benutzt, bleibt `static`: der Compiler darf es einbetten, klonen, seine Signatur ändern. Eines, das eine andere
Einheit nennt, ist `FIRE_PS` (`visibility("hidden")` mit gcc/clang außer Windows, sonst nichts). Die Verwendungen findet ein Scanner der Bezeichner je Einheit.
Der Unterschied ist messbar - alles `hidden` statt `static`: `method` 8,8 -> 48,7 ms, `string` 91 -> 149 ms, `alloc` 100 -> 132 ms (gcc -O2) -, darum die Gruppen
nach Klasse: die meisten Aufrufe bleiben in ihrer Einheit.

**Konstanten, die über ihre Adresse verglichen werden**, haben genau eine Definition: Typargumente `ta_...` (die Runtime interniert Listen von Typargumenten nach den
Zeigern ihrer Elemente: `List<int>` aus zwei Einheiten muss dieselbe Liste sein), Listen `tl_...`, Strings (`sameRef`), Klassen-Deskriptoren, Debug-Tabellen.

**Zustand, den es einmal gibt**, steht hinter `FIRE_RT_IMPLEMENTATION` oder ist `FIRE_ONCE` (`fire_rt.h`: in einer Datei `static`, mit `FIRE_SPLIT` in Einheit 0
definiert - in einer DLL in der mit `FIRE_SPLIT_HOME` - und sonst `extern`) - so die Coroutine des Workers, der Scheduler (`fire_sched.h`), die Zeitscheibe, die Thread-Slots von TinyCC. **Ein neues `static` mit Zustand
in der Plattformschicht braucht `FIRE_ONCE`**, sonst hat jede Einheit ihre eigene Kopie. Caches (`FIRE_TLS_CACHE`) und `static const` Tabellen dürfen mehrfach
vorkommen. Die Caches der Einheiten von Zahlen kosten je Einheit 1,4 KB Thread-lokalen Speicher; bei Hunderten von Einheiten reicht ein kleiner Stack dafür nicht,
und `fire_thread_start` (POSIX) versucht es dann mit der Standardgröße.

**`static inline` Helfer** (`gf_`/`sf_`, `aget_g`, `targOf_`): ein optimierender Bau hat in jeder Einheit die, die sie benutzt (`FIRE_SPLIT_INLINE`, aus
`__OPTIMIZE__`; msvc: `/DFIRE_SPLIT_OPTIMIZE`), ein Bau ohne Optimierung jeden einmal - sonst übersetzte bei -O0 jede Einheit alle.

**Initialisierung**: alle Tabellen sind konstante Initialisierer; was zur Laufzeit gesetzt wird, bleibt in einem `fire_init` in Einheit 0.

**Zeilen**: jede Einheit nennt sich in `#line` selbst; die Zeilen der fire-Quellen bleiben, wie sie sind. Der Agent des Debuggers und die Tabellen des Programms stehen
in Einheit 0.

## Stabile Einheiten und der Cache der Objekte

Damit ein Cache trifft, darf eine Änderung in einer Klasse nur deren Einheit ändern. Im geteilten Programm gilt darum:

1. **Namen aus dem Inhalt** (`psStableNames`): ein Durchgang vor dem Teilen benennt um, was der Generator der Reihe nach nummeriert.
   * eine Funktion `fN` (mit allem, was ihren Namen trägt: `fN_c`, `fN_t`, `FR_fN`, ...) heißt `fs_<modul>_<Klasse>__<Member>_<i>`; `i` zählt gleiche Namen
     (Überladungen, Lambdas) in der Reihenfolge von Quelle und Zeile; eine spezialisierte Kopie trägt einen Hash ihrer Argumente;
   * ein String `K<i>` heißt `K_<hash seiner Zeichen>`;
   * ein Typargument heißt nach dem Text des Typs (`ta_h<hash>`), eine Liste `tl_N` nach ihren Typargumenten.

   Ohne das verschöbe ein neuer String die Nummern aller späteren und damit den Text fast jeder Einheit. Gleiche Hashes bekommen ihre Nummer dazu.
2. **Einheiten Klasse für Klasse**: die Funktionen sind nach (Modul, Quelle, erste Zeile, Klasse, Art) sortiert. Eine Klasse mit den Kosten einer Einheit steht allein
   (eine sehr große in Stücken), kleine kommen zusammen; die Grenzen entscheidet der Hash von Modul und Klasse. Eine neue Funktion verschiebt so nur die Grenzen ihrer
   Einheit. Die Helfer ebenso; zu ihren Kosten zählen die `static inline` Helfer, die sie mitbringen (`psInlineCost`).
3. **Die Kosten einer Einheit** sind fest: 600 KB für das Programm (`FIRE_SPLIT_UNIT_KB`), das Doppelte für eine Library. Kleinere Einheiten kosten mehr, als sie
   bringen: jede liest die Runtime noch einmal (eine leere Einheit braucht mit -O2 etwa 1 s; 102 statt 22 Einheiten gaben spark 47 % mehr CPU-Zeit).

**Der Cache** (`objects/` im Cache der Libraries, je Ziel): der Schlüssel einer Einheit ist der SHA-256 über ihren Text, `fire_program.h`, alle Header im Bauordner, den Befehl
(die Ordner neutral), den Namen und den Compiler. Ist das Objekt da, wird es kopiert statt übersetzt. Nicht für Debug-Builds (ihre Debug-Informationen nennen die
Ordner), `custom` und Watcom. `FIRE_OBJECT_CACHE_MB` (Standard 2048) ist seine Größe, die zuletzt benutzten bleiben; `FIRE_PROGRAM_CACHE=0` schaltet ihn mit dem Cache
der Programme ab.

**Was viele Einheiten ändert**: die Klassen-Ids hängen von der Reihenfolge der Klassen ab - eine neue Klasse ändert die Helfer-Einheiten und Einheit 0; eine eingefügte Zeile
ändert die `#line` hinter ihr in den Einheiten derselben Quelle; jeder neue String ändert Einheit 0 (Daten, billig).

**Determinismus**: dieselbe Eingabe gibt dieselben Einheiten. Die Zahl der Kerne geht nicht ein, keine Reihenfolge hängt an einer Hashtabelle.

## Der Builder

Jede Einheit wird mit `-c` übersetzt (die teuersten zuerst, `FIRE_BUILD_JOBS` zugleich, sonst die Kerne, höchstens aber einer je 1,5 GB
freien Speichers), dann bindet ein Befehl. `// fire-link:` und
`#define FIRE_DEBUG 1` liest er aus dem Kopf. `FIRE_BUILD_TIMES=1` schreibt auf die Fehlerausgabe (`[build-times] ...`) das Frontend, den Generator, je Einheit und Modul die
Wand- und die CPU-Zeit des Compilers, das Binden, die längste Kette und wie viele Einheiten aus dem Cache kamen.

**msvc**: `cl /c` je Einheit nebeneinander, dann ein `cl`, das bindet. Ein Debug-Build nimmt für die Einheiten `/Z7` statt `/Zi` - nebeneinander schrieben sonst alle dieselbe
`vc*.pdb` (C1041). Befehlszeilen über 30 000 Zeichen gehen über eine Antwortdatei. Geprüft ist nur der Plan (`tests/linkage/msvc-plan`), nicht ein Bau auf Windows.

**Libraries** (linkage `static` und `shared`): ein Modul, dessen C mindestens 2 M Zeichen hat und das keine eigenen Natives in C hat, wird geteilt wie ein Programm; seine
Einheiten liegen im Ordner der Library im Cache, die Symbole tragen das Präfix des Moduls. `on` teilt jedes Modul, `off` keines. Nicht geteilt: Module mit
eigenen Natives (bei spark `pkg:circuits`, 8 MB C - die längste Kette eines kalten Baus).

**DLLs** (linkage `shared` für Windows, nur mit gcc/clang aus MinGW; msvc, TinyCC und Watcom bauen dort `static`) werden ebenso geteilt, mit drei Besonderheiten:

* Eine DLL enthält keine Runtime (die ist eine eigene DLL), also auch keine Einheit mit `FIRE_RT_IMPLEMENTATION`. Was es einmal gibt - `FIRE_ONCE` und die Zeiger auf das, was das
  Programm liefert (`FIRE_HOST_EXTERN`) -, definiert Einheit 0 mit `#define FIRE_SPLIT_HOME 1`.
* Windows kennt kein `visibility("hidden")`: `--export-all-symbols` exportierte jeden Namen, den die Einheiten einander zeigen, und eine DLL hat höchstens 65 535 Exporte. Der
  Generator sammelt diese Namen (`splitHidden`), der Linker bekommt sie als `--exclude-symbols` aus einer Antwortdatei (`<library>.hidden`). Eine geteilte DLL exportiert genau die
  Namen einer ungeteilten.
* Eine DLL wird vor den Modulen gebunden, die sie nicht braucht. Nennt sie doch eine Funktion eines solchen Moduls - `string.Where` von linq als Fall im Verteiler von `core` -, ist das
  ein Zeiger, den das Programm beim Start füllt (`FunctionPrototypes`).

Der Unterschied zu den Modulen von linkage `static`: die Teilung hier ist rein physisch - dasselbe C, dieselbe geschlossene Welt, der Cache gilt für dieses Programm. Module teilen
nach Bedeutung: jede Library sieht nur ihre Klassen und liegt über Programme hinweg im Cache.

## Was es bringt und kostet

spark (`tools/spark/app/spark.fireproj`, linkage `shared`; gcc 13.3, 4 vCPUs, mit Last von außen: die CPU-Zeiten sind belastbar, die Wand-Zeiten grob):

| | Wand | CPU der Compiler für das Programm |
|---|---:|---:|
| ohne Cache der Objekte, nichts geändert | 7 min 3 s | 443 s (alle Einheiten) |
| nichts geändert | 26 s | 0 s (alle 26 Einheiten aus dem Cache) |
| eine Zeile mit neuem String geändert | 52 s | 28 s (1 Einheit) |
| eine Zeile eingefügt | 51 s | 2 Einheiten: die der Klasse und Einheit 0 |

Der kalte Bau ist auf wenigen Kernen durch die CPU begrenzt und wird nicht billiger (mit linkage `static` 11 % mehr CPU); kürzer wird die **längste Kette** (512 s -> 173 s), die auf
Rechnern mit mehr Kernen die Zeit bestimmt.

**DLLs** (MinGW, gcc 13 auf Linux, 4 vCPUs, 16 GB, leerer Cache):

| | eine Datei je DLL | in Einheiten |
|---|---:|---:|
| spark `--quick`: Wand | 18 min 43 s (ein Compiler; mit zweien reichte der Speicher nicht) | **7 min 8 s** (vier) |
| - größter Compiler | 6,3 GB (das Programm), 4,0 GB (`spark.services`) | 1,8 GB (`circuits`, ungeteilt), sonst bis 0,5 GB |
| - davon der Generator, ein Kern | 217 s | 186 s |
| spark -O2 (Rechner nebenbei belastet) | nicht gemessen | 36 min 34 s (vier), größter 2,2 GB, die Einheiten 0,3 bis 0,5 GB |
| `#import "platform"`, -O2: Wand | 3 min 17 s | 2 min 11 s |
| - längste Übersetzung | 187 s | 46 s |

**Die Größe**: ein geteiltes Programm ist mit -O2 rund 40 % größer (der Assistent 10,26 -> 14,40 MB, Docking 5,36 -> 7,70 MB) und seine Einheiten rechnen zusammen 1,6- bis
1,9-mal so lange: jede Einheit übersetzt die Runtime-Funktionen und Feld-Helfer, die sie nicht einbettet, noch einmal. `--gc-sections` und `--icf` holen davon fast nichts zurück
(die Kopien sind nicht gleich).

**Die Laufzeit** der kleinen Benchmarks bleibt meist gleich; `string` (83 -> 146 ms) und `alloc` (117 -> 136 ms) werden langsamer. Darum bleibt Publish eine Datei.

## Schnellbuild

Der Kompromiss für Testbuilds: `forge build|publish --quick` (`--quick=1`), in spark der **Hase** links von *Build* und *Publish*. Ein Schnellbuild ändert nur den
C-Compiler, nicht das Programm: **-O0** (`--quick=1`: -O1; msvc `/Od`, `/O1`) statt der Optimierung der Toolchain (auch statt `--optimize size`), und **geteilt**, wo `auto`
es täte (auch bei Publish und bei `"split": "off"`; `FIRE_SPLIT` geht vor). Der Modus (Debug, Release, Performance) und das erzeugte C bleiben.

* Die **Natives der Packages** in ihren eigenen Einheiten behalten die Optimierung der Toolchain - Rasterizer und Engines laufen in jedem Programm heiß -, und weil sie
  optimiert am längsten brauchen, kommen sie zuerst an die Reihe. Bei Docking kostet das etwa 4 s.
* TinyCC, Open Watcom, `files` und `custom` bauen wie ohne (das Log sagt es).
* **Publish** schreibt "Quick build (-O0, split)" ins Log, in die Zusammenfassung und in die Marke `.firepublish`; der Stand "aktuell" (`obj/<ziel>/<buildtyp>/publish.json`) und der
  Schlüssel des Programm-Caches nehmen die Stufe dazu: ein Schnell-Publish ist für ein normales nicht aktuell und umgekehrt.

Gemessen (gcc 13.3, 4 vCPUs, mit Last von außen; der ganze `forge build`):

| Programm | eine Datei -O2 | geteilt -O2 | Schnellbuild -O1 | **Schnellbuild -O0** |
|---|---:|---:|---:|---:|
| Docking | 125 s | 99 s | 77 s | **36 s** |
| Assistent | 273 s | 198 s | 151 s | **73 s** |

Das Programm läuft mit -O0 5- bis 30-mal so langsam wie mit -O2 (die neun Benchmarks zusammen 7-mal), mit -O1 fast gleich (zusammen 1,2-mal). Für einen Test, der nur starten und
ein paar Klicks tun soll, reicht -O0; wer mit dem Testbuild misst oder viel rechnet, nimmt -O1.

## Prüfung

* `tests/linkage/split-objects`: ein geteiltes Programm, eine Zeile mit neuem String in einer Klasse geändert - deren Einheit wird übersetzt, mindestens 20 andere kommen aus dem Cache.
* `tests/linkage/split-libraries` (`static` und `shared` mit `FIRE_SPLIT=1`), `tests/wine/split-dlls` (DLLs, unter Wine), `tests/linkage/msvc-plan`.
* Die native Testgruppe mit `FIRE_SPLIT=1` und `FIRE_SPLIT_UNIT_KB=16` (auch kleine Fälle zerfallen in viele Einheiten) muss dieselben Ausgaben geben. Abweichen dürfen nur
  Prüfungen, die die Form des C ansehen (`cgen`: geteilt heißen die Funktionen anders und sind nicht `static`).

## Offen

* LTO für geteilte Programme (`-flto=auto`, `-flto=thin`, `/GL`): es gäbe zurück, was `hidden` statt `static` und die mehrfachen Kopien kosten. Nicht gebaut, nicht gemessen
  (auf die eine Datei: 146 s statt etwa 225 s beim Assistenten).
* Module mit eigenen Natives in Einheiten; ein Bau mit msvc auf Windows; die Caches der Einheiten einmal je Programm statt je Einheit.
