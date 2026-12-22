# Stack-Traces für Ausnahmen

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Was dieses Dokument über die C#-VM, den C#-forge (`CppGenerator*.cs`, `Prelude.cs`) und `fire.Testing` sagt, ist
> Geschichte; es gelten die Spalten und Absätze zur C-VM, zum nativen Build und zu forge-c (`native/forge/gen/trace.c`, `gen/debug.c`).

Status: **gebaut** (22.11.2026; die Wächter - `OutOfMemoryException`, `StackOverflowException`, der Handler eines Absturzes mit Exit-Code 70 - 06.12.2026, [14](#14-die-wächter-speicher-stack-absturz)): Format, Sprache, die C#-VM, die C-VM, die Einstellung (`#stacktrace`, Projekt, `--stacktrace`, `fire.native.json`) und der native Build mit Modulen (Schritte 4-6) in beiden forge ([Stand](#13-stand)), der Frame eines Natives bei Rückrufen, der Abschnitt des Wartenden bei `await [ ... ]` und spark (Dialog, Test-Explorer, 22.11.2026). Vorher: Heute hat eine Ausnahme keinen Stack-Trace: `print(e)` gibt `<object NotFound>`, eine
unbehandelte Ausnahme schreibt eine Zeile (`Unhandled exception of type 'NotFound': not found: b`, [Exceptions](../language/14-exceptions.md)). Dieses
Dokument legt fest, was ein Trace ist, wo er entsteht, was die Sprache davon zeigt, was er in jedem Ausführungsweg kostet (gemessen, [unten](#5-kosten-im-nativen-build-gemessen))
und in welchen Schritten er kommt.

## 1. Was es heute gibt

| Weg | Frames zur Laufzeit | Zeile je Frame | Trace heute |
|---|---|---|---|
| **C#-VM** (`src/fire.Runtime/VM.cs`) | `_frames` (`CallFrame`: Rücksprung-Chunk und -IP, Scope, `this`) | `Chunk.GetLocation(ip)` über die Zeilentabelle | nur unter dem Debugger von spark: `CaptureErrorTrace` (`VmDebugTarget`), `RecordThrowTrace` bei jedem `throw`, `UnhandledTrace` (Quellindex, Zeile; ohne Funktionsnamen) |
| **C-VM** (`native/vm`) | `VmFrame` auf dem Stapel der VM (Chunk, IP, `proto`) | die Zeilentabellen des Chunks (`VmChunk.lines`) - **nur wenn die `.fbc` sie hat**: `forge bytecode` ja, ein gepacktes Programm (`forge build --engine vm`) nein | nur im Debugger (`vm_debug.c`, Frames für den Agenten) |
| **nativ Release/Performance** (`CppGenerator`, `fire_rt.h`) | keine; nur der C-Stack | `#line` vor jeder Instruktion (für gdb und die Meldungen des C-Compilers, [NATIVE_BACKEND.md](NATIVE_BACKEND.md)) | keiner |
| **nativ Debug** (`CppGenerator.Debug.cs`, `fire_debug.h`; in forge-c `native/forge/gen/debug.c`) | Schatten-Stack `DbgFrame` je fire-Funktion (Wrapper `fN` → `fN_b`) | `FIRE_DBG_L(quelle, zeile, zustand)` am Anfang jedes Bereichs der Zeilentabelle und an jedem Sprungziel | im Debugger (`NativeDebugTarget.UnhandledTrace` fragt den angehaltenen Thread) |

spark zeigt den Trace des Debuggers schon an: im Dialog einer unbehandelten Ausnahme (`ReportRuntimeErrorAsync`: "Stack (innermost first): at <datei>line N")
und im Output-Panel (`AfterStep`). Ohne Debugger - `fire run`, ein gebautes Programm, `forge test`, ein Absturz beim Kunden - gibt es nichts.

**Was die Sache einfach macht.** In allen vier Wegen läuft ein `catch` **auf der Wurfstelle** (für `resume`): nativ ruft `throwValueR` den Catch-Block als
Funktion oben auf dem Stack der Wurfstelle auf, die C-VM über den Handler-Stapel der Runtime ebenso, die C#-VM friert die Frames der Wurfstelle ein
(`CaptureContinuation`). Und eine Ausnahme, die nichts fängt, beendet das Programm **an der Wurfstelle**, ohne abzurollen (`reportUnhandled`, `exitNow(1)`).
Beim `throw` ist der ganze Stack also noch da - **dort** wird der Trace genommen, an genau einer Stelle je Weg: `throwValueR` (nativ und C-VM),
`VM.ThrowException` (C#-VM).

**Was nicht geht**: den Trace erst beim Abrollen sammeln (jede Funktion hängt ihre Zeile an, wenn sie nach einem Aufruf `g_unwind.active` sieht - das
kostete auf dem heißen Weg nichts). Ein passender `catch` läuft, bevor irgendetwas abgerollt ist, und eine unbehandelte Ausnahme rollt gar nicht ab; ein
Programm ohne `try` hat außerdem keine Prüfungen (`FIRE_EXCEPTIONS`).

## 2. Was der Benutzer sieht

### Das Format

```
Unhandled exception of type 'NotFound': not found: b
   at Store.Find (main.fire:16)
   at Store.Lookup (main.fire:21)
   at <main> (main.fire:30)
```

* Die **erste Zeile bleibt**, wie sie ist (der Text von `UncaughtScriptException` und `reportUnhandledIn`); darunter ein Frame je Zeile, der innerste zuerst,
  eingerückt mit drei Leerzeichen und `at`. Englisch wie alle Meldungen der Runtime.
* **Funktion**: die Namen des Debug-Builds (`CppGenerator.Debug.cs`, `DebugFuncName`): `Klasse.Methode`, `Klasse.construct`, `Klasse.destruct`, `<main>`,
  `<fire>` (der Rumpf eines `fire`-Blocks), `<lambda>`, `Klasse.<getter>` usw. Generische Methoden ohne Typargumente (`List.Add`, nicht `List<int>.Add`) - die
  C#-VM kennt die Spezialisierung nicht in jedem Fall, und der Trace muss in allen Wegen gleich sein.
* **Ort**: `(datei:zeile)`. Die Datei ist der Name **relativ zum Ordner der ersten Quelle** (des Projekts), so wie er im Trace jeder Maschine gleich aussieht
  (`main.fire`, `lib/util.fire`); eine Quelle ohne Datei `fire:source/N`. Code des Preludes und der Preludes der Imports: `(prelude)` ohne Zeile - der Benutzer
  kann mit der Zeile nichts anfangen, und sie ändert sich mit jeder Version. Die **Zeile** ist die der Datei: nach einem `#include` zählen die eingefügten
  Zeilen nicht, eine eingefügte `.fire` steht mit ihrem eigenen Namen und ihrer Zeile da (`parts/shapes.fire:4`, eine Quelle für sich nach denen des
  Programms), der Code eines erzeugten Skripts (`#include` einer `.fxml`, `.fsm`, ...) auf der Zeile des `#include` ([FORGE_C.md](FORGE_C.md#zeilen-nach-include-29112026)).
* **Tiefe**: höchstens 64 Frames; bei mehr die innersten 48, eine Zeile `   ... 1234 more frames ...` und die äußersten 16 (eine Endlosrekursion soll nicht
  tausende Zeilen schreiben und beim Wurf nicht tausende Frames kopieren). Dieselbe Regel in allen Wegen.
* **Ohne Zeilen** (ein Build mit `#stacktrace calls`, [unten](#7-empfehlung-je-modus-und-die-direktive)): `   at Store.Find (main.fire)`.
* **Ein Native, das zurückruft**: `   at __GRPHWinTick (native)` - der Name des Natives, wie der fire-Code es aufruft (der Prelude von `windows` ruft
  `__GRPHWinTick` in `Window.Tick`), statt des Orts `native`; in `e.Frames` die Datei `"(native)"`, Zeile 0.
* **Beim Eintritt** (eine Ausnahme, die eine Methode wirft, bevor ihre erste Zeile läuft - die Prüfungen ihrer Parameter: die Signatur eines Lambdas,
  `undefined lambda<int> callback` mit einem Lambda aus zwei Parametern): `   at Runner.Execute (entry) (main.fire:3)` - der Name, `(entry)` und die Datei der
  Methode mit ihrer **ersten Zeile** (der ersten Anweisung; die Zeile der Deklaration steht nicht in der Zeilentabelle). Vorher stand dort `(prelude)`:
  der Code vor der ersten Zeile hatte keinen Ort. In `e.Frames` der Name ohne `(entry)`, die Datei und diese Zeile. Nur mit Zeilen (`#stacktrace lines`);
  mit `calls` wie jeder Frame `(main.fire)`. Nicht für `<main>`. Intern ist die Zeile des Frames negativ (`-3`: C-VM `vmTraceLocationEntry`, nativ
  `TF.line = -3` aus `Chunk.EntryLocation`/`TraceLocationOf` in beiden Generatoren, `fire_traceFormat` schreibt `(entry)`). Klickbar wie jeder Frame.
* **Ohne Trace** (`#stacktrace off`, oder ein Wurf, dessen Frames nicht bekannt sind): nur die erste Zeile, wie heute.

### Die Sprache

```fire
try {
    Store.Lookup("b")
} catch (NotFound e) {
    print(e)                         // NotFound: not found: b
    print(e.StackTrace)              // die Zeilen "   at ..." wie oben, ohne die erste
    foreach (f in e.Frames) {        // StackFrame: Function, File, Line
        print(f.Function + " " + f.File + ":" + f.Line)
    }
}
```

| Mitglied | Typ | Bedeutung |
|---|---|---|
| `e.StackTrace` | `string` (Property, nur lesen) | der Trace als Text im Format oben, ohne die Kopfzeile; `""` für eine Ausnahme, die noch nie geworfen wurde oder ohne Trace gebaut ist |
| `e.Frames` | `StackFrame[]` (Property, nur lesen) | dieselben Frames als Records; `[]` wie oben |
| `StackFrame` | `record` im Prelude: `string function`, `string file` (voller Pfad wie `LinkedProgram.SourceFiles`, `""` für den Prelude), `int line` (0: unbekannt) | |
| `e.ToString()` | `string` | neu: `"Klasse: message"` (heute `<object Klasse>`). Ohne Trace - eine Ausgabe, die ein Test vergleicht, ändert sich nicht mit der Zeile |

`StackTrace` und `Frames` sind **keine Felder**: der Trace hängt in der Runtime am Objekt (siehe [3](#3-der-trace-in-der-runtime)); Reflection
(`Reflect.Fields`), JSON, `==` von Records und `print` sehen ihn nicht. Eine eigene Ausnahmeklasse muss nichts tun.

### Wo er erscheint

| Ort | Was |
|---|---|
| **unbehandelt, Konsole** (VM, nativ, `fire`, gepacktes Programm) | stderr: Kopfzeile und Trace; Exitcode 1 wie heute |
| **unbehandelt in einem Thread** ohne `catch threads` | dasselbe, mit dem Thread-Abschnitt ([4](#4-wo-der-trace-entsteht)) |
| **`print(e)`, `"" + e`** | nur `Klasse: message`; den Trace druckt man ausdrücklich (`print(e.StackTrace)`) |
| **spark, Output-Panel** | die Zeilen `at ... (datei:zeile)` sind **klickbar** (wie die Meldungen im Build-Log, `BuildLogPanelControl.Located`): ein neues Muster `\((?<file>[^():]+):(?<line>\d+)\)\s*$`, die Datei relativ zum Ordner der ersten Quelle des Laufs; Frames des Preludes nicht |
| **spark, Dialog einer unbehandelten Ausnahme** | wie heute, aber mit Funktionsnamen (heute nur `at <datei>line N`); Doppelklick auf eine Zeile springt dorthin. Unter dem Debugger bleibt das Stack-Panel der lebenden Frames, wie es ist |
| **`forge test`** | unter `ERROR`/`FAILED` (die Nachricht wird schon zeilenweise eingerückt, `TestRunner`) der Trace bis zur Testmethode: die Frames des Test-Treibers (`TestDriver`) und von `Testing.Assert` fallen weg - bei `FAILED` steht oben die Zeile des `Assert` im Test. Der Test-Explorer von spark zeigt ihn im Detail des Tests, klickbar |
| **der Debugger** | `stopped` mit Grund `unhandled` bekommt kein neues Feld: spark fragt die lebenden Frames wie heute. Neu ist nur, dass auch ein Release-Build ohne Debugger einen Trace druckt |

## 3. Der Trace in der Runtime

**Inhalt.** Ein Trace ist eine unveränderliche Liste von Frames `(Funktion, Zeile)` - die Funktion als Zeiger auf einen statischen Deskriptor
`FireFnInfo { const char* name; const char* file; }` (nativ: erzeugt je Funktion, in dem Modul, das sie enthält; C-VM: aus `VmProto` und der Quelle des
Chunks; C#-VM: aus `FunctionProto`/`Chunk`), die Zeile als `int32_t`. Formatiert wird erst, wenn jemand `StackTrace`, `Frames` liest oder die Ausnahme
unbehandelt endet - der Wurf selbst kopiert nur die Paare.

**Am Objekt.** Ein Block `FireTrace { refcount (atomar); n; omitted; frames[n]; next }` (`next`: der nächste Abschnitt, siehe `await` unten), auf den ein
verborgener Slot des Ausnahme-Objekts zeigt - nativ ein Wort hinter den Feldern von `Exception`, das der Generator in das Layout schreibt, aber nicht in
`fieldInfo`/die Reflection; C#-VM eine Eigenschaft von `ObjectInstance` für Objekte einer Ausnahmeklasse. Er ist unveränderlich: eine Kopie der Ausnahme
(`taking`, die Grenze eines Threads, `Completion.Fail`, ein Wert in einem Kanal) teilt ihn und zählt hoch; das Zerstören der Ausnahme zählt herunter. Der
Kopierer der Objekte (`ObjectCopier`, nativ `transferTree`/die Kopie über Threads) kennt die Ausnahmeklassen über ein Bit im Deskriptor der Klasse.

**Wann er gesetzt wird.** Beim **ersten** `throw` eines Objekts, in `throwValueR` (nativ, C-VM) und `VM.ThrowException` (C#-VM), bevor ein Handler gesucht wird
- also auch für die Ausnahmen der Runtime (`IndexOutOfBoundsException` aus `arrayGet`, `DivideByZeroException`, `DestroyedException`, ...), die alle dort
durchgehen. Hat das Objekt schon einen Trace, bleibt er (siehe Rethrow).

## 4. Wo der Trace entsteht

| Fall | Was der Trace zeigt |
|---|---|
| `throw new X()` | die Wurfstelle bis zum Anfang des Threads (des Programms: `<main>`) |
| ein Fehler der Runtime in einer Instruktion | dasselbe; die Zeile des obersten Frames ist die Zeile der Instruktion, nicht die einer Funktion der Runtime (die Runtime hat keine Frames) |
| **Rethrow** `catch (e) { ...; throw e }` | der **ursprüngliche** Trace (wie `throw;` in C#, nicht wie `throw e`): eine Ausnahme bekommt ihren Trace nur beim ersten Wurf. Wer einen neuen will, wirft eine neue Ausnahme |
| eine Ausnahme passiert ein `finally` (`UW_RETHROW`, `FinallyThrow`) | unverändert - das ist intern derselbe Wurf |
| `resume` | der Trace bleibt am Objekt; das Programm geht an der Wurfstelle weiter |
| ein `throw` **in** einem Catch-Block | der Stack ab der Funktion, der der `catch` gehört - **nicht** die eingefrorenen Frames der ersten Wurfstelle, über denen der Catch-Block läuft. Nativ: der Frame des Catch-Blocks hat als Vorgänger den Frame der Funktion mit dem `try` (wie im Debug-Build: `catchName` setzt `g_dbgTop = own_`), C-VM: das Laufen über `VmFrame` springt vom Catch-Frame (`rec`) zur Tiefe des Handlers, C#-VM: `_frames` ist schon so |
| ein Destruktor, ein Getter, ein Operator, `ToString()` (was die VM "verschachtelt" ausführt) | sie sind gewöhnliche Frames (`Klasse.destruct`, `Klasse.<getter>`); ein Destruktor beim Abrollen wirft ohnehin ins Leere (NATIVE_BACKEND "Bekannte Abweichungen") |
| **ein Native, das ein Lambda zurückruft** (Ereignis eines Fensters während `win.Tick()`, ein Lambda an ein Paket) | die Frames des Lambdas, darunter **ein Frame für das Native** (`at __GRPHWinTick (native)`), darunter der fire-Code, der das Native rief (`at Window.Tick (prelude)`, ...). Die Ausnahme wird beim Aufruf des Natives geworfen (SPEC 8.1.4) - ein zweiter Wurf desselben Objekts, der Trace bleibt der aus dem Lambda. Den Frame des Natives legt der Weg der Rückrufe in der Runtime (`callLam` aus einem Native, `fire_host` der Pakete) auf; ein Native, das nicht zurückruft, hat keinen |
| ein Rückruf aus einem **fremden Thread** eines Pakets (`fire_strandAttach`), an einem sicheren Punkt | der Trace beginnt am Lambda: `at <lambda> (ui.fire:12)` / `   (called from native code)` |
| **`fire { ... }`, `fire M()`**, ein Job von `fire global`, unbehandelt | die Frames des Threads bis `<fire>` bzw. `M`; darunter eine Zeile `   in thread 'Fire #1', started at main.fire:40` - der Ort des `fire` ist eine Konstante, die der Generator dem Start des Threads mitgibt (kein Trace des Erzeugers: das kostete bei jedem Start). `catch threads(e)` sieht denselben Trace an seiner Kopie |
| **`await M()`**, `await [ ... ]`, `await actor.M()`, `Completion.Wait()` | der Trace der Ausnahme aus dem Task (bei `await [ ... ]` bis zum Lambda des Aufrufs, auch wo er nicht in einem Task läuft), dann ein zweiter Abschnitt: `   --- awaited at ---` und der Stack des Wartenden an der Stelle des `await`. Der Wurf beim Wartenden ist ein Wurf eines Objekts mit Trace: statt ihn zu ersetzen, hängt die Runtime **an diesen Stellen** einen Abschnitt an (`FireTrace.next`, höchstens 4 Abschnitte). `Completion.Fail(e)` mit einer nie geworfenen Ausnahme: ihr Trace entsteht erst beim `Wait()` |
| `until`/Abbruch (`CancelledException`, `TimeoutException`) | die Stelle des Wartens, an der der Task den Abbruch bemerkt (`Sleep`, `Receive`, ...) |
| ein Kanal | Ausnahmen gehen nicht durch Kanäle, nur Werte; eine Ausnahme als Wert (`Channel<Exception>`) behält ihren Trace wie bei jeder Kopie |
| **Module** (Linkage `static`/`shared`, Plugins, Pakete in fire) | die Frames einer Bibliothek wie die des Programms, mit ihren Dateien (relativ zum Paket: `(http:server.fire:88)` - der Name des Pakets vor der Datei). `FireFnInfo` liegt im Modul; der Zeiger gilt, solange das Modul geladen ist. Ein Plugin wird nicht entladen; käme das, müsste es die Namen seiner Frames in die Traces kopieren, die noch leben |
| ein Modul, das **ohne** Frames gebaut ist (älterer Cache, `#stacktrace off` in der Bibliothek) | seine Funktionen fehlen im Trace, der Rest stimmt (der Stapel der Frames gehört der Runtime; ein Modul ohne legt nur keine auf). Die Einstellung gehört deshalb zum Schlüssel des Caches der statischen Bibliotheken |

## 5. Kosten im nativen Build, gemessen

### Die Kandidaten

| | Mechanismus | Was er beim Aufruf kostet | Zeilen |
|---|---|---|---|
| **(a1)** | Schatten-Frame je Aufruf (`prev`, Funktion, Zeile), Zeile am Anfang jeder Zeile (wo der Debug-Build `FIRE_DBG_L` hat) | Frame auflegen/abnehmen (3 Speicherzugriffe und der Zeiger auf den obersten Frame) + ein Speichern je Zeile | genau die der VM (dieselben Stellen wie die Zeilentabelle) |
| **(a2)** | wie (a1), die Zeile nur vor Zeilen mit einem Aufruf | wie (a1), weniger Speicherungen | ungenau: ein Fehler der Runtime in einer Zeile ohne Aufruf hätte die Zeile davor - nur in Verbindung mit einer Zeile an jeder Stelle, die werfen kann, richtig, und das sind fast alle |
| **(b)** | nur der Frame (Funktion), keine Zeile | Frame auflegen/abnehmen | keine - Zeilen nur über (c) |
| **(c)** | Abwickeln der Plattform (`backtrace()`/libgcc, libunwind, DbgHelp) über `.eh_frame`, Zeilen aus den Debug-Infos (`#line` steht schon in jedem Modus im C) | nichts | aus DWARF (`-g1`), nur wo es die gibt |
| **(d)** | nur im Debug-Build (der Schatten-Stack ist schon da) | Release nichts | im Debug wie (a1) |

### Methode

Die 9 Programme aus `tests/bench` (die von `fire.Benchmarks`), mit vergrößerten Zählern (je rund 50-mal: `Fib(31)`, 3 Mio. Objekte, ...), damit der Lauf
nicht im Start des Prozesses untergeht; generiert mit dem C#-forge (`forge native x.fire -m release|performance`). Die Mechanismen (a1), (a2), (b) sind
**in das erzeugte C eingesetzt** (ein Skript: Frame am Anfang jeder fire-Funktion `fN`/`fN_c`/`fire_main`, Abnehmen vor jedem `return`, die Zeile nach den
`#line`-Direktiven), nicht im Generator gebaut - die Zahlen sind also die des Mechanismus ohne die Optimierungen von unten. Der Zeiger auf den obersten Frame
ist eine globale Variable (Programme ohne Threads; mit Threads siehe unten). Die Ausgaben aller Varianten sind gleich.

Gezählt sind **Instruktionen** (`valgrind --tool=callgrind`, deterministisch) und die **Zeit** (Minimum von 7-9 Läufen, Benutzer- + Systemzeit, verschränkt). Die
Maschine war belastet (4 Kerne, andere Builds, load 2-3): die Zeiten schwanken um ±8 %, die Instruktionen nicht. gcc 13.3 `-O2`, tcc 0.9.27, Linux x64.

### Release, gcc -O2

| Programm | Instr. ohne (Mio.) | (b) Frame | (a2) + Zeile an Aufrufen | (a1) + Zeile je Zeile | Zeit ohne | (b) | (a2) | (a1) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| alloc | 921 | ±0 % | +0,7 % | +0,7 % | 51,5 ms | 50,1 | 49,9 | 49,8 |
| array | 1841 | ±0 % | +1,1 % | ±0 % | 132,6 ms | 132,3 | 131,7 | 128,5 |
| fib | 38 | **+197 %** | +197 % | +197 % | 3,0 ms | 8,9 | 8,9 | 9,0 |
| float | 330 | ±0 % | ±0 % | ±0 % | 141,3 ms | 154,7 | 159,5 | 149,3 |
| lambda | 2240 | +3,1 % | +4,0 % | +4,0 % | 189,0 ms | 189,5 | 188,7 | 192,2 |
| list | 1689 | +4,6 % | +6,6 % | +6,4 % | 203,4 ms | 202,4 | 211,7 | 205,2 |
| loop | 1050 | ±0 % | ±0 % | ±0 % | 53,3 ms | 52,1 | 52,1 | 51,6 |
| method | 87 | ±0 % | ±0 % | ±0 % | 5,5 ms | 5,5 | 5,5 | 5,5 |
| string | 877 | +3,4 % | +4,1 % | +4,1 % | 45,6 ms | 46,8 | 48,4 | 47,9 |
| **ohne fib** | **9035** | **+2,0 %** | **+2,8 %** | **+2,6 %** | | | | |

* Wo die Schleife in `<main>` steht oder gcc die Methode einbettet (`float`, `loop`, `method`: `Counter.Inc` wird eingebettet, der Frame fällt mit dem Einbetten weg),
  kostet es nichts. Wo fire-Funktionen aufgerufen werden, die etwas tun (`lambda`, `list`, `string`: Aufrufe über die Runtime, der Prelude), 3-7 % Instruktionen.
* **`fib` ist der Ausreißer**: `M.Fib` ist eine reine C-Funktion (`f3_c`, Ebene 2, nur `int`-Arithmetik), die gcc ohne Frame zu einer engen Rekursion umbaut;
  der Frame, dessen Adresse eine globale Variable bekommt, verhindert das (dreimal so viele Instruktionen und dreimal die Zeit). Abhilfe unten: eine
  Funktion, die **nicht werfen kann** und nur solche aufruft, braucht keinen Frame - aus ihr kommt nie ein Trace. Dann ist `fib` wieder bei 0 %.
* (a1) kostet kaum mehr als (a2): die Speicherungen der Zeile gehen in einen Frame auf dem Stack, gcc fasst aufeinanderfolgende zusammen. (a2) ist **nicht** billiger
  genug, um seine falschen Zeilen zu rechtfertigen.
* `float` braucht in allen Varianten genau dieselben Instruktionen; die 6-13 % mehr Zeit sind die Schwankung (ein erster Durchgang gab -2 % bis +7 %) oder die
  Ausrichtung des Codes - die Zeiten einzelner Programme sind hier nur auf etwa ±8 % genau, die Instruktionen sind die Grundlage.

### Release, tcc

| Programm | Instr. ohne (Mio.) | (b) | (a2) | (a1) | Zeit ohne | (b) | (a2) | (a1) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| alloc | 6810 | +0,7 % | +0,9 % | +1,0 % | 673,5 ms | 669,8 | 670,1 | 725,1 |
| array | 15743 | ±0 % | +0,3 % | ±0 % | 1807 ms | 1860 | 1791 | 1710 |
| fib | 192 | **+34,9 %** | +37,0 % | +41,7 % | 24,3 ms | 20,9 | 18,3 | 22,7 |
| float | 6450 | ±0 % | ±0 % | +1,9 % | 1268 ms | 1268 | 1251 | 1209 |
| lambda | 16460 | +0,9 % | +1,3 % | +1,3 % | 1470 ms | 1385 | 1365 | 1393 |
| list | 15628 | +0,8 % | +1,1 % | +1,0 % | 1658 ms | 1733 | 1660 | 1768 |
| loop | 10200 | ±0 % | +1,5 % | +2,9 % | 1464 ms | 1329 | 1441 | 1374 |
| method | 6437 | +3,1 % | +3,9 % | +4,3 % | 637 ms | 680 | 677 | 612 |
| string | 8148 | +0,7 % | +1,0 % | +0,9 % | 901 ms | 879 | 916 | 866 |
| **ohne fib** | **85876** | **+0,7 %** | **+1,1 %** | **+1,4 %** | | | | |

tcc erzeugt 5- bis 10-mal so viele Instruktionen wie gcc; der Frame fällt darin kaum auf (die Zeiten liegen in der Schwankung). Auch hier ist `fib`
(+35-42 % Instruktionen) der Fall, den die Optimierung "wirft nicht" abfängt; `loop` und `float` zeigen in (a1) die Speicherung der Zeile in `<main>`, die
tcc nicht zusammenfasst (+2-3 %).

### Performance, gcc -O2

| Programm | Instr. ohne (Mio.) | (b) | (a1) | Zeit ohne | (b) | (a1) |
|---|---:|---:|---:|---:|---:|---:|
| alloc | 810 | ±0 % | +0,7 % | 48,7 ms | 48,8 | 48,8 |
| array | 1651 | ±0 % | ±0 % | 114,4 ms | 114,8 | 112,2 |
| fib | 38 | +197 % | +197 % | 2,6 ms | 7,9 | 7,9 |
| float | 330 | ±0 % | ±0 % | 140,8 ms | 140,9 | 149,0 |
| lambda | 2170 | +3,2 % | +4,1 % | 152,8 ms | 157,7 | 161,2 |
| list | 1511 | +4,5 % | +5,7 % | 203,0 ms | 207,2 | 209,9 |
| loop | 1050 | ±0 % | ±0 % | 65,9 ms | 58,5 | 60,3 |
| method | < 1 | ±0 % | ±0 % | 1,4 ms | 1,5 | 1,4 |
| string | 889 | +4,7 % | +5,4 % | 49,7 ms | 51,8 | 52,2 |
| **ohne fib** | **8411** | **+2,1 %** | **+2,7 %** | | | |

Dasselbe Bild wie Release. Die Zeilen kosten über (b) hinaus **0,6 Prozentpunkte** - zu wenig, um Performance einen Trace ohne Zeilen zu geben.

### Mit Threads (der Frame-Zeiger im Zustand des Tasks)

Ein Programm mit Threads hält seine Thread-Werte im Zustand des Tasks und liest ihn über eine Funktion, die nie eingebettet wird (`fire_tlGet`, `const`:
einmal je Funktion). Nachgebildet mit derselben Art Funktion für den Frame-Zeiger (Release, gcc -O2, Instruktionen gegen das Release ohne Frames oben):

| | alloc | array | fib | float | lambda | list | loop | method | string | ohne fib |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| (b) | +0,7 % | ±0 % | +279 % | ±0 % | +6,7 % | +3,9 % | ±0 % | **+29 %** | +3,0 % | **+3,0 %** |
| (a1) | +1,3 % | ±0 % | +279 % | ±0 % | +7,6 % | +5,4 % | ±0 % | +29 % | +3,6 % | **+3,7 %** |

Der Aufruf von `fire_tlGet` verhindert, dass gcc den Frame mit einer eingebetteten Methode wegfallen lässt (`method`: +29 %). In einem echten Programm mit
Threads ruft eine Funktion, die `g_unwind`, den Pool oder die Handler braucht, `fire_tl()` ohnehin schon - der Frame teilt sich den Aufruf; die Zahlen
sind die obere Grenze. Bei tcc mit Threads (`FIRE_TLS_EMULATED`, `pthread_getspecific`) wird es teurer; der Generator soll den Zeiger dort einmal je
Funktion holen, wie die übrigen Thread-Werte.

### Zum Vergleich: der Debug-Build

Der Debug-Build (Schatten-Stack mit allem, was der Debugger braucht, Haken je Zeile) ist kein Kandidat für Release - gemessen mit denselben Programmen,
gcc, Zeit gegen Release `-O2`:

| | alloc | array | fib | float | lambda | list | loop | method | string |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Release -O2 | 54,9 ms | 132,2 | 2,8 | 162,6 | 220,8 | 208,7 | 63,4 | 5,5 | 48,2 |
| Debug -O0 -g (wie gebaut) | 697,9 | 1222,9 | 213,1 | 2685,9 | 1714,2 | 1602,1 | 4372,4 | 1730,7 | 697,9 |
| Debug-C mit -O2 | 141,1 | 307,4 | 37,0 | 201,3 | 317,3 | 324,5 | 162,4 | 279,7 | 155,1 |

Selbst mit `-O2` ist der Debug-Code 1,2- bis 50-mal so langsam (die Adressen aller Variablen im Frame, keine typisierten Rümpfe). Der Frame für Traces muss
also ein eigener, schlanker sein, nicht der `DbgFrame`.

### Code-Größe

Gemessen an `list` mit `--keep-all` (der ganze Prelude bleibt: 442 fire-Funktionen), das Objekt des Programms samt Runtime (`size`, Text + Daten):

| | ohne | (b) | (a2) | (a1) |
|---|---:|---:|---:|---:|
| gcc -O2 | 436 370 B | +6,3 % | +7,6 % | +7,4 % |
| tcc | 1 407 677 B | +3,7 % | +4,5 % | +4,3 % |

Dazu kämen die Deskriptoren (`FireFnInfo`: zwei Zeiger je Funktion, die Namen; die Namen hat ein Release-Build für Reflection schon zum Teil) - bei 442
Funktionen rund 10 KB. Zum Vergleich (c): `-g1` (nur Zeilentabellen) legt bei demselben Programm 245 KB `.debug_line` dazu (nicht geladen, abtrennbar),
`.eh_frame` ist mit 38 KB schon da.

### Was ein Wurf kostet

Ein Mikro-Benchmark (`throw` in 20 Ebenen Rekursion, `catch` außen, 200 000-mal; Release, gcc -O2):

| | je Wurf |
|---|---:|
| heute (kein Trace) | 229 ns |
| mit Frames (a1), ohne Aufnahme | 275 ns |
| mit Frames (a1) und Aufnahme (Frames zählen, `malloc`, 21 Paare kopieren) | 300 ns |
| (c) `backtrace()` der glibc statt der Frames (nur die Adressen, ohne Auflösen) | 3 990 ns |

Allein gemessen (`cap.c`, ein C-Programm): das Laufen über 20 Schatten-Frames 67 ns (100 Frames: 408 ns); `backtrace()` 2,8 µs (100 Frames: 10,9 µs);
`backtrace_symbols` dazu 16,9 µs; libbacktrace (`backtrace_full` mit Datei und Zeile aus DWARF) 3,4 µs je Aufruf, der erste liest die Debug-Infos und kostete
rund 70 ms (belastete Maschine). **Unter tcc findet `backtrace()` einen einzigen Frame** - tcc 0.9.27 schreibt kein `.eh_frame`, der Abwickler kommt über den ersten Frame von
tcc-Code nicht hinaus.

### Bewertung

| | Laufzeit Release | Wurf | Zeilen richtig | geht überall | Threads/Tasks | Urteil |
|---|---|---|---|---|---|---|
| (a1) | 0-7 % Instruktionen (gcc; tcc 0-4 %; mit der Optimierung für Funktionen ohne Wurf), im Mittel 2,6 % (tcc 1,4 %); mit Threads im Mittel 3,7 %, einzelne bis 29 %; Code +4-8 % | +30 % | ja, wie die VM | ja (reines C) | ja: der Zeiger gehört zum Zustand des Tasks | **der Standard** |
| (a2) | etwas weniger als (a1) | wie (a1) | nein | ja | ja | verworfen |
| (b) | wie (a1) minus die Zeilen (0,6 Punkte gcc, 0,7 tcc) | wie (a1) | nein | ja | ja | nur als `#stacktrace calls` |
| (c) | 0 | ×15 | über DWARF; inlining-abhängig, Zeilen von gcc nicht immer die der VM | **nein**: nicht tcc, nicht Open Watcom (dos16, win16, dos32, bios16), nicht wasm (der Stack ist nicht lesbar), auf dem ESP32 nur Adressen (Xtensa, ohne Datei auf dem Gerät); auf Windows DbgHelp + PDB, MinGW: libgcc ja, Zeilen nur mit DWARF | Coroutinen der Tasks: der Abwickler läuft über den eigenen Stack eines Tasks bis zu seinem Einstieg, danach Unsinn | verworfen als Standard; höchstens eine spätere Ergänzung für Abstürze (Signal), nicht für Ausnahmen |
| (d) | 0 | - | ja | ja | ja | zu wenig: der Fall, für den man den Trace braucht (der Fehler beim Benutzer, im Test, im Release), hat keinen |

## 6. Was welches Ziel kann

| Ziel (Plattform, Toolchain) | (a) Schatten-Frames | (c) Abwickeln | Anmerkung |
|---|---|---|---|
| linux, macos (gcc, clang) | ja | ja (`backtrace`, libgcc/libunwind) | |
| linux (tcc) | ja | **nein** (kein `.eh_frame`) | tcc ist die Toolchain ohne Installation |
| windows (MinGW, clang) | ja | libgcc; Zeilen nur mit DWARF | |
| windows (msvc) | ja | DbgHelp + PDB | |
| windows tcc | ja | nein | |
| dos16, win16, dos32, bios16 (Open Watcom) | ja; der Frame sind 6-8 Byte bei 16 Bit (`near`-Zeiger auf den Vorgänger, der Deskriptor `far` oder `near`, die Zeile; der Zeiger auf den obersten Frame `near`-Daten wie `g_unwind`), Deskriptoren `far`/im Code-Segment | nein | Speicher knapp: `#stacktrace calls` oder `off` als Standard? siehe Offen |
| esp32 (ESP-IDF, gcc Xtensa) | ja | nur Adressen (`esp_backtrace`), keine Zeilen auf dem Gerät | Tasks von FreeRTOS: der Zeiger im Zustand der Task |
| freertos, sim | ja | nein | |
| wasm (Emscripten) | ja | nein (der Wasm-Stack ist nicht lesbar; `emscripten_get_callstack` gibt JS-Text) | |
| C-VM, C#-VM | (die VM hat ihre Frames) | - | Zeilen aus den Zeilentabellen, die das gepackte Programm dafür behalten muss |

(a) ist reines C ohne Hilfe der Plattform und geht überall, wo das Programm geht - deshalb ist es der Mechanismus.

## 7. Empfehlung je Modus und die Direktive

| Modus | Standard | Begründung |
|---|---|---|
| **Debug** | Trace mit Zeilen über den vorhandenen Schatten-Stack (`DbgFrame` hat `fn`, `src`, `line` schon) | kostet nichts zusätzlich |
| **Release** | **(a1)**: Frames mit Zeile | der Trace soll genau dort da sein, wo der Fehler beim Benutzer passiert; gemessen 0-7 % |
| **Performance** | **`off`** - entschieden (20.11.2026): der Trace ist hier **opt-in** (`#stacktrace lines` oder `calls`, `"stackTrace"` im Projekt, `--stacktrace`, `fire.native.json`) | wer Performance wählt, zahlt nichts, was er nicht verlangt; gemessen kosten die Frames 2-3 % (Zeilen allein 0,6 Prozentpunkte) - wer den Trace will, schaltet ihn mit `lines` ein (ohne Zeilen lohnt sich `calls` kaum) |
| die kleinen Ziele (Open Watcom: dos16, win16, dos32, bios16) | (a1); `calls` ist der Weg, wenn der Code nicht passt | die Speicherungen der Zeilen kosten dort Code (gcc: +1,1 Punkte über (b)); zu messen |
| C-VM, C#-VM | immer mit Zeilen | der Trace entsteht nur beim Wurf; die Frames hat die VM ohnehin |

**Die Direktive** `#stacktrace off | calls | lines` (wie `#globaljobs`: für das ganze Programm, im Projekt `"stackTrace"`, auf der Befehlszeile `--stacktrace`,
in `fire.native.json` je Ziel; die Quelle geht vor dem Projekt und der Konfiguration, wie bei den anderen Einstellungen des Programms):

* `lines` - Frames mit Zeilen (der Standard in Release; Debug immer);
* `calls` - Frames ohne Zeilen (für Code, der knapp ist);
* `off` - keine Frames, die Ausgabe wie heute (der Standard in Performance; für die kleinsten Ziele, für eine Schleife, die jedes Prozent zählt).

**Entschieden** (20.11.2026): Release hat den Trace mit Zeilen **an** (abschaltbar mit `#stacktrace off`/`calls`), Performance hat ihn **aus**
(einschaltbar mit `#stacktrace lines`/`calls`); der Debug-Build und die beiden VMs nehmen ihn immer mit Zeilen auf. Die Reihenfolge, wenn mehrere etwas
sagen: `--stacktrace` auf der Befehlszeile, dann `#stacktrace` in der Quelle (die letzte im Code der obersten Ebene), dann `"stackTrace"` im Projekt, dann
`"stackTrace"` des Ziels in `fire.native.json`, dann der Standard des Modus. Eine VM nimmt den Trace bei jedem Wurf mit Zeilen auf, zeigt ihn aber nach der
Einstellung des Programms (`calls`: ohne Zeilen, `off`: gar nicht, auch `e.StackTrace` ist dann `""`) - damit der Korpus in der VM und nativ derselbe ist.

Die VMs halten sich daran **in der Ausgabe** (dieselben Traces wie der native Build derselben Einstellung: `calls` druckt keine Zeilen, `off` keinen Trace),
damit der Korpus in beiden Wegen gleich bleibt; ihre Kosten hängen nicht davon ab. Der Debug-Build hat immer `lines` (die Direktive gilt dort nicht).

**Optimierungen im Generator** (gehören zum Schritt, nicht später):

1. **Kein Frame in einer Funktion, die nicht werfen kann** und nur solche aufruft (ein Fixpunkt über den Aufrufgraphen, wie die Analyse, die heute die
   C-Rümpfe der Ebene 2 macht: nur Arithmetik ohne `/` und `%` durch eine Variable, keine Aufrufe der Runtime, die werfen). `M.Fib` ist so eine.
2. Die Zeile nur, wo eine Zeile **beginnt** (die Stellen von `FIRE_DBG_L`), nicht je Instruktion; zwischen zwei Aufrufen fasst der C-Compiler zusammen.
3. Ein Frame, dessen Funktion von gcc eingebettet wird, verschwindet mit (gemessen: `method`).
4. Der Zeiger auf den obersten Frame ist ein Thread-Wert (`FIRE_THREAD_VARS`): ohne Threads eine globale Variable, mit Tasks im Zustand des Tasks
   (`fire_tl()` einmal je Funktion, die schon da ist, wenn die Funktion andere Thread-Werte braucht).

## 8. Die VMs

**C#-VM**: `CaptureErrorTrace` wird zum Standard (an, außer bei `#stacktrace off`); `CurrentTrace` bekommt die Funktion je Frame (der Chunk des Frames →
`FunctionProto` → Name nach denselben Regeln wie `DebugFuncName` - eine gemeinsame Funktion in `fire.Runtime`, die auch der Generator nimmt), die
Tiefe begrenzt, und das Ergebnis geht an das Objekt (`ObjectInstance.Trace`) statt in `_lastThrowTrace`. Die verschachtelten Läufe (`CallLambdaInline`,
`_callbackBoundaries`) legen ihre Frames auf denselben `_frames`; an einer Grenze eines Rückrufs aus einem Native kommt der Frame des Natives dazu. Der Thread
einer VM (`IsFireThreadVm`) kennt seinen Startort (neu: vom `fire` mitgegeben).

**C-VM**: die Instruktion `Throw` (`vm_run.c`) und jeder Fehler der Runtime (`arrayGet`, `divide`, ...) gehen durch `throwValueR` der Runtime. Dort nimmt
ein Haken den Trace auf: nativ das Laufen über die Schatten-Frames, in der C-VM (hinter `FIRE_VM`, wie `exitNow`) eine Funktion der VM, die die `VmFrame`s
von oben nach unten liest (Catch-Frames überspringen bis zur Tiefe ihres Handlers), die Zeile aus `VmChunk.lines`, die Funktion aus `VmProto`. Dieselbe
`FireTrace`-Struktur und dasselbe Formatieren wie der native Build (es ist die Runtime: `fire_rt.h` formatiert, VM und nativ liefern nur die Paare); der native
Build ist ohne `FIRE_VM` unverändert. **Das gepackte Programm muss seine Zeilentabellen behalten** (heute schreibt `CVm.Pack` die `.fbc` ohne): bei
hello world sind das rund 5 KB von 112 KB (fast alles Prelude); bei `#stacktrace off` oder `calls` bleiben sie weg. Die Namen der Funktionen hat die
`.fbc` (Reflection, Debugger).

## 9. Schritte

1. **Format und Runtime** (`fire_rt.h`): `FireFnInfo`, `FireTrace` (Aufnehmen, Teilen, Freigeben, Formatieren, Begrenzen), `reportUnhandledIn` druckt den
   Trace; das verborgene Wort am Ausnahme-Objekt, das Bit der Ausnahmeklassen im Deskriptor, Kopie über Threads. Tests in C für das Formatieren.
2. **C#-VM** (der Maßstab, wie bei allem): Trace an jedem Wurf, `StackTrace`/`Frames`/`StackFrame`/`ToString` im Prelude (Natives `__exc_trace`, `__exc_frames`),
   unbehandelt auf stderr, Threads (`in thread ..., started at`), `await` (Abschnitt), Rückrufe. `#stacktrace`. Die Erwartungen des Korpus anpassen.
3. **C-VM** (`vm_run.c`, `vm_threads.c`, `vm_load.c`): dieselben Traces; Zeilentabellen im gepackten Programm (`CVm.Pack`, `vm_load.c`). Korpus mit
   `tests/run-cases-vm.sh` gleich der C#-VM.
4. **nativ** (`CppGenerator`): Frame je fire-Funktion außer den nicht werfenden, Zeile an `FIRE_DBG_L`-Stellen, Deskriptoren, Catch-Block mit dem Frame seiner
   Funktion, Startort der Threads, Frame der Natives bei Rückrufen; Debug-Build nimmt den `DbgFrame` (kein zweiter Frame). Messen mit
   `tests/native-baseline.py` (die Schwelle: der Mittelwert über die 9 Programme ≤ 5 % Zeit, keines über 10 %; sonst wird der Standard des Releases neu entschieden).
5. **Module**: Deskriptoren in den Bibliotheken (static, shared, Plugins), `#stacktrace` im Schlüssel des Caches, Datei mit Paketnamen.
6. **forge-c** (`native/forge/gen`): dasselbe wie 4 und 5, byte-gleich (siehe [11](#11-der-c-port)).
7. **spark und `forge test`**: klickbare Zeilen im Output-Panel und im Test-Explorer, Funktionsnamen im Dialog, die Frames des Test-Treibers ausblenden.
8. **Doku**: [Exceptions](../language/14-exceptions.md) (Abschnitt "Stack traces"), [Threads](../language/15-threads-and-actors.md#errors-in-threads), die
   Direktive in [Directives](../language/17-preprocessor.md), `docs/tools/testing.md`.

VM zuerst: sie ist der Maßstab des Korpus, der Trace kostet dort nur beim Wurf, und das Format ist danach festgelegt, bevor der Generator es nachbaut.

## 10. Tests

* **Der Korpus** (`tests/cases`): die 16 `.unhandled` und die 4 Erwartungen mit `UNBEHANDELT:` bekommen ihren Trace - das ist der Vergleich: VM (C#), C-VM
  und nativ drucken **dieselben Zeilen**. Neue Fälle in einer Gruppe `trace` (in allen drei Wegen, Release und Performance): `throw` in der Tiefe, jeder Fehler der
  Runtime aus der Tabelle in [Exceptions](../language/14-exceptions.md#errors-of-the-runtime), Rethrow, `throw` im `catch`, `finally` dazwischen, `resume`
  und danach ein zweiter Wurf, Konstruktor/Destruktor/Getter/Operator/Lambda in der Mitte, Rekursion über 64 Frames (das Kürzen), `e.StackTrace` und `e.Frames`
  im `catch`, `print(e)`, `fire`/`catch threads`, `fire global`, `await`/`await [...]`/Actor/`Completion.Fail`, `until`, ein Lambda aus einem Native
  (`win.Tick()` ohne Bildschirm, ein Lambda an ein Paket), ein Paket in fire, `#stacktrace calls|off`.
* `tests/run-cases.sh` und `run-cases-vm.sh` vergleichen die ganze Fehlerausgabe schon; die Dateinamen sind relativ (gleich auf jeder Maschine).
* **Module**: dieselben Fälle mit `--linkage static` und `shared` (der Trace geht durch die Bibliothek, mit Paketnamen).
* **`fire.Testing`**: `forge test` mit einem fehlschlagenden `Assert` (die Zeile im Test oben, keine Frames des Treibers), der Dialog von spark
  (`ReportRuntimeErrorAsync`), das klickbare Muster des Output-Panels, `NativeDebugTarget` unverändert.
* **Kosten**: `tests/native-baseline.py compare` vor und nach Schritt 4 (Größe und Zeit), dazu der Wurf-Benchmark von oben als neuer Eintrag in `tests/bench`.
* **Ziele ohne Desktop**: ein Fall auf dos16 (Open Watcom; Speicher), esp32 im Simulator `native/sim`, wasm - der Trace gleich dem des Desktops.

## 11. Der C-Port

forge-c (`native/forge`) muss **byte-gleich** dasselbe C (`fire_program.c`) und dieselbe `.fbc` schreiben wie der C#-forge (ROADMAP_C_PORT, `tests/compare-*.sh`).
Jede Änderung geht deshalb in beide:

| C# | C (forge-c) |
|---|---|
| `CppGenerator.cs` (Prolog/Epilog der Funktionen, `return`, Zeilen, Catch-Blöcke, Start der Threads), `CppGenerator.Debug.cs` (Namen), die Analyse "wirft nicht" | `native/forge/gen/cppgenerator*.c`, `gen/debug.c` |
| `CppGenerator.Modules.cs`, `StaticLinkage.cs`, `CppGenerator.Plugins.cs` (Deskriptoren der Module, Cache-Schlüssel) | `gen/modules.c`, `gen/staticlinkage.c`, `gen/plugins.c`, `build/linkage.c` |
| `ProgramFile.Write` (Zeilentabellen im gepackten Programm), `CVm.Pack` | `programfile.c`, `build/cvm.c` |
| Prelude (`Prelude.cs`: `StackFrame`, `StackTrace`, `Frames`, `ToString`) | `native/tables/prelude.fire` (schreibt `forge tables` aus `Prelude.cs`: neu erzeugen, nicht von Hand) |
| die Natives `__exc_trace`, `__exc_frames` (`natives.def`, `NativeRegistry`) | `native/tables` (die Tabelle der Natives), `vm_natives.c` |
| Direktive `#stacktrace`, Projekt `"stackTrace"`, `--stacktrace` | `preprocessor.c`, `project/`, `forge.c` |

Die Runtime (`fire_rt.h`) und die C-VM gibt es nur einmal. Die Prüfung: der Korpus durch beide forge (`compare-frontend.sh`, das C byte-gleich) und die
Traces in allen drei Wegen gleich.

## 12. Offen

* **Die kleinen Ziele**: Standard auf dos16/win16/bios16 `lines` wie überall (6 Byte je Frame auf dem Stack, die Zeilen-Speicher kosten Code) oder `calls`?
  Zu messen mit Open Watcom am Physik-Beispiel (`--stats`), wenn Schritt 4 steht.
* Die Messungen hier sind am eingesetzten C gemacht, ohne die Optimierungen aus [7](#7-empfehlung-je-modus-und-die-direktive); nach Schritt 4 neu mit
  `tests/native-baseline.py` und mit einem Programm mit Threads (der wirkliche Weg über `fire_tl()`).
* `e.StackTrace` als `string` reicht für die meisten; `e.Frames` als Records braucht ein Record im Prelude - Name `StackFrame` frei?
* Sollen Frames des Preludes ganz wegfallen (wie "Just My Code")? Vorschlag: nein, ohne Zeile; spark kann sie grau zeigen.
* Ein Absturz (Signal, `fatal`) ist keine Ausnahme: der Handler aus [14](#14-die-wächter-speicher-stack-absturz) druckt den fire-Trace (die rohen
  Adressen, wo es keinen gibt); ein `fatal` druckt weiter nur seine Zeile.
* Die Wächter aus [14](#14-die-wächter-speicher-stack-absturz) gibt es in der C-VM und im nativen Build, nicht in der C#-VM (dort sind
  `OutOfMemoryException`/`StackOverflowException` die des .NET-Laufzeitsystems, das den Prozess bei einem Stack-Überlauf beendet).
* Exit-Code 70 kann ein Programm auch mit `terminate(70)` haben; spark erkennt einen Absturz nur an Code und Zeile `Fatal error:` zusammen.
* Nativ ohne Threads wird eine angemeldete `OutOfMemoryException` erst am nächsten Eintritt einer fire-Funktion geworfen (die oberste Ebene und eine
  Schleife ohne Aufruf prüfen nicht; mit Threads auch an den sicheren Punkten).

## 13. Stand

Gebaut (21.11.2026), Schritte 1-3, die Einstellung beider forge und der Teil von 7, der die VMs betrifft:

* **Format** (C#: `ExceptionTrace` in `src/fire/Runtime`, C: `FireTrace`/`fire_traceFormat` in `fire_rt.h`): wie in [2](#2-was-der-benutzer-sieht);
  `e.StackTrace` ohne den letzten Zeilenumbruch. Die Datei eines Frames ist der Name aus `LinkedProgram.TraceFiles` (`ExceptionTrace.DisplayFiles`, in
  forge-c `fcLinkTrace`): relativ zum Ordner der ersten Quelle, eine Bibliothek des Projekts mit dem Namen ihres Moduls (ihres Imports) vor dem Dateinamen
  (`Lib:util.fire`, Schritt 5; `ProcessedSource.Module`), eine Quelle ohne Datei `fire:source/N`, Prelude, die Preludes der Imports (auch die Pakete in
  fire: sie sind Preludes ohne Datei, in allen drei Wegen `(prelude)`) und Test-Treiber keine. **Abweichung**: `StackFrame.file` ist dieser Name, nicht der volle Pfad - die VM in C
  und ein gepacktes Programm kennen keinen vollen Pfad, und der Name ist auf jeder Maschine derselbe.
* **Sprache**: `StackTrace`, `Frames` (Getter an `Exception` im Prelude), `record StackFrame`; dahinter **`__EnvCall` 9 und 10** statt eigener Natives
  (`EnvironmentMethod.ExceptionTrace`/`ExceptionFrames`): der native Generator reicht `__EnvCall` schon an `envCall` der Runtime weiter, ein Programm mit
  `e.Frames` baut damit auch nativ. `print(e)`/`e.ToString()`: `Klasse: Message` über die Runtime (C#: `Value.ToString`, C: `pieceOf` mit dem Bit 2 in
  `FireClassDesc.flags`, das die C-VM und beide native Generatoren für Ausnahmeklassen setzen - `DescFlags`; die Spalte `message` des Deskriptors hat eine
  Ausnahmeklasse jetzt auch in einem Programm ohne Ausnahmen).
* **Am Objekt**: C# `ObjectInstance.Trace`, C `ObjExt.trace` (gezählt, freigegeben mit dem Objekt); die Kopierer (`ObjectCopier`, `ObjectCloner`,
  `SyncEngine`, `flatCopy`, der tiefe Kopierer) teilen ihn.
* **C#-VM**: `VM.Trace.cs` (`TraceContext` je Programm: Einstellung, Dateien, Namen nach `TraceNames`, Zähler der Threads), `StampTrace` in
  `ThrowException`, `StampAwaited` bei `Completion.Wait` und `WaitReply` (Aktor, `await on`), der Thread-Abschnitt über `FireVmTaking`.
* **C-VM**: `native/vm/vm_trace.c` (`vmTraceNames` beim Laden, `fire_vmTraceThrow`/`fire_vmTraceAwaited`, die Haken hinter `FIRE_VM` in `throwValueR`,
  `actorAwait`, `awaitReplyOf`, `fire_completion_wait`), `VmFireStart.trailer` für die Zeile des Threads. Gepackte Programme behalten ihre Zeilentabellen,
  außer bei `off` (**auch bei `calls`**: ohne Zeilentabelle kennt ein Frame seine Datei nicht).
* **`.fbc`**: Flag 4 hinter den Quellen: ein Byte `StackTraceMode`, dann die Namen der Quellen (nicht bei `off`). Beide forge schreiben es gleich.
* **Einstellung**: `#stacktrace` (`StackTraceDirective`, E3167), `settings.stackTrace`, `--stacktrace`, `"stackTrace"` eines Ziels in fire.native.json
  (C# `TargetProfile.StackTrace`, forge-c `FgTarget.stackTrace` aus `nbApplyTargetDef`; der native Link von forge-c - `gen/native.c` - ruft jetzt auch
  `fcLinkTrace`, mit der Einstellung des Ziels).
* **Korpus**: die 16 `.unhandled` haben ihren Trace (`tests/run-cases.sh` und `run-cases-vm.sh` vergleichen sie ganz); die Gruppe `trace` (16 Fälle) in
  C#-VM und C-VM gleich. Die Gruppen `vm-*` vergleichen `UNBEHANDELT:` **ohne** den Trace (sie laufen in fire.Testing in allen drei Modi, Performance
  hat keinen); fire.Testing vergleicht beim nativen Lauf ("Native == VM", "Abbruch:") die ganze Ausgabe auf stderr mit dem Bericht der VM (das Programm
  wird dafür mit der Datei des Falls gelinkt, wie die VM es lief).
* **spark/forge test**: `OutputLocations` (fire.Compiler): die Zeilen `at ... (datei:zeile)` im Output-Panel sind per Doppelklick ein Sprung; `forge test`
  hängt den Trace an die Meldung (`__Tests.Trace`) und lässt die Frames von `Assert`/`Testing` und des Treibers weg (C# und forge-c gleich).

### Der native Build (Schritte 4-6, 22.11.2026)

**Mechanismus: (a1), Schatten-Frames mit Zeile** - nicht Zeilentabellen über Rücksprungadressen. Eine Tabelle "Adresse → Zeile" bräuchte zum Aufnehmen das
Abwickeln des C-Stacks (die Rücksprungadressen der Aufrufer), und das gibt es nur mit `.eh_frame`/DWARF (gcc, clang): nicht unter tcc (der Abwickler kommt
über den ersten Frame nicht hinaus, [5](#5-kosten-im-nativen-build-gemessen)), nicht unter Open Watcom, nicht in wasm, auf dem ESP32 nur Adressen; die
Zeile zu einer Adresse kennt nur der C-Compiler (`#line` → `.debug_line`, nach dem Einbetten nicht mehr die der VM), und ein Wurf kostete das 15-fache. Die
Frames sind reines C, gehen auf jedem Ziel, geben genau die Zeilen der VM (dieselben Stellen der Zeilentabelle) und kosten gemessen im Mittel 2-3 % (unten).

* **Der Frame** (`fire_rt.h`): `FireTFrame { prev; const FireFnInfo* fn; int32_t line; }` auf dem C-Stack der Funktion, der oberste in `g_traceTop` (ein
  Wert des Strangs in `FIRE_THREAD_VARS`, dazu `g_traceTrailer`, `g_traceStartAt`). `FIRE_TF_ENTER(TF, &kFI_fN[0])` am Anfang (hinter `pre`/den
  Deklarationen: was davor zurückkehrt, `pollSignals`, hat noch keinen), jedes `return x;` des Rumpfs wird `{ FIRE_TF_LEAVE(TF); return x; }`
  (`TraceReturns`: ein Durchgang über den C-Text, Literale, Kommentare und `#`-Zeilen ausgenommen; ein Wert, der kein Name, keine Zahl und nicht `Undef()`
  ist, wird vorher in `r_tf` berechnet, damit ein Aufruf darin den Frame noch unter sich hat); die oberste Ebene nimmt ihn auch am Ende ab.
* **Zeilen**: `TF.line = 12;` vor der Instruktion, wo ein Bereich der Zeilentabelle beginnt und an jedem Sprungziel (`TraceBeforeInstruction`, die Stellen
  von `FIRE_DBG_L`/`FIRE_DBG_J`) - nicht, wo die Datei der Stelle keine ist (Prelude: dort zeigt der Frame keine Zeile, eine Funktion des Preludes zahlt nur
  das Auflegen), nicht bei `calls`. Hat eine Funktion Code aus mehreren Dateien (die oberste Ebene eines Programms mit Bibliotheken oder mehreren Quellen),
  hat sie einen Deskriptor je Datei (`kFI_fN[k]`, in der Reihenfolge der Instruktionen) und setzt an diesen Stellen auch `TF.fn`. Die Zeile wird beim
  Auflegen nicht vorbelegt: gelesen wird sie nur bei `lines` und einer Datei, und dort steht vor der ersten Instruktion immer eine.
* **Deskriptoren** `static const FireFnInfo kFI_fN[] = {{"Store.Find", "main.fire"}}` vor der Funktion: der Name nach `TraceNames` (der Generator nimmt
  `TraceNames.Build`, forge-c `fgTraceNamesBuild`; eine `fire`-Basis, die kein Member ist, `<fire>`), die Datei nach `LinkedProgram.TraceFiles`.
* **Catch-Blöcke**: `FIRE_TF_CATCH(TF)` am Anfang der Catch-Funktion (der Frame liegt im Frame-Struct der Funktion, `FR->TF`) macht ihn zum obersten,
  jedes `return` darin stellt Wurfstelle, Deskriptor und Zeile wieder her (`FIRE_TF_CATCH_END`) - wie `catchName` im Debug-Build.
* **Kein Frame** für eine Funktion, die nicht werfen kann (Optimierung 1 aus [7](#7-empfehlung-je-modus-und-die-direktive)): ihr Text (Prolog, Rumpf, Ausgänge)
  ruft nichts außer `Int`, `Float`, `Bool`, `Undef`, `FIRE_LIKELY`/`FIRE_UNLIKELY`, sich selbst und Funktionen ohne Frame (`TraceCannotThrow`; das Ergebnis
  je Funktion ist Teil der Runden des Generators - ändert es sich, gibt es eine Runde mehr, `TraceNoteFrameless`). `M.Fib` (ein C-Rumpf) und die
  Initialisierer der Konstanten (`Math.PI`) haben keinen; ihre Zeilen fallen weg.
* **Aufnehmen**: `throwValueR` → `fire_traceThrowHere` (nur, wenn ein Frame da ist und das Objekt noch keinen Trace hat); ein Programm ohne Ausnahmen endet
  in `fatalException`, das die Frames druckt (`fire_tracePrintHere`). Bis 64 Frames ohne `fire_traceSlot`.
* **Threads**: der Generator setzt vor `fireThread` `g_traceStartAt = "main.fire:5";` (`TraceStartAt`: die Stelle des `fire`, ohne Zeile bei `calls`,
  `prelude`), `fireThreadStart` macht daraus die Zeile `in thread 'Fire #N', started at ...` (`fire_traceThreadLine`, gezählt in `g_traceThreads` nach der
  Reihenfolge der Starts) in `ThreadStart.trailer`, `threadEntry` hält sie in `g_traceTrailer`. Ein Task hat seine Frames im Zustand des Tasks.
* **Warten**: `fire_traceAwaitedHere` an den drei Stellen, an denen die C-VM `fire_vmTraceAwaited` hatte (`actorAwait`, `awaitReplyOf`,
  `fire_completion_wait`) - unter `FIRE_VM` ist es dieser Haken, nativ die Frames des Wartenden als Abschnitt.
* **Einstellung**: `off` erzeugt nichts davon (mit Modulen setzt `fire_main` `g_stackTrace = FIRE_TRACE_OFF`, falls eine Bibliothek doch Frames hat), `calls`
  keine Zeilen und `g_stackTrace = FIRE_TRACE_CALLS`. Debug hat immer `lines`.
* **Debug-Build**: **Abweichung** von Schritt 4 - er legt denselben `FireTFrame` neben den `DbgFrame` (der Wrapper `fN` den `DbgFrame`, der Rumpf `fN_b` den
  Trace-Frame). Den `DbgFrame` zu lesen hieße, ihm Deskriptoren je Quelle zu geben (seine Namen sind die des Debuggers: `Klasse.<getter>`, nicht
  `Klasse.get_X`); ein Debug-Build ist ohnehin 10- bis 50-mal so langsam.
* **Module** (Schritt 5): die Deskriptoren sind statische Daten des Moduls (der Bibliothek, des Plugins); die Sicht einer Bibliothek (`LibraryView`) trägt
  die Einstellung und die Dateinamen weiter. Eine Bibliothek des Projekts heißt im Trace `Lib:util.fire` (VMs und nativ gleich), die Pakete in fire sind
  Preludes der Imports (`(prelude)`). Der Schlüssel des Caches der statischen Bibliotheken hat eine Zeile `stacktrace <mode>`.
* **forge-c** (Schritt 6): `native/forge/gen/trace.c` (ein Gegenstück zu `CppGenerator.Trace.cs`), die Stellen in `cppgenerator3.c`, `cppgenerator8.c`
  (`fire`), `cppgenerator2.c` (`DescFlags`); `"stackTrace"` eines Ziels in `fire.native.json` (`FgTarget.stackTrace`), der native Link ruft `fcLinkTrace`.
* **Geprüft**: das C beider forge byte-gleich (`tests/compare-frontend.sh native` über den ganzen Korpus mit `default`, `performance`, `debug`; eine Auswahl
  von 43 Fällen mit `modules`, `static`, `shared`; `buildplan`, `fbc`), die Gruppe `trace` nativ in Release, Debug und Performance mit gcc und tcc gleich der VM,
  die 16 `.unhandled` nativ mit gcc und tcc, die Gruppe `native` mit tcc (3 Abweichungen, die auch mit `--stacktrace off` da sind: 1370, 3210, 4110),
  `fire.Testing` (trace; linkage - 73 gut, die 11 Fälle unter Wine scheitern an Wine; die Fälle der Gruppe native in vier Teilen - gescheitert nur
  zwei FreeRTOS-Fälle am Simulator, `sim/FreeRTOS.h` doppelt eingebunden, und Scene3D an einem Leck von `libvulkan_lvp` unter LeakSanitizer).

**Gemessen** (die neun Programme aus `tests/bench` mit rund 50-mal größeren Zählern wie in [5](#5-kosten-im-nativen-build-gemessen), dazu vier eigene:
virtuelle Methoden über einer Liste, ein `Dictionary`, Quicksort mit Rekursion und Array-Zugriffen; Release, `--stacktrace lines` gegen `--stacktrace off`,
gcc 13 `-O2`; Zeit: das Minimum von 7 Läufen, verschränkt, Benutzer- + Systemzeit; Instruktionen: callgrind):

| Programm | Zeit ohne (gcc) | mit | Δ Zeit | Δ Instr. | Zeit ohne (tcc) | mit | Δ Zeit |
|---|---:|---:|---:|---:|---:|---:|---:|
| alloc | 53,8 ms | 54,6 | +1,5 % | +1,6 % | 664 ms | 657 | -1,2 % |
| array | 317,2 ms | 325,9 | +2,8 % | +2,7 % | 4350 ms | 4386 | +0,8 % |
| fib | 2,9 ms | 2,9 | +2,3 % | ±0 % (kein Frame) | 16,3 ms | 16,3 | ±0 % |
| float | 156,1 ms | 155,2 | -0,5 % | ±0 % | 1231 ms | 1212 | -1,5 % |
| lambda | 185,9 ms | 183,1 | -1,5 % | +5,8 % | 1373 ms | 1401 | +2,0 % |
| list | 200,6 ms | 202,8 | +1,1 % | +4,3 % | 1701 ms | 1681 | -1,2 % |
| loop | 62,4 ms | 62,9 | +0,7 % | ±0 % | 1412 ms | 1447 | +2,5 % |
| method | 5,1 ms | 5,4 | +6,6 % | +14,2 % | 679 ms | 672 | -1,0 % |
| string | 70,3 ms | 76,1 | +8,3 % | +2,4 % | 899 ms | 872 | -3,0 % |
| **Mittel der 9** | | | **+2,4 %** | **+3,4 %** | | | **-0,3 %** |
| oop (virtuelle Methoden, `foreach`) | 134,4 ms | 137,6 | +2,4 % | +5,6 % | 1449 ms | 1446 | -0,2 % |
| dict (`Dictionary<string, int>`) | 61,1 ms | 65,1 | +6,7 % | +2,9 % | 560 ms | 573 | +2,3 % |
| sort (Quicksort, Rekursion) | 508,7 ms | 518,6 | +1,9 % | +3,5 % | 4871 ms | 5005 | +2,7 % |

Die Schwelle (im Mittel ≤ 5 %, keines über 10 %) hält: gcc im Mittel +2,4 % Zeit (+3,4 % Instruktionen), höchstens +8,3 % (`string`, ein Programm, dessen
Instruktionen nur um 2,4 % steigen - die Maschine war belastet, load 2-3, die Zeiten schwanken um einige Prozent); tcc ist in der Schwankung. `method`: ein
Aufruf von 7 Instruktionen bekommt eine Speicherung dazu (die eingebettete Methode lässt ihren Frame bis auf eine Speicherung fallen) - +14 % Instruktionen
eines Programms aus Prozessstart und einer leeren Schleife, +6,6 % Zeit bei 5 ms. **Performance** ohne Einstellung ist unverändert: das C der 13 Programme
ist byte-gleich dem vor dem Schritt (forge-c von `clippy` gegen das neue, `cgen performance`), bis auf das Bit 2 der Ausnahmeklassen in den Deskriptoren.

Ein Wurf (20 Ebenen Rekursion, `catch` außen) kostet mit Trace rund doppelt so viele Instruktionen wie ohne (Aufnehmen von 21 Frames, `malloc` des Traces und
der Erweiterung des Objekts) - Würfe sind nicht der heiße Weg; wer in einer Schleife wirft, schaltet `#stacktrace off`.

### Der Frame eines Natives, `await [ ... ]`, spark (22.11.2026)

* **Der Frame eines Natives** (`at __GRPHWinTick (native)`): ein Lambda, das ein Native zurückruft, **während das Programm auf das Native wartet**
  (SPEC 8.1.4 "synchron"), hat den Frame des Natives unter seinen Frames; darunter der fire-Code, der das Native rief. Ein Rückruf, auf den niemand wartet
  (ein Dienst am sicheren Punkt, ein Rückruf eines fremden Threads), hat keinen. Gleich in allen Wegen (gemessen mit einem Fenster und den Ereignissen
  von `FIRE_DISPLAY_SELFTEST`: C#-VM, C-VM, nativ mit gcc und tcc, Release und Debug):
  * **Format**: der Frame hat als Datei die Marke `"\001native"` (C `FIRE_TRACE_NATIVE_FILE`, C# `ExceptionTrace.NativeFile`): der Text ist
    `(native)`, `e.Frames` gibt die Datei `"(native)"` und die Zeile 0.
  * **C#-VM**: `CallNativeGuarded` merkt sich den Index des Natives je Tiefe (`_nativeAt`); die Rückrufe der Natives (`PackageHost.CallLambda` der
    Bibliotheken, `FireRuntime.RunCallback` der Fenster in C#) laufen über `CallLambdaFromNative`, das ihn - wenn das Native auf den Rückruf wartet,
    `_nativeDepth > _callbackBarrier` - in die `CallbackBoundary` schreibt; `CaptureTrace` setzt den Frame vor den des Aufrufers.
  * **C-VM**: `vmPkgCall` merkt sich das laufende Native (`g_vmPkgNat`, `VmNative.trace`), `vmPkgRunLambda` legt für den Rückruf einen Eintrag
    (Frame des Lambdas, Native) auf (`vmTraceNatPush`, vm_trace.c); `vmTraceCapture` setzt den Frame unter den des Lambdas.
  * **nativ**: beide Generatoren setzen um den Aufruf eines Natives eines Pakets und der Brücke `windows` `FIRE_TF_NAT("__GRPHWinTick"); ...
    FIRE_TF_NAT_END();` (`TraceNat`, ein Wert des Strangs `g_traceNat` mit einem statischen Deskriptor; nicht bei `off`); `fire_cbCall` legt den
    Frame des Natives auf (`fire_cbLam`). Läuft ein Handler eines Fensters als Mitglied der Gruppe des Hauptprogramms (`fire_groupCall`, ein Programm
    mit Tasks), hängt sein Task-Stack an den Frames des Wartenden (`GroupCall.nf`), bis das Mitglied zum ersten Mal wartet - danach beginnen seine
    Traces am Handler (ein Frame ohne Deskriptor zählt nicht). Die Dienste am sicheren Punkt (`hostServe`) löschen `g_traceNat` für ihre Rückrufe.
  * **Nicht** für ein typisiertes Native, dessen C-Zahl ein Skalar des Codes ist (sein Aufruf ist ein Ausdruck, der später steht) und nicht für die
    Brücke `graphics` (sie ruft keine Lambdas): ruft so eines doch zurück, fehlt nativ sein Frame (die VMs haben ihn) - heute gibt es keins.
  * **Kosten**: zwei Speicherungen um den Aufruf eines Natives eines Pakets oder von `windows`, nur mit Trace; der Code der Funktionen, der Rest und
    Performance (`off`) unverändert - kein heißer Weg der Messung oben.
* **`await [ ... ]`**: `__Await.All` gibt der Ausnahme eines Aufrufs vor dem `throw` den Abschnitt des Wartenden (`__EnvCall(11, e)`,
  `EnvironmentMethod.ExceptionAwaited`, C `fire_exc_awaited`), wie `Completion.Wait`. Der Trace des Aufrufs endet an seinem Lambda - auch wo er nicht in
  einem Task läuft (die C#-VM ruft alle nacheinander, nativ und in der C-VM läuft der letzte auf dem Strang des Wartenden): C# `_traceCut`, C
  `FIRE_TRACE_CUT` (nativ `g_traceTop = NULL` um den Aufruf, die C-VM ein Eintrag ohne Native). Fall `trace/0170`.
* **spark**: der Dialog einer unbehandelten Ausnahme und die Zeilen im Output-Panel zeigen die Frames im Format des Traces
  (`   at Store.Find (main.fire:16)`, `(prelude)`), die Namen aus `IDebugThread.UnhandledFunctions` (C#-VM: `UnhandledTraceFunctions`, TraceNames;
  nativ: das Feld `function` von `trace`, die Namen des Debuggers); im Dialog springt ein Doppelklick auf einen Frame an seine Stelle, im Output-Panel
  wie jede Zeile eines Traces (`OutputLocations`). Der Test-Explorer: ein Doppelklick auf eine Zeile des Traces im Detail eines Tests springt dorthin
  (die Datei neben der des Tests, sonst wie im Output-Panel). Nicht in einer Oberfläche geprüft (gebaut; die Tests haben kein Fenster von spark).

Die kleinen Ziele (Open Watcom) sind nicht gemessen ([12](#12-offen)).

## 14. Die Wächter: Speicher, Stack, Absturz

Stand 06.12.2026. Was keine Ausnahme der Sprache war, endete früher hart: ein `fatal` der Runtime ("Out of memory."), ein Stack-Überlauf (nativ ein
SIGSEGV ohne Meldung, die C-VM ein `fatal` bei `VM_FRAMES`), ein Fehler in einer Bibliothek in C (der Prozess stirbt am Signal, keine Zeile). Jetzt gilt in
der C-VM und im nativen Build gleich (fire_rt.h, Abschnitt "The guards"; die C-VM `vm_core.c` `vmGuardTrip`):

* **`OutOfMemoryException`** ("Out of memory."): `fire_malloc`/`fire_calloc`/`fire_realloc` ersetzen alle Aufrufe des Allokators in der Runtime. Schlägt
  einer fehl, gibt `fire_mallocSlow` die **Reserve** (1 MB, beim Start genommen) zurück und versucht es noch einmal; gelingt es, ist die Ausnahme
  **angemeldet** (`g_guard |= FIRE_GUARD_OOM`, `g_stackLimit = UINTPTR_MAX`, `g_tick = 0`) und wird am nächsten Eintritt einer fire-Funktion (die Prüfung
  des Stacks unten schlägt sofort an) oder am nächsten sicheren Punkt (`pollSignals`/`pollLoop`) geworfen - nicht mitten in der Runtime, die ihr NULL
  noch selbst behandelt. Wo der Fehlschlag eine Größe des Programms ist (`new int[n]`, `new byte[n]`, `new T[n][m]`, ein typisiertes Array), wirft die
  Runtime sofort (`allocArrOr`, `allocBufOr`, `fire_oomThrow`). Jede Größe über 2147483647 ist ebenfalls die `OutOfMemoryException`, nie mehr ein
  Abbruch oder ein übergelaufener `uint32`: ein Array oder Puffer ("An array of N elements is larger than one can be (at most 2147483647).",
  `sizeTooLarge`; `ToUnicode(n)` eines Strings), ein String (`allocStrOr`/`strTooLong`: "A string of N characters is longer than one can be (at most
  2147483647)." - die Verkettung `concat`, `Replace`, `PadLeft`/`PadRight`, `Join`; die Länge wird in 64 Bit gerechnet; ein String dieser Größe, für den
  der Speicher fehlt, ebenso, "Out of memory."), der Puffer eines `StringBuilder` über 2147483647 Bytes (vorher eine `ArgumentException`). Wenn ein `catch` endet
  (`throwValueR` nach `h->fn`, `fire_guardCaught`), wird die Reserve wieder genommen. Reicht auch die Reserve nicht, ist es ein Absturz (unten).
* **`StackOverflowException`** ("Stack overflow: the calls are nested too deeply."): nativ prüft jede fire-Funktion (nicht die oberste Ebene) beim
  Eintritt `FIRE_STACK_LOW()` - `__builtin_frame_address(0) < g_stackLimit`, ein Vergleich mit einer Variablen des Strangs. Die Grenzen je Strang
  (`fire_stackGuardBounds`): weich ist ein Achtel des Stacks, mindestens 32 KB, höchstens 256 KB über dem Ende; hart ein Viertel davon (mindestens
  16 KB); unter 128 KB Stack keine Prüfung. Der Haupt-Thread nach `getrlimit(RLIMIT_STACK)` (unbegrenzt: 8 MB), ein Thread nach
  `pthread_getattr_np`/`pthread_attr_get_np`/`pthread_get_stackaddr_np`/`VirtualQuery`, ein Task nach seinem Coroutinen-Stack (`taskEntry`). Die C-VM
  zählt ihre Frames (`VM_FRAMES_SOFT` = `VM_FRAMES` - 512) und ihren Operandenstapel (`VM_SP_SOFT`) in `vmPushCall` und `vmRoom`, und prüft dazu den
  C-Stack (geschachtelte Läufe aus C). Beim ersten Überlauf gilt die harte Grenze (`FIRE_GUARD_SO`, die VM `FIRE_GUARD_FRAMES`), damit der `catch`, der
  auf der Wurfstelle läuft, noch Raum für seine Aufrufe hat; endet er, gilt wieder die weiche. Wird die harte Grenze erreicht, während eine
  `StackOverflowException` behandelt wird, ist es ein Absturz ("Stack overflow: the stack ran out while a StackOverflowException was being handled.").
  Der Trace der Ausnahme beginnt in beiden bei der Funktion, deren Aufruf überlief (die C-VM lässt den eben angelegten Frame aus: `traceSkip`).
* **Der Schalter des Stack-Wächters** (07.12.2026): die Prüfung am Eintritt erzeugt der Generator nur, wenn der Wächter an ist
  (`FcLinked.noStackGuard`, cppgenerator3.c). `--stack-guard on|off|auto` (prozessweit, vor allem anderen), die Einstellung `"stackGuard"` des Projekts
  (`auto`, `on`, `off`), sonst `auto`. Die Regel von `auto` steht an **einer** Stelle, `fcStackGuardAuto` in linker.c: aus in `performance`, an in
  `debug` und `release` - sie umzudrehen ist eine Zeile. Ohne den Wächter ist ein Stack-Überlauf ein Absturz: der Handler auf seinem eigenen Stack
  (`sigaltstack`; Windows: der VEH mit `EXCEPTION_STACK_OVERFLOW` und `SetThreadStackGuarantee`, die Schutzseite) schreibt "Fatal error: Stack overflow:
  the calls are nested too deeply (SIGSEGV on the stack)" ohne Adresse (sie wäre bei jedem Lauf eine andere) und den Trace, Exit-Code 70. Eine
  angemeldete `OutOfMemoryException` wartet dann auf den nächsten sicheren Punkt (mit Threads der Rücksprung einer Schleife); ohne einen fällt das
  Programm, wenn auch die Reserve nicht reicht, wie oben als Absturz. Eine Bibliothek der Linkage static/shared mit anderem Schalter ist eine eigene
  Variante (`stackguard off` im Schlüssel, staticlinkage.c). Die C-VM zählt ihre Frames unabhängig davon. Gemessen (gcc -O2, Release, `fib(38)`, das
  Beste von acht Läufen auf einer geteilten Maschine): mit dem Wächter 158 ms, ohne 141 ms (+12 %).
* **Kosten**: der Vergleich am Eintritt (der Stapelzeiger - `rsp`/`esp`/`sp` über `asm`, nicht `__builtin_frame_address`, das jede Funktion einen
  Frame-Zeiger anlegen ließe -, ein Laden aus dem TLS bzw. Strang-Zustand, ein Vergleich, ein nicht genommener Sprung); der Allokator: ein inline-Test auf
  NULL. Die Prüfung zählt für die Traces nicht als Wurf (`TraceCannotThrow`): eine Funktion ohne Frame bleibt ohne. Gemessen (gcc 13 -O2, Release,
  `fib(38)` - nur Aufrufe, der schlimmste Fall): 208 statt 183 ms (+14 %, das Beste von acht Läufen auf einer geteilten Maschine); die C-VM (`fib(30)`)
  ohne messbaren Unterschied. Ohne `FIRE_GUARDS` (C++, eine Bibliothek, Emscripten, grüne Threads, `FIRE_TLS_STRUCT`, ein unbekanntes System) sind die
  Makros leer bzw. die Aufrufe von `malloc` selbst, und ein Absturz endet wie früher.

**Der Absturz** (`fire_crash`, die Signale). `fire_guardInit` (nativ aus `fire_init`, die C-VM am Anfang von `main`) installiert auf Linux, macOS und
den BSDs einen Handler für SIGSEGV, SIGBUS, SIGFPE und SIGILL (`SA_SIGINFO | SA_ONSTACK | SA_NODEFER`, ein eigener Stack von 64 KB über `sigaltstack`,
jeder Thread einen eigenen: `fire_guardThreadAltStack`), auf Windows einen Vectored Exception Handler (Zugriffsverletzung, Stack-Überlauf mit
`SetThreadStackGuarantee`, unzulässige Instruktion, Division durch null; alles andere - eine C++-Ausnahme, ein Breakpoint - geht weiter). Er schreibt
ohne Allokator und ohne stdio (`write(2)` / `WriteFile`) (SIGPIPE setzt `fire_guardInit` auf POSIX vorher auf `SIG_IGN`, auch wo die Handler
abgeschaltet sind: ein Leser der Ausgabe, der weg ist, ist der Fehler des Schreibens, nicht das Ende - DECISIONS, Nachtrag 14.12.2026 (6)):

```
Fatal error: Segmentation fault (SIGSEGV) at address 0x10
   at Crash.Now (main.fire:7)
   at Crash.Via (main.fire:10)
   at <main> (main.fire:12)
```

* die Ausgabe des Programms davor zuerst (`fflush(stdout)`, nur wenn `ftrylockfile` ihn bekommt - der Fehler kann in stdio liegen);
* die Zeile `Fatal error: <was>` - "Segmentation fault (SIGSEGV)", "Bus error (SIGBUS)", "Arithmetic error (SIGFPE)", "Illegal instruction (SIGILL)",
  "Stack overflow: the calls are nested too deeply (SIGSEGV on the stack)" (die Adresse liegt im letzten Teil des Stacks, unter der weichen Grenze;
  Windows: "... (EXCEPTION_STACK_OVERFLOW)"), die Texte von `fire_crash`; bei SIGSEGV/SIGBUS und einer Zugriffsverletzung die Adresse, nicht bei einem
  Stack-Überlauf;
* den Trace der fire-Frames im Format von [2](#2-was-der-benutzer-sieht) - nativ die Kette `g_traceTop` (nur mit Trace, also nicht in `off`), die C-VM
  ihre Frames (`fire_vmCrashTrace`, die Zeile, die der Frame zuletzt synchronisierte); höchstens die 48 innersten und 16 äußersten, dazwischen
  `   ... N more frames ...` (die Zahl ist in der VM und nativ verschieden). Ohne fire-Frames die rohen Adressen: `backtrace_symbols_fd` (glibc, macOS),
  `CaptureStackBackTrace` mit Modul und Offset (Windows), sonst keine;
* in Stufen (`fire_crashEnter`): ein zweiter Fehler beim Lesen der Frames schreibt "(the fire stack trace could not be read)" und die rohen Adressen, ein
  dritter beendet sofort - was geschrieben ist, bleibt;
* dann `_exit(70)` / `TerminateProcess(70)`: **Exit-Code 70** (`FIRE_CRASH_EXIT`, wie EX_SOFTWARE von sysexits.h). Ein Debugger hört von `fire_crash` das
  Ende (`fire_dbgExited`), aus einem Signal nicht (sein Lock kann das sein, was abstürzte) - er sieht das Ende am Schließen der Verbindung mit dem
  Exit-Code des Prozesses.

**Der Vertrag**: ein Absturz ist die Zeile `Fatal error: ...` auf stderr **und** der Exit-Code 70 - beides zusammen; daran erkennen spark
(`CrashReport`), `forge conformance` (`cfIsCrash`) und jedes andere Werkzeug einen Absturz. Die Texte nach `Fatal error:` können sich ändern, die
Zeile und der Code nicht.

`FIRE_NO_CRASH_HANDLER=1` lässt die Signale dem System (gdb, ein Core-Dump); unter AddressSanitizer und ThreadSanitizer installiert die Runtime keinen
Handler (sie haben ihre eigenen). Die C-VM beendet bei einem Absturz den ganzen Prozess, nicht nur das Skript (ein `fatal` beendet weiter nur das
Skript, L6).

**spark** (`Spark.Services.CrashReport`, `RunClient.Crash`/`Crashed`; `Runner.Crashed`): Exit-Code 70 nach einer Zeile `Fatal error: ...` auf stderr
ist ein Absturz - das Output-Panel und die Statuszeile sagen "The program crashed (exit code 70): <Grund> at <innerster Frame>", in der VM, nativ und
unter dem Debugger; die Zeilen des Traces stehen darüber im Output-Panel (ein Doppelklick springt wie bei jedem Trace). `terminate(70)` ohne die Zeile ist
kein Absturz.

**Was hart bleibt** (ein `fatal`: nativ Meldung und Exit-Code 1, die C-VM beendet das Skript): Invarianten der Runtime (ein unbekannter Opcode einer
Operation, ein Objekt, wo keins sein kann), feste Grenzen der Tabellen (Typargumente, Dimensionen, Pakete, Threads der VM), das Fortsetzen über ein
`finally` hinweg im nativen Build, `#timeout`, falsche Arten der Argumente eines `extern` (die Konvertierung kann nicht mittendrin abrollen), `sync` auf
einer Kopie, die nicht nimmt, das Laden einer Bibliothek der VM, die Fehler von `fire_tl`.

**Tests**: `native/4921` (die `StackOverflowException` dreimal, im `catch` weitere Aufrufe, als `Exception`), `native/4922` (mehr als 2^31-1
Elemente), `native/4923` (Linux: `setrlimit(RLIMIT_AS)` auf 1 GB, eine Liste läuft voll, zweimal), `native/4924` (Absturz: ein Überlauf während der
Behandlung), `native/4925` (Linux: SIGSEGV in `memset` der C-Bibliothek), `native/4926` (ein Überlauf in einem `fire`-Thread, nativ ein Task auf seiner
Coroutine), `native/4927` (Linux: SIGSEGV in einem `fire`-Thread, `<fire>` als äußerster Frame), `native/4928` (Strings über 2147483647 Zeichen),
`native/4932` (nur nativ, `//# build: --stack-guard off`: der Überlauf ist ein Absturz), `native/4933` (`-m performance --stack-guard on`: die
`StackOverflowException`). Ein Fall, dessen `.unhandled` mit `Fatal error:` beginnt, erwartet den
Exit-Code 70 und vergleicht stderr ohne die Zeile `   ... N more frames ...` (`conformance.c` `cfIsCrash`); `//# needs: nosanitize` lässt einen Fall
unter `--sanitize` aus. spark: `RunTests.Crash` (services).

## 15. Der Absturzbericht eines Programms mit Fenster

Stand 09.12.2026. Ein Programm mit Fenster (`#noconsole`, Subsystem gui unter Windows, z. B. spark.exe) hat keine Konsole: endete es mit einer
unbehandelten Ausnahme oder einem Absturz, sah der Benutzer nur, dass es zuging - der Bericht stand auf stderr, das niemand las. Jetzt (fire_rt.h,
"The crash report of a program with a window"):

* **Wann**: am Ende des Programms durch eine unbehandelte Ausnahme (`reportUnhandledIn` ohne Präfix: das Hauptprogramm, die Ausnahme eines Threads, die
  dort ankommt; `fatalException` eines Programms ohne Ausnahmen), einen `fatal`/`unsupported` der Runtime ("fire runtime error: ...") und einen Absturz
  (`fire_crash`, die Signale, der VEH - der Text, den `fire_crashPut` schreibt, wird dafür in einem statischen Puffer mitgeschrieben, `fire_crashKeep`;
  die rohen Adressen von `backtrace_symbols_fd` als `   at 0x...`). stderr bleibt genau wie bisher; danach eine Zeile, wohin der Bericht ging.
* **Wer**: der Generator schreibt in `fire_init` eines Programms mit `asmInfo->gui` nach `fire_guardInit()` den Aufruf
  `fire_crashWindowed("<#name>", "native, target linux, version 1.2.3.4")` (cppgenerator2.c; ohne `#name` heißt das Programm wie seine Datei). Unter
  Windows erkennt `fire_guardInit` es zusätzlich am PE-Kopf der eigenen .exe (`IMAGE_SUBSYSTEM_WINDOWS_GUI`) - so hat auch die C-VM, die mit einem
  Programm als gui-.exe gebündelt ist (cvm.c), den Bericht (nicht libfirevm). Ein Konsolenprogramm bleibt, wie es war.
* **Die Datei** `crash-2026-12-09_14-03-22.txt` (Ortszeit; gibt es sie schon, `-2`, `-3`, ...): der Kopf `Crash report of <Name>`, `Program: <Pfad>`,
  `Time: 2026-12-09 14:03:22`, `Fire: <wie oben>`, eine Leerzeile, dann derselbe Text wie auf stderr (die erste Zeile und der Trace). Der Ordner: der
  erste, in dem die Datei angelegt werden kann - `FIRE_CRASH_DIR`, der Ordner des Programms (unter macOS nicht in einem `.app`-Bündel: es ist
  signiert), `Documents`, `Desktop` (und unter POSIX das Home-Verzeichnis), der temporäre Ordner (`%TEMP%`, `$TMPDIR`, `/tmp`).
* **Windows**: `MessageBoxW` ("<Name> stopped because of an error:" / die erste Zeile / "Save the crash report?", Ja/Nein); Ja schreibt die Datei, ein
  zweites Fenster sagt, wohin. user32 wird erst dann mit `LoadLibraryW` geladen - die Link-Zeile bleibt, wie sie ist. Die Fenster laufen auf einem Thread
  mit eigenem Stack (256 KB; nach einem Stack-Überlauf hat der VEH nur die 64 KB von `SetThreadStackGuarantee`), der abstürzende Thread wartet. Ist nach
  15 s kein Fenster des Threads da (`EnumThreadWindows`; der Absturz hält die Loader-Sperre oder die des Heaps), schreibt er die Datei selbst ohne
  Frage und beendet den Prozess.
* **Linux, BSD**: ist stderr kein Terminal und eine Anzeige da (`DISPLAY`/`WAYLAND_DISPLAY`) und `zenity` oder `kdialog` im PATH (bei KDE
  `kdialog` zuerst), wird die Datei **zuerst** geschrieben und dann `/bin/sh` mit dem Dialog gestartet (`posix_spawn`, ohne Attribute und
  Dateiaktionen; das Skript lenkt seine Ein- und Ausgaben sofort nach `/dev/null`, damit es die Pipes des Aufrufers nicht offen hält). Das Programm
  wartet **nicht** - es endet, der Dialog bleibt stehen. "Don't save" löscht die Datei wieder, "Save" sagt, wo sie liegt; ein Fehler des Werkzeugs (eine
  Option, die ein altes zenity nicht kennt) lässt sie liegen. Sonst bleibt die Datei, und stderr sagt, wo. **macOS**: ebenso mit `osascript`
  (`display alert ... buttons {"Close", "Save"}`; ungetestet).
* **Was im Absturz sicher ist**: alles Nötige wird beim Start bestimmt (Pfade, Name, Werkzeug, der Abstand der Ortszeit zu UTC - `localtime_r` nimmt
  eine Sperre); der Absturzpfad benutzt nur statische Puffer, keinen Allokator, kein stdio. POSIX: `open`/`write`/`close`/`isatty`/`time` sind
  async-signal-safe, `posix_spawn` ist es nicht dem Standard nach, nimmt aber keine Sperre des Prozesses (glibc: `clone(CLONE_VM|CLONE_VFORK)`, keine
  atfork-Handler, keine Allokation). Windows: `CreateFileW`, `WriteFile`, `CreateThread` aus dem VEH - hält der Absturz die Sperre des Heaps, kann schon
  das hängen (dagegen hilft nur, dass der Bericht auf stderr vorher steht). Ein Fehler innerhalb des Berichts (Stufe 4 von `fire_crashEnter`) beendet den
  Prozess sofort. Ohne die Wächter (`FIRE_NO_GUARDS`, `FIRE_NO_CRASH_HANDLER`) gilt der Bericht für Ausnahmen und `fire_crash` weiter.
* **Abschalten, Testen**: `FIRE_CRASH_DIALOG=0` (`off`, `no`, `false`) - nichts davon; `save` - die Datei ohne Frage (alle Systeme); `ask`/`1`/nicht
  gesetzt - wie oben. `forge conformance` und `forge test` setzen `FIRE_CRASH_DIALOG=0`, wenn es nicht gesetzt ist; spark setzt es für die Programme,
  die es startet (es berichtet das Ende selbst). `FIRE_NO_CRASH_DIALOG` beim Übersetzen lässt den Code weg.
* **Tests**: `tests/linkage/crash-report` (Linux): `save` mit Kopf und Trace (der Text nach dem Kopf ist der von stderr), zwei Läufe zwei Dateien, `0`
  nichts, ein Konsolenprogramm nichts, SIGSEGV (Exit-Code 70) mit Datei, ein Ordner, den es nicht gibt (der des Programms), Linkage static, und der
  Dialog mit einem zenity des Tests (`fakebin/zenity`): "Save" behält die Datei und zeigt den Pfad, "Don't save" löscht sie, ohne Anzeige bleibt sie.
  Nicht hier getestet: die Fenster von Windows (nur übersetzt mit MinGW, `-Wall -Wextra` ohne Warnung) und macOS.
