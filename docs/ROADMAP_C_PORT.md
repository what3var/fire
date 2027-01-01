# Roadmap: VM und Compiler von .NET nach C

**Abgeschlossen.** forge (Compiler, Generator, Linker, Projektwerkzeuge, `forge serve`) und die VM sind C11, geschrieben im November 2026 nach dem Vorbild einer
Implementierung in C#. Die C#-VM ist seit dem 23.11.2026 entfernt (M1), das C#-forge und der C#-ember seit dem 23.11.2026 (M3), das C#-spark mit `src/` und
`fire.sln` seit dem 22.12.2026 ([ROADMAP_IDE.md](ROADMAP_IDE.md#phase-f6---ablösung-f-m6-kein-net-mehr)). Im Repository steckt kein .NET mehr.

Hier stehen die Leitentscheidungen, die weiter gelten, die gemessenen Ergebnisse und was offen geblieben ist. Wie der Code heute aufgebaut ist, steht in
[FORGE_C.md](spec/FORGE_C.md), [VM_C.md](spec/VM_C.md), [FORGE_SERVE.md](spec/FORGE_SERVE.md) und [EMBED.md](spec/EMBED.md).

| Teil | Ort |
|---|---|
| Runtime, gemeinsam für native Programme und die VM | `native/runtime` |
| VM (`libfirevm`, Programm `fire`) | `native/vm` |
| Compiler und Werkzeuge (`libforge`, Programm `forge`) | `native/forge` |
| gemeinsame Hilfen (Arena, Namen, geordnete Maps) | `native/base` |
| Tabellen (Opcodes, Fehlercodes, Natives, Prelude) | `native/tables` |
| Packages `forge` und `script` | `packages/forge`, `packages/script` |
| Testfälle als Dateien | `tests/cases` ([testing.md](tools/testing.md#the-cases-as-files-testscases)) |

## Leitentscheidungen

### L1. Eine Runtime: die VM ist ein Interpreter auf `fire_rt.h`

Die VM hat kein eigenes Wertmodell. Sie lädt Bytecode und führt ihn über dieselben Funktionen aus, die der Generator in `fire_program.c` aufruft: `Value`
(16 Byte), Objekte mit Klassen-Deskriptoren, Besitzlisten, Ausnahmen mit `resume`, Threads, Aktoren, die gemeinsame Domäne der Globals. Darum verhalten sich VM
und nativ gleich.

**Der native Build zahlt nichts dafür** (Entscheidung des Benutzers):

* Was nur die VM braucht, steht in `native/vm` oder in der Runtime hinter `FIRE_VM`; ohne den Schalter ist `fire_rt.h` für den Präprozessor dasselbe.
* Keine neuen Felder in `Value`, im Objektkopf, in Klassen-Deskriptoren oder Frames und keine neuen Prüfungen auf den schnellen Pfaden. Braucht die VM mehr Daten
  je Objekt oder Klasse, liegen sie in Seitentabellen der VM.
* Wo das nicht reicht, verliert die VM: sie nimmt den langsameren Weg oder eine eigene Fassung der Funktion.

### L2. Die Naht ist das Bytecode-Format

Frontend, VM und Generator treffen sich an der Programmdatei `.fbc` ([BYTECODE.md, Abschnitt 48](spec/BYTECODE.md#48-das-dateiformat-fbc)).

### L3. Mechanischer Port 1:1

Der Port ging Datei für Datei, mit denselben Namen und derselben Reihenfolge der Ausgabe, damit jeder Schritt byte-gleich geprüft werden konnte. Davon bleibt für
den C-Code: Maps mit Einfügereihenfolge (die Ausgabe hängt daran), Arenen je Übersetzung statt einzelner `free`, Quelltext in UTF-16-Einheiten gezählt.

### L4. Werkzeuge sind Prozesse mit Protokoll

spark spricht mit forge und der VM über Prozesse: die Befehlszeile mit dem [Bericht](tools/forge.md#the-report-for-tools), `forge serve` für die Sprachdienste, das
[Debug-Protokoll](spec/NATIVE_DEBUG_PROTOCOL.md) für VM und native Programme. Ein abgestürztes Programm reißt die IDE nicht mit.

### L5. Tests sind Daten

Die Fälle liegen als Dateien in `tests/cases`; `forge conformance` führt sie aus.

### L6. Compiler und VM sind Bibliotheken und Packages

`forge` und `fire` sind dünne Programme um `libforge` und `libfirevm` mit einer C-Schnittstelle (`fire_embed.h`), auch als Packages `forge` und `script`. Für den
C-Code heißt das: alles hängt an einem Kontext, kein `exit` und kein `fatal` (Fehler kommen beim Wirt an, ein Skript endet, der Wirt läuft weiter), im nativen Wirt
teilt das Skript dessen Runtime, und der Compiler braucht vom Wirt nur Speicher und Dateien.

## Prüfungen für den nativen Build

Gelten für jede Änderung an `native/runtime` oder am Generator, die das erzeugte Programm nicht ändern soll: `fire_program.c` über den Korpus byte-gleich, Größe
(`forge build --stats`) und Geschwindigkeit (die Benchmarks aus [NATIVE_BACKEND](spec/NATIVE_BACKEND.md)) nicht schlechter, die native Testgruppe auch mit
`FIRE_SPLIT=1` ([NATIVE_SPLIT.md](spec/NATIVE_SPLIT.md)). `tests/native-baseline.py measure <forge> <stand.tsv>` misst, `compare <vorher.tsv> <nachher.tsv>`
vergleicht; `tests/reference.sh <forge> <ordner>` schreibt einen Referenzstand über den ganzen Korpus. In `native-baseline.py` fehlen noch ein `ui`-Programm und ein
DOS-Ziel.

## Gemessene Ergebnisse

* **VM:** 1,7- bis 9-mal so schnell wie die C#-VM (`tests/bench`, Performance: zusammen 255 ms gegen 697 ms), 13,7 MB RSS gegen 77 bis 129 MB.
* **Frontend:** AST rund 4-mal, Diagnosen rund 3-mal so schnell wie der C#-Compiler. Im Editor: ein Tastendruck 3 bis 8 ms.
* **Nativer Build:** mit der VM auf derselben Runtime byte-gleich zu vorher, nichts größer oder langsamer. Ein leeres Programm hatte 22,7 KB, `list` 104,7 KB
  (gcc 13, Linux x64, November 2026).

## Phasen

### Phase A - Vorbereitung

Umgesetzt: das Format `.fbc`, die Tests als Dateien, die Referenzstände, spark baut über die Befehlszeile von forge, Tabellen aus einer Quelle (`native/tables`),
das C in Einheiten geteilt (Phase 1 von [NATIVE_SPLIT.md](spec/NATIVE_SPLIT.md); offen dort: die Größe des geteilten Programms).

### Phase B - die VM in C

Umgesetzt ([VM_C.md](spec/VM_C.md)): alle Opcodes, Threads, Natives der Packages über die
[C-ABI](../native/abi/fire_pkg_abi.h), Reflection, JSON, Probes, Module, Plugins, der Debug-Agent.

### Phase C - das Frontend in C

Umgesetzt ([FORGE_C.md](spec/FORGE_C.md), [FORGE_SERVE.md](spec/FORGE_SERVE.md)): Lexer bis Linker, die Generatoren für `.fxml`, `.biscuit` und `.fdata`, `forge serve`.

### Phase D - Backend und Werkzeuge in C

Umgesetzt ([FORGE_C.md](spec/FORGE_C.md), [EMBED.md](spec/EMBED.md)): Generator, Toolchains, Linkages, Projekte, Store, Vorlagen, `conformance`, die Distribution,
`fire_embed.h` mit den Packages `forge` und `script`, libforge als eine Datei.

#### M3 Schritte 2 bis 5: umgesetzt (23.11.2026)

Das C#-forge, seine Bibliotheken und der C#-ember sind entfernt.

### Phase F - die IDE und ember nach fire (Ausblick)

Umgesetzt: ember ist fire (`tools/ember`, [ember](tools/ember.md)), spark ist fire (`tools/spark`, [ROADMAP_IDE.md](ROADMAP_IDE.md)).

## Offen

* **Tasks in der VM:** die VM hat je fire-Thread (auch je Aufruf eines `await [...]`) einen Thread des Systems und eine GIL: was wartet, hält niemanden auf, aber es rechnet nur einer. Für Tasks bräuchte sie Sperren um
  ihre Tabellen und ihren Zustand am Task (`FIRE_TASKS` gibt es nur ohne GIL). Siehe [ROADMAP_TASKS.md](ROADMAP_TASKS.md).
* **`Library`/`extern` in der VM unter Windows x64.** `inline c` läuft nur nativ (in der VM eine abfangbare `ArgumentException`).
* **Eingabe über den gerahmten Debug-Transport** für Natives der Packages.
* **Ausgabe je Thread:** die Ausgabe eines Threads trägt in spark nicht den Namen des Threads (`fire` schreibt sie auf stdout).
* **Tabellen hinter den Natives der Basistypen** (`__StringCall` mit einer Methodennummer): die Nummern stehen im Prelude, ihre Bedeutung in `fire_rt.h`. Die Codes
  der Typprüfung (`TC...`) haben keinen Katalog wie `errors.def`.
* **`forge serve`:** Vergleichsprüfungen für Hover, Signatur und Definition; übersetzte Einheiten über Analysen hinweg merken.
* **Fehler aus Resolver und Compiler nennen im Bericht** von `forge bytecode`/`forge build` eines Projekts ihre Datei nicht immer.
* **Windows, ungeprüft:** ein nativer Build mit einem Compiler unter echtem Windows (auch in Ordnern mit Umlauten: forge gibt die Pfade richtig weiter, ob der Compiler sie
  in seinen eigenen Dateien verträgt, ist offen), das Beenden der Werkzeuge beim Abbrechen, ein
  Zeitlimit für Prozesse, der Bau mit einem echten MSVC (`cl`, `link`, `vswhere`), der Installer. **Ungeprüft auch:** ein echter Download von TinyCC/w64devkit.
* **Tests:** FreeRTOS, ESP32, Fenster, Scene3D, AI, BIOS/QEMU und DOS laufen nur, wo die Maschine die Werkzeuge hat; die Anzeige des Hosts und der Geräte-Host
  unter Wine fehlen.
* **Einbetten** ([EMBED.md](spec/EMBED.md#offen)): `libfirevm` (Paket `script`) für andere Ziele, `units` mit Open Watcom und `custom`, Übersetzungen
  nebeneinander, Abbruch und Zeitlimit eines Skripts, der **.NET-Wrapper** über `fire_embed.h`, ABI v2 der Paket-Natives.
* **ember:** Windows, der Quellbau eines Bibliotheksprojekts und echtes https gegen api.github.com sind nicht im Vergleich geprüft.

## Risiken

Die Risiken des Ports sind mit ihm erledigt. Geblieben sind zwei: das Entladen eines Skripts aus einer laufenden Runtime (L6) und das Weglassen ungenutzten Codes
gegen ein Skript, das alles erreichen könnte ([EMBED.md](spec/EMBED.md)); MSVC und macOS sind für Teile der Runtime ungeprüft.

## Entscheidungen

Vom Benutzer entschieden (15.11.2026): Compiler und VM in C, beide per Package einbindbar; Einbetten über eine C-Schnittstelle, ein .NET-Wrapper später; der native
Build darf nicht langsamer oder größer werden; spark spricht über Prozesse und Protokolle; `forge build --engine vm` bleibt. ember wurde fire.
