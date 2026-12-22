# Das C des Programms in mehreren Dateien (Konzept)

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Das Konzept nennt die Stellen des C#-Generators (`CppGenerator*.cs`, `StaticLinkage.cs`, `ProgramSplit.cs`,
> `NativeDebugTests.cs`); der Generator ist heute `native/forge/gen/` (die Teilung: `gen/split.c`, die Module: `gen/modules.c`, `gen/staticlinkage.c`), der Builder
> `native/forge/build/`. Die Benchmarks von `fire.Benchmarks` sind die Programme in `tests/bench`.

Status: **Phase 1 umgesetzt** (Stand, Entscheidungen und Messungen: [7. Umsetzung von Phase 1](#7-umsetzung-von-phase-1)), in forge-c dazu msvc, die
Libraries von linkage `static`/`shared` in Einheiten und **Phase 2** (Cache der Objekte, Namen aus dem Inhalt, Einheiten Klasse für Klasse:
[8.](#8-msvc-libraries-in-einheiten-und-phase-2-forge-c)); Phase 3-4 offen. Ein natives
Programm mit linkage `source` (der Standard) ist **eine** C-Datei, `fire_program.c` ([Natives Backend (AOT): fire -> C](NATIVE_BACKEND.md)), oder - bei
`"split"` - mehrere Übersetzungseinheiten, die der C-Compiler auf mehreren Kernen übersetzt. Dieses Dokument war das Konzept dafür; die Messungen in 1. sind
der Versuch von vorher mit dem von Hand (mit einem Skript) geteilten C des Assistenten.

## 1. Ziel und was es bringt

### Ausgangslage

Der Assistent (`tools/assistant/assistant.fire`, mit ai, ui, windows, http, mcp) ist das größte Programm, das wir nativ bauen
(NATIVE_BACKEND.md "Bauzeiten (`FIRE_BUILD_TIMES`) und der Cache der Programme"):

| | |
|---|---|
| C des Programms | 417 655 Zeilen, 15,8 MB, 1708 fire-Funktionen, ~29 000 C-Funktionen (heute: 423 176 Zeilen, 16,0 MB, 1722 Funktionen) |
| Frontend / C-Generator | 2,3 s / ~19-25 s (13 Runden) |
| gcc -O2, eine Einheit, ein Kern | 225-270 s (in diesem Versuch 218 s) |
| gcc -O0 / -O1 / TinyCC | ~36-39 s / 142 s / 1,0 s |
| gcc -O2 `-flto=4` auf die eine Datei | 146 s |

gcc verteilt seine Zeit über alle Funktionen (die 40 größten sind 24 %): es ist die **Menge** des C, keine einzelne Funktion. Eine Einheit läuft auf einem Kern;
die anderen drei warten. Daran ändert der Cache der Programme (`NativeBuilder.ProgramCache`) nichts - er hilft nur, wenn sich *nichts* geändert hat.

### Ziele

1. **Nebeneinander übersetzen**: N Einheiten auf N Kernen. Erwartung aus den Messungen (siehe Versuch): mit 4 Kernen statt ~220-270 s etwa 60-70 s bei -O2,
   bei -O0 statt ~37 s etwa 10-15 s. Der grobe Versuch (ohne die Arbeit am Generator) kam schon auf 89 s bzw. 23 s.
2. **Nur übersetzen, was sich geändert hat**: ein Cache der **Objektdateien**, Schlüssel = SHA-256 über den Text der Einheit, den Text des gemeinsamen Kopfs,
   die Runtime-Dateien, den Befehl (die Ordner neutral, wie `ProgramCache.Key`) und den Compiler (Pfad, Größe, Zeit: `ProgramCache.Stamp`). Eine Änderung an einer
   Methode übersetzt dann eine oder wenige Einheiten - wenn die Nummern des Generators stabil bleiben (siehe 5., das ist der eigentliche Aufwand).
3. **Nichts an der Bedeutung ändern**: dasselbe Programm, dieselbe Ausgabe, dieselben Fehler; Byte für Byte derselbe Text je Einheit für dieselbe Eingabe.

### Was nacheinander bleibt

* **Frontend und C-Generator** (~22-27 s beim Assistenten): die Runden des Generators sind ein Fixpunkt über das ganze Programm (`CppGenerator.Run`: Funktionen,
  Helfer, Strings, Typargumente registrieren sich gegenseitig). Das Teilen geschieht *nach* dem Generator; ihn zu parallelisieren ist ein eigenes Thema.
  Bei -O2 und 4 Kernen ist der Generator danach ein Viertel bis ein Drittel des ganzen Baus.
* **Das Binden**: alle Objektdateien zu einem Programm, ein Aufruf (`ld`/`lld`/`mold`, `link.exe`); für ~10-20 MB Objekte eine bis wenige Sekunden.
* **Die größte Einheit**: der kritische Pfad. Eine Einheit sollte nicht größer werden als ein Bruchteil des Ganzen (die 40 größten Funktionen sind zusammen 24 %
  der Zeit - einzeln klein genug).
* **Der feste Preis je Einheit**: jede Einheit liest `fire_rt.h` (14 400 Zeilen, alle Funktionen `FIRE_FN` = `static inline`) und den gemeinsamen Kopf.

### Der Versuch (C des Assistenten, von Hand geteilt)

Gemessen auf dem Rechner dieser Sitzung: 4 vCPUs, gcc 13.3, `-std=c11 -pthread -w -c` (nur übersetzen, nicht binden), mit wenig Last von außen.
Das C ist das des Assistenten von heute (423 176 Zeilen, 16,0 MB), erzeugt mit `forge native`.

**Wie geteilt** (ein Python-Skript, nicht im Repository): die Datei hat drei Teile -
die Natives in C der Packages und Bridges (Zeilen 1-20 845), die Tabellen, Strings, Prototypen und Helfer (bis Zeile 102 724) und die Rümpfe der 2138 C-Funktionen
der fire-Funktionen (`fN`, `fN_c`; bis Zeile 423 160), dann `fire_main`, `fire_init`, `main`. Die ersten beiden Teile wurden der **Kopf** (`fire_split.h`), den jede
Einheit einbindet; die Rümpfe wurden an den Zeilen `#line N "fire_program.c"` hinter jeder Funktion in N gleich große Stücke (nach Bytes) geschnitten - die Messung lief so mit 4 und mit 8 Einheiten; Einheit 0
bekommt den Rest der Datei und als einzige `FIRE_RT_IMPLEMENTATION`/`FIRE_JSON_IMPLEMENTATION`. Bei den Funktionen `fN` (Prototyp und Rumpf) wurde das `static`
gestrichen, sonst nichts. Grob ist das, weil der Kopf auch alle Helfer (Verteiler `call_`/`direct_`, Feld-Helfer, Reflection, `isof_`, ...) als `static`
**Definitionen** enthält: jede Einheit übersetzt die Helfer, die ihre Funktionen rufen, selbst noch einmal. Das ist eine **obere Grenze** für die Zeit je Einheit;
gebunden wurde nicht (mehrfach definierte Symbole des Kopfs wie `g_dimNames`, `fire_libThunk`, die Hooks `make…Error`).

Gemessen (Sekunden, Wand-Zeit; "parallel" mit `xargs -P4`, 4 Kerne):

| | eine Datei | Kopf allein | 4 Einheiten: je Einheit | 4 Einheiten parallel | 8 Einheiten: je Einheit | 8 Einheiten parallel (4 Kerne) |
|---|---:|---:|---:|---:|---:|---:|
| gcc -O2 | **218** | 2,9 | 71 / 73 / 77 / 89 (Summe 309) | **89** | 33-47, eine 62 (Summe 325) | 109 |
| gcc -O0 | **37** | 15,4 | 20 / 21 / 22 / 23 | **23** | 18-20 (Summe 150) | 39 |
| `.text` (-O2) | 9,1 MB | | Summe 13,2 MB (+45 %) | | Summe 15,1 MB (+65 %) | |

Was die Zahlen sagen:

* **-O2, 4 Einheiten: 218 s -> 89 s** (2,5-mal so schnell), obwohl die Einheiten zusammen 309 s statt 218 s rechnen. Die 91 s mehr sind die Kopien: eine Einheit
  (`unit1`) hat 1,3 MB Code ihrer fire-Funktionen, 0,7 MB Helfer (Verteiler, Reflection, Feld-Helfer) und 0,5 MB Runtime und Natives (darunter die Engine von `ai`,
  `fai_feed`, die Bridges von graphics und windows) - die letzten beiden hat jede Einheit, die sie ruft, noch einmal übersetzt. Der Kopf selbst kostet bei -O2 nur
  2,9 s (gcc verwirft `static` Funktionen, die nichts ruft).
* **8 Einheiten auf 4 Kernen waren langsamer (109 s)**: die Einheiten waren nach Bytes gleich groß, nicht nach Zeit (die letzte, mit großen Funktionen der Bridges
  und der UI, brauchte 62 s und begann zuletzt), und jede weitere Einheit bringt ihre Kopien mit. Eine Verteilung nach geschätzter Zeit und die größten zuerst
  (LPT) bringen 8 Einheiten auf etwa 325/4 ≈ 82 s.
* **-O0: 37 s -> 23 s**, aber der Kopf allein kostet 15,4 s: ohne Optimierung behält gcc alle `static` Funktionen und Tabellen (`-fno-toplevel-reorder`), also
  übersetzt jede Einheit **alle** Helfer und Natives des Kopfs (3,5 MB `.text`). Mit einem Kopf aus Deklarationen fällt das weg.

**Hochgerechnet auf das Konzept** (Kopf nur aus Deklarationen, Helfer und Natives je einmal, siehe 2.): bei -O2 rechnen die Einheiten zusammen etwa
218 s + N × 3-5 s (Kopf, Kopien der nicht eingebetteten Runtime-Funktionen), mit 4 Kernen also **~60-70 s**, mit 8 Kernen ~35-40 s (dann begrenzt die größte
Einheit). Bei -O0 sind die Rümpfe der fire-Funktionen 37 - 15 ≈ 21 s, die Helfer und Natives ~15 s: mit 4 Kernen **~10-15 s**, wenn auch die Einheit der Helfer
und Natives geteilt wird (sonst ist sie mit ~15 s der kritische Pfad). Dazu kommt, was nacheinander bleibt: Frontend und Generator (~22-27 s) und das Binden.
Der ganze Bau des Assistenten mit -O2 würde so von ~4 min auf ~1,5 min fallen, mit -O0 (heute der Bau des Assistenten in spark, `AssistantNative.BuildToolchain`)
von ~1 min auf ~40 s; den Rest hat dann der Generator.

## 2. Was geteilt wird und was jede Einheit für sich hat

```
fire_program.h        gemeinsamer Kopf: Konfiguration der Runtime, #include "fire_rt.h", Deklarationen des Programms
fire_program.c        Einheit 0: FIRE_RT_IMPLEMENTATION (Zustand der Runtime), die Daten des Programms, die Hooks der Runtime, fire_init, main
fire_program_h.c      die Helfer: Verteiler, Selektoren, Feld-Helfer (die nicht inline sind), Operatoren, `is of`, Typargumente, Reflection, JSON-Tabellen
fire_program_1.c ..   die Rümpfe der fire-Funktionen, je Einheit eine Gruppe
fire_natives_<imp>.c  die Natives in C eines Imports, der für sich steht (wie bei linkage "static")
fire_natives.cpp      die Natives in C++ (wie heute schon eine eigene Einheit)
```

**Der gemeinsame Kopf** (`fire_program.h`) ist, was heute vor dem ersten Rumpf steht, aber nur als **Deklaration**:

* `HeadDefines()` und `HeadTail()` (`CppGenerator.cs`): die Schalter der Runtime (`FIRE_EXCEPTIONS`, `FIRE_THREADS`, `FIRE_NDIMS`, `#define FIRE_DEBUG 1`, ...)
  - in jeder Einheit **dieselben**, sonst sähen die Einheiten verschiedene Layouts von `Value`, `Obj` und dem Zustand. Danach `#include "fire_rt.h"` (ohne
  `FIRE_RT_IMPLEMENTATION`; die Runtime ist dafür schon gebaut: eine Library von linkage `static` bindet sie genau so ein).
* Typen des Programms, wo es welche gibt: die C-Structs der gepackten Klassen und der C-Felder (`CppGenerator.Packed.cs`, `CppGenerator.CFields.cs`),
  die Signaturen der Thunks. Die Frames (`FR_fN`) und `HandlerInfo`/`HT_fN_k` einer Funktion bleiben bei ihrer Funktion.
* Die Prototypen der Funktionen (`FunctionPrototypes`, `CppGenerator.Modules.cs`): `Func.Signature`, die C-Rümpfe (`CSig`), die `_b`-Funktionen hinter den
  Wrappern eines Debug-Builds, die Thunks `fN_t` der Lambdas und ihre Standardwerte `fN_d`.
* `extern`-Deklarationen der Daten, die mehrere Einheiten brauchen: die Strings `K<i>` (`Str`), die Typargumente `ta_N`/`tl_N`/`tio_N`/`tah_N`
  (`TArgTables`), `kArrClasses`, die Globals `G<n>` und statischen Felder `SF<n>`, die Faktor-Caches `kUF_a_b`, die Locks `fire_pkgM`, die Tabellen der Einheiten,
  Enums, Ressourcen, Klassen-Deskriptoren, Debug-Tabellen (`kDbgF_n`, `kDbgProgram`, `CppGenerator.Debug.cs`).
* Die kleinen Helfer, die eingebettet werden sollen, als `static inline` **Definitionen** (`HelperInline`: `gf_`/`sf_`/`fp_`, `aget_g`/`aset_g`) - mit den
  Prototypen der Verteiler, die sie rufen, davor.

Ein **Kopf je Einheit** ist besser als ein gemeinsamer: der Generator weiß, welche Funktionen, Strings und Tabellen eine Einheit benutzt (er schreibt die Aufrufe),
und kann jeder Einheit genau deren Deklarationen voranstellen. Dann hängt der Text einer Einheit nur an dem, was sie benutzt - ein neuer String in einer anderen
Einheit ändert ihn nicht (für den Objekt-Cache, Phase 2, wichtig). Phase 1 kann mit einem gemeinsamen Kopf beginnen.

**Je Einheit**: die Rümpfe einer Gruppe von fire-Funktionen, mit allem, was nur zu ihnen gehört (Frames, Handler-Tabellen, Catch-Callbacks `C_fN_k`, die Zeilen-
und Variablentabellen eines Debug-Builds, wenn nur die Funktion sie nennt), und ihren spezialisierten Kopien (`SpecFunc`) und Lambdas.

**Wie gruppiert wird** (deterministisch, stabil bei kleinen Änderungen, ausgeglichen nach Größe):

1. Ein stabiler **Schlüssel je Funktion**: Modul (`LinkedProgram.SourceModules`: `core`, ein Import, eine Library des Projekts, das Programm), voller Name der
   Klasse, Member, Zahl der Argumente; eine Lambda oder Kopie hinter dem Schlüssel ihrer Funktion. Nicht die Nummer `fN` (sie hängt von der Reihenfolge der Runden
   ab, siehe 5.).
2. Sortiert nach dem Schlüssel, **inhaltsdefinierte Grenzen** (wie beim Chunking von rsync/restic): eine Einheit endet hinter einer Funktion, deren Hash des
   Schlüssels `mod M == 0` ist, sobald die Einheit eine Mindestgröße hat, spätestens bei einer Höchstgröße. Eine neue Funktion verschiebt so nur die Grenzen ihrer
   Einheit, nicht alle folgenden (bei Grenzen "nach je X KB" würde jede Einfügung alle späteren Einheiten ändern).
3. Ein Modul beginnt immer eine neue Einheit (die Grenze von `core`, `ui`, `ai`, ... ist ohnehin stabil und deckt sich mit linkage `static`, siehe 4.).
4. Die Zielgröße folgt aus der Zahl der Kerne *nicht*: sonst bekäme dasselbe Programm auf einem anderen Rechner andere Einheiten (und der Cache passte nicht).
   Eine feste Größe (etwa 1-2 MB C, beim Assistenten 8-16 Einheiten) gibt genug Einheiten für 4-8 Kerne; mehr Einheiten kosten mehr (jede liest die Runtime
   und den Kopf und übersetzt ihre Kopien der Runtime-Funktionen: ~3-5 s bei -O2). Gemessen wird nicht in Bytes, sondern in geschätzter Zeit (die Zahl der
   Instruktionen und Aufrufe einer Funktion; der Versuch hatte eine Einheit, die bei gleicher Größe doppelt so lange brauchte). Der Builder verteilt sie mit
   `Parallel.For` wie die Module bei `BuildStatic`, die größten zuerst.

**Die Natives der Packages** (heute am Anfang der Datei, `AppendStandardNatives` und die Schleife über `_packageImports` in `CppGenerator.Run`): ein Import, dessen
C für sich steht (`StaticLinkage.NativesStandAlone`: hash, compression, io, time, ...), bekommt eine **eigene Einheit**; graphics und windows (die Bridge von
windows benutzt die Framebuffer von graphics) und scene3d zusammen eine. Der Code des Programms ruft sie über die `fire_cn_<funktion>` (`SharedNativeThunks`,
`StaticLinkage.cs`), genau wie die Module von linkage `static` es tun - dieselbe Entscheidung, derselbe Code. Eine solche Einheit hängt nicht vom Programm ab,
nur von den Schaltern und dem Compiler: sie ist der beste Kandidat für den Cache (ein Programm mit `data.sqlite` hat 270 000 Zeilen SQLite-Amalgamation in
seinem C, die sich nie ändern). Die Natives in C++ sind schon heute eine eigene Einheit (`fire_natives.cpp`, `NativeBuilder.BuildCommands`).

## 3. Die Hindernisse und wie sie gelöst werden

### `static` überall

Heute ist alles, was der Generator schreibt, `static` - der Compiler sieht eine geschlossene Welt und darf jede Funktion einbetten, klonen, ihre Signatur ändern
(IPA-SRA) oder weglassen. Die Stellen:

| Was | Wo |
|---|---|
| fire-Funktionen, `fire_main`, `FireBody` | `Func.Signature`/`SignatureOf` (`CppGenerator.cs`, `static` außer `Export`), `ThunkSignature` |
| Thunks, Standardwerte, Catch-Callbacks | `FunctionPrototypes` (`CppGenerator.Modules.cs`) |
| Verteiler, Selektoren, `is of`, Operatoren | `HelperStorage` (`CppGenerator.Modules.cs`, immer `"static "`), `DispatcherSignature`, `msg_` (`CppGenerator.cs`) |
| Feld-Helfer, `aget_g`/`aset_g` | `HelperInline` (`"static inline "`) |
| Typargumente | `TArgTables`: `taa_`, `tah_`, `ta_`, `tl_`, `tio_` |
| Strings | `static const fire_char16 K<i>_d[]`, `static const Str K<i>` (in `Run`) |
| Globals, statische Felder, Caches | `static Value G<n>`, `SF<n>`, `kUF_`, `fire_pkgM`, `fire_shareGlobals` |
| Tabellen | `kUnitInit`, `kUnitTo`/`kUnitFrom`, `kTextUnits`, `kRes<n>`/`kResources`, `kEnumM<i>`/`kEnums`, `ArrClassTable` (`acf_`/`acz_`/`kArrClasses`) |
| Debug | `kDbgF_n`, `kDbgLv_n`, `kDbgProgram`, ... (`CppGenerator.Debug.cs`) |
| `Library.Get`, `inline c` | `fire_lt_k`, `fire_inl_<name>` (`InlineCFunctions`) |

**Lösung**: ein Makro statt des Worts, das der Kopf festlegt -

```c
#if FIRE_SPLIT
#  if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32)
#    define FIRE_PS __attribute__((visibility("hidden")))   /* sichtbar im Programm, nicht exportiert (auch nicht mit -rdynamic) */
#  else
#    define FIRE_PS                                          /* msvc, MinGW, TinyCC, Watcom: ein Programm exportiert ohnehin nichts */
#  endif
#else
#  define FIRE_PS static                                     /* eine Datei: wie heute */
#endif
```

Der Generator schreibt `FIRE_PS` (Funktionen) bzw. `FIRE_PS extern`/`FIRE_PS` (Daten: Deklaration im Kopf, Definition in einer Einheit) nur bei Symbolen,
die **wirklich über Einheiten gehen**: er kennt den Aufrufgraphen. Eine Funktion, die nur in ihrer Einheit gerufen wird, bleibt `static` (der Compiler darf mit
ihr weiter alles). Darum gruppiert 2. nach Klasse: die meisten Aufrufe einer Methode sind in ihrer Klasse. Auf Windows ist `hidden` nicht nötig (ein `.exe`
exportiert nur `__declspec(dllexport)`); bei linkage `shared` auf Linux, wo das Programm mit `-rdynamic` exportiert, was die Libraries brauchen, hält `hidden`
alles andere draußen - das, was die Libraries brauchen (Hooks, Tabellen, Thunks), bleibt ohne `FIRE_PS`.

**Namen**: die Namen des Generators sind im Programm eindeutig (`f12`, `K3`, `G1`), aber kurz; solange sie `static` waren, konnten sie mit nichts kollidieren.
Über Einheiten hinweg teilen sie sich den Namensraum mit dem C der Packages, dem `inline c` des Programms und den Systembibliotheken. Darum bekommen die Symbole,
die über Einheiten gehen, einen Präfix (wie `Px` der Module, `CppGenerator.Modules.cs`): `fire__f12`, `fire__K3` (`fire__` mit zwei Unterstrichen ist für den
Generator reserviert; docs/packages/natives.md sagt es den Packages). Im Text bleibt es lesbar, wenn der Präfix ein Makro ist (`#define f12 fire__f12` im Kopf).

### Konstanten, die über ihre Adresse verglichen werden

Eine Konstante, die in zwei Einheiten je eine eigene Kopie hätte, hätte zwei Adressen. Wo die Adresse zählt:

* **Typargumente `ta_N`** (`TArgTables`, `TArgRef` in `CppGenerator.cs`): die Runtime interniert Listen von Typargumenten nach den Zeigern ihrer Elemente
  (`findTArgs`/`internTArgsN` in fire_rt.h: `e->a[i] == items[i]`); `List<int>` aus zwei Einheiten muss dieselbe Liste ergeben. Die JSON-Tabellen fragen
  `if (t == &ta_i)` (`CppGenerator.Json.cs`, `jsonTArgText`) und `kJsonTArgs` nennt `&ta_N`.
* **Listen `tl_N`** sind `TArgs` und werden in Objekten gespeichert (`objSetTArgs`); ein Vergleich über die Adresse ist heute nicht zu finden, aber sie sind
  dafür gemacht, als Zeiger weitergegeben zu werden - ebenfalls eine Definition.
* **Strings `K<i>`**: `sameRef` (fire_rt.h) vergleicht bei Strings die Adresse ("derselbe String, nicht derselbe Text"), `valueEquals` nimmt `x == y` als
  schnellen Weg. Zwei Kopien desselben Literals änderten `sameRef` (heute nur intern benutzt: `g_awaitReplyTo`, das Zurückschreiben eines Slots in
  `CppGenerator.cs`) und verdoppelten die Daten.
* Klassen-Deskriptoren, `kArrClasses`, die Debug-Tabellen: die Runtime hält Zeiger auf sie.

**Lösung**: jede dieser Konstanten hat **eine Definition** (in Einheit 0 bzw. der Daten-Einheit, `FIRE_PS const Str fire__K3 = ...`) und in den anderen eine
`extern`-Deklaration. Kein Interning zur Laufzeit, kein `__attribute__((weak))`/COMDAT (TinyCC und Watcom können das nicht verlässlich). Die Handler-Marken
`&H<t>` (`g_unwind.target == &H<t>`, `CppGenerator.cs`) sind lokale Variablen ihrer Funktion und davon nicht betroffen.

### Inline-Helfer, Runtime, Initialisierung

* Die Helfer mit `HelperInline` stehen als `static inline` im Kopf; was sie rufen (die Verteiler), als Prototyp davor. Die großen Helfer (Verteiler, Reflection
  `rf_*`, `targOf_`; beim Assistenten zusammen ~2 MB des C) stehen einmal in der Helfer-Einheit.
* Die Runtime ist schon mehrfach einbindbar: `FIRE_FN` ist `static inline`, ihr Zustand liegt in der Einheit mit `FIRE_RT_IMPLEMENTATION` (fire_debug.h und
  fire_json.h ebenso). Jede Einheit übersetzt die Runtime-Funktionen, die sie benutzt und nicht einbettet, noch einmal (siehe "Größe" in 4.).
* Die Hooks, die die Runtime vom Programm braucht (`RuntimeHooks`: `makeClassError`, `makeDivideError`, ...; die JSON-Tabellen `jsonClassAt`), sind schon heute
  nicht `static`; sie stehen in Einheit 0.
* **Initialisierung**: C hat keine dynamischen statischen Initialisierer; alle Tabellen sind konstante Initialisierer (auch über Einheiten: Adressen von `extern`-
  Symbolen löst der Linker auf). Was zur Laufzeit gesetzt wird (`_initCode`: `unitsInit`, `g_textUnits`, `g_resources`, `g_enums`, `g_arrClasses`, ...), bleibt
  in **einem** `fire_init` in Einheit 0 in der Reihenfolge von heute. Braucht später eine Einheit eigene Schritte, ruft `fire_init` ihre `fire_init_<k>()` in der
  Reihenfolge der Einheiten - nie der Linker oder Konstruktoren.

### Durchgänge über den ganzen Text

Einige Schritte des Generators arbeiten auf dem fertigen Text und setzen eine Datei voraus: `PointerCallsPass` (`CppGenerator.PointerCalls.cs`: Aufrufe und
Prototypen von `fN` zu `fN_p`), `HostTable(sb.ToString())` (linkage `shared` unter Windows: sucht Symbole im Text), `InsertAfterRuntime` (Plugins),
`ResolveLineResets` (die Zeilennummern der Datei). Der einfachste Weg: der Generator schreibt wie heute einen Text, mit **Marken** zwischen den Teilen
(`/*@unit k*/`); die Durchgänge laufen über den ganzen Text, *danach* verteilt ein letzter Schritt die Teile in die Dateien und schreibt die Deklarationen aus
einer Tabelle der Symbole. `ResolveLineResets` läuft zuletzt je Datei, mit ihrem Namen.

Auch `NativeBuilder` liest die Datei: `CompilerCommand` sucht `// fire-link: ...` (die Bibliotheken) und `#define FIRE_DEBUG 1` in den ersten 60 Zeilen
(Debug-Build) in `programFile` - das bleibt Einheit 0 (dort stehen beide).

### Zeilen, Debugger, Sanitizer

* **`#line`**: jede Einheit nennt sich selbst (`#line N "fire_program_3.c"`); die fire-Zeilen bleiben, wie sie sind. gdb/lldb finden `break main.fire:7` über
  alle Compile-Units (DWARF je Einheit). Der Test in `NativeDebugTests.cs`, der die Rücksprünge auf `"fire_program.c"` prüft, muss jede Einheit prüfen.
* **Der native Debugger** (NATIVE_DEBUG_PROTOCOL.md): der Agent und `kDbgProgram` (Quellen, Globals, Klassen, Zeilentabelle) stehen in Einheit 0; die Tabellen
  einer Funktion (`kDbgF_n`, Ebenen der Scopes) bei ihr, `extern`, wo `kDbgProgram` sie nennt. Der Schatten-Stack und die Haken sind Code in den Funktionen -
  nichts ändert sich. Ein Debug-Build (`-O0 -g`) ist der Fall, in dem der Objekt-Cache am meisten bringt (der Zyklus Ändern - F5).
  Debug-Informationen nennen die Ordner des Baus; für den Cache mit `-fdebug-prefix-map=<bauordner>=.` übersetzen (sonst den Ordner in den Schlüssel, wie
  `ProgramCache` es für Debug-Builds tut).
* **AddressSanitizer/UBSan**: dieselben Schalter für alle Einheiten und das Binden; nichts Besonderes. Die Tests "unter AddressSanitizer/UBSan" laufen mit
  `FIRE_SPLIT=1` mit.

### `inline c` und die C-Dateien der Packages

* **`inline c`** (docs/language/18-native-code.md): die Rümpfe werden `static` Funktionen `fire_inl_<name>`, die einander rufen dürfen (`fire_inl_Add(a, 1)`).
  Alle `inline c` des Programms bleiben **zusammen in einer Einheit** (die Helfer-Einheit oder eine eigene), mit `FIRE_PS`-Hüllen für die Aufrufer: der Code des
  Benutzers sieht eine Übersetzungseinheit wie heute.
* **Die C-Dateien der Packages** gehen von einer Datei aus: `PackageNativeText` stellt ihnen Makros voran (`#undef FIRE_INT_U`, `#define callLam fire_cbCall`),
  gemeinsame Header haben Include-Guards (`fire_fs_posix.h` kommt beim Assistenten für ai *und* io, die zweite Kopie ist durch `FIRE_FS_POSIX_H` leer), graphics
  und windows teilen Zustand. Darum entscheidet dieselbe Regel wie bei linkage `static` (`NativesStandAlone`): ein Import, der für sich steht, eine Einheit; alle
  anderen zusammen in einer. Steht ein gemeinsamer Header so in zwei Einheiten, sind seine Funktionen dort je `static` (sonst wäre er schon bei `static` falsch).

### Toolchains

| Toolchain | mehrere Einheiten | Bemerkung |
|---|---|---|
| gcc, clang (Linux, macOS) | ja | `-c` je Einheit nebeneinander, dann binden; lange Befehle über `@datei` |
| MinGW (auch von Linux aus) | ja | Windows begrenzt die Befehlszeile auf 32 KB: Antwortdatei (`@datei`) für das Binden |
| msvc | ja (forge-c) | `cl /c` je Einheit nebeneinander, `cl` bindet die Objekte; Antwortdateien; Debug mit `/Z7` (8.). Hier nur als Plan geprüft |
| Emscripten (wasm) | ja | `emcc -c` je Einheit, dann `emcc` bindet (wie die Module von `static`) |
| ESP-IDF (`files`, Komponente) | ja | die Komponente listet alle Einheiten in `SRCS`; ninja von `idf.py` übersetzt nebeneinander - von selbst |
| FreeRTOS-Simulator, eigene Boards (`files`) | ja, wenn ihr Bausystem Dateien listet | |
| TinyCC | ja (kann es), aber **nicht nötig** | 1 s für das ganze Programm: bleibt eine Datei |
| Open Watcom (DOS, Windows 3.x) | grundsätzlich ja (`owcc` nimmt mehrere Dateien) | bleibt eine Datei: kleine Programme, Treiber mit eigener Befehlszeile (`WatcomToolchain`), ungetestet |
| `custom` | nein | die Vorlage kennt nur `{c}`; später ein `{units}` |

**Eine Datei bleibt der Rückfall** und für kleine Programme die Wahl: `"split": "auto"` (Standard, sobald umgesetzt) teilt nur mit gcc/clang/MinGW/msvc/emcc/
ESP-IDF und erst ab einer Größe (etwa 50 000 Zeilen C oder geschätzt > 10 s Übersetzen), `"split": false` nie, `"split": true` immer (in `fire.native.json`, im
Ziel oder der Toolchain; `FIRE_SPLIT=1` für die Tests).

## 4. Zusammenspiel mit dem Vorhandenen

### Der Cache der Programme

`NativeBuilder.ProgramCache` bleibt, wie er ist: sein Schlüssel ist der SHA-256 über jede Datei im Bauordner und die Befehle - mit Einheiten eben über mehr
Dateien und Befehle. Ein Bau ohne Änderung nimmt weiter das Programm aus dem Cache (31 s beim Assistenten, der Generator ist dann fast alles). Neu ist der
**Cache der Objekte** (Phase 2) unter `objects/` neben `programs/` (`FIRE_NATIVE_CACHE`, `ember cache clean`), mit einer Grenze der Größe (die ältesten gehen
zuerst); eine Objektdatei des Assistenten mit -O2 ist ~0,5-1 MB, alle zusammen ~15-20 MB je Variante. `FIRE_PROGRAM_CACHE=0` schaltet beide ab.
ccache wäre dasselbe von außen; wir können uns nicht darauf verlassen (Windows, ESP-IDF), es profitiert aber genauso von stabilen Einheiten.

### linkage `static` und die Module

Die Module von ROADMAP 9 **sind** schon eine Teilung - in mehrere Dateien (`<modul>.c`), nebeneinander übersetzt (`Parallel.For` in `NativeBuilder.BuildStatic`),
nach Inhalt im Cache, sogar über Programme hinweg. Aber sie teilen **nach Bedeutung**: jede Library sieht nur ihre Klassen, ruft fremde über die Tabellen der
Klassen-Deskriptoren, kein Inlining über Modulgrenzen, eine Library behält ihre ganze Schnittstelle. Das kostet Größe und etwas Tempo (der Assistent mit `static`:
24 s mit allen Modulen im Cache, aber 22 MB statt 10 MB). Die Teilung hier ist **rein physisch**: dieselbe geschlossene Welt, dasselbe C, nur in Stücken; der
Cache gilt nur für dieses Programm (seine Nummern sind seine).

Beides passt zusammen:

* Die **Grenzen** der Einheiten beginnen bei den Modulen (`SourceModules`, 2.3), die **Natives**, die für sich stehen, teilen dieselbe Entscheidung und dieselben
  Thunks (`NativesStandAlone`, `fire_cn_`), der **Builder** dieselbe Schleife (`Parallel.For`, `BuildMonitor.BeginCount`/`Count` für `CompileC`, die temporären
  Dateien eines abgebrochenen Baus).
* Mit linkage `static` bleibt vom Programm vor allem sein eigener Code und die Bridges von graphics/windows; ist das groß, teilt sich auch das Programm
  ("Module für die Libraries + geteiltes Programm").
* `FIRE_MODULES=1` (das Programm aus Modulen, in einer Datei) und `FIRE_SPLIT=1` (das Programm in Einheiten, ohne Module) sind die beiden Schalter, mit denen die
  native Testgruppe dieselben Ausgaben zeigen muss.

### LTO für Publish

`-flto=4` auf die eine Datei gab 146 s statt ~225 s: gcc teilt dabei selbst (WPA, dann LTRANS-Partitionen nebeneinander), aber Parsen und die frühen Optimierungen
bleiben auf einem Kern. Mit Einheiten laufen auch diese nebeneinander, und die LTO gibt zurück, was `hidden` statt `static` kostet: mit `-flto` und
`visibility("hidden")` sieht gcc wieder alle Aufrufer einer Funktion (wie bei `static`), clang mit `-flto=thin` ebenso, mit wenig Speicher. Vorschlag: der Bau für
den Alltag ohne LTO (Einheiten, -O2 oder für Debug -O0), **Publish** mit `-flto=auto` (gcc) bzw. `-flto=thin` (clang) und `-fuse-linker-plugin`, msvc mit `/GL` und
`/LTCG`. Die Zeit dafür ist zu messen; Erwartung: unter den 146 s der einen Datei.

### Größe

Das Weglassen (`EffectiveStripping`, Stufen 0-3, ROADMAP 11) geschieht im Generator, **bevor** geteilt wird: was kein Code erreicht, steht in keiner Einheit.
Was mehr wird:

* Runtime-Funktionen, die nicht eingebettet werden, und die `static inline` Helfer stehen in jeder Einheit, die sie benutzt, einmal (je Einheit eine Kopie).
  Gegenmittel: `-ffunction-sections -fdata-sections` beim Übersetzen und `--gc-sections` beim Binden (wie bei den Libraries von `static`,
  `CompilerCommand(sections: true)`), dazu `--icf=all` (lld, gold) bzw. `/OPT:ICF` (msvc), die gleiche Funktionen zusammenlegen; LTO legt sie ohnehin zusammen.
* Funktionen, die über Einheiten gerufen werden, kann gcc nicht mehr ganz einbetten und weglassen: eine Kopie bleibt.

Die Größe ist mit dem Versuch nur grob zu sehen (Summe des `.text` der Einheiten gegen die eine Datei, siehe oben); genau erst mit dem gebundenen Programm.

## 5. Determinismus und Tests

**Dieselbe Eingabe, dieselben Einheiten**: der Generator schreibt schon heute Byte für Byte dasselbe C (darauf beruht `ProgramCache`). Die Teilung muss das
erhalten: Gruppierung über den stabilen Schlüssel (2.), Hash mit SHA-256 oder FNV - **nicht** `string.GetHashCode()` (in .NET je Prozess zufällig); keine
Reihenfolge eines `Dictionary`/`HashSet`; die Zahl der Kerne geht nicht ein.

**Stabil bei kleinen Änderungen** ist schwerer: die Namen und Nummern des Generators hängen vom ganzen Programm ab - `fN` nach der Reihenfolge, in der die Runden
Funktionen finden, `K<i>` nach der ersten Benutzung, `ta_N`, Klassen-Ids, Ids der Einheiten. Ändert eine Bearbeitung eine dieser Reihenfolgen, ändert sich der
Text vieler Einheiten, und der Objekt-Cache hilft nicht. Ein Versuch dazu (siehe unten, "eine kleine Änderung") zeigt, wie groß das heute ist. Für Phase 2
heißt das: Namen aus dem Inhalt statt aus der Reihenfolge (`fN` aus dem Schlüssel der Funktion, wie die exportierten Namen der Module
`fx_<modul>_<Klasse>__<Member>_<i>`; `K_<hash des Texts>`; `ta_<hash des Typs>`) und ein Kopf je Einheit (2.).

**Versuch: eine kleine Änderung** (das C des Assistenten zweimal erzeugt, verglichen je fire-Funktion ohne die `#line`-Rücksprünge der Datei; die Einheiten
wie oben in der Reihenfolge der Funktionen nach Größe):

| Änderung in `packages/assistant/25_tips.fire` | Funktionen mit anderem Text (von 1721) | Einheiten betroffen (8 / 16 / 32) |
|---|---:|---|
| ein String-Literal geändert (gleiche Zeile) | 0 - nur die Definition von `K295` | nur, wo `K295` definiert ist |
| eine Zeile eingefügt, mit einem neuen String | 232 | 8 / 16 / 31 |
| dieselbe, die Namen `K<i>` aus dem Vergleich genommen | 72 | 4 / 8 / 14 |

Ein neuer String verschiebt die Nummern aller späteren (`K296` wird `K297`, ...): 160 Funktionen ändern sich nur dadurch. Die übrigen 72 sind die Funktionen
hinter der eingefügten Zeile **in derselben Quelle** - ihre `#line`-Zeilen verschieben sich (die Dateien eines Packages sind *eine* Quelle des Preludes,
`fire:prelude/13`). Das ist echt (die Debug-Informationen müssen stimmen) und begrenzt sich auf die Einheiten dieses Packages, wenn nach Quelle gruppiert wird.
Daraus: Strings mit Namen aus ihrem Inhalt und Gruppen nach Quelle - dann trifft eine solche Änderung die Einheiten eines Packages, nicht alle.

**Tests**:

* Die native Testgruppe mit `FIRE_SPLIT=1` (wie `FIRE_MODULES=1`, docs/tools/testing.md): jede Ausgabe gleich; verschieden dürfen nur Prüfungen sein, die die
  Form des C ansehen. Zusätzlich `FIRE_SPLIT_UNIT_KB=<klein>` (Einheiten von wenigen KB), damit auch kleine Testprogramme in viele Einheiten zerfallen und jede
  Grenze (Lambda in einer anderen Einheit als ihre Funktion, ein String in vielen Einheiten, ein Typargument über Einheiten) einmal getroffen wird.
* Binden mit `-Wl,--no-undefined` und ohne doppelte Symbole; `nm` des Programms: kein Symbol des Programms exportiert (alle `hidden`), mit `shared` genau die
  Liste der Hooks und Tabellen.
* Determinismus: zweimal erzeugen, alle Dateien gleich; eine Änderung in einer Methode - nur die erwarteten Einheiten anders (Phase 2).
* Debugger: die Fälle "Native-Debugger" (`NativeDebugTests.cs`) mit `FIRE_SPLIT=1`, gdb mit einem Haltepunkt in einer Funktion einer anderen Einheit;
  AddressSanitizer/UBSan.
* Toolchains: gcc, clang, TinyCC (bleibt eine Datei), MinGW unter Wine, Emscripten (Gruppe `packer`), ESP-IDF als `files` (QEMU). msvc nicht prüfbar.
* **Messungen** mit `FIRE_BUILD_TIMES=1`: je Einheit `gcc unit k/N: ms`, die Summe, die Wand-Zeit, der kritische Pfad; ein Vergleich (Assistent, Docking,
  CLI) für kalt, ohne Änderung und mit einer Änderung in einer Methode. Dazu die neun Benchmarks von `fire.Benchmarks` gegen die eine Datei: was `hidden`
  statt `static` kostet.

## 6. Phasen, Aufwand, Risiken

| Phase | Inhalt | Aufwand | Risiken |
|---|---|---|---|
| 1 | **Teilen und nebeneinander übersetzen**: Marken im Text, ein letzter Schritt verteilt (Kopf, Einheit 0, Helfer, Rümpfe nach geschätzter Zeit, Natives, die für sich stehen); `FIRE_PS` statt `static` an den Stellen der Tabelle in 3.; eine Definition für `ta_`/`tl_`/`K`/Tabellen; `NativeBuilder`: Einheiten mit `Parallel.For`, dann binden, `BuildMonitor`, `FIRE_BUILD_TIMES`; `"split"` in `fire.native.json`, `FIRE_SPLIT=1`; die Testgruppe damit | 1-2 Wochen | das Programm wird langsamer (weniger Einbetten über Einheiten: messen, gruppieren nach Klasse, sonst LTO); Durchgänge über den ganzen Text, die Einheiten übersehen; Toolchains mit eigenen Befehlszeilen |
| 2 | **Cache der Objekte** und stabile Einheiten: Namen aus dem Inhalt (`fN`, `K`, `ta_`), Kopf je Einheit, inhaltsdefinierte Grenzen; Cache unter `objects/` | 1-2 Wochen | jede Nummer des Generators, die noch von der Reihenfolge abhängt, macht den Cache wirkungslos (der Versuch zeigt, wie viele es sind); Debug-Informationen mit Pfaden |
| 3 | **Natives und Module zusammen**: eine Einheit je Import, der für sich steht, im Cache über Programme hinweg (nur Schalter + Compiler im Schlüssel, wie eine Library von `static`); die Grenzen der Einheiten an den Modulen; gemeinsamer Code mit `BuildStatic` | ~1 Woche | Packages, deren C stillschweigend eine Datei annimmt (Makros, gemeinsame Header) |
| 4 | **LTO für Publish**: `-flto=auto`/`-flto=thin`/`/GL`, Messung gegen 146 s | einige Tage | Zeit und Speicher des Bindens auf 4 Kernen; Toolchains ohne LTO (TinyCC, Watcom, ESP-IDF eigener Weg) |

### Empfehlung

* **Phase 1 lohnt sich** für große Programme mit gcc/clang/MinGW/emcc: beim Assistenten -O2 von ~220-270 s auf ~60-70 s, -O0 von ~37 s auf ~10-15 s, ohne
  dass sich am Programm etwas ändert. Der Weg mit den Marken (der Generator schreibt einen Text, ein letzter Schritt verteilt ihn) hält den Eingriff klein:
  die Runden, das Weglassen und die Durchgänge über den Text bleiben, wie sie sind. Wichtig sind dabei drei Dinge, die der Versuch gezeigt hat: der Kopf nur aus
  **Deklarationen** (sonst übersetzt bei -O0 jede Einheit alle Helfer), die **Helfer und Natives je einmal** (sonst +45 % Rechenzeit) und eine Verteilung nach
  **geschätzter Zeit** mit den größten Einheiten zuerst. Vorher die Benchmarks: kostet `hidden` statt `static` messbar Tempo, bleibt Publish bei einer Datei oder
  bekommt LTO (Phase 4) früher.
* **Phase 2 erst nach Phase 1** und nur mit stabilen Namen: heute ändert ein neuer String den Text fast aller Einheiten (siehe Versuch); ohne Namen aus dem
  Inhalt wäre der Objekt-Cache kaum mehr als der Cache der Programme.
* **Phase 3** früh für Packages mit viel C (SQLite, die Engine von `ai`): eine Einheit, die sich nie ändert und über Programme hinweg im Cache liegt.
* **TinyCC** bleibt der Weg für den schnellsten Bau (1 s, eine Datei); die Teilung ist für die optimierten Bauten und für Ziele, die kein TinyCC haben.
* Unabhängig davon bleibt der größte Hebel auf lange Sicht **weniger C** (die Helfer sind beim Assistenten ein Viertel der Datei) und ein schnellerer Generator,
  der nach der Teilung ein Drittel des Baus ist.

## 7. Umsetzung von Phase 1

Umgesetzt in `fire.Native/ProgramSplit.cs` (die Teilung), `CppGenerator.Split.cs` (die Marken, die Schlüssel der Funktionen, die Natives) und
`NativeBuilder.SplitCommands`/`CompileUnits` (nebeneinander übersetzen, binden). Der Generator schreibt den Text wie für eine Datei, mit Marken
(`//@@fire-split ...@@`, je eine Zeile) zwischen Kopf, Natives, Programm, `inline c`, jeder Funktion und dem Schluss; die Durchgänge über den Text laufen
davor (die Zeigerkonvention und die Plugins schalten die Teilung ab). Ohne Teilung stehen keine Marken im Text - oder `auto` nimmt sie bei einem kleinen
Programm wieder heraus: **die eine Datei ist Byte für Byte die von vorher** (geprüft: `forge native` vor und nach der Änderung über jeden vierten Fall von
`tests/cases/native`, die Benchmarks, den Assistenten und Docking - 136 Programme gleich; dazu ein Test in der nativen Gruppe, der für 40 Fälle `auto` mit
gcc gegen die eine Datei vergleicht).

### Was wohin kommt

| Datei | Inhalt |
|---|---|
| `fire_program.h` | `#define FIRE_SPLIT 1`, der Kopf der einen Datei (Schalter, `fire_rt.h`), `FIRE_PS`, `fire_json.h`; die Prototypen, Typen und `#define`s des Programms; `extern`-Deklarationen der Daten und Funktionen, die eine andere Einheit benutzt; die `fire_cn_`-Prototypen der Natives |
| `fire_program.c` (Einheit 0) | `FIRE_RT_IMPLEMENTATION`, `FIRE_JSON_IMPLEMENTATION`; die Daten (Strings `K<i>`, Typargumente, Klassen-Deskriptoren, Tabellen, Globals, Debug-Tabellen), `fire_init`, der Einsprung; vorweg die `#define`-Zeilen des Kopfs (das C sagt wie die eine Datei, was es ist) |
| `fire_program_hN.c` | die Helfer (Verteiler, Selektoren, Feld-Helfer, Reflection, JSON-Tabellen, Hooks), nach Kosten geschnitten; die erste mit allem `inline c` des Programms |
| `fire_program_N.c` | die Rümpfe der fire-Funktionen, sortiert nach (Modul, Quelle, erste Zeile, Klasse, Art) und nach geschätzten Kosten geschnitten (Zeichen des Codes ohne `#line` und Kommentare, Ziel 600 KB je Einheit, `FIRE_SPLIT_UNIT_KB`; ein neues Modul beginnt eine Einheit, sobald die laufende die Hälfte hat); `fire_main` gehört zum Modul des Programms |
| `fire_natives_<import>.c` | die Natives in C eines Imports, der für sich steht (`NativesStandAlone`, wie bei linkage `static`), `fire_natives_shared.c` die übrigen (graphics, windows, scene3d); dazu je Native, das der Code ruft, `FIRE_PS ... fire_cn_<fn>(...)` - im Programm heißt `fn` per `#define` so (typisierte Natives mit ihren C-Typen) |

**Sichtbarkeit**: ein Symbol, das nur seine Einheit benutzt, bleibt `static`; eines, das eine andere Einheit (oder der Kopf) nennt, wird `FIRE_PS`
(`visibility("hidden")` mit gcc/clang außer Windows, sonst nichts) und im Kopf deklariert - die Verwendungen findet ein Scanner der Bezeichner je Einheit.
Konstanten, die über ihre Adresse verglichen werden, haben so genau eine Definition. Kein Präfix `fire__`: die Symbole sind `hidden`, ein Programm exportiert
sie nicht (die Namen des Generators kollidieren mit keiner Systembibliothek; bleibt ein Mittel, falls doch).

**Die `static inline` Helfer** (Feld-Helfer `gf_`/`sf_`/`sfb_`/`sfo_`, `aget_g`, `targOf_`; beim Assistenten 5800 Stück, 25 000 Zeilen): im Kopf hätten sie
jede Einheit 4 s (-O0) gekostet. Darum `FIRE_SPLIT_INLINE` (`__OPTIMIZE__`): ein optimierender Bau hat in jeder Einheit die, die sie (transitiv) benutzt - wie in der
einen Datei einbettbar -, ein Bau ohne Optimierung (-O0, Debug, TinyCC) jeden einmal, `FIRE_PS`, in der letzten Helfer-Einheit.

**Zustand, den es einmal gibt**: was die Runtime als Zustand hat, steht schon hinter `FIRE_RT_IMPLEMENTATION`; nicht so einige `static` der Plattformschicht -
die Coroutine des Workers (`fire_coro_selfCtx`, beim Assistenten 18 Kopien), der Scheduler von fire (`fire_sched.h`, grüne Threads), die Zeitscheibe von ucontext und
Emscripten, die Schlüssel der Thread-Slots von TinyCC (posix, win32). Sie sind jetzt `FIRE_ONCE` (fire_rt.h): `static` in der einen Datei (wie vorher), mit
`FIRE_SPLIT` in Einheit 0 definiert und sonst `extern`. Was danach noch mehrfach vorkommt (`nm`: Caches `FIRE_TLS_CACHE`, `static const` Tabellen,
`fire_replyCatchInfo` - nirgends über die Adresse verglichen), darf es.

**Zeilen**: jede Einheit nennt sich in `#line` selbst (der Test in `NativeDebugTests` prüft jede); nach einer Funktion mit fire-Zeilen setzt die Einheit
die eigene Zeile zurück. gcc warnt in einer Einheit über die Wächter, die der Generator mit der nächsten Anweisung auf eine Zeile schreibt
(`-Wmisleading-indentation`; in der großen einen Datei hört gcc damit auf) - der Kopf schaltet die Warnung ab.

### Modus und Builder

`"split": "auto"` (Standard) | `"on"` | `"off"` in `fire.native.json`, `--split` (build, native, test), `FIRE_SPLIT=1/0` vor beiden. `auto` teilt mit gcc, clang
(auch MinGW), msvc (forge-c, 8.) und Emscripten, wenn das C mindestens 2 MB hat (`ProgramSplit.AutoMinBytes`, etwa 50 000 Zeilen); TinyCC, Open Watcom, `custom`
und kleine Programme bleiben eine Datei. `on` teilt, wo die Toolchain es kann (gcc, clang, msvc, TinyCC, Emscripten, `files` - dann listet die
ESP-IDF-Komponente alle Einheiten). **Publish** (`ProjectPublisher`) bleibt eine Datei, wenn `fire.native.json` nichts sagt: kleiner, und der
Compiler sieht das ganze Programm (siehe Größe) - außer als [Schnellbuild](#schnellbuild) (`--quick`, der Hase in spark). Nie geteilt: linkage `plugin`,
`FIRE_MODULES=1`, die Zeigerkonvention (Watcom), `--stats`; mit linkage `static`/`shared` wird das Programm geteilt und in forge-c auch jede große Library (8.).
`forge native` schreibt die Einheiten nur mit `on`/`FIRE_SPLIT=1` (`auto` kennt den Compiler nicht).

Der Builder übersetzt jede Einheit mit `-c` (die teuersten zuerst, `FIRE_BUILD_JOBS` zugleich, sonst die Kerne), dann ein Befehl, der bindet (mit Natives in
C++ der C++-Compiler); `// fire-link:` und `#define FIRE_DEBUG 1` liest er aus dem Kopf. Der Schlüssel des Programm-Caches enthält die Zahl der Einheiten.
`FIRE_BUILD_TIMES=1` nennt die Größe jeder Einheit, die Zeit jedes Compilers, die Summe, die längste und die Wand-Zeit. Die Tests (`NativeTestBuild`)
übersetzen die Einheiten eines Falls nacheinander in einem Ordner je Programm.

### Messungen

Gemessen auf dem Rechner dieser Sitzung (4 vCPUs, gcc 13.3), **mit Last von außen** (zwei weitere Agenten bauten; Last 1-6): die Zeiten sind daher grob,
die Verhältnisse und Größen belastbar. "ganz" ist der ganze `forge build` (Frontend und Generator ~25 s beim Assistenten), "gcc" die Zeit der Compiler.

| Programm | | eine Datei: gcc / ganz | geteilt: gcc Wand / ganz (CPU-Summe) | Programm eine Datei / geteilt |
|---|---|---:|---:|---:|
| Assistent (22 Einheiten) | -O2 | 274 s / 299 s | **114 s / 140 s** (446 s) | 10,26 MB / 14,40 MB (+40 %) |
| | -O0 | 72 s / 94 s | **19 s / 44 s** (75 s) | 11,21 MB / 13,54 MB (+21 %) |
| Docking (10 Einheiten) | -O2 | 126 s / 137 s | **70 s / 83 s** (235 s) | 5,36 MB / 7,70 MB (+44 %) |
| | -O0 | 34 s / 46 s | **14 s / 32 s** (50 s) | 6,09 MB / 7,15 MB (+17 %) |

Die Einheiten rechnen bei -O2 zusammen 1,6-1,9-mal so lange wie die eine Datei und das Programm wird um 40 % größer: jede Einheit übersetzt die
Runtime-Funktionen, die sie nicht einbettet, und die Feld-Helfer, die sie nicht überall einbettet, noch einmal (`nm`: 2,2 MB `.text` doppelt, 2,1 MB davon
Feld-Helfer und Runtime-Funktionen in mehreren Einheiten). `-ffunction-sections`, `--gc-sections` und `--icf=safe`/`--icf=all` (gold) holen davon fast nichts
zurück (14,40 -> 14,14 MB): die Kopien sind nicht gleich (je Einheit anders eingebettet und spezialisiert). Das zurückzuholen ist Sache von LTO (Phase 4,
`-fipa-icf` sieht dann alle Einheiten) - bis dahin bleibt Publish eine Datei. Bei -O0 hat jeder Helfer nur eine Kopie (`FIRE_SPLIT_INLINE` 0).

**Was `hidden` statt `static` kostet** (vorher gemessen, wie empfohlen: die Benchmarks von `tests/bench` mit 100-mal so vielen Durchläufen, eine Datei, gcc
-O2, kürzester von 7 Läufen; jedes `static` des Programms außer den `static inline` zu `hidden`): `method` 8,8 -> 48,7 ms, `string` 91 -> 149 ms, `alloc`
100 -> 132 ms, `float` 251 -> 282 ms, die anderen innerhalb der Schwankung. gcc bettet eine Funktion, die nicht `static` ist, schlechter ein und darf ihre
Signatur nicht ändern. **Entscheidung**: die eine Datei bleibt `static` (und byte-gleich); geteilt wird nur `FIRE_PS`, was wirklich über Einheiten geht, und
gruppiert nach Quelle und Klasse, damit die meisten Aufrufe in ihrer Einheit bleiben.

**Laufzeit geteilt gegen eine Datei** (dieselben Programme, gcc -O2, `FIRE_SPLIT=1` gegen `0`, abwechselnd laufen gelassen, kürzester von 7; Last 3-5):

| | alloc | array | fib | float | lambda | list | loop | method | string |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| eine Datei (ms) | 117 | 408 | 5,6 | 284 | 369 | 459 | 197 | 9,0 | 83 |
| geteilt (ms) | 136 | 366 | 5,4 | 260 | 250 | 489 | 130 | 10,1 | 146 |
| `.text` (Bytes) | 40 939 / 43 631 | 54 972 / 57 104 | 13 773 / 14 722 | 13 446 / 15 313 | 43 467 / 46 318 | 97 049 / 106 748 | 13 515 / 14 112 | 16 765 / 17 721 | 50 738 / 57 837 |

`string` (Methoden des Preludes über Verteiler in der Helfer-Einheit) und `alloc` werden langsamer, die anderen bleiben innerhalb der Schwankung dieser
Messung. So kleine Programme teilt `auto` nicht; für große ist der Preis zu messen, bevor `auto` dort Standard bleibt (offen).

### Schnellbuild

Der Kompromiss für Testbuilds: `forge build|publish --quick` (`--quick=1`), in spark der **Hase** links von *Build* und *Publish* (auch *Run > Quick Build*,
die Stufe in *Tools > Options > Compilers*). Ein Schnellbuild ändert nur den C-Compiler, nicht das Programm: **-O0** (`--quick=1`: -O1; msvc `/Od`, `/O1`)
statt der Optimierung der Toolchain (auch statt `--optimize size`), und **geteilt**, wo die Toolchain teilen kann und `auto` es täte (gcc, clang, MinGW,
Emscripten: `"split": "on"` erzwungen, auch bei Publish und bei `"split": "off"`); der Modus (Debug, Release, Performance: Asserts, Prüfungen) und das erzeugte
C bleiben, FIRE_SPLIT geht weiter vor. Die **Natives der Packages** in ihren eigenen Einheiten (`fire_natives_*.c`, auch der Graphics-Rasterizer und die
C-Engine von ai) und die Natives in C++ behalten die Optimierung der Toolchain - sie laufen in jedem Programm heiß -, und weil sie optimiert mehrfach so lange
brauchen, wie ihre Größe sagt, kommen sie zuerst an die Reihe. Die Bibliotheken der Packages für die VM baut ein Schnellbuild nicht (`PackageLibrary`, eigene
Toolchain); die Engine von ai hat ohnehin `#pragma GCC optimize("O2")`, wenn ohne Optimierung gebaut wird. TinyCC (optimiert kaum und ist schnell), Open
Watcom, `files` und `custom` bauen wie ohne (das Log sagt es), ebenso linkage `static`/`shared`/`plugin`. Das Log sagt "Schnellbuild (-O0, geteilt): a test
build, not a release"; **Publish** schreibt "Schnellbuild (-O0, geteilt)" ins Log, in die Zusammenfassung (die Statuszeile von spark) und in die Marke
`.firepublish` jedes Ordners, und der Stand "aktuell" (`obj/publish/*.json`) nimmt die Stufe in den Schlüssel: ein Schnell-Publish ist für ein normales nicht
aktuell und umgekehrt. Der Schlüssel des Programm-Caches nennt die Stufe ebenfalls (die Befehle unterscheiden sich ohnehin).

**Gemessen** (gcc 13.3, 4 vCPUs, **mit Last von außen** - andere Agenten bauten und testeten, Last 5-8: die Zeiten sind höher als auf einem ruhigen Rechner,
die Verhältnisse belastbar; `FIRE_BUILD_TIMES=1`, `FIRE_PROGRAM_CACHE=0`, nacheinander). "ganz" ist der ganze `forge build` (Frontend und Generator: Docking
~14 s, Assistent ~30 s), "gcc" die Wand-Zeit der Compiler, "CPU" die Summe von forge und den Compilern:

| Programm | eine Datei -O2 (Publish bisher) | geteilt -O2 (`auto`, Build) | Schnellbuild -O1 | **Schnellbuild -O0** |
|---|---:|---:|---:|---:|
| Docking: ganz / gcc / CPU | 125 s / 111 s / 124 s | 99 s / 85 s / 175 s | 77 s / 62 s / 131 s | **36 s / 21 s / 56 s** |
| Docking: Programm | 5,36 MB | 7,70 MB | 7,63 MB | 6,98 MB |
| Assistent: ganz / gcc / CPU | 273 s / 245 s / 272 s | 198 s / 168 s / 359 s | 151 s / 120 s / 262 s | **73 s / 43 s / 116 s** |
| Assistent: Programm | 10,26 MB | 14,40 MB | 14,56 MB | 13,20 MB |

Ein Test-Publish wird so mit -O0 3,5- bis 3,7-mal so schnell fertig wie bisher, mit -O1 1,6- bis 1,8-mal. Bei -O0 bestimmt die längste Einheit die Wand-Zeit:
bei Docking sind das die Natives (`fire_natives_shared.c`, optimiert 19 s unter Last; allein und ohne Last 9,8 s gegen 3,7 s mit -O0) - der Preis dafür, dass
Rasterizer und Engines schnell bleiben, etwa 4 s.

**Laufzeit** (die Benchmarks von `tests/bench` mit 30-mal so vielen Durchläufen, Release, gcc, kürzester von 7, Last 5-11; alle drei mit `--toolchain gcc`,
die Schnellbuilds geteilt):

| ms | alloc | array | fib | float | lambda | list | loop | method | string | Summe |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| -O2 (normal, eine Datei) | 39 | 225 | 7,9 | 97 | 119 | 128 | 46 | 7,6 | 34 | 704 |
| Schnellbuild -O0 | 267 | 1656 | 12 | 413 | 752 | 691 | 480 | 255 | 388 | 4913 |
| Schnellbuild -O1 | 50 | 257 | 6,6 | 99 | 142 | 133 | 41 | 25 | 78 | 831 |

-O0 läuft 5- bis 30-mal so langsam (zusammen 7-mal), -O1 fast wie -O2 (zusammen 1,2-mal; `method` und `string` 2- bis 3-mal - die Teilung, siehe oben,
und weniger Einbetten). Für einen Test, der nur starten und ein paar Klicks tun soll, reicht -O0; wer mit dem Testbuild misst oder viel rechnet, nimmt -O1
(Standard bleibt -O0).

### Tests

* `FIRE_TESTS_ONLY=publish` (`PublishTests.QuickBuild`): `--quick` auf der Befehlszeile, Flags und Teilung je Toolchain, der Schlüssel des Programm-Caches
  (normal, -O0, -O1 je für sich, derselbe Schnellbuild aus dem Cache), ein Schnell-Publish mit Marke und eigenem Stand "aktuell", beide Programme laufen.
* `FIRE_TESTS_ONLY=native` mit `FIRE_SPLIT=1` (und `FIRE_SPLIT_UNIT_KB=16`/`32`, damit auch kleine Fälle in viele Einheiten zerfallen) über die Familien Besitz,
  Ausnahmen, Abbruch, Reflection, JSON, inline c, Strings, Spezialisierungen, Bytes, Await, Tasks, Threads/Lambdas und die Fälle mit ui, Http und SQLite:
  dieselben Ausgaben (AddressSanitizer/UBSan). Was dabei auffiel und behoben ist: der Zustand der Plattform (`FIRE_ONCE`, die grünen Threads liefen nicht),
  die Warnung über die Einrückung. Abweichend bleiben unter `FIRE_SPLIT=1` nur Prüfungen, die die Form des C in `NativeSources.Program` ansehen (dort steht jetzt
  nur Einheit 0: Prototypen der Natives in C++, `#include` eines Ziels).
* **Die ganze native Gruppe mit `FIRE_SPLIT=1`** (Einheiten in Standardgröße, unter AddressSanitizer/UBSan; der Lauf brach nach 1049 von 1418 Prüfungen ab, weil
  die Objektdateien der Einheiten die Platte füllten - die Tests löschen sie jetzt nach dem Binden): von den 516 Fällen "Native == VM" **512 gleich**; die vier
  übrigen: zwei Fehler der Teilung, behoben und von Hand nachgeprüft (eine Deklaration im Kopf hinter einem `//`-Kommentar der Zeile davor; eine Warnung
  `-Wformat-truncation` aus `fire_shortestE`, die gcc erst sieht, wenn er es in eine kleine Einheit einbettet - fire_rt.h schaltet sie dort ab), ein Leck von
  lavapipe (Vulkan-Treiber, scene3d) unter LeakSanitizer und ein Fall aus der Zeit, als die Platte voll war. Daneben abweichend: Prüfungen der Form des C
  (`Interface-Aufrufe`, `readonly static`, `defined`-Rechnen, typisierte Arrays sehen in `Program` nach Text, der jetzt in einer anderen Einheit steht) und Wine.
  Ein zweiter, vollständiger Lauf nach den Korrekturen steht aus (er wurde von einem Neustart der Sitzung beendet).
* Native-Debugger mit `FIRE_SPLIT=1`: alle Fälle wie in der einen Datei (gdb hält in einer Funktion einer anderen Einheit); nicht prüfbar war Wine (es stürzt hier
  auch mit der einen Datei ab: `free(): invalid pointer`).
* Von Hand: gcc, clang, TinyCC (`--split on`), ein Debug-Build, MinGW (baut), Emscripten (baut), grüne Threads und TinyCC mit Threads (`nm` ohne doppelten Zustand).
* Neu in der nativen Gruppe (ohne `FIRE_SPLIT`): "Teilen (NATIVE_SPLIT)" - `auto` lässt 40 Fälle byte-gleich, `on` teilt deterministisch (zweimal erzeugt, gleiche
  Einheiten), TinyCC bleibt eine Datei, ein geteiltes Programm baut ohne Warnung und läuft unter den Sanitizern.

### Offen

Die Größe (LTO, Phase 4, oder weniger Kopien: die Feld-Helfer einer Einheit `static` nur, wo sie eingebettet werden); Phase 3. msvc, der Kopf je Einheit
und Phase 2: siehe 8.

## 8. msvc, Libraries in Einheiten und Phase 2 (forge-c)

Was nach Phase 1 in forge-c (native/forge) dazukam - der Anlass: spark (`tools/spark/app/spark.fireproj`, linkage `shared`) brauchte mit msvc auf Windows
etwa 35 Minuten, weil msvc nie teilte (linkage `shared` fällt mit msvc auf `static` zurück: das Programm eine C-Datei, jedes Modul eine, `ui` 14 MB).

### `FIRE_BUILD_TIMES` in forge-c

`FIRE_BUILD_TIMES=1` schreibt auf die Fehlerausgabe (`[build-times] ...`): das Frontend, Frontend und Generator zusammen, je Einheit und je Modul die Wand- und die
**CPU-Zeit** des Compilers (POSIX: `wait4`, Windows: `GetProcessTimes`), das Binden, je Lauf nebeneinander die Summe, die längste Kette und wie viele Einheiten aus
dem Cache der Objekte kamen.

### msvc teilt

`auto` und `on` teilen jetzt auch mit msvc (`fgSplitToolchainCan`, `fgSplitAutoToolchain`): `cl /c` je Einheit nebeneinander (`/Fo:<einheit>.obj`, `/Tc`), dann
ein `cl`, das nur die Objekte bindet (ohne `/Tc`, ohne `/Fo`). cl kennt kein `__OPTIMIZE__`: ein optimierender Bau definiert für die Einheiten
`/DFIRE_SPLIT_OPTIMIZE` (der Kopf setzt damit `FIRE_SPLIT_INLINE`). Ein Debug-Build übersetzt die Einheiten mit `/Z7` statt `/Zi` (die Debug-Informationen im
Objekt - nebeneinander schrieben sonst alle dieselbe `vc*.pdb`, C1041), gebunden mit `/Zi`. Ist eine Befehlszeile länger als 30 000 Zeichen, geht sie über
eine Antwortdatei (`@datei`) an cl, link und lib. Mit linkage `static` (auch `shared`, das bei msvc `static` wird) werden die großen Module wie unten in
Einheiten übersetzt und mit `lib.exe` archiviert. Geprüft ist hier nur der Plan (`tests/linkage/msvc-plan`, ein `cl`, das nichts tut, auf dem PATH);
**auf Windows mit MSVC von Hand zu prüfen**: ein Bau von spark mit `--toolchain msvc` (cold, warm, nach einer Zeile), ein Debug-Build, ein Bau mit `--quick`.

### Die Libraries in Einheiten (linkage `static` und `shared`)

Ein Modul, dessen C mindestens 2 M Zeichen hat und das keine eigenen Natives in C hat (deren Deklarationen gingen in den Kopf), wird mit `static` wie mit
`shared` geteilt wie ein Programm; die Einheiten liegen im Ordner der Library im Cache, werden nebeneinander mit allen anderen Ketten übersetzt und dann
gebunden (`shared`, `-Wl,-soname`) bzw. archiviert (`static`: `ar`, `lib.exe`). Ihre Symbole sind `hidden` und tragen das Präfix des Moduls (`mui_`), zwei
Archive treffen sich beim Binden also nicht. `FIRE_SPLIT=1` (`on`) teilt jedes Modul, gleich wie groß (für die Tests), `--split off` keines; der Stempel im
Schlüssel der Library sagt `|split` bzw. `|split-on`. Nicht geteilt: DLLs (MinGW `shared`) und Module mit eigenen Natives (bei spark `pkg:circuits`, 8 MB C:
240 s in einer Einheit, die längste Kette eines kalten Baus). Die JSON-Engine (`FIRE_JSON_IMPLEMENTATION`) steht in Einheit 0 ihres Moduls, nicht im Kopf.

### Phase 2: der Cache der Objekte und stabile Einheiten

**Der Cache der Objekte** (`build/builder.c`, `objects/` im Cache der Libraries je Ziel): jede Einheit eines geteilten Programms und einer Library in Einheiten
hat einen Schlüssel - SHA-256 über den Text der Einheit, den Kopf daneben (`fire_program.h`), alles, was die Einheiten des Bauordners einbinden (Runtime,
Plattform, Header der Packages: jede Datei außer den Quellen, Objekten und dem Kopf), den Befehl (die Ordner neutral), den Namen der Einheit und den Compiler
(`ToolchainStamp`, Größe und Zeit des Programms). Ist das Objekt da, wird es kopiert statt übersetzt (`[build-times] unit ...: from the object cache`); sonst
übersetzt und abgelegt (über eine temporäre Datei und `rename`, zwei Bauten zugleich stören sich nicht). Nicht für Debug-Builds (ihre Debug-Informationen
nennen die Ordner), `custom` und Watcom. `FIRE_PROGRAM_CACHE=0` schaltet ihn mit dem Cache der Programme ab; `FIRE_OBJECT_CACHE_MB` (Standard 2048) ist seine
Größe, die zuletzt benutzten bleiben (ein Treffer erneuert die Zeit der Datei).

Damit der Cache trifft, darf eine Änderung in einer Klasse nur deren Einheit ändern. Drei Dinge dafür (nur im geteilten Programm - **die eine Datei bleibt Byte
für Byte, wie sie war**):

1. **Namen aus dem Inhalt** (`psStableNames`, gen/split.c): ein Durchgang über den ganzen Text vor dem Teilen benennt um, was der Generator in der Reihenfolge
   nummeriert, in der er es findet - jeder Bezeichner außerhalb von Strings, Zeichen und Kommentaren, nicht in den Natives:
   * eine Funktion `fN` (mit allem, was ihren Namen trägt: `kFI_fN`, `fN_c`, `fN_t`, `FR_fN`, `HT_fN_k`, `C_fN_k`, ...) heißt
     `fs_<modul>_<Klasse>__<Member>_<i>` (wie die exportierten Namen der Module, `fx_<modul>_<Klasse>__<Member>_<i>`): `i` zählt gleiche Namen in der
     Reihenfolge ihrer Schlüssel (Quelle, erste Zeile) - Überladungen, Lambdas einer Klasse (`<Klasse>__lambda_<i>`); eine spezialisierte Kopie trägt einen
     Hash ihrer Argumente (`__List__Add_sxxxxxxxx`). Im Modul bleibt das Präfix davor (`mui_fs_...`).
   * ein String `K<i>` (und `K<i>_d`) heißt `K_<hash seiner Zeichen>`;
   * ein Typargument `ta_N` (mit `tah_N`, `tai_N`, `taa_N`) heißt nach dem Text des Typs und dem, was ihn hält (`ta_h<hash>`); eine Liste `tl_N` nach ihren
     (umbenannten) Typargumenten, `tio_N` nach seinen Namen.
   Zwei gleiche Hashes bekämen ihre Nummer dazu (nie zwei gleiche Namen). Das Programm tut dasselbe, nur seine Symbole heißen anders.
2. **Ein Kopf, der sich selten ändert**: `fire_program.h` hat nur noch die Schalter, `fire_rt.h`, die Typen, `#define`s, Gruppen (`#if`) und die Prototypen der
   Natives - und die Deklarationen, die er selbst nennt. Jede Einheit bekommt die Prototypen und `extern`-Deklarationen, die sie benutzt (die ihrer Helfer mit),
   sortiert, und die `static inline` Helfer, die sie benutzt, mit ihren Prototypen (ohne Optimierung: deren `FIRE_PS`-Deklarationen; die Einheit, die sie einmal
   definiert, alle). Ein neuer String oder eine neue Funktion ändert so die Einheiten, die sie benutzen, nicht den Kopf (beim Assistenten waren das 0,8 MB, die
   jede Einheit las; bei spark jetzt 29 KB).
3. **Einheiten Klasse für Klasse** mit Grenzen und Namen aus Modul und Klasse: die Funktionen sind nach (Modul, Quelle, erste Zeile, Klasse, Art) sortiert; eine
   Klasse (mit ihren Lambdas und Kopien) mit mindestens den Kosten einer Einheit steht allein (`fire_program_<modul>_<Klasse>.c`; eine sehr große in Stücken,
   geschnitten hinter einem Member, dessen Hash es sagt: `..._<Klasse>__<Member>.c`), kleine Klassen kommen zusammen, bis die Einheit die halben Kosten hat und
   der Hash von Modul und Klasse es sagt (oder die vollen Kosten erreicht sind); ein neues Modul beginnt eine Einheit, sobald die laufende die halben Kosten hat.
   Die Helfer ebenso, in ihrer Reihenfolge, geschnitten nach dem Hash ihres Namens (ab den Kosten einer Einheit, höchstens das Dreifache), benannt nach dem
   ersten (`fire_program_h_<name>.c`). Eine neue Funktion verschiebt so nur die Grenzen ihrer Einheit. Ein Name, der zweimal vorkäme, bekommt `_2`; ein sehr
   langer wird mit einem Hash gekürzt. Zu den Kosten eines Helfers zählen die `static inline` Helfer, die er (und die wiederum) benutzt und die seine Einheit
   noch nicht übersetzt (`psInlineCost`): ein kleiner Helfer, der nur `gf_`/`sf_` ruft (die Reflection, `rfa_<Name>`), kostet fast nur das, was er einbettet -
   ohne das kamen bei spark 2 000 solche Helfer in eine Einheit.

**Reflection in Stücken** (NATIVE_BACKEND.md "Reflection in Tabellen"): `Reflect.Get/Set/Call/New` waren je eine Funktion (bei spark `rf_call` 20 500 Zeilen,
`rf_new` 5 300, `rf_get`/`rf_set` je 3 000), die der Split nicht teilen konnte; jetzt sind es Tabellen in Einheit 0 und kleine Helfer mit Namen aus dem
Inhalt (`rfa_<Name>`, `rfw_<Klasse>`), die er wie alle Helfer verteilt. Gemessen an spark (`--split on`, `--toolchain files`, gcc 13 `-O2 -c`, jede Einheit für
sich, ein Kern, CPU-Zeit; ein geteilter Rechner, ±10 %), Einheit 0 und die Einheiten der Helfer:

| | Einheiten | CPU zusammen | die längste |
|---|---:|---:|---:|
| vorher | 24 | 494 s | 185 s (`fire_program_h_call_ViewOutline_1.c` mit `rf_get`/`rf_set`, 9,4 MB) |
| Reflection in Tabellen | 24 | 470 s | 127 s (`fire_program_h_rfa_Package.c`: 2 000 `rfa_`) |
| dazu die Kosten der eingebetteten Helfer | 51 | 489 s | 13 s |

Die Einheiten der fire-Funktionen bleiben, wie sie waren.

Was bleibt: die Klassen-Ids (Zahlen in den Verteilern und Deskriptoren) hängen von der Reihenfolge der Klassen ab - eine neue Klasse ändert die Helfer-Einheiten
und Einheit 0; die `#line` hinter einer eingefügten Zeile ändern sich (richtig so) - in den Einheiten derselben Quelle; Einheit 0 (alle Daten, alle Strings)
ändert sich mit jedem neuen String (sie ist billig: Daten, kaum Code).

**Die Kosten einer Einheit**: das Programm 600 KB (`FIRE_SPLIT_UNIT_KB`), eine Library das Doppelte - fest, nicht mehr ein Viertel der Library (dann hing
jede Grenze an der Größe des Ganzen, und `ui` bestand aus vier Einheiten von 3-9 MB). Eine erste Fassung mit kleineren Einheiten (eine Klasse ab einem Viertel
der Kosten allein, jedes Modul eine neue Einheit) gab spark 102 Einheiten im Programm statt 22 und 47 % mehr CPU-Zeit fürs Programm (607 s statt 413 s): jede
Einheit liest die Runtime (`fire_rt.h`, 0,8 MB) und übersetzt die `static inline` Helfer, die sie benutzt, noch einmal - eine leere Einheit kostet mit -O2 etwa
1 s. Mit den Grenzen oben sind es 26 Einheiten und dieselbe CPU-Zeit wie vorher.

### Messungen (spark)

spark (`tools/spark/app/spark.fireproj`: das Programm 10 500 Zeilen fire, mit ui, ui.code, circuits, markdown, ... als Libraries), gcc 13.3, 4 vCPUs,
`FIRE_BUILD_JOBS=4`, **mit Last von außen** (zwei andere Agenten bauten und testeten; Last 5-9 - die Wand-Zeiten sind darum nur grob vergleichbar, die
CPU-Zeiten und die Zahl der Einheiten belastbar). "vorher" ist forge-c vor diesen Änderungen (nur mit den Zeilen von `FIRE_BUILD_TIMES`), die Wand-Zeit die
des ganzen `forge build`, CPU die Summe von forge und allen Compilern (user). "eine Zeile": in `tools/spark/app/Rename.fire` (`Renamer.CheckName`) eine
Bedingung mit einem neuen String erweitert bzw. eine Zeile mit einem neuen String eingefügt.

| linkage `shared` | vorher | nachher |
|---|---:|---:|
| kalt (alle Libraries neu): Wand / CPU | 22 min 54 s / 33 min 0 s | 17 min 3 s / 32 min 20 s |
| davon Frontend und Generator | 71 s | 68 s |
| Programm: Einheiten / CPU der Compiler | 22 / 413 s | 26 / 409 s |
| Libraries: Ketten / CPU der Compiler | 80 / 1529 s | 93 / 1493 s |
| längste Kette | `ui`, eine Einheit von 9 MB: 348 s (CPU 165 s) | `pkg:circuits` (eigene Natives: eine Datei, 8 MB): 242 s (CPU 134 s) |
| ohne Änderung (Libraries im Cache) | 7 min 3 s (CPU der Compiler 443 s: alle 22 Einheiten) | **26 s** (alle 26 Einheiten aus dem Cache) |
| eine Zeile geändert | 3 min 46 s (CPU 401 s: alle 22 Einheiten) | **52 s** (1 Einheit übersetzt, CPU 28 s) |
| eine Zeile eingefügt | (wie geändert) | **51 s** (2 Einheiten: die der Klasse und Einheit 0 mit dem neuen String) |

Ohne Änderung und nach einer Zeile bleibt der Generator (~22 s) der größte Teil; die eine Einheit, die sich ändert, ist hier 1,5 MB groß (die Klasse
`Renamer` mit kleinen Klassen von `Player` an) und braucht 28 s. Der kalte Bau ist CPU-gebunden (32 min CPU auf 4 Kernen): er wird durch die Teilung nicht
billiger, nur gleichmäßiger - die längste Kette ist jetzt eine Library, die nicht geteilt wird (`pkg:circuits`, offen).

Mit linkage `static` - so baut msvc spark (`shared` fällt dort auf `static` zurück) - und `--split off` als Ersatz für msvc bisher (keine Teilung; gcc statt
cl, msvc selbst ist hier nicht zu messen):

| linkage `static` | `--split off` (wie msvc bisher) | geteilt (`auto`, wie msvc jetzt) |
|---|---:|---:|
| kalt: Wand / CPU | 10 min 33 s / 28 min 44 s | 11 min 52 s / 32 min 2 s |
| längste Kette | das Programm, eine Datei von 19 MB: 512 s (CPU 383 s) | `pkg:circuits`: 173 s (CPU 130 s) |
| danach | `ui`, eine Datei von 14 MB: 305 s (CPU 229 s) | die Einheit `MainWindowMarkupBase` des Programms: 126 s (CPU 92 s) |
| ohne Änderung | das ganze Programm neu (CPU 383 s, eine Kette) | **33 s** (alle 26 Einheiten aus dem Cache) |
| eine Zeile geändert / eingefügt | ebenso | **59 s** (1 bzw. 2 Einheiten übersetzt) |

Auf 4 Kernen ist der kalte Bau in beiden Fällen durch die CPU begrenzt (40 Module nebeneinander): geteilt kostet er 11 % mehr CPU, die Wand-Zeit gewinnt
nichts. Was die Teilung ändert, ist die **längste Kette** (512 s -> 173 s): auf einem Rechner mit mehr Kernen (Wand ~ max(CPU / Kerne, längste Kette)) und
mit einem langsameren Compiler (cl /O2) bestimmt sie die Wand-Zeit - bei 8 Kernen etwa 8,5 min gegen 4 min mit gcc. Der größte Gewinn ist der Bau danach:
ohne Änderung oder nach einer Zeile eine halbe bis eine Minute statt des ganzen Programms.

Tests: `tests/linkage/split-objects` (ein geteiltes Programm, eine Zeile mit einem neuen String in einer Klasse geändert: deren Einheit wird übersetzt, mindestens
20 andere kommen aus dem Cache, die Ausgabe bleibt), `tests/linkage/split-libraries` (`static` und `shared` mit `FIRE_SPLIT=1`: jede Library in Einheiten),
`tests/linkage/msvc-plan` (die Befehle mit msvc).

Die native Gruppe mit `FIRE_SPLIT=1` (forge-c, `conformance native -j 1 --engine native`, gcc, Einheiten von 16 KB; die Fälle ab 3810 und die mit ui und
Http-Seiten ab 3216 mit 128 KB, weil jedes Programm in Hunderte Einheiten zerfällt und ein Fall mit ui so 5 Minuten braucht): von 571 Fällen 564 mit
denselben Ausgaben, 3 nicht gelaufen (MySQL, SQL Server, Postgres ohne Server). Abweichend nur
die vier Prüfungen der Form des C (`cgen`: 4710, 4720, 4730, 4740 - sie suchen `static ... f*_c`, geteilt heißen die Funktionen `fs_...` und sind nicht
`static`; ebenso vor diesen Änderungen, ohne `FIRE_SPLIT` gleich). Gefunden und behoben: mit Einheiten von 16 KB hatte ein Programm mit Http 66 KB
Thread-lokalen Speicher (jede Einheit, die `unitFactor`/`unitConvert` aus fire_rt.h ausgibt, hat ihren eigenen Cache von 1,4 KB), glibc nimmt ihn vom
Stack, und der Poll-Thread mit 64 KB startete nicht (`could not start a thread`); `fire_thread_start` (POSIX) versucht es dann mit der Standardgröße. Offen:
diese Caches einmal je Programm statt je Einheit.
